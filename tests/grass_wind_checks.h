#pragma once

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

void CheckGrassWind()
{
    const std::string stock = "vs_3_0\n    dcl_position v0\n    add r0, r0, c3\n    mov oPos, r0\n";
    const std::string injected = InjectGrassMotion(stock);
    const size_t anchorEnd = stock.find("c3\n") + 3;
    Check(!injected.empty() && injected.compare(0, anchorEnd, stock, 0, anchorEnd) == 0 &&
              injected.find("    add r0.xyz, r0, r3\n    mov oPos, r0\n") != std::string::npos &&
              InjectGrassMotion("vs_3_0\n    mov oPos, v0\n").empty(),
          "the grass motion goes right after the grass shader moves the blade into view space, and a shader without "
          "that step is left alone");

    const std::string grass = "vs_3_0\n    def c13, 0, 1, 0, 0\n    dcl_texcoord v3\n    dp4 r0.x, c4, v0\n"
                              "    add r0, r0, c3\n    mov o1.xy, v3\n";
    const std::string lit = "vs_3_0\n    def c13, 0, 1, 0, 0\n    dcl_texcoord v3\n    add r0, r0, c3\n"
                            "    mad_sat r0.xyz, c17, r0.x, r1\n    mov o1.xy, v3\n";
    const std::string skinned = "vs_3_0\n    def c0, 3, 1, 0, 0\n    dcl_texcoord v3\n    dp4 r0.x, c31[a0.x], v0\n"
                                "    add r0.xyw, -r0.xyzz, c21.xyzz\n";
    Check(IsGrassDisassembly(grass) && !IsGrassDisassembly(lit) && !IsGrassDisassembly(skinned) &&
              !IsGrassDisassembly("vs_3_0\n    def c13, 0, 1, 0, 0\n    add r0, r0, c3\n    mov o1, v4\n"),
          "a vertex shader is taken for grass by its content, the view-space step the motion follows, the unit "
          "constant c13 and the blade texcoord v3, and never when it reads c14..c21 itself, as the 844-byte M2 "
          "shader of the owner's client does (its length matched one of the module's grass shaders)");

    const std::string exponents = "vs_3_0\n    def c13, 1.00000000e+00, 5.00000000e-01, -2.5e-05, 0\n"
                                  "    dcl_texcoord1 v3\n    add r0, r0, c3\n    mov o1.xy, v3\n";
    const std::string plain = WithoutExponentFloats(exponents);
    std::printf("     grass shader floats without exponents: %s", plain.substr(0, plain.find("\n    dcl")).c_str());
    std::printf("\n");
    Check(plain == "vs_3_0\n    def c13, 1.0, 0.5, -0.000025, 0\n    dcl_texcoord1 v3\n    add r0, r0, c3\n"
                   "    mov o1.xy, v3\n" &&
              WithoutExponentFloats(grass) == grass,
          "a disassembly whose floats carry exponents, which Wine's shader assembler refuses, is rewritten with plain "
          "decimals, registers and plain floats left alone");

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
