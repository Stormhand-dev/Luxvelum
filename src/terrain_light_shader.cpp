#include "terrain_light_shader.h"

#include "shader_tokens.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

namespace
{
constexpr uint32_t kVertexShader3 = 0xFFFE0300u;
constexpr uint32_t kTexcoordUsage = 5;
constexpr uint32_t kViewPositionTexcoord = 7;
constexpr uint32_t kShadowedViewPositionTexcoord = 3;
constexpr uint32_t kVertexOutputs = 12;
constexpr uint32_t kPixelInputs = 10;
constexpr uint32_t kPixelTemporaries = 32;
constexpr uint32_t kLightingTemporaries = 5;
constexpr uint32_t kViewTranslation = 3;
constexpr uint32_t kSunDirection = 24;
constexpr uint32_t kBlackConstant = 252;
constexpr uint32_t kClientLightColours[] = {29, 32, 35, 237, 240, 243, 246, 249};
constexpr uint32_t kWholeMask = 0xFu << 16;
constexpr uint32_t kPlainSwizzle = 0xE4u << 16;
constexpr uint32_t kSwizzleMask = 0xFFu << 16;
constexpr uint32_t kModifierMask = 0xFu << 24;
constexpr float kLightingDefinition[4] = {0.5f, 1.0f, 0.0f, 0.0f};
constexpr float kBlack[4] = {};

constexpr const char* kNormalOfTheSurface = "    mov rC, vC\n"
                                            "    mov rK, c219.y\n"
                                            "    dp3 rN.w, vF.yzww, vF.yzww\n"
                                            "    rsq rN.w, rN.w\n"
                                            "    mul rN.xyz, vF.yzww, rN.w\n"
                                            "    mov rS, c219.z\n";

constexpr const char* kOneLight = "    add rL.xyz, cP, -vP\n"
                                  "    dp3 rL.w, rL, rL\n"
                                  "    rsq rN.w, rL.w\n"
                                  "    dp3 rL.x, rL, rN\n"
                                  "    mul_sat rL.x, rL.x, rN.w\n"
                                  "    rcp rN.w, rN.w\n"
                                  "    mul rL.y, rL.w, cP.w\n"
                                  "    mad_sat rL.y, -rL.y, rL.y, rK\n"
                                  "    mul rL.y, rL.y, rL.y\n"
                                  "    mul rL.x, rL.x, rL.y\n"
                                  "    mad rL.z, rN.w, cA.y, cA.x\n"
                                  "    mad rL.z, rL.w, cA.z, rL.z\n"
                                  "    rcp rL.z, rL.z\n"
                                  "    mul rL.x, rL.x, rL.z\n"
                                  "    mad rS.xyz, cC, rL.x, rS\n";

constexpr const char* kLitColour = "    max rL.xyz, rC, c219.x\n"
                                   "    mad rS.xyz, rS, c219.x, rC\n"
                                   "    min rC.xyz, rS, rL\n";

using Names = std::vector<std::pair<const char*, std::string>>;

std::string Named(std::string source, const Names& names)
{
    for (const auto& name : names)
        for (size_t at = source.find(name.first); at != std::string::npos; at = source.find(name.first, at))
            source.replace(at, std::strlen(name.first), name.second);
    return source;
}

std::string RegisterName(char letter, uint32_t number)
{
    return letter + std::to_string(number);
}

void Append(std::vector<uint32_t>& tokens, const std::vector<uint32_t>& added)
{
    tokens.insert(tokens.end(), added.begin(), added.end());
}

std::vector<uint32_t> Definition(uint32_t constant, const float (&values)[4])
{
    uint32_t bits[4];
    std::memcpy(bits, values, sizeof(bits));
    return {0x05000051u, ShaderRegisterBits(kConst, constant) | kWholeMask, bits[0], bits[1], bits[2], bits[3]};
}

std::vector<uint32_t> TexcoordDeclaration(uint32_t type, uint32_t number, uint32_t index)
{
    return {0x0200001Fu, 0x80000000u | kTexcoordUsage | (index << 16), ShaderRegisterBits(type, number) | (0x7u << 16)};
}

bool Declares(const ShaderInstruction& instruction)
{
    return instruction.opcode == kDcl || Defines(instruction);
}

bool Reads(const uint32_t* code, const ShaderInstruction& instruction, uint32_t type, uint32_t number)
{
    for (size_t at = instruction.at + 2; at <= instruction.at + instruction.length; ++at)
    {
        const ShaderRegister reg = ShaderRegisterOf(code[at]);
        if (reg.type == type && reg.number == number)
            return true;
    }
    return false;
}

struct TerrainVertexSurvey
{
    int positionSteps = 0;
    int sunSteps = 0;
    size_t positionAt = 0;
    size_t sunAt = 0;
    uint32_t position = 0;
    uint32_t normal = 0;
    uint32_t outputs = 0;
    uint32_t fogOutput = 0;
    size_t fogDeclarationAt = 0;
    bool fogs = false;
    bool plainNormal = false;
    bool takenTexcoord = false;
    bool usesBlackConstant = false;
};

TerrainVertexSurvey SurveyVertexShader(const uint32_t* code, const std::vector<ShaderInstruction>& instructions)
{
    TerrainVertexSurvey survey;
    for (const ShaderInstruction& instruction : instructions)
    {
        ShaderUsage usage = {};
        if (DeclaresUsage(code, instruction, kOutput, usage))
        {
            const uint32_t number = ShaderRegisterOf(code[instruction.at + 2]).number;
            survey.outputs = std::max(survey.outputs, number + 1);
            survey.takenTexcoord = survey.takenTexcoord || (usage.usage == kTexcoordUsage &&
                                                            usage.index == kViewPositionTexcoord);
            if (usage.usage == kFogUsage)
            {
                survey.fogs = true;
                survey.fogOutput = number;
                survey.fogDeclarationAt = instruction.at;
            }
        }
        for (const ShaderRegister& reg : RegistersOf(code, instruction))
            survey.usesBlackConstant =
                survey.usesBlackConstant || (reg.type == kConst && reg.number == kBlackConstant);
        if (Declares(instruction))
            continue;
        const ShaderRegister written = ShaderRegisterOf(code[instruction.at + 1]);
        if (instruction.opcode == kAdd && written.type == kTemp && instruction.length == 3 &&
            Reads(code, instruction, kConst, kViewTranslation) &&
            Reads(code, instruction, kTemp, written.number))
        {
            ++survey.positionSteps;
            survey.positionAt = instruction.at;
            survey.position = written.number;
        }
        if (instruction.opcode == kDp3 && Reads(code, instruction, kConst, kSunDirection))
        {
            const uint32_t source = ShaderRegisterOf(code[instruction.at + 2]).type == kTemp
                                        ? code[instruction.at + 2]
                                        : code[instruction.at + 3];
            ++survey.sunSteps;
            survey.sunAt = instruction.at;
            survey.normal = ShaderRegisterOf(source).number;
            survey.plainNormal = ShaderRegisterOf(source).type == kTemp &&
                                 (source & (kSwizzleMask | kModifierMask)) == kPlainSwizzle;
        }
    }
    return survey;
}

const char* VertexRefusal(const uint32_t* code, const TerrainVertexSurvey& survey)
{
    if (code[0] != kVertexShader3)
        return "not a vs_3_0 shader";
    if (survey.positionSteps != 1 || survey.sunSteps != 1 || !survey.plainNormal || !survey.fogs)
        return "not built like the client's terrain shader";
    if (survey.takenTexcoord || survey.outputs >= kVertexOutputs || survey.usesBlackConstant)
        return "leaves no room for the surface";
    return nullptr;
}

uint32_t WithoutClientLight(uint32_t parameter)
{
    const ShaderRegister reg = ShaderRegisterOf(parameter);
    const bool lightColour = reg.type == kConst && std::find(std::begin(kClientLightColours),
                                                             std::end(kClientLightColours),
                                                             reg.number) != std::end(kClientLightColours);
    return lightColour ? WithShaderRegister(parameter, kConst, kBlackConstant) : parameter;
}

struct TerrainPixelSurvey
{
    uint32_t temporaries = 0;
    uint32_t inputs = 0;
    uint32_t colourInput = 0;
    uint32_t fogInput = 0;
    uint32_t positionInput = 0;
    size_t fogDeclarationAt = 0;
    size_t bodyAt = 0;
    bool readsColour = false;
    bool readsFog = false;
    bool readsPosition = false;
    bool takenTexcoord = false;
    bool usesLightConstants = false;
};

TerrainPixelSurvey SurveyPixelShader(const uint32_t* code, const std::vector<ShaderInstruction>& instructions)
{
    TerrainPixelSurvey survey;
    for (const ShaderInstruction& instruction : instructions)
    {
        ShaderUsage usage = {};
        if (DeclaresUsage(code, instruction, kInput, usage))
        {
            const uint32_t number = ShaderRegisterOf(code[instruction.at + 2]).number;
            survey.inputs = std::max(survey.inputs, number + 1);
            if (usage.usage == kColourUsage && usage.index == 0)
            {
                survey.readsColour = true;
                survey.colourInput = number;
            }
            if (usage.usage == kFogUsage)
            {
                survey.readsFog = true;
                survey.fogInput = number;
                survey.fogDeclarationAt = instruction.at;
            }
            if (usage.usage == kTexcoordUsage && usage.index == kShadowedViewPositionTexcoord)
            {
                survey.readsPosition = true;
                survey.positionInput = number;
            }
            survey.takenTexcoord = survey.takenTexcoord || (usage.usage == kTexcoordUsage &&
                                                            usage.index == kViewPositionTexcoord);
        }
        if (!Declares(instruction) && survey.bodyAt == 0)
            survey.bodyAt = instruction.at;
        for (const ShaderRegister& reg : RegistersOf(code, instruction))
        {
            if (reg.type == kTemp && !Declares(instruction))
                survey.temporaries = std::max(survey.temporaries, reg.number + 1);
            survey.usesLightConstants = survey.usesLightConstants || (reg.type == kConst &&
                                                                      reg.number >= kTerrainLightConstantFirst);
        }
    }
    return survey;
}

const char* PixelRefusal(const uint32_t* code, const TerrainPixelSurvey& survey)
{
    if (code[0] != kPixelShader30Version)
        return "not a ps_3_0 shader";
    if (!survey.readsColour || !survey.readsFog || survey.bodyAt == 0)
        return "takes no light or fog from the vertex shader";
    if (survey.takenTexcoord || (!survey.readsPosition && survey.inputs >= kPixelInputs) ||
        survey.usesLightConstants || survey.temporaries + kLightingTemporaries > kPixelTemporaries)
        return "leaves no room for the lights";
    return nullptr;
}

std::string LightingSource(const TerrainPixelSurvey& survey, uint32_t positionInput, int lights)
{
    const uint32_t first = survey.temporaries;
    const Names registers = {
        {"rC", RegisterName('r', first)},     {"rN", RegisterName('r', first + 1)},
        {"rS", RegisterName('r', first + 2)}, {"rL", RegisterName('r', first + 3)},
        {"rK", RegisterName('r', first + 4)}, {"vC", RegisterName('v', survey.colourInput)},
        {"vF", RegisterName('v', survey.fogInput)}, {"vP", RegisterName('v', positionInput)},
    };
    std::string source = kNormalOfTheSurface;
    for (int light = 0; light < lights; ++light)
    {
        const uint32_t constant = kTerrainLightConstantFirst + kRegistersPerTerrainLight * light;
        source += Named(kOneLight, {{"cP", RegisterName('c', constant)},
                                    {"cC", RegisterName('c', constant + 1)},
                                    {"cA", RegisterName('c', constant + 2)}});
    }
    return Named(source + kLitColour, registers);
}
}

