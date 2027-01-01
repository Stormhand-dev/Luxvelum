#pragma once

extern "C" __declspec(dllimport) void __cdecl vf_test_weather_reset();
extern "C" __declspec(dllimport) void __cdecl vf_test_weather_advance(double, const float*, float, unsigned,
                                                                      bool(__cdecl*)(const float*, float&),
                                                                      const WalkerFrame*);
extern "C" __declspec(dllimport) int __cdecl vf_test_weather_draw(int, const FrameInputs*, const WaterInputs*);
extern "C" __declspec(dllimport) void __cdecl vf_test_weather_state(float*);

namespace weather_checks
{
using namespace water_checks;
using water_mirror_checks::kDeckColour;
using water_mirror_checks::kUndersideColour;
using water_mirror_checks::MakeClientDepthView;

enum Pass
{
    kWetGroundPass,
    kSplashPass,
    kLightningPass,
    kRememberPass,
};

struct WeatherReading
{
    float wetness;
    float roofsKnown;
    float flash;
    float direction[2];
};

constexpr float kRoofNear = 14.0f;
constexpr float kRoofFar = 26.0f;
constexpr float kRoofHalfWidth = 6.0f;
constexpr float kRoofUnderside = 5.0f;
constexpr float kRoofTop = 5.4f;
constexpr float kHugeRoof = 400.0f;
constexpr unsigned kFineRain = 1;
constexpr double kFrame = 1.0 / 30.0;
constexpr int kSoakingFrames = 45 * 30;
constexpr DWORD kLongerThanTheUploadPauseMs = 130;

bool InRoof(const float* position)
{
    const float x = position[0] - kGameLikeWorldOffset.x;
    const float y = position[1] - kGameLikeWorldOffset.y;
    return x > kRoofNear && x < kRoofFar && std::fabs(y) < kRoofHalfWidth;
}

bool __cdecl TopWithRoof(const float* position, float& top)
{
    top = kGameLikeWorldOffset.z + (InRoof(position) ? kRoofTop : kLandZ);
    return true;
}

bool __cdecl TopOfOpenLand(const float*, float& top)
{
    top = kGameLikeWorldOffset.z + kLandZ;
    return true;
}

constexpr float kRisingLand = 0.03f;

float RisingLandAt(float x)
{
    return kLandZ + kRisingLand * x;
}

bool __cdecl TopOfRisingLand(const float* position, float& top)
{
    top = kGameLikeWorldOffset.z + RisingLandAt(position[0] - kGameLikeWorldOffset.x);
    return true;
}

bool __cdecl TopOfHugeRoof(const float*, float& top)
{
    top = kGameLikeWorldOffset.z + kHugeRoof;
    return true;
}

void CheckRoofsAreRemembered()
{
    RainShelter shelter;
    const float camera[3] = {-8900.4f, 630.2f, 100.0f};
    unsigned asked = 0;
    const auto roof = [&](const float* position, float& top) {
        ++asked;
        top = position[0] < -8900.0f ? 95.0f : 90.0f;
        return true;
    };
    const auto never = [] { return false; };
    shelter.Update(0, camera, 256, roof, never);
    const unsigned first = asked;
    float beside = 0.0f;
    const bool nearFirst = shelter.TopAt(camera[0], camera[1], beside) && beside == 95.0f;
    float distant = 0.0f;
    const bool farLater = !shelter.TopAt(camera[0] + 60.0f, camera[1], distant);
    for (int i = 0; i < 200; ++i)
        shelter.Update(0, camera, 256, roof, never);
    std::vector<float> texels(kShelterCells * kShelterCells * kShelterChannels);
    shelter.FillTexels(texels.data(), kShelterCells * kShelterChannels);
    const bool all = shelter.KnownShare() == 1.0f && shelter.TopAt(camera[0] + 60.0f, camera[1], distant) &&
                     distant == 90.0f;
    Check(first == 256 && nearFirst && farLater && all,
          "the roofs around the camera are asked for a few at a time, the nearest first");

    const float walked[3] = {camera[0] + 30.0f, camera[1], camera[2]};
    asked = 0;
    for (int i = 0; i < 200 && asked < 100000; ++i)
        shelter.Update(0, walked, 256, roof, never);
    shelter.FillTexels(texels.data(), kShelterCells * kShelterChannels);
    float ahead = 0.0f;
    const bool wrapped = shelter.KnownShare() == 1.0f && shelter.TopAt(walked[0] + 70.0f, walked[1], ahead) &&
                         !shelter.TopAt(walked[0] - 85.0f, walked[1], ahead);
    shelter.Update(530, walked, 1, roof, never);
    shelter.FillTexels(texels.data(), kShelterCells * kShelterChannels);
    Check(wrapped && shelter.KnownShare() < 0.01f,
          "walking on asks only for the roofs ahead, and another map forgets them all");

    RainShelter hurried;
    asked = 0;
    hurried.Update(0, camera, 256, roof, [] { return true; });
    Check(asked == 8, "looking for roofs stops when the frame's time for it is over");
}

void CheckPoolsLieInDents()
{
    RainShelter shelter;
    const float camera[3] = {0.5f, 0.5f, 20.0f};
    const auto land = [](const float* position, float& top) {
        const float dent = std::hypot(position[0] - 10.5f, position[1] - 0.5f);
        const float hill = std::max(position[1] - 20.0f, 0.0f);
        const float house = position[0] < -40.0f ? 6.0f : 0.0f;
        top = 5.0f - 0.4f * std::exp(-dent * dent / 8.0f) + hill * 0.7f + house;
        return true;
    };
    for (int i = 0; i < 100; ++i)
        shelter.Update(0, camera, 512, land, [] { return false; });
    std::vector<float> texels(kShelterCells * kShelterCells * kShelterChannels);
    shelter.FillTexels(texels.data(), kShelterCells * kShelterChannels);
    const auto pool = [&](int x, int y) {
        return texels[((y + kShelterCells) % kShelterCells * kShelterCells + (x + kShelterCells) % kShelterCells) *
                          kShelterChannels + 1];
    };
    Check(pool(10, 0) > pool(-20, 0) + 0.1f && pool(-20, 0) > 0.0f && pool(0, 35) == 0.0f &&
              std::fabs(pool(-38, 0) - pool(-20, 0)) < 0.01f,
          "water gathers in a dent more than on level ground, never on a slope, and a wall digs no moat");
}

WalkerFrame OneWalker(float x, float y, bool airborne)
{
    WalkerFrame frame;
    frame.count = 1;
    frame.walkers[0].guid = 7;
    frame.walkers[0].position[0] = x;
    frame.walkers[0].position[1] = y;
    frame.walkers[0].position[2] = 5.0f;
    frame.walkers[0].height = 2.0f;
    frame.walkers[0].airborne = airborne;
    return frame;
}

void CheckStepsFollowTheStride()
{
    const auto puddleFrom = [](const float* foot) { return foot[0] >= 10.0f ? 1.0f : 0.0f; };
    PuddleSteps steps;
    double seconds = 5.0;
    const auto walk = [&](float from, float to, float speed) {
        for (float x = from; x < to; x += speed * static_cast<float>(kFrame), seconds += kFrame)
            steps.Follow(OneWalker(x, 0.0f, false), seconds, puddleFrom);
    };
    walk(0.0f, 10.0f, 7.0f);
    const unsigned onDryLand = steps.Count();
    walk(10.0f, 31.0f, 7.0f);
    const unsigned running = steps.Count();
    float left = 0.0f;
    float right = 0.0f;
    for (const PuddleStep& step : steps.Steps())
    {
        left = std::max(left, step.position[1]);
        right = std::min(right, step.position[1]);
    }
    Check(onDryLand == 0 && running >= 9 && running <= 12 && left > 0.1f && right < -0.1f,
          "a runner splashes with every stride inside a puddle, left and right in turn");

    steps.Follow(OneWalker(31.0f, 0.0f, false), seconds, puddleFrom);
    const unsigned stopped = steps.Count();
    for (int i = 0; i < 30; ++i)
        steps.Follow(OneWalker(31.0f, 0.0f, false), seconds += kFrame, puddleFrom);
    const unsigned standing = steps.Count();
    seconds += kFrame;
    steps.Follow(OneWalker(60.0f, 0.0f, false), seconds, puddleFrom);
    const unsigned moved = steps.Count();
    seconds += kFrame;
    for (int i = 0; i < 10; ++i, seconds += kFrame)
        steps.Follow(OneWalker(60.0f + 0.2f * i, 0.0f, true), seconds, puddleFrom);
    const unsigned jumping = steps.Count();
    steps.Follow(OneWalker(62.0f, 0.0f, false), seconds, puddleFrom);
    Check(standing == stopped && moved == standing && jumping == moved && steps.Count() == jumping + 1 &&
              steps.AnyLive(seconds + 1.0) && !steps.AnyLive(seconds + 2.0),
          "standing, a teleport and a jump splash nothing, landing splashes once, and it is over soon");

    const unsigned landed = steps.Count();
    const float foot[3] = {62.1f, 0.3f, 0.2f};
    steps.Footfall(OneWalker(0, 0, false).walkers[0].guid, foot, true, seconds, puddleFrom);
    steps.Footfall(987654321u, foot, true, seconds, puddleFrom);
    const PuddleStep heard = steps.Steps()[landed % kMostPuddleSteps];
    const unsigned told = steps.Count();
    walk(62.0f, 69.0f, 7.0f);
    Check(told == landed + 1 && heard.position[0] == foot[0] && heard.position[1] == foot[1] && heard.drops == 0.0f &&
              steps.Count() == told,
          "a footfall of the client puts the ring under that foot, leaves the drops to the client's spray and replaces "
          "the counted strides");
}

void CheckPuddlesKeepTheirPlace()
{
    const auto land = [](const float*, float& top) {
        top = 50.0f;
        return true;
    };
    const auto never = [] { return false; };
    RainShelter shelter;
    const float camera[3] = {-9460.0f, 60.0f, 60.0f};
    for (int i = 0; i < 100; ++i)
        shelter.Update(0, camera, 512, land, never);
    std::vector<float> texels(kShelterCells * kShelterCells * kShelterChannels);
    shelter.FillTexels(texels.data(), kShelterCells * kShelterChannels);
    size_t puddles = 0;
    size_t places = 0;
    float sharpest = 0.0f;
    for (float y = 0.0f; y < 110.0f; y += 0.37f)
        for (float x = -9510.0f; x < -9410.0f; x += 0.1f, ++places)
        {
            const float here = shelter.PuddleAt(x, y, 1.0f);
            puddles += here > 0.5f ? 1 : 0;
            sharpest = std::max(sharpest, std::fabs(here - shelter.PuddleAt(x + 0.01f, y, 1.0f)));
        }
    const float share = static_cast<float>(puddles) / places;
    std::printf("     puddles cover %.0f%% of level ground; %.2f within a hundredth of a yard\n",
                100.0f * share, sharpest);
    Check(share > 0.08f && share < 0.4f && sharpest < 0.12f && shelter.PuddleAt(-9460.0f, 60.0f, 0.3f) == 0.0f,
          "puddles cover a part of level ground, far from the map's origin without cuts, once it is soaked");
}

void CheckTheGroundSoaksAndDries()
{
    GroundWetness wetness;
    double seconds = 100.0;
    const auto run = [&](double length, float rain) {
        for (const double end = seconds + length; seconds < end; seconds += kFrame)
            wetness.Advance(seconds, rain);
        return wetness.Now();
    };
    const float soon = run(5.0, 1.0f);
    const float soaked = run(40.0, 1.0f);
    const float drying = run(60.0, 0.0f);
    const float dry = run(200.0, 0.0f);
    const float drizzle = run(300.0, 0.1f);
    Check(soon > 0.1f && soon < 0.25f && soaked == 1.0f && drying > 0.5f && drying < 0.7f && dry == 0.0f &&
              drizzle > 0.4f && drizzle < 0.7f,
          "the ground soaks within half a minute, dries slowly, and light rain leaves it half wet");
}

unsigned StrikesIn(double length, StormStrength strength, float* brightest)
{
    LightningStorm storm;
    *brightest = 0.0f;
    for (double seconds = 0.0; seconds < length; seconds += kFrame)
    {
        storm.Advance(seconds, strength);
        *brightest = std::max(*brightest, storm.Flash().strength);
    }
    return storm.Strikes();
}

void CheckLightningKeepsItsPace()
{
    float bright = 0.0f;
    float rainBright = 0.0f;
    float dark = 0.0f;
    const unsigned thunder = StrikesIn(120.0, StormStrength::Thunder, &bright);
    const unsigned rain = StrikesIn(600.0, StormStrength::HeavyRain, &rainBright);
    const unsigned none = StrikesIn(600.0, StormStrength::None, &dark);
    std::printf("     %u strikes in two minutes of thunder, %u in ten minutes of heavy rain\n", thunder, rain);
    Check(thunder >= 15 && thunder <= 60 && rain >= 9 && rain <= 34 && none == 0 && dark == 0.0f && bright > 0.6f &&
              bright <= 1.0f,
          "lightning strikes every few seconds in thunder, now and then in heavy rain and never without");
    Check(StormIn(kThunderWeather, 0.3f) == StormStrength::Thunder && StormIn(5, 1.0f) == StormStrength::HeavyRain &&
              StormIn(3, 0.3f) == StormStrength::None && StormIn(kThunderWeather, 0.0f) == StormStrength::None,
          "the storm follows the client's weather and how hard it rains");
}

void CheckTheBoltReachesTheGround()
{
    LightningStorm storm;
    bool struck = false;
    bool grounded = true;
    bool fromTheSky = true;
    for (double seconds = 0.0; seconds < 60.0; seconds += kFrame)
    {
        const unsigned before = storm.Strikes();
        storm.Advance(seconds, StormStrength::Thunder);
        if (storm.Strikes() == before)
            continue;
        struck = true;
        float lowest = 1.0e9f;
        float highest = 0.0f;
        for (const BoltVertex& vertex : storm.Vertices())
        {
            lowest = std::min(lowest, vertex.up);
            highest = std::max(highest, vertex.up);
        }
        grounded &= lowest < 600.0f;
        fromTheSky &= highest > 11000.0f && storm.Vertices().size() % 3 == 0;
    }
    Check(struck && grounded && fromTheSky, "a bolt hangs from the clouds down to the horizon");
}

void CheckWeatherRules()
{
    CheckRoofsAreRemembered();
    CheckPoolsLieInDents();
    CheckPuddlesKeepTheirPlace();
    CheckStepsFollowTheStride();
    CheckTheGroundSoaksAndDries();
    CheckLightningKeepsItsPace();
    CheckTheBoltReachesTheGround();
}

class WeatherScene
{
public:
    WeatherScene(Harness& h, Vec3 eye, Vec3 at, bool rising = false)
        : m_view(MakeClientDepthView(eye, at)), m_client(h, m_view)
    {
        const float low = rising ? RisingLandAt(-kLandExtent) : kLandZ;
        const float high = rising ? RisingLandAt(kLandExtent) : kLandZ;
        AddQuad(m_scene, {-kLandExtent, -kLandExtent, low}, {kLandExtent, -kLandExtent, high},
                {kLandExtent, kLandExtent, high}, {-kLandExtent, kLandExtent, low}, kLandColour);
        AddBox(m_scene, {kRoofNear, -kRoofHalfWidth, kRoofUnderside}, {kRoofFar, kRoofHalfWidth, kRoofTop},
               kDeckColour);
        AddBox(m_scene, {kRoofNear, kRoofHalfWidth - 0.4f, kLandZ}, {kRoofFar, kRoofHalfWidth, kRoofUnderside},
               kUndersideColour);
        AddBox(m_scene, {34, -14, kLandZ}, {38, -9, 7}, kDeckColour);
        m_client.UseScene(m_scene);
    }

