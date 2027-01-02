#pragma once

#include "engine_particles.h"
#include "soft_particle_shader.h"

#include <d3d9.h>

#include <unordered_map>
#include <unordered_set>

struct SoftParticleScene
{
    IDirect3DTexture9* sceneDepth = nullptr;
    SoftParticleDepth depth;
};

struct SoftParticleStats
{
    unsigned faded = 0;
    unsigned hard = 0;
    unsigned worn = 0;
    const char* hardReason = "";
};

void BeginDrawingParticles(const ParticleOrigin& origin);
void EndDrawingParticles();
bool DrawingParticles();

class SoftParticles
{
public:
    ~SoftParticles();

    void Arm(const SoftParticleScene& scene, float fadeYards);
    void Disarm();
    bool Armed() const { return m_scene.sceneDepth != nullptr; }
    bool Begin(IDirect3DDevice9* dev);
    void End(IDirect3DDevice9* dev);
    void Forget(IDirect3DPixelShader9* recreated);
    void Forget(IDirect3DVertexShader9* recreated) { m_fogsByConstant.erase(recreated); }
    void Release();
    SoftParticleStats TakeStats();

private:
    bool LeaveHard(const char* reason);
    bool VertexFogCarriesDepth(IDirect3DDevice9* dev);
    IDirect3DPixelShader9* SoftShaderFor(IDirect3DDevice9* dev, IDirect3DPixelShader9* client);

    SoftParticleScene m_scene;
    float m_fadeYards = 0.0f;
    std::unordered_map<IDirect3DPixelShader9*, IDirect3DPixelShader9*> m_softShaders;
    std::unordered_map<IDirect3DVertexShader9*, bool> m_fogsByConstant;
    IDirect3DPixelShader9* m_clientShader = nullptr;
    float m_clientFog[4] = {};
    SoftParticleStats m_stats;
    std::unordered_set<const char*> m_loggedReasons;
};
