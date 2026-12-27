#include "fog_volumes.h"

#include "log.h"
#include "noise_volume.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <utility>

namespace
{
constexpr char kFileMagic[4] = {'V', 'F', 'V', '1'};
constexpr uint32_t kFormatVersion = 1;
constexpr long kMaxFileBytes = 4L * 1024 * 1024;
constexpr float kMinSide = 0.1f;
constexpr float kMinFade = 1.0e-5f;
constexpr float kDisplayGamma = 2.2f;
constexpr int kSnapCells = 8;
constexpr float kSamplesAcrossVolume = 4.0f;
constexpr int kMaxSamplesPerCellSide = 4;
constexpr int kNoiseSamples = 4096;
constexpr uint32_t kNoiseSampleStride = 9973;
constexpr uint32_t kSecondOctaveShift = 131101;
constexpr double kNoiseHandoverSeconds = 1.0;
constexpr float kLeaderMargin = 20.0f;
constexpr float kRebakeAfterYards = 4.0f;
constexpr float kRebakeAfterColourChange = 0.004f;
constexpr float kDaylight = 0.36f;
constexpr float kDirectShareOfDaylight = 0.5f;
constexpr float kDarkestDaylight = 0.12f;
constexpr float kLuminanceWeights[3] = {0.2126f, 0.7152f, 0.0722f};

struct Header
{
    char magic[4];
    uint32_t version;
    uint32_t fileSize;
    uint32_t volumeCount;
};

static_assert(sizeof(Header) == 16 && sizeof(FogVolume) == 144, "layout of tools/convert_forever_fog_volumes.py");

float Saturate(float value)
{
    return std::clamp(value, 0.0f, 1.0f);
}

float Luminance(const float* rgb)
{
    return rgb[0] * kLuminanceWeights[0] + rgb[1] * kLuminanceWeights[1] + rgb[2] * kLuminanceWeights[2];
}

float Distance(const float* a, const float* b)
{
    float squared = 0.0f;
    for (int k = 0; k < 3; ++k)
        squared += (a[k] - b[k]) * (a[k] - b[k]);
    return std::sqrt(squared);
}

void BoxAxes(const FogVolume& volume, float axes[3][3])
{
    const float x = volume.rotation[0];
    const float y = volume.rotation[1];
    const float z = volume.rotation[2];
    const float w = volume.rotation[3];
    const float rows[3][3] = {
        {1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + w * z), 2.0f * (x * z - w * y)},
        {2.0f * (x * y - w * z), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + w * x)},
        {2.0f * (x * z + w * y), 2.0f * (y * z - w * x), 1.0f - 2.0f * (x * x + y * y)},
    };
    std::memcpy(axes, rows, sizeof(rows));
}

void Bounds(const FogVolume& volume, const float axes[3][3], float* low, float* high)
{
    for (int k = 0; k < 3; ++k)
    {
        const float reach = 0.5f * (std::fabs(axes[0][k]) * volume.size[0] + std::fabs(axes[1][k]) * volume.size[1] +
                                    std::fabs(axes[2][k]) * volume.size[2]);
        low[k] = volume.centre[k] - reach;
        high[k] = volume.centre[k] + reach;
    }
}

float DistanceToBounds(const float* low, const float* high, const float* position)
{
    float squared = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        const float outside = std::clamp(position[k], low[k], high[k]) - position[k];
        squared += outside * outside;
    }
    return std::sqrt(squared);
}

float DistanceToFarthestCorner(const float* low, const float* high, const float* position)
{
    float squared = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        const float reach = std::max(std::fabs(low[k] - position[k]), std::fabs(high[k] - position[k]));
        squared += reach * reach;
    }
    return std::sqrt(squared);
}

