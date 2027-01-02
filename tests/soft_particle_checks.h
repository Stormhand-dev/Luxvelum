#pragma once

namespace soft_particle_checks
{
using shader_interpreter::Declare;
using shader_interpreter::Ended;
using shader_interpreter::Machine;
using shader_interpreter::Value;

constexpr float kNearPlane = 0.2f;
constexpr float kFarPlane = 1000.0f;
constexpr uint32_t kTexcoordUsage = 5;

std::vector<uint32_t> ClientParticleShader()
{
    std::vector<uint32_t> head = {kPixelShader30Version};
    Declare(head, kTexcoordUsage, 0, kInput, 0, 0x3);
    Declare(head, kColourUsage, 0, kInput, 1, 0xF);
    Declare(head, kFogUsage, 0, kInput, 2, 0x1);
    return Ended(head, "mul r0, v1, c5\n"
                       "add r1.xyz, r0, -c2\n"
                       "mad r0.xyz, r1, v2.x, c2\n"
                       "mov oC0, r0\n");
}

std::vector<uint32_t> ClientParticleVertexShader(const char* fogConstant)
{
    std::vector<uint32_t> head = {kVertexShader30Version};
    Declare(head, 0, 0, kInput, 0, 0xF);
    Declare(head, 0, 0, kOutput, 0, 0xF);
    Declare(head, kFogUsage, 0, kOutput, 1, 0x1);
    return Ended(head, "mov o0, v0\nmad r0.x, v0.z, " + std::string(fogConstant) + ".x, " + fogConstant +
                           ".y\nmov o1, r0.x\n");
}

float DepthAt(float viewZ)
{
    return kFarPlane / (kFarPlane - kNearPlane) * (1.0f - kNearPlane / viewZ);
}

SoftParticleDepth Mapping()
{
    SoftParticleDepth depth;
    depth.texel[0] = 1.0f / 2560.0f;
    depth.texel[1] = 1.0f / 1080.0f;
    depth.atInfinity = kFarPlane / (kFarPlane - kNearPlane);
    depth.perInverseViewDepth = -kFarPlane * kNearPlane / (kFarPlane - kNearPlane);
    depth.deepest = 0.9999995f;
    return depth;
}

struct Pixel
{
    float viewZ;
    float behind;
    SoftParticleBlend blend;
    float clientFog[4];
    float fadeYards;
};

float ClientFogFactor(const Pixel& pixel)
{
    return std::min(std::pow(std::max(pixel.viewZ * pixel.clientFog[0] + pixel.clientFog[1], 0.0f),
                             pixel.clientFog[2]),
                    1.0f);
}

void SetClientInputs(Machine& machine, float fog)
{
    const float texcoord[4] = {0.25f, 0.75f, 0.0f, 1.0f};
    const float colour[4] = {0.9f, 0.6f, 0.3f, 0.8f};
    const float texture[4] = {0.8f, 0.7f, 0.6f, 0.5f};
    const float fogColour[4] = {0.3f, 0.4f, 0.5f, 0.0f};
    std::memcpy(machine.inputs[0].v, texcoord, sizeof(texcoord));
    std::memcpy(machine.inputs[1].v, colour, sizeof(colour));
    machine.inputs[2].v[0] = fog;
    std::memcpy(machine.constants[5].v, texture, sizeof(texture));
    std::memcpy(machine.constants[2].v, fogColour, sizeof(fogColour));
}

Value DrawnByTheClient(const Pixel& pixel)
{
    Machine machine;
    SetClientInputs(machine, ClientFogFactor(pixel));
    shader_interpreter::Run(machine, ClientParticleShader());
    return machine.colour;
}

Value DrawnSoft(const Pixel& pixel, std::string& unknown, Value* depthCoordinate = nullptr)
{
    const std::vector<uint32_t> client = ClientParticleShader();
    const SoftParticleShader soft =
        WithDepthFade(client.data(), static_cast<uint32_t>(client.size() * sizeof(uint32_t)));
    Machine machine;
    float encoded[4];
    EncodedDepthFog(encoded);
    SetClientInputs(machine, std::min(std::pow(std::max(pixel.viewZ * encoded[0] + encoded[1], 0.0f), encoded[2]),
                                      1.0f));
    const SoftParticleConstants constants =
        SoftParticleConstantsFor(Mapping(), pixel.blend, pixel.clientFog, pixel.fadeYards);
    std::memcpy(machine.constants[kSoftParticleFogConstant].v, &constants, sizeof(constants));
    machine.position.v[0] = 1279.0f;
    machine.position.v[1] = 539.0f;
    machine.sample = [&](uint32_t sampler, const Value& coordinate) {
        if (depthCoordinate)
            *depthCoordinate = coordinate;
        Value depth;
        depth.v[0] = sampler != kSoftParticleDepthSampler ? 0.0f : pixel.behind > 0.0f ? DepthAt(pixel.behind) : 1.0f;
        return depth;
    };
    shader_interpreter::Run(machine, soft.tokens);
    unknown = soft.tokens.empty() ? soft.refused : machine.unknown;
    return machine.colour;
}

bool SameColour(const Value& a, const Value& b, float tolerance = 2.0e-3f)
{
    bool same = true;
    for (int i = 0; i < 4; ++i)
        same = same && std::fabs(a.v[i] - b.v[i]) <= tolerance;
    return same;
}

void CheckParticlesFadeBeforeSurfaces()
{
    const SoftParticleBlend alpha = SoftParticleBlendOf(true, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA);
    const Pixel open = {20.0f, 60.0f, alpha, {-1.0f / 200.0f, 1.0f, 1.0f, 0.0f}, 0.5f};
    Pixel sky = open;
    sky.behind = 0.0f;
    Pixel unfogged = open;
    const float noFog[4] = {0.0f, 1.0f, 1.0f, 0.0f};
    std::memcpy(unfogged.clientFog, noFog, sizeof(noFog));
    std::string unknown;
    Value coordinate;
    const Value soft = DrawnSoft(open, unknown, &coordinate);
    const bool untouched = SameColour(soft, DrawnByTheClient(open)) &&
                           SameColour(DrawnSoft(sky, unknown), DrawnByTheClient(sky)) &&
                           SameColour(DrawnSoft(unfogged, unknown), DrawnByTheClient(unfogged));
    std::printf("     soft particle: %.3f %.3f %.3f %.3f, stock %.3f %.3f %.3f %.3f%s%s\n", soft.v[0], soft.v[1],
                soft.v[2], soft.v[3], DrawnByTheClient(open).v[0], DrawnByTheClient(open).v[1],
                DrawnByTheClient(open).v[2], DrawnByTheClient(open).v[3], unknown.empty() ? "" : "; unknown ",
                unknown.c_str());
    Check(unknown.empty() && untouched && Near(coordinate.v[0], 1279.5f / 2560.0f) &&
              Near(coordinate.v[1], 539.5f / 1080.0f) && coordinate.v[3] == 0.0f,
          "a particle in the open, before the sky or without fog keeps the client's colour, fog and opacity");

    Pixel touching = open;
    touching.behind = open.viewZ + 0.001f;
    Pixel halfway = open;
    halfway.behind = open.viewZ + 0.25f;
    Pixel inside = open;
    inside.behind = open.viewZ - 3.0f;
    const Value stock = DrawnByTheClient(open);
    const Value atSurface = DrawnSoft(touching, unknown);
    const Value midway = DrawnSoft(halfway, unknown);
    Check(atSurface.v[3] < 0.01f && std::fabs(midway.v[3] - 0.5f * stock.v[3]) < 0.02f &&
              DrawnSoft(inside, unknown).v[3] < 0.01f && std::fabs(midway.v[0] - stock.v[0]) < 2.0e-3f,
          "a particle thins out over the last half yard before a surface instead of ending in a hard line");
}

void CheckEveryBlendFadesToNothing()
{
    const Pixel touching = {20.0f, 20.0f, {}, {0.0f, 1.0f, 1.0f, 0.0f}, 0.5f};
    const auto shown = [&](uint32_t source, uint32_t destination) {
        Pixel pixel = touching;
        pixel.blend = SoftParticleBlendOf(true, source, destination);
        std::string unknown;
        return DrawnSoft(pixel, unknown);
    };
    const Value added = shown(D3DBLEND_ONE, D3DBLEND_ONE);
    const Value modulated = shown(D3DBLEND_DESTCOLOR, D3DBLEND_ZERO);
    const Value doubled = shown(D3DBLEND_DESTCOLOR, D3DBLEND_SRCCOLOR);
    const Value addedByAlpha = shown(D3DBLEND_SRCALPHA, D3DBLEND_ONE);
    Check(added.v[0] < 0.01f && modulated.v[1] > 0.99f && std::fabs(doubled.v[2] - 0.5f) < 0.01f &&
              addedByAlpha.v[3] < 0.01f,
          "at a surface every blend leaves the scene as it is: added light goes black, a tint white, a doubled tint "
          "grey");
    Check(!SoftParticleBlendOf(false, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA).fades &&
              !SoftParticleBlendOf(true, D3DBLEND_ONE, D3DBLEND_ZERO).fades,
          "solid particles keep their edges");
}

void CheckUnknownShadersStayHard()
{
    std::vector<uint32_t> noFog = {kPixelShader30Version};
    Declare(noFog, kColourUsage, 0, kInput, 1, 0xF);
    noFog = Ended(noFog, "mov oC0, v1\n");
    std::vector<uint32_t> usesDepthSampler = {kPixelShader30Version};
    Declare(usesDepthSampler, kFogUsage, 0, kInput, 2, 0x1);
    usesDepthSampler = Ended(usesDepthSampler, "texldl r0, v2.x, s13\nmov oC0, r0\n");
    std::vector<uint32_t> older = ClientParticleShader();
    older[0] = 0xFFFF0200u;
    const auto refused = [](const std::vector<uint32_t>& code) {
        const SoftParticleShader soft =
            WithDepthFade(code.data(), static_cast<uint32_t>(code.size() * sizeof(uint32_t)));
        return soft.tokens.empty() && !soft.refused.empty();
    };
    const auto fogs = [](const std::vector<uint32_t>& code) {
        return FogsByClientConstant(code.data(), static_cast<uint32_t>(code.size() * sizeof(uint32_t)));
    };
    Check(refused(noFog) && refused(usesDepthSampler) && refused(older) && refused({}) &&
              fogs(ClientParticleVertexShader("c30")) && !fogs(ClientParticleVertexShader("c29")),
          "a pixel shader without the vertex fog, of another model or using the fade's sampler, and a vertex shader "
          "that fogs otherwise, stay as they are");
}

void CheckTheFadeIsValid()
{
    const std::vector<uint32_t> client = ClientParticleShader();
    const SoftParticleShader soft =
        WithDepthFade(client.data(), static_cast<uint32_t>(client.size() * sizeof(uint32_t)));
    Check(!soft.tokens.empty() && shader_interpreter::AcceptedByMicrosoft(soft.tokens),
          "Microsoft's shader validator accepts the faded particle shader");
}

struct ClientEmitter
{
    alignas(4) unsigned char emitter[0x200] = {};
    alignas(4) unsigned char model[0x60] = {};
    float sizes[3][2] = {};
    ParticleSizeTrack track = {{0, 0}, 3, sizes};