bool IsTerrainVertexShader(const uint32_t* code, uint32_t bytes)
{
    const size_t count = bytes / sizeof(uint32_t);
    return code && count > 1 && !VertexRefusal(code, SurveyVertexShader(code, ShaderInstructions(code, count)));
}

TerrainShader WithSurfaceForLights(const uint32_t* code, uint32_t bytes)
{
    const size_t count = bytes / sizeof(uint32_t);
    if (!code || count < 2)
        return {{}, "it has no tokens"};
    const std::vector<ShaderInstruction> instructions = ShaderInstructions(code, count);
    const TerrainVertexSurvey survey = SurveyVertexShader(code, instructions);
    if (const char* refusal = VertexRefusal(code, survey))
        return {{}, refusal};
    const std::vector<uint32_t> position = AssembleShaderBody(
        "mov " + RegisterName('o', survey.outputs) + ".xyz, " + RegisterName('r', survey.position));
    const std::vector<uint32_t> normal = AssembleShaderBody(
        "mov " + RegisterName('o', survey.fogOutput) + ".yzw, " + RegisterName('r', survey.normal) + ".xxyz");
    if (position.empty() || normal.empty())
        return {{}, "the surface could not be written"};
    TerrainShader lit;
    lit.tokens.push_back(code[0]);
    Append(lit.tokens, Definition(kBlackConstant, kBlack));
    Append(lit.tokens, TexcoordDeclaration(kOutput, survey.outputs, kViewPositionTexcoord));
    for (const ShaderInstruction& instruction : instructions)
    {
        if (instruction.at == survey.sunAt)
            Append(lit.tokens, normal);
        lit.tokens.push_back(code[instruction.at]);
        for (size_t at = instruction.at + 1; at <= instruction.at + instruction.length; ++at)
            lit.tokens.push_back(Declares(instruction) ? code[at] : WithoutClientLight(code[at]));
        if (instruction.at == survey.fogDeclarationAt)
            lit.tokens.back() |= kWholeMask;
        if (instruction.at == survey.positionAt)
            Append(lit.tokens, position);
    }
    lit.tokens.push_back(kShaderEndToken);
    return lit;
}