float DepthInsideEllipsoid(const FogVolume& volume, const float* fractionOfSize)
{
    float unitSquared = 0.0f;
    float gradientSquared = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        const float unit = 2.0f * fractionOfSize[k];
        const float gradient = 2.0f * unit / volume.size[k];
        unitSquared += unit * unit;
        gradientSquared += gradient * gradient;
    }
    if (gradientSquared <= 0.0f)
        return 0.5f * std::min(volume.size[0], std::min(volume.size[1], volume.size[2]));
    const float unitLength = std::sqrt(unitSquared);
    return unitLength * (1.0f - unitLength) / std::sqrt(gradientSquared);
}

float RampedPower(float base, float exponent)
{
    return exponent == 1.0f ? base : std::pow(base, exponent);
}

float DensityAt(const FogVolume& volume, const float axes[3][3], const float* position, const float* camera)
{
    float fraction[3];
    float unitSquared = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        fraction[k] = ((position[0] - volume.centre[0]) * axes[k][0] + (position[1] - volume.centre[1]) * axes[k][1] +
                       (position[2] - volume.centre[2]) * axes[k][2]) /
                      volume.size[k];
        unitSquared += fraction[k] * fraction[k];
    }
    if (unitSquared >= 0.25f)
        return 0.0f;
    const float largestSide = std::max(volume.size[0], std::max(volume.size[1], volume.size[2]));
    const float fadeYards = std::max(0.5f * largestSide * volume.edgeFade, kMinFade);
    const float edge = RampedPower(Saturate(DepthInsideEllipsoid(volume, fraction) / fadeYards), volume.edgeExponent);
    const float heightSpan = volume.heightHigh - volume.heightLow;
    const float climbed = (0.5f * (fraction[2] + 1.0f) - volume.heightLow) /
                          (std::fabs(heightSpan) > kMinFade ? heightSpan : kMinFade);
    const float height = RampedPower(1.0f - Saturate(climbed), volume.heightExponent);
    const float distance = Distance(position, camera);
    const float nearFade = std::max(volume.nearFade, kMinFade);
    const float farFade = std::max(volume.farFade, kMinFade);
    const float nearShare =
        volume.nearDensity +
        (1.0f - volume.nearDensity) *
            Saturate((distance - (std::max(volume.nearDistance, 0.0f) - nearFade)) / nearFade);
    const float farShare =
        1.0f + (volume.farDensity - 1.0f) * Saturate((distance - (volume.farDistance - farFade)) / farFade);
    return volume.density * edge * height * nearShare * farShare;
}

float NoiseTexel(uint32_t index)
{
    constexpr uint32_t side = kAuthoredNoiseSize;
    return AuthoredNoiseTexel(index % side, (index / side) % side, (index / (side * side)) % side) / 255.0f;
}

FogGridPlace PlaceAround(const float* camera, float cellYards)
{
    FogGridPlace place = {{}, cellYards};
    const float snap = cellYards * kSnapCells;
    const float extents[3] = {kFogGridSide * cellYards, kFogGridSide * cellYards, kFogGridLevels * cellYards};
    for (int k = 0; k < 3; ++k)
        place.origin[k] = std::floor((camera[k] - 0.5f * extents[k]) / snap + 0.5f) * snap;
    return place;
}

int SamplesPerCellSide(float cellYards, float low, float high)
{
    const float spacing = std::max((high - low) / kSamplesAcrossVolume, kMinFade);
    return std::clamp(static_cast<int>(std::ceil(cellYards / spacing)), 1, kMaxSamplesPerCellSide);
}

double SecondsNow()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool Finite(const FogVolume& volume)
{
    float values[(sizeof(FogVolume) - offsetof(FogVolume, centre)) / sizeof(float)];
    std::memcpy(values, reinterpret_cast<const uint8_t*>(&volume) + offsetof(FogVolume, centre), sizeof(values));
    return std::all_of(std::begin(values), std::end(values), [](float value) { return std::isfinite(value); });
}
}

