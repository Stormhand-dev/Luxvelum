#include "fog_data.h"

#include "fog_layer_fold.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <utility>

namespace
{
constexpr char kFileMagic[4] = {'V', 'F', 'D', '1'};
constexpr uint32_t kFormatVersion = 6;
constexpr uint32_t kFormatWithoutLooks = 5;
constexpr float kDisplayGamma = 2.2f;
constexpr uint32_t kBandKeys = 16;
constexpr float kHalfMinutesPerDay = 2880.0f;
constexpr uint32_t kMinimumOutlinePoints = 3;
constexpr uint32_t kShadowedLayerFlag = 0x1;
constexpr uint32_t kRelativeHeightsLayerFlag = 0x2;
constexpr uint32_t kClientSelectedLayerFlag = 0x8;
constexpr uint32_t kClientNoiseLayerFlag = 0x4;
constexpr uint32_t kNoSunLayerFlag = 0x10;
constexpr uint32_t kClearSkyLayerFlag = 0x20;
constexpr uint32_t kNoSunByDayLayerFlag = 0x40;
constexpr float kNoiseScaleUnitYards = 100.0f;
constexpr uint32_t kNoGradingCurve = 0;
constexpr float kGradingCurveCodeMax = 255.0f;
constexpr float kMinimumSphereReach = 3.0f;
constexpr float kSphereFadeYards = 25.0f;
constexpr float kSphereFadeShareOfReach = 0.5f;
constexpr float kDistanceTieYards = 50.0f;
constexpr float kDistanceTieShareOfReach = 0.25f;
constexpr int kWeathers = 2;

struct Header
{
    char magic[4];
    uint32_t version;
    uint32_t lightCount;
    uint32_t paramsCount;
    uint32_t keyCount;
    uint32_t layerCount;
    uint32_t zoneLightCount;
    uint32_t zonePointCount;
    uint32_t gradingCurveCount;
    uint32_t lastCounts[2];

    uint32_t LookCount() const { return version == kFormatVersion ? lastCounts[0] : 0; }
    uint32_t BandProbeCount() const { return lastCounts[version == kFormatVersion ? 1 : 0]; }
};

constexpr size_t kHeaderWithoutLooks = sizeof(Header) - sizeof(uint32_t);

size_t HeaderSize(uint32_t version)
{
    return version == kFormatWithoutLooks ? kHeaderWithoutLooks : sizeof(Header);
}

bool ReadHeader(std::FILE* f, Header& h)
{
    h = {};
    if (std::fread(&h, kHeaderWithoutLooks, 1, f) != 1 || std::memcmp(h.magic, kFileMagic, sizeof(kFileMagic)))
        return false;
    return h.version != kFormatVersion || std::fread(&h.lastCounts[1], sizeof(h.lastCounts[1]), 1, f) == 1;
}

bool KnownFormat(uint32_t version)
{
    return version == kFormatVersion || version == kFormatWithoutLooks;
}

template <typename T>
bool ReadArray(std::FILE* f, std::vector<T>& out, uint32_t count)
{
    out.resize(count);
    return count == 0 || std::fread(out.data(), sizeof(T), count, f) == count;
}

bool FileHasSize(std::FILE* file, uint64_t expected, size_t headerSize)
{
    if (std::fseek(file, 0, SEEK_END) != 0)
        return false;
    const long size = std::ftell(file);
    return size >= 0 && static_cast<uint64_t>(size) == expected &&
           std::fseek(file, static_cast<long>(headerSize), SEEK_SET) == 0;
}

bool ContainsRange(size_t size, uint32_t first, uint32_t count)
{
    return first <= size && count <= size - first;
}

void UnpackRgb(uint32_t rgb, float* out)
{
    out[0] = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f;
    out[1] = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f;
    out[2] = static_cast<float>(rgb & 0xFF) / 255.0f;
}

void AddScaled(AuthoredLayer& acc, const AuthoredLayer& l, float w)
{
    for (int i = 0; i < 3; ++i)
    {
        acc.diffuse[i] += l.diffuse[i] * w;
        acc.emissive[i] += l.emissive[i] * w;
        acc.shadowEmissive[i] += l.shadowEmissive[i] * w;
    }
    acc.start += l.start * w;
    acc.density += l.density * w;
    acc.shadowMultiplier += l.shadowMultiplier * w;
    acc.upperDensity += l.upperDensity * w;
    acc.upperHeight += l.upperHeight * w;
    acc.lowerDensity += l.lowerDensity * w;
    acc.lowerHeight += l.lowerHeight * w;
    acc.intensity += l.intensity * w;
    acc.g += l.g * w;
    acc.strength += l.strength * w;
    acc.exponent += l.exponent * w;
    acc.sunless += l.sunless * w;
    acc.sunlessByDay += l.sunlessByDay * w;
    acc.clearSky += l.clearSky * w;
    acc.shadowed += l.shadowed * w;
    acc.relativeHeights += l.relativeHeights * w;
}

float PresentLayersMean(const AuthoredLayer* layers, int count, float AuthoredLayer::*field)
{
    float sum = 0.0f;
    int present = 0;
    for (int i = 0; i < count; ++i)
    {
        if (layers[i].density <= 0.0f)
            continue;
        sum += layers[i].*field;
        ++present;
    }
    return present > 0 ? sum / static_cast<float>(present) : 0.0f;
}

class NoiseBlend
{
public:
    void Add(const AuthoredNoise& noise, float weight)
    {
        const float noiseWeight = noise.presence * weight;
        if (noiseWeight <= 0.0f)
            return;
        m_weight += noiseWeight;
        for (int c = 0; c < 3; ++c)
            m_sum.fade[c] += noise.fade[c] * noiseWeight;
        m_sum.unmappedToggle += noise.unmappedToggle * noiseWeight;
        for (int octave = 0; octave < kAuthoredNoiseOctaves; ++octave)
        {
            const float octaveWeight = noise.octaveShare[octave] * noiseWeight;
            m_sum.octaveShare[octave] += octaveWeight;
            m_sum.tileYards[octave] += noise.tileYards[octave] * octaveWeight;
            for (int axis = 0; axis < 3; ++axis)
                m_sum.velocity[octave][axis] += noise.velocity[octave][axis] * octaveWeight;
        }
    }

