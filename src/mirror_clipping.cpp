#include "mirror_clipping.h"

#include "character_last.h"
#include "client_code.h"
#include "engine.h"

#include <algorithm>
#include <cstring>

namespace
{
constexpr uintptr_t kMapObjectGroupDraw = 0x007ABF50;
constexpr uintptr_t kTerrainChunkDraw = 0x00D25098;
constexpr uintptr_t kTerrainChunkSetUp = 0x007D04A0;
constexpr uintptr_t kTerrainChunkTextures = 0x007BA050;
constexpr uintptr_t kFlagsInTerrainChunk = 0x0A;
constexpr uintptr_t kInverseMatrixInMapObject = 0xB0;
constexpr uintptr_t kWorldMatrixInMapObject = 0x70;
constexpr uintptr_t kFrustaInVisibleGroup = 0x6C;
constexpr uintptr_t kSphereInVisibleGroup = 0x3C;

const ClientCodeGuard kClippingLayout[] = {
    {"map object group's frusta", 0x00796795, 5, {0x8D, 0x53, 0x6C, 0x52, 0x89}},
    {"map object group's sphere", 0x0079670B, 4, {0x8D, 0x4B, 0x3C, 0x51}},
    {"map object's inverse matrix", 0x007967A2, 7, {0x81, 0xC7, 0xB0, 0x00, 0x00, 0x00, 0x57}},
    {"map object's matrix", 0x00796666, 4, {0x8D, 0x47, 0x70, 0x50}},
    {"terrain chunk draw", 0x00798A88, 7, {0x53, 0xFF, 0x15, 0x98, 0x50, 0xD2, 0x00}},
    {"terrain chunk's texture flags", 0x007BA05A, 6, {0x0F, 0xB7, 0x46, 0x0A, 0xA8, 0x20}},
    {"terrain chunk's texture requests", 0x007BA0D8, 5, {0x66, 0x81, 0x66, 0x0A, 0xCF}},
    {"map object batch's box", 0x007A7636, 11,
     {0x8B, 0x45, 0x08, 0x0F, 0xBF, 0x48, 0x06, 0x0F, 0xBF, 0x50, 0x08}},
};

using GroupDrawFn = void(__thiscall*)(void* root, void* group, const float* inverseMatrix, void* frusta);
using ChunkSetUpFn = void(__thiscall*)(void* chunk, int useVertexShader);
using ChunkDrawFn = void(__thiscall*)(void* chunk);
using ChunkDrawPointerFn = void(__cdecl*)(void* chunk);

struct MirrorClipping
{
    bool on = false;
    MirrorSight sight;
    const float* building = nullptr;
    const void* chunkLeftOut = nullptr;
    ChunkDrawPointerFn chunkDraw = nullptr;
    MirrorClippingStats stats;
    std::vector<MirroredElement> elements;
    std::vector<uint32_t> models;
};

MirrorClipping g_clipping;

template <typename T>
T* After(T* pointer, ptrdiff_t bytes)
{
    return reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(pointer) + bytes);
}

void __fastcall GroupDrawThunk(void* root, void*, void* group, const float* inverseMatrix, void* frusta)
{
    if (g_clipping.on)
    {
        const auto* sphere = static_cast<const float*>(
            After(frusta, static_cast<ptrdiff_t>(kSphereInVisibleGroup) - kFrustaInVisibleGroup));
        ++g_clipping.stats.groups;
        if (!g_clipping.sight.SeesSphere(sphere, sphere[3]))
            return;
        ++g_clipping.stats.groupsDrawn;
        g_clipping.building =
            After(inverseMatrix, static_cast<ptrdiff_t>(kWorldMatrixInMapObject) - kInverseMatrixInMapObject);
    }
    reinterpret_cast<GroupDrawFn>(kMapObjectGroupDraw)(root, group, inverseMatrix, frusta);
    g_clipping.building = nullptr;
}

bool ChunkInTheMirror(const void* chunk)
{
    if (!g_clipping.on)
        return true;
    float sphere[4];
    std::memcpy(sphere, After(chunk, engine::kTerrainChunkSphere), sizeof(sphere));
    ++g_clipping.stats.chunks;
    const bool seen = g_clipping.sight.SeesSphere(sphere, sphere[3]);
    g_clipping.stats.chunksDrawn += seen ? 1 : 0;
    return seen;
}

void __fastcall ChunkSetUpThunk(void* chunk, void*, int useVertexShader)
{
    g_clipping.chunkLeftOut = ChunkInTheMirror(chunk) ? nullptr : chunk;
    if (!g_clipping.chunkLeftOut)
        reinterpret_cast<ChunkSetUpFn>(kTerrainChunkSetUp)(chunk, useVertexShader);
}

void __fastcall ChunkTexturesThunk(void* chunk, void*)
{
    auto* const flags = static_cast<uint16_t*>(After(chunk, static_cast<ptrdiff_t>(kFlagsInTerrainChunk)));
    const uint16_t before = *flags;
    reinterpret_cast<ChunkDrawFn>(kTerrainChunkTextures)(chunk);
    if (g_clipping.on)
        *flags = GroundFlagsAfterTheMirror(before, *flags);
}

