#include "terrain_lighting.h"

#include "log.h"
#include "shader_function.h"
#include "shader_tokens.h"

#include <algorithm>

namespace
{
TerrainChunkLights g_chunkLights;
bool g_chunkLit = false;

template <typename Shader>
void ReleaseShader(Shader*& shader)
{
    if (shader)
        shader->Release();
    shader = nullptr;
}
}

void SetTerrainChunkLights(const TerrainChunkLights& lights)
{
    g_chunkLights = lights;
    g_chunkLit = true;
}

void ClearTerrainChunkLights()
{
    g_chunkLit = false;
}

bool TerrainChunkLit()
{
    return g_chunkLit;
}

TerrainLighting::~TerrainLighting()
{
    Release();
}

void TerrainLighting::Forget(IDirect3DVertexShader9* recreated)
{
    const auto found = m_vertexShaders.find(recreated);
    if (found == m_vertexShaders.end())
        return;
    ReleaseShader(found->second);
    m_vertexShaders.erase(found);
}

void TerrainLighting::Forget(IDirect3DPixelShader9* recreated)
{
    const auto found = m_pixelShaders.find(recreated);
    if (found == m_pixelShaders.end())
        return;
    for (IDirect3DPixelShader9*& shader : found->second.byStep)
        ReleaseShader(shader);
    m_pixelShaders.erase(found);
}

void TerrainLighting::Release()
{
    for (auto& shader : m_vertexShaders)
        ReleaseShader(shader.second);
    m_vertexShaders.clear();
    for (auto& shaders : m_pixelShaders)
        for (IDirect3DPixelShader9*& shader : shaders.second.byStep)
            ReleaseShader(shader);
    m_pixelShaders.clear();
}

void TerrainLighting::NoteRefusal(const char* shader, const std::vector<uint32_t>& tokens, const std::string& reason)
{
    if (!m_loggedRefusals.insert(shader + reason).second)
        return;
    VF_LOG_INFO("terrain lights: the %u-byte %s shader keeps the client's torch light: %s", BytesOf(tokens), shader,
                reason.c_str());
    LogShaderTokens("terrain lights: that shader", tokens);
}

IDirect3DVertexShader9* TerrainLighting::VertexShaderFor(IDirect3DDevice9* dev, IDirect3DVertexShader9* client)
{
    const auto found = m_vertexShaders.find(client);
    if (found != m_vertexShaders.end())
        return found->second;
    const std::vector<uint32_t> tokens = TokensOf(client);
    IDirect3DVertexShader9* shader = nullptr;
    if (IsTerrainVertexShader(tokens.data(), BytesOf(tokens)))
    {
        const TerrainShader lit = WithSurfaceForLights(tokens.data(), BytesOf(tokens));
        if (lit.tokens.empty() ||
            FAILED(dev->CreateVertexShader(reinterpret_cast<const DWORD*>(lit.tokens.data()), &shader)))
            NoteRefusal("vertex", tokens, lit.tokens.empty() ? lit.refused : "the device refused it");
    }
    m_vertexShaders[client] = shader;
    return shader;
}

IDirect3DPixelShader9* TerrainLighting::PixelShaderFor(IDirect3DDevice9* dev, IDirect3DPixelShader9* client,
                                                       int lights)
{
    LitPixelShaders& shaders = m_pixelShaders[client];
    if (shaders.refused)
        return nullptr;
    const int step = TerrainLightStep(lights);
    size_t index = 0;
    while (kTerrainLightSteps[index] != step)
        ++index;
    if (shaders.byStep[index])
        return shaders.byStep[index];
    const std::vector<uint32_t> tokens = TokensOf(client);
    const TerrainShader lit = WithTerrainLights(tokens.data(), BytesOf(tokens), step);
    shaders.refused = lit.tokens.empty() ||
                      FAILED(dev->CreatePixelShader(reinterpret_cast<const DWORD*>(lit.tokens.data()),
                                                    &shaders.byStep[index]));
    if (shaders.refused)
        NoteRefusal("pixel", tokens, lit.tokens.empty() ? lit.refused : "the device refused it");
    return shaders.byStep[index];
}

bool TerrainLighting::Begin(IDirect3DDevice9* dev)
{
    if (!g_chunkLit)
        return false;
    IDirect3DVertexShader9* clientVertexShader = nullptr;
    if (FAILED(dev->GetVertexShader(&clientVertexShader)) || !clientVertexShader)
        return false;
    IDirect3DVertexShader9* const surface = VertexShaderFor(dev, clientVertexShader);
    IDirect3DPixelShader9* clientPixelShader = nullptr;
    const bool shaded = surface && SUCCEEDED(dev->GetPixelShader(&clientPixelShader)) && clientPixelShader;
    IDirect3DPixelShader9* const lit =
        shaded ? PixelShaderFor(dev, clientPixelShader, std::max(g_chunkLights.count, 1)) : nullptr;
    if (!lit)
    {
        ReleaseShader(clientPixelShader);
        ReleaseShader(clientVertexShader);
        return false;
    }
    m_clientVertexShader = clientVertexShader;
    m_clientPixelShader = clientPixelShader;
    dev->SetVertexShader(surface);
    if (g_chunkLights.count > 0)
    {
        dev->SetPixelShader(lit);
        dev->SetPixelShaderConstantF(kTerrainLightConstantFirst, g_chunkLights.lights[0].viewPosition,
                                     kRegistersPerTerrainLight * TerrainLightStep(g_chunkLights.count));
    }
    if (!m_logged && g_chunkLights.count > 0)
    {
        m_logged = true;
        VF_LOG_INFO("terrain lights: the ground is lit at every pixel, %d lights on the first lit chunk",
                    g_chunkLights.count);
    }
    return true;
}

void TerrainLighting::End(IDirect3DDevice9* dev)
{
    dev->SetVertexShader(m_clientVertexShader);
    dev->SetPixelShader(m_clientPixelShader);
    ReleaseShader(m_clientVertexShader);
    ReleaseShader(m_clientPixelShader);
}