    AuthoredNoise Result(float layerWeight) const
    {
        AuthoredNoise out = {};
        if (m_weight <= 0.0f || layerWeight <= 0.0f)
            return out;
        out.presence = std::min(m_weight / layerWeight, 1.0f);
        for (int c = 0; c < 3; ++c)
            out.fade[c] = m_sum.fade[c] / m_weight;
        out.unmappedToggle = m_sum.unmappedToggle / m_weight;
        for (int octave = 0; octave < kAuthoredNoiseOctaves; ++octave)
        {
            const float octaveWeight = m_sum.octaveShare[octave];
            if (octaveWeight <= 0.0f)
                continue;
            out.octaveShare[octave] = octaveWeight / m_weight;
            out.tileYards[octave] = m_sum.tileYards[octave] / octaveWeight;
            for (int axis = 0; axis < 3; ++axis)
                out.velocity[octave][axis] = m_sum.velocity[octave][axis] / octaveWeight;
        }
        return out;
    }

private:
    AuthoredNoise m_sum = {};
    float m_weight = 0.0f;
};

class LayerBlend
{
public:
    void Add(const AuthoredLayer& layer, float weight)
    {
        if (!(layer.flags & kClientSelectedLayerFlag) || layer.density <= 0.0f || weight <= 0.0f)
            return;
        AddScaled(m_sum, layer, weight);
        m_noise.Add(layer.noise, weight);
        m_presence += weight;
        if (weight > m_dominantWeight)
        {
            m_dominantWeight = weight;
            m_dominantFlags = layer.flags;
        }
    }

    AuthoredLayer Result() const
    {
        AuthoredLayer out = {};
        if (m_presence <= 0.0f)
            return out;
        AddScaled(out, m_sum, 1.0f / m_presence);
        out.density = m_sum.density;
        out.flags = m_dominantFlags;
        out.noise = m_noise.Result(m_presence);
        return out;
    }

private:
    AuthoredLayer m_sum = {};
    NoiseBlend m_noise;
    float m_presence = 0.0f;
    float m_dominantWeight = 0.0f;
    uint32_t m_dominantFlags = 0;
};

class GlowBlend
{
public:
    void Add(float glow, float presence, float weight)
    {
        const float w = presence * weight;
        if (w <= 0.0f)
            return;
        m_sum += glow * w;
        m_presence += w;
    }

    float Presence() const { return m_presence; }
    float Result() const { return m_presence > 0.0f ? m_sum / m_presence : 0.0f; }

private:
    float m_sum = 0.0f;
    float m_presence = 0.0f;
};

class DirectLightBlend
{
public:
    void Add(const float* rgb, float presence, float weight)
    {
        const float w = presence * weight;
        if (w <= 0.0f)
            return;
        for (int i = 0; i < 3; ++i)
            m_sum[i] += rgb[i] * w;
        m_presence += w;
    }

    float Presence() const { return m_presence; }