    void Add(Vec3 low, Vec3 high, DWORD colour)
    {
        AddBox(m_scene, low, high, colour);
        m_client.UseScene(m_scene);
    }

    void Begin(bool(__cdecl* top)(const float*, float&), float rain, unsigned weather, int frames)
    {
        vf_test_weather_reset();
        m_seconds = 50.0;
        m_top = top;
        Continue(rain, weather, frames);
    }

    void Continue(float rain, unsigned weather, int frames, const WalkerFrame* walkers = nullptr)
    {
        for (int i = 0; i < frames; ++i, m_seconds += kFrame)
            vf_test_weather_advance(m_seconds, m_view.in.camPos, rain, weather, m_top, walkers);
        if (!walkers)
            Sleep(kLongerThanTheUploadPauseMs);
    }

    void StepEverywhere()
    {
        WalkerFrame walkers;
        walkers.count = kMaxWalkers;
        for (const bool airborne : {true, false})
        {
            for (uint32_t i = 0; i < walkers.count; ++i)
            {
                const float x = m_view.in.camPos[0] - 8.0f + 3.0f * (i % 8);
                const float y = m_view.in.camPos[1] - 8.0f + 3.0f * (i / 8);
                walkers.walkers[i] = {i + 100ull, {x, y, kGameLikeWorldOffset.z + kLandZ}, 2.0f, airborne};
            }
            m_seconds += 0.001;
            vf_test_weather_advance(m_seconds, m_view.in.camPos, 1.0f, kThunderWeather, m_top, &walkers);
        }
    }

