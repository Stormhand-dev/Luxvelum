#pragma once

#include "config.h"
#include "engine.h"
#include "ground_wetness.h"
#include "lightning.h"
#include "puddle_steps.h"
#include "rain_shelter.h"
#include "weather_renderer.h"

struct WeatherEffectsStats
{
    unsigned frames = 0;
    unsigned wetFrames = 0;
    unsigned splashFrames = 0;
    unsigned wetFootfalls = 0;
    unsigned sprays = 0;
    unsigned strikes = 0;
    unsigned queries = 0;
    double querySeconds = 0.0;
};

class WeatherEffects
{
public:
    void Advance(double seconds, int map, const float* camera, float rain, uint32_t weather, const Config& cfg,
                 const SurfaceQuery& query);
    void Walk(const WalkerFrame& walkers);
    float PuddleUnder(const float* foot) const;
    void Footfall(uint64_t guid, const float* foot, bool sprayed);
    void Stop();

    bool WetsTheGround(const Config& cfg) const;
    bool HasPuddles(const Config& cfg) const;
    bool Splashes(const Config& cfg) const;
    bool Flashes(const Config& cfg) const;

    WetGroundLook Ground(const Config& cfg) const;
    const PuddleSteps& Steps() const { return m_steps; }
    double Seconds() const { return m_seconds; }
    const LightningStorm& Storm() const { return m_storm; }
    RainShelter& Shelter() { return m_shelter; }
    float Wetness() const { return m_wetness.Now(); }
    float Intensity() const { return m_rain; }
    uint32_t Weather() const { return m_weather; }

    void CountWet() { ++m_stats.wetFrames; }
    void CountSplashes() { ++m_stats.splashFrames; }
    WeatherEffectsStats TakeStats();

private:
    void LookForRoofs(int map, const float* camera, const SurfaceQuery& query);

    RainShelter m_shelter;
    GroundWetness m_wetness;
    LightningStorm m_storm;
    PuddleSteps m_steps;
    WeatherEffectsStats m_stats;
    unsigned m_strikesCounted = 0;
    double m_seconds = 0.0;
    float m_rain = 0.0f;
    uint32_t m_weather = 0;
    int m_map = -1;
};
