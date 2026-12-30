#include "weather_effects.h"

#include "water_renderer.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr uint32_t kBlackRain = 90;
constexpr double kRippleClockSeconds = 600.0;
constexpr double kSecondsForRoofsPerFrame = 0.0004;
constexpr unsigned kMostRoofQueriesPerFrame = 512;
constexpr float kRoofsKnownFrom = 0.25f;
constexpr float kRoofsKnownTo = 0.9f;

float RoofsKnown(const RainShelter& shelter)
{
    return std::clamp((shelter.KnownShare() - kRoofsKnownFrom) / (kRoofsKnownTo - kRoofsKnownFrom), 0.0f, 1.0f);
}
}

void WeatherEffects::LookForRoofs(int map, const float* camera, const SurfaceQuery& query)
{
    const double began = WaterClockSeconds();
    const auto counted = [&](const float* position, float& top) {
        ++m_stats.queries;
        return query(position, top);
    };
    m_shelter.Update(map, camera, kMostRoofQueriesPerFrame, counted,
                     [began] { return WaterClockSeconds() - began > kSecondsForRoofsPerFrame; });
    m_stats.querySeconds += WaterClockSeconds() - began;
}

void WeatherEffects::Advance(double seconds, int map, const float* camera, float rain, uint32_t weather,
                             const Config& cfg, const SurfaceQuery& query)
{
    ++m_stats.frames;
    m_seconds = seconds;
    m_rain = rain;
    m_weather = weather;
    if (map != m_map)
        Stop();
    m_map = map;
    m_wetness.Advance(seconds, rain);
    m_storm.Advance(seconds, cfg.lightning > 0.0f ? StormIn(weather, rain) : StormStrength::None);
    m_stats.strikes += m_storm.Strikes() - m_strikesCounted;
    m_strikesCounted = m_storm.Strikes();
    if (rain > 0.0f || WetsTheGround(cfg) || Flashes(cfg))
        LookForRoofs(map, camera, query);
}

void WeatherEffects::Stop()
{
    m_wetness.Dry();
    m_storm.Stop();
    m_shelter.Clear();
}

bool WeatherEffects::WetsTheGround(const Config& cfg) const
{
    return cfg.wetGround > 0.0f && m_wetness.Now() > 0.0f;
}

bool WeatherEffects::DrawsDrops(const Config& cfg) const
{
    return cfg.rainDrops > 0.0f && m_rain > 0.0f && m_weather != kBlackRain;
}

bool WeatherEffects::Flashes(const Config& cfg) const
{
    return cfg.lightning > 0.0f && m_storm.Flash().strength > 0.0f;
}

WetGroundLook WeatherEffects::Ground(const Config& cfg) const
{
    WetGroundLook look;
    look.wetness = m_wetness.Now() * RoofsKnown(m_shelter) * std::min(cfg.wetGround, 1.0f);
    look.puddles = cfg.puddles;
    look.ripples = std::min(m_rain * 1.5f, 1.0f);
    look.seconds = static_cast<float>(std::fmod(m_seconds, kRippleClockSeconds));
    return look;
}

RainLook WeatherEffects::Rain(const Config& cfg) const
{
    RainLook look;
    look.intensity = m_rain;
    look.amount = cfg.rainDrops;
    look.seconds = m_seconds;
    look.flash = m_storm.Flash().strength * std::min(cfg.lightning, 1.0f);
    return look;
}

WeatherEffectsStats WeatherEffects::TakeStats()
{
    const WeatherEffectsStats stats = m_stats;
    m_stats = {};
    return stats;
}
