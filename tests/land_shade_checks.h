#pragma once

extern "C" __declspec(dllimport) int __cdecl vf_test_land_shade(const FrameInputs*, const float*, float, double,
                                                                float(__cdecl*)(int, int));

namespace land_shade_checks
{
using namespace water_checks;
using water_mirror_checks::MakeClientDepthView;

constexpr float kThirtyDegrees[3] = {0.8660254f, 0.0f, 0.5f};
constexpr float kNoon = 0.5f;
constexpr float kMidnight = 0.0f;
constexpr float kRidgeHeight = 150.0f;
constexpr float kRidgeFromTheOrigin = 200.0f;

float g_ridgeX = 0.0f;
float g_landZ = 0.0f;

float WorldX(int row)
{
    return kFarLandEdge - row * kFarLandStep;
}

float __cdecl LevelLand(int, int)
{
    return g_landZ;
}

float __cdecl LandWithMountain(int row, int)
{
    const float behindTheEdge = WorldX(row) - g_ridgeX;
    return behindTheEdge > -1.0f && behindTheEdge < 200.0f ? g_landZ + kRidgeHeight : g_landZ;
}

float __cdecl LandWithRidge(int row, int)
{
    return std::fabs(WorldX(row) - g_ridgeX) < 0.5f * kFarLandStep + 0.01f ? g_landZ + kRidgeHeight : g_landZ;
}

FarShadowVertex ShadowNear(const FarShadow& shadow, float x, float y)
{
    const float position[2] = {x, y};
    float place[2];
    shadow.PlaceOf(position, place);
    return shadow.Vertices()[static_cast<int>(place[0] + 0.5f) * kFarShadowVertices + static_cast<int>(place[1] + 0.5f)];
}

void CheckARidgeThrowsItsShadow()
{
    const float camera[3] = {1000.0f, -500.0f, 80.0f};
    g_landZ = 40.0f;
    g_ridgeX = WorldX(static_cast<int>((kFarLandEdge - 1000.0f - kRidgeFromTheOrigin) / kFarLandStep));
    FarShadow shadow;
    const bool first = shadow.Update(1, camera, kThirtyDegrees, &LandWithRidge);
    const auto above = [&](float beforeRidge) {
        return ShadowNear(shadow, g_ridgeX - beforeRidge, camera[1]).top - g_landZ;
    };
    const float fall = kThirtyDegrees[2] / kThirtyDegrees[0];
    const float closeBy = above(100.0f);
    const float distant = above(233.3333f);
    const float past = above(333.3333f);
    const float behind = above(-100.0f);
    Check(first && shadow.ReachesTheView() && std::fabs(closeBy - (kRidgeHeight - 100.0f * fall)) < 1.0f &&
              std::fabs(distant - (kRidgeHeight - 233.3333f * fall)) < 1.0f && past < 0.0f && behind < 0.0f &&
              std::fabs(ShadowNear(shadow, g_ridgeX - 233.3333f, camera[1]).distance - 233.3333f) < 1.0f,
          "a ridge hides the sun from the land behind it up to its height over the slope of the light");

    const unsigned serial = shadow.Serial();
    const float walked[3] = {camera[0] + 60.0f, camera[1], camera[2]};
    const bool rested = !shadow.Update(1, walked, kThirtyDegrees, &LandWithRidge) && shadow.Serial() == serial;
    const float ahead[3] = {camera[0] + 400.0f, camera[1], camera[2]};
    const bool moved = shadow.Update(1, ahead, kThirtyDegrees, &LandWithRidge);
    const float same = ShadowNear(shadow, g_ridgeX - 100.0f, camera[1]).top - g_landZ;
    const bool travelled = shadow.Update(2, ahead, kThirtyDegrees, &LevelLand);
    Check(rested && moved && std::fabs(same - closeBy) < 0.1f && travelled && !shadow.ReachesTheView(),
          "the shadow of the mountains is worked out again only for another place, map or light and stays in its place");

    const float slanted[3] = {0.5f, 0.7071f, 0.5f};
    shadow.Update(3, camera, slanted, &LandWithMountain);
    const float across = 0.5f / std::hypot(0.5f, 0.7071f);
    const float expected = kRidgeHeight - 100.0f / across * slanted[2] / std::hypot(slanted[0], slanted[1]);
    const float found = above(100.0f);
    std::printf("     a slanted light leaves the shadow %.1f yd high, %.1f expected\n", found, expected);
    Check(std::fabs(found - expected) < 6.0f, "a light from the side shortens the shadow of a mountain");
}

void CheckCloudsCoverAPart()
{
    const std::vector<uint32_t> cover = MakeCloudCover();
    size_t dark = 0;
    double jump = 0.0;
    for (int y = 0; y < kCloudCoverTexels; ++y)
        for (int x = 0; x < kCloudCoverTexels; ++x)
        {
            const auto wide = [&](int i, int j) {
                return static_cast<int>(cover[(j % kCloudCoverTexels) * kCloudCoverTexels + i % kCloudCoverTexels] >> 16 &
                                        0xFF);
            };
            dark += wide(x, y) >= 128 ? 1 : 0;
            jump = std::max(jump, static_cast<double>(std::abs(wide(x, y) - wide(x + 1, y))));
        }
    const float share = static_cast<float>(dark) / cover.size();
    const float camera[3] = {-9460.0f, 60.0f, 60.0f};
    const CloudDrift now = DriftOfTheClouds(camera, kThirtyDegrees, 1000.0);
    const CloudDrift later = DriftOfTheClouds(camera, kThirtyDegrees, 1010.0);
    const float drifted = std::fabs(now.place[0][0] - later.place[0][0]) * kCloudCoverYards;
    Check(std::fabs(share - 0.5f) < 0.02f && jump < 64.0 && drifted > 60.0f && drifted < 80.0f &&
              SunThroughTheDay(kNoon) == 1.0f && SunThroughTheDay(kMidnight) == 0.0f,
          "the clouds cover a part of the sky, repeat without a seam, drift with the wind and throw no shadow at night");
}

void CheckLandShadeMath()
{
    CheckARidgeThrowsItsShadow();
    CheckCloudsCoverAPart();
}

struct ShadeScene
{
    ShadeScene(Harness& h, Vec3 eye, Vec3 at) : view(MakeClientDepthView(eye, at)), client(h, view)
    {
        AddQuad(scene, {-kLandExtent, -kLandExtent, kLandZ}, {kLandExtent, -kLandExtent, kLandZ},
                {kLandExtent, kLandExtent, kLandZ}, {-kLandExtent, kLandExtent, kLandZ}, kLandColour);
        client.UseScene(scene);
    }

