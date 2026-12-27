#pragma once

#include "terrain_light_shader.h"
#include "terrain_lights.h"

#include <d3d9.h>

#include <iterator>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

void SetTerrainChunkLights(const TerrainChunkLights& lights);
void ClearTerrainChunkLights();
bool TerrainChunkLit();

class TerrainLighting
{
public:
    ~TerrainLighting();

    bool Begin(IDirect3DDevice9* dev);
    void End(IDirect3DDevice9* dev);
    void Forget(IDirect3DVertexShader9* recreated);
    void Forget(IDirect3DPixelShader9* recreated);
    void Release();

private:
    struct SurfaceVertexShader
    {
        IDirect3DVertexShader9* shader = nullptr;
        uint32_t surfaceTexcoord = kAddedSurfaceTexcoord;
    };

    struct LitPixelShaders
    {
        IDirect3DPixelShader9* byStep[std::size(kTerrainLightSteps)] = {};
        bool refused = false;
    };

    struct LitPixelShadersBySurface
    {
        LitPixelShaders added;
        LitPixelShaders shadowed;
    };

    static void ReleaseAll(LitPixelShadersBySurface& shaders);
    SurfaceVertexShader VertexShaderFor(IDirect3DDevice9* dev, IDirect3DVertexShader9* client);
    IDirect3DPixelShader9* PixelShaderFor(IDirect3DDevice9* dev, IDirect3DPixelShader9* client,
                                          uint32_t surfaceTexcoord, int lights);
    void NoteRefusal(const char* shader, const std::vector<uint32_t>& tokens, const std::string& reason);

    std::unordered_map<IDirect3DVertexShader9*, SurfaceVertexShader> m_vertexShaders;
    std::unordered_map<IDirect3DPixelShader9*, LitPixelShadersBySurface> m_pixelShaders;
    std::unordered_set<std::string> m_loggedRefusals;
    IDirect3DVertexShader9* m_clientVertexShader = nullptr;
    IDirect3DPixelShader9* m_clientPixelShader = nullptr;
    bool m_logged = false;
};
