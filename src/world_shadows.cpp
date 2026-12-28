#include "world_shadows.h"

#include "log.h"
#include "shader_function.h"
#include "shader_tokens.h"

#include <algorithm>
#include <cstring>

namespace
{
struct WorldShadowState
{
    WorldShadowMaps maps;
    bool awaited = false;
    bool drawn = false;
    bool logged = false;
};

WorldShadowState g_shadows;

void ReleaseTextures(WorldShadowMaps& maps)
{
    for (IDirect3DBaseTexture9*& texture : maps.textures)
    {
        if (texture)
            texture->Release();
        texture = nullptr;
    }
}

D3DSURFACE_DESC DescriptionOf(IDirect3DBaseTexture9* texture)
{
    D3DSURFACE_DESC desc = {};
    if (texture && texture->GetType() == D3DRTYPE_TEXTURE)
        static_cast<IDirect3DTexture9*>(texture)->GetLevelDesc(0, &desc);
    return desc;
}

void BindShadowMap(IDirect3DDevice9* dev, int cascade, IDirect3DBaseTexture9* map, bool filtered)
{
    const DWORD stage = kWorldShadowStage + cascade;
    const DWORD filter = filtered ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    dev->SetTexture(stage, map);
    dev->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(stage, D3DSAMP_MAGFILTER, filter);
    dev->SetSamplerState(stage, D3DSAMP_MINFILTER, filter);
    dev->SetSamplerState(stage, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    dev->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, FALSE);
}
}

void WorldShadowRowsFromOrigin(const WorldShadowTransforms& client, const TerrainView& view,
                               float out[kShadowCascades][3][4])
{
    for (int cascade = 0; cascade < kShadowCascades; ++cascade)
        for (int row = 0; row < 3; ++row)
        {
            const float* fromView = client.fromView[cascade][row];
            for (int axis = 0; axis < 3; ++axis)
                out[cascade][row][axis] = fromView[0] * view.rotation[axis][0] + fromView[1] * view.rotation[axis][1] +
                                          fromView[2] * view.rotation[axis][2];
            out[cascade][row][3] = fromView[3];
        }
}

WorldShadowRegisters WorldShadowRegistersFor(const WorldShadowMaps& maps, const float* camera, float strength)
{
    WorldShadowRegisters registers = {};
    std::memcpy(registers.fromCamera, maps.fromOrigin, sizeof(registers.fromCamera));
    for (auto& cascade : registers.fromCamera)
        for (auto& row : cascade)
            for (int axis = 0; axis < 3; ++axis)
                row[3] += row[axis] * (camera[axis] - maps.origin[axis]);
    registers.control[0] = std::clamp(strength, 0.0f, 1.0f);
    registers.control[1] = maps.hardwareCompare ? 1.0f : 0.0f;
    return registers;
}

bool ReadsShadowCascades(const uint32_t* code, uint32_t bytes)
{
    const size_t count = bytes / sizeof(uint32_t);
    if (!code || count < 2 || code[0] != kPixelShader30Version)
        return false;
    bool read[kShadowCascades] = {};
    for (const ShaderInstruction& instruction : ShaderInstructions(code, count))
        for (const ShaderRegister& reg : RegistersOf(code, instruction))
            if (reg.type == kSampler && reg.number >= kFirstClientShadowSampler &&
                reg.number < kFirstClientShadowSampler + kShadowCascades)
                read[reg.number - kFirstClientShadowSampler] = true;
    return std::all_of(std::begin(read), std::end(read), [](bool sampled) { return sampled; });
}

bool ComparesInHardware(D3DFORMAT format)
{
    switch (format)
    {
    case D3DFMT_D16:
    case D3DFMT_D24S8:
    case D3DFMT_D24X8:
    case D3DFMT_D24X4S4:
    case D3DFMT_D32:
    case D3DFMT_D32F_LOCKABLE:
        return true;
    default:
        return false;
    }
}

void AwaitWorldShadows(const WorldShadowTransforms& client, const TerrainView& view)
{
    if (g_shadows.drawn)
        return;
    std::memcpy(g_shadows.maps.origin, view.origin, sizeof(view.origin));
    WorldShadowRowsFromOrigin(client, view, g_shadows.maps.fromOrigin);
    g_shadows.awaited = true;
}

