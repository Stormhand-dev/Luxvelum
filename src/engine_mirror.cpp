#include "engine_mirror.h"

#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <iterator>

namespace
{
constexpr uintptr_t kGxDevice = 0x00C5DF88;
constexpr uintptr_t kNativeProjection = 0xFC8;
constexpr uintptr_t kViewStackLevel = 0x1AF8;
constexpr uintptr_t kViewStack = 0x1B00;
constexpr uint32_t kViewStackLevels = 4;
constexpr uintptr_t kSetViewSlot = 0xA4;
constexpr uintptr_t kUploadProjection = 0x00872C10;
constexpr uintptr_t kMapObjectPass = 0x007964A0;
constexpr uintptr_t kShadowRowsFromView = 0x00D43348;
constexpr uintptr_t kSunDirectionInView = 0x00D4318C;
constexpr uintptr_t kWorldPortalDepth = 0x00ADF580;
constexpr uintptr_t kCameraPosition = 0x00CD8F5C;
constexpr uintptr_t kBuildingLiquidTable = 0x00A404D4;
constexpr uintptr_t kBuildingLiquidGroup = 0x0C;
constexpr uintptr_t kGroupLiquid = 0x114;
constexpr uintptr_t kGroupLiquidVertices = 0x134;
constexpr uintptr_t kGroupLiquidTiles = 0x138;
constexpr uint32_t kMostLiquidTiles = 256;
constexpr unsigned char kHiddenLiquidTile = 0x0F;
constexpr uintptr_t kFirstSwitchPage = 0x00793000;
constexpr size_t kSwitchPagesSize = 0x6000;
constexpr size_t kMostSwitchBytes = 6;

struct ListSwitch
{
    uintptr_t address;
    size_t size;
    unsigned char consumes[kMostSwitchBytes];
    unsigned char keeps[kMostSwitchBytes];
};

const ListSwitch kListSwitches[] = {
    {0x00798AAB, 5, {0x8B, 0x13, 0x3B, 0xD7, 0x74}, {0x8B, 0x5D, 0xF0, 0xEB, 0xA0}},
    {0x00793BA5, 5, {0x8B, 0x13, 0x3B, 0xD7, 0x74}, {0x8B, 0x5D, 0xFC, 0xEB, 0xA6}},
    {0x00793C89, 5, {0x8B, 0x13, 0x3B, 0xD7, 0x74}, {0x8B, 0x5D, 0xFC, 0xEB, 0xC6}},
    {0x00796597, 1, {0x74}, {0xEB}},
    {0x007967C6, 6, {0x0F, 0x85, 0xCE, 0x00, 0x00, 0x00}, {0x90, 0xE9, 0xCE, 0x00, 0x00, 0x00}},
};

const ClientCodeGuard kMirrorLayout[] = {
    {"terrain and map object passes", 0x0079AC26, 15,
     {0xE8, 0xE5, 0x7F, 0x0D, 0x00, 0xE8, 0xE0, 0x69, 0xFE, 0xFF, 0xE8, 0x6B, 0xE1, 0xFF, 0xFF}},
    {"map object pass call", 0x0079AC35, 5, {0xE8, 0x66, 0xB8, 0xFF, 0xFF}},
    {"world portal depth", 0x0079AC3F, 8, {0xD9, 0xEE, 0xD8, 0x1D, 0x80, 0xF5, 0xAD, 0x00}},
    {"terrain pass", 0x00799263, 15,
     {0xE8, 0x58, 0xF7, 0xFF, 0xFF, 0xE8, 0xA3, 0xA8, 0xFF, 0xFF, 0xE8, 0xBE, 0xA9, 0xFF, 0xFF}},
    {"single pass terrain list", 0x00798A50, 9, {0xF6, 0xC3, 0x01, 0x0F, 0x85, 0x30, 0x01, 0x00, 0x00}},
    {"single pass terrain list's next chunk", 0x00798A6C, 7, {0x6A, 0x01, 0x8B, 0xCB, 0x89, 0x45, 0xF0}},
    {"solid terrain list", 0x00793B50, 3, {0xF6, 0xC3, 0x01}},
    {"solid terrain list's next chunk", 0x00793B66, 7, {0x8B, 0x4C, 0x18, 0x04, 0x89, 0x4D, 0xFC}},
    {"zone terrain list", 0x00793C54, 3, {0xF6, 0xC3, 0x01}},
    {"zone terrain list's next chunk", 0x00793C6A, 7, {0x8B, 0x4C, 0x18, 0x04, 0x89, 0x4D, 0xFC}},
    {"map object list", 0x0079658B, 12,
     {0x8D, 0x83, 0xB0, 0x00, 0x00, 0x00, 0x89, 0x95, 0x74, 0xFF, 0xFF, 0xFF}},
    {"map object frusta", 0x007967C3, 3, {0xF6, 0xC3, 0x01}},
    {"map object batch cull", 0x007A76AE, 7, {0xE8, 0x6D, 0x84, 0xFE, 0xFF, 0x83, 0xC4}},
    {"view setter", 0x00689050, 13,
     {0x55, 0x8B, 0xEC, 0x53, 0x56, 0x8B, 0xF1, 0x8B, 0x86, 0xF8, 0x1A, 0x00, 0x00}},
    {"view stack", 0x0068907C, 7, {0x8D, 0x8C, 0x32, 0x00, 0x1B, 0x00, 0x00}},
    {"view setter call", 0x0040805E, 6, {0x8B, 0x80, 0xA4, 0x00, 0x00, 0x00}},
    {"projection upload", 0x00872C29, 12,
     {0x8B, 0x35, 0x88, 0xDF, 0xC5, 0x00, 0xD9, 0x55, 0xC0, 0xD9, 0xEE, 0x8D}},
    {"native projection", 0x00872C34, 6, {0x8D, 0x86, 0xC8, 0x0F, 0x00, 0x00}},
    {"shadow rows", 0x0087450A, 7, {0x6A, 0x0C, 0x68, 0x48, 0x33, 0xD4, 0x00}},
    {"chunk liquid's height", 0x007CDEAF, 12,
     {0xD9, 0x41, 0x28, 0xD9, 0x5A, 0x08, 0x5E, 0xD9, 0x41, 0x2C, 0xD9, 0x5A}},
    {"building liquid's group", 0x007D43FA, 10, {0x8B, 0x46, 0x0C, 0x0F, 0xB7, 0x90, 0x30, 0x01, 0x00, 0x00}},
    {"building liquid's class", 0x007D493B, 6, {0xC7, 0x00, 0xD4, 0x04, 0xA4, 0x00}},
    {"sun direction in the view", 0x00874528, 7, {0x6A, 0x01, 0x68, 0x8C, 0x31, 0xD4, 0x00}},
};

using SetViewFn = void(__thiscall*)(uintptr_t device, const float* view);
using PassFn = void(__cdecl*)();

struct GroupLiquid
{
    uint32_t verticesAcross;
    uint32_t verticesAlong;
    uint32_t tilesAcross;
    uint32_t tilesAlong;
    float corner[3];
};

struct LiquidVertex
{
    uint32_t flow;
    float height;
};

struct SavedClient
{
    uintptr_t device = 0;
    float view[16] = {};
    float projection[16] = {};
    float shadowRows[kMirrorShadowRows][4] = {};
    float sunDirection[3] = {};
};

template <typename T>
void Load(T& value, uintptr_t address)
{
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
}

template <typename T>
void Store(uintptr_t address, const T& value)
{
    std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(value));
}

