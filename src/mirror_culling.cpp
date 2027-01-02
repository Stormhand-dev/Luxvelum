#include "mirror_culling.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr uintptr_t kBoxInFrustum = 0x009839E0;
constexpr uintptr_t kSphereInFrustum = 0x00983D20;
constexpr uintptr_t kCentreInFrustum = 0x00983FB0;
constexpr uintptr_t kBoxOutOfView = 0x0078FB20;
constexpr uintptr_t kCentreOutOfView = 0x00791120;
constexpr uintptr_t kInsideOccluder = 0x007CCE00;

using ShapeInFrustumFn = int(__thiscall*)(const void* frustum, const float* shape);
using CentreInFrustumFn = int(__thiscall*)(const void* frustum, const float* centre, float radius);
using BoxOutOfViewFn = int(__cdecl*)(const float* box);
using CentreOutOfViewFn = int(__cdecl*)(const float* centre, float radius);

bool g_keeps = false;
ReflectedReach g_reach;
unsigned g_kept = 0;
int g_onlyInTheMirror = 0;
WaterSeenFn g_waterSeen = nullptr;
WaterSeenFn g_buildingSeen = nullptr;
uintptr_t g_insideOccluder = kInsideOccluder;

bool SeenByTheCamera(bool seen)
{
    g_onlyInTheMirror = 0;
    return seen || !g_keeps;
}

bool BoxWorthKeeping(const float* box)
{
    const float centre[3] = {0.5f * (box[0] + box[3]), 0.5f * (box[1] + box[4]), 0.5f * (box[2] + box[5])};
    const float half[3] = {box[3] - centre[0], box[4] - centre[1], box[5] - centre[2]};
    const float size = std::sqrt(half[0] * half[0] + half[1] * half[1] + half[2] * half[2]);
    return g_reach.Shows(centre, size, box[5], MirroredThing::World);
}

bool SphereWorthKeeping(const float* centre, float radius)
{
    return g_reach.Shows(centre, radius, centre[2] + radius, MirroredThing::Model);
}

void NoteMirrorOnly(bool reflected)
{
    g_onlyInTheMirror = reflected ? 1 : 0;
    g_kept += reflected ? 1 : 0;
}

int __fastcall BoxInFrustumThunk(const void* frustum, void*, const float* box)
{
    const auto test = reinterpret_cast<ShapeInFrustumFn>(kBoxInFrustum);
    const int seen = test(frustum, box);
    if (SeenByTheCamera(seen != 0) || !BoxWorthKeeping(box))
        return seen;
    float reflected[6];
    ReflectBoxInWater(box, g_reach.waterHeight, reflected);
    const int seenInWater = test(frustum, reflected);
    NoteMirrorOnly(seenInWater != 0);
    return seenInWater;
}

int __fastcall BuildingInFrustumThunk(const void* frustum, void*, const float* box)
{
    const int seen = BoxInFrustumThunk(frustum, nullptr, box);
    if (!g_buildingSeen)
        return seen;
    float reflected[6];
    ReflectBoxInWater(box, g_reach.waterHeight, reflected);
    if (seen || reinterpret_cast<ShapeInFrustumFn>(kBoxInFrustum)(frustum, reflected))
        g_buildingSeen(box);
    return seen;
}

int __fastcall WaterInFrustumThunk(const void* frustum, void*, const float* box)
{
    const int seen = reinterpret_cast<ShapeInFrustumFn>(kBoxInFrustum)(frustum, box);
    if (seen && g_waterSeen)
        g_waterSeen(box);
    return seen;
}

int __fastcall SphereInFrustumThunk(const void* frustum, void*, const float* sphere)
{
    const auto test = reinterpret_cast<ShapeInFrustumFn>(kSphereInFrustum);
    const int seen = test(frustum, sphere);
    if (SeenByTheCamera(seen != 0) || !SphereWorthKeeping(sphere, sphere[3]))
        return seen;
    float reflected[4];
    ReflectSphereInWater(sphere, g_reach.waterHeight, reflected);
    const int seenInWater = test(frustum, reflected);
    NoteMirrorOnly(seenInWater != 0);
    return seenInWater;
}

