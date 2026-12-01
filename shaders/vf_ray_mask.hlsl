#include "vf_common.hlsli"

float4 cRayMask : register(c9);
float4 cRaySource : register(c10);
float4 cCharacterBox : register(c11);
float4 cCharacterFocus : register(c12);
float4 cCharacterHeights : register(c13);
float4 cSunPixel : register(c14);

sampler2D sDepth : register(s0);
sampler2D sRaySource : register(s1);

static const float3 kLumaWeights = float3(0.299, 0.587, 0.114);
static const float kThresholdRampSlope = 4;
static const int kSourceTexelsPerRayTexel = 2;
static const int kDepthTapsPerSourceTexel = 2;
static const int kDepthTapsPerRayTexel = kSourceTexelsPerRayTexel * kDepthTapsPerSourceTexel;
static const int kStepsTowardTheSun = 24;
static const int kStepsAwayFromTheSun = 24;
static const float kPixelsPerStepAway = 16;

float3 DirectionToSunView()
{
    return cRayMask.xyz;
}

float AngularFalloffExponent()
{
    return cRayMask.w;
}

float LuminanceThreshold()
{
    return cRaySource.y;
}

float2 RayTexelSize()
{
    return cRaySource.zw;
}

float2 SunPixel()
{
    return cSunPixel.xy;
}

struct RayMask
{
    float4 rays : COLOR0;
    float4 openWithoutTheCharacter : COLOR1;
};

bool OnTheCharacter(float2 pixel, float depth)
{
    return !IsSky(depth) && OnTheOwnCharacter(pixel, depth, cCharacterBox, cCharacterFocus, cCharacterHeights);
}

float2 ClampedToTheViewport(float2 pixel)
{
    return clamp(pixel, ViewportOrigin() + 0.5, ViewportLastPixelCentre());
}

float3 RaySourceAt(float2 pixel)
{
    return tex2Dlod(sRaySource, float4((pixel - ViewportOrigin()) / ViewportSize(), 0, 0)).rgb;
}

float3 SkyColourBesideTheCharacter(float2 pixel)
{
    float2 away = pixel - SunPixel();
    away = dot(away, away) > 0.25 ? normalize(away) : float2(0, 1);
    [loop] for (int i = 1; i <= kStepsAwayFromTheSun; i++)
    {
        float2 beside = ClampedToTheViewport(pixel + away * kPixelsPerStepAway * i);
        if (!OnTheCharacter(beside, SampleDepth(sDepth, beside)))
            return RaySourceAt(beside);
    }
    return 0;
}

float SkyPastTheCharacter(float2 pixel, out float3 colour)
{
    [loop] for (int i = 1; i <= kStepsTowardTheSun; i++)
    {
        float2 past = ClampedToTheViewport(pixel + (SunPixel() - pixel) * i / kStepsTowardTheSun);
        float depth = SampleDepth(sDepth, past);
        if (!OnTheCharacter(past, depth))
        {
            colour = RaySourceAt(past);
            return IsSky(depth) ? 1 : 0;
        }
    }
    colour = SkyColourBesideTheCharacter(pixel);
    return 1;
}

float SkyShareSeenPastTheCharacter(float2 firstPixel, float2 pixelsPerDepthTap, out float3 behindTheCharacter)
{
    float share = 0;
    behindTheCharacter = 0;
    [unroll] for (int y = 0; y < kDepthTapsPerSourceTexel; y++)
    {
        [unroll] for (int x = 0; x < kDepthTapsPerSourceTexel; x++)
        {
            float2 pixel = min(firstPixel + float2(x, y) * pixelsPerDepthTap, ViewportLastPixelCentre());
            float depth = SampleDepth(sDepth, pixel);
            [branch] if (OnTheCharacter(pixel, depth))
            {
                float3 behind;
                share += SkyPastTheCharacter(pixel, behind);
                behindTheCharacter += behind;
            }
            else
                share += IsSky(depth) ? 1 : 0;
        }
    }
    float taps = kDepthTapsPerSourceTexel * kDepthTapsPerSourceTexel;
    behindTheCharacter /= taps;
    return share / taps;
}

float3 BrightSky(float3 scene, float skyShare)
{
    float luminance = dot(scene, kLumaWeights);
    return scene * skyShare * saturate((luminance - LuminanceThreshold()) * kThresholdRampSlope);
}

RayMask main(float2 rayTexel : VPOS)
{
    float2 fullPixelsPerRayTexel = ViewportSize() * RayTexelSize();
    float2 pixelsPerDepthTap = fullPixelsPerRayTexel / kDepthTapsPerRayTexel;
    float2 footprintOrigin = ViewportOrigin() + rayTexel * fullPixelsPerRayTexel;
    float2 centre = min(footprintOrigin + 0.5 * fullPixelsPerRayTexel, ViewportLastPixelCentre());
    float3 viewDirection = normalize(ViewRayAtUnitDepth(centre));
    float sunFalloff = pow(saturate(dot(viewDirection, DirectionToSunView())), AngularFalloffExponent());
    float3 brightSky = 0;
    float openSky = 0;
    [unroll] for (int y = 0; y < kSourceTexelsPerRayTexel; y++)
    {
        [unroll] for (int x = 0; x < kSourceTexelsPerRayTexel; x++)
        {
            float2 sourceTexel = float2(x, y);
            float2 sourceUv = (rayTexel + (sourceTexel + 0.5) / kSourceTexelsPerRayTexel) * RayTexelSize();
            float3 scene = tex2Dlod(sRaySource, float4(sourceUv, 0, 0)).rgb;
            float2 firstPixel = footprintOrigin + (sourceTexel * kDepthTapsPerSourceTexel + 0.5) * pixelsPerDepthTap;
            float3 behindTheCharacter;
            float skyShare = SkyShareSeenPastTheCharacter(firstPixel, pixelsPerDepthTap, behindTheCharacter);
            brightSky += BrightSky(scene + behindTheCharacter, skyShare);
            openSky += skyShare;
        }
    }
    float sourceTexels = kSourceTexelsPerRayTexel * kSourceTexelsPerRayTexel;
    RayMask mask;
    mask.rays = float4(brightSky * sunFalloff / sourceTexels, openSky / sourceTexels);
    mask.openWithoutTheCharacter = openSky / sourceTexels;
    return mask;
}