    explicit ClientEmitter(float radius)
    {
        sizes[0][0] = sizes[0][1] = 0.5f * radius;
        sizes[1][0] = radius;
        const ParticleSizeTrack* const shared = &track;
        std::memcpy(emitter + 0xE0, &shared, sizeof(shared));
    }

    void WornBy(const void* unit) { std::memcpy(model + 0x48, &unit, sizeof(unit)); }
    void ScaledByItsTransform(float scale)
    {
        const uint32_t flag = 0x400;
        std::memcpy(emitter + 0x134, &flag, sizeof(flag));
        std::memcpy(emitter + 0x1EC, &scale, sizeof(scale));
    }
    ParticleOrigin Origin() const
    {
        return engine::OriginOfParticles(emitter, reinterpret_cast<uintptr_t>(model));
    }
    float FadeYards() const
    {
        const ParticleOrigin origin = Origin();
        return SoftParticleFadeYards(origin.worn, origin.radius, 0.5f);
    }
};

void CheckFlamesOnWeaponsStay()
{
    ClientEmitter sword(0.2f);
    const float planted = sword.FadeYards();
    sword.WornBy(&planted);
    ClientEmitter smoke(2.0f);
    ClientEmitter torch(0.2f);
    torch.ScaledByItsTransform(2.0f);
    const SoftParticleBlend added = SoftParticleBlendOf(true, D3DBLEND_SRCALPHA, D3DBLEND_ONE);
    const Pixel flame = {4.0f, 4.15f, added, {0.0f, 1.0f, 1.0f, 0.0f}, planted};
    std::string unknown;
    std::printf("     fade: small flame %.3f yd, twice as large %.3f yd, smoke %.3f yd, on a weapon %.3f yd\n", planted,
                torch.FadeYards(), smoke.FadeYards(), sword.FadeYards());
    Check(sword.Origin().worn && sword.FadeYards() == 0.0f && !smoke.Origin().worn && smoke.FadeYards() == 0.5f,
          "flames on a weapon keep the client's look, smoke in the world fades over the whole half yard");
    Check(Near(planted, 0.1f) && Near(torch.FadeYards(), 0.2f) &&
              SameColour(DrawnSoft(flame, unknown), DrawnByTheClient(flame)),
          "small flames fade over half their own radius, so they still show close before a body");
    Check(engine::OriginOfParticles(nullptr, 0).radius == 0.0f && SoftParticleFadeYards(false, 0.0f, 0.5f) == 0.5f,
          "particles of unknown size fade over the setting's distance");
}

void CheckSoftParticles()
{
    CheckFlamesOnWeaponsStay();
    CheckParticlesFadeBeforeSurfaces();
    CheckEveryBlendFadesToNothing();
    CheckUnknownShadersStayHard();
    CheckTheFadeIsValid();
}
}