const char* FogVolumeData::Parse(const uint8_t* bytes, size_t size)
{
    Header header;
    if (!bytes || size < sizeof(header))
        return "shorter than its header";
    std::memcpy(&header, bytes, sizeof(header));
    if (std::memcmp(header.magic, kFileMagic, sizeof(kFileMagic)) != 0)
        return "not a fog volume file";
    if (header.version != kFormatVersion)
        return "unsupported format version";
    if (header.fileSize != size || header.volumeCount == 0 ||
        sizeof(Header) + uint64_t{header.volumeCount} * sizeof(FogVolume) != size)
        return "truncated or padded";
    m_volumes.resize(header.volumeCount);
    std::memcpy(m_volumes.data(), bytes + sizeof(Header), m_volumes.size() * sizeof(FogVolume));
    for (const FogVolume& volume : m_volumes)
        if (!Finite(volume) || std::min(volume.size[0], std::min(volume.size[1], volume.size[2])) < kMinSide)
            return "a volume without a size or with a value that is no number";
    return nullptr;
}

bool FogVolumeData::LoadFromMemory(const uint8_t* bytes, size_t size)
{
    if (const char* problem = Parse(bytes, size))
    {
        Clear();
        VF_LOG_ERROR("fog volume data rejected: %s; places keep no fog of their own", problem);
        return false;
    }
    VF_LOG_INFO("fog volume data: %u volumes, %u bytes", static_cast<unsigned>(m_volumes.size()),
                static_cast<unsigned>(size));
    return true;
}

bool FogVolumeData::Load(const std::string& path)
{
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file)
    {
        Clear();
        VF_LOG_INFO("no fog volume data at %s; places keep no fog of their own", path.c_str());
        return false;
    }
    std::vector<uint8_t> bytes;
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size > 0 && size <= kMaxFileBytes)
        bytes.resize(static_cast<size_t>(size));
    const size_t read = bytes.empty() ? 0 : std::fread(bytes.data(), 1, bytes.size(), file);
    std::fclose(file);
    return LoadFromMemory(bytes.data(), read);
}

void FogVolumeData::Clear()
{
    m_volumes.clear();
}

FogVolumeData& GlobalFogVolumes()
{
    static FogVolumeData data;
    return data;
}

float FogVolumeDensity(const FogVolume& volume, const float* position, const float* camera)
{
    float axes[3][3];
    BoxAxes(volume, axes);
    return DensityAt(volume, axes, position, camera);
}

float FogVolumeNoiseShape(float contrast)
{
    constexpr float kSteepest = 1000.0f;
    return contrast == 2.0f ? kSteepest : (contrast - 1.0f) / (2.0f - contrast);
}

float FogVolumeNoiseCurve(float noise, float pivot, float shape)
{
    const bool below = noise < pivot;
    const float x = below ? noise : 1.0f - noise;
    const float reach = (below ? pivot : 1.0f - pivot) * shape + x;
    const float denominator = reach >= 0.0f ? std::max(reach, kMinFade) : std::min(reach, -kMinFade);
    const float curve = x * x * (shape + 1.0f) / denominator;
    return Saturate(below ? curve : 1.0f - curve);
}

float FogVolumeMeanNoise(const FogVolume& volume)
{
    if (volume.noisy <= 0.0f)
        return 1.0f;
    static std::map<std::pair<float, float>, float> means;
    const std::pair<float, float> key = {volume.noisePivot, volume.noiseContrast};
    const auto known = means.find(key);
    if (known != means.end())
        return known->second;
    const float shape = FogVolumeNoiseShape(volume.noiseContrast);
    double sum = 0.0;
    for (uint32_t i = 0; i < kNoiseSamples; ++i)
    {
        const uint32_t first = i * kNoiseSampleStride;
        const float noise = 0.5f * (NoiseTexel(first) + NoiseTexel(first * 3 + kSecondOctaveShift));
        sum += FogVolumeNoiseCurve(noise, Saturate(volume.noisePivot), shape);
    }
    const float mean = std::max(static_cast<float>(sum / kNoiseSamples), 0.01f);
    means[key] = mean;
    return mean;
}

