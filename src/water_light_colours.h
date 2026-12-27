#pragma once

#include "fog_data.h"
#include "water_types.h"

#include <algorithm>
#include <iterator>

constexpr uint32_t kLiquidsWithoutLightColours[] = {1235, 1237, 1288, 1320, 1337, 1338, 1339, 1344};

inline bool TakesLightColours(uint32_t foreverLiquidId)
{
    return std::find(std::begin(kLiquidsWithoutLightColours), std::end(kLiquidsWithoutLightColours),
                     foreverLiquidId) == std::end(kLiquidsWithoutLightColours);
}

inline float LightColourShare(uint32_t foreverLiquidId, const AuthoredWater& light, float setting)
{
    return TakesLightColours(foreverLiquidId) ? std::clamp(light.share * setting, 0.0f, 1.0f) : 0.0f;
}

inline WaterPreset WithLightColours(WaterPreset preset, const AuthoredWater& light, float share)
{
    for (int i = 0; i < 3; ++i)
    {
        preset.absorption[i] += (light.absorption[i] - preset.absorption[i]) * share;
        preset.scatteringTop[i] += (light.scatteringTop[i] - preset.scatteringTop[i]) * share;
        preset.scatteringBottom[i] += (light.scatteringBottom[i] - preset.scatteringBottom[i]) * share;
    }
    preset.absorption[3] += (light.density - preset.absorption[3]) * share;
    return preset;
}
