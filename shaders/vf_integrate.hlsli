#include "vf_common.hlsli"
#include "vf_density_variation.hlsli"
#include "vf_authored_noise.hlsli"
#include "vf_fog_volumes.hlsli"
#include "vf_world_shadow.hlsli"

#ifndef STEPS
#define STEPS 24
#endif

#ifndef LOCAL_LIGHTS
#define LOCAL_LIGHTS 1
#endif

static const int kFogLayers = 4;
static const int kRegistersPerLayer = 6;
static const int kShadowSamplesPerStep = 2;
static const float kGoldenRatioFraction = 0.618034;
static const float kHaloShadowReachPastOccluder = 0.5;
static const bool kMarchesLocalLights = LOCAL_LIGHTS;

float4 cLight : register(c9);
float4 cMarch : register(c11);
float4 cHaloShadow : register(c79);
float4 cHaloEdgePhases : register(c80);
float4 cCurveRangeAndEnd : register(c86);
float4 cLayers[kFogLayers * kRegistersPerLayer] : register(c12);

sampler2D sDepth : register(s0);
sampler2D sScreenHaloShadow : register(s5);

struct FogLayer
{
    float start;
    float density;
    float g;
    float isotropic;
    float3 emissive;
    float strength;
    float3 diffuse;
    float exponent;
    float upperHeight;
    float upperFalloff;
    float lowerHeight;
    float lowerFalloff;
    float3 shadowEmissive;
    float shadowDensity;
    float shadowed;
    float skyFalloff;
    float limit;
    float densityVariation;
    float haloEdgePhase;
};

FogLayer LoadConstantFogLayer(int index)
{
    int first = index * kRegistersPerLayer;
    FogLayer layer;
    layer.start = cLayers[first].x;
    layer.density = cLayers[first].y;
    layer.g = cLayers[first].z;
    layer.isotropic = cLayers[first].w;
    layer.emissive = cLayers[first + 1].rgb;
    layer.strength = cLayers[first + 1].w;
    layer.diffuse = cLayers[first + 2].rgb;
    layer.exponent = cLayers[first + 2].w;
    layer.upperHeight = cLayers[first + 3].x;
    layer.upperFalloff = cLayers[first + 3].y;
    layer.lowerHeight = cLayers[first + 3].z;
    layer.lowerFalloff = cLayers[first + 3].w;
    layer.shadowEmissive = cLayers[first + 4].rgb;
    layer.shadowDensity = cLayers[first + 4].w;
    layer.shadowed = cLayers[first + 5].x;
    layer.skyFalloff = cLayers[first + 5].y;
    layer.limit = cLayers[first + 5].z;
    layer.densityVariation = cLayers[first + 5].w;
    layer.haloEdgePhase = cHaloEdgePhases[index];
    return layer;
}

FogLayer LoadFogLayer(int index)
{
    [branch] if (index == 0)
        return LoadConstantFogLayer(0);
    [branch] if (index == 1)
        return LoadConstantFogLayer(1);
    [branch] if (index == 2)
        return LoadConstantFogLayer(2);
    return LoadConstantFogLayer(3);
}

float3 DirectionToLightView()
{
    return cLight.xyz;
}

float LightAboveHorizon()
{
    return cLight.w;
}

float2 ScreenHaloShadow()
{
    return tex2Dlod(sScreenHaloShadow, float4(0.5, 0.5, 0, 0)).xy;
}

float HaloShadowAt(float sampleDistance, float2 screenShadow)
{
    float traced = sampleDistance < cHaloShadow.y ? cHaloShadow.x : 0;
    float pastOccluder = (sampleDistance - screenShadow.y) / max(kHaloShadowReachPastOccluder * screenShadow.y, 1);
    float onScreen = screenShadow.x * (1 - saturate(pastOccluder));
    return max(traced, onScreen);
}

bool JitterEnabled()
{
    return cMarch.x > 0;
}

float PerDistanceCurveRange()
{
    return cCurveRangeAndEnd.x;
}

float HorizonBlendStart()
{
    return cMarch.z;
}

float FarClip()
{
    return cMarch.w;
}

float FogEnd()
{
    return cCurveRangeAndEnd.y;
}

float PhaseHG(float g, float cosAngle)
{
    float r = (1 - g) / sqrt(max(1 + g * g - 2 * g * cosAngle, 1e-6));
    return r * r * r;
}

float DistanceCurve(FogLayer layer, float sampleDistance)
{
    return 1 + layer.strength * pow(saturate(max(sampleDistance - layer.start, 0) * PerDistanceCurveRange()) + 1e-6,
                                    layer.exponent);
}

