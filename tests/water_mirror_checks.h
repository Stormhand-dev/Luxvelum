#pragma once

namespace water_mirror_checks
{
using namespace water_checks;

constexpr float kNear = 1.0e-3f;
constexpr DWORD kDeckColour = 0xFFD020A0;
constexpr DWORD kUndersideColour = 0xFF20C0E0;
constexpr float kDeckLeft = -6.0f;
constexpr float kDeckRight = 18.0f;
constexpr float kDeckNearX = 40.0f;
constexpr float kDeckFarX = 60.0f;
constexpr float kDeckUnderside = 2.5f;
constexpr float kDeckTop = 3.5f;
constexpr double kLeastRightPixels = 0.99;

void Transform(const float* point, const float* matrix, float* out)
{
    for (int column = 0; column < 4; ++column)
    {
        out[column] = 0.0f;
        for (int row = 0; row < 4; ++row)
            out[column] += point[row] * matrix[row * 4 + column];
    }
}

void CheckThePlaneOfTheNearestWaterIsMirrored()
{
    const float camera[3] = {0.0f, 0.0f, 20.0f};
    const float lake[6] = {14.0f, -16.0f, 10.0f, 46.0f, 16.0f, 10.0f};
    const float farSea[6] = {284.0f, -16.0f, 0.0f, 316.0f, 16.0f, 0.0f};
    const float nearbyPond[6] = {12.0f, -16.0f, 15.0f, 44.0f, 16.0f, 15.0f};
    MirrorPlanePicker picker;
    float height = -1.0f;
    const bool nothing = picker.Pick(height);
    picker.Add(lake, camera);
    picker.Add(farSea, camera);
    const bool found = picker.Pick(height);
    const float first = height;
    picker.Add(lake, camera);
    picker.Add(nearbyPond, camera);
    picker.Pick(height);
    const float held = height;
    picker.Add(lake, camera);
    picker.Add(nearbyPond, camera);
    picker.Add(nearbyPond, camera);
    picker.Pick(height);
    Check(!nothing && found && std::fabs(first - 10.0f) < kNear && std::fabs(held - 10.0f) < kNear &&
              std::fabs(height - 15.0f) < kNear,
          "the nearest water is mirrored, and another height takes over only when it clearly outweighs it");
}

void CheckASeaInOnePieceHasAHeight()
{
    const float camera[3] = {0.0f, 0.0f, 9.0f};
    const float sea[6] = {-400.0f, -260.0f, 0.0f, 133.0f, 270.0f, 0.0f};
    const float waterfall[6] = {2.0f, -16.0f, 0.0f, 35.0f, 16.0f, 30.0f};
    MirrorPlanePicker picker;
    float height = -1.0f;
    picker.Add(sea, camera);
    const bool found = picker.Pick(height);
    const float seaHeight = height;
    picker.Add(waterfall, camera);
    Check(found && std::fabs(seaHeight) < kNear && !picker.Pick(height),
          "a sea the client joined into one large piece is mirrored, and a waterfall is not taken for a mirror");
}

void CheckWaterInABuildingHasItsHeight()
{
    struct Vertex
    {
        uint32_t flow;
        float height;
    };
    struct BuildingWater
    {
        unsigned char geometry[0x48];
        unsigned char group[0x140];
        Vertex vertices[9];
        unsigned char tiles[4];
    };
    BuildingWater* water = nullptr;
    for (uintptr_t at = 0x20000000; !water && at < 0x70000000; at += 0x01000000)
        water = static_cast<BuildingWater*>(VirtualAlloc(reinterpret_cast<void*>(at), sizeof(BuildingWater),
                                                         MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!water)
    {
        Check(false, "memory a 32-bit client can address is there for the water in a building");
        return;
    }
    for (int i = 0; i < 9; ++i)
        water->vertices[i].height = i % 3 == 2 ? -90.0f : 5.0f;
    const unsigned char tiles[4] = {0x01, 0x0F, 0x01, 0x0F};
    std::memcpy(water->tiles, tiles, sizeof(tiles));
    const uint32_t counts[4] = {3, 3, 2, 2};
    const auto put = [](unsigned char* block, size_t offset, const void* value, size_t size)
    { std::memcpy(block + offset, value, size); };
    const auto address = [](const void* block) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(block)); };
    const uint32_t table = 0x00A404D4;
    const uint32_t groupAddress = address(water->group);
    const uint32_t vertexAddress = address(water->vertices);
    const uint32_t tileAddress = address(water->tiles);
    unsigned char* geometry = water->geometry;
    put(water->group, 0x114, counts, sizeof(counts));
    put(water->group, 0x134, &vertexAddress, sizeof(vertexAddress));
    put(water->group, 0x138, &tileAddress, sizeof(tileAddress));
    put(geometry, 0, &table, sizeof(table));
    put(geometry, 0x0C, &groupAddress, sizeof(groupAddress));
    const float world[16] = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 700, -300, 40, 1};
    const float bounds[4] = {710.0f, -290.0f, 60.0f, 50.0f};
    float box[6] = {};
    const bool read = engine::ReadBuildingWater(geometry, world, bounds, box);
    const uint32_t chunkTable = 0x00A404C0;
    put(geometry, 0, &chunkTable, sizeof(chunkTable));
    float unused[6];
    Check(read && std::fabs(box[2] - 45.0f) < kNear && std::fabs(box[5] - 45.0f) < kNear && box[0] == 660.0f &&
              box[3] == 760.0f && !engine::ReadBuildingWater(geometry, world, bounds, unused),
          "water in a building is mirrored at the height of its shown tiles, not at the middle of the building");
    VirtualFree(water, 0, MEM_RELEASE);
}

