#include "ground_wetness.h"

#include <algorithm>

namespace
{
constexpr float kLongestStep = 0.25f;
constexpr float kSecondsToSoak = 30.0f;
constexpr float kSecondsToDry = 150.0f;
constexpr float kSoakedInLightRain = 0.45f;
constexpr float kSoaksFullyFrom = 0.6f;

float WetnessReachedIn(float rainIntensity)
{
    const float share = std::clamp(rainIntensity / kSoaksFullyFrom, 0.0f, 1.0f);
    return kSoakedInLightRain + (1.0f - kSoakedInLightRain) * share;
}
}

float GroundWetness::Advance(double seconds, float rainIntensity)
{
    const float step = m_lastSeconds < 0.0
                           ? 0.0f
                           : std::clamp(static_cast<float>(seconds - m_lastSeconds), 0.0f, kLongestStep);
    m_lastSeconds = seconds;
    const float target = rainIntensity > 0.0f ? WetnessReachedIn(rainIntensity) : 0.0f;
    if (target > m_wetness)
        m_wetness = std::min(target, m_wetness + step * std::clamp(rainIntensity, 0.2f, 1.0f) / kSecondsToSoak);
    else
        m_wetness = std::max(target, m_wetness - step / kSecondsToDry);
    return m_wetness;
}
