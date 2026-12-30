#pragma once

#include "call_site.h"

#include <cstdint>

constexpr int kWeatherSiteCount = 5;
extern const CallSite kWeatherSites[kWeatherSiteCount];

struct WeatherListener
{
    void (*updated)() = nullptr;
    bool (*drawsDrops)() = nullptr;
    void (*drawn)() = nullptr;
};

namespace engine
{
bool WeatherEffectsLayoutMatches();
void ListenToTheWeather(const WeatherListener& listener);
uint32_t CurrentWeather();
bool HighestSurface(const float* position, float& top);
}