    Image Draw(float dayFraction, float rain, double seconds, float(__cdecl* height)(int, int), int& drawn)
    {
        view.in.dayFraction = dayFraction;
        client.UseView(view);
        WaterFrame frame;
        frame.calls = WaterCalls::None;
        frame.stripCount = 0;
        frame.otherPass = false;
        frame.weather = [&](const WaterView& seen) {
            drawn = vf_test_land_shade(&seen.in, kThirtyDegrees, rain, seconds, height);
        };
        return client.Render(frame).image;
    }

    WaterView view;
    BasinClient client;
    std::vector<SceneVertex> scene;
};

float TintOf(const Image& plain, const Image& shaded)
{
    float greatest = 0.0f;
    for (size_t i = 0; i < plain.bgra.size(); i += 4 * 97)
    {
        const float blue = shaded.bgra[i] / std::max<float>(plain.bgra[i], 1.0f);
        const float red = shaded.bgra[i + 2] / std::max<float>(plain.bgra[i + 2], 1.0f);
        greatest = std::max(greatest, std::fabs(red - blue));
    }
    return greatest;
}

struct Shade
{
    size_t dark = 0;
    size_t lit = 0;
    size_t changed = 0;
};

Shade CompareLand(const WaterView& view, const Image& plain, const Image& shaded, float nearest, float farthest)
{
    Shade shade;
    for (UINT y = 0; y < view.world.Height; y += 2)
        for (UINT x = 0; x < view.world.Width; x += 2)
        {
            const Vec3 ray = PixelRay(view, x + 0.5f, y + 0.5f);
            if (ray.z > -0.005f)
                continue;
            const float depth = ViewDepthOfPlane(view, ray, kLandZ);
            const float distance = ray.x * depth;
            if (distance < nearest || distance > farthest)
                continue;
            const float kept = shaded.Luma(x, y) / std::max(plain.Luma(x, y), 1.0e-3f);
            shade.dark += kept < 0.8f ? 1 : 0;
            shade.lit += kept > 0.97f ? 1 : 0;
            shade.changed += 1;
        }
    return shade;
}

void CheckTheLandIsShaded(Harness& h, const std::wstring& outDir)
{
    Config base;
    vf_test_get_config(&base);
    Config cfg = base;
    cfg.mountainShadows = 1.0f;
    cfg.cloudShadows = 0.0f;
    vf_test_set_config(&cfg);
    const Vec3 eye = {0.0f, 0.0f, kLandZ + 12.0f};
    ShadeScene scene(h, eye, {60.0f, 0.0f, kLandZ});
    g_landZ = kGameLikeWorldOffset.z + kLandZ;
    const float wanted = kFarLandEdge - kGameLikeWorldOffset.x - kRidgeFromTheOrigin;
    g_ridgeX = WorldX(static_cast<int>(wanted / kFarLandStep));
    int drawnPlain = 1;
    int drawnRidge = 0;
    const Image plain = scene.Draw(kNoon, 0.0f, 100.0, &LevelLand, drawnPlain);
    const Image ridge = scene.Draw(kNoon, 0.0f, 100.0, &LandWithRidge, drawnRidge);
    SaveImage(outDir, L"land-shade-ridge", ridge);
    const float toRidge = g_ridgeX - kGameLikeWorldOffset.x;
    const Shade hidden = CompareLand(scene.view, plain, ridge, 5.0f, toRidge - 170.0f + 5.0f);
    const Shade foot = CompareLand(scene.view, plain, ridge, toRidge - 50.0f, toRidge - 5.0f);
    std::printf("     behind a ridge %zu of %zu samples are dark; at its foot, the client's own, %zu of %zu are lit\n",
                hidden.dark, hidden.changed, foot.lit, foot.changed);
    Check(!drawnPlain && drawnRidge && hidden.changed > 1000 && hidden.dark * 100 > hidden.changed * 95 &&
              foot.changed > 0 && foot.lit == foot.changed,
          "the land behind a ridge lies in its shadow, and level land costs no pass");

    cfg.mountainShadows = 0.0f;
    cfg.cloudShadows = 1.0f;
    vf_test_set_config(&cfg);
    int drawn[4] = {};
    const Vec3 above = {0.0f, 0.0f, kLandZ + 60.0f};
    ShadeScene overlook(h, above, {150.0f, 0.0f, kLandZ});
    const Image clear = overlook.Draw(kMidnight, 0.0f, 0.0, &LevelLand, drawn[3]);
    Shade covered;
    int mixed = 0;
    float greatestTint = 0.0f;
    constexpr int kPictures = 8;
    for (int i = 0; i < kPictures; ++i)
    {
        const Image clouds = overlook.Draw(kNoon, 0.0f, 150.0 * i, &LevelLand, drawn[i % 2]);
        const Shade one = CompareLand(overlook.view, clear, clouds, 1.0f, 900.0f);
        covered.dark += one.dark;
        covered.lit += one.lit;
        covered.changed += one.changed;
        mixed += one.dark * 20 > one.changed && one.lit * 20 > one.changed ? 1 : 0;
        greatestTint = std::max(greatestTint, TintOf(clear, clouds));
        SaveImage(outDir, (L"land-shade-clouds-" + std::to_wstring(i)).c_str(), clouds);
    }
    overlook.Draw(kNoon, 1.0f, 100.0, &LevelLand, drawn[2]);
    std::printf("     clouds darken %zu of %zu samples and leave %zu lit; %d of %d pictures 150 s apart show both; the "
                "colour changes by %.3f at most\n",
                covered.dark, covered.changed, covered.lit, mixed, kPictures, greatestTint);
    Check(drawn[0] && drawn[1] && !drawn[2] && !drawn[3] && mixed >= kPictures - 2 && greatestTint < 0.04f &&
              covered.dark * 10 > covered.changed && covered.lit * 4 > covered.changed,
          "clouds pass over the land in patches without tinting it, and throw no shadow in the rain or at night");

    WorldShadowMaps held;
    IDirect3DTexture9* const everywhere = UniformShadowMap(h.dev, -1.0e9f);
    std::fill_n(held.textures, kShadowCascades, everywhere);
    vf_test_hold_world_shadows(&held);
    cfg.cloudShadows = 0.0f;
    cfg.mountainShadows = 1.0f;
    vf_test_set_config(&cfg);
    int drawnInShadow = 0;
    const Image shadowed = scene.Draw(kNoon, 0.0f, 100.0, &LandWithRidge, drawnInShadow);
    vf_test_hold_world_shadows(nullptr);
    if (everywhere)
        everywhere->Release();
    Check(drawnInShadow && SameImage(shadowed, plain),
          "land in the client's own shadow is not darkened again, so that shadow does not stand out lighter or darker");
    vf_test_set_config(&base);
}
}
