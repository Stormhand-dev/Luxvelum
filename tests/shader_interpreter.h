#pragma once

namespace shader_interpreter
{
constexpr int kRegisters = 256;

struct Value
{
    float v[4] = {};
};

struct Machine
{
    Value temps[32];
    Value inputs[16];
    Value constants[kRegisters];
    Value outputs[16];
    Value colour;
    Value position;
    std::function<Value(uint32_t sampler, const Value& coordinate)> sample;
    std::string unknown;
};

Value* DestinationOf(Machine& machine, uint32_t parameter)
{
    const ShaderRegister reg = ShaderRegisterOf(parameter);
    if (reg.type == kTemp && reg.number < 32)
        return &machine.temps[reg.number];
    if (reg.type == kColourOutput && reg.number == 0)
        return &machine.colour;
    if (reg.type == kOutput && reg.number < 16)
        return &machine.outputs[reg.number];
    return nullptr;
}

Value SourceOf(Machine& machine, uint32_t parameter)
{
    const ShaderRegister reg = ShaderRegisterOf(parameter);
    const Value* source = nullptr;
    if (reg.type == kInput && reg.number < 16)
        source = &machine.inputs[reg.number];
    else if (reg.type == kConst && reg.number < kRegisters)
        source = &machine.constants[reg.number];
    else if (reg.type == kMisc && reg.number == kPixelPositionRegister)
        source = &machine.position;
    else
        source = DestinationOf(machine, parameter);
    if (!source)
    {
        machine.unknown = "a register of type " + std::to_string(reg.type);
        return {};
    }
    const bool negated = ((parameter >> 24) & 0xFu) == 1u;
    Value value;
    for (int i = 0; i < 4; ++i)
        value.v[i] = (negated ? -1.0f : 1.0f) * source->v[(parameter >> (16 + 2 * i)) & 3u];
    return value;
}

float Computed(uint32_t opcode, const float* a, const float* b, const float* c, int i, bool& known)
{
    switch (opcode)
    {
    case kMov:
        return a[i];
    case kAdd:
        return a[i] + b[i];
    case kMul:
        return a[i] * b[i];
    case kMad:
        return a[i] * b[i] + c[i];
    case kMin:
        return std::min(a[i], b[i]);
    case kMax:
        return std::max(a[i], b[i]);
    case kSlt:
        return a[i] < b[i] ? 1.0f : 0.0f;
    case kFrc:
        return a[i] - std::floor(a[i]);
    case kSinCos:
        return i == 0 ? std::cos(a[0]) : i == 1 ? std::sin(a[0]) : 0.0f;
    case kCmp:
        return a[i] >= 0.0f ? b[i] : c[i];
    case kRcp:
        return a[0] != 0.0f ? 1.0f / a[0] : (std::numeric_limits<float>::max)();
    case kRsq:
        return a[0] != 0.0f ? 1.0f / std::sqrt(std::fabs(a[0])) : (std::numeric_limits<float>::max)();
    case kPow:
        return std::pow(std::fabs(a[0]), b[0]);
    case kDp3:
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    case kDp4:
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    default:
        known = false;
        return 0.0f;
    }
}

void Run(Machine& machine, const std::vector<uint32_t>& tokens)
{
    for (const ShaderInstruction& instruction : ShaderInstructions(tokens.data(), tokens.size()))
    {
        const uint32_t* parameters = &tokens[instruction.at + 1];
        if (instruction.opcode == kDcl)
            continue;
        if (instruction.opcode == kDef)
        {
            std::memcpy(machine.constants[ShaderRegisterOf(parameters[0]).number].v, parameters + 1, sizeof(Value));
            continue;
        }
        Value sources[3];
        const bool samples = instruction.opcode == kTexLdl;
        for (uint32_t i = 1; i < instruction.length && !samples; ++i)
            sources[i - 1] = SourceOf(machine, parameters[i]);
        Value result;
        bool known = true;
        if (samples)
            result = machine.sample(ShaderRegisterOf(parameters[2]).number, SourceOf(machine, parameters[1]));
        else
            for (int i = 0; i < 4; ++i)
                result.v[i] = Computed(instruction.opcode, sources[0].v, sources[1].v, sources[2].v, i, known);
        Value* destination = DestinationOf(machine, parameters[0]);
        if (!known || !destination)
        {
            machine.unknown = "opcode " + std::to_string(instruction.opcode);
            return;
        }
        const bool saturated = (parameters[0] >> 20) & 1u;
        for (int i = 0; i < 4; ++i)
            if ((parameters[0] >> (16 + i)) & 1u)
                destination->v[i] = saturated ? std::clamp(result.v[i], 0.0f, 1.0f) : result.v[i];
    }
}

uint32_t DeclarationMask(uint32_t registerBits, uint32_t mask)
{
    return registerBits | (mask << 16);
}

void Declare(std::vector<uint32_t>& tokens, uint32_t usage, uint32_t usageIndex, uint32_t type, uint32_t number,
             uint32_t mask)
{
    const uint32_t declaration[] = {0x0200001Fu, 0x80000000u | usage | (usageIndex << 16),
                                    DeclarationMask(ShaderRegisterBits(type, number), mask)};
    tokens.insert(tokens.end(), std::begin(declaration), std::end(declaration));
}

std::vector<uint32_t> Ended(std::vector<uint32_t> tokens, const std::string& body)
{
    const std::vector<uint32_t> assembled = AssembleShaderBody(body);
    tokens.insert(tokens.end(), assembled.begin(), assembled.end());
    tokens.push_back(kShaderEndToken);
    return tokens;
}

using DisassembleFn = HRESULT(WINAPI*)(LPCVOID data, SIZE_T size, UINT flags, LPCSTR comments, ID3DBlob** text);

bool AcceptedByMicrosoft(const std::vector<uint32_t>& tokens)
{
    const HMODULE compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    const auto disassemble =
        compiler ? reinterpret_cast<DisassembleFn>(GetProcAddress(compiler, "D3DDisassemble")) : nullptr;
    const auto assemble = grass_wind_checks::MicrosoftAssembler();
    ID3DBlob* text = nullptr;
    ID3DBlob* code = nullptr;
    ID3DBlob* errors = nullptr;
    if (!disassemble || !assemble ||
        FAILED(disassemble(tokens.data(), tokens.size() * sizeof(uint32_t), 0, nullptr, &text)) || !text)
        return false;
    const bool accepted = SUCCEEDED(assemble(text->GetBufferPointer(), text->GetBufferSize(), "splice", nullptr,
                                             nullptr, 0, &code, &errors)) &&
                          code;
    if (!accepted)
        std::printf("     Microsoft's validator: %s\n%s\n",
                    errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message",
                    static_cast<const char*>(text->GetBufferPointer()));
    for (ID3DBlob* blob : {text, code, errors})
        if (blob)
            blob->Release();
    return accepted;
}
}