bool ReadDevice(SavedClient& client)
{
    Load(client.device, kGxDevice);
    if (!client.device)
        return false;
    uint32_t level = kViewStackLevels;
    Load(level, client.device + kViewStackLevel);
    if (level >= kViewStackLevels)
        return false;
    Load(client.view, client.device + kViewStack + level * sizeof(client.view));
    Load(client.projection, client.device + kNativeProjection);
    return true;
}

void UseCamera(uintptr_t device, const float (&view)[16], const float (&projection)[16])
{
    Store(device + kNativeProjection, projection);
    uintptr_t table = 0;
    uintptr_t setView = 0;
    Load(table, device);
    Load(setView, table + kSetViewSlot);
    reinterpret_cast<SetViewFn>(setView)(device, view);
    reinterpret_cast<PassFn>(kUploadProjection)();
}

void UseProjection(uintptr_t device, const float (&projection)[16])
{
    Store(device + kNativeProjection, projection);
    reinterpret_cast<PassFn>(kUploadProjection)();
}

void UseShadowRows(const float (&rows)[kMirrorShadowRows][4], const float (&sunDirection)[3])
{
    Store(kShadowRowsFromView, rows);
    Store(kSunDirectionInView, sunDirection);
}

bool HeightsOfShownTiles(const GroupLiquid& liquid, const LiquidVertex* vertices, const unsigned char* tiles,
                         float& lowest, float& highest)
{
    bool shown = false;
    for (uint32_t along = 0; along < liquid.tilesAlong; ++along)
        for (uint32_t across = 0; across < liquid.tilesAcross; ++across)
        {
            if ((tiles[along * liquid.tilesAcross + across] & kHiddenLiquidTile) == kHiddenLiquidTile)
                continue;
            const float height = vertices[along * liquid.verticesAcross + across].height;
            lowest = shown ? std::min(lowest, height) : height;
            highest = shown ? std::max(highest, height) : height;
            shown = true;
        }
    return shown;
}

bool SwitchHolds(const ClientCodeView& code, const ListSwitch& at, const unsigned char* expected)
{
    unsigned char bytes[kMostSwitchBytes] = {};
    return engine::ReadClientCode(code, at.address, bytes, at.size) && std::memcmp(bytes, expected, at.size) == 0;
}
}

