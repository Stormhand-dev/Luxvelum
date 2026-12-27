#pragma once

namespace terrain_light_checks
{
using shader_interpreter::Declare;
using shader_interpreter::Ended;
using shader_interpreter::Machine;
using shader_interpreter::Value;

constexpr uint32_t kPositionUsage = 0;
constexpr uint32_t kNormalUsage = 3;
constexpr uint32_t kTexcoordUsage = 5;
constexpr uint32_t kThirdTexcoordOutput = 3;
constexpr uint32_t kLastClientOutput = 10;
constexpr float kTorchAttenuation[3] = {0.0f, 0.7f, 0.03f};

uint32_t Bytes(const std::vector<uint32_t>& tokens)
{
    return static_cast<uint32_t>(tokens.size() * sizeof(uint32_t));
}

enum class SurfaceTexcoord
{
    LayerUv,
    ViewPosition,
};

std::vector<uint32_t> ClientTerrainVertexShader(SurfaceTexcoord third)
{
    const bool shadowed = third == SurfaceTexcoord::ViewPosition;
    std::vector<uint32_t> head = {kVertexShader30Version};
    Declare(head, kPositionUsage, 0, kInput, 0, 0xF);
    Declare(head, kNormalUsage, 0, kInput, 1, 0xF);
    Declare(head, kPositionUsage, 0, kOutput, 0, 0xF);
    Declare(head, kColourUsage, 0, kOutput, 1, 0xF);
    Declare(head, kFogUsage, 0, kOutput, 2, 0x1);
    Declare(head, kTexcoordUsage, 3, kOutput, kThirdTexcoordOutput, shadowed ? 0x7 : 0x3);
    if (shadowed)
        for (uint32_t output = kThirdTexcoordOutput + 1; output <= kLastClientOutput; ++output)
            Declare(head, kTexcoordUsage, output, kOutput, output, 0xF);
    const std::string position = "mul r0, c1, v0.y\n"
                                 "mad r0, v0.x, c0, r0\n"
                                 "mad r0, v0.z, c2, r0\n"
                                 "add r0, r0, c3\n"
                                 "mov o0, r0\n";
    const std::string texcoord = shadowed ? "mov o3.xyz, r0\n" : "mov o3.xy, v0\n";
    const std::string light = "mad r1.x, r0.z, c12.x, c12.y\n"
                              "mov o2.x, r1.x\n"
                              "mul r1.xyz, c1, v1.y\n"
                              "mad r1.xyz, v1.x, c0, r1\n"
                              "mad r1.xyz, v1.z, c2, r1\n"
                              "dp3_sat r1.x, c24, r1\n"
                              "mov r2.xyz, c26\n"
                              "mad r1.xyz, r2, r1.x, c25\n"
                              "add r1.xyz, r1, c29\n"
                              "add r1.xyz, r1, c249\n"
                              "mul o1.xyz, r1, c8.z\n"
                              "mov o1.w, c8.y\n";
    return Ended(head, position + texcoord + light);
}

std::vector<uint32_t> ClientTerrainPixelShader()
{
    std::vector<uint32_t> head = {kPixelShader30Version};
    Declare(head, kColourUsage, 0, kInput, 0, 0x7);
    Declare(head, kTexcoordUsage, 3, kInput, 1, 0x3);
    Declare(head, kFogUsage, 0, kInput, 2, 0x1);
    return Ended(head, "mul r0.xyz, v0, c5\n"
                       "add r1.xyz, r0, -c2\n"
                       "mad oC0.xyz, r1, v2.x, c2\n"
                       "mov oC0.w, v1.x\n");
}

std::vector<uint32_t> ClientShadowedTerrainPixelShader()
{
    std::vector<uint32_t> head = {kPixelShader30Version};
    Declare(head, kColourUsage, 0, kInput, 0, 0x7);
    Declare(head, kTexcoordUsage, 4, kInput, 1, 0x3);
    Declare(head, kFogUsage, 0, kInput, 2, 0x1);
    return Ended(head, "mul r0.xyz, v0, c5\n"
                       "add r1.xyz, r0, -c2\n"
                       "mad oC0.xyz, r1, v2.x, c2\n"
                       "mov oC0.w, v1.x\n");
}

void SetRow(Machine& machine, int row, float x, float y, float z, float w)
{
    const float values[4] = {x, y, z, w};
    std::memcpy(machine.constants[row].v, values, sizeof(values));
}

Machine TerrainVertex(const std::vector<uint32_t>& shader, float clientTorch)
{
    Machine machine;
    SetRow(machine, 0, 0.0f, 0.0f, 1.0f, 0.0f);
    SetRow(machine, 1, -1.0f, 0.0f, 0.0f, 0.0f);
    SetRow(machine, 2, 0.0f, 1.0f, 0.0f, 0.0f);
    SetRow(machine, 3, 3.0f, -2.0f, 5.0f, 1.0f);
    SetRow(machine, 8, 0.0f, 1.0f, 0.5f, 0.0f);
    SetRow(machine, 12, -0.01f, 1.0f, 1.0f, 0.0f);
    SetRow(machine, 24, 0.0f, 0.8f, 0.6f, 0.0f);
    SetRow(machine, 25, 0.1f, 0.12f, 0.2f, 0.0f);
    SetRow(machine, 26, 0.3f, 0.25f, 0.2f, 0.0f);
    SetRow(machine, 29, clientTorch, clientTorch, 0.0f, 0.0f);
    SetRow(machine, 249, clientTorch, 0.0f, 0.0f, 0.0f);
    const float position[4] = {20.0f, 7.0f, 1.0f, 1.0f};
    const float normal[4] = {0.0f, 0.6f, 0.8f, 0.0f};
    std::memcpy(machine.inputs[0].v, position, sizeof(position));
    std::memcpy(machine.inputs[1].v, normal, sizeof(normal));
    shader_interpreter::Run(machine, shader);
    return machine;
}

bool HandsOverTheSurface(SurfaceTexcoord third, uint32_t expectedTexcoord, uint32_t output)
{
    const std::vector<uint32_t> client = ClientTerrainVertexShader(third);
    const TerrainShader surface = WithSurfaceForLights(client.data(), Bytes(client));
    const Machine stock = TerrainVertex(client, 0.0f);
    const Machine lit = TerrainVertex(surface.tokens, 0.4f);
    const float* position = lit.outputs[output].v;
    const float* fogAndNormal = lit.outputs[2].v;
    bool same = true;
    for (int i = 0; i < 4; ++i)
        same = same && Near(stock.outputs[1].v[i], lit.outputs[1].v[i]);
    for (int i = 0; i < 2; ++i)
        same = same && Near(stock.outputs[kThirdTexcoordOutput].v[i], lit.outputs[kThirdTexcoordOutput].v[i]);
    return same && surface.surfaceTexcoord == expectedTexcoord &&
           IsTerrainVertexShader(client.data(), Bytes(client)) && lit.unknown.empty() &&
           Near(position[0], stock.outputs[0].v[0]) && Near(position[1], stock.outputs[0].v[1]) &&
           Near(position[2], stock.outputs[0].v[2]) && Near(fogAndNormal[0], stock.outputs[2].v[0]) &&
           Near(fogAndNormal[1], -0.6f) && Near(fogAndNormal[2], 0.8f) && Near(fogAndNormal[3], 0.0f);
}

void CheckTheVertexShaderHandsOverTheSurface()
{
    Check(HandsOverTheSurface(SurfaceTexcoord::LayerUv, kAddedSurfaceTexcoord, kThirdTexcoordOutput + 1),
          "the terrain's vertex shader hands its view position and normal to the pixel shader, without the client's "
          "own torches and with sun and ambient unchanged");
    Check(HandsOverTheSurface(SurfaceTexcoord::ViewPosition, kShadowedSurfaceTexcoord, kThirdTexcoordOutput),
          "the one for shadows, whose outputs are all taken, already hands over its position");
}

struct Ground
{
    float position[3];
    float normal[3];
    float light[3];
};

float ReferenceTorchLight(const TerrainLight& torch, const Ground& ground)
{
    float toLight[3];
    float squared = 0.0f;
    float facing = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        toLight[i] = torch.viewPosition[i] - ground.position[i];
        squared += toLight[i] * toLight[i];
        facing += toLight[i] * ground.normal[i];
    }
    const float distance = std::sqrt(squared);
    const float fraction = squared * torch.inverseReachSquared;
    const float window = std::clamp(1.0f - fraction * fraction, 0.0f, 1.0f);
    const float weakening = torch.attenuation[0] + torch.attenuation[1] * distance + torch.attenuation[2] * squared;
    return std::clamp(facing / distance, 0.0f, 1.0f) * window * window / weakening;
}

