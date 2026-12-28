#include "water_surroundings.h"

#include "fullscreen_triangle.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr DWORD kRememberedStage = 2;
constexpr UINT kSurroundingsConstant = 79;
constexpr float kLearnedPerFrame = 0.2f;
constexpr double kLeastStoredFade = 0.03;

void SetTarget(IDirect3DDevice9* dev, IDirect3DTexture9* texture)
{
    IDirect3DSurface9* surface = nullptr;
    if (SUCCEEDED(texture->GetSurfaceLevel(0, &surface)))
    {
        dev->SetRenderTarget(0, surface);
        surface->Release();
    }
}

float Moved(const float* a, const float* b)
{
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
}

bool SurroundingsMemory::Continues(int mapId, const float* camera, double seconds) const
{
    return m_known && mapId == m_mapId && seconds >= m_seconds && Moved(camera, m_camera) < kSurroundingsJumpYards;
}

float SurroundingsMemory::Keep(int mapId, const float* camera, double seconds)
{
    if (!Continues(mapId, camera, seconds))
        m_halfLives = 0.0;
    else
        m_halfLives += (seconds - m_seconds) / kSurroundingsHalfLifeSeconds +
                       Moved(camera, m_camera) / kSurroundingsHalfLifeYards;
    m_known = true;
    m_mapId = mapId;
    std::copy_n(camera, 3, m_camera);
    m_seconds = seconds;
    const double kept = std::exp2(-m_halfLives);
    if (1.0 - kept < kLeastStoredFade)
        return 1.0f;
    m_halfLives = 0.0;
    return static_cast<float>(kept);
}

WaterSurroundings::~WaterSurroundings()
{
    Release();
}

void WaterSurroundings::Release()
{
    for (IDirect3DTexture9*& map : m_maps)
    {
        if (map)
            map->Release();
        map = nullptr;
    }
    m_width = 0;
    Forget();
}

void WaterSurroundings::Forget()
{
    m_filled = false;
    m_memory.Forget();
}

bool WaterSurroundings::Prepare(IDirect3DDevice9* dev, UINT width)
{
    if (m_maps[0] && m_maps[1] && m_width == width)
        return true;
    Release();
    for (IDirect3DTexture9*& map : m_maps)
        if (FAILED(dev->CreateTexture(width, kSurroundingsRows, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                                      D3DPOOL_DEFAULT, &map, nullptr)))
        {
            map = nullptr;
            Release();
            return false;
        }
    m_width = width;
    return true;
}

IDirect3DTexture9* WaterSurroundings::MapFor(int mapId, const float* camera, double seconds) const
{
    return m_filled && m_memory.Continues(mapId, camera, seconds) ? m_maps[m_current] : nullptr;
}

void WaterSurroundings::Clear(IDirect3DDevice9* dev)
{
    SetTarget(dev, m_maps[m_current]);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
}

void WaterSurroundings::Remember(IDirect3DDevice9* dev, IDirect3DPixelShader9* shader, int mapId, const float* camera,
                                 double seconds)
{
    if (!m_maps[0] || !m_maps[1])
        return;
    if (!m_filled || !m_memory.Continues(mapId, camera, seconds))
        Clear(dev);
    const float kept = m_memory.Keep(mapId, camera, seconds);
    const float constants[4] = {kept, kLearnedPerFrame, 1.0f / static_cast<float>(m_width),
                                1.0f / static_cast<float>(kSurroundingsRows)};
    SetTarget(dev, m_maps[1 - m_current]);
    dev->SetPixelShader(shader);
    dev->SetPixelShaderConstantF(kSurroundingsConstant, constants, 1);
    dev->SetTexture(kRememberedStage, m_maps[m_current]);
    DrawFullscreenTriangle(dev);
    dev->SetTexture(kRememberedStage, nullptr);
    m_current = 1 - m_current;
    m_filled = true;
}