    void Result(float* rgb) const
    {
        for (int i = 0; i < 3; ++i)
            rgb[i] = m_presence > 0.0f ? m_sum[i] / m_presence : 0.0f;
    }

private:
    float m_sum[3] = {};
    float m_presence = 0.0f;
};

float SquaredDistanceToSegment(float px, float py, float ax, float ay, float bx, float by)
{
    const float ex = bx - ax;
    const float ey = by - ay;
    const float lengthSq = ex * ex + ey * ey;
    const float t = lengthSq > 0.0f ? std::clamp(((px - ax) * ex + (py - ay) * ey) / lengthSq, 0.0f, 1.0f) : 0.0f;
    const float dx = px - (ax + ex * t);
    const float dy = py - (ay + ey * t);
    return dx * dx + dy * dy;
}

float EasedWeight(float weight)
{
    const float w = std::clamp(weight, 0.0f, 1.0f);
    return w * w * (3.0f - 2.0f * w);
}

bool CrossesRayToPositiveX(float px, float py, float ax, float ay, float bx, float by)
{
    return (ay > py) != (by > py) && px < (bx - ax) * (py - ay) / (by - ay) + ax;
}
}

static_assert(sizeof(Header) == 44 && sizeof(FogBandProbe) == 12, "fogdata header and band probe");

void FogData::WaterBlend::Add(const LightLook* look, float weight)
{
    const float share = look ? look->waterPresence * weight : 0.0f;
    if (share <= 0.0f)
        return;
    float absorption[3];
    float top[3];
    float bottom[3];
    UnpackRgb(look->waterAbsorptionRgb, absorption);
    UnpackRgb(look->waterTopRgb, top);
    UnpackRgb(look->waterBottomRgb, bottom);
    for (int i = 0; i < 3; ++i)
    {
        m_sum.absorption[i] += (1.0f - std::pow(absorption[i], kDisplayGamma)) * share;
        m_sum.scatteringTop[i] += std::pow(top[i], kDisplayGamma) * share;
        m_sum.scatteringBottom[i] += std::pow(bottom[i], kDisplayGamma) * share;
    }
    m_sum.density += look->waterDensity * share;
    m_sum.share += share;
}

AuthoredWater FogData::WaterBlend::Result() const
{
    AuthoredWater out = m_sum;
    if (m_sum.share <= 0.0f)
        return out;
    for (int i = 0; i < 3; ++i)
    {
        out.absorption[i] /= m_sum.share;
        out.scatteringTop[i] /= m_sum.share;
        out.scatteringBottom[i] /= m_sum.share;
    }
    out.density /= m_sum.share;
    out.share = std::min(m_sum.share, 1.0f);
    return out;
}

void FogData::GradingBlend::Add(const GradingBlend& other, float factor)
{
    for (int i = 0; i < kGradingCurveEntries; ++i)
        curve[i] += other.curve[i] * factor;
    weight += other.weight * factor;
}

void FogData::GradingBlend::AddCurve(const GradingCurve& graded, float factor)
{
    for (int i = 0; i < kGradingCurveEntries; ++i)
        curve[i] += static_cast<float>(graded.entries[i]) / kGradingCurveCodeMax * factor;
    weight += factor;
}

void FogData::GradingBlend::Result(float* out) const
{
    const float identityWeight = std::max(1.0f - weight, 0.0f);
    for (int i = 0; i < kGradingCurveEntries; ++i)
        out[i] = curve[i] + identityWeight * static_cast<float>(i) / (kGradingCurveEntries - 1);
}

void FogData::LightBlend::Add(const Light* light, float share)
{
    if (share <= 0.0f)
        return;
    for (int i = 0; i < count; ++i)
        if (lights[i].light == light)
        {
            lights[i].weight += share;
            return;
        }
    if (count < kMaxBlendedLights)
        lights[count++] = {light, share};
}

void FogData::LightBlend::CoverWith(const Light* light, float weight)
{
    Add(light, weight * uncovered);
    uncovered *= 1.0f - weight;
}

void FogData::LightBlend::CoverWithSpheres(const std::vector<Sphere>& spheres)
{
    std::vector<float> shares;
    float total = 0.0f;
    float open = 1.0f;
    for (const Sphere& sphere : spheres)
    {
        float share = sphere.weight;
        for (const Sphere& other : spheres)
            if (&other != &sphere)
                share *= 1.0f - other.weight * ShareOverSphere(other, sphere);
        shares.push_back(share);
        total += share;
        open *= 1.0f - sphere.weight;
    }
    if (total <= 0.0f)
        return;
    const float covered = uncovered * (1.0f - open);
    for (size_t i = 0; i < spheres.size(); ++i)
        Add(spheres[i].light, shares[i] / total * covered);
    uncovered -= covered;
}

