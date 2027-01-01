#include "weather_effects.h"

#include "water_renderer.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kPuddlesFrom = 0.35f;
constexpr float kMirrorAtFullReflections = 1.5f;
constexpr float kFootOnTheGround = 0.6f;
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

void WeatherEffects::Walk(const WalkerFrame& walkers)
{
    m_steps.Follow(walkers, m_seconds, [this](const float* foot) { return PuddleUnder(foot); });
}

float WeatherEffects::PuddleUnder(const float* foot) const
{
    float top = 0.0f;
    const bool onTheGround = m_shelter.TopAt(foot[0], foot[1], top) && std::fabs(foot[2] - top) < kFootOnTheGround;
    return onTheGround ? m_shelter.PuddleAt(foot[0], foot[1], m_wetness.Now()) : 0.0f;
}

void WeatherEffects::Footfall(uint64_t guid, const float* foot, bool sprayed)
{
    const unsigned before = m_steps.Count();
    m_steps.Footfall(guid, foot, sprayed, m_seconds, [this](const float* place) { return PuddleUnder(place); });
    m_stats.wetFootfalls += m_steps.Count() - before;
    m_stats.sprays += sprayed ? 1 : 0;
}

void WeatherEffects::Stop()
{
    m_steps.Clear();
    m_wetness.Dry();
    m_storm.Stop();
    m_shelter.Clear();
}

bool WeatherEffects::WetsTheGround(const Config& cfg) const
{
    return cfg.wetGround > 0.0f && m_wetness.Now() > 0.0f;
}

bool WeatherEffects::HasPuddles(const Config& cfg) const
{
    return cfg.puddles > 0.0f && WetsTheGround(cfg) && m_wetness.Now() > kPuddlesFrom;
}

bool WeatherEffects::Splashes(const Config& cfg) const
{
    return HasPuddles(cfg) && m_steps.AnyLive(m_seconds);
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
    look.mirror = cfg.puddleReflections * kMirrorAtFullReflections;
    look.ripples = std::min(m_rain * 1.5f, 1.0f);
    look.steps = &m_steps;
    look.now = m_seconds;
    look.seconds = static_cast<float>(std::fmod(m_seconds, kRippleClockSeconds));
    return look;
}

WeatherEffectsStats WeatherEffects::TakeStats()
{
    const WeatherEffectsStats stats = m_stats;
    m_stats = {};
    return stats;
}