    WeatherReading Read() const
    {
        WeatherReading reading;
        vf_test_weather_state(&reading.wetness);
        return reading;
    }

    void Face(Vec3 eye, Vec3 at)
    {
        m_view = MakeClientDepthView(eye, at);
        m_client.UseView(m_view);
    }

    Image Draw(std::initializer_list<Pass> passes, bool* drawn = nullptr)
    {
        WaterFrame frame;
        frame.calls = WaterCalls::None;
        frame.stripCount = 0;
        frame.otherPass = false;
        bool all = true;
        const std::vector<Pass> wanted(passes);
        frame.weather = [&](const WaterView& view) {
            for (const Pass pass : wanted)
                all &= vf_test_weather_draw(pass, &view.in, &view.water) != 0;
        };
        const Image image = m_client.Render(frame).image;
        if (drawn)
            *drawn = all;
        return image;
    }

    WaterView& View() { return m_view; }

private:
    WaterView m_view;
    BasinClient m_client;
    std::vector<SceneVertex> m_scene;
    bool(__cdecl* m_top)(const float*, float&) = nullptr;
    double m_seconds = 0.0;
};

bool LandAt(const WaterView& view, UINT x, UINT y, Vec3& land)
{
    const Vec3 ray = PixelRay(view, x + 0.5f, y + 0.5f);
    const float depth = ViewDepthOfPlane(view, ray, kLandZ);
    if (depth <= 0.0f || depth > 60.0f)
        return false;
    land = {view.eye.x + ray.x * depth - kGameLikeWorldOffset.x, view.eye.y + ray.y * depth - kGameLikeWorldOffset.y,
            kLandZ};
    return true;
}

struct Brightness
{
    double open = 0.0;
    double covered = 0.0;
    double sky = 0.0;
};

double Mean(double sum, size_t count)
{
    return count ? sum / count : 0.0;
}

Brightness MeasureLand(const WaterView& view, const Image& before, const Image& after)
{
    double sums[3] = {};
    size_t counts[3] = {};
    for (UINT y = 0; y < view.world.Height; ++y)
        for (UINT x = 0; x < view.world.Width; ++x)
        {
            Vec3 land;
            int place = -1;
            if (NearColour(before.At(x, y), kLandColour, 2) && LandAt(view, x, y, land))
            {
                const bool deepUnder = land.x > kRoofNear + 2.0f && land.x < kRoofFar - 2.0f &&
                                       std::fabs(land.y) < kRoofHalfWidth - 2.0f;
                const bool wellOut = land.x < kRoofNear - 2.0f || land.x > kRoofFar + 2.0f ||
                                     std::fabs(land.y) > kRoofHalfWidth + 2.0f;
                place = deepUnder ? 1 : wellOut ? 0 : -1;
            }
            else if (y < 4)
                place = 2;
            if (place < 0)
                continue;
            sums[place] += 255.0 * (after.Luma(x, y) - before.Luma(x, y));
            ++counts[place];
        }
    return {Mean(sums[0], counts[0]), Mean(sums[1], counts[1]), Mean(sums[2], counts[2])};
}

size_t ChangedBeforeTheLand(const WaterView& view, const Image& a, const Image& b)
{
    size_t changed = 0;
    Vec3 land;
    for (UINT y = 0; y < view.world.Height; ++y)
        for (UINT x = 0; x < view.world.Width; ++x)
            changed += LandAt(view, x, y, land) && std::memcmp(a.At(x, y), b.At(x, y), 3) != 0 ? 1 : 0;
    return changed;
}

void CheckRainWetsOnlyTheOpenGround(Harness& h, const std::wstring& outDir)
{
    WeatherScene scene(h, {0, 0, 3.2f}, {20, 0, 1.0f});
    scene.Begin(&TopWithRoof, 1.0f, kFineRain, kSoakingFrames);
    const Image dry = scene.Draw({});
    scene.Draw({kWetGroundPass});
    bool drawn = false;
    const Image wet = scene.Draw({kWetGroundPass}, &drawn);
    SaveImage(outDir, L"weather-wet-ground", wet);
    const Brightness change = MeasureLand(scene.View(), dry, wet);
    const WeatherReading reading = scene.Read();
    std::printf("     wetness %.2f, roofs known %.2f; the open ground changes by %.1f, that under the roof by %.1f, "
                "the sky by %.1f\n",
                reading.wetness, reading.roofsKnown, change.open, change.covered, change.sky);
    Check(drawn && reading.wetness == 1.0f && change.open < -8.0 && std::fabs(change.covered) < 1.5 &&
              change.sky == 0.0,
          "rain darkens the open ground and leaves that under a roof and the sky alone");
}

float SharpestStep(const WaterView& view, const Image& dry, const Image& wet)
{
    const auto share = [&](UINT x, UINT y) { return wet.Luma(x, y) / std::max(dry.Luma(x, y), 0.01f); };
    float sharpest = 0.0f;
    for (UINT y = 1; y < view.world.Height; ++y)
        for (UINT x = 1; x < view.world.Width; ++x)
        {
            const float here = share(x, y);
            sharpest = std::max({sharpest, std::fabs(here - share(x - 1, y)), std::fabs(here - share(x, y - 1))});
        }
    return sharpest;
}

void CheckPuddlesHaveNoStraightEdges(Harness& h, const std::wstring& outDir)
{
    float sharpest = 0.0f;
    for (int place = 0; place < 12; ++place)
    {
        const Vec3 eye = {-60.0f + 11.0f * place, 40.0f + 7.0f * place, 14.0f};
        WeatherScene scene(h, eye, {eye.x + 0.5f, eye.y, 0.0f});
        scene.Begin(&TopOfOpenLand, 1.0f, kFineRain, kSoakingFrames);
        scene.Continue(0.0f, 0, 30);
        const Image dry = scene.Draw({});
        scene.Draw({kWetGroundPass});
        const Image wet = scene.Draw({kWetGroundPass});
        const float step = SharpestStep(scene.View(), dry, wet);
        if (step > sharpest)
            SaveImage(outDir, L"weather-puddle-edges", wet);
        sharpest = std::max(sharpest, step);
    }
    std::printf("     sharpest step in the wet ground from one pixel to the next %.3f\n", sharpest);
    Check(sharpest < 0.05f, "puddles fade in everywhere, without a straight cut along the cells of their noise");
}

Vec3 MiddleOfAPuddle()
{
    RainShelter shelter;
    const float around[3] = {kGameLikeWorldOffset.x, kGameLikeWorldOffset.y, kGameLikeWorldOffset.z};
    for (int i = 0; i < 100; ++i)
        shelter.Update(0, around, 512, &TopOfOpenLand, [] { return false; });
    std::vector<float> texels(kShelterCells * kShelterCells * kShelterChannels);
    shelter.FillTexels(texels.data(), kShelterCells * kShelterChannels);
    Vec3 middle = {0, 0, kLandZ};
    float widest = 0.0f;
    for (float y = -30.0f; y <= 30.0f; y += 0.5f)
        for (float x = -30.0f; x <= 30.0f; x += 0.5f)
        {
            float water = 0.0f;
            for (int side = 0; side < 16; ++side)
                for (const float reach : {0.7f, 1.4f, 2.1f, 2.8f})
                    water += shelter.PuddleAt(around[0] + x + reach * std::cos(side * 0.3927f),
                                              around[1] + y + reach * std::sin(side * 0.3927f), 1.0f);
            if (water > widest)
            {
                widest = water;
                middle = {x, y, kLandZ};
            }
        }
    return middle;
}

void CheckStepsSplashInPuddles(Harness& h, const std::wstring& outDir)
{
    const Vec3 puddle = MiddleOfAPuddle();
    WeatherScene scene(h, {puddle.x - 4.5f, puddle.y, 2.2f}, puddle);
    scene.Begin(&TopOfOpenLand, 1.0f, kFineRain, kSoakingFrames);
    scene.Draw({kWetGroundPass});
    const Image still = scene.Draw({kWetGroundPass});
    WalkerFrame walkers;
    walkers.count = 3;
    for (int frame = 0; frame < 24; ++frame)
    {
        for (uint32_t i = 0; i < walkers.count; ++i)
        {
            Walker& walker = walkers.walkers[i];
            walker.guid = i + 1;
            walker.height = 2.0f;
            walker.position[0] = kGameLikeWorldOffset.x + puddle.x - 0.8f + 1.0f * i;
            walker.position[1] = kGameLikeWorldOffset.y + puddle.y - 3.2f + 7.0f * static_cast<float>(kFrame) * frame;
            walker.position[2] = kGameLikeWorldOffset.z + kLandZ;
        }
        scene.Continue(1.0f, kFineRain, 1, &walkers);
    }
    bool drawn = false;
    const Image ringed = scene.Draw({kWetGroundPass});
    const Image splashed = scene.Draw({kWetGroundPass, kSplashPass}, &drawn);
    SaveImage(outDir, L"weather-splashes", splashed);
    const size_t rings = ChangedBeforeTheLand(scene.View(), still, ringed);
    const size_t drops = ChangedBeforeTheLand(scene.View(), ringed, splashed);
    std::printf("     steps change %zu pixels of the puddles, their drops %zu\n", rings, drops);
    Check(drawn && rings > 1500 && drops > 300 && drops < 20000,
          "steps into puddles spread rings on them and throw drops up");
}

void CheckPuddlesReflectTheSkyFromLowDown(Harness& h, const std::wstring& outDir)
{
    const Vec3 puddle = MiddleOfAPuddle();
    const float ground = RisingLandAt(puddle.x);
    const Vec3 eye = {puddle.x - 6.0f, puddle.y, ground + 0.7f};
    WeatherScene scene(h, eye, {puddle.x + 6.0f, puddle.y, ground + 0.4f}, true);
    scene.Begin(&TopOfRisingLand, 1.0f, kFineRain, kSoakingFrames);
    scene.Continue(0.0f, 0, 10);
    scene.Draw({kWetGroundPass, kRememberPass});
    const Image wet = scene.Draw({kWetGroundPass, kRememberPass});
    SaveImage(outDir, L"weather-puddle-from-low-down", wet);
    size_t dry = 0;
    size_t blue = 0;
    for (UINT y = 0; y < scene.View().world.Height; ++y)
        for (UINT x = 0; x < scene.View().world.Width; ++x)
        {
            const unsigned char* pixel = wet.At(x, y);
            const bool belowTheHorizon = PixelRay(scene.View(), x + 0.5f, y + 0.5f).z < -0.02f;
            dry += belowTheHorizon && NearColour(pixel, kLandColour, 14) ? 1 : 0;
            blue += belowTheHorizon && pixel[0] > pixel[1] ? 1 : 0;
        }
    std::printf("     from 0.7 yd above rising land %zu pixels of the puddles show the sky and %zu the dry ground\n", blue,
                dry);
    Check(blue > 20000 && dry < blue / 100, "puddles seen from low down reflect the sky, not the ground behind them");
}

struct Rail
{
    float low;
    float high;
};

constexpr Rail kRails[] = {{0.35f, 0.47f}, {0.85f, 0.97f}};
constexpr float kRailThickness = 0.1f;
constexpr float kRailPixelMargin = 1.5f;
constexpr int kSeenReflected = 14;

int RailBehindThePuddle(const WaterView& view, UINT x, UINT y, float railX)
{
    int inside = 0;
    for (const float face : {railX, railX + kRailThickness})
    for (const float margin : {-kRailPixelMargin, kRailPixelMargin})
    {
        const Vec3 ray = PixelRay(view, x + 0.5f, y + 0.5f + margin);
        const float depth = ViewDepthOfPlane(view, ray, kLandZ);
        const float ground = view.eye.x + ray.x * depth - kGameLikeWorldOffset.x;
        const float risen = -ray.z * (face - ground) / ray.x;
        for (const Rail& rail : kRails)
            inside += risen > rail.low && risen < rail.high ? 1 : 0;
    }
    return inside == 4 ? 1 : inside == 0 ? 0 : -1;
}

void CheckPuddlesReflectAFenceWhole(Harness& h, const std::wstring& outDir)
{
    const Vec3 puddle = MiddleOfAPuddle();
    const Vec3 eye = {puddle.x - 6.0f, puddle.y, kLandZ + 2.2f};
    const float railX = puddle.x + 3.5f;
    WeatherScene scene(h, eye, {puddle.x + 3.0f, puddle.y, kLandZ + 0.6f});
    scene.Begin(&TopOfOpenLand, 1.0f, kFineRain, kSoakingFrames);
    scene.Continue(0.0f, 0, 10);
    scene.Draw({kWetGroundPass, kRememberPass});
    const Image open = scene.Draw({kWetGroundPass, kRememberPass});
    for (const Rail& rail : kRails)
        scene.Add({railX, puddle.y - 20.0f, kLandZ + rail.low},
                  {railX + kRailThickness, puddle.y + 20.0f, kLandZ + rail.high}, kUndersideColour);
    const Image fenced = scene.Draw({kWetGroundPass, kRememberPass});
    SaveImage(outDir, L"weather-puddle-fence", fenced);
    size_t counts[2][2] = {};
    for (UINT y = 0; y < scene.View().world.Height; ++y)
        for (UINT x = 0; x < scene.View().world.Width; ++x)
        {
            Vec3 land;
            const unsigned char* before = open.At(x, y);
            if (!LandAt(scene.View(), x, y, land) || land.x > railX - 0.5f || before[0] <= before[1] + kSeenReflected)
                continue;
            const int expected = RailBehindThePuddle(scene.View(), x, y, railX);
            if (expected >= 0)
            {
                const DWORD sky = D3DCOLOR_XRGB(before[2], before[1], before[0]);
                ++counts[expected][NearColour(fenced.At(x, y), sky, 6) ? 0 : 1];
            }
        }
    std::printf("     of the puddle's pixels %zu show the rails as they should and %zu miss them; %zu show the sky "
                "between them and %zu a rail that is not there\n",
                counts[1][1], counts[1][0], counts[0][0], counts[0][1]);
    Check(counts[1][1] > 400 && counts[1][0] * 50 < counts[1][1] && counts[0][1] * 50 < counts[0][0],
          "a puddle reflects the thin rails of a fence whole and once, with the sky between them");
}

size_t PixelsTakenByTheWall(const WaterView& view, const Image& dry, const Image& wet)
{
    size_t taken = 0;
    for (UINT y = 0; y < view.world.Height; ++y)
        for (UINT x = 0; x < view.world.Width; ++x)
        {
            const unsigned char* before = dry.At(x, y);
            const unsigned char* after = wet.At(x, y);
            taken += after[2] > after[1] + 6 && before[2] <= before[1] ? 1 : 0;
        }
    return taken;
}

void CheckPuddlesRememberWhatLeftTheScreen(Harness& h, const std::wstring& outDir)
{
    const Vec3 puddle = MiddleOfAPuddle();
    const Vec3 eye = {puddle.x - 6.0f, puddle.y, kLandZ + 2.5f};
    const Vec3 level = {eye.x + 10.0f, eye.y, eye.z + 1.5f};
    const Vec3 down = {eye.x + 10.0f, eye.y, eye.z - 8.0f};
    WeatherScene scene(h, eye, level);
    scene.Add({eye.x + 45.0f, -200.0f, kLandZ}, {eye.x + 47.0f, 200.0f, kLandZ + 60.0f}, kDeckColour);
    scene.Begin(&TopOfOpenLand, 1.0f, kFineRain, kSoakingFrames - 60);
    scene.Continue(0.0f, 0, 10);
    scene.Face(eye, down);
    const Image dry = scene.Draw({});
    const Image never = scene.Draw({kWetGroundPass});
    scene.Face(eye, level);
    for (int i = 0; i < 12; ++i)
    {
        scene.Continue(0.0f, 0, 1);
        scene.Draw({kWetGroundPass, kRememberPass});
    }
    scene.Face(eye, down);
    const Image remembered = scene.Draw({kWetGroundPass, kRememberPass});
    Image later = remembered;
    for (int i = 0; i < 30; ++i)
        later = scene.Draw({kWetGroundPass, kRememberPass});
    SaveImage(outDir, L"weather-puddle-remembers", remembered);
    SaveImage(outDir, L"weather-puddle-never-saw", never);
    const size_t before = PixelsTakenByTheWall(scene.View(), dry, never);
    const size_t after = PixelsTakenByTheWall(scene.View(), dry, remembered);
    const size_t kept = PixelsTakenByTheWall(scene.View(), dry, later);
    std::printf("     looking down, the wall out of sight colours %zu pixels of the puddles before it was seen, %zu "
                "after and %zu a second later\n",
                before, after, kept);
    Check(before < 200 && after > 20000 && kept * 20 > after * 19 && kept * 20 < after * 21,
          "puddles keep reflecting the landscape the camera turned away from");
}

double MeanBlue(const WaterView& view, const Image& image, const Image& puddles, const Image& none)
{
    double sum = 0.0;
    size_t count = 0;
    for (UINT y = 0; y < view.world.Height; ++y)
        for (UINT x = 0; x < view.world.Width; ++x)
            if (puddles.At(x, y)[1] + 6 < none.At(x, y)[1])
            {
                sum += image.At(x, y)[0];
                ++count;
            }
    return count ? sum / count : 0.0;
}

void CheckPuddleReflectionsHaveTheirOwnStrength(Harness& h, Config cfg)
{
    const Vec3 puddle = MiddleOfAPuddle();
    const Vec3 eye = {puddle.x - 6.0f, puddle.y, kLandZ + 1.5f};
    WeatherScene scene(h, eye, {puddle.x + 3.0f, puddle.y, kLandZ + 0.6f});
    scene.Begin(&TopOfOpenLand, 1.0f, kFineRain, kSoakingFrames);
    scene.Continue(0.0f, 0, 10);
    const auto with = [&](float puddles, float reflections) {
        cfg.puddles = puddles;
        cfg.puddleReflections = reflections;
        vf_test_set_config(&cfg);
        scene.Draw({kWetGroundPass, kRememberPass});
        return scene.Draw({kWetGroundPass, kRememberPass});
    };
    const Image none = with(0.0f, 0.5f);
    const Image dull = with(1.0f, 0.0f);
    const Image half = with(1.0f, 0.5f);
    const Image full = with(1.0f, 1.0f);
    const double blue[] = {MeanBlue(scene.View(), dull, dull, none), MeanBlue(scene.View(), half, dull, none),
                           MeanBlue(scene.View(), full, dull, none)};
    std::printf("     the puddles' mean blue is %.1f without reflections, %.1f at a half and %.1f in full\n", blue[0],
                blue[1], blue[2]);
    Check(blue[0] > 0.0 && blue[1] > blue[0] + 5.0 && blue[2] > blue[1] + 5.0,
          "the reflections of the puddles have their own strength, and without them the puddles stay dark and wet");
}

void CheckLightningLightsTheSkyAndTheLand(Harness& h, const std::wstring& outDir)
{
    WeatherScene scene(h, {0, 0, 3.2f}, {20, 0, 3.0f});
    scene.Begin(&TopWithRoof, 0.5f, kThunderWeather, 400);
    WeatherReading reading = scene.Read();
    for (int i = 0; i < 600 && reading.flash < 0.55f; ++i)
    {
        scene.Continue(0.5f, kThunderWeather, 1);
        reading = scene.Read();
    }
    const Vec3 eye = {0, 0, 3.2f};
    const Image before = scene.Draw({});
    scene.Draw({kLightningPass});
    bool drawn = false;
    const Image struck = scene.Draw({kLightningPass}, &drawn);
    const Brightness change = MeasureLand(scene.View(), before, struck);
    scene.Face(eye, {eye.x + 50.0f * reading.direction[0], eye.y + 50.0f * reading.direction[1], eye.z + 14.0f});
    const Image skyBefore = scene.Draw({});
    const Image skyStruck = scene.Draw({kLightningPass});
    SaveImage(outDir, L"weather-lightning", skyStruck);
    size_t white = 0;
    for (UINT y = 0; y < skyStruck.h; ++y)
        for (UINT x = 0; x < skyStruck.w; ++x)
            white += skyStruck.Luma(x, y) > 0.92f && skyBefore.Luma(x, y) < 0.8f ? 1 : 0;
    std::printf("     flash %.2f: open ground +%.1f, under the roof +%.1f, sky +%.1f; the bolt covers %zu pixels\n",
                reading.flash, change.open, change.covered, change.sky, white);
    Check(drawn && change.open > 10.0 && change.covered < 0.5 * change.open && change.sky > 10.0,
          "lightning lights up the land and the sky, and hardly what stands under a roof");
    Check(white > 200, "the bolt stands in the sky where it strikes");
}

void CheckWeatherKeepsTheClientsState(Harness& h)
{
    IDirect3DDevice9* dev = h.dev;
    IDirect3DTexture9* texture = nullptr;
    IDirect3DVertexBuffer9* stream = nullptr;
    dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr);
    dev->CreateVertexBuffer(64, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &stream, nullptr);
    WeatherScene scene(h, {0, 0, 3.2f}, {20, 0, 3.0f});
    scene.Begin(&TopWithRoof, 1.0f, kThunderWeather, kSoakingFrames);
    for (int i = 0; i < 600 && scene.Read().flash <= 0.0f; ++i)
        scene.Continue(1.0f, kThunderWeather, 1);
    scene.Draw({kWetGroundPass});
    scene.StepEverywhere();
    scene.Draw({kWetGroundPass, kSplashPass, kLightningPass});
    std::string difference;
    bool kept = true;
    bool drawn = true;
    dev->BeginScene();
    for (const Pass pass : {kWetGroundPass, kSplashPass, kLightningPass})
    {
        water_fft_checks::SetSentinels(dev, texture, stream);
        WaterSentinel before;
        ReadWaterSentinel(dev, before);
        const water_fft_checks::DeviceSnapshot first = water_fft_checks::Snapshot(dev);
        drawn &= vf_test_weather_draw(pass, &scene.View().in, &scene.View().water) != 0;
        const std::string changed = water_fft_checks::SnapshotDifference(first, water_fft_checks::Snapshot(dev));
        WaterSentinel after;
        ReadWaterSentinel(dev, after);
        kept &= changed.empty() && SameWaterSentinel(before, after, false);
        if (!changed.empty())
            difference += std::to_string(pass) + " " + changed + "; ";
        ReleaseWaterSentinel(before);
        ReleaseWaterSentinel(after);
    }
    dev->EndScene();
    dev->SetTexture(water_fft_checks::kSentinelTextureStage, nullptr);
    dev->SetStreamSource(1, nullptr, 0, 0);
    if (texture)
        texture->Release();
    if (stream)
        stream->Release();
    if (!difference.empty())
        std::printf("     changed: %s\n", difference.c_str());
    Check(kept && drawn, "rain, wet ground and lightning give the client's state back");
}

void CheckWeatherPasses(Harness& h, const std::wstring& outDir)
{
    Config base;
    vf_test_get_config(&base);
    Config cfg = base;
    cfg.wetGround = cfg.puddles = cfg.puddleReflections = cfg.lightning = 1.0f;
    vf_test_set_config(&cfg);
    CheckPuddleReflectionsHaveTheirOwnStrength(h, cfg);
    vf_test_set_config(&cfg);
    CheckRainWetsOnlyTheOpenGround(h, outDir);
    CheckPuddlesHaveNoStraightEdges(h, outDir);
    CheckStepsSplashInPuddles(h, outDir);
    CheckPuddlesReflectTheSkyFromLowDown(h, outDir);
    CheckPuddlesReflectAFenceWhole(h, outDir);
    CheckPuddlesRememberWhatLeftTheScreen(h, outDir);
    CheckLightningLightsTheSkyAndTheLand(h, outDir);
    CheckWeatherKeepsTheClientsState(h);
    vf_test_weather_reset();
    vf_test_set_config(&base);
}
}