MirrorView MirrorOf(const WaterView& view, float surface)
{
    float projection[16];
    RemapToD3DDepthRange(view.proj, projection);
    MirrorView mirrored;
    MirrorTheCamera(view.view, projection, view.eye.z, surface + kGameLikeWorldOffset.z, mirrored);
    return mirrored;
}

WaterView MakeClientDepthView(Vec3 eye, Vec3 at)
{
    WaterView view = MakeWaterView(eye, at);
    view.world.MaxZ = kClientWorldMaxZ;
    view.in.viewport.MaxZ = kClientWorldMaxZ;
    return view;
}

void CheckModelsAreMirroredThroughTheClientsView()
{
    const WaterView view = MakeWaterView({0, 0, 9}, {100, 12, 4});
    const MirrorView mirrored = MirrorOf(view, 0.0f);
    float behindTheView[16];
    bool same = MirrorBehindTheView(view.view, mirrored, behindTheView);
    const float point[4] = {40.0f, -7.0f, -6.0f, 1.0f};
    float viewSpace[4];
    float expected[4];
    float got[4];
    Transform(point, mirrored.view, viewSpace);
    Transform(viewSpace, mirrored.projection, expected);
    Transform(point, view.view, viewSpace);
    Transform(viewSpace, behindTheView, got);
    for (int axis = 0; axis < 4; ++axis)
        same = same && std::fabs(expected[axis] - got[axis]) < 0.01f;
    Check(same, "a model already in the client's view lands in the mirrored picture where the ground around it does");
}

void CheckTheMirroredCameraSeesTheReflection()
{
    const WaterView view = MakeWaterView({0, 0, 9}, {100, 12, 4});
    const MirrorView mirrored = MirrorOf(view, 0.0f);
    float projection[16];
    RemapToD3DDepthRange(view.proj, projection);
    bool placed = true;
    bool clipped = true;
    for (const Vec3 thing : {Vec3{40, 5, 3}, Vec3{70, -14, 12}, Vec3{25, 2, 0.5f}, Vec3{50, 3, -2}})
    {
        const Vec3 offset = Sub(Add(thing, kGameLikeWorldOffset), view.eye);
        const float seen[4] = {offset.x, offset.y, offset.z, 1.0f};
        const float reflection[4] = {offset.x, offset.y, offset.z - 2.0f * thing.z, 1.0f};
        float viewSpace[4];
        float inTheMirror[4];
        float onTheScreen[4];
        Transform(seen, mirrored.view, viewSpace);
        Transform(viewSpace, mirrored.projection, inTheMirror);
        Transform(reflection, view.view, viewSpace);
        Transform(viewSpace, projection, onTheScreen);
        placed = placed && std::fabs(inTheMirror[0] + onTheScreen[0]) < 0.01f;
        for (int axis = 1; axis < 4; ++axis)
            placed = placed && std::fabs(inTheMirror[axis] - onTheScreen[axis]) < 0.01f;
        float side = 0.0f;
        for (int axis = 0; axis < 4; ++axis)
            side += inTheMirror[axis] * mirrored.clipPlane[axis];
        clipped = clipped && (side > 0.0f) == (thing.z > 0.0f);
    }
    Check(placed, "the mirrored camera sees each thing where its reflection stands on the screen, left and right "
                  "swapped");
    Check(clipped, "what lies under the water is cut from the mirrored picture");
    MirrorView unused;
    Check(!MirrorTheCamera(view.view, projection, view.eye.z, view.eye.z + 1.0f, unused),
          "a camera below the water has no mirrored picture");
}

void CheckShadowsAndSunStayInTheWorld()
{
    const WaterView view = MakeWaterView({0, 0, 9}, {100, 12, 4});
    const MirrorView mirrored = MirrorOf(view, 0.0f);
    float rows[kMirrorShadowRows][4];
    for (int row = 0; row < kMirrorShadowRows; ++row)
        for (int axis = 0; axis < 4; ++axis)
            rows[row][axis] = 0.1f * static_cast<float>(row - 5) + 0.03f * static_cast<float>(axis * axis);
    float out[kMirrorShadowRows][4];
    bool same = MirrorShadowRows(view.view, mirrored.view, rows, kMirrorShadowRows, out);
    const float point[4] = {40.0f, -7.0f, -6.0f, 1.0f};
    float client[4];
    float reflected[4];
    Transform(point, view.view, client);
    Transform(point, mirrored.view, reflected);
    for (int row = 0; row < kMirrorShadowRows; ++row)
    {
        float before = 0.0f;
        float after = 0.0f;
        for (int axis = 0; axis < 4; ++axis)
        {
            before += rows[row][axis] * client[axis];
            after += out[row][axis] * reflected[axis];
        }
        same = same && std::fabs(before - after) < 0.01f;
    }
    Check(same, "a place in the mirrored picture reads the client's shadow maps where the same place on the screen "
                "does");
    const float sun[4] = {0.36f, 0.48f, 0.8f, 0.0f};
    float sunInView[4];
    float expected[4];
    float turned[3];
    Transform(sun, view.view, sunInView);
    Transform(sun, mirrored.view, expected);
    const bool turnedAtAll = MirrorViewDirection(view.view, mirrored.view, sunInView, turned);
    Check(turnedAtAll && std::fabs(turned[0] - expected[0]) < kNear && std::fabs(turned[1] - expected[1]) < kNear &&
              std::fabs(turned[2] - expected[2]) < kNear,
          "the sun stays where it is in the world while the mirrored picture is drawn");
}

