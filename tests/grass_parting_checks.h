#pragma once

namespace grass_parting_checks
{
using shader_interpreter::Declare;
using shader_interpreter::Ended;
using shader_interpreter::Machine;
using shader_interpreter::Value;

constexpr uint32_t kPositionUsage = 0;
constexpr uint32_t kTexcoordUsage = 5;
constexpr float kUnit[3] = {100.0f, 200.0f, 30.0f};
constexpr float kBladeAway[3] = {0.8f, 0.0f, 1.0f};

std::vector<uint32_t> ClientGrassShader()
{
    std::vector<uint32_t> head = {kVertexShader30Version, 0x05000051u, 0xA00F000Du, 0u, 0x3F800000u, 0u, 0u};
    Declare(head, kPositionUsage, 0, kInput, 0, 0xF);
    Declare(head, kTexcoordUsage, 0, kInput, 3, 0xF);
    Declare(head, kPositionUsage, 0, kOutput, 0, 0xF);
    return Ended(head, "mov r0, v0\nadd r0, r0, c3\nmov o0, r0\nmov o0.w, v3.x\n");
}

float MovedBesideTheUnit(float weight, bool sway)
{
    const std::vector<uint32_t> client = ClientGrassShader();
    const std::vector<uint32_t> swaying =
        WithGrassMotion(client.data(), static_cast<uint32_t>(client.size() * sizeof(uint32_t)), true);
    GrassWindFrame frame = {};
    std::copy(std::begin(kUnit), std::end(kUnit), frame.focus);
    frame.focusValid = true;
    frame.seconds = 0.4;
    float rows[kGrassConstantCount][4];
    GrassWindConstants(frame, {sway, true, 1.0f}, rows);
    Machine machine;
    for (int axis = 0; axis < 3; ++axis)
    {
        machine.constants[axis].v[axis] = 1.0f;
        machine.inputs[0].v[axis] = kUnit[axis] + kBladeAway[axis];
    }
    std::memcpy(machine.constants[kGrassConstantFirst].v, rows, sizeof(rows));
    machine.sample = [weight](uint32_t, const Value&) { return Value{{weight, 0.0f, 0.0f, 1.0f}}; };
    shader_interpreter::Run(machine, swaying);
    if (!machine.unknown.empty())
        return std::numeric_limits<float>::infinity();
    float squared = 0.0f;
    for (int axis = 0; axis < 3; ++axis)
        squared += (machine.outputs[0].v[axis] - machine.inputs[0].v[axis]) *
                   (machine.outputs[0].v[axis] - machine.inputs[0].v[axis]);
    return std::sqrt(squared);
}

void CheckStillClutterKeepsItsPlace()
{
    const float bones = MovedBesideTheUnit(kStillClutterWeight, true);
    const float grass = MovedBesideTheUnit(1.0f, true);
    const float parted = MovedBesideTheUnit(1.0f, false);
    std::printf("     beside a unit grass moves by %.3f yd, by the parting alone %.3f, still clutter by %.3f\n", grass,
                parted, bones);
    Check(bones == 0.0f && grass > 0.1f && parted > 0.1f && std::isfinite(grass) && std::isfinite(parted),
          "bones and other still clutter keep their place when a unit walks through them, while grass parts");
}
}
