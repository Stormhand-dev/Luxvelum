#pragma once

#include "engine.h"
#include "gpu_timing.h"
#include "land_shade.h"
#include "lightning.h"
#include "msaa_depth.h"
#include "puddle_steps.h"
#include "rain_shelter.h"
#include "water_surroundings.h"

#include <d3d9.h>

struct WetGroundLook
{
    float wetness = 0.0f;
    float puddles = 0.0f;
    float ripples = 0.0f;
    float mirror = 0.0f;
    bool reflections = true;
    float seconds = 0.0f;
    const PuddleSteps* steps = nullptr;
    double now = 0.0;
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
    bool DrawLandShade(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in,
                       const LandShadeLook& look);
    bool RememberSurroundings(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in, double now);
    bool DrawSplashes(IDirect3DDevice9* dev, const FrameInputs& in, const PuddleSteps& steps, double now);
    bool DrawLightning(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in,
                       const LightningStorm& storm, float strength);

    const char* LastSkipReason() const { return m_skip; }
    GpuTimer& WetGroundTimer() { return m_wetGroundTimer; }
    GpuTimer& LandShadeTimer() { return m_landShadeTimer; }
    GpuTimer& SurroundingsTimer() { return m_surroundingsTimer; }

private:
    class ClientState;

    bool Skip(const char* reason);
    bool EnsureShaders(IDirect3DDevice9* dev);
    bool EnsureDrops(IDirect3DDevice9* dev);
    bool UploadHills(IDirect3DDevice9* dev, const FarShadow& hills);
    bool EnsureClouds(IDirect3DDevice9* dev);
    bool EnsureSceneCopy(IDirect3DDevice9* dev, const D3DSURFACE_DESC& target);
    void BindShelter(IDirect3DDevice9* dev, DWORD stage) const;
    void DrawFlash(IDirect3DDevice9* dev, const SceneDepth& depth, const FrameInputs& in, const float (&common)[9][4],
                   const BoltFlash& flash, float strength);
    void DrawBolt(IDirect3DDevice9* dev, const FrameInputs& in, const LightningStorm& storm, float strength);

    IDirect3DVertexShader9* m_fullscreen = nullptr;
    IDirect3DVertexShader9* m_splashVertices = nullptr;
    IDirect3DVertexShader9* m_boltVertices = nullptr;
    IDirect3DPixelShader9* m_wetGround = nullptr;
    IDirect3DPixelShader9* m_splash = nullptr;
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
    IDirect3DPixelShader9* m_surroundingsShader = nullptr;
    IDirect3DPixelShader9* m_landShade = nullptr;
    IDirect3DTexture9* m_hills = nullptr;
    unsigned m_hillsSerial = 0;
    IDirect3DTexture9* m_clouds = nullptr;
    GpuTimer m_landShadeTimer{"land shade"};
    WaterSurroundings m_surroundings;
    bool m_surroundingsRest = false;
    GpuTimer m_wetGroundTimer{"wet ground"};
    GpuTimer m_surroundingsTimer{"what the puddles remember"};
    const char* m_skip = "";
};
