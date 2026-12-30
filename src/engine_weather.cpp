#include "engine_weather.h"

#include "client_code.h"
#include "engine.h"

#include <algorithm>
#include <cstring>

namespace
{
constexpr uintptr_t kWeatherUpdate = 0x0078D170;
constexpr uintptr_t kSetWeather = 0x007846A0;
constexpr uintptr_t kRainDrops = 0x0078A640;
constexpr uintptr_t kRainDropsWithoutShaders = 0x007898A0;
constexpr uintptr_t kHeightQuery = 0x007ADE10;
constexpr float kHeightQueryReach = 200.0f;

const ClientCodeGuard kWeatherEffectsLayout[] = {
    {"weather update", 0x007833EF, 6, {0x8B, 0x0D, 0x44, 0x75, 0xCD, 0x00}},
    {"weather record's arguments", 0x00526AC4, 4, {0x52, 0x50, 0x51, 0x8B}},
    {"rain's splashes after its drops", 0x0078AE43, 3, {0x8B, 0xCE, 0xE8}},
    {"height query", 0x007ADE10, 12, {0x55, 0x8B, 0xEC, 0xD9, 0x05, 0x68, 0x19, 0x9F, 0x00, 0x83, 0xEC, 0x38}},
};

using WeatherMethod = void(__thiscall*)(void* object);
using SetWeatherFn = void(__thiscall*)(void* weather, uint32_t effect, float intensity, const void* record,
                                       uint32_t immediate, float transition);
using HeightQueryFn = int(__cdecl*)(const float* position, float reach, float* height);

WeatherListener g_listener;
uint32_t g_weather = 0;

void __fastcall WeatherUpdateThunk(void* weather, void*)
{
    reinterpret_cast<WeatherMethod>(kWeatherUpdate)(weather);
    if (g_listener.updated)
        g_listener.updated();
}

void __fastcall SetWeatherThunk(void* weather, void*, uint32_t effect, float intensity, const void* record,
                                uint32_t immediate, float transition)
{
    g_weather = 0;
    if (record)
        std::memcpy(&g_weather, record, sizeof(g_weather));
    reinterpret_cast<SetWeatherFn>(kSetWeather)(weather, effect, intensity, record, immediate, transition);
}

template <uintptr_t Draw>
void __fastcall RainDropsThunk(void* rain, void*)
{
    if (!g_listener.drawsDrops || !g_listener.drawsDrops())
        reinterpret_cast<WeatherMethod>(Draw)(rain);
}

void __cdecl WeatherDrawThunk()
{
    reinterpret_cast<void(__cdecl*)()>(engine::kWeatherDrawTarget)();
    if (g_listener.drawn)
        g_listener.drawn();
}
}

const CallSite kWeatherSites[kWeatherSiteCount] = {
    {0x007833F5, kWeatherUpdate, &WeatherUpdateThunk},
    {0x00526AD1, kSetWeather, &SetWeatherThunk},
    {0x0078AE3E, kRainDrops, reinterpret_cast<const void*>(&RainDropsThunk<kRainDrops>)},
    {0x0078AE53, kRainDropsWithoutShaders,
     reinterpret_cast<const void*>(&RainDropsThunk<kRainDropsWithoutShaders>)},
    {0x004F9175, engine::kWeatherDrawTarget, &WeatherDrawThunk},
};

namespace engine
{
bool WeatherEffectsLayoutMatches()
{
    return std::all_of(std::begin(kWeatherEffectsLayout), std::end(kWeatherEffectsLayout),
                       [](const ClientCodeGuard& guard) { return ClientGuardMatches({}, guard); });
}

void ListenToTheWeather(const WeatherListener& listener)
{
    g_listener = listener;
}

uint32_t CurrentWeather()
{
    return g_weather;
}

bool HighestSurface(const float* position, float& top)
{
    return reinterpret_cast<HeightQueryFn>(kHeightQuery)(position, kHeightQueryReach, &top) != 0;
}
}