bool BoxReachesTheScreen(const WaterView& view, const float* box)
{
    int beyond[5] = {};
    for (int corner = 0; corner < 8; ++corner)
    {
        const Vec3 place = {box[corner & 1 ? 3 : 0], box[corner & 2 ? 4 : 1], box[corner & 4 ? 5 : 2]};
        const Vec3 offset = Sub(place, view.eye);
        const float point[4] = {offset.x, offset.y, offset.z, 1.0f};
        float viewSpace[4];
        float clip[4];
        Transform(point, view.view, viewSpace);
        Transform(viewSpace, view.proj, clip);
        beyond[0] += clip[0] < -clip[3];
        beyond[1] += clip[0] > clip[3];
        beyond[2] += clip[1] < -clip[3];
        beyond[3] += clip[1] > clip[3];
        beyond[4] += clip[3] <= 0.0f;
    }
    return std::none_of(std::begin(beyond), std::end(beyond), [](int corners) { return corners == 8; });
}

MirrorView MirrorAt(const WaterView& view, float surface, float (&camera)[3])
{
    const Vec3 eye = Sub(view.eye, kGameLikeWorldOffset);
    camera[0] = eye.x;
    camera[1] = eye.y;
    camera[2] = eye.z;
    MirrorView mirrored = MirrorOf(view, surface);
    mirrored.planeHeight = surface;
    return mirrored;
}

void CheckOnlyWhatTheWaterShowsIsDrawnMirrored()
{
    const WaterView view = MakeClientDepthView({0, 0, 12}, {60, 0, 0});
    float camera[3];
    const MirrorView mirrored = MirrorAt(view, 0.0f, camera);
    const std::vector<WaterBox> canal = {{{20, -10, 0, 90, 10, 0}}};
    const std::vector<WaterBox> elsewhere = {{{20, -10, 30, 90, 10, 30}}};
    const std::vector<WaterBox> aroundTheCamera = {{{-50, -50, 0, 50, 50, 0}}};
    const NdcWindow window = WindowOfTheWater(mirrored, camera, canal);
    const NdcWindow whole = WindowOfTheWater(mirrored, camera, aroundTheCamera);
    Check(!window.Empty() && window.low[0] > -0.95f && window.high[0] < 0.95f &&
              std::fabs(window.low[0] + window.high[0]) < 0.01f &&
              WindowOfTheWater(mirrored, camera, elsewhere).Empty() && whole.low[0] == -1.0f && whole.high[0] == 1.0f,
          "the water's place on the screen is found, also when it reaches behind the camera, and other heights are "
          "left out");
    MirrorSight sight;
    sight.Look(mirrored, camera, window);
    const float facade[3] = {120, 0, 20};
    const float behind[3] = {-60, 0, 20};
    const float farAside[3] = {40, 150, 10};
    const float underWater[3] = {60, 0, -8};
    const float crumb[3] = {400, 0, 30};
    Check(sight.SeesSphere(facade, 15) && !sight.SeesSphere(behind, 15) && !sight.SeesSphere(farAside, 15) &&
              !sight.SeesSphere(underWater, 5) && !sight.SeesSphere(crumb, 0.3f) && sight.SeesSphere(crumb, 20),
          "a house at the canal is drawn mirrored; what stands behind the camera, far aside or under the water, or is "
          "too small to see is not");
    const float turned[16] = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 120, 0, 0, 1};
    const float wall[6] = {-10, -10, 0, 10, 10, 30};
    const float cellar[6] = {-10, -10, -20, 10, 10, -5};
    const float otherStreet[6] = {150, -10, 0, 170, 10, 30};
    Check(sight.SeesBox(wall, turned) && !sight.SeesBox(cellar, turned) && !sight.SeesBox(otherStreet, turned),
          "a building's parts are tried where the building stands");
}

FogParams EvenFog(float density)
{
    FogParams fog = {};
    fog.maxDistance = 5000.0f;
    fog.layers[0].density = density;
    fog.layers[0].endDistance = 99999.0f;
    fog.layers[0].upperHeight = 20.0f;
    fog.layers[0].upperFalloff = 0.005f;
    return fog;
}