constexpr float kLayerUv[2] = {0.37f, 0.81f};

Value DrawnGround(const std::vector<uint32_t>& shader, const Ground& ground, const TerrainChunkLights* lights)
{
    Machine machine;
    for (int i = 0; i < 3; ++i)
    {
        machine.inputs[0].v[i] = ground.light[i];
        machine.inputs[2].v[i + 1] = 2.0f * ground.normal[i];
        machine.inputs[3].v[i] = ground.position[i];
    }
    std::memcpy(machine.inputs[1].v, kLayerUv, sizeof(kLayerUv));
    machine.inputs[2].v[0] = 0.75f;
    SetRow(machine, 5, 1.6f, 1.2f, 0.8f, 1.0f);
    SetRow(machine, 2, 0.2f, 0.3f, 0.4f, 0.0f);
    if (lights)
        std::memcpy(machine.constants[kTerrainLightConstantFirst].v, lights->lights, sizeof(lights->lights));
    shader_interpreter::Run(machine, shader);
    return machine.colour;
}

void CheckThePixelShaderAddsTheTorches()
{
    const std::vector<uint32_t> client = ClientTerrainPixelShader();
    const TerrainShader lit = WithTerrainLights(client.data(), Bytes(client), kAddedSurfaceTexcoord, 4);
    TerrainChunkLights torches;
    torches.count = 2;
    torches.lights[0] = {{2.0f, 3.0f, 11.0f}, 1.0f / 900.0f, {1.2f, 0.8f, 0.3f}, 0.0f, {0.0f, 0.7f, 0.03f}, 0.0f};
    torches.lights[1] = {{-9.0f, 6.0f, 25.0f}, 1.0f / 900.0f, {0.4f, 0.4f, 1.0f}, 0.0f, {0.0f, 0.7f, 0.03f}, 0.0f};
    torches.lights[2].attenuation[0] = torches.lights[3].attenuation[0] = 1.0f;
    const Ground dark = {{0.0f, -2.0f, 12.0f}, {0.0f, 1.0f, 0.0f}, {0.02f, 0.03f, 0.05f}};
    Ground expected = dark;
    for (int i = 0; i < 3; ++i)
        for (int torch = 0; torch < 2; ++torch)
            expected.light[i] += 0.5f * torches.lights[torch].colour[i] *
                                 ReferenceTorchLight(torches.lights[torch], dark);
    const Value drawn = DrawnGround(lit.tokens, dark, &torches);
    const Value reference = DrawnGround(client, expected, nullptr);
    std::printf("     ground by two torches: %.4f %.4f %.4f, expected %.4f %.4f %.4f\n", drawn.v[0], drawn.v[1],
                drawn.v[2], reference.v[0], reference.v[1], reference.v[2]);
    bool same = drawn.v[0] > DrawnGround(client, dark, nullptr).v[0] + 0.02f;
    for (int i = 0; i < 4; ++i)
        same = same && std::fabs(drawn.v[i] - reference.v[i]) < 1.0e-3f;
    Ground bright = dark;
    std::fill(std::begin(bright.light), std::end(bright.light), 0.5f);
    const Value alreadyBright = DrawnGround(lit.tokens, bright, &torches);
    const Value stockBright = DrawnGround(client, bright, nullptr);
    Check(same, "the terrain's pixel shader adds each torch by its own distance and angle, faded out at its reach");
    Check(Near(alreadyBright.v[0], stockBright.v[0]) && Near(alreadyBright.v[2], stockBright.v[2]),
          "ground in full light stays at the client's brightest");
}

