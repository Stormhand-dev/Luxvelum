#include "world_constants.h"

#include "fog_model.h"

#include <cstring>

namespace
{
constexpr float kMinViewportDepthExtent = 0.01f;
constexpr float kDeepestWorldDepthInFullRangeViewport = 0.9999995f;
constexpr float kWorldDepthMargin = 2.0e-6f;
}

WorldDepthMapping MapWorldDepth(const float* proj, const D3DVIEWPORT9& vp)
{
    const bool usableRange = vp.MaxZ - vp.MinZ > kMinViewportDepthExtent && vp.MinZ >= 0.0f && vp.MaxZ <= 1.0f;
    const float worldMinZ = usableRange ? vp.MinZ : 0.0f;
    const float worldExtent = usableRange ? vp.MaxZ - vp.MinZ : 1.0f;
    const float worldMaxZ = worldMinZ + worldExtent;
    return {worldMinZ + worldExtent * (1.0f + proj[10]) * 0.5f, worldExtent * proj[14] * 0.5f,
            worldMaxZ >= kDeepestWorldDepthInFullRangeViewport ? kDeepestWorldDepthInFullRangeViewport
                                                               : worldMaxZ + kWorldDepthMargin};
}

bool BuildWorldConstants(const FrameInputs& in, const D3DSURFACE_DESC& depthDesc, float farthestViewDepth,
                         float (&common)[9][4])
{
    float viewToWorld[16];
    if (!Invert4x4(in.cameraRelativeView, viewToWorld))
        return false;
    viewToWorld[12] = in.camPos[0];
    viewToWorld[13] = in.camPos[1];
    viewToWorld[14] = in.camPos[2];
    const D3DVIEWPORT9& vp = in.viewport;
    const float* proj = in.glProjection;
    const WorldDepthMapping depth = MapWorldDepth(proj, vp);
    const float width = static_cast<float>(vp.Width);
    const float height = static_cast<float>(vp.Height);
    const float rows[9][4] = {
        {static_cast<float>(vp.X), static_cast<float>(vp.Y), width, height},
        {1.0f, 0.0f, 1.0f / depthDesc.Width, 1.0f / depthDesc.Height},
        {proj[0], proj[5], proj[8], proj[9]},
        {depth.atInfinity, depth.perInverseViewDepth, farthestViewDepth, depth.deepest},
        {},
        {},
        {},
        {},
        {width, height, 1.0f / width, 1.0f / height},
    };
    std::memcpy(common, rows, sizeof(rows));
    std::memcpy(common[4], viewToWorld, sizeof(viewToWorld));
    return true;
}
