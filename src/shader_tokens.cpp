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

#include "shader_tokens.h"

#include "log.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
constexpr uint32_t kFnvOffset = 2166136261u;
constexpr uint32_t kFnvPrime = 16777619u;
constexpr uint32_t kOpcodeMask = 0xFFFFu;
constexpr uint32_t kCommentOpcode = 0xFFFEu;
constexpr unsigned kCommentLengthShift = 16;
constexpr uint32_t kCommentLengthMask = 0x7FFFu;
constexpr unsigned kInstructionLengthShift = 24;
constexpr uint32_t kInstructionLengthMask = 0x0Fu;
constexpr uint32_t kParameterBit = 0x80000000u;
constexpr uint32_t kRegisterNumberMask = 0x7FFu;
constexpr unsigned kRegisterTypeLowShift = 28;
constexpr uint32_t kRegisterTypeLowMask = 0x7u;
constexpr unsigned kRegisterTypeHighShift = 8;
constexpr uint32_t kRegisterTypeHighMask = 0x18u;
constexpr uint32_t kRegisterBits = (kRegisterTypeLowMask << kRegisterTypeLowShift) |
                                   (kRegisterTypeHighMask << kRegisterTypeHighShift) | kRegisterNumberMask;
constexpr unsigned kWriteMaskShift = 16;
constexpr uint32_t kFullWriteMask = 0xFu;
constexpr uint32_t kSaturate = 1u << 20;
constexpr unsigned kSwizzleShift = 16;
constexpr unsigned kSwizzleComponentBits = 2;
constexpr uint32_t kNegate = 1u << 24;
constexpr uint32_t kDclUsageMask = 0x1Fu;
constexpr unsigned kDclUsageIndexShift = 16;
constexpr uint32_t kDclUsageIndexMask = 0xFu;
constexpr int kComponents = 4;
constexpr const char* kComponentNames = "xyzw";
constexpr const char* kSaturateSuffix = "_sat";

struct Mnemonic
{
    const char* name;
    ShaderOpcode opcode;
    int sources;
};

constexpr Mnemonic kMnemonics[] = {
    {"mov", kMov, 1}, {"add", kAdd, 2}, {"mad", kMad, 3}, {"mul", kMul, 2},       {"rcp", kRcp, 1},
    {"rsq", kRsq, 1}, {"dp3", kDp3, 2}, {"dp4", kDp4, 2}, {"min", kMin, 2},       {"max", kMax, 2},
    {"slt", kSlt, 2}, {"frc", kFrc, 1}, {"pow", kPow, 2}, {"cmp", kCmp, 3},       {"sincos", kSinCos, 1},
    {"texldl", kTexLdl, 2},
};

struct RegisterName
{
    const char* prefix;
    ShaderRegisterType type;
};

constexpr RegisterName kRegisterNames[] = {
    {"oC", kColourOutput}, {"r", kTemp}, {"v", kInput}, {"c", kConst}, {"o", kOutput}, {"s", kSampler},
};
constexpr const char* kPixelPositionName = "vPos";

std::string Trimmed(const std::string& text)
{
    const size_t first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

std::vector<std::string> Split(const std::string& text, char separator)
{
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t at = text.find(separator); at != std::string::npos; at = text.find(separator, start))
    {
        parts.push_back(Trimmed(text.substr(start, at - start)));
        start = at + 1;
    }
    parts.push_back(Trimmed(text.substr(start)));
    return parts;
}

bool AllDigits(const std::string& text)
{
    return !text.empty() &&
           std::all_of(text.begin(), text.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
}

bool ParseRegister(const std::string& text, uint32_t& bits, std::string& components)
{
    const size_t dot = text.find('.');
    const std::string name = text.substr(0, dot);
    components = dot == std::string::npos ? std::string() : text.substr(dot + 1);
    if (components.size() > kComponents)
        return false;
    if (name == kPixelPositionName)
    {
        bits = ShaderRegisterBits(kMisc, kPixelPositionRegister);
        return true;
    }
    for (const RegisterName& known : kRegisterNames)
    {
        const size_t length = std::strlen(known.prefix);
        if (name.compare(0, length, known.prefix) != 0 || !AllDigits(name.substr(length)))
            continue;
        bits = ShaderRegisterBits(known.type,
                                  static_cast<uint32_t>(std::strtoul(name.c_str() + length, nullptr, 10)));
        return true;
    }
    return false;
}

bool ComponentIndex(char name, uint32_t& index)
{
    const char* found = std::strchr(kComponentNames, name);
    if (!name || !found)
        return false;
    index = static_cast<uint32_t>(found - kComponentNames);
    return true;
}

bool EncodeDestination(const std::string& text, bool saturate, uint32_t& token)
{
    std::string components;
    if (!ParseRegister(text, token, components))
        return false;
    uint32_t mask = components.empty() ? kFullWriteMask : 0;
    for (char name : components)
    {
        uint32_t index = 0;
        if (!ComponentIndex(name, index))
            return false;
        mask |= 1u << index;
    }
    token |= (mask << kWriteMaskShift) | (saturate ? kSaturate : 0);
    return true;
}

bool EncodeSource(const std::string& text, uint32_t& token)
{
    const bool negated = !text.empty() && text[0] == '-';
    std::string components;
    if (!ParseRegister(negated ? text.substr(1) : text, token, components))
        return false;
    if (components.empty())
        components = kComponentNames;
    uint32_t swizzle = 0;
    for (int i = 0; i < kComponents; ++i)
    {
        uint32_t index = 0;
        if (!ComponentIndex(components[std::min<size_t>(i, components.size() - 1)], index))
            return false;
        swizzle |= index << (kSwizzleComponentBits * i);
    }
    token |= (swizzle << kSwizzleShift) | (negated ? kNegate : 0);
    return true;
}

const Mnemonic* MnemonicNamed(const std::string& name)
{
    for (const Mnemonic& mnemonic : kMnemonics)
        if (name == mnemonic.name)
            return &mnemonic;
    return nullptr;
}

bool EncodeInstruction(const std::string& line, std::vector<uint32_t>& tokens)
{
    const size_t space = line.find(' ');
    if (space == std::string::npos)
        return false;
    std::string name = line.substr(0, space);
    const size_t suffix = name.size() - std::min(name.size(), std::strlen(kSaturateSuffix));
    const bool saturate = name.compare(suffix, std::string::npos, kSaturateSuffix) == 0;
    if (saturate)
        name.erase(suffix);
    const Mnemonic* mnemonic = MnemonicNamed(name);
    const std::vector<std::string> operands = Split(line.substr(space + 1), ',');
    if (!mnemonic || static_cast<int>(operands.size()) != mnemonic->sources + 1)
        return false;
    tokens.push_back(mnemonic->opcode | (static_cast<uint32_t>(operands.size()) << kInstructionLengthShift));
    uint32_t token = 0;
    if (!EncodeDestination(operands[0], saturate, token))
        return false;
    tokens.push_back(token);
    for (size_t i = 1; i < operands.size(); ++i)
    {
        if (!EncodeSource(operands[i], token))
            return false;
        tokens.push_back(token);
    }
    return true;
}
}

