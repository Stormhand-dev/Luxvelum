#pragma once

namespace fog_volume_checks
{
constexpr float kNoTilt[4] = {0.0f, 0.0f, 0.0f, 1.0f};

FogVolume PlainVolume()
{
    FogVolume volume = {};
    volume.mapId = 0;
    volume.id = 7;
    std::memcpy(volume.rotation, kNoTilt, sizeof(kNoTilt));
    const float size[3] = {200.0f, 120.0f, 100.0f};
    const float colour[3] = {0.5f, 0.6f, 0.7f};
    std::memcpy(volume.size, size, sizeof(size));
    std::memcpy(volume.colour, colour, sizeof(colour));
    volume.density = 0.05f;
    volume.edgeFade = 0.5f;
    volume.edgeExponent = 1.0f;
    volume.heightHigh = 1.0f;
    volume.heightExponent = 1.0f;
    volume.farDistance = 1000.0f;
    volume.farFade = 300.0f;
    volume.noisePivot = 0.5f;
    volume.noiseContrast = 10.0f;
    return volume;
}

FogVolumeScene SceneAt(float x, float y, float z)
{
    return {0, {x, y, z}, {0.2f, 0.3f, 0.4f}, true};
}

struct GridCell
{
    float rgb[3];
    float density;
};

GridCell CellAt(const FogVolumeGrid& grid, int gridIndex, const float* world, float* cellCentre)
{
    const FogGridPlace& place = grid.places[gridIndex];
    int cell[3];
    for (int k = 0; k < 3; ++k)
    {
        cell[k] = static_cast<int>(std::floor((world[k] - place.origin[k]) / place.cellYards));
        cellCentre[k] = place.origin[k] + (cell[k] + 0.5f) * place.cellYards;
    }
    const size_t slice = static_cast<size_t>(gridIndex * kFogGridLevels + cell[2]);
    const uint16_t* texel =
        &grid.texels[((slice * kFogGridSide + cell[1]) * kFogGridSide + cell[0]) * kFogGridChannels];
    return {{FloatFromHalf(texel[0]), FloatFromHalf(texel[1]), FloatFromHalf(texel[2])}, FloatFromHalf(texel[3])};
}

double TotalFog(const FogVolumeGrid& grid, int gridIndex)
{
    const size_t values = grid.texels.size() / kFogGridCount;
    double sum = 0.0;
    for (size_t i = 3; i < values; i += kFogGridChannels)
        sum += FloatFromHalf(grid.texels[gridIndex * values + i]);
    const double side = grid.places[gridIndex].cellYards;
    return sum * side * side * side;
}

void CheckShippedVolumes(const std::string& path)
{
    FogVolumeData data;
    const bool loaded = data.Load(path);
    int onMaps[3] = {};
    bool lochModanMist = false;
    for (const FogVolume& volume : data.Volumes())
    {
        onMaps[0] += volume.mapId == 0;
        onMaps[1] += volume.mapId == 1;
        onMaps[2] += volume.mapId == 30;
        const float loch[3] = {-5200.0f, -3500.0f, 310.0f};
        lochModanMist = lochModanMist || (volume.mapId == 0 && DistanceToFogVolume(volume, loch) <= 0.0f);
    }
    Check(loaded && onMaps[0] == 194 && onMaps[1] == 94 && onMaps[2] == 7 && lochModanMist,
          "the shipped fogvolumes.bin holds the fog banks of the old world and Alterac Valley, the mist over the Loch "
          "among them");
}

void CheckMalformedFilesAreRefused()
{
    struct
    {
        char magic[4] = {'V', 'F', 'V', '1'};
        uint32_t version = 1;
        uint32_t size = 16 + sizeof(FogVolume);
        uint32_t count = 1;
        FogVolume volume = PlainVolume();
    } file;
    static_assert(sizeof(file) == 16 + sizeof(FogVolume), "a fog volume file with one volume");
    const auto loads = [&file](size_t size) {
        FogVolumeData data;
        const bool loaded = data.LoadFromMemory(reinterpret_cast<const uint8_t*>(&file), size);
        return loaded && data.Volumes().size() == 1;
    };
    const bool whole = loads(sizeof(file));
    const bool cut = loads(sizeof(file) - 1);
    file.version = 2;
    const bool otherVersion = loads(sizeof(file));
    file.version = 1;
    file.volume.size[1] = 0.0f;
    const bool flat = loads(sizeof(file));
    Check(whole && !cut && !otherVersion && !flat,
          "a fog volume file loads whole, and one cut short, of another version or with a volume without a size is "
          "refused");
}

void CheckDensityInsideTheEllipsoid()
{
    const FogVolume volume = PlainVolume();
    const float afar[3] = {0.0f, -500.0f, 0.0f};
    const auto at = [&](float x, float y, float z) {
        const float position[3] = {x, y, z};
        return FogVolumeDensity(volume, position, afar);
    };
    FogVolume turned = volume;
    turned.rotation[2] = std::sqrt(0.5f);
    turned.rotation[3] = std::sqrt(0.5f);
    const float alongY[3] = {0.0f, 80.0f, 0.0f};
    FogVolume clearNearby = volume;
    clearNearby.nearDistance = 100.0f;
    clearNearby.nearFade = 50.0f;
    const float camera[3] = {0.0f, 0.0f, 0.0f};
    const float close[3] = {20.0f, 0.0f, 0.0f};
    Check(Near(at(0.0f, 0.0f, 0.0f), 0.05f * 0.5f) && at(99.0f, 0.0f, 0.0f) > 0.0f && at(101.0f, 0.0f, 0.0f) == 0.0f &&
              at(0.0f, 61.0f, 0.0f) == 0.0f && at(95.0f, 0.0f, 0.0f) < at(60.0f, 0.0f, 0.0f) &&
              at(0.0f, 0.0f, -20.0f) > at(0.0f, 0.0f, 20.0f),
          "a fog bank fills its ellipsoid, thins toward its edge and upward, and ends there");
    Check(at(0.0f, 80.0f, 0.0f) == 0.0f && FogVolumeDensity(turned, alongY, afar) > 0.0f,
          "a turned fog bank reaches along its own long side");
    Check(FogVolumeDensity(clearNearby, close, camera) == 0.0f && FogVolumeDensity(clearNearby, close, afar) > 0.0f,
          "a fog bank that keeps clear of the camera is empty there and full from afar");
}

void CheckGridsHoldTheVolumes()
{
    const std::vector<FogVolume> volumes = {PlainVolume()};
    FogVolumeBaker baker;
    const FogVolumeScene scene = SceneAt(0.0f, -150.0f, 0.0f);
    baker.Advance(volumes, scene, 0.0);
    const FogVolumeGrid* grid = baker.Grid();
    if (!grid)
    {
        Check(false, "a fog bank in reach is baked at once");
        return;
    }
    const float inside[3] = {30.0f, 10.0f, -12.0f};
    float centre[3];
    const GridCell cell = CellAt(*grid, 0, inside, centre);
    const float expected = FogVolumeDensity(volumes[0], centre, scene.camera);
    const double fineFog = TotalFog(*grid, 0);
    const double coarseFog = TotalFog(*grid, kFogGridCount - 1);
    std::printf("     fog bank: cell density %.5f of %.5f, whole fog %.0f in the fine and %.0f in the coarse grid\n",
                cell.density, expected, fineFog, coarseFog);
    Check(std::fabs(cell.density - expected) < 0.002f * expected &&
              std::fabs(cell.rgb[1] - expected * std::pow(0.6f, 2.2f)) < 0.004f * expected &&
              std::fabs(fineFog - coarseFog) < 0.05 * fineFog,
          "the fine grid holds a fog bank's density and light at each cell, and the coarse one the same amount of fog");

    FogVolume pale = volumes[0];
    pale.sceneColourShare = 1.0f;
    FogVolumeBaker paleBaker;
    paleBaker.Advance({pale}, scene, 0.0);
    const GridCell paleCell = CellAt(*paleBaker.Grid(), 0, inside, centre);
    Check(std::fabs(paleCell.rgb[2] - paleCell.density * scene.fogColour[2]) < 0.004f * paleCell.density,
          "a fog bank in the scene's colour takes the client's fog colour");

    const FogVolumeRange range = RangeSeenFrom(*grid, scene.camera);
    Check(Near(range.nearest, 90.0f) && range.farthest > 230.0f && range.farthest < 250.0f,
          "the march looks for fog banks only between the nearest and the farthest");
}

void CheckGridsFollowTheCamera()
{
    const std::vector<FogVolume> volumes = {PlainVolume()};
    FogVolumeBaker baker;
    baker.Advance(volumes, SceneAt(0.0f, -150.0f, 0.0f), 0.0);
    const uint32_t first = baker.Revision();
    const FogGridPlace before = baker.Grid()->places[0];
    const float inside[3] = {30.0f, 10.0f, -12.0f};
    float centreBefore[3];
    float centreAfter[3];
    const GridCell cellBefore = CellAt(*baker.Grid(), 0, inside, centreBefore);

    baker.Advance(volumes, SceneAt(0.0f, -148.0f, 0.0f), 0.0);
    const bool restsWhileStill = baker.Revision() == first;
    const FogVolumeScene moved = SceneAt(60.0f, -100.0f, 0.0f);
    int frames = 0;
    bool keptTheOldGrid = true;
    while (baker.Revision() == first && frames < 2 * kFogGridSlices)
    {
        keptTheOldGrid = keptTheOldGrid && baker.Grid()->places[0].origin[0] == before.origin[0];
        baker.Advance(volumes, moved, 0.0);
        ++frames;
    }
    const FogGridPlace after = baker.Grid()->places[0];
    const GridCell cellAfter = CellAt(*baker.Grid(), 0, inside, centreAfter);
    const float cells = (after.origin[0] - before.origin[0]) / before.cellYards;
    Check(restsWhileStill && keptTheOldGrid && frames == kFogGridSlices,
          "the grids rest while the camera does, and are baked anew one slice a frame behind the ones in use");
    Check(cells > 0.0f && cells == std::floor(cells) && centreBefore[0] == centreAfter[0] &&
              std::fabs(cellAfter.density - cellBefore.density) < 0.002f * cellBefore.density,
          "the grids move by whole cells, so a fog bank keeps its values where it stands");

    baker.Advance(volumes, SceneAt(9000.0f, 0.0f, 0.0f), 0.0);
    int until = 0;
    while (baker.Grid() && until < 2 * kFogGridSlices)
    {
        baker.Advance(volumes, SceneAt(9000.0f, 0.0f, 0.0f), 0.0);
        ++until;
    }
    FogVolumeScene elsewhere = SceneAt(0.0f, -150.0f, 0.0f);
    FogVolumeBaker otherMap;
    otherMap.Advance(volumes, elsewhere, 0.0);
    elsewhere.mapId = 571;
    otherMap.Advance(volumes, elsewhere, 0.0);
    Check(!baker.Grid() && !otherMap.Grid(), "far from every fog bank, or on another map, nothing is drawn");
}

void CheckNoiseOfTheNearestVolume()
{
    FogVolume smoke = PlainVolume();
    smoke.noisy = 1.0f;
    smoke.noiseVelocity[2] = 4.0f;
    smoke.noiseTileYards[0] = 100.0f;
    smoke.noiseTileYards[1] = 65.0f;
    FogVolume mist = smoke;
    mist.id = 8;
    mist.centre[0] = 600.0f;
    mist.noisePivot = 0.6f;
    const std::vector<FogVolume> volumes = {smoke, mist};
    FogVolumeNoiseScroll scroll;
    constexpr double kFrame = 0.1;
    for (int i = 0; i < 30; ++i)
        scroll.Advance(volumes, SceneAt(0.0f, 0.0f, 0.0f), kFrame);
    const FogVolumeNoise bySmoke = scroll.Noise();
    float octave[4];
    scroll.OctaveRegister(0, octave);
    float lowest = 1.0f;
    for (int i = 0; i < 30; ++i)
    {
        scroll.Advance(volumes, SceneAt(600.0f, 0.0f, 0.0f), kFrame);
        lowest = std::min(lowest, scroll.Noise().share);
    }
    const FogVolumeNoise byMist = scroll.Noise();
    Check(Near(bySmoke.share, 1.0f) && Near(bySmoke.pivot, 0.5f) && lowest < 0.11f && Near(byMist.share, 1.0f) &&
              Near(byMist.pivot, 0.6f) && byMist.mean < bySmoke.mean && Near(octave[3], 0.01f) && octave[2] > 5.0f &&
              octave[2] < 13.0f,
          "the noise drifts upward with the nearest fog bank's smoke, and fades out before another bank's takes over");

    const float shape = FogVolumeNoiseShape(10.0f);
    Check(FogVolumeNoiseCurve(0.2f, 0.5f, shape) < 0.05f && FogVolumeNoiseCurve(0.8f, 0.5f, shape) > 0.95f &&
              Near(FogVolumeNoiseCurve(0.5f, 0.5f, shape), 0.5f) &&
              FogVolumeNoiseCurve(0.5f, 1.0f, shape) < FogVolumeNoiseCurve(0.5f, 0.5f, shape),
          "the noise curve sharpens the noise about its pivot");
}

void CheckVolumesFollowTheLight()
{
    const D3DVIEWPORT9 vp = {0, 0, 640, 360, 0.0f, 1.0f};
    const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    FrameInputs in = MakeInputs(identity, identity, {0, 0, 0}, {100, 0, 0}, vp);
    Config cfg;
    in.ambientColor = 0xFF7C90AE;
    in.directColor = 0xFFA27A52;
    const FogParams day = BuildFogParams(in, cfg, nullptr);
    in.ambientColor = 0xFF442E5A;
    in.directColor = 0xFF524470;
    const FogParams night = BuildFogParams(in, cfg, nullptr);
    Config off = cfg;
    off.fogVolumes = 0.0f;
    Config derived = cfg;
    derived.dataMode = 0;
    FrameInputs submerged = in;
    submerged.inLiquid = true;
    FrameInputs indoors = in;
    indoors.localLights.cameraInterior = true;
    indoors.localLights.interiorBlend = 1.0f;
    std::printf("     fog banks' light: day %.2f, dusk %.2f\n", day.volumeLight, night.volumeLight);
    Check(day.volumeLight > 0.9f && night.volumeLight < 0.4f && night.volumeLight > 0.05f,
          "the fog banks darken with the light of the evening instead of glowing in their day colour");
    Check(Near(day.volumeDensity, cfg.density) && BuildFogParams(in, off, nullptr).volumeDensity == 0.0f &&
              BuildFogParams(in, derived, nullptr).volumeDensity == 0.0f &&
              BuildFogParams(submerged, cfg, nullptr).volumeDensity == 0.0f &&
              Near(BuildFogParams(indoors, cfg, nullptr).volumeDensity, cfg.interiorDensity * cfg.density),
          "FogVolumes=0, the derived fog and the water leave the fog banks out, and indoors they thin as the fog does");
}

void CheckFogVolumes(const std::string& fogDataPath)
{
    CheckShippedVolumes(fogDataPath.substr(0, fogDataPath.find_last_of("\\/") + 1) + "fogvolumes.bin");
    CheckMalformedFilesAreRefused();
    CheckDensityInsideTheEllipsoid();
    CheckGridsHoldTheVolumes();
    CheckGridsFollowTheCamera();
    CheckNoiseOfTheNearestVolume();
    CheckVolumesFollowTheLight();
}
}