void CheckOtherShadersStayAsTheyAre()
{
    std::vector<uint32_t> model = {kVertexShader30Version};
    Declare(model, kPositionUsage, 0, kInput, 0, 0xF);
    Declare(model, kPositionUsage, 0, kOutput, 0, 0xF);
    model = Ended(model, "add r0, v0, c3\nmov o0, r0\n");
    std::vector<uint32_t> unlit = {kPixelShader30Version};
    Declare(unlit, kTexcoordUsage, 0, kInput, 0, 0x3);
    unlit = Ended(unlit, "mov oC0, v0\n");
    std::vector<uint32_t> crowded = {kPixelShader30Version};
    Declare(crowded, kColourUsage, 0, kInput, 0, 0xF);
    Declare(crowded, kFogUsage, 0, kInput, 9, 0x1);
    crowded = Ended(crowded, "mul r0, v0, v9.x\nmov oC0, r0\n");
    const std::vector<uint32_t> layered = ClientTerrainPixelShader();
    Check(!IsTerrainVertexShader(model.data(), Bytes(model)) &&
              WithSurfaceForLights(model.data(), Bytes(model)).tokens.empty() &&
              WithTerrainLights(unlit.data(), Bytes(unlit), kAddedSurfaceTexcoord, 4).tokens.empty() &&
              WithTerrainLights(crowded.data(), Bytes(crowded), kAddedSurfaceTexcoord, 4).tokens.empty() &&
              WithTerrainLights(layered.data(), Bytes(layered), kShadowedSurfaceTexcoord, 4).tokens.empty(),
          "shaders that are not the terrain's, or have no room left, stay as they are");
}

