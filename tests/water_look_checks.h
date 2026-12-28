#pragma once

namespace water_look_checks
{
using water_checks::BasinClient;
using water_checks::MakeWaterView;
using water_checks::MeanLuma;
using water_checks::SameImage;
using water_checks::SaveImage;
using water_checks::WaterConfig;
using water_checks::WaterFrame;
using water_checks::WaterFrameResult;
using water_checks::WaterView;

constexpr int kReflectionView = 4;
constexpr double kStillSeconds = 12.5;
constexpr int kMostEdgeStep = 6;

size_t HardEdges(const Image& image)
{
    constexpr int kHardStep = 12;
    size_t edges = 0;
    for (UINT y = 0; y < image.h; ++y)
        for (UINT x = 1; x < image.w; ++x)
            edges += std::abs(static_cast<int>(image.At(x, y)[1]) - static_cast<int>(image.At(x - 1, y)[1])) > kHardStep
                         ? 1
                         : 0;
    return edges;
}

double MeanChange(const Image& a, const Image& b)
{
    double sum = 0.0;
    for (UINT y = 0; y < a.h; ++y)
        for (UINT x = 0; x < a.w; ++x)
            sum += std::abs(static_cast<int>(a.At(x, y)[1]) - static_cast<int>(b.At(x, y)[1]));
    return sum / (static_cast<double>(a.w) * a.h);
}

void CheckReflectionsBlurWithTheWaves(Harness& h, const Config& base, const std::wstring& outDir)
{
    Config cfg = WaterConfig(base);
    cfg.waterDebugView = kReflectionView;
    cfg.waterReflectionWaviness = 1.0f;
    cfg.waterWaves = 2.0f;
    BasinClient client(h, MakeWaterView({0, 0, 6}, {200, 0, 3}));
    Image images[2];
    bool drawn = true;
    for (int blurred = 0; blurred < 2; ++blurred)
    {
        cfg.waterReflectionBlur = blurred ? 4.0f : 0.0f;
        vf_test_set_config(&cfg);
        const WaterFrameResult result = client.Render(WaterFrame());
        drawn = drawn && result.began;
        images[blurred] = result.image;
        SaveImage(outDir, blurred ? L"water-reflection-blurred" : L"water-reflection-sharp", result.image);
    }
    const size_t sharp = HardEdges(images[0]);
    const size_t soft = HardEdges(images[1]);
    std::printf("     hard edges in the reflection view: %zu sharp, %zu blurred; mean luma %.4f and %.4f\n", sharp,
                soft, MeanLuma(images[0]), MeanLuma(images[1]));
    Check(drawn && soft < sharp && std::fabs(MeanLuma(images[0]) - MeanLuma(images[1])) < 0.02f,
          "reflections blur with the distance of what they show and keep their brightness");
}

struct UnderThePier
{
    size_t water = 0;
    size_t pier = 0;
    size_t floor = 0;
    size_t sky = 0;
};

constexpr float kPierNearX = 40.0f;
constexpr float kPierFarX = 70.0f;
constexpr float kPierHalfWidth = 40.0f;
constexpr float kPierUnderside = 2.5f;
constexpr float kPierDeck = 3.0f;
constexpr DWORD kPierColour = 0xFFD020A0;

UnderThePier WhatTheWaterUnderThePierReflects(const WaterView& view, const Image& mask, const Image& reflected)
{
    using namespace water_checks;
    constexpr int kTolerance = 16;
    UnderThePier seen;
    for (UINT y = 0; y < mask.h; ++y)
        for (UINT x = 0; x < mask.w; ++x)
        {
            if (!IsMaskPixel(mask, x, y))
                continue;
            const Vec3 ray = PixelRay(view, x + 0.5f, y + 0.5f);
            const float depth = ViewDepthOfPlane(view, ray, kWaterSurfaceZ);
            const float worldX = view.eye.x - kGameLikeWorldOffset.x + ray.x * depth;
            if (depth <= 0.0f || worldX < kPierNearX + 1.0f || worldX > kPierFarX || x < mask.w / 5 ||
                x > mask.w - mask.w / 5)
                continue;
            ++seen.water;
            seen.pier += NearColour(reflected.At(x, y), kPierColour, kTolerance) ? 1 : 0;
            seen.floor += NearColour(reflected.At(x, y), kFloorColour, kTolerance) ? 1 : 0;
            seen.sky += NearColour(reflected.At(x, y), kSyntheticSkyColour, kTolerance) ? 1 : 0;
        }
    return seen;
}

void CheckThePierIsReflectedBelowItself(Harness& h, const Config& base, const std::wstring& outDir)
{
    using namespace water_checks;
    constexpr double kLeastPierShare = 0.98;
    const Vec3 targets[] = {{48, 0, 0}, {40, 0, 0}, {36, 0, 0}};
    const wchar_t* const names[] = {L"water-pier-ahead", L"water-pier-down", L"water-pier-far-down"};
    for (int i = 0; i < 3; ++i)
    {
        WaterView view = MakeWaterView({28, 0, 5}, targets[i]);
        for (uint32_t& sky : view.water.skyColors)
            sky = kSyntheticSkyColour;
        BasinClient client(h, view);
        std::vector<SceneVertex> scene = BuildBasinScene();
        AddBox(scene, {kPierNearX, -kPierHalfWidth, kPierUnderside}, {kPierFarX, kPierHalfWidth, kPierDeck},
               kPierColour);
        client.UseScene(scene);
        Config cfg = WaterConfig(base);
        cfg.waterDebugView = kReflectionView;
        cfg.density = 0.0f;
        cfg.waterReflectionMemory = 0.0f;
        vf_test_set_config(&cfg);
        WaterFrame mask;
        mask.calls = WaterCalls::None;
        mask.opaqueMask = true;
        const WaterFrameResult water = client.Render(mask);
        const WaterFrameResult reflected = client.Render(WaterFrame());
        SaveImage(outDir, names[i], reflected.image);
        const UnderThePier seen = WhatTheWaterUnderThePierReflects(view, water.image, reflected.image);
        std::printf("     water under a pier, camera %d: %zu pixels, %.1f%% show the pier, %.1f%% the lake's floor, "
                    "%.1f%% the sky\n",
                    i, seen.water, 100.0 * seen.pier / seen.water, 100.0 * seen.floor / seen.water,
                    100.0 * seen.sky / seen.water);
        Check(reflected.began && seen.water > 0 && seen.pier >= kLeastPierShare * seen.water,
              "water under a pier reflects the pier, not the lake's floor or a strip of sky");
    }
}

struct ReflectedThing
{
    const char* claim;
    const wchar_t* image;
    Vec3 eye;
    Vec3 target;
    Vec3 low;
    Vec3 high;
    float waterNearX;
    float waterFarX;
    float waterHalfWidth;
    bool reflected;
    Vec3 hullLow = {};
    Vec3 hullHigh = {};
};

void CheckWhereAThingIsReflected(Harness& h, const Config& base, const std::wstring& outDir,
                                 const ReflectedThing& thing)
{
    using namespace water_checks;
    constexpr double kLeastShare = 0.98;
    const WaterView view = MakeWaterView(thing.eye, thing.target);
    BasinClient client(h, view);
    std::vector<SceneVertex> scene = BuildBasinScene();
    AddBox(scene, thing.low, thing.high, kPierColour);
    if (thing.hullHigh.x > thing.hullLow.x)
        AddBox(scene, thing.hullLow, thing.hullHigh, kPierColour);
    client.UseScene(scene);
    Config cfg = WaterConfig(base);
    cfg.waterDebugView = kReflectionView;
    cfg.density = 0.0f;
    cfg.waterReflectionMemory = 0.0f;
    vf_test_set_config(&cfg);
    WaterFrame mask;
    mask.calls = WaterCalls::None;
    mask.opaqueMask = true;
    const WaterFrameResult water = client.Render(mask);
    const WaterFrameResult reflected = client.Render(WaterFrame());
    SaveImage(outDir, thing.image, reflected.image);
    size_t considered = 0;
    size_t shown = 0;
    for (UINT y = 0; y < water.image.h; ++y)
        for (UINT x = 0; x < water.image.w; ++x)
        {
            if (!IsMaskPixel(water.image, x, y))
                continue;
            const Vec3 ray = PixelRay(view, x + 0.5f, y + 0.5f);
            const float depth = ViewDepthOfPlane(view, ray, kWaterSurfaceZ);
            const float worldX = view.eye.x - kGameLikeWorldOffset.x + ray.x * depth;
            const float worldY = view.eye.y - kGameLikeWorldOffset.y + ray.y * depth;
            const bool nearTheScreensEdge = x < water.image.w / 8 || x > water.image.w - water.image.w / 8;
            if (depth <= 0.0f || worldX < thing.waterNearX || worldX > thing.waterFarX ||
                std::fabs(worldY) > thing.waterHalfWidth || nearTheScreensEdge)
                continue;
            ++considered;
            shown += NearColour(reflected.image.At(x, y), kPierColour, 16) ? 1 : 0;
        }
    const double share = considered ? static_cast<double>(shown) / static_cast<double>(considered) : 0.0;
    std::printf("     %.2f%% of %zu water pixels show the thing\n", 100.0 * share, considered);
    Check(reflected.began && considered > 0 && (thing.reflected ? share >= kLeastShare : share <= 1.0 - kLeastShare),
          thing.claim);
}

void CheckBoatsAndSterns(Harness& h, const Config& base, const std::wstring& outDir)
{
    const ReflectedThing boat = {"a small boat is reflected at its own height, not down to the edge of the screen",
                                 L"water-boat",
                                 {20, 0, 9},
                                 {32, 0, 0},
                                 {44, -3, -0.5f},
                                 {48, 3, 0.8f},
                                 25.0f,
                                 39.0f,
                                 4.0f,
                                 false};
    const ReflectedThing stern = {"the water under a ship's stern reflects the stern, not the sky behind the ship",
                                  L"water-stern",
                                  {20, 0, 8},
                                  {40, 0, 5},
                                  {40, -10, 2.5f},
                                  {80, 10, 9},
                                  41.0f,
                                  48.5f,
                                  7.0f,
                                  true};
    CheckWhereAThingIsReflected(h, base, outDir, boat);
    const ReflectedThing hull = {"no sky shows in the water between a hull's reflection and that of the stern over it",
                                 L"water-hull",
                                 {18, 0, 5},
                                 {40, 0, 4},
                                 {36, -6.5f, 2.2f},
                                 {80, 6.5f, 9},
                                 29.0f,
                                 39.0f,
                                 3.5f,
                                 true,
                                 {40, -4, water_checks::kBasinFloorZ},
                                 {80, 4, 3}};
    ReflectedThing slanted = stern;
    slanted.claim = "seen askew, the water under a stern shows no lines of sky";
    slanted.image = L"water-stern-askew";
    slanted.waterHalfWidth = 8.5f;
    for (const float side : {-22.0f, -14.0f, 14.0f, 22.0f})
    {
        slanted.target = {40, side, 4};
        CheckWhereAThingIsReflected(h, base, outDir, slanted);
    }
    CheckWhereAThingIsReflected(h, base, outDir, stern);
    CheckWhereAThingIsReflected(h, base, outDir, hull);
}

void CheckTheWaterRemembersWhatLeftTheScreen(Harness& h, const Config& base, const std::wstring& outDir)
{
    constexpr int kFramesToLearn = 12;
    Config cfg = WaterConfig(base);
    cfg.waterWaves = 0.0f;
    cfg.waterDebugView = kReflectionView;
    const WaterView ahead = MakeWaterView({0, 0, 12}, {110, -36, 20});
    const WaterView down = MakeWaterView({0, 0, 12}, {110, -36, -30});
    Image images[4];
    bool drawn = true;
    for (int kind = 0; kind < 4; ++kind)
    {
        cfg.waterReflectionMemory = kind % 2 ? 1.0f : 0.0f;
        vf_test_set_config(&cfg);
        BasinClient client(h, ahead);
        for (int frame = 0; frame < kFramesToLearn; ++frame)
            drawn = client.Render(WaterFrame()).began && drawn;
        WaterView turned = down;
        turned.in.mapId += kind / 2;
        client.UseView(turned);
        const WaterFrameResult result = client.Render(WaterFrame());
        drawn = drawn && result.began;
        images[kind] = result.image;
    }
    SaveImage(outDir, L"water-remembered", images[1]);
    SaveImage(outDir, L"water-not-remembered", images[0]);
    const double remembered = MeanChange(images[0], images[1]);
    const double elsewhere = MeanChange(images[2], images[3]);
    std::printf("     looking down after looking ahead: the remembered wall changes the reflection by %.2f/255 on "
                "average, on another map by %.2f/255\n",
                remembered, elsewhere);
    Check(drawn && remembered > 1.0 && elsewhere == 0.0,
          "the water reflects the wall that has just left the screen, and forgets it on another map");
}

void CheckSurroundingsAreForgotten()
{
    SurroundingsMemory memory;
    const float start[3] = {0.0f, 0.0f, 0.0f};
    const float walked[3] = {kSurroundingsHalfLifeYards * 0.5f, 0.0f, 0.0f};
    const float jumped[3] = {500.0f, 0.0f, 0.0f};
    memory.Keep(0, start, 0.0);
    const float still = memory.Keep(0, start, 0.01);
    const float moved = memory.Keep(0, walked, 0.02);
    const bool sameMap = memory.Continues(0, walked, 0.03);
    const bool otherMap = memory.Continues(1, walked, 0.03);
    const bool teleported = memory.Continues(0, jumped, 0.03);
    Check(still == 1.0f && std::fabs(moved - std::exp2(-0.5f)) < 0.01f && sameMap && !otherMap && !teleported,
          "remembered surroundings fade as the camera moves and are dropped on another map or after a jump");
}

void CheckWavesStandOutOfTheSurface(Harness& h, const Config& base, const std::wstring& outDir)
{
    Config cfg = WaterConfig(base);
    cfg.waterWaves = 2.0f;
    BasinClient client(h, MakeWaterView({0, 0, 5}, {60, 10, 0}));
    Image images[3];
    bool drawn = true;
    const float reliefs[3] = {0.0f, 0.0f, 1.0f};
    for (int i = 0; i < 3; ++i)
    {
        cfg.waterRelief = reliefs[i];
        vf_test_set_config(&cfg);
        const WaterFrameResult result = client.Render(WaterFrame());
        drawn = drawn && result.began;
        images[i] = result.image;
    }
    SaveImage(outDir, L"water-flat-surface", images[0]);
    SaveImage(outDir, L"water-relief", images[2]);
    const double change = MeanChange(images[0], images[2]);
    std::printf("     waves of twice their height: their relief changes the view by %.2f/255 on average, its mean luma "
                "%.4f and %.4f\n",
                change, MeanLuma(images[0]), MeanLuma(images[2]));
    Check(drawn && SameImage(images[0], images[1]) && change > 0.2 &&
              std::fabs(MeanLuma(images[0]) - MeanLuma(images[2])) < 0.02f,
          "waves stand out of the surface with WaterRelief and leave its brightness alone");
}

int LargestStepAtTheEdge(const Image& mask, const Image& water, const Image& ground)
{
    int largest = 0;
    for (UINT y = 1; y + 1 < mask.h; ++y)
        for (UINT x = 1; x + 1 < mask.w; ++x)
        {
            const bool atTheEdge = !water_checks::IsMaskPixel(mask, x - 1, y) ||
                                   !water_checks::IsMaskPixel(mask, x + 1, y) ||
                                   !water_checks::IsMaskPixel(mask, x, y - 1) ||
                                   !water_checks::IsMaskPixel(mask, x, y + 1);
            if (water_checks::IsMaskPixel(mask, x, y) && atTheEdge)
                largest = (std::max)(largest, water_checks::ChannelDifference(water.At(x, y), ground.At(x, y)));
        }
    return largest;
}

void CheckReliefLeavesNoCutsAtTheShore(Harness& h, const Config& base, const std::wstring& outDir)
{
    constexpr double kMoments[] = {12.5, 14.2, 16.1};
    Config cfg = WaterConfig(base);
    cfg.waterWaves = 2.0f;
    cfg.waterWind = 6.0f;
    BasinClient client(h, MakeWaterView({372, 0, 5}, {404, 3, 0}));
    WaterFrame bare;
    bare.stripCount = 0;
    bare.otherPass = false;
    WaterFrame shaded;
    shaded.otherPass = false;
    WaterFrame marked = shaded;
    marked.calls = water_checks::WaterCalls::None;
    marked.opaqueMask = true;
    vf_test_set_config(&cfg);
    const Image ground = client.Render(bare).image;
    const Image mask = client.Render(marked).image;
    int steps[2] = {};
    bool drawn = true;
    for (int raised = 0; raised < 2; ++raised)
        for (double moment : kMoments)
        {
            cfg.waterRelief = raised ? 1.0f : 0.0f;
            vf_test_set_config(&cfg);
            vf_test_set_water_seconds(moment);
            const WaterFrameResult result = client.Render(shaded);
            drawn = drawn && result.began;
            steps[raised] = (std::max)(steps[raised], LargestStepAtTheEdge(mask, result.image, ground));
            SaveImage(outDir, raised ? L"water-shore-relief" : L"water-shore-flat", result.image);
        }
    vf_test_set_water_seconds(kStillSeconds);
    std::printf("     at the shore the water's last pixels differ from the ground by up to %d/255 without relief and "
                "%d/255 with it\n",
                steps[0], steps[1]);
    Check(drawn && steps[1] <= steps[0] + kMostEdgeStep,
          "waves with relief end at the shore without a cut, as the flat surface does");
}

void CheckWaterLook(Harness& h, const std::wstring& outDir, const std::string& waterDataPath)
{
    Check(vf_test_load_water_data(waterDataPath.c_str()) != 0, "the converted water data loads for the water's look");
    Config base;
    vf_test_get_config(&base);
    vf_test_set_water_seconds(kStillSeconds);
    CheckReflectionsBlurWithTheWaves(h, base, outDir);
    CheckThePierIsReflectedBelowItself(h, base, outDir);
    CheckBoatsAndSterns(h, base, outDir);
    CheckTheWaterRemembersWhatLeftTheScreen(h, base, outDir);
    CheckWavesStandOutOfTheSurface(h, base, outDir);
    CheckReliefLeavesNoCutsAtTheShore(h, base, outDir);
    vf_test_set_config(&base);
    vf_test_set_water_seconds(water_checks::kRealTime);
}
}
