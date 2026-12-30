#pragma once

#include <d3d9.h>

constexpr int kMirrorShadowRows = 12;
constexpr float kLeastMirrorCameraHeight = 0.1f;
constexpr float kMirrorPlaneReach = 1.0f;

class MirrorPlanePicker
{
public:
    void Add(const float* box, const float* camera);
    bool Pick(float& height);

private:
    static constexpr int kBodies = 8;

    struct Body
    {
        float weight = 0.0f;
        float weightedHeight = 0.0f;

        float Height() const { return weightedHeight / weight; }
    };

    Body m_bodies[kBodies];
    bool m_held = false;
    float m_heldHeight = 0.0f;
};

struct MirrorView
{
    float planeHeight = 0.0f;
    float view[16] = {};
    float projection[16] = {};
    float clipPlane[4] = {};
};

bool MirrorTheCamera(const float* cameraRelativeView, const float* d3dProjection, float cameraHeight,
                     float planeHeight, MirrorView& out);
bool MirrorShadowRows(const float* cameraRelativeView, const float* mirroredView, const float (*rows)[4], int count,
                      float (*out)[4]);
bool MirrorViewDirection(const float* cameraRelativeView, const float* mirroredView, const float* direction,
                         float* out);

bool MirrorBehindTheView(const float* cameraRelativeView, const MirrorView& mirrored, float* projection);

struct DepthSpan
{
    float nearest = 0.0f;
    float extent = 1.0f;
};

class WaterMirror
{
public:
    ~WaterMirror();

    bool Begin(IDirect3DDevice9* dev, UINT width, UINT height, const MirrorView& view);
    bool Continue(IDirect3DDevice9* dev);
    void End(IDirect3DDevice9* dev);
    void Forget() { m_drawn = false; }
    void Release();

    bool Drawing() const { return m_drawing; }
    bool Drawn() const { return m_drawn; }
    float PlaneHeight() const { return m_planeHeight; }
    IDirect3DTexture9* Colour() const { return m_colour; }
    IDirect3DTexture9* Depth() const { return m_depth; }
    DepthSpan Depths() const { return m_depths; }
    HRESULT SetClientViewport(IDirect3DDevice9* dev, const D3DVIEWPORT9& viewport);
    DWORD ClipPlanesWith(DWORD clientPlanes);
    DWORD ScissorTestInsteadOf(DWORD clientTest);
    void KeepClientScissorRect(const RECT& rect) { m_clientScissorRect = rect; }

private:
    bool Prepare(IDirect3DDevice9* dev, UINT width, UINT height);
    bool Bind(IDirect3DDevice9* dev);
    HRESULT UseClientDepths(IDirect3DDevice9* dev);
    void RestoreTargets(IDirect3DDevice9* dev);

    IDirect3DTexture9* m_colour = nullptr;
    IDirect3DTexture9* m_depth = nullptr;
    IDirect3DSurface9* m_clientColour = nullptr;
    IDirect3DSurface9* m_clientDepth = nullptr;
    D3DVIEWPORT9 m_clientViewport = {};
    float m_clientClipPlane[4] = {};
    float m_waterClipPlane[4] = {};
    DepthSpan m_depths;
    DWORD m_clientClipPlanes = 0;
    DWORD m_clientScissor = FALSE;
    RECT m_clientScissorRect = {};
    UINT m_width = 0;
    UINT m_height = 0;
    bool m_unavailable = false;
    bool m_drawing = false;
    bool m_drawn = false;
    float m_planeHeight = 0.0f;
};
