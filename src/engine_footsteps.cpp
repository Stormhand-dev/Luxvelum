#include "engine_footsteps.h"

#include "client_code.h"

#include <algorithm>
#include <cstring>

namespace
{
constexpr uintptr_t kPlayFootstep = 0x004CF170;
constexpr uintptr_t kFootfall = 0x00723A50;
constexpr uintptr_t kLiquidOfObject = 0x0077F1E0;
constexpr uintptr_t kLiquidFlagsOfObject = 0x0077F220;
constexpr uintptr_t kObjectFields = 0x08;
constexpr int kPositionMethod = 0x2C / 4;

const ClientCodeGuard kFootstepLayout[] = {
    {"footstep sound's arguments", 0x007472EE, 7, {0x50, 0x8B, 0x47, 0x24, 0x52, 0x53, 0x50}},
    {"footstep sound", 0x004CF170, 9, {0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xE8, 0x00, 0x00, 0x00}},
    {"footfall", 0x00723A50, 9, {0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xAC, 0x00, 0x00, 0x00}},
    {"footfall's position method", 0x00723C2A, 9, {0x8B, 0x16, 0x8B, 0x52, 0x2C, 0x8D, 0x45, 0xF4, 0x50}},
    {"liquid of an object", 0x0077F1E0, 12, {0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08, 0x85, 0xC0, 0x74, 0x2D, 0xF6, 0x40}},
};

using PlayFootstepFn = void(__cdecl*)(int footstep, const float* foot, int terrain, int splash, int loud, void* unit);
using FootfallFn = void(__thiscall*)(void* unit, const float* foot, int left);
using LiquidOfObjectFn = int(__cdecl*)(void* object, int* type, float* height, int* unused);
using LiquidFlagsOfObjectFn = int(__cdecl*)(void* object, int* ripples, int* splashes);
using PositionFn = const float*(__thiscall*)(void* unit, float* position);

struct PuddleUnderFoot
{
    void* unit = nullptr;
    float footHeight = 0.0f;
    bool sprayed = false;
};

FootstepListener g_listener;
PuddleUnderFoot g_underFoot;

bool InPuddle(const float* foot)
{
    return g_listener.inPuddle && g_listener.inPuddle(foot);
}

float HeightOf(void* unit)
{
    float position[3] = {};
    const auto methods = *static_cast<void***>(unit);
    return reinterpret_cast<PositionFn>(methods[kPositionMethod])(unit, position)[2];
}

uint64_t GuidOf(const void* unit)
{
    const unsigned char* fields = nullptr;
    std::memcpy(&fields, static_cast<const unsigned char*>(unit) + kObjectFields, sizeof(fields));
    uint64_t guid = 0;
    std::memcpy(&guid, fields, sizeof(guid));
    return guid;
}

void __cdecl PlayFootstepThunk(int footstep, const float* foot, int terrain, int splash, int loud, void* unit)
{
    const int wet = splash || (unit && InPuddle(foot)) ? 1 : 0;
    reinterpret_cast<PlayFootstepFn>(kPlayFootstep)(footstep, foot, terrain, wet, loud, unit);
}

void __fastcall FootfallThunk(void* unit, void*, const float* foot, int left)
{
    const float place[3] = {foot[0], foot[1], foot[2]};
    const bool wet = InPuddle(place);
    g_underFoot = {};
    if (wet)
    {
        g_underFoot.unit = unit;
        g_underFoot.footHeight = place[2];
    }
    reinterpret_cast<FootfallFn>(kFootfall)(unit, foot, left);
    const bool sprayed = g_underFoot.sprayed;
    g_underFoot = {};
    if (g_listener.footfall)
        g_listener.footfall(GuidOf(unit), place, sprayed);
}

int __cdecl SprayLiquidThunk(void* object, int* type, float* height, int* unused)
{
    const int inLiquid = reinterpret_cast<LiquidOfObjectFn>(kLiquidOfObject)(object, type, height, unused);
    if (inLiquid || !g_underFoot.unit)
        return inLiquid;
    *type = 0;
    *height = 2.0f * HeightOf(g_underFoot.unit) - g_underFoot.footHeight;
    *unused = 0;
    g_underFoot.sprayed = true;
    return 1;
}

int __cdecl SprayLiquidFlagsThunk(void* object, int* ripples, int* splashes)
{
    if (!g_underFoot.sprayed)
        return reinterpret_cast<LiquidFlagsOfObjectFn>(kLiquidFlagsOfObject)(object, ripples, splashes);
    *ripples = 1;
    *splashes = 1;
    return 1;
}
}

const CallSite kFootstepSites[kFootstepSiteCount] = {
    {0x007472F5, kPlayFootstep, &PlayFootstepThunk},
    {0x007326F5, kFootfall, &FootfallThunk},
    {0x00732A07, kFootfall, &FootfallThunk},
    {0x00723BF9, kLiquidOfObject, &SprayLiquidThunk},
    {0x00723C18, kLiquidFlagsOfObject, &SprayLiquidFlagsThunk},
};

namespace engine
{
bool FootstepLayoutMatches()
{
    return std::all_of(std::begin(kFootstepLayout), std::end(kFootstepLayout),
                       [](const ClientCodeGuard& guard) { return ClientGuardMatches({}, guard); });
}

void ListenToTheFootsteps(const FootstepListener& listener)
{
    g_listener = listener;
}
}