void CheckTheFogLimitsTheMirror()
{
    FogVeil veil;
    const bool clear = veil.HidesFrom(0.0f) > 10000.0f;
    veil.Cover(EvenFog(0.005f), 12.0f, 0.0f);
    const float atTheWater = veil.HidesFrom(0.0f);
    const float expected = -std::log(kVeiledTransmittance) / 0.005f;
    const float onAHill = veil.HidesFrom(150.0f);
    FogVeil thin;
    thin.Cover(EvenFog(0.0005f), 12.0f, 0.0f);
    Check(clear && std::fabs(atTheWater - expected) < 0.1f * expected && onAHill > atTheWater && onAHill < 1200.0f &&
              thin.HidesFrom(0.0f) > 10000.0f,
          "the fog hides what stands far over the water, a hill only from farther away, and thin fog hides nothing");

    const WaterView view = MakeClientDepthView({0, 0, 12}, {60, 0, 0});
    float camera[3];
    const MirrorView mirrored = MirrorAt(view, 0.0f, camera);
    const std::vector<WaterBox> sea = {{{-50, -50, 0, 50, 50, 0}}};
    MirrorSight sight;
    sight.Look(mirrored, camera, WindowOfTheWater(mirrored, camera, sea), veil);
    const float nearHouse[3] = {300, 0, 10};
    const float farHouse[3] = {900, 0, 10};
    Check(sight.SeesSphere(nearHouse, 20) && !sight.SeesSphere(farHouse, 20),
          "what the fog hides from the water is not drawn mirrored");
    const ReflectedReach& reach = sight.Reach();
    const float seabed[3] = {100, 0, -20};
    const float crate[3] = {300, 0, 2};
    Check(reach.Shows(nearHouse, 20, 30, MirroredThing::World) &&
              !reach.Shows(farHouse, 20, 30, MirroredThing::World) &&
              !reach.Shows(seabed, 24, -5, MirroredThing::World) &&
              reach.Shows(crate, 1.2f, 3, MirroredThing::World) && !reach.Shows(crate, 1.2f, 3, MirroredThing::Model),
          "the client keeps nothing for the water that lies under it, behind the fog or is too small to see in it");
}

void CheckTheCameraLeavesOutWhatOnlyTheWaterShows()
{
    const WaterView view = MakeClientDepthView({0, 0, 12}, {30, 0, 0});
    float camera[3];
    MirrorAt(view, 0.0f, camera);
    MirrorSight sight;
    sight.LookThroughTheCamera(view.view, view.proj, camera);
    bool agrees = true;
    int seen = 0;
    int unseen = 0;
    for (int i = 0; i < 400; ++i)
    {
        const float middle[3] = {-100.0f + 400.0f * ((i * 37) % 101) / 101.0f,
                                 -200.0f + 400.0f * ((i * 53) % 97) / 97.0f, -20.0f + 150.0f * ((i * 71) % 89) / 89.0f};
        const float box[6] = {middle[0] - 16, middle[1] - 16, middle[2] - 5,
                              middle[0] + 16, middle[1] + 16, middle[2] + 5};
        const float onScreen[6] = {box[0] + kGameLikeWorldOffset.x, box[1] + kGameLikeWorldOffset.y,
                                   box[2] + kGameLikeWorldOffset.z, box[3] + kGameLikeWorldOffset.x,
                                   box[4] + kGameLikeWorldOffset.y, box[5] + kGameLikeWorldOffset.z};
        const bool reaches = BoxReachesTheScreen(view, onScreen);
        agrees = agrees && sight.SeesWorldBox(box) == reaches;
        ++(reaches ? seen : unseen);
    }
    Check(agrees && seen > 40 && unseen > 40,
          "the camera's own picture leaves out the ground kept for the water alone and nothing else");
    Check(GroundFlagsLeftOutOfTheView(0x38) == 0x28 && GroundFlagsLeftOutOfTheView(0x08) == 0x08,
          "ground left out of the camera's picture does not keep a wish for small textures");
}

void CheckNothingTheWaterShowsIsLeftOut()
{
    const WaterView view = MakeClientDepthView({3, -7, 9}, {50, 20, 2});
    float camera[3];
    const MirrorView mirrored = MirrorAt(view, 0.0f, camera);
    const std::vector<WaterBox> pond = {{{15, -5, 0, 70, 40, 0}}};
    MirrorSight sight;
    sight.Look(mirrored, camera, WindowOfTheWater(mirrored, camera, pond));
    bool all = true;
    int tried = 0;
    for (int i = 0; i < 400; ++i)
    {
        const float onWater[2] = {15.0f + 55.0f * ((i * 37) % 101) / 101.0f, -5.0f + 45.0f * ((i * 53) % 97) / 97.0f};
        const float along[2] = {onWater[0] - camera[0], onWater[1] - camera[1]};
        const float beyond = 1.0f + 3.0f * ((i * 71) % 89) / 89.0f;
        const float seen[3] = {camera[0] + along[0] * beyond, camera[1] + along[1] * beyond,
                               camera[2] * (beyond - 1.0f)};
        const float fromCamera[4] = {along[0], along[1], -camera[2], 1.0f};
        float viewSpace[4];
        float onScreen[4];
        Transform(fromCamera, mirrored.view, viewSpace);
        Transform(viewSpace, mirrored.projection, onScreen);
        if (std::fabs(onScreen[0]) > onScreen[3] || std::fabs(onScreen[1]) > onScreen[3])
            continue;
        ++tried;
        all = all && sight.SeesSphere(seen, 2.5f);
    }
    Check(all && tried > 200, "every point a flat water reflects to the camera is drawn mirrored");
}