bool FogData::Load(const std::string& path)
{
    m_lights.clear();
    m_params.clear();
    m_keys.clear();
    m_layers.clear();
    m_zoneLights.clear();
    m_zonePoints.clear();
    m_gradingCurves.clear();
    m_looks.clear();
    m_bandProbes.clear();
    m_path = path;
    m_zonesByIdentity.clear();
    m_mapsWithFog.clear();
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
    {
        VF_LOG_INFO("no Classic fog data at %s; derived layers only", path.c_str());
        return false;
    }
    Header h = {};
    bool ok = ReadHeader(f, h);
    if (ok && !KnownFormat(h.version))
    {
        std::fclose(f);
        VF_LOG_ERROR("Classic fog data %s is format %u, but this build reads formats %u and %u; regenerate it with "
                     "tools/convert_forever_fog_bake.py; derived layers only",
                     path.c_str(), h.version, kFormatWithoutLooks, kFormatVersion);
        return false;
    }
    const uint64_t expectedSize = HeaderSize(h.version) + static_cast<uint64_t>(h.lightCount) * sizeof(Light) +
                                  static_cast<uint64_t>(h.paramsCount) * sizeof(Params) +
                                  static_cast<uint64_t>(h.keyCount) * sizeof(Key) +
                                  static_cast<uint64_t>(h.layerCount) * sizeof(Layer) +
                                  static_cast<uint64_t>(h.zoneLightCount) * sizeof(ZoneLight) +
                                  static_cast<uint64_t>(h.zonePointCount) * sizeof(ZonePoint) +
                                  static_cast<uint64_t>(h.gradingCurveCount) * sizeof(GradingCurve) +
                                  static_cast<uint64_t>(h.LookCount()) * sizeof(LightLook) +
                                  static_cast<uint64_t>(h.BandProbeCount()) * sizeof(FogBandProbe);
    ok = ok && FileHasSize(f, expectedSize, HeaderSize(h.version)) && ReadArray(f, m_lights, h.lightCount) &&
              ReadArray(f, m_params, h.paramsCount) && ReadArray(f, m_keys, h.keyCount) &&
              ReadArray(f, m_layers, h.layerCount) && ReadArray(f, m_zoneLights, h.zoneLightCount) &&
              ReadArray(f, m_zonePoints, h.zonePointCount) && ReadArray(f, m_gradingCurves, h.gradingCurveCount) &&
              ReadArray(f, m_looks, h.LookCount()) && ReadArray(f, m_bandProbes, h.BandProbeCount());
    std::fclose(f);
    ok = ok && ValidateRecords() && BuildZoneOutlines();
    if (!ok)
    {
        VF_LOG_ERROR("Classic fog data %s is invalid; derived layers only", path.c_str());
        m_lights.clear();
        m_zonesByIdentity.clear();
        return false;
    }
    CollectMapsWithFog();
    VF_LOG_INFO("Classic fog data: %u lights, %u light params, %u keys, %u layers, %u zone lights, %u grading curves, "
                "%u light params with their own contrast or water, %u band probes",
                h.lightCount, h.paramsCount, h.keyCount, h.layerCount, h.zoneLightCount, h.gradingCurveCount,
                h.LookCount(), h.BandProbeCount());
    return true;
}

bool FogData::ValidateRecords() const
{
    for (const Params& params : m_params)
        if (!ContainsRange(m_keys.size(), params.firstKey, params.keyCount))
            return false;
    for (const Key& key : m_keys)
        if (!ContainsRange(m_layers.size(), key.firstLayer, key.layerCount) ||
            key.halfMinuteOfDay >= kHalfMinutesPerDay || key.gradingCurve > m_gradingCurves.size())
            return false;
    for (const FogBandProbe& probe : m_bandProbes)
        if (probe.keyIndex >= kBandKeys)
            return false;
    return true;
}

bool FogData::BuildZoneOutlines()
{
    m_zonesByIdentity.clear();
    for (const ZoneLight& zone : m_zoneLights)
    {
        const Light* light = FindLight(zone.lightId);
        if (!light || zone.pointCount < kMinimumOutlinePoints ||
            !ContainsRange(m_zonePoints.size(), zone.firstPoint, zone.pointCount))
            return false;
        m_zonesByIdentity.push_back({&zone, light});
    }
    std::stable_sort(m_zonesByIdentity.begin(), m_zonesByIdentity.end(),
                     [](const ZoneOutline& a, const ZoneOutline& b) { return a.zone->id < b.zone->id; });
    return true;
}

