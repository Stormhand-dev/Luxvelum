#pragma once

#include "fog_model.h"

#include <limits>

constexpr float kVeiledTransmittance = 0.05f;

class FogVeil
{
public:
    FogVeil() { Lift(); }

    void Cover(const FogParams& fog, float cameraHeight, float waterHeight);
    void Lift();
    float HidesFrom(float height) const;

private:
    static constexpr int kHeights = 5;
    static constexpr float kNowhere = std::numeric_limits<float>::max();

    float m_hidesFrom[kHeights];
    float m_waterHeight = 0.0f;
};