void StopAwaitingWorldShadows()
{
    g_shadows.awaited = false;
}

bool WorldShadowsAwaited()
{
    return g_shadows.awaited;
}

const WorldShadowMaps* DrawnWorldShadows()
{
    return g_shadows.drawn ? &g_shadows.maps : nullptr;
}

void ReleaseWorldShadows()
{
    ReleaseTextures(g_shadows.maps);
    g_shadows.awaited = false;
    g_shadows.drawn = false;
}

void HoldWorldShadows(const WorldShadowMaps& maps)
{
    ReleaseWorldShadows();
    g_shadows.maps = maps;
    for (IDirect3DBaseTexture9* texture : g_shadows.maps.textures)
        texture->AddRef();
    g_shadows.drawn = true;
}

void UploadWorldShadows(IDirect3DDevice9* dev, const float* camera, float strength)
{
    const WorldShadowMaps* const maps = strength > 0.0f ? DrawnWorldShadows() : nullptr;
    const WorldShadowRegisters registers =
        maps ? WorldShadowRegistersFor(*maps, camera, strength) : WorldShadowRegisters{};
    dev->SetPixelShaderConstantF(kWorldShadowRegister, &registers.fromCamera[0][0][0], kWorldShadowRegisters);
    for (int cascade = 0; cascade < kShadowCascades; ++cascade)
        BindShadowMap(dev, cascade, maps ? maps->textures[cascade] : nullptr, maps && maps->hardwareCompare);
}

bool WorldShadowCapture::ReadsCascades(IDirect3DPixelShader9* shader)
{
    const auto found = m_readsCascades.find(shader);
    if (found != m_readsCascades.end())
        return found->second;
    const std::vector<uint32_t> tokens = TokensOf(shader);
    return m_readsCascades[shader] = ReadsShadowCascades(tokens.data(), BytesOf(tokens));
}

void WorldShadowCapture::Capture(IDirect3DDevice9* dev)
{
    IDirect3DPixelShader9* shader = nullptr;
    const bool reads = SUCCEEDED(dev->GetPixelShader(&shader)) && shader && ReadsCascades(shader);
    if (shader)
        shader->Release();
    if (!reads)
        return;
    WorldShadowMaps& maps = g_shadows.maps;
    ReleaseTextures(maps);
    bool complete = true;
    for (int cascade = 0; cascade < kShadowCascades; ++cascade)
        complete = SUCCEEDED(dev->GetTexture(kFirstClientShadowSampler + cascade, &maps.textures[cascade])) &&
                   DescriptionOf(maps.textures[cascade]).Width > 0 && complete;
    g_shadows.awaited = false;
    g_shadows.drawn = complete;
    if (!complete)
    {
        ReleaseTextures(maps);
        return;
    }
    const D3DSURFACE_DESC desc = DescriptionOf(maps.textures[0]);
    maps.hardwareCompare = ComparesInHardware(desc.Format);
    if (g_shadows.logged)
        return;
    g_shadows.logged = true;
    VF_LOG_INFO("world shadows: the client's four shadow maps, %ux%u format %u, %s", desc.Width, desc.Height,
                static_cast<unsigned>(desc.Format),
                maps.hardwareCompare ? "compared by the sampler" : "compared in the shader");
    for (int cascade = 0; cascade < kShadowCascades; ++cascade)
        VF_LOG_INFO("  world shadows: map %d takes %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f | %.5f %.5f %.5f %.5f",
                    cascade,
                    maps.fromOrigin[cascade][0][0], maps.fromOrigin[cascade][0][1], maps.fromOrigin[cascade][0][2],
                    maps.fromOrigin[cascade][0][3], maps.fromOrigin[cascade][1][0], maps.fromOrigin[cascade][1][1],
                    maps.fromOrigin[cascade][1][2], maps.fromOrigin[cascade][1][3], maps.fromOrigin[cascade][2][0],
                    maps.fromOrigin[cascade][2][1], maps.fromOrigin[cascade][2][2], maps.fromOrigin[cascade][2][3]);
}

void WorldShadowCapture::Release()
{
    ReleaseWorldShadows();
    m_readsCascades.clear();
}
