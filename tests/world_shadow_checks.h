#pragma once

namespace world_shadow_checks
{
constexpr UINT kMapSize = 16;
constexpr float kNothingInTheWay = 1.0e9f;
constexpr float kOutsideTheMap = 5.0f;
constexpr float kTolerance = 1.0e-4f;

TerrainView TurnedView()
{
    TerrainView view = {{120.0f, -80.0f, 40.0f}, {{0.0f, 0.0f, 1.0f, 0.0f}, {-1.0f, 0.0f, 0.0f, 0.0f},
                                                  {0.0f, 1.0f, 0.0f, 0.0f}}};
    return view;
}

WorldShadowTransforms ClientTransforms()
{
    WorldShadowTransforms client = {};
    for (int cascade = 0; cascade < kShadowCascades; ++cascade)
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 4; ++column)
                client.fromView[cascade][row][column] = 0.01f * (1 + cascade) * (row - column + 0.5f);
    return client;
}

void CheckTheMapsFollowTheWorld()
{
    const TerrainView view = TurnedView();
    const WorldShadowTransforms client = ClientTransforms();
    WorldShadowMaps maps;
    std::memcpy(maps.origin, view.origin, sizeof(maps.origin));
    WorldShadowRowsFromOrigin(client, view, maps.fromOrigin);
    const float camera[3] = {118.0f, -75.0f, 43.0f};
    const WorldShadowRegisters registers = WorldShadowRegistersFor(maps, camera, 0.7f);
    const float world[3] = {131.0f, -61.0f, 36.0f};
    float inView[3] = {};
    for (int axis = 0; axis < 3; ++axis)
        for (int k = 0; k < 3; ++k)
            inView[k] += (world[axis] - view.origin[axis]) * view.rotation[axis][k];
    float worst = 0.0f;
    for (int cascade = 0; cascade < kShadowCascades; ++cascade)
        for (int row = 0; row < 3; ++row)
        {
            const float* fromView = client.fromView[cascade][row];
            const float* fromCamera = registers.fromCamera[cascade][row];
            float byTheClient = fromView[3];
            float drawn = fromCamera[3];
            for (int k = 0; k < 3; ++k)
            {
                byTheClient += fromView[k] * inView[k];
                drawn += fromCamera[k] * (world[k] - camera[k]);
            }
            worst = std::max(worst, std::fabs(byTheClient - drawn));
        }
    Check(worst < kTolerance && registers.control[0] == 0.7f && registers.control[1] == 0.0f,
          "a point of the world falls on the client's four shadow maps where the client's own shaders put it");
}

void CheckWhichShadersReadTheMaps()
{
    const auto sampling = [](uint32_t first, uint32_t last) {
        std::vector<uint32_t> tokens = {kPixelShader30Version};
        for (uint32_t sampler = first; sampler <= last; ++sampler)
            tokens.insert(tokens.end(), {0x0200001Fu, 0x90000000u, 0xA00F0800u | sampler});
        tokens.push_back(kShaderEndToken);
        return ReadsShadowCascades(tokens.data(), static_cast<uint32_t>(tokens.size() * sizeof(uint32_t)));
    };
    Check(sampling(0, 8) && sampling(5, 8) && !sampling(0, 5) && !sampling(6, 9),
          "only ground drawn with all four shadow maps hands them to the fog and the water");
    Check(ComparesInHardware(D3DFMT_D24X8) && !ComparesInHardware(D3DFMT_R32F),
          "depth formats are compared by the sampler and colour formats in the shader");
}

IDirect3DTexture9* UniformMap(IDirect3DDevice9* device, float depth)
{
    IDirect3DTexture9* map = nullptr;
    D3DLOCKED_RECT locked = {};
    if (FAILED(device->CreateTexture(kMapSize, kMapSize, 1, 0, D3DFMT_R32F, D3DPOOL_MANAGED, &map, nullptr)) ||
        FAILED(map->LockRect(0, &locked, nullptr, 0)))
        return map;
    for (UINT y = 0; y < kMapSize; ++y)
        std::fill_n(reinterpret_cast<float*>(static_cast<BYTE*>(locked.pBits) + y * locked.Pitch), kMapSize, depth);
    map->UnlockRect(0);
    return map;
}

struct ShadowScene
{
    float strength = 0.0f;
    float lightAboveHorizon = 1.0f;
    IDirect3DTexture9* maps[kShadowCascades] = {};
    float across[kShadowCascades] = {};
};

struct ShadowRender
{
    bool rendered = false;
    float pixels[march_layers::kSize * march_layers::kSize * 4] = {};
};

