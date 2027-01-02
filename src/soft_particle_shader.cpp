#include "soft_particle_shader.h"

#include "shader_tokens.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

namespace
{
constexpr uint32_t kTemporaryRegisters = 32;
constexpr uint32_t kFadeTemporaries = 4;
constexpr float kNothingBehind = 1.0e9f;
constexpr float kMinFadeYards = 0.01f;

constexpr uint32_t kBlendZero = 1;
constexpr uint32_t kBlendOne = 2;
constexpr uint32_t kBlendSourceColour = 3;
constexpr uint32_t kBlendSourceAlpha = 5;
constexpr uint32_t kBlendInverseSourceAlpha = 6;
constexpr uint32_t kBlendDestinationColour = 9;

constexpr uint32_t kPixelPositionDeclaration[] = {0x0200001Fu, 0x80000000u, 0x90031000u};
constexpr uint32_t kDepthSamplerDeclaration[] = {0x0200001Fu, 0x90000000u,
                                                 0xA00F0800u | kSoftParticleDepthSampler};
constexpr float kFadeDefinition[4] = {0.0f, 0.5f, 1.0f, 3.0f};

constexpr const char* kViewDepthAndClientFog = "    mad rA.z, -vF.x, c220.w, c220.w\n"
                                               "    mad rF.x, rA.z, c220.x, c220.y\n"
                                               "    max rF.x, rF.x, c219.x\n"
                                               "    pow rF.x, rF.x, c220.z\n"
                                               "    min rF, rF.x, c219.z\n";

constexpr const char* kFadeBeforeTheScene = "    add rA.xy, vPos, c219.y\n"
                                            "    mul rA.xy, rA, c222\n"
                                            "    mov rA.w, c219.x\n"
                                            "    texldl rD, rA, s13\n"
                                            "    add rD.y, c223.z, -rD.x\n"
                                            "    add rD.x, rD.x, -c222.z\n"
                                            "    rcp rD.x, rD.x\n"
                                            "    mul rD.x, rD.x, c222.w\n"
                                            "    cmp rD.x, rD.y, rD.x, c223.w\n"
                                            "    add rD.x, rD.x, -rA.z\n"
                                            "    mul_sat rD.x, rD.x, c221.w\n"
                                            "    add rD.y, c219.w, -rD.x\n"
                                            "    add rD.y, rD.y, -rD.x\n"
                                            "    mul rD.x, rD.x, rD.x\n"
                                            "    mad rD.x, rD.x, rD.y, -c219.z\n"
                                            "    mul rD.yz, rD.x, c223.xxyy\n"
                                            "    add rD.yz, rD, c219.z\n"
                                            "    add rA.xyz, rO, -c221\n"
                                            "    mad rO.xyz, rA, rD.y, c221\n"
                                            "    mul rO.w, rO.w, rD.z\n"
                                            "    mov oC0, rO\n";

struct PixelShaderSurvey
{
    uint32_t temporaries = 0;
    uint32_t fogInput = 0;
    bool readsFog = false;
    bool readsPosition = false;
    bool usesFadeConstants = false;
    bool usesDepthSampler = false;
    bool writesColour = false;
    bool writesOtherOutputs = false;
    bool branchesAway = false;
    size_t bodyAt = 0;
};

PixelShaderSurvey SurveyOf(const uint32_t* code, const std::vector<ShaderInstruction>& instructions)
{
    PixelShaderSurvey survey;
    for (const ShaderInstruction& instruction : instructions)
    {
        ShaderUsage usage = {};
        if (DeclaresUsage(code, instruction, kInput, usage) && usage.usage == kFogUsage)
        {
            survey.readsFog = true;
            survey.fogInput = ShaderRegisterOf(code[instruction.at + 2]).number;
        }
        const bool declares = instruction.opcode == kDcl || Defines(instruction);
        if (!declares && survey.bodyAt == 0)
            survey.bodyAt = instruction.at;
        survey.branchesAway = survey.branchesAway || instruction.opcode == kRet || instruction.opcode == kCall ||
                              instruction.opcode == kCallNz;
        for (const ShaderRegister& reg : RegistersOf(code, instruction))
        {
            if (reg.type == kTemp && !declares)
                survey.temporaries = std::max(survey.temporaries, reg.number + 1);
            survey.readsPosition =
                survey.readsPosition || (reg.type == kMisc && reg.number == kPixelPositionRegister && declares);
            survey.usesFadeConstants = survey.usesFadeConstants || (reg.type == kConst &&
                                                                    reg.number >= kSoftParticleConstantFirst);
            survey.usesDepthSampler =
                survey.usesDepthSampler || (reg.type == kSampler && reg.number == kSoftParticleDepthSampler);
            survey.writesColour = survey.writesColour || (reg.type == kColourOutput && reg.number == 0);
            survey.writesOtherOutputs = survey.writesOtherOutputs || (reg.type == kColourOutput && reg.number != 0);
        }
    }
    return survey;
}

const char* RefusalOf(const uint32_t* code, const std::vector<ShaderInstruction>& instructions,
                      const PixelShaderSurvey& survey)
{
    if (code[0] != kPixelShader30Version)
        return "not a ps_3_0 shader";
    if (instructions.empty())
        return "its tokens cannot be read";
    if (!survey.readsFog)
        return "takes no fog from the vertex shader, which would carry the distance";
    if (!survey.writesColour || survey.writesOtherOutputs || survey.branchesAway)
        return "ends in a way the fade does not know";
    if (survey.usesFadeConstants || survey.usesDepthSampler)
        return "already uses c219..c223 or s13";
    if (survey.temporaries + kFadeTemporaries > kTemporaryRegisters)
        return "leaves no room for the fade";
    return nullptr;
}

struct FadeRegisters
{
    uint32_t fog;
    uint32_t colour;
    uint32_t position;
    uint32_t depth;
    uint32_t fogInput;
};

std::string Named(std::string source, const FadeRegisters& registers)
{
    const std::pair<const char*, std::string> names[] = {
        {"rF", "r" + std::to_string(registers.fog)},      {"rO", "r" + std::to_string(registers.colour)},
        {"rA", "r" + std::to_string(registers.position)}, {"rD", "r" + std::to_string(registers.depth)},
        {"vF", "v" + std::to_string(registers.fogInput)},
    };
    for (const auto& name : names)
        for (size_t at = source.find(name.first); at != std::string::npos; at = source.find(name.first, at))
            source.replace(at, std::strlen(name.first), name.second);
    return source;
}

uint32_t Redirected(uint32_t parameter, const FadeRegisters& registers)
{
    const ShaderRegister reg = ShaderRegisterOf(parameter);
    if (reg.type == kInput && reg.number == registers.fogInput)
        return WithShaderRegister(parameter, kTemp, registers.fog);
    if (reg.type == kColourOutput)
        return WithShaderRegister(parameter, kTemp, registers.colour);
    return parameter;
}

template <size_t N>
void Append(std::vector<uint32_t>& tokens, const uint32_t (&added)[N])
{
    tokens.insert(tokens.end(), std::begin(added), std::end(added));
}

void AppendFadeDefinition(std::vector<uint32_t>& tokens)
{
    uint32_t values[4];
    std::memcpy(values, kFadeDefinition, sizeof(values));
    const uint32_t definition[] = {0x05000051u, 0xA00F0000u | kSoftParticleConstantFirst, values[0], values[1],
                                   values[2],   values[3]};
    Append(tokens, definition);
}
}

