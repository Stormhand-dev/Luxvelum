#include "water_wind.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr double kTwoPi = 6.283185307179586;
constexpr double kDegrees = kTwoPi / 360.0;
constexpr double kHeading[2] = {0.8, 0.6};
constexpr double kGustPeriods[2] = {211.0, 83.0};
constexpr double kGustAmounts[2] = {0.25, 0.15};
constexpr double kTurnPeriods[2] = {307.0, 131.0};
constexpr double kTurnDegrees[2] = {12.0, 8.0};
constexpr double kSecondWavePhase = 1.0;
constexpr double kLongestStepSeconds = 1.0;
constexpr float kRainEaseSeconds = 10.0f;
constexpr float kStrongestWind = 12.0f;
constexpr float kWeakestWind = 0.05f;

struct RainWind
{
    float intensity;
    float factor;
};

constexpr RainWind kRainWinds[] = {{0.0f, 1.0f}, {0.2f, 0.5f}, {0.5f, 0.5f}, {0.7f, 3.0f}, {1.0f, 3.0f}};

double SlowWave(double seconds, const double (&periods)[2], const double (&amounts)[2])
{
    return amounts[0] * std::sin(kTwoPi * seconds / periods[0]) +
           amounts[1] * std::sin(kTwoPi * seconds / periods[1] + kSecondWavePhase);
}
}

float WaterWindInRain(float rainIntensity)
{
    const float intensity = std::clamp(rainIntensity, 0.0f, 1.0f);
    for (size_t i = 1; i < sizeof(kRainWinds) / sizeof(kRainWinds[0]); ++i)
    {
        const RainWind& from = kRainWinds[i - 1];
        const RainWind& to = kRainWinds[i];
        if (intensity > to.intensity)
            continue;
        const float part = (intensity - from.intensity) / (to.intensity - from.intensity);
        return from.factor * std::pow(to.factor / from.factor, part);
    }
    return 1.0f;
}

const WaterWindNow& WaterWind::Advance(double seconds, float speed, float rainIntensity, float changes)
{
    const double step = m_lastSeconds < 0.0 ? 0.0 : std::clamp(seconds - m_lastSeconds, 0.0, kLongestStepSeconds);
    const float rainLog = std::log(WaterWindInRain(rainIntensity));
    const bool first = m_lastSeconds < 0.0;
    m_rainLog += (rainLog - m_rainLog) * (first ? 1.0f : 1.0f - std::exp(-static_cast<float>(step) / kRainEaseSeconds));
    m_lastSeconds = seconds;

    const double gust = 1.0 + SlowWave(seconds, kGustPeriods, kGustAmounts);
    const float factor = std::exp(changes * (static_cast<float>(std::log(gust)) + m_rainLog));
    m_now.speed = changes > 0.0f ? std::clamp(speed * factor, kWeakestWind, kStrongestWind) : speed;

    const double turn = changes * SlowWave(seconds, kTurnPeriods, kTurnDegrees) * kDegrees;
    const double heading[2] = {kHeading[0] * std::cos(turn) - kHeading[1] * std::sin(turn),
                               kHeading[0] * std::sin(turn) + kHeading[1] * std::cos(turn)};
    for (int axis = 0; axis < 2; ++axis)
    {
        m_strayed[axis] += (heading[axis] - kHeading[axis]) * step;
        m_now.direction[axis] = static_cast<float>(heading[axis]);
        m_now.travelled[axis] = seconds * kHeading[axis] + m_strayed[axis];
    }
    return m_now;
}
