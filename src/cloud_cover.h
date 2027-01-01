#pragma once

#include <cstdint>
#include <vector>

constexpr int kCloudCoverTexels = 256;
constexpr int kCloudLayers = 2;
constexpr float kCloudCoverYards = 1400.0f;

struct CloudDrift
{
    float place[kCloudLayers][2];
    float perYard[kCloudLayers];
};

std::vector<uint32_t> MakeCloudCover();
CloudDrift DriftOfTheClouds(const float* camera, const float* toLight, double seconds);
float SunThroughTheDay(float dayFraction);
