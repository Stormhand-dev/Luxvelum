#pragma once

#include "fog_data.h"

struct LayerShare
{
    const AuthoredLayer* layer;
    float weight;
};

constexpr float kNoiseWeightGate = 0.5f;
constexpr float kFoldedCurveRange = 5000.0f;

float NoiseStrengthAtWeight(float weight);
AuthoredLayer FoldLayers(const LayerShare* shares, int count, float cameraZ);
float LevelRayOpticalDepth(const AuthoredLayer& layer, float distance);
