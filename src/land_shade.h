#pragma once

#include "config.h"
#include "engine.h"
#include "far_shadow.h"

struct LandShadeLook
{
    const FarShadow* hills = nullptr;
    float hillShade = 0.0f;
    float cloudShade = 0.0f;
    float toLight[3] = {};
    double seconds = 0.0;
};

class LandShade
{
public:
    LandShadeLook LookFor(const FrameInputs& in, const Config& cfg, const float* toLight, float rain, double seconds,
                          uintptr_t land, FarShadow::HeightQuery height);

private:
    FarShadow m_hills;
};
