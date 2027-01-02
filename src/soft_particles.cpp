#include "soft_particles.h"

#include "log.h"
#include "shader_function.h"
#include "shader_tokens.h"

#include <vector>

namespace
{
bool g_drawingParticles = false;
ParticleOrigin g_particleOrigin;

SoftParticleBlend BoundBlend(IDirect3DDevice9* dev)
{
    DWORD blended = FALSE;
    DWORD source = 0;
    DWORD destination = 0;
    dev->GetRenderState(D3DRS_ALPHABLENDENABLE, &blended);
    dev->GetRenderState(D3DRS_SRCBLEND, &source);
    dev->GetRenderState(D3DRS_DESTBLEND, &destination);
    return SoftParticleBlendOf(blended != FALSE, source, destination);
}

void BindDepth(IDirect3DDevice9* dev, IDirect3DTexture9* depth)
{
    dev->SetTexture(kSoftParticleDepthSampler, depth);
    dev->SetSamplerState(kSoftParticleDepthSampler, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(kSoftParticleDepthSampler, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(kSoftParticleDepthSampler, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    dev->SetSamplerState(kSoftParticleDepthSampler, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    dev->SetSamplerState(kSoftParticleDepthSampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    dev->SetSamplerState(kSoftParticleDepthSampler, D3DSAMP_SRGBTEXTURE, FALSE);
}
}

void BeginDrawingParticles(const ParticleOrigin& origin)
{
    g_particleOrigin = origin;
    g_drawingParticles = true;
}

void EndDrawingParticles()
{
    g_drawingParticles = false;
}

bool DrawingParticles()
{
    return g_drawingParticles;
}

SoftParticles::~SoftParticles()
{
    Release();
}

void SoftParticles::Arm(const SoftParticleScene& scene, float fadeYards)
{
    m_scene = fadeYards > 0.0f ? scene : SoftParticleScene{};
    m_fadeYards = fadeYards;
}

void SoftParticles::Disarm()
{
    m_scene = {};
}

void SoftParticles::Forget(IDirect3DPixelShader9* recreated)
{
    const auto found = m_softShaders.find(recreated);
    if (found == m_softShaders.end())
        return;
    if (found->second)
        found->second->Release();
    m_softShaders.erase(found);
}

void SoftParticles::Release()
{
    Disarm();
    for (const auto& shader : m_softShaders)
        if (shader.second)
            shader.second->Release();
    m_softShaders.clear();
    m_fogsByConstant.clear();
}

SoftParticleStats SoftParticles::TakeStats()
{
    const SoftParticleStats stats = m_stats;
    m_stats = {};
    return stats;
}

bool SoftParticles::LeaveHard(const char* reason)
{
    ++m_stats.hard;
    m_stats.hardReason = reason;
    if (m_loggedReasons.insert(reason).second)
        VF_LOG_INFO("soft particles: some particles keep their hard edges: %s", reason);
    return false;
}

bool SoftParticles::VertexFogCarriesDepth(IDirect3DDevice9* dev)
{
    IDirect3DVertexShader9* bound = nullptr;
    if (FAILED(dev->GetVertexShader(&bound)) || !bound)
        return false;
    auto found = m_fogsByConstant.find(bound);
    if (found == m_fogsByConstant.end())
    {
        const std::vector<uint32_t> tokens = TokensOf(bound);
        found = m_fogsByConstant.emplace(bound, FogsByClientConstant(tokens.data(), BytesOf(tokens))).first;
    }
    bound->Release();
    return found->second;
}

IDirect3DPixelShader9* SoftParticles::SoftShaderFor(IDirect3DDevice9* dev, IDirect3DPixelShader9* client)
{
    const auto found = m_softShaders.find(client);
    if (found != m_softShaders.end())
        return found->second;
    const std::vector<uint32_t> tokens = TokensOf(client);
    const SoftParticleShader soft = WithDepthFade(tokens.data(), BytesOf(tokens));
    IDirect3DPixelShader9* shader = nullptr;
    const HRESULT made =
        soft.tokens.empty()
            ? E_FAIL
            : dev->CreatePixelShader(reinterpret_cast<const DWORD*>(soft.tokens.data()), &shader);
    if (SUCCEEDED(made))
        VF_LOG_INFO("soft particles: the %u-byte particle shader fades before what lies behind it (%u bytes now)",
                    BytesOf(tokens), BytesOf(soft.tokens));
    else
        VF_LOG_INFO("soft particles: the %u-byte particle shader keeps its hard edges: %s", BytesOf(tokens),
                    soft.tokens.empty() ? soft.refused.c_str() : "the device refused the faded one");
    if (FAILED(made))
        LogShaderTokens("soft particles: that shader", tokens);
    m_softShaders[client] = shader;
    return shader;
}

bool SoftParticles::Begin(IDirect3DDevice9* dev)
{
    if (!Armed() || !DrawingParticles())
        return false;
    const float fadeYards = SoftParticleFadeYards(g_particleOrigin.worn, g_particleOrigin.radius, m_fadeYards);
    if (fadeYards <= 0.0f)
    {
        ++m_stats.worn;
        return false;
    }
    const SoftParticleBlend blend = BoundBlend(dev);
    if (!blend.fades)
        return LeaveHard("not blended over the scene");
    if (!VertexFogCarriesDepth(dev))
        return LeaveHard("its vertex shader does not fog by c30");
    IDirect3DPixelShader9* client = nullptr;
    if (FAILED(dev->GetPixelShader(&client)) || !client)
        return LeaveHard("no pixel shader");
    IDirect3DPixelShader9* soft = SoftShaderFor(dev, client);
    if (!soft || FAILED(dev->GetVertexShaderConstantF(kClientFogConstant, m_clientFog, 1)))
    {
        client->Release();
        return LeaveHard("its pixel shader cannot fade");
    }
    m_clientShader = client;
    const SoftParticleConstants constants =
        SoftParticleConstantsFor(m_scene.depth, blend, m_clientFog, fadeYards);
    float encodedFog[4];
    EncodedDepthFog(encodedFog);
    dev->SetVertexShaderConstantF(kClientFogConstant, encodedFog, 1);
    dev->SetPixelShaderConstantF(kSoftParticleFogConstant, constants.fogAndEncoding, kSoftParticleConstantCount);
    BindDepth(dev, m_scene.sceneDepth);
    dev->SetPixelShader(soft);
    ++m_stats.faded;
    return true;
}

void SoftParticles::End(IDirect3DDevice9* dev)
{
    dev->SetPixelShader(m_clientShader);
    dev->SetVertexShaderConstantF(kClientFogConstant, m_clientFog, 1);
    dev->SetTexture(kSoftParticleDepthSampler, nullptr);
    if (m_clientShader)
        m_clientShader->Release();
    m_clientShader = nullptr;
}