bool PairAcceptedByMicrosoft(SurfaceTexcoord third, const std::vector<uint32_t>& pixel)
{
    const std::vector<uint32_t> vertex = ClientTerrainVertexShader(third);
    const TerrainShader surface = WithSurfaceForLights(vertex.data(), Bytes(vertex));
    const TerrainShader lit =
        WithTerrainLights(pixel.data(), Bytes(pixel), surface.surfaceTexcoord, kMaxTerrainLights);
    return shader_interpreter::AcceptedByMicrosoft(surface.tokens) &&
           shader_interpreter::AcceptedByMicrosoft(lit.tokens);
}

void CheckTheTerrainShadersAreValid()
{
    Check(PairAcceptedByMicrosoft(SurfaceTexcoord::LayerUv, ClientTerrainPixelShader()) &&
              PairAcceptedByMicrosoft(SurfaceTexcoord::ViewPosition, ClientShadowedTerrainPixelShader()),
          "Microsoft's shader validator accepts the terrain's shaders with twelve lights, with shadows and without");
}

LocalPointLight Torch(float x, float y, float z, float brightness = 1.6f)
{
    LocalPointLight torch;
    const float position[3] = {x, y, z};
    const float colour[3] = {brightness, 0.6f * brightness, 0.25f * brightness};
    std::memcpy(torch.position, position, sizeof(position));
    std::memcpy(torch.color, colour, sizeof(colour));
    std::memcpy(torch.attenuation, kTorchAttenuation, sizeof(kTorchAttenuation));
    return torch;
}