TerrainShader WithTerrainLights(const uint32_t* code, uint32_t bytes, int lights)
{
    const size_t count = bytes / sizeof(uint32_t);
    if (!code || count < 2)
        return {{}, "it has no tokens"};
    const std::vector<ShaderInstruction> instructions = ShaderInstructions(code, count);
    const TerrainPixelSurvey survey = SurveyPixelShader(code, instructions);
    if (const char* refusal = PixelRefusal(code, survey))
        return {{}, refusal};
    const uint32_t positionInput = survey.readsPosition ? survey.positionInput : survey.inputs;
    const std::vector<uint32_t> lighting =
        AssembleShaderBody(LightingSource(survey, positionInput, std::clamp(lights, 1, kMaxTerrainLights)));
    if (lighting.empty())
        return {{}, "the lights could not be written"};
    TerrainShader lit;
    lit.tokens.push_back(code[0]);
    Append(lit.tokens, Definition(kTerrainLightDefinition, kLightingDefinition));
    if (!survey.readsPosition)
        Append(lit.tokens, TexcoordDeclaration(kInput, positionInput, kViewPositionTexcoord));
    for (const ShaderInstruction& instruction : instructions)
    {
        if (instruction.at == survey.bodyAt)
            Append(lit.tokens, lighting);
        lit.tokens.push_back(code[instruction.at]);
        for (size_t at = instruction.at + 1; at <= instruction.at + instruction.length; ++at)
        {
            const ShaderRegister reg = ShaderRegisterOf(code[at]);
            const bool light = !Declares(instruction) && reg.type == kInput && reg.number == survey.colourInput;
            lit.tokens.push_back(light ? WithShaderRegister(code[at], kTemp, survey.temporaries) : code[at]);
        }
        if (instruction.at == survey.fogDeclarationAt)
            lit.tokens.back() |= kWholeMask;
    }
    lit.tokens.push_back(kShaderEndToken);
    return lit;
}

int TerrainLightStep(int lights)
{
    for (int step : kTerrainLightSteps)
        if (lights <= step)
            return step;
    return kMaxTerrainLights;
}