SoftParticleShader WithDepthFade(const uint32_t* code, uint32_t bytes)
{
    const size_t count = bytes / sizeof(uint32_t);
    if (!code || count < 2)
        return {{}, "it has no tokens"};
    const std::vector<ShaderInstruction> instructions = ShaderInstructions(code, count);
    const PixelShaderSurvey survey = SurveyOf(code, instructions);
    if (const char* refusal = RefusalOf(code, instructions, survey))
        return {{}, refusal};
    const FadeRegisters registers = {survey.temporaries, survey.temporaries + 1, survey.temporaries + 2,
                                     survey.temporaries + 3, survey.fogInput};
    const std::vector<uint32_t> before = AssembleShaderBody(Named(kViewDepthAndClientFog, registers));
    const std::vector<uint32_t> after = AssembleShaderBody(Named(kFadeBeforeTheScene, registers));
    if (before.empty() || after.empty())
        return {{}, "the fade could not be written"};
    SoftParticleShader soft;
    soft.tokens.push_back(code[0]);
    AppendFadeDefinition(soft.tokens);
    if (!survey.readsPosition)
        Append(soft.tokens, kPixelPositionDeclaration);
    Append(soft.tokens, kDepthSamplerDeclaration);
    for (const ShaderInstruction& instruction : instructions)
    {
        if (instruction.at == survey.bodyAt)
            soft.tokens.insert(soft.tokens.end(), before.begin(), before.end());
        const bool body = instruction.at >= survey.bodyAt;
        soft.tokens.push_back(code[instruction.at]);
        for (size_t at = instruction.at + 1; at <= instruction.at + instruction.length; ++at)
            soft.tokens.push_back(body && !Defines(instruction) ? Redirected(code[at], registers) : code[at]);
    }
    soft.tokens.insert(soft.tokens.end(), after.begin(), after.end());
    soft.tokens.push_back(kShaderEndToken);
    return soft;
}

