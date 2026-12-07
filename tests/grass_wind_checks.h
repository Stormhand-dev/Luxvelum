#pragma once

#include <d3dcommon.h>

namespace grass_wind_checks
{
constexpr int kWindRow = 4;
constexpr int kCrossWindRow = 5;
constexpr int kUnitRow = 2;
constexpr int kPartingRow = 3;
constexpr int kCameraRow = 0;

GrassWindFrame Standing()
{
    GrassWindFrame frame = {};
    frame.camera[0] = -9000.0f;
    frame.camera[1] = 400.0f;
    frame.camera[2] = 70.0f;
    frame.focus[0] = -8990.0f;
    frame.focus[1] = 405.0f;
    frame.focus[2] = 65.0f;
    frame.focusValid = true;
    frame.seconds = 12345.678;
    return frame;
}

float WindAmplitude(const float rows[kGrassConstantCount][4])
{
    return std::hypot(rows[kWindRow][0], rows[kWindRow][1]) +
           std::hypot(rows[kCrossWindRow][0], rows[kCrossWindRow][1]);
}

using AssembleFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, UINT,
                                     ID3DBlob**, ID3DBlob**);
constexpr UINT kSkipValidation = 1u << 1;
constexpr uint32_t kEndToken = 0x0000FFFFu;
constexpr uint32_t kCommentOpcode = 0xFFFEu;
constexpr uint32_t kOpcodeMask = 0xFFFFu;
constexpr unsigned kCommentLengthShift = 16;
constexpr uint32_t kCommentLengthMask = 0x7FFFu;
constexpr const char* kVertexShaderHead = "vs_3_0\n    dcl_position v0\n    dcl_texcoord v3\n"
                                          "    dcl_position o0\n    dcl_texcoord o1.xy\n";
constexpr const char* kGrassBody = "    def c13, 0, 1, 0, 0\n    dp4 r0.x, c4, v0\n    add r0, r0, c3\n"
                                   "    mov o0, r0\n    mov o1.xy, v3\n";

AssembleFn MicrosoftAssembler()
{
    HMODULE module = LoadLibraryA("d3dcompiler_47.dll");
    return module ? reinterpret_cast<AssembleFn>(GetProcAddress(module, "D3DAssemble")) : nullptr;
}

std::vector<uint32_t> WithoutComments(const std::vector<uint32_t>& code)
{
    std::vector<uint32_t> kept(code.empty() ? 0 : 1, code.empty() ? 0 : code[0]);
    for (size_t at = 1; at < code.size();)
    {
        const bool comment = (code[at] & kOpcodeMask) == kCommentOpcode && code[at] != kEndToken;
        const size_t skip = comment ? 1 + ((code[at] >> kCommentLengthShift) & kCommentLengthMask) : 1;
        if (!comment)
            kept.push_back(code[at]);
        at += skip;
    }
    return kept;
}