ShadowRender Render(IDirect3DDevice9* device, const march_layers::Resources& resources, IDirect3DPixelShader9* shader,
                    const ShadowScene& scene)
{
    float constants[march_layers::kConstantRegisters][4];
    march_layers::FillConstants(constants, false, 0.0f);
    constants[9][3] = scene.lightAboveHorizon;
    WorldShadowRegisters registers = {};
    registers.control[0] = scene.strength;
    for (int cascade = 0; cascade < kShadowCascades; ++cascade)
    {
        registers.fromCamera[cascade][0][3] = scene.across[cascade];
        const DWORD stage = kWorldShadowStage + cascade;
        device->SetTexture(stage, scene.maps[cascade]);
        device->SetSamplerState(stage, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        device->SetSamplerState(stage, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    }
    std::memcpy(constants[kWorldShadowRegister], &registers, sizeof(registers));
    ShadowRender render;
    render.rendered = march_layers::RenderMarch(device, resources, shader, constants, render.pixels);
    return render;
}

float Difference(const ShadowRender& a, const ShadowRender& b)
{
    float worst = a.rendered && b.rendered ? 0.0f : std::numeric_limits<float>::infinity();
    for (UINT i = 0; i < march_layers::kSize * march_layers::kSize * 4; ++i)
        worst = std::max(worst, std::fabs(a.pixels[i] - b.pixels[i]) / std::max(1.0f, std::fabs(b.pixels[i])));
    return worst;
}

void CheckTheFogStandsInTheShadow(IDirect3DDevice9* device, const BYTE* code, const char* variant)
{
    march_layers::Resources resources;
    IDirect3DPixelShader9* shader = nullptr;
    IDirect3DTexture9* const open = UniformMap(device, kNothingInTheWay);
    IDirect3DTexture9* const blocked = UniformMap(device, -kNothingInTheWay);
    const bool ready = march_layers::CreateResources(device, resources) && open && blocked &&
                       SUCCEEDED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(code), &shader));
    if (ready)
    {
        march_layers::BindResources(device, resources);
        const auto render = [&](const ShadowScene& scene) { return Render(device, resources, shader, scene); };
        constexpr float kAway = kOutsideTheMap;
        const ShadowRender unshadowed = render({});
        const ShadowRender belowHorizon = render({0.0f, 0.0f});
        const ShadowRender lit = render({1.0f, 1.0f, {open, blocked, blocked, blocked}});
        const ShadowRender dark = render({1.0f, 1.0f, {blocked, open, open, open}});
        const ShadowRender half = render({0.5f, 1.0f, {blocked, open, open, open}});
        const ShadowRender halfLight = render({0.0f, 0.5f});
        const ShadowRender lastMap = render({1.0f, 1.0f, {open, open, open, blocked}, {kAway, kAway, kAway}});
        const ShadowRender beyond =
            render({1.0f, 1.0f, {blocked, blocked, blocked, blocked}, {kAway, kAway, kAway, kAway}});
        std::printf("     %s: the shadowed fog differs from the lit one by %.3f; lit %.2g, dark %.2g, half %.2g, by "
                    "the last map %.2g, beyond it %.2g\n",
                    variant, Difference(dark, unshadowed), Difference(lit, unshadowed), Difference(dark, belowHorizon),
                    Difference(half, halfLight), Difference(lastMap, belowHorizon), Difference(beyond, unshadowed));
        char label[256];
        std::snprintf(label, sizeof(label),
                      "%s: fog in the open keeps its sunlight, fog behind something loses it, by the nearest shadow "
                      "map that holds it, by its strength, and beyond the last map there is no shadow",
                      variant);
        Check(Difference(dark, unshadowed) > 0.01f && Difference(lit, unshadowed) < kTolerance &&
                  Difference(dark, belowHorizon) < kTolerance && Difference(half, halfLight) < kTolerance &&
                  Difference(lastMap, belowHorizon) < kTolerance && Difference(beyond, unshadowed) < kTolerance,
              label);
        for (DWORD stage = kWorldShadowStage; stage < kWorldShadowStage + kShadowCascades; ++stage)
            device->SetTexture(stage, nullptr);
        device->SetRenderTarget(0, resources.previousTarget);
        device->SetDepthStencilSurface(resources.previousDepth);
        resources.previousState->Apply();
    }
    else
        Check(false, "world shadow targets and maps created");
    for (IUnknown* resource : std::initializer_list<IUnknown*>{shader, open, blocked})
        if (resource)
            resource->Release();
}

void CheckWorldShadows()
{
    CheckTheMapsFollowTheWorld();
    CheckWhichShadersReadTheMaps();
}

void CheckWorldShadowsInTheFog(IDirect3DDevice9* device)
{
    CheckTheFogStandsInTheShadow(device, g_ps_march_low, "the march without lights");
    CheckTheFogStandsInTheShadow(device, g_ps_lit_noisy_march_mid, "the march with lights and noise");
}
}
