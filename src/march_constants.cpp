#include "march_constants.h"

#include "noise_volume.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kCameraClearanceMaxStart = 50.0f;
constexpr float kMinCurveRange = 1.0e-3f;

float LampLayerStart(const FogLayer& layer)
{
    return layer.start < kCameraClearanceMaxStart ? 0.0f : layer.start;
}

float ShadowDensityScale(const FogLayer& layer, float lightAboveHorizon)
{
    return 1.0f + (layer.shadowDensity - 1.0f) * layer.shadowed * (1.0f - lightAboveHorizon);
}
}

MarchConstants MarchConstantsFor(const FogLayer* layers, float lightAboveHorizon, float curveRange,
                                 float farthestFogVolume, const LocalLightMarch& lights)
{
    MarchConstants constants = {};
    float end = farthestFogVolume;
    for (int i = 0; i < kFogLayers; ++i)
    {
        const FogLayer& layer = layers[i];
        const bool drawn = layer.density > 0.0f;
        constants.lampLayerStarts[i] = LampLayerStart(layer);
        constants.layerLimits[i] = drawn ? layer.endDistance : 0.0f;
        constants.layerLightDensities[i] = layer.density * lights.gain * ShadowDensityScale(layer, lightAboveHorizon);
        constants.layerSkyFalloffs[i] = layer.skyFalloff;
        end = std::max(end, constants.layerLimits[i]);
    }
    const float g = lights.phaseG;
    constants.lightPhaseAndReach[0] = 1.0f - g;
    constants.lightPhaseAndReach[1] = 1.0f + g * g;
    constants.lightPhaseAndReach[2] = 2.0f * g;
    constants.lightPhaseAndReach[3] = lights.reachLimit > 0.0f ? lights.reachLimit : kNoLightReachLimit;
    constants.curveRangeAndEnd[0] = 1.0f / std::max(curveRange, kMinCurveRange);
    constants.curveRangeAndEnd[1] = end;
    return constants;
}

void DensityVariationRegister(float amount, float scale, float windX, float windY, float out[4])
{
    const float texcoordsPerYard = scale / static_cast<float>(kDensityNoiseSize);
    const float centre = 0.5f / static_cast<float>(kDensityNoiseSize);
    out[0] = std::clamp(amount, 0.0f, 1.0f);
    out[1] = texcoordsPerYard;
    out[2] = centre - windX * texcoordsPerYard;
    out[3] = centre - windY * texcoordsPerYard;
}
