#include "vf_common.hlsli"
#include "vr_shelter.hlsli"

sampler2D sDepth : register(s0);
float4 cFlash : register(c10);
float4 cToBolt : register(c11);

static const float kGroundFacingAway = 0.3;
static const float kUnderARoof = 0.12;
static const float kCloudGlow = 0.35;
static const float kCloudGlowSharpness = 6;

float4 main(float2 vpos : VPOS) : COLOR
{
    float2 pixel = vpos + 0.5;
    float depth = SampleDepth(sDepth, pixel);
    float3 ray = ViewRayAtUnitDepth(pixel);
    float light;
    [branch] if (BeyondFarClip(depth))
    {
        float3 direction = normalize(ViewToWorldDirection(ray));
        float towards = saturate(dot(direction, cToBolt.xyz));
        light = kCloudGlow + exp((towards - 1) * kCloudGlowSharpness);
    }
    else
    {
        float3 view = ray * ViewZAtDepth(depth);
        float3 fromCamera = ViewToWorldDirection(view);
        float3 right = ViewRayAtUnitDepth(pixel + float2(1, 0)) *
                       ViewZAtDepth(SampleDepth(sDepth, pixel + float2(1, 0))) - view;
        float3 below = ViewRayAtUnitDepth(pixel + float2(0, 1)) *
                       ViewZAtDepth(SampleDepth(sDepth, pixel + float2(0, 1))) - view;
        float3 normal = normalize(cross(right, below) + float3(0, 0, 1e-9));
        normal = ViewToWorldDirection(dot(normal, view) > 0 ? -normal : normal);
        float open = RainReaches(ShelterAround(fromCamera.xy + normal.xy * 0.45), fromCamera.z + cShelter.z);
        light = lerp(kGroundFacingAway, 1, saturate(dot(normal, cToBolt.xyz))) * lerp(kUnderARoof, 1, open);
    }
    return float4(cFlash.rgb * light * cFlash.w, 0);
}
