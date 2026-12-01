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
