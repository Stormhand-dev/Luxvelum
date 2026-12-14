#include "vf_common.hlsli"
#include "vw_constants.hlsli"
#include "vw_surface.hlsli"
#include "vw_optics.hlsli"
#include "vw_reflection.hlsli"

static const float kWaterIndexOfRefraction = 1.333;
static const float kAirFresnelAtNormal = 0.0204;
static const float kDeepColumn = 1000;
static const float kMinSurfaceRise = 0.02;
static const float kSurfaceDepthTolerance = 0.98;
static const float kRefractionShift = 0.04;
static const float kUnderSurfaceWaviness = 0.4;
static const float kMaxSunPhase = 6;
static const float kKeptAboveSurface = 3;
static const float kMinSunRise = 0.05;
static const float kTracedReflectance = 0.1;

float UnderwaterLight()
{
    return cGlintShadow.z;
}

float DepthBelowSurface()
{
    return cGlintShadow.w;
}

float UnderwaterSun()
{
    return cRippleFade.w;
}

float3 SunInWater()
{
    float3 L = ToLight();
    float2 across = L.xy / kWaterIndexOfRefraction;
    return float3(across, sqrt(saturate(1 - dot(across, across))));
}

float3 SunThroughDepth(float3 sunInWater)
{
    return exp(-AbsorptionPerYard() * DepthBelowSurface() / max(sunInWater.z, kMinSunRise));
}

float3 MediumColour(float3 V)
{
    return lerp(TroughScatteringColour(), CrestScatteringColour(), saturate(V.z * 0.5 + 0.5));
}

float SunPhase(float3 V, float3 sunInWater)
{
    float g = ScatteringAnisotropy();
    float cosTheta = dot(V, sunInWater);
    return min((1 - g * g) / pow(max(1 + g * g - 2 * g * cosTheta, kMinPhaseDenominator), 1.5), kMaxSunPhase);
}

float3 MediumLight(float3 V)
{
    float3 sunInWater = SunInWater();
    float3 sun = SunVisibility() * SunTransmission() * SunColour() * SunThroughDepth(sunInWater);
    float3 direct = SunPhase(V, sunInWater) * sun * UnderwaterSun();
    return (IsotropicLight() + direct) * UnderwaterLight();
}

float3 MediumRadiance(float3 V)
{
    return MediumColour(V) * MediumLight(V);
}

float3 ThroughWater(float3 behind, float3 V, float distance)
{
    float3 transmittance = exp(-AbsorptionPerYard() * distance);
    return behind * transmittance + (1 - transmittance) * MediumRadiance(V);
}

WaterPixel SurfaceAbove(float2 pixel, float3 worldRay, float surfaceViewZ)
{
    WaterPixel w;
    w.uv = CopyUv(pixel);
    w.waterZ = surfaceViewZ;
    w.sceneZ = surfaceViewZ;
    w.position = CameraPositionWorld() + worldRay * surfaceViewZ;
    w.toCamera = normalize(-worldRay);
    w.cameraDistance = surfaceViewZ * length(worldRay);
    w.columnDepth = kDeepColumn;
    float3 rayStepX = ViewToWorldDirection(ViewRayAtUnitDepth(pixel + float2(1, 0))) - worldRay;
    float3 rayStepY = ViewToWorldDirection(ViewRayAtUnitDepth(pixel + float2(0, 1))) - worldRay;
    w.footprintX = PlaneFootprint(worldRay, rayStepX, surfaceViewZ);
    w.footprintY = PlaneFootprint(worldRay, rayStepY, surfaceViewZ);
    return w;
}

float ReflectanceFromBelow(float cosIncident)
{
    float sinTransmittedSquared = kWaterIndexOfRefraction * kWaterIndexOfRefraction * (1 - cosIncident * cosIncident);
    if (sinTransmittedSquared >= 1)
        return 1;
    float cosTransmitted = sqrt(1 - sinTransmittedSquared);
    return kAirFresnelAtNormal + (1 - kAirFresnelAtNormal) * pow(1 - cosTransmitted, 5);
}

float3 SkyThroughSurface(float3 V, float3 N)
{
    float3 T = refract(V, -N, kWaterIndexOfRefraction);
    return SkyColour(saturate(T.z));
}

float3 SceneAt(float2 uv)
{
    float viewZ = CopiedViewDepth(sSceneDepth, uv);
    float3 copied = tex2Dlod(sSceneColour, float4(uv, 0, 0)).rgb;
    return GammaToLinear(WithoutStockFog(copied, viewZ));
}

float3 MirroredDepths(WaterPixel w, float2 pixel, float3 Vr)
{
    float2 hitUv;
    float4 traced = TraceScreenReflection(w, pixel, Vr, hitUv);
    float3 medium = MediumRadiance(Vr);
    [branch] if (traced.a <= 0)
        return medium;
    float hitZ = CopiedViewDepth(sSceneDepth, hitUv);
    float path = max(hitZ - w.waterZ, 0) * w.cameraDistance / w.waterZ;
    return lerp(medium, ThroughWater(SceneAt(hitUv), Vr, path), traced.a);
}

float3 SurfaceFromBelow(float2 pixel, float3 worldRay, float3 V, float surfaceViewZ)
{
    WaterPixel w = SurfaceAbove(pixel, worldRay, surfaceViewZ);
    WaveState waves = SampleWaves(w, float2(0, 0));
    float3 N = normalize(float3(-waves.moments.xy * kUnderSurfaceWaviness, 1));
    float reflectance = ReflectanceFromBelow(saturate(dot(V, N)));
    float3 Vr = reflect(V, -N);
    float3 reflected;
    [branch] if (reflectance > kTracedReflectance)
        reflected = MirroredDepths(w, pixel, Vr);
    else
        reflected = MediumRadiance(Vr);
    float2 aboveUv = w.uv + N.xy * kRefractionShift;
    float aboveZ = CopiedViewDepth(sSceneDepth, aboveUv);
    float3 above = aboveZ < kSkyHitDepthFraction * MaxFogDistance() ? SceneAt(aboveUv) : SkyThroughSurface(V, N);
    return lerp(above, reflected, reflectance);
}

float4 main(float2 pixelIndex : VPOS) : COLOR0
{
    float2 pixel = pixelIndex + 0.5;
    float2 uv = CopyUv(pixel);
    float viewZ = CopiedViewDepth(sSceneDepth, uv);
    float3 worldRay = ViewToWorldDirection(ViewRayAtUnitDepth(pixel));
    float3 V = normalize(worldRay);
    float rayLength = length(worldRay);
    float surfaceViewZ = DepthBelowSurface() / max(worldRay.z, kMinSurfaceRise);
    bool throughSurface = DepthBelowSurface() > 0 && V.z > kMinSurfaceRise &&
                          viewZ >= surfaceViewZ * kSurfaceDepthTolerance;
    bool nearSurface = throughSurface && (viewZ - surfaceViewZ) * rayLength < kKeptAboveSurface;
    float3 colour;
    if (nearSurface)
        colour = ThroughWater(SceneAt(uv), V, surfaceViewZ * rayLength);
    else if (throughSurface)
        colour = ThroughWater(SurfaceFromBelow(pixel, worldRay, V, surfaceViewZ), V, surfaceViewZ * rayLength);
    else
        colour = ThroughWater(SceneAt(uv), V, viewZ * rayLength);
    return float4(LinearToGamma(colour), 1);
}
