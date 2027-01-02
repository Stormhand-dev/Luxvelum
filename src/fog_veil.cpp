#include "fog_veil.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kHeightsOverTheWater[] = {0.0f, 50.0f, 150.0f, 400.0f, 1000.0f};
constexpr float kNearestVeil = 100.0f;
constexpr float kFarthestVeil = 1200.0f;
constexpr int kHalvings = 6;
constexpr int kSamples = 8;

struct ReflectedRay
{
    float density[kSamples][kFogLayers];
};

float DensityAtHeight(const FogLayer& layer, float height)
{
    return layer.density * std::min(std::exp((layer.upperHeight - height) * layer.upperFalloff), 1.0f) *
           std::min(std::exp((height - layer.lowerHeight) * layer.lowerFalloff), 1.0f);
}

float DensityAtDistance(const FogLayer& layer, float distance, float range)
{
    if (distance < layer.start || distance > layer.endDistance)
        return 0.0f;
    const float ramp = std::clamp((distance - layer.start) / range, 0.0f, 1.0f);
    return 1.0f + layer.strength * std::pow(ramp, layer.exponent);
}

ReflectedRay RayOverTheWater(const FogParams& fog, float cameraHeight, float waterHeight, float rise)
{
    ReflectedRay ray;
    const float down = cameraHeight - waterHeight;
    for (int sample = 0; sample < kSamples; ++sample)
    {
        const float share = (static_cast<float>(sample) + 0.5f) / kSamples;
        const float height = waterHeight + std::fabs(share * (down + rise) - down);
        for (int i = 0; i < kFogLayers; ++i)
            ray.density[sample][i] = fog.layers[i].density > 0.0f ? DensityAtHeight(fog.layers[i], height) : 0.0f;
    }
    return ray;
}

float OpticalDepth(const FogParams& fog, const ReflectedRay& ray, float distance)
{
    float depth = 0.0f;
    for (int sample = 0; sample < kSamples; ++sample)
    {
        const float at = distance * (static_cast<float>(sample) + 0.5f) / kSamples;
        for (int i = 0; i < kFogLayers; ++i)
            if (ray.density[sample][i] > 0.0f)
                depth += ray.density[sample][i] * DensityAtDistance(fog.layers[i], at, fog.maxDistance);
    }
    return depth * distance / kSamples;
}
}

void FogVeil::Lift()
{
    std::fill(std::begin(m_hidesFrom), std::end(m_hidesFrom), kNowhere);
}

void FogVeil::Cover(const FogParams& fog, float cameraHeight, float waterHeight)
{
    static_assert(std::size(kHeightsOverTheWater) == kHeights);
    Lift();
    m_waterHeight = waterHeight;
    if (!(fog.maxDistance > 0.0f))
        return;
    const float veiled = -std::log(kVeiledTransmittance);
    for (int i = 0; i < kHeights; ++i)
    {
        const ReflectedRay ray = RayOverTheWater(fog, cameraHeight, waterHeight, kHeightsOverTheWater[i]);
        if (!(OpticalDepth(fog, ray, kFarthestVeil) >= veiled))
            continue;
        float clear = kNearestVeil;
        float hidden = kFarthestVeil;
        for (int halving = 0; halving < kHalvings; ++halving)
        {
            const float middle = 0.5f * (clear + hidden);
            (OpticalDepth(fog, ray, middle) >= veiled ? hidden : clear) = middle;
        }
        m_hidesFrom[i] = hidden;
    }
}

float FogVeil::HidesFrom(float height) const
{
    const float over = height - m_waterHeight;
    for (int i = 1; i < kHeights; ++i)
        if (over <= kHeightsOverTheWater[i])
            return std::max(m_hidesFrom[i - 1], m_hidesFrom[i]);
    return kNowhere;
}
