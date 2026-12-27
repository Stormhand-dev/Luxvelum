#include "terrain_lights.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
constexpr float kFaintestLight = 1.0f / 24.0f;
constexpr float kLongestReach = 45.0f;
constexpr float kSameLightYards = 2.5f;
constexpr float kSameChroma = 0.15f;

float Brightest(const float* colour)
{
    return std::max(colour[0], std::max(colour[1], colour[2]));
}

float Distance(const float* a, const float* b)
{
    const float x = a[0] - b[0];
    const float y = a[1] - b[1];
    const float z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

float LightAt(const TerrainPointLight& light, float distance)
{
    const float weakening =
        light.attenuation[0] + light.attenuation[1] * distance + light.attenuation[2] * distance * distance;
    return Brightest(light.colour) / std::max(weakening, 1.0f);
}

bool SameTorch(const TerrainPointLight& a, const TerrainPointLight& b)
{
    if (Distance(a.position, b.position) > kSameLightYards)
        return false;
    const float brightnessA = Brightest(a.colour);
    const float brightnessB = Brightest(b.colour);
    for (int i = 0; i < 3; ++i)
        if (std::fabs(a.colour[i] / brightnessA - b.colour[i] / brightnessB) > kSameChroma ||
            a.attenuation[i] != b.attenuation[i])
            return false;
    return true;
}

void Absorb(TerrainPointLight& light, const TerrainPointLight& twin)
{
    const float share = Brightest(twin.colour) / (Brightest(light.colour) + Brightest(twin.colour));
    for (int i = 0; i < 3; ++i)
    {
        light.position[i] += (twin.position[i] - light.position[i]) * share;
        light.colour[i] += twin.colour[i];
    }
}

struct RankedLight
{
    const TerrainPointLight* light;
    float brightness;
};

TerrainLight UploadedLight(const TerrainPointLight& light, const TerrainView& view)
{
    TerrainLight uploaded = {};
    const float relative[3] = {light.position[0] - view.origin[0], light.position[1] - view.origin[1],
                               light.position[2] - view.origin[2]};
    for (int i = 0; i < 3; ++i)
        uploaded.viewPosition[i] = view.rotation[0][i] * relative[0] + view.rotation[1][i] * relative[1] +
                                   view.rotation[2][i] * relative[2];
    uploaded.inverseReachSquared = 1.0f / (light.reach * light.reach);
    std::memcpy(uploaded.colour, light.colour, sizeof(uploaded.colour));
    std::memcpy(uploaded.attenuation, light.attenuation, sizeof(uploaded.attenuation));
    return uploaded;
}
}

float TerrainLightReach(const float* colour, const float* attenuation)
{
    const float target = Brightest(colour) / kFaintestLight - attenuation[0];
    if (!(target > 0.0f))
        return 0.0f;
    const float linear = attenuation[1];
    const float quadratic = attenuation[2];
    if (quadratic > 0.0f)
        return std::min((std::sqrt(linear * linear + 4.0f * quadratic * target) - linear) / (2.0f * quadratic),
                        kLongestReach);
    return linear > 0.0f ? std::min(target / linear, kLongestReach) : kLongestReach;
}

std::vector<TerrainPointLight> TerrainPointLightsOf(const std::vector<LocalPointLight>& lights)
{
    std::vector<TerrainPointLight> terrain;
    terrain.reserve(lights.size());
    for (const LocalPointLight& native : lights)
    {
        TerrainPointLight light = {};
        std::memcpy(light.position, native.position, sizeof(light.position));
        std::memcpy(light.colour, native.color, sizeof(light.colour));
        std::memcpy(light.attenuation, native.attenuation, sizeof(light.attenuation));
        if (!(Brightest(light.colour) > 0.0f))
            continue;
        const auto twin = std::find_if(terrain.begin(), terrain.end(), [&light](const TerrainPointLight& known) {
            return SameTorch(known, light);
        });
        if (twin != terrain.end())
            Absorb(*twin, light);
        else
            terrain.push_back(light);
    }
    for (TerrainPointLight& light : terrain)
        light.reach = TerrainLightReach(light.colour, light.attenuation);
    terrain.erase(std::remove_if(terrain.begin(), terrain.end(),
                                 [](const TerrainPointLight& light) { return !(light.reach > 0.0f); }),
                  terrain.end());
    return terrain;
}

TerrainChunkLights LightsOnChunk(const std::vector<TerrainPointLight>& lights, const TerrainChunk& chunk,
                                 const TerrainView& view)
{
    RankedLight ranked[kMaxTerrainLights] = {};
    int count = 0;
    for (const TerrainPointLight& light : lights)
    {
        const float distance = std::max(Distance(light.position, chunk.centre) - chunk.radius, 0.0f);
        if (distance >= light.reach)
            continue;
        const RankedLight candidate = {&light, LightAt(light, distance) / (1.0f + Distance(light.position,
                                                                                         chunk.centre))};
        int place = count;
        while (place > 0 && ranked[place - 1].brightness < candidate.brightness)
            --place;
        if (place == kMaxTerrainLights)
            continue;
        count = std::min(count + 1, kMaxTerrainLights);
        for (int i = count - 1; i > place; --i)
            ranked[i] = ranked[i - 1];
        ranked[place] = candidate;
    }
    TerrainChunkLights chunkLights;
    chunkLights.count = count;
    for (int i = 0; i < count; ++i)
        chunkLights.lights[i] = UploadedLight(*ranked[i].light, view);
    for (int i = count; i < kMaxTerrainLights; ++i)
        chunkLights.lights[i].attenuation[0] = 1.0f;
    return chunkLights;
}