void CheckTheMirrorLeavesTheGroundsTextureSize()
{
    const uint16_t farGround = 0x18;
    const uint16_t nearGround = 0x00;
    const uint16_t changedGround = 0x38;
    Check(GroundFlagsAfterTheMirror(farGround, 0x08) == farGround &&
              GroundFlagsAfterTheMirror(nearGround, 0x00) == nearGround &&
              GroundFlagsAfterTheMirror(changedGround, 0x08) == farGround,
          "far ground still wants its small textures after the mirrored draw, and is not made anew twice a frame");
}

void CheckEveryPartIsMeasuredOnItsOwn()
{
    CostProbe probe;
    CostFrame frame;
    const bool idle = !probe.Running() && probe.Advance(0.0, frame) == CostStep::Idle;
    probe.Start();
    double seconds = 100.0;
    int begun = 0;
    int ended = 0;
    for (int i = 0; i < 10000 && probe.Running(); ++i, seconds += 0.02)
    {
        frame.frame = 0.01 * (1 + probe.Stage());
        const CostStep step = probe.Advance(seconds, frame);
        begun += step == CostStep::MeasuringBegins ? 1 : 0;
        ended += step == CostStep::StageEnds ? 1 : 0;
    }
    bool apart = true;
    for (int stage = 0; stage < kCostStages; ++stage)
        apart &= probe.Frames(stage) > 100 && std::fabs(probe.Median(stage).frame - 0.01 * (1 + stage)) < 1e-9;
    Check(idle && begun == kCostStages && ended == kCostStages && probe.Finished() && !probe.Running() && apart,
          "the cost measurement goes through every part once and keeps the times apart");

    int changing = 0;
    for (const CostStage& stage : kCostStage)
    {
        ConfigStore store;
        store.Measure(stage.change);
        changing += SameLiveSettings(store.Get(), store.Chosen()) ? 0 : 1;
        store.StopMeasuring();
        apart &= SameLiveSettings(store.Get(), store.Chosen()) && !store.HasUnsavedChanges();
    }
    Check(apart && changing >= 9, "measuring leaves the chosen settings alone");
}

void CheckTheMirrorRestsWhenTheWaterIsHidden()
{
    WaterInView water;
    const bool unknown = !water.MirrorRests();
    for (int i = 0; i < kSmallWaterFramesBeforeTheMirrorRests - 1; ++i)
        water.Note(0.0f);
    const bool patient = !water.MirrorRests();
    water.Note(0.001f);
    bool fades = !water.MirrorRests();
    float presence = water.MirrorPresence();
    for (int i = 0; i < kFramesToFadeTheMirror - 1; ++i)
    {
        water.Note(0.015f);
        fades = fades && water.MirrorPresence() < presence;
        presence = water.MirrorPresence();
    }
    const bool rests = water.MirrorRests() && presence == 0.0f && !water.HardlyAny();
    bool hardlyAny = true;
    for (int i = 0; i < kSmallWaterFramesBeforeTheMirrorRests; ++i)
    {
        hardlyAny = hardlyAny && !water.HardlyAny();
        water.Note(0.001f);
    }
    hardlyAny = hardlyAny && water.HardlyAny();
    water.Note(0.025f);
    const bool steady = water.MirrorRests();
    water.Note(0.05f);
    const bool back = !water.MirrorRests() && water.MirrorPresence() > 0.0f && water.MirrorPresence() < 0.1f;
    for (int i = 0; i < 100; ++i)
        water.Note(0.025f);
    Check(unknown && patient && fades && rests && hardlyAny && steady && back && !water.MirrorRests() &&
              water.MirrorPresence() == 1.0f,
          "the mirror fades out and rests after a while of little water in view, and comes back with the first frame "
          "of more, fading in");
    const int untilItRests = kSmallWaterFramesBeforeTheMirrorRests + kFramesToFadeTheMirror;
    water.TellOfBuildings(false);
    for (int i = 0; i < untilItRests; ++i)
        water.Note(0.6f);
    const bool restsOnAnOpenLake = water.MirrorRests() && !water.HardlyAny();
    water.TellOfBuildings(true);
    water.Note(0.6f);
    Check(restsOnAnOpenLake && !water.MirrorRests(),
          "on a lake without a building or ship in the water the mirror rests however much of it shows");
}

void CheckBuildingsAtTheWaterAreFound()
{
    const float camera[3] = {0, 0, 12};
    const std::vector<WaterBox> lake = {{{10, -40, 5, 43, 40, 5}}};
    const auto found = [&](const WaterBox& building, float reach = kBuildingAtTheWaterYards) {
        return BuildingAtTheWater({building}, lake, camera, reach);
    };
    const WaterBox pier = {{20, 30, 2, 30, 90, 9}};
    const WaterBox bridge = {{15, -60, 7, 20, 60, 20}};
    const WaterBox hilltopHouse = {{20, 0, 14, 30, 10, 30}};
    const WaterBox cellar = {{20, 0, -20, 30, 10, 2}};
    const WaterBox houseInland = {{60, 0, 5, 80, 20, 20}};
    Check(found(pier) && found(bridge) && !found(hilltopHouse) && !found(cellar) && !found(houseInland) &&
              !found(pier, 20.0f) && !BuildingAtTheWater({}, lake, camera, kBuildingAtTheWaterYards),
          "piers, ships and bridges at the water near by call for the mirror; houses on a hill, inland or far away "
          "do not");
}