float FogData::ZoneWeight(const ZoneLight& zone, const float* position) const
{
    const ZonePoint* points = &m_zonePoints[zone.firstPoint];
    bool inside = false;
    float nearestEdgeSq = std::numeric_limits<float>::max();
    for (uint32_t i = 0, j = zone.pointCount - 1; i < zone.pointCount; j = i++)
    {
        const ZonePoint& a = points[j];
        const ZonePoint& b = points[i];
        if (CrossesRayToPositiveX(position[0], position[1], a.x, a.y, b.x, b.y))
            inside = !inside;
        nearestEdgeSq =
            std::min(nearestEdgeSq, SquaredDistanceToSegment(position[0], position[1], a.x, a.y, b.x, b.y));
    }
    const float edgeDistance = std::sqrt(nearestEdgeSq);
    const float depthInOutline = inside ? edgeDistance : -edgeDistance;
    const float depthInHeights = std::min(position[2] - zone.zMin, zone.zMax - position[2]);
    const float depth = std::min(depthInOutline, depthInHeights);
    return EasedWeight((depth + kZoneLightEdgeReach) / (2.0f * kZoneLightEdgeReach));
}

bool FogData::IsMapWide(const Light& light)
{
    return light.position[0] == 0.0f && light.position[1] == 0.0f && light.position[2] == 0.0f;
}

