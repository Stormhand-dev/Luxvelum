#pragma once

#include "fog_model.h"

constexpr uint32_t kMarchConstantRegister = 81;
constexpr uint32_t kDensityVariationRegister = 78;
constexpr float kNoLightReachLimit = 1.0e30f;

struct LocalLightMarch
{
    float reachLimit = 0.0f;
    float phaseG = 0.0f;
    float gain = 0.0f;
};

struct MarchConstants
{
    float lampLayerStarts[kFogLayers];
    float layerLimits[kFogLayers];
    float layerLightDensities[kFogLayers];
    float layerSkyFalloffs[kFogLayers];
    float lightPhaseAndReach[4];
    float curveRangeAndEnd[4];
};

constexpr uint32_t kMarchConstantRegisters = sizeof(MarchConstants) / sizeof(float[4]);

MarchConstants MarchConstantsFor(const FogLayer* layers, float lightAboveHorizon, float curveRange,
                                 float farthestFogVolume, const LocalLightMarch& lights);
void DensityVariationRegister(float amount, float scale, float windX, float windY, float out[4]);