bool FogsByClientConstant(const uint32_t* code, uint32_t bytes)
{
    const size_t count = bytes / sizeof(uint32_t);
    if (!code || count < 2)
        return false;
    bool writesFog = false;
    bool readsFogConstant = false;
    for (const ShaderInstruction& instruction : ShaderInstructions(code, count))
    {
        ShaderUsage usage = {};
        writesFog = writesFog || (DeclaresUsage(code, instruction, kOutput, usage) && usage.usage == kFogUsage);
        for (const ShaderRegister& reg : RegistersOf(code, instruction))
            readsFogConstant = readsFogConstant || (reg.type == kConst && reg.number == kClientFogConstant);
    }
    return writesFog && readsFogConstant;
}

SoftParticleBlend SoftParticleBlendOf(bool blended, uint32_t source, uint32_t destination)
{
    if (!blended)
        return {};
    if (source == kBlendSourceAlpha && (destination == kBlendInverseSourceAlpha || destination == kBlendOne))
        return {true, false, true, 0.0f};
    if (source == kBlendOne && (destination == kBlendOne || destination == kBlendInverseSourceAlpha))
        return {true, true, true, 0.0f};
    if ((source == kBlendDestinationColour && destination == kBlendZero) ||
        (source == kBlendZero && destination == kBlendSourceColour))
        return {true, true, false, 1.0f};
    if (source == kBlendDestinationColour && destination == kBlendSourceColour)
        return {true, true, false, 0.5f};
    return {};
}

float SoftParticleFadeYards(bool worn, float radius, float settingYards)
{
    if (worn)
        return 0.0f;
    return radius > 0.0f ? std::min(settingYards, kSoftParticleFadePerRadius * radius) : settingYards;
}

SoftParticleConstants SoftParticleConstantsFor(const SoftParticleDepth& depth, const SoftParticleBlend& blend,
                                               const float* clientFog, float fadeYards)
{
    return {{clientFog[0], clientFog[1], clientFog[2], kEncodedFogYards},
            {blend.neutral, blend.neutral, blend.neutral, 1.0f / std::max(fadeYards, kMinFadeYards)},
            {depth.texel[0], depth.texel[1], depth.atInfinity, depth.perInverseViewDepth},
            {blend.fadesColour ? 1.0f : 0.0f, blend.fadesAlpha ? 1.0f : 0.0f, depth.deepest, kNothingBehind}};
}

void EncodedDepthFog(float* clientFog)
{
    const float encoded[4] = {-1.0f / kEncodedFogYards, 1.0f, 1.0f, 0.0f};
    std::memcpy(clientFog, encoded, sizeof(encoded));
}
