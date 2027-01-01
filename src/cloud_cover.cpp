#include "cloud_cover.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace
{
constexpr int kWidestCells = 4;
constexpr int kOctaves = 5;
constexpr float kOctaveGain = 0.52f;
constexpr float kLayerScale[kCloudLayers] = {1.0f, 1.7f};
constexpr double kLayerWind[kCloudLayers][2] = {{7.0, 2.5}, {10.0, -1.5}};
constexpr float kSunrise[2] = {0.25f, 0.31f};
constexpr float kSunset[2] = {0.77f, 0.83f};

float Smooth(float from, float to, float value)
{
    const float share = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return share * share * (3.0f - 2.0f * share);
}

std::vector<float> RepeatingNoise(unsigned seed)
{
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> value(0.0f, 1.0f);
    std::vector<float> sum(kCloudCoverTexels * kCloudCoverTexels);
    float weight = 1.0f;
    for (int octave = 0; octave < kOctaves; ++octave, weight *= kOctaveGain)
    {
        const int cells = kWidestCells << octave;
        std::vector<float> lattice(cells * cells);
        std::generate(lattice.begin(), lattice.end(), [&] { return value(random); });
        for (int y = 0; y < kCloudCoverTexels; ++y)
            for (int x = 0; x < kCloudCoverTexels; ++x)
            {
                const float u = (x + 0.5f) * cells / kCloudCoverTexels;
                const float v = (y + 0.5f) * cells / kCloudCoverTexels;
                const int cellX = static_cast<int>(u);
                const int cellY = static_cast<int>(v);
                const float shareX = Smooth(0.0f, 1.0f, u - cellX);
                const float shareY = Smooth(0.0f, 1.0f, v - cellY);
                const auto at = [&](int i, int j) { return lattice[(j % cells) * cells + i % cells]; };
                const float top = at(cellX, cellY) + (at(cellX + 1, cellY) - at(cellX, cellY)) * shareX;
                const float bottom = at(cellX, cellY + 1) + (at(cellX + 1, cellY + 1) - at(cellX, cellY + 1)) * shareX;
                sum[y * kCloudCoverTexels + x] += weight * (top + (bottom - top) * shareY);
            }
    }
    return sum;
}

std::vector<uint32_t> Ranked(const std::vector<float>& values)
{
    std::vector<uint32_t> order(values.size());
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return values[a] < values[b]; });
    std::vector<uint32_t> ranks(values.size());
    for (uint32_t i = 0; i < order.size(); ++i)
        ranks[order[i]] = i * 256u / static_cast<uint32_t>(order.size());
    return ranks;
}
}

std::vector<uint32_t> MakeCloudCover()
{
    const std::vector<uint32_t> wide = Ranked(RepeatingNoise(335u));
    const std::vector<uint32_t> narrow = Ranked(RepeatingNoise(12340u));
    std::vector<uint32_t> texels(wide.size());
    for (size_t i = 0; i < texels.size(); ++i)
        texels[i] = 0xFF000000u | wide[i] << 16 | narrow[i] << 8;
    return texels;
}

CloudDrift DriftOfTheClouds(const float* camera, const float* toLight, double seconds)
{
    CloudDrift drift = {};
    for (int layer = 0; layer < kCloudLayers; ++layer)
    {
        drift.perYard[layer] = kLayerScale[layer] / kCloudCoverYards;
        for (int axis = 0; axis < 2; ++axis)
        {
            const double slope = toLight[2] > 0.0f ? toLight[axis] / static_cast<double>(toLight[2]) : 0.0;
            const double along = camera[axis] - camera[2] * slope - kLayerWind[layer][axis] * seconds;
            const double place = along * drift.perYard[layer];
            drift.place[layer][axis] = static_cast<float>(place - std::floor(place));
        }
    }
    return drift;
}

float SunThroughTheDay(float dayFraction)
{
    return Smooth(kSunrise[0], kSunrise[1], dayFraction) * (1.0f - Smooth(kSunset[0], kSunset[1], dayFraction));
}