float HeightProfile(FogLayer layer, float height)
{
    return saturate(exp((layer.upperHeight - height) * layer.upperFalloff)) *
           saturate(exp((height - layer.lowerHeight) * layer.lowerFalloff));
}

float ShadowOf(FogLayer layer, float sunlight)
{
    return layer.shadowed * (1 - sunlight);
}

float ShadowDensityScale(FogLayer layer, float sunlight)
{
    return lerp(1, layer.shadowDensity, ShadowOf(layer, sunlight));
}

float SkyDensityScale(FogLayer layer, float skyRise)
{
    return exp(-skyRise * layer.skyFalloff);
}

float LayerPhase(FogLayer layer, float cosAngle, float haloShadow)
{
    float forward = PhaseHG(layer.g, cosAngle);
    return lerp(forward - haloShadow * max(forward - layer.haloEdgePhase, 0), 1, layer.isotropic);
}

struct MarchRay
{
    float3 directionWorld;
    float cameraHeight;
    float heightPerYard;
    float2 screenHaloShadow;
};

float DensityVariationAlongRay(MarchRay ray, float distanceAlongRay)
{
    return DensityVariation(CameraPositionWorld() + ray.directionWorld * distanceAlongRay);
}

float WeightedVariation(float variation, float weight)
{
    return kSamplesAuthoredNoise ? lerp(1, variation, weight) : variation;
}

float DensityProfile(FogLayer layer, MarchRay ray, float distanceAlongRay, float variation)
{
    float density = DistanceCurve(layer, distanceAlongRay) *
                    HeightProfile(layer, ray.cameraHeight + ray.heightPerYard * distanceAlongRay);
    return layer.densityVariation > 0 ? density * WeightedVariation(variation, layer.densityVariation) : density;
}

#include "vf_local_lights.hlsli"

void AccumulateLayer(FogLayer layer, int layerIndex, float noiseDensity, float sunlight, float cosToLight,
                     float skyDensityScale, float stepStart, float stepEnd, float jitter, MarchRay ray,
                     inout float3 radiance, inout float opticalDepth)
{
    float layerStart = max(stepStart, layer.start);
    float layerLength = max(min(stepEnd, layer.limit) - layerStart, 0);
    [branch] if (layerLength <= 0 || layer.density <= 0)
        return;
    float shadow = ShadowOf(layer, sunlight);
    float shadowDensityScale = ShadowDensityScale(layer, sunlight);
    float sampleDistance = layerStart + layerLength * jitter;
    float sampleHeight = ray.cameraHeight + ray.heightPerYard * sampleDistance;
    float distanceCurve = DistanceCurve(layer, sampleDistance);
    float heightProfile = HeightProfile(layer, sampleHeight);
    float variation = 1;
    [branch] if (layer.densityVariation > 0 && cDensityVariation.x > 0)
        variation = WeightedVariation(DensityVariationAlongRay(ray, sampleDistance), layer.densityVariation);
    float directLight = 1 - shadow;
    float layerOpticalDepth = layer.density * skyDensityScale * layerLength * distanceCurve * heightProfile *
                              shadowDensityScale * variation * noiseDensity;
    float3 emissive = lerp(layer.emissive, layer.shadowEmissive, shadow);
    [flatten] if (kSamplesAuthoredNoise && layerIndex < kNoisyLayers)
        emissive = lerp(emissive, LayerNoiseFade(layerIndex), 1 - noiseDensity);
    float phase = LayerPhase(layer, cosToLight, HaloShadowAt(sampleDistance, ray.screenHaloShadow));
    radiance += (layer.diffuse * (directLight * phase) + emissive) * layerOpticalDepth;
    opticalDepth += layerOpticalDepth;
}

float3 StepSamplePosition(MarchRay ray, float stepStart, float stepEnd, float jitter)
{
    return CameraPositionWorld() + ray.directionWorld * (stepStart + (stepEnd - stepStart) * jitter);
}

void AccumulateLayers(float4 noiseDensities, float sunlight, float cosToLight, float skyRise, float stepStart,
                      float stepEnd, float jitter, MarchRay ray, inout float3 radiance, inout float opticalDepth)
{
    [loop] for (int j = 0; j < kFogLayers; j++)
    {
        FogLayer layer = LoadFogLayer(j);
        float noiseDensity = kSamplesAuthoredNoise ? dot(noiseDensities, j == int4(0, 1, 2, 3) ? 1 : 0) : 1;
        AccumulateLayer(layer, j, noiseDensity, sunlight, cosToLight, SkyDensityScale(layer, skyRise), stepStart,
                        stepEnd, jitter, ray, radiance, opticalDepth);
    }
}