namespace engine
{
bool MirrorLayoutMatches(const ClientCodeView& code)
{
    for (const ClientCodeGuard& guard : kMirrorLayout)
        if (!ClientGuardMatches(code, guard))
        {
            VF_LOG_ERROR("water mirror: the client's %s at 0x%08X differ from the 12340 client", guard.name,
                         static_cast<unsigned>(guard.address));
            return false;
        }
    for (const ListSwitch& at : kListSwitches)
        if (!SwitchHolds(code, at, at.consumes))
        {
            VF_LOG_ERROR("water mirror: the client's list code at 0x%08X differs from the 12340 client",
                         static_cast<unsigned>(at.address));
            return false;
        }
    return true;
}

bool OpenVisibleListSwitches()
{
    DWORD old;
    return VirtualProtect(reinterpret_cast<void*>(kFirstSwitchPage), kSwitchPagesSize, PAGE_EXECUTE_READWRITE,
                          &old) != FALSE;
}

bool KeepVisibleLists(const ClientCodeView& code, bool keep)
{
    for (const ListSwitch& at : kListSwitches)
    {
        auto* const target = const_cast<unsigned char*>(ClientCodeAt(code, at.address, at.size));
        if (!target)
            return false;
        std::memcpy(target, keep ? at.keeps : at.consumes, at.size);
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    return true;
}

bool WorldSeenFromOutdoors()
{
    float depth = -1.0f;
    Load(depth, kWorldPortalDepth);
    return depth >= 0.0f;
}

void ReadMirrorCamera(float (&position)[3])
{
    Load(position, kCameraPosition);
}

bool ReadBuildingWater(const void* geometry, const float* world, const float* bounds, float (&box)[6])
{
    const auto address = reinterpret_cast<uintptr_t>(geometry);
    uint32_t table = 0;
    uint32_t group = 0;
    if (!geometry || !world || !bounds)
        return false;
    Load(table, address);
    Load(group, address + kBuildingLiquidGroup);
    if (table != kBuildingLiquidTable || !group)
        return false;
    GroupLiquid liquid;
    uint32_t vertices = 0;
    uint32_t tiles = 0;
    Load(liquid, group + kGroupLiquid);
    Load(vertices, group + kGroupLiquidVertices);
    Load(tiles, group + kGroupLiquidTiles);
    if (!vertices || !tiles || liquid.tilesAcross > kMostLiquidTiles || liquid.tilesAlong > kMostLiquidTiles ||
        liquid.verticesAcross != liquid.tilesAcross + 1 || liquid.verticesAlong != liquid.tilesAlong + 1)
        return false;
    float lowest = 0.0f;
    float highest = 0.0f;
    if (!HeightsOfShownTiles(liquid, reinterpret_cast<const LiquidVertex*>(static_cast<uintptr_t>(vertices)),
                             reinterpret_cast<const unsigned char*>(static_cast<uintptr_t>(tiles)), lowest, highest))
        return false;
    const float ground = liquid.corner[0] * world[2] + liquid.corner[1] * world[6] + world[14];
    for (int axis = 0; axis < 2; ++axis)
    {
        box[axis] = bounds[axis] - bounds[3];
        box[axis + 3] = bounds[axis] + bounds[3];
    }
    box[2] = lowest * world[10] + ground;
    box[5] = highest * world[10] + ground;
    return true;
}

bool ReadMirrorClient(MirrorClient& out)
{
    SavedClient client;
    if (!ReadDevice(client))
        return false;
    Load(out.camera, kCameraPosition);
    std::memcpy(out.cameraRelativeView, client.view, sizeof(out.cameraRelativeView));
    std::memcpy(out.d3dProjection, client.projection, sizeof(out.d3dProjection));
    return true;
}

bool DrawTheWorldThrough(const MirrorView& mirrored, const MirroredPasses& passes)
{
    SavedClient client;
    if (!ReadDevice(client))
        return false;
    Load(client.shadowRows, kShadowRowsFromView);
    Load(client.sunDirection, kSunDirectionInView);
    float rows[kMirrorShadowRows][4];
    float sun[3];
    if (!MirrorShadowRows(client.view, mirrored.view, client.shadowRows, kMirrorShadowRows, rows) ||
        !MirrorViewDirection(client.view, mirrored.view, client.sunDirection, sun))
        return false;
    __try
    {
        KeepVisibleLists({}, true);
        UseShadowRows(rows, sun);
        UseCamera(client.device, mirrored.view, mirrored.projection);
        if (passes.ground)
            reinterpret_cast<PassFn>(kTerrainPassTarget)();
        if (passes.buildings)
            reinterpret_cast<PassFn>(kMapObjectPass)();
    }
    __finally
    {
        KeepVisibleLists({}, false);
        UseShadowRows(client.shadowRows, client.sunDirection);
        UseCamera(client.device, client.view, client.projection);
    }
    return true;
}

bool DrawModelsBehindTheView(const float* projection, DrawClientModelsFn draw, const void* list)
{
    SavedClient client;
    if (!ReadDevice(client))
        return false;
    float mirrored[16];
    std::memcpy(mirrored, projection, sizeof(mirrored));
    __try
    {
        UseProjection(client.device, mirrored);
        draw(list);
    }
    __finally
    {
        UseProjection(client.device, client.projection);
    }
    return true;
}
}
