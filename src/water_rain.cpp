#include "water_rain.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kShallowestDrop = -0.25f;
constexpr float kDropDepthRange = -0.25f;
constexpr uint32_t kPlaceSteps = 4096;
constexpr uint32_t kDepthSteps = 256;
constexpr uint32_t kSeedFactor = 1664525u;
constexpr uint32_t kSeedIncrement = 1013904223u;
constexpr int kDiscardedSeedBits = 8;
}

float RainRingStrength(float rainIntensity, float setting)
{
    return rainIntensity > kLeastRainWithRings ? std::max(setting, 0.0f) : 0.0f;
}

uint32_t WaterRain::Next(uint32_t below)
{
    m_seed = m_seed * kSeedFactor + kSeedIncrement;
    return (m_seed >> kDiscardedSeedBits) % below;
}

uint32_t WaterRain::TakeDrops(float strength, const float centre[2], float extent, WaterRippleDisturbance* out,
                              uint32_t capacity)
{
    if (!(strength > 0.0f) || !std::isfinite(centre[0]) || !std::isfinite(centre[1]))
        return 0;
    m_owed += kRainDropsPerSquareYardStep * extent * extent;
    const uint32_t due = static_cast<uint32_t>(m_owed);
    m_owed -= static_cast<float>(due);
    const uint32_t count = std::min(due, capacity);
    for (uint32_t i = 0; i < count; ++i)
    {
        WaterRippleDisturbance& drop = out[i];
        drop = {};
        for (int axis = 0; axis < 2; ++axis)
        {
            const float place = static_cast<float>(Next(kPlaceSteps)) / kPlaceSteps - 0.5f;
            drop.from[axis] = drop.to[axis] = centre[axis] + place * extent;
        }
        drop.radius = kRainDropRadius;
        drop.amplitude =
            strength * (kShallowestDrop + kDropDepthRange * static_cast<float>(Next(kDepthSteps)) / kDepthSteps);
    }
    return count;
}