int __fastcall CentreInFrustumThunk(const void* frustum, void*, const float* centre, float radius)
{
    const auto test = reinterpret_cast<CentreInFrustumFn>(kCentreInFrustum);
    const int seen = test(frustum, centre, radius);
    if (SeenByTheCamera(seen != 0) || !SphereWorthKeeping(centre, radius))
        return seen;
    const float sphere[4] = {centre[0], centre[1], centre[2], radius};
    float reflected[4];
    ReflectSphereInWater(sphere, g_reach.waterHeight, reflected);
    const int seenInWater = test(frustum, reflected, radius);
    NoteMirrorOnly(seenInWater != 0);
    return seenInWater;
}

int __cdecl BoxOutOfViewThunk(const float* box)
{
    const auto test = reinterpret_cast<BoxOutOfViewFn>(kBoxOutOfView);
    const int hidden = test(box);
    if (SeenByTheCamera(hidden == 0) || !BoxWorthKeeping(box))
        return hidden;
    float reflected[6];
    ReflectBoxInWater(box, g_reach.waterHeight, reflected);
    const int hiddenInWater = test(reflected);
    NoteMirrorOnly(hiddenInWater == 0);
    return hiddenInWater;
}

int __cdecl CentreOutOfViewThunk(const float* centre, float radius)
{
    const auto test = reinterpret_cast<CentreOutOfViewFn>(kCentreOutOfView);
    const int hidden = test(centre, radius);
    if (SeenByTheCamera(hidden == 0) || !SphereWorthKeeping(centre, radius))
        return hidden;
    const float sphere[4] = {centre[0], centre[1], centre[2], radius};
    float reflected[4];
    ReflectSphereInWater(sphere, g_reach.waterHeight, reflected);
    const int hiddenInWater = test(reflected, radius);
    NoteMirrorOnly(hiddenInWater == 0);
    return hiddenInWater;
}

__declspec(naked) void InsideOccluderThunk()
{
    __asm {
        cmp dword ptr [g_onlyInTheMirror], 0
        jne open
        jmp dword ptr [g_insideOccluder]
    open:
        xor eax, eax
        ret
    }
}
}

const CallSite kMirrorCullSites[kMirrorCullSiteCount] = {
    {0x00799DF5, kBoxInFrustum, &BoxInFrustumThunk},
    {0x00799E60, kBoxInFrustum, &BoxInFrustumThunk},
    {0x0079A205, kBoxInFrustum, &BuildingInFrustumThunk},
    {0x0079A0D6, kBoxInFrustum, &BuildingInFrustumThunk},
    {0x007911FB, kBoxInFrustum, &BoxInFrustumThunk},
    {0x0079127E, kBoxInFrustum, &BoxInFrustumThunk},
    {0x007936F8, kBoxInFrustum, &WaterInFrustumThunk},
    {0x0079310E, kSphereInFrustum, &SphereInFrustumThunk},
    {0x0079887E, kSphereInFrustum, &SphereInFrustumThunk},
    {0x00799C52, kCentreInFrustum, &CentreInFrustumThunk},
    {0x007932F2, kCentreInFrustum, &CentreInFrustumThunk},
    {0x007B3A5B, kBoxOutOfView, &BoxOutOfViewThunk},
    {0x007C3E7E, kBoxOutOfView, &BoxOutOfViewThunk},
    {0x007999FF, kCentreOutOfView, &CentreOutOfViewThunk},
    {0x0079311C, kInsideOccluder, &InsideOccluderThunk},
    {0x00798888, kInsideOccluder, &InsideOccluderThunk},
    {0x00799E06, kInsideOccluder, &InsideOccluderThunk},
    {0x0079A212, kInsideOccluder, &InsideOccluderThunk},
};

void ReflectBoxInWater(const float* box, float waterHeight, float (&reflected)[6])
{
    std::copy_n(box, 6, reflected);
    reflected[2] = 2.0f * waterHeight - box[5];
    reflected[5] = 2.0f * waterHeight - box[2];
}

void ReflectSphereInWater(const float* sphere, float waterHeight, float (&reflected)[4])
{
    std::copy_n(sphere, 4, reflected);
    reflected[2] = 2.0f * waterHeight - sphere[2];
}

void TellOfWaterInView(WaterSeenFn seen)
{
    g_waterSeen = seen;
}

void TellOfBuildingsInView(WaterSeenFn seen)
{
    g_buildingSeen = seen;
}

void KeepWhatTheWaterReflects(bool keep, const ReflectedReach& reach)
{
    g_keeps = keep;
    g_reach = reach;
    g_onlyInTheMirror = 0;
}

unsigned TakeKeptForTheMirror()
{
    const unsigned kept = g_kept;
    g_kept = 0;
    return kept;
}
