#pragma once

#include "water_contacts.h"

#include <cstdint>

constexpr float kLeastRainWithRings = 0.2f;
constexpr float kRainDropRadius = 0.3f;
constexpr float kRainDropsPerSquareYardStep = 0.002f;

class WaterRain
{
public:
    uint32_t TakeDrops(float strength, const float centre[2], float extent, WaterRippleDisturbance* out,
                       uint32_t capacity);

private:
    uint32_t Next(uint32_t below);

    uint32_t m_seed = 0x2545F491u;
    float m_owed = 0.0f;
};

float RainRingStrength(float rainIntensity, float setting);
