#pragma once

namespace ship_wake_checks
{
constexpr float kNear = 1.0e-3f;
constexpr float kDraught = -3.0f;
constexpr float kDeck = 5.0f;
constexpr float kHullLength = 58.0f;
constexpr float kHullHalfBeam = 6.0f;
constexpr float kSailingSpeed = 25.0f;
constexpr double kMostWaveSpeckle = 0.03;

void AddBoxSides(HullOutlineBuilder& builder, float x0, float x1, float halfBeam, float z0, float z1)
{
    const float corners[4][2] = {{x0, -halfBeam}, {x1, -halfBeam}, {x1, halfBeam}, {x0, halfBeam}};
    for (int side = 0; side < 4; ++side)
    {
        const float* a = corners[side];
        const float* b = corners[(side + 1) % 4];
        builder.Add({{{a[0], a[1], z0}, {b[0], b[1], z0}, {b[0], b[1], z1}}});
        builder.Add({{{a[0], a[1], z0}, {b[0], b[1], z1}, {a[0], a[1], z1}}});
    }
}

HullOutline SailingShipOutline(float waterline)
{
    const float low[3] = {-0.5f * kHullLength, -12.0f, kDraught};
    const float high[3] = {0.5f * kHullLength + 20.0f, 12.0f, 40.0f};
    HullOutlineBuilder builder(low, high, waterline);
    AddBoxSides(builder, -0.5f * kHullLength, 0.5f * kHullLength, kHullHalfBeam, kDraught, kDeck);
    AddBoxSides(builder, 0.5f * kHullLength, 0.5f * kHullLength + 20.0f, 1.0f, kDeck, kDeck + 2.0f);
    AddBoxSides(builder, -10.0f, 10.0f, 12.0f, 20.0f, 40.0f);
    return builder.Finish();
}

void ShipMatrix(float x, float y, float z, float turn, float* out)
{
    const float matrix[16] = {std::cos(turn),  std::sin(turn), 0, 0, -std::sin(turn), std::cos(turn), 0, 0,
                              0,               0,              1, 0, x,               y,              z, 1};
    std::copy_n(matrix, 16, out);
}

void CheckTheHullIsCutAtTheWaterline()
{
    const HullOutline outline = SailingShipOutline(0.0f);
    int wide = 0;
    int empty = 0;
    for (float halfBeam : outline.halfBeams)
    {
        wide += std::fabs(halfBeam - kHullHalfBeam) < kNear ? 1 : 0;
        empty += halfBeam == 0.0f ? 1 : 0;
    }
    const HullOutline above = SailingShipOutline(10.0f);
    std::printf("     a hull of 58 yd below a bowsprit of 20 yd: %d sections in the water, %d out of it\n", wide,
                empty);
    Check(outline.found && outline.lengthIsX && wide == 9 && empty == 3 && !above.found,
          "a ship's wake starts at its hull where the water cuts it, not at its bowsprit or its sails");
}

void CheckTheShipIsPlacedInTheWorld()
{
    float matrix[16];
    ShipMatrix(200.0f, -40.0f, 1.5f, 1.2f, matrix);
    const float waterline = ShipWaterline(matrix);
    const WaterShip ship = PlacedShip(7, kSailingSpeed, SailingShipOutline(waterline), matrix);
    const float along = -0.5f * kHullLength + (kHullLength + 20.0f) * 0.5f / kHullSections;
    const bool placed = std::fabs(ship.sections[0][0] - (200.0f + along * std::cos(1.2f))) < kNear &&
                        std::fabs(ship.sections[0][1] - (-40.0f + along * std::sin(1.2f))) < kNear;
    WaterShipFrame frame;
    frame.ships[0] = ship;
    frame.count = 1;
    WaterRippleDisturbance hull[kMaxWaterRippleDisturbances];
    const uint32_t sailing = ShipWakeDisturbances(frame, hull, kMaxWaterRippleDisturbances);
    const bool pressed = sailing > 0 && hull[0].held && hull[0].amplitude < 0.0f && hull[0].foam > 0.0f;
    frame.ships[0].speed = 0.2f;
    const uint32_t docked = ShipWakeDisturbances(frame, hull, kMaxWaterRippleDisturbances);
    Check(std::fabs(waterline + 1.5f) < kNear && placed && sailing == 8 && pressed && docked == 0,
          "a sailing ship presses the sea along its hull and leaves foam, a docked one does neither");
}

WaterShipFrame ShipAt(float x, float y)
{
    float matrix[16];
    ShipMatrix(x, y, 0.0f, 0.5f * 3.14159265f, matrix);
    WaterShipFrame frame;
    frame.ships[0] = PlacedShip(7, kSailingSpeed, SailingShipOutline(0.0f), matrix);
    frame.count = 1;
    return frame;
}

double ShareAbove(const Image& image, int level)
{
    size_t above = 0;
    for (UINT y = 0; y < image.h; ++y)
        for (UINT x = 0; x < image.w; ++x)
            above += image.At(x, y)[1] > level ? 1 : 0;
    return static_cast<double>(above) / (static_cast<double>(image.w) * image.h);
}

void CheckTheFootprintCoversTheHull()
{
    const WaterShipFrame frame = ShipAt(100.0f, 50.0f);
    const ShipFootprint footprint = FootprintOf(frame.ships[0]);
    const float centreAlongTheHull = -0.5f * kHullLength + 4.5f * (kHullLength + 20.0f) / kHullSections;
    Check(std::fabs(footprint.centre[0] - 100.0f) < 0.01f &&
              std::fabs(footprint.centre[1] - (50.0f + centreAlongTheHull)) < 0.01f &&
              std::fabs(std::fabs(footprint.forward[1]) - 1.0f) < kNear &&
              std::fabs(footprint.halfLength - 4.5f * (kHullLength + 20.0f) / kHullSections) < 0.01f &&
              std::fabs(footprint.halfBeam - kHullHalfBeam) < kNear && FootprintOf(WaterShip()).halfLength == 0.0f,
          "a ship's footprint covers its hull at the waterline and leaves the bowsprit out");
}

double Speckle(const Image& image)
{
    double sum = 0.0;
    size_t counted = 0;
    for (UINT y = image.h / 4; y + 1 < image.h; ++y)
        for (UINT x = 1; x + 1 < image.w; ++x)
            for (int channel = 0; channel < 3; ++channel)
            {
                const int here = image.At(x, y)[channel];
                sum += std::abs(2 * here - image.At(x - 1, y)[channel] - image.At(x + 1, y)[channel]);
                ++counted;
            }
    return sum / static_cast<double>(counted);
}

void CheckAShipLeavesAWakeOnTheSea(Harness& h, const std::wstring& outDir, const std::string& waterDataPath)
{
    using namespace water_checks;
    constexpr double kStart = 4000.0;
    constexpr double kStep = 1.0 / 30.0;
    constexpr int kSteps = 90;
    constexpr int kFoamLevel = 60;
    const WaterStrip sea[] = {{-kBasinHalfWidth, kBasinHalfWidth, kOceanClass, kStockWaterColour}};
    Config saved;
    vf_test_get_config(&saved);
    Config cfg = WaterConfig(saved);
    cfg.waterWaves = 0.0f;
    cfg.waterDebugView = 2;
    cfg.waterShipWakes = 1.0f;
    WaterView view = MakeWaterView({0, 0, 40}, {150, 0, 0});
    WaterFrame frame;
    frame.strips = sea;
    double foam[2] = {};
    double speckle[2] = {};
    bool drawn = vf_test_load_water_data(waterDataPath.c_str()) != 0;
    for (int sails = 0; sails < 2; ++sails)
    {
        vf_test_set_config(&cfg);
        BasinClient client(h, view);
        WaterFrameResult result;
        for (int step = 0; step <= kSteps; ++step)
        {
            vf_test_set_water_seconds(kStart + 100.0 * sails + step * kStep);
            view.water.ships = {};
            if (sails)
                view.water.ships = ShipAt(kGameLikeWorldOffset.x + 130.0f, kGameLikeWorldOffset.y - 40.0f +
                                                                               static_cast<float>(step * kStep) *
                                                                                   kSailingSpeed);
            client.UseView(view);
            result = client.Render(frame);
            drawn = drawn && result.began;
        }
        foam[sails] = ShareAbove(result.image, kFoamLevel);
        SaveImage(outDir, sails ? L"ship-wake-foam" : L"ship-wake-none", result.image);
        Config normals = cfg;
        normals.waterDebugView = 1;
        vf_test_set_config(&normals);
        const WaterFrameResult bent = client.Render(frame);
        speckle[sails] = Speckle(bent.image);
        SaveImage(outDir, sails ? L"ship-wake-normals" : L"ship-wake-calm-normals", bent.image);
    }
    vf_test_set_config(&saved);
    vf_test_set_water_seconds(kRealTime);
    std::printf("     foam on %.2f%% of the view without a ship and %.2f%% behind one sailing at 25 yd/s for 3 s\n",
                100.0 * foam[0], 100.0 * foam[1]);
    std::printf("     normals from pixel to pixel: %.3f/255 on calm water, %.3f/255 with the waves\n", speckle[0],
                speckle[1]);
    Check(drawn && foam[1] > foam[0] + 0.01, "a sailing ship leaves a trail of foam on the sea");
    Check(speckle[1] < speckle[0] + kMostWaveSpeckle, "the waves of a ship are smooth, without the grid of their map");
}

void CheckFoamStaysNarrowOnAHull(Harness& h, const std::wstring& outDir, const std::string& waterDataPath)
{
    using namespace water_checks;
    constexpr float kHullX = 110.0f;
    const WaterStrip sea[] = {{-kBasinHalfWidth, kBasinHalfWidth, kOceanClass, kStockWaterColour}};
    Config saved;
    vf_test_get_config(&saved);
    Config cfg = WaterConfig(saved);
    cfg.waterWaves = 0.0f;
    cfg.waterDebugView = 2;
    cfg.waterShipWakes = 0.0f;
    vf_test_set_config(&cfg);
    WaterView view = MakeWaterView({60, 0, 12}, {kHullX, 0, 0});
    std::vector<SceneVertex> scene = BuildBasinScene();
    AddSlope(scene, kHullX - 12.0f, kBasinFloorZ + 0.4f, kHullX, 0.6f, 30.0f, kBoxColour);
    WaterFrame frame;
    frame.strips = sea;
    double foam[2] = {};
    bool drawn = vf_test_load_water_data(waterDataPath.c_str()) != 0;
    for (int known = 0; known < 2; ++known)
    {
        view.water.ships = {};
        if (known)
            view.water.ships = ShipAt(kGameLikeWorldOffset.x + kHullX - 6.0f, kGameLikeWorldOffset.y);
        BasinClient client(h, view);
        client.UseScene(scene);
        const WaterFrameResult result = client.Render(frame);
        drawn = drawn && result.began;
        foam[known] = ShareAbove(result.image, 60);
        SaveImage(outDir, known ? L"ship-hull-foam" : L"ship-beach-foam", result.image);
    }
    vf_test_set_config(&saved);
    std::printf("     foam over a slanting plank: %.2f%% of the view as a beach, %.2f%% as a ship's hull\n",
                100.0 * foam[0], 100.0 * foam[1]);
    Check(drawn && foam[1] < foam[0], "the foam at a ship's hull stays near the waterline instead of ending in a cut "
                                      "where the hull ends under water");
}

double MeanLumaOfTheWaterBeside(const water_checks::WaterView& view, const Image& mask, const Image& image, float nearX,
                                float farX)
{
    using namespace water_checks;
    double sum = 0.0;
    size_t considered = 0;
    for (UINT y = 0; y < mask.h; ++y)
        for (UINT x = 0; x < mask.w; ++x)
        {
            if (!IsMaskPixel(mask, x, y))
                continue;
            const Vec3 ray = PixelRay(view, x + 0.5f, y + 0.5f);
            const float depth = ViewDepthOfPlane(view, ray, kWaterSurfaceZ);
            const float worldX = view.eye.x - kGameLikeWorldOffset.x + ray.x * depth;
            const float worldY = view.eye.y - kGameLikeWorldOffset.y + ray.y * depth;
            if (depth <= 0.0f || worldX < nearX || worldX > farX || std::fabs(worldY) > 8.0f)
                continue;
            ++considered;
            sum += image.At(x, y)[1] / 255.0;
        }
    return considered ? sum / static_cast<double>(considered) : -1.0;
}

void CheckAShipOffTheScreenStaysInTheWater(Harness& h, const std::wstring& outDir, const std::string& waterDataPath)
{
    using namespace water_checks;
    constexpr float kShipX = 110.0f;
    const WaterStrip sea[] = {{-kBasinHalfWidth, kBasinHalfWidth, kOceanClass, kStockWaterColour}};
    Config saved;
    vf_test_get_config(&saved);
    Config cfg = WaterConfig(saved);
    cfg.waterDebugView = 4;
    cfg.waterShipWakes = 0.0f;
    cfg.waterReflectionMemory = 1.0f;
    vf_test_set_config(&cfg);
    std::vector<SceneVertex> scene = BuildBasinScene();
    AddBox(scene, {kShipX - kHullHalfBeam, -0.5f * kHullLength, -2.0f},
           {kShipX + kHullHalfBeam, 0.5f * kHullLength, 8.0f}, 0xFF302418);
    const Vec3 targets[] = {{104, 0, 4}, {81.5f, 0, 0}, {81.5f, 0, 0}};
    const wchar_t* const names[] = {L"ship-reflected", L"ship-off-screen", L"ship-off-screen-unknown"};
    double luma[3] = {};
    bool drawn = vf_test_load_water_data(waterDataPath.c_str()) != 0;
    for (int i = 0; i < 3; ++i)
    {
        WaterView view = MakeWaterView({70, 0, 9}, targets[i]);
        view.water.ships = {};
        if (i < 2)
            view.water.ships = ShipAt(kGameLikeWorldOffset.x + kShipX, kGameLikeWorldOffset.y);
        BasinClient client(h, view);
        client.UseScene(scene);
        WaterFrame mask;
        mask.calls = WaterCalls::None;
        mask.opaqueMask = true;
        const WaterFrameResult water = client.Render(mask);
        WaterFrame frame;
        frame.strips = sea;
        client.Render(frame);
        const WaterFrameResult result = client.Render(frame);
        drawn = drawn && result.began;
        luma[i] = MeanLumaOfTheWaterBeside(view, water.image, result.image, 91.0f, 98.0f);
        SaveImage(outDir, names[i], result.image);
    }
    vf_test_set_config(&saved);
    std::printf("     reflection beside a ship: %.3f with the ship on the screen, %.3f with it above the screen, "
                "%.3f when the ship is not known\n",
                luma[0], luma[1], luma[2]);
    Check(drawn && std::fabs(luma[1] - luma[0]) < 0.35 * (luma[2] - luma[0]),
          "the water beside a ship stays dark when the ship leaves the screen");
}

void CheckShipWakes()
{
    CheckTheHullIsCutAtTheWaterline();
    CheckTheShipIsPlacedInTheWorld();
    CheckTheFootprintCoversTheHull();
}
}
