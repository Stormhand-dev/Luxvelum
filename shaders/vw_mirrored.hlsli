#include "vw_packed_depth.hlsli"

static const int kMirrorNarrowings = 4;
static const float kFullMirrorReach = 1;
static const float kMirrorReach = 2;
static const float kLeastMirroredViewZ = 0.01;
static const float kNearestFarSight = 150;
static const float kFullFarSight = 300;

struct MirroredSight
{
    float share;
    float distance;
    float3 colour;
};

float MirrorPlane()
{
    return cMirror.x;
}

float MirrorShare(float height)
{
    return cMirror.y * (1 - smoothstep(kFullMirrorReach, kMirrorReach, abs(height - MirrorPlane())));
}

float2 MirrorTexel(float2 uv, float margin)
{
    return clamp(uv * cMirror.zw, margin, cMirror.zw - margin);
}

float4 MirrorColour(float2 uv, float level)
{
    float2 texel = MirrorTexel(uv, 0.5 * exp2(ceil(level)));
    return tex2Dlod(sSceneColour, float4((texel + float2(0, cMirrorAtlas.x)) * cMirrorAtlas.zw, 0, level));
}

float MirroredViewZ(float2 uv)
{
    float2 texel = floor(MirrorTexel(uv, 0.5)) + 0.5 + float2(cMirror.z, cMirrorAtlas.x);
    return UnpackedDepth(tex2Dlod(sSceneColour, float4(texel * cMirrorAtlas.zw, 0, 0)).rgb) * MaxFogDistance();
}

float3 AcrossTheMirror(float3 position)
{
    return float3(position.xy, 2 * MirrorPlane() - position.z);
}

float2 MirroredUv(float3 position)
{
    float3 view = WorldToViewDirection(AcrossTheMirror(position) - CameraPositionWorld());
    return CopyUv(ViewDirectionToPixel(float3(view.xy, max(view.z, kLeastMirroredViewZ))));
}

float3 MirroredPoint(float2 uv, float viewZ)
{
    float2 pixel = ViewportOrigin() + uv * ViewportSize();
    return AcrossTheMirror(CameraPositionWorld() + ViewToWorldDirection(ViewRayAtUnitDepth(pixel)) * viewZ);
}

MirroredSight SeeInTheMirror(WaterPixel w, float3 R, float spread)
{
    MirroredSight sight = (MirroredSight)0;
    float2 uv = w.uv;
    float viewZ = MirroredViewZ(uv);
    float3 reached = MirroredPoint(uv, viewZ);
    [loop] for (int narrowing = 0; narrowing < kMirrorNarrowings; ++narrowing)
    {
        uv = saturate(MirroredUv(w.position + R * distance(reached, w.position)));
        viewZ = MirroredViewZ(uv);
        reached = MirroredPoint(uv, viewZ);
    }
    float4 colour = MirrorColour(uv, max(ReflectionBlurLevel(w, spread, viewZ) - 1, 0));
    sight.share = colour.a;
    sight.distance = distance(reached, w.position);
    [branch] if (colour.a <= 0)
        return sight;
    sight.colour = GammaToLinear(colour.rgb / colour.a);
    [branch] if (ReflectionFogActive())
    {
        ReflectedPath path;
        path.from = w.cameraDistance;
        path.to = w.cameraDistance + sight.distance;
        path.startHeight = w.position.z;
        path.heightPerYard = (reached.z - w.position.z) / max(sight.distance, kMinPathLength);
        path.skyRise = 0;
        path.cosToLight = dot(R, ToLight());
        float4 fog = ReflectedPathFog(path);
        sight.colour = sight.colour * fog.a + fog.rgb;
    }
    return sight;
}

float FarSightOnScreen(float3 R, out float2 farUv)
{
    float3 viewDirection = WorldToViewDirection(R);
    farUv = 0;
    [branch] if (viewDirection.z < kMinReflectionViewZ)
        return 0;
    farUv = CopyUv(ViewDirectionToPixel(viewDirection));
    float sceneZ = CopiedViewDepth(sSceneDepth, saturate(farUv));
    return smoothstep(kMinReflectionViewZ, kAwayFromCameraFadeEnd, viewDirection.z) * ScreenEdgeFade(farUv) *
           smoothstep(kNearestFarSight, kFullFarSight, sceneZ);
}