TerrainView ViewFromAbove()
{
    return {{0.0f, 0.0f, 0.0f}, {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
}

float LightOnGround(const TerrainChunkLights& lights, float x, float y)
{
    const Ground ground = {{x, y, 0.0f}, {0.0f, 0.0f, 1.0f}, {}};
    float sum = 0.0f;
    for (int i = 0; i < lights.count; ++i)
        sum += lights.lights[i].colour[0] * ReferenceTorchLight(lights.lights[i], ground);
    return sum;
}

float ClientLightOnGround(const std::vector<TerrainPointLight>& lights, const TerrainChunk& chunk, float x, float y,
                          size_t nearest)
{
    std::vector<std::pair<float, float>> byDistance;
    for (const TerrainPointLight& light : lights)
    {
        const float away = std::hypot(light.position[0] - chunk.centre[0], light.position[1] - chunk.centre[1]);
        const float squared = (light.position[0] - x) * (light.position[0] - x) +
                              (light.position[1] - y) * (light.position[1] - y) +
                              light.position[2] * light.position[2];
        const float distance = std::sqrt(squared);
        byDistance.push_back({away, light.colour[0] * (light.position[2] / distance) /
                                        (light.attenuation[1] * distance + light.attenuation[2] * squared)});
    }
    std::sort(byDistance.begin(), byDistance.end());
    float sum = 0.0f;
    for (size_t i = 0; i < std::min(nearest, byDistance.size()); ++i)
        sum += byDistance[i].second;
    return sum;
}

struct ChunkBorder
{
    int fewestLights;
    float drawn;
    float byTheClient;
};

ChunkBorder WorstStepBetweenChunks(const std::vector<LocalPointLight>& camp)
{
    constexpr float kChunk = 33.333f;
    constexpr float kRadius = 0.7072f * kChunk;
    constexpr size_t kClientLightsPerChunk = 3;
    const std::vector<TerrainPointLight> torches = TerrainPointLightsOf(camp);
    const TerrainChunk west = {{-0.5f * kChunk, 0.0f, 0.0f}, kRadius};
    const TerrainChunk east = {{0.5f * kChunk, 0.0f, 0.0f}, kRadius};
    const TerrainChunkLights onWest = LightsOnChunk(torches, west, ViewFromAbove());
    const TerrainChunkLights onEast = LightsOnChunk(torches, east, ViewFromAbove());
    ChunkBorder border = {std::min(onWest.count, onEast.count), 0.0f, 0.0f};
    for (float y = -0.5f * kChunk; y <= 0.5f * kChunk; y += 0.5f)
    {
        border.drawn =
            std::max(border.drawn, std::fabs(LightOnGround(onWest, 0.0f, y) - LightOnGround(onEast, 0.0f, y)));
        border.byTheClient = std::max(
            border.byTheClient, std::fabs(ClientLightOnGround(torches, west, 0.0f, y, kClientLightsPerChunk) -
                                          ClientLightOnGround(torches, east, 0.0f, y, kClientLightsPerChunk)));
    }
    return border;
}

void CheckNeighbouringChunksAgree()
{
    std::vector<LocalPointLight> crowd;
    for (int i = 0; i < 40; ++i)
        crowd.push_back(Torch(std::fmod(i * 23.7f, 100.0f) - 50.0f, std::fmod(i * 41.3f, 100.0f) - 50.0f,
                              2.0f + 0.05f * i));
    const ChunkBorder camp = WorstStepBetweenChunks({Torch(-20.0f, -4.0f, 2.0f), Torch(-20.0f, 4.0f, 2.0f),
                                                     Torch(-13.0f, 0.0f, 2.0f), Torch(1.5f, 0.0f, 2.0f)});
    const ChunkBorder crowded = WorstStepBetweenChunks(crowd);
    std::printf("     torch light where two pieces of ground meet: a camp steps by %.4f, the client's by %.4f; "
                "%d of 40 torches a piece step by %.4f\n",
                camp.drawn, camp.byTheClient, crowded.fewestLights, crowded.drawn);
    Check(camp.byTheClient > 0.1f && camp.drawn < 1.0e-4f,
          "the ground takes the same torches on both sides of a border where the client's nearest three differ");
    Check(crowded.fewestLights == kMaxTerrainLights && crowded.drawn < 0.03f,
          "with more torches than a piece of ground takes, only the faintest differ");
}

void CheckTorchesReachAndPair()
{
    const std::vector<TerrainPointLight> pair =
        TerrainPointLightsOf({Torch(0.0f, 0.0f, 2.0f), Torch(1.0f, 0.0f, 2.0f), Torch(12.0f, 0.0f, 2.0f)});
    const std::vector<TerrainPointLight> dark = TerrainPointLightsOf({Torch(0.0f, 0.0f, 2.0f, 0.0f)});
    const float bright[3] = {8.0f, 8.0f, 8.0f};
    const TerrainChunk afar = {{200.0f, 0.0f, 0.0f}, 24.0f};
    Check(pair.size() == 2 && Near(pair[0].position[0], 0.5f) && Near(pair[0].colour[0], 3.2f) && dark.empty() &&
              pair[1].reach > 20.0f && pair[1].reach < 35.0f &&
              TerrainLightReach(bright, kTorchAttenuation) <= 45.0f &&
              LightsOnChunk(pair, afar, ViewFromAbove()).count == 0,
          "the two lights of one torch count as one, and a torch lights the ground only within its reach");
    Check(TerrainLightStep(1) == 4 && TerrainLightStep(5) == 8 && TerrainLightStep(12) == 12,
          "the ground's shader comes in sizes of four, eight and twelve lights");
}

void CheckTerrainLights()
{
    CheckTheVertexShaderHandsOverTheSurface();
    CheckThePixelShaderAddsTheTorches();
    CheckOtherShadersStayAsTheyAre();
    CheckTheTerrainShadersAreValid();
    CheckNeighbouringChunksAgree();
    CheckTorchesReachAndPair();
}
}
