/*
 * Copyright (C) 2026 WarcraftXL
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#include "grass_wind.h"

#include "log.h"
#include "shader_tokens.h"
#include "vertex_shader_survey.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>

namespace
{
constexpr const char* kInjectionAnchor = "add r0, r0, c3";
constexpr uint32_t kUnitConstant = 13;
constexpr uint32_t kBladeTexcoord = 3;
constexpr uint32_t kBlendWeightUsage = 1;
constexpr uint32_t kBlendIndicesUsage = 2;
constexpr float kTwoPi = 6.2831853f;
constexpr float kDegrees = kTwoPi / 360.0f;
constexpr float kRepulsionEpsilon = 1.0e-3f;
constexpr float kBladeJitter = 1.7f;
constexpr float kBladeHashX = 0.737f;
constexpr float kBladeHashY = 1.311f;
constexpr float kCrossWaveSpeedRatio = 1.37f;
constexpr float kMinWavelength = 0.1f;
constexpr float kMinShape = 0.01f;

constexpr float kWindHeadingDegrees = 45.0f;
constexpr float kWindSpeed = 3.0f;
constexpr float kWindAmplitude = 0.060f;
constexpr float kWindWavelength = 18.0f;
constexpr float kCrossAmplitude = 0.02f;
constexpr float kCrossWavelength = 6.5f;
constexpr float kCrossHeadingDegrees = 35.0f;
constexpr float kWindLean = 0.35f;
constexpr float kBladeVariance = 0.6f;
constexpr float kSwayDistanceFade = 0.015f;
constexpr float kStillBase = 0.3f;

constexpr float kPartingRadius = 2.0f;
constexpr float kPartingCentre = 0.5f;
constexpr float kPartingEdge = 0.0f;
constexpr float kPartingConeHeight = 0.5f;
constexpr float kPartingMinHeight = 0.3f;

const char* const kMotionRepulsion = "    dp3 r2.x, c0, r0\n"
                                  "    dp3 r2.y, c1, r0\n"
                                  "    add r2.xy, r2, c14\n"
                                  "    mov r4.xy, r2\n"
                                  "    dp3 r3.z, c2, r0\n"
                                  "    add r3.z, r3.z, c14.z\n"
                                  "    add r3.z, r3.z, -c16.z\n"
                                  "    add r3.z, r3.z, -c15.z\n"
                                  "    mul_sat r4.z, r3.z, c15.x\n"
                                  "    add r2.xy, r2, -c16\n"
                                  "    mul r2.z, r2.x, r2.x\n"
                                  "    mad r2.z, r2.y, r2.y, r2.z\n"
                                  "    add r2.z, r2.z, c15.w\n"
                                  "    rsq r2.w, r2.z\n"
                                  "    mul r3.x, r2.z, r2.w\n"
                                  "    mul_sat r3.y, r3.x, c15.y\n"
                                  "    mad r3.y, c17.x, r3.y, c17.y\n"
                                  "    slt r3.z, r3.x, c17.z\n"
                                  "    mul r3.y, r3.y, r3.z\n"
                                  "    mul r3.y, r3.y, r4.z\n"
                                  "    mul r3.y, r3.y, r2.w\n"
                                  "    mul r2.xy, r2, r3.y\n";

const char* const kStockWeighting = "    add r5.z, c13.y, -v3.y\n"
                                    "    add r5.z, r5.z, c21.z\n"
                                    "    mul_sat r5.z, r5.z, c21.w\n";

const char* const kSampledWeighting = "    mov r5, c13.x\n"
                                      "    mov r5.xy, v3\n"
                                      "    texldl r5, r5, s0\n"
                                      "    slt r4.w, r5.x, c13.x\n"
                                      "    mad r2.xy, r2, -r4.w, r2\n"
                                      "    max r5.z, r5.x, c13.x\n";

const char* const kWeightSamplerDeclaration = "    dcl_2d s0\n";
constexpr uint32_t kWeightSamplerDeclarationTokens[] = {0x0200001Fu, 0x90000000u, 0xA00F0800u};

const char* const kMotionSway = "    mul r5.z, r5.z, r5.z\n"
                                  "    mov r5.w, c13.y\n"
                                  "    mad r5.w, r0.z, c20.w, r5.w\n"
                                  "    rcp r5.w, r5.w\n"
                                  "    mul r5.z, r5.z, r5.w\n"
                                  "    mul r3.x, r4.x, c20.x\n"
                                  "    mad r3.x, r4.y, c20.y, r3.x\n"
                                  "    frc r3.x, r3.x\n"
                                  "    mad r2.z, r3.x, c21.y, c21.x\n"
                                  "    mul r5.z, r5.z, r2.z\n"
                                  "    mul r3.x, r3.x, c20.z\n"
                                  "    mul r3.y, r4.x, c18.z\n"
                                  "    mad r3.y, r4.y, c18.w, r3.y\n"
                                  "    add r3.y, r3.y, r3.x\n"
                                  "    add r3.y, r3.y, c17.w\n"
                                  "    mul r3.z, r4.x, c19.z\n"
                                  "    mad r3.z, r4.y, c19.w, r3.z\n"
                                  "    add r3.z, r3.z, r3.x\n"
                                  "    add r3.z, r3.z, c14.w\n"
                                  "    sincos r4.xy, r3.y\n"
                                  "    add r4.w, r4.y, c16.w\n"
                                  "    sincos r5.xy, r3.z\n"
                                  "    mul r3.zw, c18.xxxy, r4.wwww\n"
                                  "    mad r3.zw, c19.xxxy, r5.yyyy, r3\n"
                                  "    mul r3.zw, r3, r5.zzzz\n"
                                  "    add r2.xy, r2, r3.zwzw\n"
                                  "    mul r3.xyz, c0, r2.x\n"
                                  "    mad r3.xyz, c1, r2.y, r3.xyz\n"
                                  "    add r0.xyz, r0, r3\n";

bool IsAnchor(const uint32_t* code, const ShaderInstruction& instruction, const std::vector<uint32_t>& anchor)
{
    return instruction.length + 1 == anchor.size() &&
           std::equal(anchor.begin(), anchor.end(), code + instruction.at);
}

const ShaderInstruction* AnchorIn(const uint32_t* code, const std::vector<ShaderInstruction>& instructions)
{
    const std::vector<uint32_t>& anchor = GrassAnchorTokens();
    for (const ShaderInstruction& instruction : instructions)
        if (IsAnchor(code, instruction, anchor))
            return &instruction;
    return nullptr;
}

struct GrassVerdict
{
    bool grass = false;
    bool samplerFree = true;
    bool grassLike = false;
    std::string reason;
};

struct ShaderInputs
{
    bool unitConstant = false;
    bool bladeTexcoord = false;
    bool skinned = false;
    bool samplerFree = true;
    std::vector<uint32_t> motionConstantsRead;
};

ShaderInputs InputsOf(const uint32_t* code, const std::vector<ShaderInstruction>& instructions)
{
    ShaderInputs inputs;
    for (const ShaderInstruction& instruction : instructions)
    {
        ShaderUsage declared = {};
        if (DeclaresUsage(code, instruction, kInput, declared))
            inputs.skinned |= declared.usage == kBlendWeightUsage || declared.usage == kBlendIndicesUsage;
        for (const ShaderRegister& reg : RegistersOf(code, instruction))
        {
            inputs.samplerFree &= reg.type != kSampler;
            inputs.unitConstant |= instruction.opcode == kDef && reg.type == kConst && reg.number == kUnitConstant;
            inputs.bladeTexcoord |= reg.type == kInput && reg.number == kBladeTexcoord;
            if (reg.type == kConst && reg.number >= kGrassConstantFirst && reg.number <= kGrassConstantLast &&
                std::find(inputs.motionConstantsRead.begin(), inputs.motionConstantsRead.end(), reg.number) ==
                    inputs.motionConstantsRead.end())
                inputs.motionConstantsRead.push_back(reg.number);
        }
    }
    std::sort(inputs.motionConstantsRead.begin(), inputs.motionConstantsRead.end());
    return inputs;
}

std::string ConstantList(const std::vector<uint32_t>& numbers)
{
    std::string text;
    for (uint32_t number : numbers)
        text += (text.empty() ? "c" : ", c") + std::to_string(number);
    return text;
}

GrassVerdict GrassVerdictOf(const uint32_t* code, const std::vector<ShaderInstruction>& instructions)
{
    if (code[0] != kVertexShader30Version)
        return {false, true, false, "not a vs_3_0 shader"};
    if (!AnchorIn(code, instructions))
        return {false, true, false, "no view-space step"};
    const ShaderInputs inputs = InputsOf(code, instructions);
    const bool grassLike = inputs.unitConstant && inputs.bladeTexcoord && !inputs.skinned;
    if (!inputs.motionConstantsRead.empty())
        return {false, true, grassLike,
                "reads " + ConstantList(inputs.motionConstantsRead) + ", which the motion needs" +
                    (grassLike ? "; defines c13, reads v3 and is not skinned, like the grass shader" : "")};
    if (!inputs.unitConstant)
        return {false, true, false, "defines no c13"};
    if (!inputs.bladeTexcoord)
        return {false, true, false, "reads no blade texcoord v3"};
    return {true, inputs.samplerFree, true, ""};
}

GrassBladeInput& TakenBladeInput()
{
    static GrassBladeInput input;
    return input;
}

GrassBladeInput BladeInputOf(const uint32_t* code, const std::vector<ShaderInstruction>& instructions)
{
    for (const ShaderInstruction& instruction : instructions)
    {
        ShaderUsage declared = {};
        if (DeclaresUsage(code, instruction, kInput, declared) &&
            ShaderRegisterOf(code[instruction.at + 2]).number == kBladeTexcoord)
            return {true, declared.usage, declared.index};
    }
    return {};
}

SwayingGrassShader BuildGrassShader(const uint32_t* code, uint32_t bytes, bool vertexTextures)
{
    const std::vector<ShaderInstruction> instructions = ShaderInstructions(code, bytes / sizeof(uint32_t));
    if (!AnchorIn(code, instructions))
        return {};
    const GrassVerdict verdict = GrassVerdictOf(code, instructions);
    VF_LOG_INFO("grass: the %u-byte vertex shader moves its vertices with \"%s\"; %s%s", bytes, kInjectionAnchor,
                verdict.grass ? "taken for grass" : "not grass: ", verdict.reason.c_str());
    if (verdict.grassLike && !verdict.grass)
        LogShaderTokens("grass: the shader like the grass shader",
                        std::vector<uint32_t>(code, code + bytes / sizeof(uint32_t)));
    if (!verdict.grass)
        return {};
    const GrassBladeInput input = BladeInputOf(code, instructions);
    TakenBladeInput() = input;
    VF_LOG_INFO("grass: the blade texcoord v3 is declared with usage %u index %u%s", input.usage, input.usageIndex,
                input.found ? "" : " (no dcl found)");
    SwayingGrassShader swaying;
    swaying.sampledWeights = vertexTextures && verdict.samplerFree;
    swaying.tokens = WithGrassMotion(code, bytes, swaying.sampledWeights);
    if (swaying.tokens.empty())
        VF_LOG_INFO("grass: the grass motion could not be written; the %u-byte grass shader stays still", bytes);
    else
        VF_LOG_INFO("grass: wind added to the %u-byte grass shader (%u bytes now), %s", bytes,
                    static_cast<unsigned>(swaying.tokens.size() * sizeof(uint32_t)),
                    swaying.sampledWeights ? "each vertex weighed by its height in its blade, read from a weight "
                                             "map of the grass texture"
                    : vertexTextures       ? "weighed by its texcoord v, since the shader samples a texture itself"
                                           : "weighed by its texcoord v, since the device reads no R32F vertex "
                                             "textures");
    return swaying;
}

float Clamped(float value, float low, float high)
{
    return std::min(std::max(value, low), high);
}
}

std::string GrassMotionSource(bool sampledWeights)
{
    return std::string(kMotionRepulsion) + (sampledWeights ? kSampledWeighting : kStockWeighting) + kMotionSway;
}

const std::vector<uint32_t>& GrassMotionTokens(bool sampledWeights)
{
    static const std::vector<uint32_t> stock = AssembleShaderBody(GrassMotionSource(false));
    static const std::vector<uint32_t> sampled = AssembleShaderBody(GrassMotionSource(true));
    return sampledWeights ? sampled : stock;
}

const char* GrassWeightSamplerSource()
{
    return kWeightSamplerDeclaration;
}

const std::vector<uint32_t>& GrassAnchorTokens()
{
    static const std::vector<uint32_t> tokens = AssembleShaderBody(kInjectionAnchor);
    return tokens;
}

bool IsGrassShader(const uint32_t* code, uint32_t bytes)
{
    if (!code || bytes < sizeof(uint32_t))
        return false;
    return GrassVerdictOf(code, ShaderInstructions(code, bytes / sizeof(uint32_t))).grass;
}

std::vector<uint32_t> WithGrassMotion(const uint32_t* code, uint32_t bytes, bool sampledWeights)
{
    const std::vector<uint32_t>& motion = GrassMotionTokens(sampledWeights);
    const size_t count = bytes / sizeof(uint32_t);
    const std::vector<ShaderInstruction> instructions =
        code ? ShaderInstructions(code, count) : std::vector<ShaderInstruction>{};
    const ShaderInstruction* anchor = AnchorIn(code, instructions);
    if (motion.empty() || !anchor || code[0] != kVertexShader30Version)
        return {};
    const size_t after = anchor->at + 1 + anchor->length;
    std::vector<uint32_t> swaying(code, code + after);
    if (sampledWeights)
        swaying.insert(swaying.begin() + 1, std::begin(kWeightSamplerDeclarationTokens),
                       std::end(kWeightSamplerDeclarationTokens));
    swaying.insert(swaying.end(), motion.begin(), motion.end());
    swaying.insert(swaying.end(), code + after, code + count);
    return swaying;
}

GrassBladeInput GrassShaderBladeInput()
{
    return TakenBladeInput();
}

float GrassStillBase()
{
    return Clamped(kStillBase, 0.0f, 0.9f);
}

float GrassSwayWeightAt(float texcoordV)
{
    const float stillBase = GrassStillBase();
    const float above = Clamped((1.0f - texcoordV - stillBase) / (1.0f - stillBase), 0.0f, 1.0f);
    return above * above;
}

const SwayingGrassShader* SwayingGrassShaderFor(const uint32_t* code, uint32_t bytes, bool vertexTextures)
{
    static std::map<std::pair<uint32_t, bool>, SwayingGrassShader> built;
    if (!code || bytes == 0)
        return nullptr;
    const std::pair<uint32_t, bool> key(ShaderCodeHash(code, bytes), vertexTextures);
    auto found = built.find(key);
    if (found == built.end())
        found = built.emplace(key, BuildGrassShader(code, bytes, vertexTextures)).first;
    return found->second.tokens.empty() ? nullptr : &found->second;
}

void GrassWindConstants(const GrassWindFrame& frame, const GrassWindTuning& tuning,
                        float out[kGrassConstantCount][4])
{
    const float heading = kWindHeadingDegrees * kDegrees;
    const float crossHeading = (kWindHeadingDegrees + kCrossHeadingDegrees) * kDegrees;
    const float waveNumber = kTwoPi / std::max(kWindWavelength, kMinWavelength);
    const float crossWaveNumber = kTwoPi / std::max(kCrossWavelength, kMinWavelength);
    const float strength = tuning.sway ? std::max(tuning.strength, 0.0f) : 0.0f;
    const float amplitude = kWindAmplitude * strength;
    const float crossAmplitude = kCrossAmplitude * strength;
    const float lean = tuning.sway ? kWindLean : 0.0f;
    const float phase = static_cast<float>(-std::fmod(waveNumber * kWindSpeed * frame.seconds, kTwoPi));
    const float crossPhase =
        static_cast<float>(-std::fmod(crossWaveNumber * kWindSpeed * kCrossWaveSpeedRatio * frame.seconds, kTwoPi));
    const bool parting = tuning.parting && frame.focusValid;
    const float centre = parting ? kPartingCentre : 0.0f;
    const float edge = parting ? kPartingEdge : 0.0f;
    const float* unit = frame.focusValid ? frame.focus : frame.camera;
    const float variance = Clamped(kBladeVariance, 0.0f, 1.0f);
    const float stillBase = GrassStillBase();
    const float rows[kGrassConstantCount][4] = {
        {frame.camera[0], frame.camera[1], frame.camera[2], crossPhase},
        {1.0f / std::max(kPartingConeHeight, kMinShape), 1.0f / std::max(kPartingRadius, kMinShape),
         kPartingMinHeight, kRepulsionEpsilon},
        {unit[0], unit[1], unit[2], lean},
        {edge - centre, centre, kPartingRadius, phase},
        {std::cos(heading) * amplitude, std::sin(heading) * amplitude, std::cos(heading) * waveNumber,
         std::sin(heading) * waveNumber},
        {std::cos(crossHeading) * crossAmplitude, std::sin(crossHeading) * crossAmplitude,
         std::cos(crossHeading) * crossWaveNumber, std::sin(crossHeading) * crossWaveNumber},
        {kBladeHashX, kBladeHashY, kBladeJitter, kSwayDistanceFade},
        {1.0f - variance * 0.5f, variance, -stillBase, 1.0f / (1.0f - stillBase)},
    };
    std::memcpy(out, rows, sizeof(rows));
}
