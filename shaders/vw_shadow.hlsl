#include "vf_common.hlsli"
#include "vf_world_shadow.hlsli"

float4 cDepthDecode : register(c33);
sampler2D sWaterDepth : register(s0);
sampler2D sSceneDepth : register(s1);

static const float2 kShadowTaps[5] = {float2(0, 0), float2(0.94, 0.34), float2(-0.34, 0.94), float2(-0.94, -0.34),
                                      float2(0.34, -0.94)};
static const float kShadowTapYards = 0.15;
static const float kWaterAboveGround = 0.001;
static const float kShadowTapsPerViewYard = 0.004;

float4 main(float2 pixelIndex : VPOS) : COLOR0
{
    float2 pixel = ViewportOrigin() + pixelIndex + 0.5;
    float4 uv = float4((pixelIndex + 0.5) / ViewportSize(), 0, 0);
    float viewZ = dot(tex2Dlod(sWaterDepth, uv).rgb, cDepthDecode.rgb);
    clip(dot(tex2Dlod(sSceneDepth, uv).rgb, cDepthDecode.rgb) - viewZ - kWaterAboveGround);
    float3 fromCamera = ViewToWorldDirection(ViewRayAtUnitDepth(pixel) * viewZ);
    float reach = kShadowTapYards + viewZ * kShadowTapsPerViewYard;
    float lit = 0;
    [unroll] for (int i = 0; i < 5; ++i)
        lit += WorldLitAt(fromCamera + float3(kShadowTaps[i] * reach, 0)) / 5;
    return lit;
}
