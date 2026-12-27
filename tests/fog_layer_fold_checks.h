#pragma once

#include "fog_layer_fold.h"

namespace fog_layer_fold_checks
{
constexpr uint32_t kSelectedLayer = 0x8;
constexpr uint32_t kSelectedLayerWithRelativeHeights = kSelectedLayer | 0x2;
constexpr float kGround = 0.0f;
constexpr float kFoldDistances[] = {50.0f, 100.0f, 200.0f, 400.0f, 700.0f, 1000.0f, 1500.0f, 3000.0f};
constexpr float kMaxTransmittanceError = 0.05f;

AuthoredLayer LayerOf(float start, float density, float strength, float upperDensity, float red)
{
    AuthoredLayer layer = {};
    layer.flags = kSelectedLayerWithRelativeHeights;
    layer.relativeHeights = 1.0f;
    layer.start = start;
    layer.density = density;
    layer.strength = strength;
    layer.exponent = 1.0f;
    layer.upperDensity = upperDensity;
    layer.emissive[0] = red;
    layer.intensity = 1.0f;
    return layer;
}

float LevelTransmittance(const AuthoredLayer& layer, float distance)
{
    return std::exp(-LevelRayOpticalDepth(layer, distance));
}

float SeparateTransmittance(const LayerShare* shares, int count, float distance)
{
    float opticalDepth = 0.0f;
    for (int i = 0; i < count; ++i)
        opticalDepth += LevelRayOpticalDepth(*shares[i].layer, distance) * shares[i].weight;
    return std::exp(-opticalDepth);
}

void CheckFoldedLayersHideWhatTheSeparateOnesHide()
{
    const AuthoredLayer farWall = LayerOf(3000.0f, 2.0f, 0.0f, 0.4f, 1.0f);
    const AuthoredLayer stormWall = LayerOf(0.0f, 2.0f, 0.0f, 1.0f, 0.0f);
    const AuthoredLayer thinHaze = LayerOf(100.0f, 0.02f, 1.0f, 0.1f, 1.0f);
    const AuthoredLayer groundFog = LayerOf(0.0f, 0.1f, 25.0f, 1.0f, 0.5f);
    const std::pair<const AuthoredLayer*, const AuthoredLayer*> pairs[] = {
        {&farWall, &stormWall}, {&thinHaze, &farWall}, {&groundFog, &farWall}, {&groundFog, &thinHaze}};
    float worst = 0.0f;
    for (const auto& [first, second] : pairs)
        for (float weight : {0.1f, 0.3f, 0.5f, 0.7f, 0.9f})
        {
            const LayerShare shares[] = {{first, weight}, {second, 1.0f - weight}};
            const AuthoredLayer folded = FoldLayers(shares, 2, kGround);
            for (float distance : kFoldDistances)
                worst = std::max(worst, std::fabs(LevelTransmittance(folded, distance) -
                                                  SeparateTransmittance(shares, 2, distance)));
        }
    std::printf("     fog of two lights folded into one layer: transmittance off by at most %.3f\n", worst);
    Check(worst < kMaxTransmittanceError,
          "between two lights the folded fog layer hides the view as the lights' own layers together do, also where "
          "one begins at the camera and the other thousands of yards away");
}

void CheckFarLayersKeepTheirDensity()
{
    const AuthoredLayer first = LayerOf(3000.0f, 2.0f, 0.0f, 0.4f, 1.0f);
    const AuthoredLayer second = LayerOf(3000.0f, 1.0f, 0.0f, 0.4f, 0.0f);
    const LayerShare shares[] = {{&first, 0.48f}, {&second, 0.52f}};
    const AuthoredLayer folded = FoldLayers(shares, 2, kGround);
    std::printf("     two far walls from 3000 yd on: density %.3f, strength %.3f\n", folded.density,
                folded.strength);
    Check(std::fabs(folded.density - 1.48f) < 0.01f && std::fabs(folded.strength) < 0.05f,
          "layers that all start beyond the measured distances keep their own density");
}

void CheckOneLightKeepsItsLayer()
{
    AuthoredLayer layer = LayerOf(200.0f, 0.3f, 4.0f, 2.0f, 0.7f);
    layer.relativeHeights = 0.0f;
    layer.upperHeight = 120.0f;
    layer.lowerDensity = 1.0f;
    layer.lowerHeight = 20.0f;
    const float cameraZ = 300.0f;
    const LayerShare share = {&layer, 1.0f};
    const AuthoredLayer folded = FoldLayers(&share, 1, cameraZ);
    Check(Near(folded.start, layer.start) && Near(folded.density, layer.density) &&
              Near(folded.strength, layer.strength) && Near(folded.relativeHeights, 1.0f) &&
              Near(folded.upperHeight, layer.upperHeight - cameraZ) &&
              Near(folded.lowerHeight, layer.lowerHeight - cameraZ),
          "a light alone keeps its layer, its heights told from the camera");
}

void CheckNoiseNeedsMostOfTheWeight()
{
    Check(NoiseStrengthAtWeight(0.3f) == 0.0f && NoiseStrengthAtWeight(0.5f) == 0.0f &&
              Near(NoiseStrengthAtWeight(0.75f), 0.5f) && Near(NoiseStrengthAtWeight(1.0f), 1.0f),
          "drifting patches show once their layer holds over half the weight, and fully at all of it, as Forever's");
}

void CheckLayerHeightsBlendAcrossLights()
{
    constexpr float kGroundFogTop = 50.0f;
    constexpr float kTerrainHeight = 329.0f;
    AuthoredLayer overTerrain = LayerOf(0.0f, 1.0f, 0.0f, 1.0f, 1.0f);
    overTerrain.upperHeight = kGroundFogTop;
    overTerrain.shadowed = 1.0f;
    AuthoredLayer overSea = overTerrain;
    overSea.flags = kSelectedLayer;
    overSea.relativeHeights = 0.0f;
    overSea.shadowed = 0.0f;
    const auto blended = [&](float weight)
    {
        const LayerShare shares[] = {{&overTerrain, weight}, {&overSea, 1.0f - weight}};
        return FoldLayers(shares, 2, kTerrainHeight);
    };
    const AuthoredLayer a = blended(0.51f);
    const AuthoredLayer b = blended(0.49f);
    std::printf("     ground fog top over a camera at %.0f yd as two lights trade dominance: %.1f -> %.1f yd, "
                "shadowed %.2f -> %.2f\n",
                kTerrainHeight, a.upperHeight, b.upperHeight, a.shadowed, b.shadowed);
    Check(std::fabs(a.upperHeight - b.upperHeight) < 0.05f * kTerrainHeight &&
              std::fabs(a.shadowed - b.shadowed) < 0.05f,
          "a fog layer folded from a light with heights over the terrain and a light with heights over sea level "
          "moves its heights smoothly as the lights' weights cross, instead of jumping by the terrain height when "
          "the other light becomes the larger one");
}

float LevelTransmittance(const AuthoredFog& fog, float distance)
{
    float opticalDepth = 0.0f;
    for (int i = 0; i < fog.layerCount; ++i)
        opticalDepth += LevelRayOpticalDepth(fog.layers[i], distance);
    return std::exp(-opticalDepth);
}

struct Walk
{
    const char* name;
    int map;
    Vec3 from;
    Vec3 to;
};

void CheckFogChangesGraduallyOnAWalk(const FogData& data)
{
    const Walk walks[] = {
        {"Silithus to Un'Goro Crater", kKalimdor, {-6034.0f, 830.0f, -30.0f}, {-6034.0f, 30.0f, -30.0f}},
        {"Algaz Station", kEasternKingdoms, {-4900.0f, -2700.0f, 329.0f}, {-4700.0f, -2500.0f, 329.0f}},
        {"Elwynn's western border", kEasternKingdoms, {-9847.0f, 400.0f, 50.0f}, {-9847.0f, 1000.0f, 50.0f}}};
    constexpr float kMostPerYard = 0.03f;
    for (const Walk& walk : walks)
    {
        const Vec3 way = Sub(walk.to, walk.from);
        const int yards = static_cast<int>(std::sqrt(Dot(way, way)));
        float worst = 0.0f;
        float previous[std::size(kFoldDistances)] = {};
        for (int yard = 0; yard <= yards; ++yard)
        {
            const float share = static_cast<float>(yard) / yards;
            const Vec3 at = Add(walk.from, {way.x * share, way.y * share, way.z * share});
            AuthoredFog fog = {};
            data.Resolve(walk.map, &at.x, kNoon, kClearWeather, fog);
            for (size_t i = 0; i < std::size(kFoldDistances); ++i)
            {
                const float transmittance = LevelTransmittance(fog, kFoldDistances[i]);
                if (yard > 0)
                    worst = std::max(worst, std::fabs(transmittance - previous[i]));
                previous[i] = transmittance;
            }
        }
        std::printf("     %s: fog changes by at most %.3f per yard\n", walk.name, worst);
        Check(worst < kMostPerYard, "the fog changes gradually on the way from one light to the next");
    }
}

void CheckTheNearestLightCoversTheOthers(const FogData& data)
{
    constexpr uint32_t kSmallerLight = 314;
    constexpr uint32_t kLargerLight = 249;
    const float nearSmallerLight[3] = {-6803.6f, 602.0f, -30.0f};
    const float nearLargerLight[3] = {-6940.0f, 735.0f, -10.0f};
    AuthoredFog smaller = {};
    AuthoredFog larger = {};
    const bool resolved = data.Resolve(kKalimdor, nearSmallerLight, kNoon, kClearWeather, smaller) &&
                          data.Resolve(kKalimdor, nearLargerLight, kNoon, kClearWeather, larger);
    std::printf("     Silithus, where lights 314 and 249 both hold their full weight: 314 %.2f and 249 %.2f nearer "
                "the first, %.2f and %.2f nearer the second\n",
                WeightOf(smaller, kSmallerLight), WeightOf(smaller, kLargerLight), WeightOf(larger, kSmallerLight),
                WeightOf(larger, kLargerLight));
    Check(resolved && WeightOf(smaller, kSmallerLight) > 0.9f && WeightOf(larger, kLargerLight) > 0.9f,
          "where several lights reach the camera the nearest covers the farther ones, as in the client");
}

void CheckStormsBringTheirOwnFog(const FogData& data)
{
    const Landmark places[] = {{"Dun Morogh", kEasternKingdoms, {-5289.0f, 21.0f, 241.0f}},
                               {"Hillsbrad", kEasternKingdoms, {267.0f, -3872.0f, 5.0f}},
                               {"Theramore", kKalimdor, {-3840.0f, -4526.0f, 10.0f}}};
    for (const Landmark& place : places)
    {
        AuthoredFog clear = {};
        AuthoredFog storm = {};
        data.Resolve(place.map, place.position, kNoon, kClearWeather, clear);
        data.Resolve(place.map, place.position, kNoon, Storm(1.0f), storm);
        const float clearAt400 = LevelTransmittance(clear, 400.0f);
        const float stormAt400 = LevelTransmittance(storm, 400.0f);
        std::printf("     %s at noon: %.2f of the view at 400 yd in clear weather, %.2f in a storm\n", place.name,
                    clearAt400, stormAt400);
        Check(clearAt400 > 0.5f && stormAt400 < 0.1f, "a storm brings its own, thicker fog");
    }
}

void CheckFogLayerFold(const FogData& data)
{
    CheckOneLightKeepsItsLayer();
    CheckFoldedLayersHideWhatTheSeparateOnesHide();
    CheckFarLayersKeepTheirDensity();
    CheckNoiseNeedsMostOfTheWeight();
    CheckLayerHeightsBlendAcrossLights();
    CheckFogChangesGraduallyOnAWalk(data);
    CheckTheNearestLightCoversTheOthers(data);
    CheckStormsBringTheirOwnFog(data);
}
}
