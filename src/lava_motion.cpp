#include "lava_motion.h"

#include "log.h"
#include "shader_function.h"
#include "shader_tokens.h"

#include "ps_vl_lava.h"

#include <cmath>
#include <iterator>
#include <vector>

namespace
{
constexpr UINT kLavaConstant = 220;
constexpr double kLavaClockSeconds = 3600.0;
constexpr uint32_t kTexld = 0x42;
constexpr uint32_t kClientFogColour = 4;
constexpr uint32_t kLavaBody[] = {kTexld, kMad, kMad, kMov};

bool ReadsConstant(const uint32_t* code, const ShaderInstruction& instruction, uint32_t number)
{
    for (const ShaderRegister& reg : RegistersOf(code, instruction))
        if (reg.type == kConst && reg.number == number)
            return true;
    return false;
}
}

bool DrawsClientLava(const uint32_t* code, uint32_t bytes)
{
    const size_t count = bytes / sizeof(uint32_t);
    if (!code || count < 2 || code[0] != kPixelShader30Version)
        return false;
    std::vector<ShaderInstruction> body;
    bool foggedByVertex = false;
    bool lit = false;
    for (const ShaderInstruction& instruction : ShaderInstructions(code, count))
    {
        ShaderUsage usage = {};
        if (instruction.opcode == kDcl)
        {
            const bool input = DeclaresUsage(code, instruction, kInput, usage);
            foggedByVertex = foggedByVertex || (input && usage.usage == kFogUsage);
            lit = lit || (input && usage.usage == kColourUsage);
        }
        else if (!Defines(instruction))
            body.push_back(instruction);
    }
    if (!foggedByVertex || !lit || body.size() != std::size(kLavaBody))
        return false;
    for (size_t i = 0; i < body.size(); ++i)
        if (body[i].opcode != kLavaBody[i])
            return false;
    return ReadsConstant(code, body[1], kClientFogColour) && ReadsConstant(code, body[2], kClientFogColour);
}

LavaMotion::~LavaMotion()
{
    Release();
}

void LavaMotion::Release()
{
    if (m_moving)
        m_moving->Release();
    m_moving = nullptr;
    m_lavaShaders.clear();
    m_bound = false;
    m_refused = false;
}

void LavaMotion::Arm(float strength, double seconds)
{
    m_strength = strength;
    m_seconds = static_cast<float>(std::fmod(seconds, kLavaClockSeconds));
}

void LavaMotion::NoteCreated(IDirect3DPixelShader9* shader)
{
    const std::vector<uint32_t> tokens = TokensOf(shader);
    if (DrawsClientLava(tokens.data(), BytesOf(tokens)))
        m_lavaShaders.insert(shader);
    else
        m_lavaShaders.erase(shader);
}

void LavaMotion::NoteBound(IDirect3DPixelShader9* shader)
{
    m_bound = !m_lavaShaders.empty() && m_lavaShaders.count(shader) != 0;
}

bool LavaMotion::Begin(IDirect3DDevice9* dev)
{
    if (!m_bound || m_refused || !(m_strength > 0.0f))
        return false;
    if (!m_moving && FAILED(dev->CreatePixelShader(reinterpret_cast<const DWORD*>(g_ps_vl_lava), &m_moving)))
    {
        m_moving = nullptr;
        m_refused = true;
        VF_LOG_ERROR("lava: the device refused the moving lava; it keeps the client's look");
        return false;
    }
    if (FAILED(dev->GetPixelShader(&m_client)))
        return false;
    const float constants[4] = {m_seconds, m_strength, 0.0f, 0.0f};
    dev->SetPixelShaderConstantF(kLavaConstant, constants, 1);
    dev->SetPixelShader(m_moving);
    if (!m_logged)
        VF_LOG_INFO("lava: lava and slime are drawn moving (LavaMotion %.2f)", m_strength);
    m_logged = true;
    return true;
}

void LavaMotion::End(IDirect3DDevice9* dev)
{
    dev->SetPixelShader(m_client);
    if (m_client)
        m_client->Release();
    m_client = nullptr;
}
