#include "vf_common.hlsli"
#include "vf_world_shadow.hlsli"

sampler2D sDepth : register(s0);
sampler2D sFarShadow : register(s1);
sampler2D sCloudCover : register(s2);
float4 cFarShadow : register(c9);
float4 cToLight : register(c10);
float4 cShade : register(c11);
float4 cCloudPlace : register(c12);
float4 cCloudScale : register(c13);

static const float kFarVertices = 128;
static const float kInverseStep = 0.03;
static const float kClearOfTheLand = 4;
static const float kSoftEdge = 6;
static const float kSoftEdgePerYard = 0.04;
static const float2 kNearestHill = float2(60, 160);
static const float2 kCloudEdge = float2(0.56, 0.74);
static const float kWideClouds = 0.65;
static const float kLeftInTheClientsShadow = 0.7;
static const float kNoShade = 0.003;

float2 FarVertex(float2 vertex)
{
    return tex2Dlod(sFarShadow, float4((vertex.yx + 0.5) / kFarVertices, 0, 0)).rg;
}

float2 FarRow(float2 vertex, float3 weights)
{
    return FarVertex(vertex - float2(0, 1)) * weights.x + FarVertex(vertex) * weights.y +
           FarVertex(vertex + float2(0, 1)) * weights.z;
}

float3 SplineWeights(float from)
{
    return float3(0.5 * (0.5 - from) * (0.5 - from), 0.75 - from * from, 0.5 * (0.5 + from) * (0.5 + from));
}

float HillShade(float3 fromCamera)
{
    float2 place = cFarShadow.xy - fromCamera.xy * kInverseStep;
    float2 vertex = floor(place + 0.5);
    [branch] if (any(vertex < 1) || any(vertex > kFarVertices - 2))
        return 0;
    float3 rows = SplineWeights(place.x - vertex.x);
    float3 columns = SplineWeights(place.y - vertex.y);
    float2 hill = FarRow(vertex - float2(1, 0), columns) * rows.x + FarRow(vertex, columns) * rows.y +
                  FarRow(vertex + float2(1, 0), columns) * rows.z;
    float under = hill.x - (fromCamera.z + cShade.z) - kClearOfTheLand;
    return smoothstep(0, kSoftEdge + kSoftEdgePerYard * hill.y, under) *
           smoothstep(kNearestHill.x, kNearestHill.y, hill.y);
}

float CloudShade(float3 fromCamera)
{
    float2 along = fromCamera.xy - fromCamera.z * cToLight.xy / cToLight.z;
    float wide = tex2Dlod(sCloudCover, float4(cCloudPlace.xy + along * cCloudScale.x, 0, 0)).r;
    float narrow = tex2Dlod(sCloudCover, float4(cCloudPlace.zw + along * cCloudScale.y, 0, 0)).g;
    return smoothstep(kCloudEdge.x, kCloudEdge.y, lerp(narrow, wide, kWideClouds));
}

float4 main(float2 vpos : VPOS) : COLOR
{
    float2 pixel = vpos + 0.5;
    float depth = SampleDepth(sDepth, pixel);
    clip(BeyondFarClip(depth) ? -1 : 1);
    float3 fromCamera = ViewToWorldDirection(ViewRayAtUnitDepth(pixel) * ViewZAtDepth(depth));
    float left = 1;
    [branch] if (cShade.x > 0)
        left = 1 - cShade.x * HillShade(fromCamera);
    [branch] if (cShade.y > 0)
        left = min(left, 1 - cShade.y * CloudShade(fromCamera));
    clip(1 - left - kNoShade);
    float already = 1;
    [branch] if (WorldShadowsDrawn())
        already = lerp(kLeftInTheClientsShadow, 1, WorldLitAt(fromCamera));
    return float4((min(left, already) / already).xxx, 1);
}