void CheckMirroredListKeepsGroupsWhole()
{
    const uint32_t indices[9] = {10, 11, 12, 13, 14, 15, 16, 17, 18};
    MirroredElement elements[9];
    elements[1] = {3, false, false};
    elements[2].seen = false;
    elements[3].seen = true;
    elements[4].seen = false;
    elements[5] = {1, true, true};
    elements[6].seen = false;
    elements[7] = {1, true, true};
    elements[8].seen = false;
    std::vector<uint32_t> kept;
    KeepSeenElements(elements, indices, 9, kept);
    const std::vector<uint32_t> expected = {10, 11, 12, 13, 15, 16, 17};
    Check(kept == expected,
          "models drawn as one group stay together in the mirror, and those that would merge stay apart");
}

void CheckGroundOffTheScreenReachesTheClientsList()
{
    static constexpr uintptr_t kGroundIntoTheList = 0x007C3E7E;
    constexpr uintptr_t kBoxOutOfView = 0x0078FB20;
    const CallSite* const end = kMirrorCullSites + kMirrorCullSiteCount;
    const CallSite* const site = std::find_if(kMirrorCullSites, end, [](const CallSite& candidate) {
        return candidate.site == kGroundIntoTheList;
    });
    Check(site != end && site->originalTarget == kBoxOutOfView,
          "a hill or mountain off the screen is looked at turned over before the client takes its ground into its list");
}

void CheckWhatLeavesTheScreenStaysInTheWater()
{
    const WaterView view = MakeWaterView({0, 0, 9}, {14, 0, 0});
    const float water = kGameLikeWorldOffset.z;
    const auto box = [](Vec3 low, Vec3 high)
    {
        const Vec3 a = Add(low, kGameLikeWorldOffset);
        const Vec3 b = Add(high, kGameLikeWorldOffset);
        return std::array<float, 6>{a.x, a.y, a.z, b.x, b.y, b.z};
    };
    const auto stern = box({18, -6, 8}, {60, 6, 40});
    const auto behind = box({-60, -6, 8}, {-20, 6, 40});
    const auto aside = box({10, 80, 8}, {20, 90, 40});
    float reflected[6];
    ReflectBoxInWater(stern.data(), water, reflected);
    const bool sternKept = !BoxReachesTheScreen(view, stern.data()) && BoxReachesTheScreen(view, reflected);
    const bool ordered = reflected[2] < reflected[5];
    ReflectBoxInWater(behind.data(), water, reflected);
    const bool behindLeft = !BoxReachesTheScreen(view, reflected);
    ReflectBoxInWater(aside.data(), water, reflected);
    const bool asideLeft = !BoxReachesTheScreen(view, reflected);
    Check(sternKept && ordered && behindLeft && asideLeft,
          "a stern above the screen is kept for the water that reflects it, and what no water on the screen reflects "
          "is not");
    const float sphere[4] = {3.0f, 4.0f, water + 5.0f, 2.0f};
    float mirrored[4];
    ReflectSphereInWater(sphere, water, mirrored);
    Check(mirrored[0] == sphere[0] && mirrored[1] == sphere[1] && std::fabs(mirrored[2] - (water - 5.0f)) < kNear &&
              mirrored[3] == sphere[3],
          "a tree's sphere is looked for as deep under the water as it stands above it");
}

bool ReflectsTheUnderside(const WaterView& view, Vec3 ray, float depth, float margin)
{
    const Vec3 water = {view.eye.x + ray.x * depth - kGameLikeWorldOffset.x,
                        view.eye.y + ray.y * depth - kGameLikeWorldOffset.y, kWaterSurfaceZ};
    const float steps = (kDeckUnderside - kWaterSurfaceZ) / -ray.z;
    const float x = water.x + ray.x * steps;
    const float y = water.y + ray.y * steps;
    return x > kDeckNearX + margin && x < kDeckFarX - margin && y > kDeckLeft + margin && y < kDeckRight - margin;
}

void AddDeck(std::vector<SceneVertex>& scene)
{
    AddBox(scene, {kDeckNearX, kDeckLeft, kDeckUnderside}, {kDeckFarX, kDeckRight, kDeckTop}, kDeckColour);
    AddQuad(scene, {kDeckNearX, kDeckLeft, kDeckUnderside}, {kDeckNearX, kDeckRight, kDeckUnderside},
            {kDeckFarX, kDeckRight, kDeckUnderside}, {kDeckFarX, kDeckLeft, kDeckUnderside}, kUndersideColour);
}

