#pragma once

#include "engine.h"

#include <d3d9.h>

struct WorldDepthMapping
{
    float atInfinity;
    float perInverseViewDepth;
    float deepest;
};

WorldDepthMapping MapWorldDepth(const float* proj, const D3DVIEWPORT9& vp);
bool BuildWorldConstants(const FrameInputs& in, const D3DSURFACE_DESC& depthDesc, float farthestViewDepth,
                         float (&common)[9][4]);
