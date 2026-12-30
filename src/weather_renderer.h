#pragma once

#include "engine.h"
#include "gpu_timing.h"
#include "lightning.h"
#include "msaa_depth.h"
#include "rain_shelter.h"

#include <d3d9.h>

struct WetGroundLook
{
    float wetness = 0.0f;
    float puddles = 0.0f;
    float ripples = 0.0f;
    bool reflections = true;
    float seconds = 0.0f;
};

struct RainLook
{
    float intensity = 0.0f;
    float amount = 1.0f;
    double seconds = 0.0;
    float flash = 0.0f;
};

class WeatherRenderer
{
public:
    ~WeatherRenderer();

    void ReleaseDefaultPool();
    void ReleaseAll();

    bool UploadShelter(IDirect3DDevice9* dev, RainShelter& shelter);
    bool DrawWetGround(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in, const WaterInputs& sky,
                       const WetGroundLook& look);
    bool DrawRain(IDirect3DDevice9* dev, const FrameInputs& in, const RainLook& look);
    bool DrawLightning(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in,
                       const LightningStorm& storm, float strength);

    const char* LastSkipReason() const { return m_skip; }
    GpuTimer& WetGroundTimer() { return m_wetGroundTimer; }
    GpuTimer& RainTimer() { return m_rainTimer; }

private:
    class ClientState;

    bool Skip(const char* reason);
    bool EnsureShaders(IDirect3DDevice9* dev);
    bool EnsureDrops(IDirect3DDevice9* dev);
    bool EnsureSceneCopy(IDirect3DDevice9* dev, const D3DSURFACE_DESC& target);
    void BindShelter(IDirect3DDevice9* dev, DWORD stage) const;
    void DrawFlash(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in, const float (&common)[9][4],
                   const BoltFlash& flash, float strength);
    void DrawBolt(IDirect3DDevice9* dev, const FrameInputs& in, const LightningStorm& storm, float strength);

    IDirect3DVertexShader9* m_fullscreen = nullptr;
    IDirect3DVertexShader9* m_rainVertices = nullptr;
    IDirect3DVertexShader9* m_boltVertices = nullptr;
    IDirect3DPixelShader9* m_wetGround = nullptr;
    IDirect3DPixelShader9* m_rain = nullptr;
    IDirect3DPixelShader9* m_bolt = nullptr;
    IDirect3DPixelShader9* m_flash = nullptr;
    IDirect3DVertexDeclaration9* m_fullscreenLayout = nullptr;
    IDirect3DVertexDeclaration9* m_dropLayout = nullptr;
    IDirect3DVertexDeclaration9* m_boltLayout = nullptr;
    IDirect3DVertexBuffer9* m_drops = nullptr;
    IDirect3DTexture9* m_shelter = nullptr;
    unsigned m_shelterSerial = 0;
    double m_shelterUploaded = -1.0;
    IDirect3DTexture9* m_sceneCopy = nullptr;
    D3DSURFACE_DESC m_sceneCopyDesc = {};
    IDirect3DStateBlock9* m_state = nullptr;
    IDirect3DDevice9* m_unsupportedDevice = nullptr;
    GpuTimer m_wetGroundTimer{"wet ground"};
    GpuTimer m_rainTimer{"rain"};
    const char* m_skip = "";
};
