#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

constexpr uint32_t kPixelShader30Version = 0xFFFF0300u;
constexpr uint32_t kShaderEndToken = 0x0000FFFFu;

enum ShaderOpcode : uint32_t
{
    kMov = 0x01,
    kAdd = 0x02,
    kMad = 0x04,
    kMul = 0x05,
    kRcp = 0x06,
    kRsq = 0x07,
    kDp3 = 0x08,
    kDp4 = 0x09,
    kMin = 0x0A,
    kMax = 0x0B,
    kSlt = 0x0C,
    kFrc = 0x13,
    kCall = 0x19,
    kCallNz = 0x1A,
    kRet = 0x1C,
    kDcl = 0x1F,
    kPow = 0x20,
    kSinCos = 0x25,
    kDefB = 0x2F,
    kDefI = 0x50,
    kDef = 0x51,
    kCmp = 0x58,
    kTexLdl = 0x5F,
};

enum ShaderRegisterType : uint32_t
{
    kTemp = 0,
    kInput = 1,
    kConst = 2,
    kOutput = 6,
    kColourOutput = 8,
    kSampler = 10,
    kMisc = 17,
};

constexpr uint32_t kPixelPositionRegister = 0;
constexpr uint32_t kColourUsage = 10;
constexpr uint32_t kFogUsage = 11;

struct ShaderInstruction
{
    size_t at;
    uint32_t opcode;
    uint32_t length;
};

struct ShaderRegister
{
    uint32_t type;
    uint32_t number;
};

struct ShaderUsage
{
    uint32_t usage;
    uint32_t index;
};

std::vector<ShaderInstruction> ShaderInstructions(const uint32_t* code, size_t count);
std::vector<ShaderRegister> RegistersOf(const uint32_t* code, const ShaderInstruction& instruction);
ShaderRegister ShaderRegisterOf(uint32_t parameter);
uint32_t ShaderRegisterBits(uint32_t type, uint32_t number);
uint32_t WithShaderRegister(uint32_t parameter, uint32_t type, uint32_t number);
bool Defines(const ShaderInstruction& instruction);
bool DeclaresUsage(const uint32_t* code, const ShaderInstruction& instruction, uint32_t registerType,
                   ShaderUsage& usage);
std::vector<uint32_t> AssembleShaderBody(const std::string& source);
uint32_t ShaderCodeHash(const uint32_t* code, uint32_t bytes);
std::string ShaderTokenText(const uint32_t* code, size_t first, size_t last);
void LogShaderTokens(const char* what, const std::vector<uint32_t>& tokens);
