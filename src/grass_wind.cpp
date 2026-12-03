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

#include <windows.h>
#include <d3dcommon.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>

namespace
{
using DisassembleFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, UINT, LPCSTR, ID3DBlob**);
using AssembleFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, UINT,
                                     ID3DBlob**, ID3DBlob**);

constexpr const char* kShaderCompiler = "d3dcompiler_47.dll";
constexpr const char* kInjectionAnchor = "add r0, r0, c3";
constexpr const char* kUnitConstant = "def c13";
constexpr const char* kBladeTexcoord = "v3";
constexpr const char* const kMotionConstants[] = {"c14", "c15", "c16", "c17", "c18", "c19", "c20", "c21"};
constexpr uint32_t kFnvOffset = 2166136261u;
constexpr uint32_t kFnvPrime = 16777619u;
constexpr const char* kAssembledName = "grassMotion";
constexpr float kTwoPi = 6.2831853f;
constexpr float kDegrees = kTwoPi / 360.0f;
constexpr float kRepulsionEpsilon = 1.0e-3f;
constexpr float kBladeJitter = 1.7f;
constexpr float kBladeHashX = 0.737f;
constexpr float kBladeHashY = 1.311f;
constexpr float kCrossWaveSpeedRatio = 1.37f;
constexpr float kMinWavelength = 0.1f;
constexpr float kMinShape = 0.01f;
constexpr int kPlainDecimalDigits = 20;
constexpr size_t kPlainDecimalLength = 64;
constexpr const char* kErrorLinePrefix = "Line ";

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

const char* const kMotionInject = "    dp3 r2.x, c0, r0\n"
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
                                  "    mul r2.xy, r2, r3.y\n"
                                  "    add r5.z, c13.y, -v3.y\n"
                                  "    add r5.z, r5.z, c21.z\n"
                                  "    mul_sat r5.z, r5.z, c21.w\n"
                                  "    mul r5.z, r5.z, r5.z\n"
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

struct BlobRelease
{
    void operator()(ID3DBlob* blob) const
    {
        if (blob)
            blob->Release();
    }
};
using Blob = std::unique_ptr<ID3DBlob, BlobRelease>;

struct Compiler
{
    DisassembleFn disassemble = nullptr;
    AssembleFn assemble = nullptr;
};

const Compiler& TheCompiler()
{
    static const Compiler compiler = [] {
        Compiler loaded;
        HMODULE module = GetModuleHandleA(kShaderCompiler);
        if (!module)
            module = LoadLibraryA(kShaderCompiler);
        if (module)
        {
            loaded.disassemble = reinterpret_cast<DisassembleFn>(GetProcAddress(module, "D3DDisassemble"));
            loaded.assemble = reinterpret_cast<AssembleFn>(GetProcAddress(module, "D3DAssemble"));
        }
        return loaded;
    }();
    return compiler;
}

std::string BlobText(ID3DBlob* blob)
{
    return std::string(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize());
}

std::vector<uint32_t> BlobTokens(ID3DBlob* blob)
{
    std::vector<uint32_t> tokens(blob->GetBufferSize() / sizeof(uint32_t));
    std::memcpy(tokens.data(), blob->GetBufferPointer(), tokens.size() * sizeof(uint32_t));
    return tokens;
}

bool UsesRegister(const std::string& disassembly, const char* name)
{
    const size_t length = std::strlen(name);
    for (size_t at = disassembly.find(name); at != std::string::npos; at = disassembly.find(name, at + 1))
    {
        const char after = at + length < disassembly.size() ? disassembly[at + length] : '\0';
        const char before = at > 0 ? disassembly[at - 1] : ' ';
        if (!std::isalnum(static_cast<unsigned char>(after)) && !std::isalnum(static_cast<unsigned char>(before)))
            return true;
    }
    return false;
}

uint32_t CodeHash(const uint32_t* code, uint32_t bytes)
{
    uint32_t hash = kFnvOffset;
    const unsigned char* data = reinterpret_cast<const unsigned char*>(code);
    for (uint32_t i = 0; i < bytes; ++i)
        hash = (hash ^ data[i]) * kFnvPrime;
    return hash;
}

std::string Disassembly(const uint32_t* code, uint32_t bytes)
{
    const Compiler& compiler = TheCompiler();
    ID3DBlob* text = nullptr;
    if (!compiler.disassemble || FAILED(compiler.disassemble(code, bytes, 0, nullptr, &text)) || !text)
        return {};
    const Blob held(text);
    return BlobText(text);
}

std::string SourceLine(const std::string& source, const std::string& message)
{
    const size_t at = message.find(kErrorLinePrefix);
    if (at == std::string::npos)
        return {};
    const long number = std::strtol(message.c_str() + at + std::strlen(kErrorLinePrefix), nullptr, 10);
    size_t start = 0;
    for (long line = 1; line < number && start != std::string::npos; ++line)
    {
        start = source.find('\n', start);
        start = start == std::string::npos ? start : start + 1;
    }
    if (number < 1 || start == std::string::npos)
        return {};
    return source.substr(start, source.find('\n', start) - start);
}

bool AssembleInto(const std::string& source, std::vector<uint32_t>& tokens, std::string& message)
{
    ID3DBlob* assembled = nullptr;
    ID3DBlob* errors = nullptr;
    const HRESULT hr = TheCompiler().assemble(source.c_str(), source.size(), kAssembledName, nullptr, nullptr, 0,
                                              &assembled, &errors);
    const Blob shader(assembled);
    const Blob messages(errors);
    message = errors ? BlobText(errors) : "no message";
    if (FAILED(hr) || !assembled)
        return false;
    tokens = BlobTokens(assembled);
    return true;
}

