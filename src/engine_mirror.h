#pragma once

#include "client_code.h"
#include "water_mirror.h"

namespace engine
{
constexpr uintptr_t kTerrainPassSite = 0x0079AC30;
constexpr uintptr_t kTerrainPassTarget = 0x00798DA0;
constexpr uintptr_t kMapObjectBatchCullSite = 0x007A76AE;
constexpr uintptr_t kMapObjectBatchCullTarget = 0x0078FB20;

struct MirrorClient
{
    float cameraRelativeView[16] = {};
    float d3dProjection[16] = {};
    float camera[3] = {};
};

bool MirrorLayoutMatches(const ClientCodeView& code);
bool OpenVisibleListSwitches();
bool KeepVisibleLists(const ClientCodeView& code, bool keep);
bool WorldSeenFromOutdoors();
void ReadMirrorCamera(float (&position)[3]);
bool ReadBuildingWater(const void* geometry, const float* world, const float* bounds, float (&box)[6]);
bool ReadMirrorClient(MirrorClient& out);
struct MirroredPasses
{
    bool ground = true;
    bool buildings = true;
};
bool DrawTheWorldThrough(const MirrorView& mirrored, const MirroredPasses& passes);
using DrawClientModelsFn = void (*)(const void* list);
bool DrawModelsBehindTheView(const float* projection, DrawClientModelsFn draw, const void* list);
}