float DistanceToFogVolume(const FogVolume& volume, const float* position)
{
    float axes[3][3];
    float low[3];
    float high[3];
    BoxAxes(volume, axes);
    Bounds(volume, axes, low, high);
    return DistanceToBounds(low, high, position);
}

float FogVolumeDaylight(const float* linearAmbient, const float* linearDirect)
{
    const float light = Luminance(linearAmbient) + kDirectShareOfDaylight * Luminance(linearDirect);
    return std::clamp(light / kDaylight, kDarkestDaylight, 1.0f);
}

uint16_t HalfFromFloat(float value)
{
    constexpr float kLargestHalf = 65504.0f;
    constexpr float kSmallestNormalHalf = 6.103515625e-5f;
    constexpr float kSubnormalSteps = 16777216.0f;
    const float positive = std::clamp(value, 0.0f, kLargestHalf);
    if (positive < kSmallestNormalHalf)
        return static_cast<uint16_t>(positive * kSubnormalSteps + 0.5f);
    uint32_t bits;
    std::memcpy(&bits, &positive, sizeof(bits));
    return static_cast<uint16_t>(std::min((bits + 0x1000u - 0x38000000u) >> 13, 0x7BFFu));
}

float FloatFromHalf(uint16_t half)
{
    const uint32_t exponent = (half >> 10) & 0x1Fu;
    const float fraction = static_cast<float>(half & 0x3FFu) / 1024.0f;
    return exponent == 0 ? std::ldexp(fraction, -14) : std::ldexp(1.0f + fraction, static_cast<int>(exponent) - 15);
}

void FogVolumeBaker::Forget()
{
    m_bakes = false;
    m_grid = {};
    ++m_revision;
}

void FogVolumeBaker::Begin(const std::vector<FogVolume>& volumes, const FogVolumeScene& scene)
{
    m_scene = scene;
    std::memcpy(m_baking.camera, scene.camera, sizeof(m_baking.camera));
    m_placed.clear();
    m_nextSlice = 0;
    m_baking.volumeCount = 0;
    m_baking.nearestYards = 0.0f;
    m_baking.farthestYards = 0.0f;
    for (int grid = 0; grid < kFogGridCount; ++grid)
        m_baking.places[grid] = PlaceAround(scene.camera, kFogGridCellYards[grid]);
    const FogGridPlace& widest = m_baking.places[kFogGridCount - 1];
    const float widestExtents[3] = {kFogGridSide * widest.cellYards, kFogGridSide * widest.cellYards,
                                    kFogGridLevels * widest.cellYards};
    for (const FogVolume& volume : volumes)
    {
        if (volume.mapId != scene.mapId)
            continue;
        PlacedVolume placed = {volume};
        BoxAxes(volume, placed.axes);
        Bounds(volume, placed.axes, placed.low, placed.high);
        const float distance = DistanceToBounds(placed.low, placed.high, scene.camera);
        bool reached = distance < volume.farDistance || volume.farDensity > 0.0f;
        for (int k = 0; k < 3; ++k)
            reached = reached && placed.high[k] > widest.origin[k] &&
                      placed.low[k] < widest.origin[k] + widestExtents[k];
        if (!reached)
            continue;
        for (int c = 0; c < 3; ++c)
        {
            const float own = scene.linear ? std::pow(std::max(volume.colour[c], 0.0f), kDisplayGamma)
                                           : volume.colour[c];
            placed.colour[c] = own + (scene.fogColour[c] - own) * volume.sceneColourShare;
        }
        placed.meanNoise = FogVolumeMeanNoise(volume);
        const float farthest = DistanceToFarthestCorner(placed.low, placed.high, scene.camera);
        const bool nearest = m_placed.empty() || distance < m_baking.nearestYards;
        m_baking.nearestYards = nearest ? distance : m_baking.nearestYards;
        m_baking.nearestVolumeId = nearest ? volume.id : m_baking.nearestVolumeId;
        m_baking.farthestYards = std::max(m_baking.farthestYards, farthest);
        m_placed.push_back(placed);
    }
    m_baking.volumeCount = static_cast<int>(m_placed.size());
    m_bakes = m_baking.volumeCount > 0;
    if (m_bakes)
        m_baking.texels.assign(kFogGridTexelValues, 0);
}

