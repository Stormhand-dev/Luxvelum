#pragma once

#include "engine.h"
#include "fog_model.h"
#include "fog_volumes.h"

#include <d3d9.h>

constexpr DWORD kFogVolumeStage = 11;
constexpr UINT kFogVolumeRegister = 54;

struct FogVolumeRegisters
{
    float grids[kFogGridCount][4];
    float noise[kFogVolumeNoiseOctaves][4];
    float curve[4];
    float reach[4];
    float share[4];
};

static_assert(sizeof(FogVolumeRegisters) == 8 * sizeof(float[4]), "FogVolumeRegisters uploads as c54..c61");

FogVolumeScene FogVolumeSceneFor(const FrameInputs& in, const FogParams& fog);
FogVolumeRegisters FogVolumeRegistersFor(const FogVolumeGrid& grid, const FogVolumeNoiseScroll& scroll,
                                         const FogParams& fog, const float* camera, bool noiseBound);

class FogVolumePass
{
public:
    ~FogVolumePass();

    void Advance(const FrameInputs& in, const FogParams& fog, double seconds);
    bool Drawn() const { return m_drawn; }
    bool DrawsNoise() const { return m_drawn && m_scroll.Noise().share > 0.0f; }
    bool Upload(IDirect3DDevice9* dev, const FrameInputs& in, const FogParams& fog, bool noiseBound);
    IDirect3DVolumeTexture9* Texture() const { return m_texture; }
    float FarthestYards() const { return m_farthestYards; }
    void LogSummary(const FrameInputs& in, const FogParams& fog) const;
    void Release();

private:
    bool EnsureTexture(IDirect3DDevice9* dev);
    bool FillTexture(const FogVolumeGrid& grid);

    FogVolumeBaker m_baker;
    FogVolumeNoiseScroll m_scroll;
    IDirect3DVolumeTexture9* m_texture = nullptr;
    uint32_t m_uploadedRevision = 0;
    bool m_textureFailed = false;
    bool m_drawn = false;
    float m_farthestYards = 0.0f;
};
