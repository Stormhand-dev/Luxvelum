#pragma once

#include <d3d9.h>

#include <cstdint>
#include <unordered_set>

bool DrawsClientLava(const uint32_t* code, uint32_t bytes);

class LavaMotion
{
public:
    ~LavaMotion();

    void Arm(float strength, double seconds);
    void NoteCreated(IDirect3DPixelShader9* shader);
    void NoteBound(IDirect3DPixelShader9* shader);
    bool Begin(IDirect3DDevice9* dev);
    void End(IDirect3DDevice9* dev);
    void Release();

private:
    std::unordered_set<IDirect3DPixelShader9*> m_lavaShaders;
    IDirect3DPixelShader9* m_moving = nullptr;
    IDirect3DPixelShader9* m_client = nullptr;
    bool m_bound = false;
    bool m_refused = false;
    bool m_logged = false;
    float m_strength = 0.0f;
    float m_seconds = 0.0f;
};