void FogVolumeBaker::BakeSlice(int slice)
{
    const FogGridPlace& place = m_baking.places[slice / kFogGridLevels];
    const float bottom = place.origin[2] + (slice % kFogGridLevels) * place.cellYards;
    m_sliceSums.assign(static_cast<size_t>(kFogGridSide) * kFogGridSide * kFogGridChannels, 0.0f);
    bool anyFog = false;
    for (const PlacedVolume& placed : m_placed)
    {
        if (placed.high[2] <= bottom || placed.low[2] >= bottom + place.cellYards)
            continue;
        int first[2];
        int last[2];
        int samples[3];
        for (int k = 0; k < 2; ++k)
        {
            const float invCell = 1.0f / place.cellYards;
            first[k] = std::max(static_cast<int>(std::floor((placed.low[k] - place.origin[k]) * invCell)), 0);
            last[k] = std::min(static_cast<int>(std::floor((placed.high[k] - place.origin[k]) * invCell)),
                               kFogGridSide - 1);
        }
        for (int k = 0; k < 3; ++k)
            samples[k] = SamplesPerCellSide(place.cellYards, placed.low[k], placed.high[k]);
        const float perSample = placed.meanNoise / static_cast<float>(samples[0] * samples[1] * samples[2]);
        for (int y = first[1]; y <= last[1]; ++y)
            for (int x = first[0]; x <= last[0]; ++x)
            {
                float density = 0.0f;
                for (int sample = 0; sample < samples[0] * samples[1] * samples[2]; ++sample)
                {
                    const int sx = sample % samples[0];
                    const int sy = (sample / samples[0]) % samples[1];
                    const int sz = sample / (samples[0] * samples[1]);
                    const float position[3] = {
                        place.origin[0] + (x + (sx + 0.5f) / samples[0]) * place.cellYards,
                        place.origin[1] + (y + (sy + 0.5f) / samples[1]) * place.cellYards,
                        bottom + (sz + 0.5f) / samples[2] * place.cellYards,
                    };
                    density += DensityAt(placed.volume, placed.axes, position, m_scene.camera);
                }
                if (density <= 0.0f)
                    continue;
                density *= perSample;
                anyFog = true;
                float* cell = &m_sliceSums[(static_cast<size_t>(y) * kFogGridSide + x) * kFogGridChannels];
                for (int c = 0; c < 3; ++c)
                    cell[c] += density * placed.colour[c];
                cell[3] += density;
            }
    }
    if (!anyFog)
        return;
    uint16_t* texels = &m_baking.texels[static_cast<size_t>(slice) * m_sliceSums.size()];
    std::transform(m_sliceSums.begin(), m_sliceSums.end(), texels, HalfFromFloat);
}

void FogVolumeBaker::Finish()
{
    std::swap(m_grid, m_baking);
    m_bakes = false;
    ++m_revision;
}

void FogVolumeBaker::Advance(const std::vector<FogVolume>& volumes, const FogVolumeScene& scene,
                             double budgetSeconds)
{
    const bool sameMap = m_scene.mapId == scene.mapId;
    if (!sameMap && (m_grid.volumeCount > 0 || m_bakes))
        Forget();
    const bool bakesAtOnce = m_grid.volumeCount == 0;
    if (!m_bakes && !bakesAtOnce && !Outdated(scene))
        return;
    const double started = SecondsNow();
    if (!m_bakes || bakesAtOnce)
        Begin(volumes, scene);
    if (!m_bakes)
    {
        if (m_grid.volumeCount > 0)
            Forget();
        return;
    }
    do
        BakeSlice(m_nextSlice++);
    while (m_nextSlice < kFogGridSlices && (bakesAtOnce || SecondsNow() - started < budgetSeconds));
    if (m_nextSlice >= kFogGridSlices)
        Finish();
}

