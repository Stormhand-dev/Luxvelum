#pragma once

#include <d3d9.h>

constexpr UINT kSurroundingsRows = 256;
constexpr double kSurroundingsHalfLifeSeconds = 90.0;
constexpr float kSurroundingsHalfLifeYards = 80.0f;
constexpr float kSurroundingsJumpYards = 60.0f;

class SurroundingsMemory
{
public:
    void Forget() { m_known = false; }
    bool Continues(int mapId, const float* camera, double seconds) const;
    float Keep(int mapId, const float* camera, double seconds);

private:
    bool m_known = false;
    int m_mapId = -1;
    float m_camera[3] = {};
    double m_seconds = 0.0;
    double m_halfLives = 0.0;
};

class WaterSurroundings
{
public:
    ~WaterSurroundings();

    bool Prepare(IDirect3DDevice9* dev, UINT width);
    void Release();
    void Remember(IDirect3DDevice9* dev, IDirect3DPixelShader9* shader, int mapId, const float* camera,
                  double seconds);
    IDirect3DTexture9* MapFor(int mapId, const float* camera, double seconds) const;
    void Forget();

private:
    void Clear(IDirect3DDevice9* dev);

    IDirect3DTexture9* m_maps[2] = {};
    UINT m_width = 0;
    int m_current = 0;
    bool m_filled = false;
    SurroundingsMemory m_memory;
};