float SunlightInStep(float3 directionWorld, float stepStart, float stepEnd, float jitter)
{
    float lit = 1;
    [branch] if (WorldShadowsDrawn())
    {
        float sampleYards = (stepEnd - stepStart) / kShadowSamplesPerStep;
        lit = 0;
        [unroll] for (int i = 0; i < kShadowSamplesPerStep; ++i)
            lit += WorldLitAt(directionWorld * (stepStart + (i + jitter) * sampleYards)) / kShadowSamplesPerStep;
    }
    return LightAboveHorizon() * lerp(1, lit, WorldShadowStrength());
}

float StepJitter(float2 lowResTexel)
{
    return JitterEnabled() ? frac(InterleavedGradientNoise(lowResTexel) + FrameIndex() * kGoldenRatioFraction) : 0.5;
}

float4 IntegrateFogAtDepth(float2 pixel, float depth, float jitter)
{
    float3 viewRay = ViewRayAtUnitDepth(pixel);
    float distancePerViewZ = length(viewRay);
    float3 viewDirection = viewRay / distancePerViewZ;
    bool sky = IsSky(depth);
    float viewZ = LinearDepth(depth);
    float horizonBlend = max(BeyondFarClip(depth) ? 1 : 0, smoothstep(HorizonBlendStart(), FarClip(), viewZ));
    viewZ = lerp(viewZ, MaxFogDistance(), horizonBlend);
    float marchLength = min(viewZ * distancePerViewZ, MaxFogDistance());

    float3 cameraWorld = CameraPositionWorld();
    float3 directionWorld = ViewToWorldDirection(viewDirection);
    float cosToLight = dot(DirectionToLightView(), viewDirection);
    float upward = sky ? abs(directionWorld.z) : max(directionWorld.z, 0);
    float skyRise = sky ? upward : 0;
    float riseLevelledAtHorizon = lerp(directionWorld.z, upward, horizonBlend);
    MarchRay ray = {directionWorld, cameraWorld.z, riseLevelledAtHorizon, ScreenHaloShadow()};
    ChordCoverage lightCoverage = {0, false, 0, LocalLightCount()};

    float3 inScatteredRadiance = 0;
    float transmittance = 1;
    const float stepFraction = 1.0 / STEPS;
    [loop] for (int s = 0; s < STEPS; s++)
    {
        float startFraction = s * stepFraction;
        float endFraction = startFraction + stepFraction;
        float stepStart = marchLength * startFraction * startFraction;
        [branch] if (stepStart >= FogEnd())
            break;
        float stepEnd = marchLength * endFraction * endFraction;
        float3 stepRadiance = 0;
        float stepOpticalDepth = 0;
        float sunlight = SunlightInStep(directionWorld, stepStart, stepEnd, jitter);
        [branch] if (FogVolumesInReach(stepStart, stepEnd))
            AccumulateFogVolumes(cameraWorld, directionWorld, stepStart, stepEnd, jitter, stepRadiance,
                                 stepOpticalDepth);
        float4 noiseDensities =
            LayerNoiseDensities(StepSamplePosition(ray, stepStart, stepEnd, jitter), stepEnd - stepStart);
        AccumulateLayers(noiseDensities, sunlight, cosToLight, skyRise, stepStart, stepEnd, jitter, ray, stepRadiance,
                         stepOpticalDepth);
        [branch] if (kMarchesLocalLights && lightCoverage.nextEndpoint <= stepStart)
            lightCoverage = ChordCoverageFrom(lightCoverage, directionWorld, stepStart, marchLength);
        [branch] if (kMarchesLocalLights && StepMeetsLocalLights(lightCoverage, stepEnd))
            stepRadiance += LocalLightScattering(lightCoverage, ray, skyRise, stepStart, stepEnd, noiseDensities,
                                                 DensityVariationAlongRay(ray, lerp(stepStart, stepEnd, jitter)));
        [branch] if (stepOpticalDepth > 0)
        {
            float stepOpacity = stepOpticalDepth < 1e-3
                ? stepOpticalDepth * (1 - 0.5 * stepOpticalDepth + stepOpticalDepth * stepOpticalDepth / 6)
                : 1 - exp(-stepOpticalDepth);
            inScatteredRadiance += transmittance * stepRadiance * (stepOpacity / stepOpticalDepth);
            transmittance *= 1 - stepOpacity;
        }
        else
        {
            inScatteredRadiance += transmittance * stepRadiance;
        }
    }
    return float4(clamp(inScatteredRadiance, 0, 65504), 1 - transmittance);
}

float4 IntegrateFogAtPixel(float2 pixel, float jitter)
{
    return IntegrateFogAtDepth(pixel, SampleDepth(sDepth, pixel), jitter);
}