float FogData::DistanceTo(const Light& light, const float* position)
{
    const float dx = position[0] - light.position[0];
    const float dy = position[1] - light.position[1];
    const float dz = position[2] - light.position[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

float FogData::SphereWeight(const Light& light, float distance)
{
    const float shortestFade = std::min(kSphereFadeYards, light.falloffEnd * kSphereFadeShareOfReach);
    const float fade = std::max(light.falloffEnd - light.falloffStart, shortestFade);
    return EasedWeight((light.falloffEnd - distance) / fade);
}

float FogData::ShareOverSphere(const Sphere& sphere, const Sphere& under)
{
    const float smallerReach = std::min(sphere.light->falloffEnd, under.light->falloffEnd);
    const float tie = std::min(kDistanceTieYards, smallerReach * kDistanceTieShareOfReach);
    return EasedWeight(0.5f + 0.5f * (under.distance - sphere.distance) / tie);
}

std::vector<FogData::Sphere> FogData::SpheresAround(int mapId, const float* position) const
{
    std::vector<Sphere> spheres;
    for (const Light& light : m_lights)
    {
        if (light.mapId != mapId || IsMapWide(light) || light.falloffEnd < kMinimumSphereReach)
            continue;
        const float distance = DistanceTo(light, position);
        const float weight = SphereWeight(light, distance);
        if (weight > 0.0f)
            spheres.push_back({&light, distance, weight});
    }
    std::stable_sort(spheres.begin(), spheres.end(),
                     [](const Sphere& a, const Sphere& b) { return a.distance < b.distance; });
    if (spheres.size() > kMaxSphereLights)
        spheres.resize(kMaxSphereLights);
    return spheres;
}

const FogData::Light* FogData::MapWideLight(int mapId) const
{
    for (const Light& light : m_lights)
        if (light.mapId == mapId && IsMapWide(light))
            return &light;
    return nullptr;
}

const FogData::Light* FogData::FindLight(uint32_t id) const
{
    for (const Light& light : m_lights)
        if (light.id == id)
            return &light;
    return nullptr;
}

const FogData::Params* FogData::FindParams(uint32_t id) const
{
    auto it = std::lower_bound(m_params.begin(), m_params.end(), id,
                               [](const Params& p, uint32_t v) { return p.id < v; });
    return it != m_params.end() && it->id == id ? &*it : nullptr;
}

const FogData::LightLook* FogData::FindLook(uint32_t paramsId) const
{
    auto it = std::lower_bound(m_looks.begin(), m_looks.end(), paramsId,
                               [](const LightLook& look, uint32_t v) { return look.paramsId < v; });
    return it != m_looks.end() && it->paramsId == paramsId ? &*it : nullptr;
}

const FogData::LightLook* FogData::PictureLook(const Light& light, const LightParamsSelection& selection) const
{
    const int effect = selection.screenEffectSlot;
    const bool forced = effect >= 0 && effect < kLightParamsSlots && light.paramsBySlot[effect] != 0;
    return FindLook(light.paramsBySlot[forced ? effect : kClearSlot]);
}

FogData::ConditionFog FogData::InterpolateKeys(const Params& params, float halfMinuteOfDay) const
{
    ConditionFog fog = {};
    const uint32_t count = params.keyCount;
    if (count == 0)
        return fog;
    const Key* keys = &m_keys[params.firstKey];

    uint32_t next = 0;
    while (next < count && keys[next].halfMinuteOfDay <= halfMinuteOfDay)
        ++next;
    const uint32_t prev = next == 0 ? count - 1 : next - 1;
    next = next == count ? 0 : next;
    float prevTime = keys[prev].halfMinuteOfDay;
    float nextTime = keys[next].halfMinuteOfDay;
    if (prevTime > halfMinuteOfDay)
        prevTime -= kHalfMinutesPerDay;
    if (nextTime < halfMinuteOfDay || (nextTime == prevTime && count > 1))
        nextTime += kHalfMinutesPerDay;
    const float fraction =
        nextTime > prevTime ? std::clamp((halfMinuteOfDay - prevTime) / (nextTime - prevTime), 0.0f, 1.0f) : 0.0f;

    const Key& a = keys[prev];
    const Key& b = keys[next];
    fog.layerCount = std::min<int>(std::max(a.layerCount, b.layerCount), kMaxAuthoredLayers);
    for (int i = 0; i < fog.layerCount; ++i)
    {
        LayerBlend blend;
        if (i < a.layerCount)
            blend.Add(Unpack(m_layers[a.firstLayer + i]), 1.0f - fraction);
        if (i < b.layerCount)
            blend.Add(Unpack(m_layers[b.firstLayer + i]), fraction);
        fog.layers[i] = blend.Result();
    }
    float directA[3];
    float directB[3];
    UnpackRgb(a.directRgb, directA);
    UnpackRgb(b.directRgb, directB);
    for (int i = 0; i < 3; ++i)
        fog.directLight[i] = directA[i] + (directB[i] - directA[i]) * fraction;
    fog.directLightPresence = 1.0f;
    return fog;
}

FogData::GradingBlend FogData::InterpolateGrading(const Params& params, float halfMinuteOfDay) const
{
    GradingBlend grading = {};
    const Key* first = nullptr;
    const Key* last = nullptr;
    const Key* previous = nullptr;
    const Key* next = nullptr;
    for (uint32_t i = 0; i < params.keyCount; ++i)
    {
        const Key& key = m_keys[params.firstKey + i];
        if (key.gradingCurve == kNoGradingCurve)
            continue;
        first = first ? first : &key;
        last = &key;
        if (key.halfMinuteOfDay <= halfMinuteOfDay)
            previous = &key;
        else if (!next)
            next = &key;
    }
    if (!first)
        return grading;
    const float previousTime = previous ? previous->halfMinuteOfDay : last->halfMinuteOfDay - kHalfMinutesPerDay;
    const float nextTime = next ? next->halfMinuteOfDay : first->halfMinuteOfDay + kHalfMinutesPerDay;
    previous = previous ? previous : last;
    next = next ? next : first;
    const float fraction =
        nextTime > previousTime ? std::clamp((halfMinuteOfDay - previousTime) / (nextTime - previousTime), 0.0f, 1.0f)
                                : 0.0f;
    grading.AddCurve(m_gradingCurves[previous->gradingCurve - 1], 1.0f - fraction);
    grading.AddCurve(m_gradingCurves[next->gradingCurve - 1], fraction);
    return grading;
}

bool FogData::HasFogKeys(const Params& params) const
{
    const auto firstKey = m_keys.begin() + params.firstKey;
    return std::any_of(firstKey, firstKey + params.keyCount, [](const Key& key) { return key.layerCount > 0; });
}

FogData::ConditionFog FogData::ParamsCondition(const Params* params, float halfMinuteOfDay) const
{
    if (!params)
        return ConditionFog{};
    ConditionFog condition = InterpolateKeys(*params, halfMinuteOfDay);
    condition.hasFog = HasFogKeys(*params);
    condition.glow = params->glow;
    condition.glowPresence = 1.0f;
    condition.look = FindLook(params->id);
    condition.grading = InterpolateGrading(*params, halfMinuteOfDay);
    return condition;
}

AuthoredLayer FogData::Unpack(const Layer& layer)
{
    AuthoredLayer out = {};
    UnpackRgb(layer.diffuseRgb, out.diffuse);
    UnpackRgb(layer.emissiveRgb, out.emissive);
    UnpackRgb(layer.shadowEmissiveRgb, out.shadowEmissive);
    out.start = layer.start;
    out.density = layer.density;
    out.shadowMultiplier = layer.shadowMultiplier;
    out.upperDensity = layer.upperDensity;
    out.upperHeight = layer.upperHeight;
    out.lowerDensity = layer.lowerDensity;
    out.lowerHeight = layer.lowerHeight;
    out.intensity = layer.intensity;
    out.g = layer.g;
    out.strength = layer.strength;
    out.exponent = layer.exponent;
    out.sunless = layer.flags & kNoSunLayerFlag ? 1.0f : 0.0f;
    out.sunlessByDay = layer.flags & kNoSunByDayLayerFlag ? 1.0f : 0.0f;
    out.clearSky = layer.flags & kClearSkyLayerFlag ? 1.0f : 0.0f;
    out.shadowed = layer.flags & kShadowedLayerFlag ? 1.0f : 0.0f;
    out.relativeHeights = layer.flags & kRelativeHeightsLayerFlag ? 1.0f : 0.0f;
    out.flags = layer.flags;
    out.noise = UnpackNoise(layer);
    return out;
}

AuthoredNoise FogData::UnpackNoise(const Layer& layer)
{
    AuthoredNoise noise = {};
    bool anyOctave = false;
    for (int octave = 0; octave < kAuthoredNoiseOctaves; ++octave)
    {
        const float tile = layer.noiseTilesInHundredYards[octave] * kNoiseScaleUnitYards;
        if (tile <= 0.0f)
            continue;
        anyOctave = true;
        noise.octaveShare[octave] = 1.0f;
        noise.tileYards[octave] = tile;
        for (int axis = 0; axis < 3; ++axis)
            noise.velocity[octave][axis] = layer.noiseDirections[octave][axis] * layer.noiseSpeeds[octave];
    }
    noise.presence = (layer.flags & kClientNoiseLayerFlag) && anyOctave ? 1.0f : 0.0f;
    UnpackRgb(layer.noiseFadeRgb, noise.fade);
    noise.unmappedToggle = layer.unmappedToggle;
    return noise;
}

void FogData::FillMissingFog(const ConditionFog& source, ConditionFog& fog)
{
    if (fog.hasFog)
        return;
    fog.hasFog = source.hasFog;
    fog.layerCount = source.layerCount;
    std::copy(std::begin(source.layers), std::end(source.layers), std::begin(fog.layers));
}

FogData::WeatherFog FogData::MapWideFog(int mapId, float halfMinuteOfDay, const LightParamsSelection& selection) const
{
    const Light* mapWide = MapWideLight(mapId);
    return mapWide ? LightWeatherFog(*mapWide, halfMinuteOfDay, selection) : WeatherFog{};
}

FogData::WeatherFog FogData::LightWeatherFog(const Light& light, float halfMinuteOfDay,
                                             const LightParamsSelection& selection) const
{
    WeatherFog fog = {};
    const int effectSlot = selection.screenEffectSlot;
    if (effectSlot >= 0 && effectSlot < kLightParamsSlots && light.paramsBySlot[effectSlot] != 0)
    {
        fog.clear = ParamsCondition(FindParams(light.paramsBySlot[effectSlot]), halfMinuteOfDay);
        return fog;
    }
    const int clearSlot = selection.underWater ? kClearUnderWaterSlot : kClearSlot;
    const int stormSlot = selection.underWater ? kStormUnderWaterSlot : kStormSlot;
    fog.clear = ParamsCondition(FindParams(light.paramsBySlot[clearSlot]), halfMinuteOfDay);
    const float storm = std::clamp(selection.stormBlend, 0.0f, 1.0f);
    if (storm <= 0.0f || light.paramsBySlot[stormSlot] == 0)
        return fog;
    fog.storm = ParamsCondition(FindParams(light.paramsBySlot[stormSlot]), halfMinuteOfDay);
    fog.stormShare = storm;
    return fog;
}

FogData::LightBlend FogData::BlendLights(int mapId, const float* position) const
{
    Contribution zones[kMaxZoneLightNesting] = {};
    int zoneCount = 0;
    for (const ZoneOutline& outline : m_zonesByIdentity)
    {
        if (outline.zone->mapId != mapId || zoneCount == kMaxZoneLightNesting)
            continue;
        const float weight = ZoneWeight(*outline.zone, position);
        if (weight > 0.0f)
            zones[zoneCount++] = {outline.light, weight};
    }

    LightBlend blend = {};
    blend.uncovered = 1.0f;
    blend.CoverWithSpheres(SpheresAround(mapId, position));
    for (int i = zoneCount - 1; i >= 0; --i)
        blend.CoverWith(zones[i].light, zones[i].weight);
    if (const Light* mapWide = MapWideLight(mapId))
        blend.CoverWith(mapWide, 1.0f);
    return blend;
}

bool FogData::Resolve(int mapId, const float* position, float dayFraction, const LightParamsSelection& selection,
                      AuthoredFog& out) const
{
    std::memset(&out, 0, sizeof(out));
    GradingBlend{}.Result(out.gradingCurve);
    if (m_lights.empty() || mapId < 0)
        return false;

    const LightBlend blend = BlendLights(mapId, position);
    for (int i = 0; i < blend.count; ++i)
        out.coverage += blend.lights[i].weight;
    if (out.coverage <= 0.0f)
        return false;
    const bool classicFog = std::binary_search(m_mapsWithFog.begin(), m_mapsWithFog.end(), mapId) &&
                            out.coverage >= kMinimumClassicCoverage;

    const float halfMinuteOfDay = std::fmod(std::max(dayFraction, 0.0f), 1.0f) * kHalfMinutesPerDay;
    const WeatherFog waterOfTheMap =
        selection.underWater ? MapWideFog(mapId, halfMinuteOfDay, selection) : WeatherFog{};
    std::vector<WeatherFog> fogs(blend.count);
    LayerShare shares[kMaxAuthoredLayers][kWeathers * kMaxBlendedLights];
    int shareCounts[kMaxAuthoredLayers] = {};
    DirectLightBlend directLight;
    GlowBlend glow;
    GradingBlend grading = {};
    WaterBlend water;
    for (int i = 0; i < blend.count; ++i)
    {
        const Light& light = *blend.lights[i].light;
        const float weight = blend.lights[i].weight / out.coverage;
        out.lightIds[out.lightCount] = light.id;
        out.lightWeights[out.lightCount] = weight;
        ++out.lightCount;
        if (const LightLook* picture = PictureLook(light, selection))
        {
            out.contrast += picture->contrast * weight;
            out.saturation += picture->saturation * weight;
        }
        WeatherFog& fog = fogs[i];
        fog = LightWeatherFog(light, halfMinuteOfDay, selection);
        FillMissingFog(waterOfTheMap.clear, fog.clear);
        FillMissingFog(fog.clear, fog.storm);
        const std::pair<const ConditionFog*, float> weathers[kWeathers] = {{&fog.clear, 1.0f - fog.stormShare},
                                                                          {&fog.storm, fog.stormShare}};
        for (const auto& [condition, weatherShare] : weathers)
        {
            const float share = weight * weatherShare;
            if (share <= 0.0f)
                continue;
            glow.Add(condition->glow, condition->glowPresence, share);
            grading.Add(condition->grading, share);
            water.Add(condition->look, share);
            if (!classicFog)
                continue;
            directLight.Add(condition->directLight, condition->directLightPresence, share);
            const AuthoredLayer* layers = condition->layers;
            out.sunless += PresentLayersMean(layers, condition->layerCount, &AuthoredLayer::sunless) * share;
            out.sunlessByDay += PresentLayersMean(layers, condition->layerCount, &AuthoredLayer::sunlessByDay) * share;
            out.clearSky += PresentLayersMean(layers, condition->layerCount, &AuthoredLayer::clearSky) * share;
            for (int j = 0; j < condition->layerCount; ++j)
                shares[j][shareCounts[j]++] = {&layers[j], share};
            out.layerCount = std::max(out.layerCount, condition->layerCount);
        }
    }
    for (int j = 0; j < out.layerCount; ++j)
        out.layers[j] = FoldLayers(shares[j], shareCounts[j], position[2]);
    out.hasClassicDirectLight = directLight.Presence() > 0.0f;
    directLight.Result(out.classicDirectLight);
    out.hasGlow = glow.Presence() > 0.0f;
    out.glow = glow.Result();
    out.hasGradingCurve = grading.weight > 0.0f;
    grading.Result(out.gradingCurve);
    out.water = water.Result();
    return classicFog;
}

bool FogData::HasFogInAnySlot(const Light& light) const
{
    for (uint32_t id : light.paramsBySlot)
    {
        const Params* params = id != 0 ? FindParams(id) : nullptr;
        if (params && HasFogKeys(*params))
            return true;
    }
    return false;
}

void FogData::CollectMapsWithFog()
{
    m_mapsWithFog.clear();
    for (const Light& light : m_lights)
        if (HasFogInAnySlot(light))
            m_mapsWithFog.push_back(light.mapId);
    std::sort(m_mapsWithFog.begin(), m_mapsWithFog.end());
    m_mapsWithFog.erase(std::unique(m_mapsWithFog.begin(), m_mapsWithFog.end()), m_mapsWithFog.end());
}

FogData& GlobalFogData()
{
    static FogData data;
    return data;
}

bool ReadFogBandProbes(const std::string& path, std::vector<FogBandProbe>& probes)
{
    probes.clear();
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    Header h = {};
    bool ok = ReadHeader(f, h) && KnownFormat(h.version) && h.BandProbeCount() <= kMaxBandProbes &&
              std::fseek(f, -static_cast<long>(h.BandProbeCount() * sizeof(FogBandProbe)), SEEK_END) == 0 &&
              ReadArray(f, probes, h.BandProbeCount());
    std::fclose(f);
    if (!ok)
        probes.clear();
    return ok;
}

bool CountsInLoggedBlend(float weight)
{
    return weight >= kMinLoggedLightWeight;
}

uint32_t BlendSetSignature(const AuthoredFog& fog)
{
    uint32_t signature = 0;
    for (int i = 0; i < fog.lightCount; ++i)
        if (CountsInLoggedBlend(fog.lightWeights[i]))
            signature = signature * 31u + fog.lightIds[i];
    return signature;
}
