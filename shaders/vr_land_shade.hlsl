#include "vf_common.hlsli"
#include "vf_world_shadow.hlsli"

sampler2D sDepth : register(s0);
sampler2D sFarShadow : register(s1);
sampler2D sCloudCover : register(s2);
float4 cFarShadow : register(c9);
float4 cToLight : register(c10);
float4 cAmbient : register(c11);
float4 cDirect : register(c12);
float4 cCloudPlace : register(c13);
float4 cCloudScale : register(c14);

static const float kFarVertices = 128;
static const float kInverseStep = 0.03;
static const float kClearOfTheLand = 4;
static const float kSoftEdge = 6;
static const float kSoftEdgePerYard = 0.04;
static const float2 kNearestHill = float2(60, 160);
static const float2 kCloudEdge = float2(0.46, 0.68);
static const float kWideClouds = 0.65;
static const float kLeastFacing = 0.25;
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
    float under = hill.x - (fromCamera.z + cAmbient.w) - kClearOfTheLand;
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

float3 ViewPositionAt(float2 pixel)
{
    return ViewRayAtUnitDepth(pixel) * ViewZAtDepth(SampleDepth(sDepth, pixel));
}

float3 NearerSide(float3 centre, float3 before, float3 after)
{
    float3 forward = after - centre;
    float3 back = centre - before;
    return dot(forward, forward) < dot(back, back) ? forward : back;
}

float FacingTheLight(float2 pixel, float3 centre)
{
    float3 across = NearerSide(centre, ViewPositionAt(pixel - float2(1, 0)), ViewPositionAt(pixel + float2(1, 0)));
    float3 down = NearerSide(centre, ViewPositionAt(pixel - float2(0, 1)), ViewPositionAt(pixel + float2(0, 1)));
    float3 normal = normalize(cross(across, down) + float3(0, 0, 1e-9));
    normal = dot(normal, centre) > 0 ? -normal : normal;
    return lerp(kLeastFacing, 1, saturate(dot(ViewToWorldDirection(normal), cToLight.xyz)));
}

float4 main(float2 vpos : VPOS) : COLOR
{
    float2 pixel = vpos + 0.5;
    float depth = SampleDepth(sDepth, pixel);
    clip(BeyondFarClip(depth) ? -1 : 1);
    float3 view = ViewRayAtUnitDepth(pixel) * ViewZAtDepth(depth);
    float3 fromCamera = ViewToWorldDirection(view);
    float left = 1;
    [branch] if (cFarShadow.z > 0)
        left -= cFarShadow.z * HillShade(fromCamera);
    [branch] if (cDirect.w > 0)
        left *= 1 - cDirect.w * CloudShade(fromCamera);
    clip(1 - left - kNoShade);
    float reached = 1;
    [branch] if (WorldShadowsDrawn())
        reached = WorldLitAt(fromCamera);
    float3 direct = cDirect.rgb * FacingTheLight(pixel, view) * reached;
    return float4((cAmbient.rgb + direct * left) / max(cAmbient.rgb + direct, 1e-3), 1);
}