template <uintptr_t Draw>
void __fastcall ChunkDrawThunk(void* chunk, void*)
{
    if (chunk != g_clipping.chunkLeftOut)
        reinterpret_cast<ChunkDrawFn>(Draw)(chunk);
}

void __cdecl DrawChunkInTheMirror(void* chunk)
{
    if (chunk != g_clipping.chunkLeftOut)
        g_clipping.chunkDraw(chunk);
}

struct ModelSeen
{
    uintptr_t model = 0;
    bool seen = true;
};

bool SeesModel(const MirrorSight& sight, uintptr_t model)
{
    engine::M2ModelPlacement placement;
    return !engine::ReadM2ModelPlacement(model, placement) || !(placement.radius > 0.0f) ||
           sight.SeesSphere(placement.centre, placement.radius);
}

MirroredElement Describe(const MirrorSight& sight, const void* element, ModelSeen& last)
{
    uint32_t type = 0;
    std::memcpy(&type, After(element, kOpaqueElementType), sizeof(type));
    MirroredElement described;
    described.merging = type == kMergingElement;
    if (type == kInstancedElement)
        std::memcpy(&described.groupSize, After(element, kOpaqueElementGroupSize), sizeof(described.groupSize));
    if (type > kLastElementTypeWithABatch)
        return described;
    uintptr_t model = 0;
    std::memcpy(&model, After(element, kOpaqueElementModel), sizeof(model));
    if (model != last.model)
        last = {model, SeesModel(sight, model)};
    described.seen = last.seen;
    return described;
}
}

const CallSite kMirrorClipSites[kMirrorClipSiteCount] = {
    {0x007967AA, kMapObjectGroupDraw, &GroupDrawThunk},
    {0x00798A73, kTerrainChunkSetUp, &ChunkSetUpThunk},
    {0x00793B71, kTerrainChunkSetUp, &ChunkSetUpThunk},
    {0x00793C74, kTerrainChunkSetUp, &ChunkSetUpThunk},
    {0x007D04B1, kTerrainChunkTextures, &ChunkTexturesThunk},
    {0x00798A9F, 0x007D2D70, reinterpret_cast<const void*>(&ChunkDrawThunk<0x007D2D70>)},
    {0x00798AA6, 0x007D28B0, reinterpret_cast<const void*>(&ChunkDrawThunk<0x007D28B0>)},
    {0x00793B89, 0x007D3010, reinterpret_cast<const void*>(&ChunkDrawThunk<0x007D3010>)},
    {0x00793B99, 0x007D3240, reinterpret_cast<const void*>(&ChunkDrawThunk<0x007D3240>)},
    {0x00793BA0, 0x007D3230, reinterpret_cast<const void*>(&ChunkDrawThunk<0x007D3230>)},
};

bool MirrorClippingLayoutMatches()
{
    return std::all_of(std::begin(kClippingLayout), std::end(kClippingLayout),
                       [](const ClientCodeGuard& guard) { return engine::ClientGuardMatches({}, guard); });
}

void ClipToTheMirror(const MirrorSight& sight)
{
    auto* const draw = reinterpret_cast<ChunkDrawPointerFn*>(kTerrainChunkDraw);
    g_clipping.sight = sight;
    g_clipping.building = nullptr;
    g_clipping.chunkDraw = *draw;
    g_clipping.on = true;
    if (g_clipping.chunkDraw)
        *draw = &DrawChunkInTheMirror;
}

void StopClippingToTheMirror()
{
    if (!g_clipping.on)
        return;
    g_clipping.on = false;
    g_clipping.building = nullptr;
    g_clipping.chunkLeftOut = nullptr;
    *reinterpret_cast<ChunkDrawPointerFn*>(kTerrainChunkDraw) = g_clipping.chunkDraw;
}

bool HiddenFromTheMirror(const float* localBox)
{
    if (!g_clipping.on || !g_clipping.building)
        return false;
    ++g_clipping.stats.batches;
    const bool seen = g_clipping.sight.SeesBox(localBox, g_clipping.building);
    g_clipping.stats.batchesDrawn += seen ? 1 : 0;
    return !seen;
}

const std::vector<uint32_t>& ModelsInTheMirror(const MirrorSight& sight, const void* elements,
                                               const uint32_t* indices, uint32_t count)
{
    g_clipping.elements.resize(count);
    ModelSeen last;
    for (uint32_t i = 0; i < count; ++i)
        g_clipping.elements[i] =
            Describe(sight, After(elements, static_cast<ptrdiff_t>(indices[i] * kOpaqueElementStride)), last);
    KeepSeenElements(g_clipping.elements.data(), indices, count, g_clipping.models);
    g_clipping.stats.models += count;
    g_clipping.stats.modelsDrawn += static_cast<unsigned>(g_clipping.models.size());
    return g_clipping.models;
}

MirrorClippingStats TakeMirrorClippingStats()
{
    const MirrorClippingStats stats = g_clipping.stats;
    g_clipping.stats = {};
    return stats;
}
