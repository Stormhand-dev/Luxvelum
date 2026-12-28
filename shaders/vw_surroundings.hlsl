#define SSR_STEPS 1
#include "vf_common.hlsli"
#include "vw_constants.hlsli"
#include "vw_surface.hlsli"
#include "vw_reflection.hlsli"

float4 cSurroundings : register(c79);

static const float kTurn = 6.2831853;
static const float kLeastAhead = 0.05;
static const float kScreenMargin = 0.01;
static const float kNearestRemembered = 25;
static const float kFullyRemembered = 60;
static const float kRememberedBlur = 1.5;

float Kept()
{
    return cSurroundings.x;
}

float LearnedShare()
{
    return cSurroundings.y;
}

float3 RememberedDirection(float2 uv)
{
    float rise = uv.y * uv.y;
    float2 heading;
    sincos(uv.x * kTurn, heading.y, heading.x);
    return float3(heading * sqrt(saturate(1 - rise * rise)), rise);
}

float3 FoggedFromTheCamera(float3 colour, float3 direction, float distance)
{
    [branch] if (!ReflectionFogActive())
        return colour;
    ReflectedPath path;
    path.from = 0;
    path.to = distance;
    path.startHeight = CameraPositionWorld().z;
    path.heightPerYard = direction.z;
    path.skyRise = 0;
    path.cosToLight = dot(direction, ToLight());
    [flatten] if (distance >= kSkyHitDepthFraction * MaxFogDistance())
    {
        path.to = ReflectionFogSkyEnd();
        path.skyRise = max(direction.z, 0);
    }
    float4 fog = ReflectedPathFog(path);
    return colour * fog.a + fog.rgb;
}

float4 main(float2 pixelIndex : VPOS) : COLOR0
{
    float2 uv = (pixelIndex + 0.5) * cSurroundings.zw;
    float4 remembered = tex2Dlod(sWaterDepth, float4(uv, 0, 0)) * Kept();
    float3 direction = RememberedDirection(uv);
    float3 viewDirection = WorldToViewDirection(direction);
    [branch] if (viewDirection.z < kLeastAhead)
        return remembered;
    float2 sceneUv = CopyUv(ViewDirectionToPixel(viewDirection));
    float2 inside = min(sceneUv, 1 - sceneUv);
    [branch] if (min(inside.x, inside.y) < kScreenMargin)
        return remembered;
    float distance = CopiedViewDepth(sSceneDepth, sceneUv) / viewDirection.z;
    float known = smoothstep(kNearestRemembered, kFullyRemembered, distance);
    [branch] if (known <= 0)
        return remembered;
    float3 seen = LinearToGamma(FoggedFromTheCamera(GammaToLinear(SceneColourAt(sceneUv, kRememberedBlur).rgb),
                                                    direction, distance));
    float share = known * saturate(LearnedShare() + 1 - remembered.a);
    float certainty = max(remembered.a, known);
    float3 before = remembered.rgb / max(remembered.a, kLeastCertainty);
    return float4(lerp(before, seen, share) * certainty, certainty);
}
