#pragma once

#include "config.h"
#include "engine.h"
#include "ground_wetness.h"
#include "lightning.h"
#include "rain_shelter.h"
#include "weather_renderer.h"

struct WeatherEffectsStats
{
    unsigned frames = 0;
    unsigned wetFrames = 0;
    unsigned rainFrames = 0;
    unsigned strikes = 0;
    unsigned queries = 0;
    double querySeconds = 0.0;
};

class WeatherEffects
{
public:
    void Advance(double seconds, int map, const float* camera, float rain, uint32_t weather, const Config& cfg,
                 const SurfaceQuery& query);
    void Stop();

    bool WetsTheGround(const Config& cfg) const;
    bool DrawsDrops(const Config& cfg) const;
    bool Flashes(const Config& cfg) const;

    WetGroundLook Ground(const Config& cfg) const;
    RainLook Rain(const Config& cfg) const;
    const LightningStorm& Storm() const { return m_storm; }
    RainShelter& Shelter() { return m_shelter; }
    float Wetness() const { return m_wetness.Now(); }
    float Intensity() const { return m_rain; }
    uint32_t Weather() const { return m_weather; }

    void CountWet() { ++m_stats.wetFrames; }
    void CountRain() { ++m_stats.rainFrames; }
    WeatherEffectsStats TakeStats();

private:
    void LookForRoofs(int map, const float* camera, const SurfaceQuery& query);

    RainShelter m_shelter;
    GroundWetness m_wetness;
    LightningStorm m_storm;
    WeatherEffectsStats m_stats;
    unsigned m_strikesCounted = 0;
    double m_seconds = 0.0;
    float m_rain = 0.0f;
    uint32_t m_weather = 0;
    int m_map = -1;
};