std::vector<uint32_t> MicrosoftAssembled(const std::string& source)
{
    static const AssembleFn assemble = MicrosoftAssembler();
    ID3DBlob* code = nullptr;
    ID3DBlob* errors = nullptr;
    const HRESULT hr = assemble ? assemble(source.c_str(), source.size(), "grassCheck", nullptr, nullptr,
                                           kSkipValidation, &code, &errors)
                                : E_FAIL;
    if (FAILED(hr) || !code)
    {
        std::printf("     Microsoft's assembler refused the check shader: %s\n",
                    errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no d3dcompiler_47.dll");
        if (errors)
            errors->Release();
        return {};
    }
    std::vector<uint32_t> tokens(code->GetBufferSize() / sizeof(uint32_t));
    std::memcpy(tokens.data(), code->GetBufferPointer(), tokens.size() * sizeof(uint32_t));
    code->Release();
    if (errors)
        errors->Release();
    return WithoutComments(tokens);
}

std::vector<uint32_t> BodyOf(const std::vector<uint32_t>& code)
{
    return code.size() > 2 ? std::vector<uint32_t>(code.begin() + 1, code.end() - 1) : std::vector<uint32_t>{};
}

std::vector<uint32_t> MotionOf(const std::vector<uint32_t>& code)
{
    const size_t head = MicrosoftAssembled(kVertexShaderHead).size();
    return head > 1 && code.size() > head ? std::vector<uint32_t>(code.begin() + head - 1, code.end() - 1)
                                          : std::vector<uint32_t>{};
}

bool IsGrass(const std::vector<uint32_t>& code)
{
    return !code.empty() && IsGrassShader(code.data(), static_cast<uint32_t>(code.size() * sizeof(uint32_t)));
}

std::vector<uint32_t> Swaying(const std::vector<uint32_t>& code)
{
    return WithGrassMotion(code.data(), static_cast<uint32_t>(code.size() * sizeof(uint32_t)));
}

std::string WithMotionAfterAnchor(const std::string& source)
{
    const std::string anchor = "add r0, r0, c3\n";
    std::string injected = source;
    injected.insert(injected.find(anchor) + anchor.size(), GrassMotionSource());
    return injected;
}

GrassBladeLayout QuadLayout(float baseV, float tipV)
{
    const std::vector<GrassBladeVertex> quad = {{0.0f, baseV}, {0.0f, baseV}, {1.2f, tipV}, {1.2f, tipV}};
    return SurveyGrassBlades(quad, {0, 1, 2, 2, 1, 3});
}

void CheckGrassBladeSurvey()
{
    const GrassBladeLayout stock = QuadLayout(1.0f, 0.0f);
    const GrassBladeLayout flipped = QuadLayout(0.0f, 1.0f);
    const GrassBladeLayout lowerHalf = QuadLayout(1.0f, 0.75f);
    std::printf("     blade survey sway at the tips: stock %.2f, flipped %.2f, lower quarter of the texture %.2f\n",
                stock.meanTipSway, flipped.meanTipSway, lowerHalf.meanTipSway);
    Check(stock.upright == 2 && stock.tipsLowerInV == 2 && stock.meanTipSway == 1.0f && stock.tallest == 1.2f &&
              flipped.tipsHigherInV == 2 && flipped.meanTipSway == 0.0f && lowerHalf.tipsLowerInV == 2 &&
              lowerHalf.meanTipSway == 0.0f && lowerHalf.tipVMin == 0.75f,
          "the grass blade survey tells blades whose tips sit near v = 0, which the wind moves, from blades with a "
          "flipped v or drawn from the lower part of the texture, which it leaves still");
}

void CheckGrassWind()
{
    CheckGrassBladeSurvey();
    Check(MotionOf(MicrosoftAssembled(std::string(kVertexShaderHead) + GrassMotionSource())) == GrassMotionTokens() &&
              BodyOf(MicrosoftAssembled("vs_3_0\n    add r0, r0, c3\n")) == GrassAnchorTokens() &&
              !GrassMotionTokens().empty(),
          "Luxvelum writes the grass motion and its anchor into the same bytecode as Microsoft's shader assembler, so "
          "the grass needs no d3dcompiler_47.dll, whose Wine build disassembles to text it cannot assemble again");

    const std::string grassSource = std::string(kVertexShaderHead) + kGrassBody;
    const std::vector<uint32_t> grass = MicrosoftAssembled(grassSource);
    const std::vector<uint32_t> lit = MicrosoftAssembled(std::string(kVertexShaderHead) +
                                                         "    def c13, 0, 1, 0, 0\n    add r0, r0, c3\n"
                                                         "    mad_sat r0.xyz, c17, r0.x, r1\n    mov o1.xy, v3\n");
    const std::vector<uint32_t> skinned = MicrosoftAssembled(
        "vs_3_0\n    def c0, 3, 1, 0, 0\n    dcl_position v0\n    dcl_texcoord v3\n    mova a0.x, v3.x\n"
        "    dp4 r0.x, c31[a0.x], v0\n    add r0.xyw, -r0.xyzz, c21.xyzz\n");
    const std::vector<uint32_t> bladeless = MicrosoftAssembled(
        "vs_3_0\n    def c13, 0, 1, 0, 0\n    dcl_position v0\n    dcl_texcoord v4\n    dcl_texcoord o1\n"
        "    add r0, r0, c3\n    mov o1, v4\n");
    const std::vector<uint32_t> shaderModel2 = MicrosoftAssembled(
        "vs_2_0\n    def c13, 0, 1, 0, 0\n    dcl_position v0\n    dcl_texcoord v3\n    dp4 r0.x, c4, v0\n"
        "    add r0, r0, c3\n    mov oPos, r0\n    mov oT0.xy, v3\n");
    Check(!shaderModel2.empty() && !IsGrass(shaderModel2) && Swaying(shaderModel2).empty(),
          "a vs_2_0 shader is never taken for grass nor spliced: the motion's one-source sincos is vs_3_0 only");
    Check(IsGrass(grass) && !IsGrass(lit) && !IsGrass(skinned) && !IsGrass(bladeless),
          "a vertex shader is taken for grass by its bytecode, the view-space step the motion follows, the unit "
          "constant c13 and the blade texcoord v3, and never when it reads c14..c21 itself, as the 844-byte M2 "
          "shader of the owner's client does (its length matched one of the module's grass shaders)");

    const std::vector<uint32_t> swaying = Swaying(grass);
    const std::vector<uint32_t> expected = MicrosoftAssembled(WithMotionAfterAnchor(grassSource));
    const std::vector<uint32_t> unmoved =
        MicrosoftAssembled("vs_3_0\n    dcl_position v0\n    dcl_position o0\n    mov o0, v0\n");
    std::printf("     grass check shader %zu tokens, with the motion %zu, Microsoft's assembly of the motion inserted "
                "into its text %zu\n",
                grass.size(), swaying.size(), expected.size());
    Check(!swaying.empty() && swaying == expected && !unmoved.empty() && Swaying(unmoved).empty(),
          "the grass motion is spliced into the bytecode right after the shader moves the blade into view space, "
          "token for token what Microsoft's assembler makes of the motion inserted into the disassembly, and a "
          "shader without that step is left alone");

    float on[kGrassConstantCount][4];
    GrassWindConstants(Standing(), {true, true, 1.0f}, on);
    float stronger[kGrassConstantCount][4];
    GrassWindConstants(Standing(), {true, true, 2.0f}, stronger);
    float still[kGrassConstantCount][4];
    GrassWindConstants(Standing(), {false, true, 1.0f}, still);
    float unparted[kGrassConstantCount][4];
    GrassWindConstants(Standing(), {true, false, 1.0f}, unparted);
    GrassWindFrame noFocus = Standing();
    noFocus.focusValid = false;
    float alone[kGrassConstantCount][4];
    GrassWindConstants(noFocus, {true, true, 1.0f}, alone);
    std::printf("     grass wind amplitude %.3f yd, doubled %.3f, off %.3f; parting at the character %.2f, off %.2f, "
                "without a character %.2f\n",
                WindAmplitude(on), WindAmplitude(stronger), WindAmplitude(still), on[kPartingRow][1],
                unparted[kPartingRow][1], alone[kPartingRow][1]);
    Check(WindAmplitude(on) > 0.0f && std::fabs(WindAmplitude(stronger) - 2.0f * WindAmplitude(on)) < 1.0e-6f &&
              WindAmplitude(still) == 0.0f && still[kUnitRow][3] == 0.0f,
          "GrassWindStrength scales the sway and GrassWind=0 stills it, lean included");
    Check(on[kPartingRow][1] > 0.0f && unparted[kPartingRow][1] == 0.0f && alone[kPartingRow][1] == 0.0f &&
              on[kUnitRow][0] == Standing().focus[0] && on[kCameraRow][0] == Standing().camera[0],
          "the grass parts around the unit the camera follows, and not at all with GrassParting=0 or without a "
          "unit to follow");
}
}
