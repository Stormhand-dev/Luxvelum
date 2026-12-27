#pragma once

#include <algorithm>

constexpr float kYardsToFullEdgeShade = 100.0f;

inline float UnderwaterEdgeShade(float yardsBelowSurface, float setting)
{
    return std::max(setting, 0.0f) * std::clamp(yardsBelowSurface / kYardsToFullEdgeShade, 0.0f, 1.0f);
}
