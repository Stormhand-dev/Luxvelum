#include "vertex_shader_survey.h"

#include "log.h"

#include <windows.h>

#include <set>
#include <unordered_map>
#include <utility>

namespace
{
constexpr uint32_t kEndToken = 0x0000FFFFu;
constexpr uint32_t kCommentOpcode = 0xFFFEu;
constexpr uint32_t kOpcodeMask = 0xFFFFu;
constexpr unsigned kCommentLengthShift = 16;
constexpr uint32_t kCommentLengthMask = 0x7FFFu;
constexpr unsigned kInstructionLengthShift = 24;
constexpr uint32_t kInstructionLengthMask = 0x0Fu;
constexpr uint32_t kMajorVersionShift = 8;
constexpr uint32_t kVersionByteMask = 0xFFu;
constexpr uint32_t kSizedInstructionsMajor = 2;
constexpr uint32_t kMaxShaderTokens = 1u << 16;
constexpr size_t kMaxConstantReports = 8;
constexpr const char* kShaderCompiler = "d3dcompiler_47.dll";

constexpr uint32_t kStockGrass20Bytes[] = {552, 644, 788, 1428, 1520, 1664};
constexpr uint32_t kStockGrass30Bytes[] = {548, 676, 844, 1328, 1456, 1624};

struct Survey
{
    std::unordered_map<IDirect3DVertexShader9*, uint32_t> bytes;
    std::set<std::pair<uint32_t, uint32_t>> reportedShapes;
    std::set<uint32_t> reportedConstantWriters;
    IDirect3DVertexShader9* bound = nullptr;
    bool compilerReported = false;
};

Survey& TheSurvey()
{
    static Survey survey;
    return survey;
}

bool Contains(const uint32_t* list, size_t count, uint32_t value)
{
    for (size_t i = 0; i < count; ++i)
        if (list[i] == value)
            return true;
    return false;
}

void ReportCompilerOnce(Survey& survey)
{
    if (survey.compilerReported)
        return;
    survey.compilerReported = true;
    HMODULE compiler = GetModuleHandleA(kShaderCompiler);
    if (!compiler)
        compiler = LoadLibraryA(kShaderCompiler);
    VF_LOG_INFO("grass: %s %s", kShaderCompiler, compiler ? "available" : "missing");
}
}

uint32_t ShaderCodeBytes(const uint32_t* code, uint32_t maxTokens)
{
    if (!code || maxTokens == 0)
        return 0;
    const bool sized = ((code[0] >> kMajorVersionShift) & kVersionByteMask) >= kSizedInstructionsMajor;
    uint32_t at = 1;
    while (at < maxTokens)
    {
        const uint32_t token = code[at];
        if (token == kEndToken)
            return (at + 1) * sizeof(uint32_t);
        if ((token & kOpcodeMask) == kCommentOpcode)
            at += 1 + ((token >> kCommentLengthShift) & kCommentLengthMask);
        else if (sized)
            at += 1 + ((token >> kInstructionLengthShift) & kInstructionLengthMask);
        else
            ++at;
    }
    return 0;
}

bool IsStockGrassVertexShader(uint32_t version, uint32_t bytes)
{
    if (version == kVertexShader20Version)
        return Contains(kStockGrass20Bytes, sizeof(kStockGrass20Bytes) / sizeof(uint32_t), bytes);
    if (version == kVertexShader30Version)
        return Contains(kStockGrass30Bytes, sizeof(kStockGrass30Bytes) / sizeof(uint32_t), bytes);
    return false;
}

bool OverlapsGrassConstants(unsigned start, unsigned count)
{
    return count > 0 && start <= kGrassConstantLast && start + count - 1 >= kGrassConstantFirst;
}

void SurveyCreatedVertexShader(const uint32_t* code, IDirect3DVertexShader9* shader)
{
    if (!code)
        return;
    Survey& survey = TheSurvey();
    const uint32_t bytes = ShaderCodeBytes(code, kMaxShaderTokens);
    if (shader)
        survey.bytes[shader] = bytes;
    const bool grass = IsStockGrassVertexShader(code[0], bytes);
    if (!survey.reportedShapes.insert({code[0], bytes}).second)
        return;
    VF_LOG_INFO("vertex shader created: vs_%u_%u, %u bytes%s", (code[0] >> kMajorVersionShift) & kVersionByteMask,
                code[0] & kVersionByteMask, bytes, grass ? ", a stock grass shader" : "");
    if (grass)
        ReportCompilerOnce(survey);
}

void SurveyBoundVertexShader(IDirect3DVertexShader9* shader)
{
    TheSurvey().bound = shader;
}

void SurveyVertexConstants(unsigned start, unsigned count)
{
    if (!OverlapsGrassConstants(start, count))
        return;
    Survey& survey = TheSurvey();
    const auto found = survey.bytes.find(survey.bound);
    const uint32_t bytes = found == survey.bytes.end() ? 0 : found->second;
    if (survey.reportedConstantWriters.size() >= kMaxConstantReports ||
        !survey.reportedConstantWriters.insert(bytes).second)
        return;
    VF_LOG_INFO("vertex constants c%u..c%u written by the client while a %u-byte vertex shader is bound", start,
                start + count - 1, bytes);
}