double ShareOfTheUndersideShown(const WaterView& view, const Image& mask, const Image& reflected, size_t& considered)
{
    constexpr float kMargin = 1.0f;
    size_t shown = 0;
    considered = 0;
    for (UINT y = 0; y < mask.h; ++y)
        for (UINT x = 0; x < mask.w; ++x)
        {
            if (!IsMaskPixel(mask, x, y))
                continue;
            const Vec3 ray = PixelRay(view, x + 0.5f, y + 0.5f);
            const float depth = ViewDepthOfPlane(view, ray, kWaterSurfaceZ);
            if (depth <= 0.0f || !ReflectsTheUnderside(view, ray, depth, kMargin))
                continue;
            ++considered;
            shown += NearColour(reflected.At(x, y), kUndersideColour, 16) ? 1 : 0;
        }
    return considered ? static_cast<double>(shown) / static_cast<double>(considered) : 0.0;
}

void CheckTheWaterShowsTheUndersideOfADeck(Harness& h, const Config& base, const std::wstring& outDir)
{
    const Vec3 targets[] = {{48, 0, 0}, {40, 6, 0}, {34, -4, 0}};
    const wchar_t* const names[] = {L"water-mirror-ahead", L"water-mirror-right", L"water-mirror-down"};
    for (int i = 0; i < 3; ++i)
    {
        const WaterView view = MakeClientDepthView({22, 0, 6}, targets[i]);
        BasinClient client(h, view);
        std::vector<SceneVertex> scene = BuildBasinScene();
        AddDeck(scene);
        client.UseScene(scene);
        Config cfg = WaterConfig(base);
        cfg.waterDebugView = 4;
        cfg.density = 0.0f;
        vf_test_set_config(&cfg);
        WaterFrame marked;
        marked.calls = WaterCalls::None;
        marked.opaqueMask = true;
        const Image mask = client.Render(marked).image;
        const WaterFrameResult screenOnly = client.Render(WaterFrame());
        WaterFrame mirroring;
        mirroring.mirrored = true;
        const WaterFrameResult mirrored = client.Render(mirroring);
        cfg.waterMirror = 0.0f;
        vf_test_set_config(&cfg);
        const WaterFrameResult off = client.Render(mirroring);
        SaveImage(outDir, names[i], mirrored.image);
        size_t considered = 0;
        const double before = ShareOfTheUndersideShown(view, mask, screenOnly.image, considered);
        const double after = ShareOfTheUndersideShown(view, mask, mirrored.image, considered);
        std::printf("     deck %d: %zu water pixels face its underside; %.1f%% show it from the screen, %.1f%% "
                    "mirrored\n",
                    i, considered, 100.0 * before, 100.0 * after);
        Check(mirrored.mirrored && !screenOnly.mirrored && considered > 1000 && before < 0.01 &&
                  after >= kLeastRightPixels,
              "the mirrored water shows the underside of a deck, which the screen never shows");
        Check(mirrored.mirrorKeptState, "the client's targets, viewport, scissor and clip planes come back after the "
                                        "mirrored picture");
        Check(!off.mirrored && SameImage(off.image, screenOnly.image), "WaterMirror=0 keeps the screen's reflections");
    }
}

void CheckModelsJoinTheMirror(Harness& h, const Config& base, const std::wstring& outDir)
{
    const WaterView view = MakeClientDepthView({22, 0, 6}, {48, 0, 0});
    BasinClient client(h, view);
    std::vector<SceneVertex> scene = BuildBasinScene();
    client.UseScene(scene);
    std::vector<SceneVertex> post;
    AddBox(post, {44, -3, -1}, {46, 3, 5}, kDeckColour);
    client.UseMirroredModels(post);
    Config cfg = WaterConfig(base);
    cfg.waterDebugView = 4;
    cfg.density = 0.0f;
    vf_test_set_config(&cfg);
    client.Render(WaterFrame());
    WaterFrame mirroring;
    mirroring.mirrored = true;
    const WaterFrameResult mirrored = client.Render(mirroring);
    SaveImage(outDir, L"water-mirror-model", mirrored.image);
    size_t considered = 0;
    size_t shown = 0;
    for (UINT y = 0; y < mirrored.image.h; ++y)
        for (UINT x = 0; x < mirrored.image.w; ++x)
        {
            const Vec3 ray = PixelRay(view, x + 0.5f, y + 0.5f);
            const float depth = ViewDepthOfPlane(view, ray, kWaterSurfaceZ);
            const float worldX = view.eye.x - kGameLikeWorldOffset.x + ray.x * depth;
            const float worldY = view.eye.y - kGameLikeWorldOffset.y + ray.y * depth;
            const float rise = kWaterSurfaceZ - ray.z / ray.x * (44.0f - worldX);
            const float across = worldY + ray.y / ray.x * (44.0f - worldX);
            if (depth <= 0.0f || worldX < 30.0f || worldX > 43.5f || rise < 0.3f || rise > 4.5f ||
                std::fabs(across) > 2.5f)
                continue;
            ++considered;
            shown += NearColour(mirrored.image.At(x, y), kDeckColour, 16) ? 1 : 0;
        }
    const double share = considered ? static_cast<double>(shown) / static_cast<double>(considered) : 0.0;
    std::printf("     %.1f%% of %zu water pixels show a post drawn into the mirror after the ground\n", 100.0 * share,
                considered);
    Check(mirrored.mirrored && mirrored.mirrorKeptState && considered > 500 && share > 0.97,
          "models drawn into the mirror in a second step, through the client's view, are reflected");
}