std::vector<ShaderInstruction> ShaderInstructions(const uint32_t* code, size_t count)
{
    std::vector<ShaderInstruction> found;
    for (size_t at = 1; at < count;)
    {
        const uint32_t token = code[at];
        if (token == kShaderEndToken)
            return found;
        const uint32_t opcode = token & kOpcodeMask;
        const uint32_t length = opcode == kCommentOpcode ? (token >> kCommentLengthShift) & kCommentLengthMask
                                                         : (token >> kInstructionLengthShift) & kInstructionLengthMask;
        if (at + 1 + length > count)
            return {};
        if (opcode != kCommentOpcode)
            found.push_back({at, opcode, length});
        at += 1 + length;
    }
    return {};
}

bool Defines(const ShaderInstruction& instruction)
{
    return instruction.opcode == kDef || instruction.opcode == kDefI || instruction.opcode == kDefB;
}

uint32_t ShaderRegisterBits(uint32_t type, uint32_t number)
{
    return kParameterBit | ((type & kRegisterTypeLowMask) << kRegisterTypeLowShift) |
           ((type & kRegisterTypeHighMask) << kRegisterTypeHighShift) | (number & kRegisterNumberMask);
}

uint32_t WithShaderRegister(uint32_t parameter, uint32_t type, uint32_t number)
{
    return (parameter & ~kRegisterBits) | ShaderRegisterBits(type, number);
}

ShaderRegister ShaderRegisterOf(uint32_t parameter)
{
    const uint32_t type = ((parameter >> kRegisterTypeLowShift) & kRegisterTypeLowMask) |
                          ((parameter >> kRegisterTypeHighShift) & kRegisterTypeHighMask);
    return {type, parameter & kRegisterNumberMask};
}

std::vector<ShaderRegister> RegistersOf(const uint32_t* code, const ShaderInstruction& instruction)
{
    const size_t first = instruction.at + (instruction.opcode == kDcl ? 2 : 1);
    const size_t last = Defines(instruction) ? instruction.at + 1 : instruction.at + instruction.length;
    std::vector<ShaderRegister> registers;
    for (size_t at = first; at <= last && at <= instruction.at + instruction.length; ++at)
        registers.push_back(ShaderRegisterOf(code[at]));
    return registers;
}

bool DeclaresUsage(const uint32_t* code, const ShaderInstruction& instruction, uint32_t registerType,
                   ShaderUsage& usage)
{
    if (instruction.opcode != kDcl || instruction.length < 2 ||
        ShaderRegisterOf(code[instruction.at + 2]).type != registerType)
        return false;
    const uint32_t token = code[instruction.at + 1];
    usage = {token & kDclUsageMask, (token >> kDclUsageIndexShift) & kDclUsageIndexMask};
    return true;
}

std::vector<uint32_t> AssembleShaderBody(const std::string& source)
{
    std::vector<uint32_t> tokens;
    for (const std::string& line : Split(source, '\n'))
        if (!line.empty() && !EncodeInstruction(line, tokens))
            return {};
    return tokens;
}

uint32_t ShaderCodeHash(const uint32_t* code, uint32_t bytes)
{
    uint32_t hash = kFnvOffset;
    const unsigned char* data = reinterpret_cast<const unsigned char*>(code);
    for (uint32_t i = 0; i < bytes; ++i)
        hash = (hash ^ data[i]) * kFnvPrime;
    return hash;
}

std::string ShaderTokenText(const uint32_t* code, size_t first, size_t last)
{
    std::string text;
    char token[12];
    for (size_t i = first; i < last; ++i)
    {
        std::snprintf(token, sizeof(token), " %08X", code[i]);
        text += token;
    }
    return text;
}

void LogShaderTokens(const char* what, const std::vector<uint32_t>& tokens)
{
    constexpr size_t kTokensPerLine = 16;
    for (size_t first = 0; first < tokens.size(); first += kTokensPerLine)
    {
        const size_t end = std::min(tokens.size(), first + kTokensPerLine);
        VF_LOG_INFO("%s, tokens %u..%u:%s", what, static_cast<unsigned>(first), static_cast<unsigned>(end - 1),
                    ShaderTokenText(tokens.data(), first, end).c_str());
    }
}
