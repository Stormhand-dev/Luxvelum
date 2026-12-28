#pragma once

#include "ps_vl_lava.h"

namespace lava_checks
{
using shader_interpreter::Declare;
using shader_interpreter::Ended;

constexpr uint32_t kTexcoordUsage = 5;

std::vector<uint32_t> ClientLavaShader(bool fogged, const char* arithmetic)
{
    std::vector<uint32_t> head = {kPixelShader30Version};
    Declare(head, kColourUsage, 0, kInput, 0, 0x7);
    Declare(head, kTexcoordUsage, 0, kInput, 1, 0x3);
    if (fogged)
        Declare(head, kFogUsage, 0, kInput, 2, 0x1);
    const uint32_t sampled[] = {0x03000042u, 0x800F0000u, 0x90E40001u, 0xA0E40800u};
    head.insert(head.end(), std::begin(sampled), std::end(sampled));
    return Ended(head, arithmetic);
}

void CheckTheClientsLavaIsKnown()
{
    const char* const lavaBody = "mad r0.xyz, v0, r0, -c4\nmad oC0.xyz, v2.x, r0, c4\nmov oC0.w, c0.x\n";
    const std::vector<uint32_t> lava = ClientLavaShader(true, lavaBody);
    const std::vector<uint32_t> unfogged = ClientLavaShader(false, lavaBody);
    const std::vector<uint32_t> longer = ClientLavaShader(true, "mul r0.xyz, r0, v0\nmad r0.xyz, v0, r0, -c4\n"
                                                                "mad oC0.xyz, v2.x, r0, c4\nmov oC0.w, c0.x\n");
    const auto known = [](const std::vector<uint32_t>& code) {
        return DrawsClientLava(code.data(), static_cast<uint32_t>(code.size() * sizeof(uint32_t)));
    };
    Check(known(lava) && !known(unfogged) && !known(longer),
          "the client's lava is known by what its pixel shader does, and similar shaders are left alone");
}

void CheckTheMovingLavaIsAccepted(IDirect3DDevice9* dev)
{
    IDirect3DPixelShader9* shader = nullptr;
    const HRESULT created = dev->CreatePixelShader(reinterpret_cast<const DWORD*>(g_ps_vl_lava), &shader);
    if (shader)
        shader->Release();
    Check(SUCCEEDED(created), "the device accepts the shader of the moving lava");
}
}
