#pragma once

#include "terrain_lights.h"

#include <d3d9.h>

#include <cstdint>
#include <unordered_map>

constexpr int kShadowCascades = 4;
constexpr DWORD kFirstClientShadowSampler = 5;
constexpr UINT kWorldShadowRegister = 62;
constexpr DWORD kWorldShadowStage = 12;

struct WorldShadowTransforms
{
    float fromView[kShadowCascades][3][4];
};

struct WorldShadowMaps
{
    bool hardwareCompare = false;
    float origin[3] = {};
    float fromOrigin[kShadowCascades][3][4] = {};
    IDirect3DBaseTexture9* textures[kShadowCascades] = {};
};

struct WorldShadowRegisters
{
    float fromCamera[kShadowCascades][3][4];
    float control[4];
};

constexpr UINT kWorldShadowRegisters = sizeof(WorldShadowRegisters) / sizeof(float[4]);

void WorldShadowRowsFromOrigin(const WorldShadowTransforms& client, const TerrainView& view,
                               float out[kShadowCascades][3][4]);
WorldShadowRegisters WorldShadowRegistersFor(const WorldShadowMaps& maps, const float* camera, float strength);
bool ReadsShadowCascades(const uint32_t* code, uint32_t bytes);
bool ComparesInHardware(D3DFORMAT format);

void AwaitWorldShadows(const WorldShadowTransforms& client, const TerrainView& view);
void StopAwaitingWorldShadows();
bool WorldShadowsAwaited();
const WorldShadowMaps* DrawnWorldShadows();
void ReleaseWorldShadows();
void HoldWorldShadows(const WorldShadowMaps& maps);
void UploadWorldShadows(IDirect3DDevice9* dev, const float* camera, float strength);

class WorldShadowCapture
{
public:
    void Capture(IDirect3DDevice9* dev);
    void Forget(IDirect3DPixelShader9* recreated) { m_readsCascades.erase(recreated); }
    void Release();

private:
    bool ReadsCascades(IDirect3DPixelShader9* shader);

    std::unordered_map<IDirect3DPixelShader9*, bool> m_readsCascades;
};