void LogAssemblyFailure(const char* attempt, uint32_t bytes, const std::string& source, const std::string& message)
{
    const std::string line = SourceLine(source, message);
    VF_LOG_INFO("grass: the %u-byte grass shader did not assemble%s: %s%s%s", bytes, attempt, message.c_str(),
                line.empty() ? "" : "; the line reads: ", line.c_str());
}

std::vector<uint32_t> Assembled(const std::string& source, uint32_t bytes)
{
    std::vector<uint32_t> tokens;
    std::string message;
    if (!AssembleInto(source, tokens, message))
    {
        LogAssemblyFailure("", bytes, source, message);
        const std::string plain = WithoutExponentFloats(source);
        if (plain == source)
            return {};
        if (!AssembleInto(plain, tokens, message))
        {
            LogAssemblyFailure(" with its floats written without exponents", bytes, plain, message);
            return {};
        }
        VF_LOG_INFO("grass: the %u-byte grass shader assembled with its floats written without exponents", bytes);
    }
    VF_LOG_INFO("grass: wind added to the %u-byte grass shader (%u bytes now)", bytes,
                static_cast<unsigned>(tokens.size() * sizeof(uint32_t)));
    return tokens;
}

bool StartsANumber(const std::string& text, size_t at)
{
    const auto isDigit = [&](size_t i) { return i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])); };
    const bool signedDigit = (text[at] == '-' || text[at] == '+') && isDigit(at + 1);
    if (!isDigit(at) && !signedDigit)
        return false;
    if (at == 0)
        return true;
    const unsigned char before = static_cast<unsigned char>(text[at - 1]);
    return !std::isalnum(before) && before != '_' && before != '.';
}

std::string PlainDecimal(double value)
{
    char text[kPlainDecimalLength];
    std::snprintf(text, sizeof(text), "%.*f", kPlainDecimalDigits, value);
    std::string plain = text;
    std::replace(plain.begin(), plain.end(), ',', '.');
    const size_t point = plain.find('.');
    if (point == std::string::npos)
        return plain;
    const size_t last = plain.find_last_not_of('0');
    plain.erase(std::max(last, point + 1) + 1);
    return plain;
}

std::vector<uint32_t> BuildGrassShader(const uint32_t* code, uint32_t bytes)
{
    const Compiler& compiler = TheCompiler();
    if (!compiler.disassemble || !compiler.assemble)
        return {};
    const std::string disassembly = Disassembly(code, bytes);
    if (disassembly.find(kInjectionAnchor) == std::string::npos)
        return {};
    VF_LOG_INFO("grass: the %u-byte vertex shader moves its vertices with \"%s\"%s", bytes, kInjectionAnchor,
                IsGrassDisassembly(disassembly) ? "; taken for grass" : "; not grass");
    return IsGrassDisassembly(disassembly) ? Assembled(InjectGrassMotion(disassembly), bytes)
                                           : std::vector<uint32_t>{};
}

void ReportCompilerOnce()
{
    static bool reported = false;
    if (reported)
        return;
    reported = true;
    const Compiler& compiler = TheCompiler();
    VF_LOG_INFO("grass: %s %s", kShaderCompiler,
                compiler.disassemble && compiler.assemble ? "available" : "missing; the grass stays still");
}

float Clamped(float value, float low, float high)
{
    return std::min(std::max(value, low), high);
}
}

std::string WithoutExponentFloats(const std::string& source)
{
    std::string plain;
    plain.reserve(source.size());
    for (size_t at = 0; at < source.size();)
    {
        if (!StartsANumber(source, at))
        {
            plain += source[at++];
            continue;
        }
        char* end = nullptr;
        const double value = std::strtod(source.c_str() + at, &end);
        const size_t length = static_cast<size_t>(end - (source.c_str() + at));
        const std::string written = source.substr(at, length ? length : 1);
        const bool exponent = written.find_first_of("eE") != std::string::npos;
        plain += exponent ? PlainDecimal(value) : written;
        at += written.size();
    }
    return plain;
}

std::string InjectGrassMotion(const std::string& disassembly)
{
    const size_t anchor = disassembly.find(kInjectionAnchor);
    if (anchor == std::string::npos)
        return {};
    const size_t lineEnd = disassembly.find('\n', anchor);
    if (lineEnd == std::string::npos)
        return {};
    std::string injected = disassembly;
    injected.insert(lineEnd + 1, kMotionInject);
    return injected;
}

bool IsGrassDisassembly(const std::string& disassembly)
{
    if (disassembly.find(kInjectionAnchor) == std::string::npos ||
        disassembly.find(kUnitConstant) == std::string::npos || !UsesRegister(disassembly, kBladeTexcoord))
        return false;
    for (const char* name : kMotionConstants)
        if (UsesRegister(disassembly, name))
            return false;
    return true;
}

const std::vector<uint32_t>* SwayingGrassShaderFor(const uint32_t* code, uint32_t bytes)
{
    static std::map<uint32_t, std::vector<uint32_t>> built;
    if (!code || bytes == 0)
        return nullptr;
    ReportCompilerOnce();
    const uint32_t key = CodeHash(code, bytes);
    auto found = built.find(key);
    if (found == built.end())
        found = built.emplace(key, BuildGrassShader(code, bytes)).first;
    return found->second.empty() ? nullptr : &found->second;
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
    const float stillBase = Clamped(kStillBase, 0.0f, 0.9f);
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