bool FogVolumeBaker::Outdated(const FogVolumeScene& scene) const
{
    bool outdated = scene.linear != m_scene.linear || Distance(scene.camera, m_scene.camera) > kRebakeAfterYards;
    for (int c = 0; c < 3; ++c)
        outdated = outdated || std::fabs(scene.fogColour[c] - m_scene.fogColour[c]) > kRebakeAfterColourChange;
    return outdated;
}

FogVolumeRange RangeSeenFrom(const FogVolumeGrid& grid, const float* camera)
{
    const float moved = Distance(camera, grid.camera);
    return {std::max(grid.nearestYards - moved, 0.0f), grid.farthestYards + moved};
}

const FogVolume* FogVolumeNoiseScroll::LeadingVolume(const std::vector<FogVolume>& volumes,
                                                     const FogVolumeScene& scene) const
{
    const FogVolume* leader = nullptr;
    float shortest = 0.0f;
    for (const FogVolume& volume : volumes)
    {
        if (volume.mapId != scene.mapId)
            continue;
        const float held = volume.id == m_leader && scene.mapId == m_leaderMap ? kLeaderMargin : 0.0f;
        const float distance = DistanceToFogVolume(volume, scene.camera) - held;
        if (!leader || distance < shortest)
        {
            leader = &volume;
            shortest = distance;
        }
    }
    return leader;
}

void FogVolumeNoiseScroll::Advance(const std::vector<FogVolume>& volumes, const FogVolumeScene& scene,
                                   double seconds)
{
    const FogVolume* leader = LeadingVolume(volumes, scene);
    const bool sameNoise =
        leader && leader->noisy > 0.0f &&
        std::memcmp(m_noise.velocity, leader->noiseVelocity, sizeof(m_noise.velocity)) == 0 &&
        std::memcmp(m_noise.tileYards, leader->noiseTileYards, sizeof(m_noise.tileYards)) == 0 &&
        m_noise.pivot == Saturate(leader->noisePivot) && m_noise.shape == FogVolumeNoiseShape(leader->noiseContrast);
    const float step = static_cast<float>(seconds / kNoiseHandoverSeconds);
    if (leader)
    {
        m_leader = leader->id;
        m_leaderMap = leader->mapId;
    }
    if (sameNoise)
        m_noise.share = std::min(m_noise.share + step, 1.0f);
    else
        m_noise.share = std::max(m_noise.share - step, 0.0f);
    if (!sameNoise && m_noise.share <= 0.0f && leader && leader->noisy > 0.0f)
    {
        std::memcpy(m_noise.velocity, leader->noiseVelocity, sizeof(m_noise.velocity));
        std::memcpy(m_noise.tileYards, leader->noiseTileYards, sizeof(m_noise.tileYards));
        m_noise.pivot = Saturate(leader->noisePivot);
        m_noise.shape = FogVolumeNoiseShape(leader->noiseContrast);
        m_noise.mean = FogVolumeMeanNoise(*leader);
    }
    for (int octave = 0; octave < kFogVolumeNoiseOctaves; ++octave)
        for (int k = 0; k < 3; ++k)
        {
            const double tile = m_noise.tileYards[octave];
            double& offset = m_offset[octave][k];
            offset += m_noise.velocity[k] * seconds;
            offset = tile > 0.0 ? offset - std::floor(offset / tile) * tile : 0.0;
        }
}

void FogVolumeNoiseScroll::OctaveRegister(int octave, float* offsetAndInverseTile) const
{
    for (int k = 0; k < 3; ++k)
        offsetAndInverseTile[k] = static_cast<float>(m_offset[octave][k]);
    offsetAndInverseTile[3] = m_noise.tileYards[octave] > 0.0f ? 1.0f / m_noise.tileYards[octave] : 0.0f;
}