void CheckHiddenWaterDrawsNoMirror(Harness& h, const Config& base)
{
    const WaterView view = MakeClientDepthView({22, 0, 6}, {48, 0, 0});
    BasinClient client(h, view);
    std::vector<SceneVertex> open = BuildBasinScene();
    std::vector<SceneVertex> walled = open;
    AddBox(walled, {22.3f, -30, -30}, {23.5f, 30, 40}, kDeckColour);
    const Config cfg = WaterConfig(base);
    vf_test_set_config(&cfg);
    WaterFrame frame;
    frame.mirrored = true;
    frame.otherPass = false;
    const auto framesUntil = [&](const std::vector<SceneVertex>& scene, bool mirrored) {
        client.UseScene(scene);
        int frames = 0;
        while (frames < 200 && client.Render(frame).mirrored != mirrored)
            ++frames;
        return frames;
    };
    client.UseScene(open);
    client.Render(WaterFrame());
    const bool atFirst = client.Render(frame).mirrored;
    const float openShare = vf_test_water_share();
    const int untilRest = framesUntil(walled, false);
    const float walledShare = vf_test_water_share();
    const int untilBack = framesUntil(open, true);
    for (int frames = 0; frames < 2 * kFramesToFadeTheMirror; ++frames)
        client.Render(frame);
    std::printf("     water covers %.1f%% of the open view and %.3f%% behind a wall, where the mirror rests after %d "
                "frames; it is back %d after the wall is gone\n",
                100.0f * openShare, 100.0f * walledShare, untilRest, untilBack);
    Check(atFirst && untilRest >= kSmallWaterFramesBeforeTheMirrorRests + kFramesToFadeTheMirror - 2 &&
              untilRest <= kSmallWaterFramesBeforeTheMirrorRests + kFramesToFadeTheMirror + 6 && untilBack <= 6,
          "water hidden behind a wall costs no mirror, and the mirror is back as soon as it shows");
}

void CheckTheReflectionFollowsTheCamera(Harness& h, const Config& base, const std::wstring& outDir)
{
    constexpr int kSteps = 12;
    constexpr float kTilt = 0.15f;
    double shares[kSteps] = {};
    for (int step = 0; step < kSteps; ++step)
    {
        const WaterView view = MakeClientDepthView({22, 0, 6}, {44, 0, kTilt * static_cast<float>(step)});
        BasinClient client(h, view);
        std::vector<SceneVertex> scene = BuildBasinScene();
        AddDeck(scene);
        client.UseScene(scene);
        Config cfg = WaterConfig(base);
        cfg.waterDebugView = 4;
        cfg.density = 0.0f;
        vf_test_set_config(&cfg);
        WaterFrame marked;
        marked.calls = WaterCalls::None;
        marked.opaqueMask = true;
        const Image mask = client.Render(marked).image;
        client.Render(WaterFrame());
        WaterFrame mirroring;
        mirroring.mirrored = true;
        const WaterFrameResult mirrored = client.Render(mirroring);
        size_t considered = 0;
        shares[step] = ShareOfTheUndersideShown(view, mask, mirrored.image, considered);
        if (step == 0)
            SaveImage(outDir, L"water-mirror-tilt", mirrored.image);
    }
    const auto [least, most] = std::minmax_element(std::begin(shares), std::end(shares));
    std::printf("     while the camera tilts, %.1f%% to %.1f%% of the deck's reflection stand\n", 100.0 * *least,
                100.0 * *most);
    Check(*least >= kLeastRightPixels, "the reflection stays whole at every tilt of the camera");
}

void CheckMirrorMath()
{
    CheckThePlaneOfTheNearestWaterIsMirrored();
    CheckASeaInOnePieceHasAHeight();
    CheckWaterInABuildingHasItsHeight();
    CheckTheMirroredCameraSeesTheReflection();
    CheckShadowsAndSunStayInTheWorld();
    CheckModelsAreMirroredThroughTheClientsView();
    CheckOnlyWhatTheWaterShowsIsDrawnMirrored();
    CheckNothingTheWaterShowsIsLeftOut();
    CheckTheFogLimitsTheMirror();
    CheckTheCameraLeavesOutWhatOnlyTheWaterShows();
    CheckMirroredListKeepsGroupsWhole();
    CheckTheMirrorLeavesTheGroundsTextureSize();
    CheckEveryPartIsMeasuredOnItsOwn();
    CheckTheMirrorRestsWhenTheWaterIsHidden();
    CheckBuildingsAtTheWaterAreFound();
    CheckGroundOffTheScreenReachesTheClientsList();
    CheckWhatLeavesTheScreenStaysInTheWater();
}

void CheckMirroredWater(Harness& h, const std::wstring& outDir, const std::string& waterDataPath)
{
    Check(vf_test_load_water_data(waterDataPath.c_str()) != 0, "the converted water data loads for the water mirror");
    Config base;
    vf_test_get_config(&base);
    vf_test_set_water_seconds(12.5);
    CheckTheWaterShowsTheUndersideOfADeck(h, base, outDir);
    CheckModelsJoinTheMirror(h, base, outDir);
    CheckHiddenWaterDrawsNoMirror(h, base);
    CheckTheReflectionFollowsTheCamera(h, base, outDir);
    vf_test_set_config(&base);
    vf_test_set_water_seconds(kRealTime);
}
}
