#include "vf_common.hlsli"

sampler2D sDepth : register(s0);
sampler2D sScene : register(s1);
sampler2D sRemembered : register(s2);
float4 cFollowed : register(c9);
row_major float4x4 cWorldToView : register(c16);
float4 cSurroundings : register(c79);

static const float kTurn = 6.2831853;
static const float kLeastAhead = 0.05;
static const float kScreenMargin = 3;
static const float kNearestRemembered = 14;
static const float kFullyRemembered = 35;
static const float kFollowedReach = 4;
static const float kFollowedHeight = 7;
static const float kLowGroundPerYard = 0.12;
static const float kGroundRises = 1.5;
static const float kLeastCertainty = 0.004;
static const float kBlurPixels = 1.5;

float3 RememberedDirection(float2 uv)
{
    float rise = uv.y * uv.y;
    float2 heading;
    sincos(uv.x * kTurn, heading.y, heading.x);
    return float3(heading * sqrt(saturate(1 - rise * rise)), rise);
}

float KnownAt(float2 pixel, float3 direction, float viewPerYard)
{
    float depth = SampleDepth(sDepth, pixel);
    [branch] if (BeyondFarClip(depth))
        return 1;
    float distance = ViewZAtDepth(depth) / viewPerYard;
    float3 seen = direction * distance;
    float3 fromFollowed = seen - cFollowed.xyz;
    [flatten] if (length(fromFollowed.xy) < kFollowedReach && abs(fromFollowed.z) < kFollowedHeight)
        return 0;
    float low = kLowGroundPerYard * distance;
    return smoothstep(kNearestRemembered, kFullyRemembered, distance) *
           smoothstep(low, low * kGroundRises, seen.z + cFollowed.w);
}

float4 KnownScene(float2 pixel, float3 direction, float viewPerYard)
{
    float4 sum = 0;
    for (int i = 0; i < 4; ++i)
    {
        float2 tap = floor(pixel + float2(i < 2 ? -1 : 1, i % 2 ? -1 : 1) * kBlurPixels) + 0.5;
        float known = KnownAt(tap, direction, viewPerYard);
        sum += float4(tex2Dlod(sScene, float4(tap * DepthTexelSize(), 0, 0)).rgb * known, known);
    }
    return float4(sum.rgb / max(sum.a, kLeastCertainty), sum.a / 4);
}

float4 main(float2 pixelIndex : VPOS) : COLOR0
{
    float2 uv = (pixelIndex + 0.5) * cSurroundings.zw;
    float4 remembered = tex2Dlod(sRemembered, float4(uv, 0, 0)) * cSurroundings.x;
    float3 direction = RememberedDirection(uv);
    float3 view = mul(direction, (float3x3)cWorldToView);
    [branch] if (view.z < kLeastAhead)
        return remembered;
    float2 pixel = NdcToPixel(view.xy / view.z * ViewToNdcScale() + ViewToNdcOffset());
    float2 inside = min(pixel - ViewportOrigin(), ViewportOrigin() + ViewportSize() - pixel);
    [branch] if (min(inside.x, inside.y) < kScreenMargin)
        return remembered;
    float4 seen = KnownScene(pixel, direction, view.z);
    [branch] if (seen.a <= 0)
        return remembered;
    float learned = seen.a * max(cSurroundings.y, 1 - remembered.a);
    float kept = remembered.a * (1 - cSurroundings.y * seen.a);
    float3 before = remembered.rgb / max(remembered.a, kLeastCertainty);
    float3 colour = (before * kept + seen.rgb * learned) / max(kept + learned, kLeastCertainty);
    float certainty = max(remembered.a, seen.a);
    return float4(colour * certainty, certainty);
}
