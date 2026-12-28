#include "vf_common.hlsli"
#include "vw_packed_depth.hlsli"

sampler2D sDepth : register(s0);

float4 main(float2 copyTexel : VPOS) : COLOR0
{
    float2 pixel = ViewportOrigin() + copyTexel + 0.5;
    float viewZ = LinearDepth(SampleDepth(sDepth, pixel));
#if PACKED_DEPTH
    return PackedDepth(viewZ / MaxFogDistance());
#else
    return viewZ;
#endif
}
