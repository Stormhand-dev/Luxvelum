float4 cLocalLightControl : register(c53);
float4 cLampLayerStarts : register(c81);
float4 cLayerLimits : register(c82);
float4 cLayerLightDensities : register(c83);
float4 cLayerSkyFalloffs : register(c84);
float4 cLightPhaseAndReach : register(c85);
sampler2D sLocalLights : register(s8);

static const float kFirstQuadratureFraction = 0.2113248654;
static const float kQuadratureFractionSpacing = 0.5773502692;
static const float kBeyondEveryLight = 1e30;

struct ChordCoverage
{
    float nextEndpoint;
    bool covered;
    float firstLight;
    float lightEnd;
};

struct LocalLight
{
    float3 position;
    float radius;
    float projected;
    float2 chord;
};

float LocalLightCount()
{
    return cLocalLightControl.x;
}

float LocalLightReachLimit()
{
    return cLightPhaseAndReach.w;
}

float LocalLightPhase(float cosAngle)
{
    float r = cLightPhaseAndReach.x *
              rsqrt(max(cLightPhaseAndReach.y - cLightPhaseAndReach.z * cosAngle, 1e-6));
    return r * r * r;
}

float4 LocalLightParameter(int index)
{
    float texel = (index + 0.5) / 32.0;
    return tex2Dlod(sLocalLights, float4(texel, texel, texel, -texel));
}

float3 LocalLightColour(int light)
{
    return LocalLightParameter(light * 3 + 1).rgb;
}

float3 LocalLightAttenuation(int light)
{
    return LocalLightParameter(light * 3 + 2).xyz;
}

LocalLight LoadLocalLight(int index, float3 directionWorld)
{
    float4 positionRadius = LocalLightParameter(index * 3);
    LocalLight light;
    light.position = positionRadius.xyz;
    light.radius = positionRadius.w;
    light.projected = dot(light.position, directionWorld);
    float perpendicularSquared = max(dot(light.position, light.position) - light.projected * light.projected, 0);
    float discriminant = light.radius * light.radius - perpendicularSquared;
    float halfChord = sqrt(max(discriminant, 0));
    light.chord = discriminant > 0 ? float2(light.projected - halfChord, light.projected + halfChord)
                                   : float2(kBeyondEveryLight, -kBeyondEveryLight);
    return light;
}

float QuadratureFraction(int sample)
{
    return kFirstQuadratureFraction + sample * kQuadratureFractionSpacing;
}

ChordCoverage ChordCoverageFrom(ChordCoverage previous, float3 directionWorld, float distanceAlongRay,
                                float marchLength)
{
    ChordCoverage coverage;
    coverage.nextEndpoint = kBeyondEveryLight;
    coverage.covered = false;
    coverage.firstLight = previous.lightEnd;
    coverage.lightEnd = previous.firstLight;
    [loop] for (int index = previous.firstLight; index < previous.lightEnd; ++index)
    {
        float2 chord = LoadLocalLight(index, directionWorld).chord;
        float endpoint = chord.x > distanceAlongRay ? chord.x : chord.y;
        coverage.nextEndpoint = endpoint > distanceAlongRay ? min(coverage.nextEndpoint, endpoint)
                                                            : coverage.nextEndpoint;
        coverage.covered = coverage.covered || (chord.x <= distanceAlongRay && chord.y > distanceAlongRay);
        [flatten] if (chord.y > distanceAlongRay && chord.x < marchLength)
        {
            coverage.firstLight = min(coverage.firstLight, index);
            coverage.lightEnd = index + 1;
        }
    }
    return coverage;
}

bool StepMeetsLocalLights(ChordCoverage coverage, float stepEnd)
{
    return coverage.covered || coverage.nextEndpoint < stepEnd;
}

float4 LayerLightDensityScales(float skyRise)
{
    return cLayerLightDensities * exp(-skyRise * cLayerSkyFalloffs);
}

bool4 LayersLitInStep(float stepStart, float stepEnd)
{
    float4 layerStarts = max(stepStart, cLampLayerStarts);
    return min(stepEnd, cLayerLimits) - layerStarts > 0 && layerStarts < LocalLightReachLimit();
}

bool4 LayersCoverInterval(float2 interval)
{
    return cLampLayerStarts <= interval.x && cLayerLimits >= interval.y;
}

float4 LayerSelector(int layer)
{
    return layer == int4(0, 1, 2, 3) ? 1 : 0;
}

float2 LayerIntervalWithin(float2 interval, int layer)
{
    float4 selector = LayerSelector(layer);
    return float2(max(interval.x, dot(selector, cLampLayerStarts)), min(interval.y, dot(selector, cLayerLimits)));
}

float4 DensityProfiles(MarchRay ray, float distanceAlongRay, float variation)
{
    return float4(DensityProfile(LoadConstantFogLayer(0), ray, distanceAlongRay, variation),
                  DensityProfile(LoadConstantFogLayer(1), ray, distanceAlongRay, variation),
                  DensityProfile(LoadConstantFogLayer(2), ray, distanceAlongRay, variation),
                  DensityProfile(LoadConstantFogLayer(3), ray, distanceAlongRay, variation));
}

float SampleDensity(MarchRay ray, float distanceAlongRay, float4 layerScales, float variation)
{
    return dot(DensityProfiles(ray, distanceAlongRay, variation), layerScales);
}

float LightSampleScattering(LocalLight light, float3 attenuation, float3 directionWorld, float distanceAlongRay,
                            float density)
{
    float3 toLight = light.position - directionWorld * distanceAlongRay;
    float distanceSquared = dot(toLight, toLight);
    float inverseDistance = rsqrt(max(distanceSquared, 1e-6));
    float lightDistance = max(distanceSquared, 1e-6) * inverseDistance;
    float falloff = rcp(max(attenuation.x + attenuation.y * lightDistance + attenuation.z * distanceSquared, 1));
    float boundaryFade = saturate((light.radius - lightDistance) * 4 / max(light.radius, 1e-3));
    float cosAngle = (light.projected - distanceAlongRay) * inverseDistance;
    return falloff * boundaryFade * LocalLightPhase(cosAngle) * density;
}

float IntervalScattering(LocalLight light, float3 attenuation, float2 interval, float4 layerScales,
                         MarchRay ray, float variation)
{
    float quadrature = 0;
    [loop] for (int sample = 0; sample < 2; ++sample)
    {
        float distanceAlongRay = lerp(interval.x, interval.y, QuadratureFraction(sample));
        quadrature += LightSampleScattering(light, attenuation, ray.directionWorld, distanceAlongRay,
                                            SampleDensity(ray, distanceAlongRay, layerScales, variation));
    }
    return 0.5 * quadrature * (interval.y - interval.x);
}

float2 PieceInterval(int piece, float2 interval)
{
    return piece == 0 ? interval : LayerIntervalWithin(interval, piece - 1);
}

float4 PieceScales(int piece, float2 interval, float2 pieceInterval, float4 litScales)
{
    return piece == 0 ? (LayersCoverInterval(interval) ? litScales : 0)
                      : (any(pieceInterval != interval) ? litScales * LayerSelector(piece - 1) : 0);
}

float LightOwnIntervalsScattering(LocalLight light, float3 attenuation, float2 interval, bool wholeStep,
                                  bool layerBoundaryInStep, float4 litScales, MarchRay ray, float variation)
{
    float scattering = 0;
    int lastPiece = layerBoundaryInStep ? kFogLayers : 0;
    [loop] for (int piece = wholeStep ? 1 : 0; piece <= lastPiece; ++piece)
    {
        float2 pieceInterval = PieceInterval(piece, interval);
        float4 pieceScales = PieceScales(piece, interval, pieceInterval, litScales);
        [branch] if (pieceInterval.y > pieceInterval.x && any(pieceScales != 0))
            scattering += IntervalScattering(light, attenuation, pieceInterval, pieceScales, ray, variation);
    }
    return scattering;
}

bool ChordCoversStep(float2 chord, float2 step)
{
    return chord.x <= step.x && chord.y >= step.y;
}

float3 WholeStepLightScattering(ChordCoverage coverage, float4 stepScales, MarchRay ray, float2 step,
                                float variation)
{
    float first = lerp(step.x, step.y, QuadratureFraction(0));
    float second = lerp(step.x, step.y, QuadratureFraction(1));
    float atFirst = 0;
    float atSecond = 0;
    [loop] for (int sample = 0; sample < 2; ++sample)
    {
        float density = SampleDensity(ray, sample == 0 ? first : second, stepScales, variation);
        [flatten] if (sample == 0)
            atFirst = density;
        else
            atSecond = density;
    }
    float3 scattering = 0;
    [loop] for (int index = coverage.firstLight; index < coverage.lightEnd; ++index)
    {
        LocalLight light = LoadLocalLight(index, ray.directionWorld);
        [branch] if (ChordCoversStep(light.chord, step))
        {
            float3 attenuation = LocalLightAttenuation(index);
            scattering += LocalLightColour(index) *
                          (LightSampleScattering(light, attenuation, ray.directionWorld, first, atFirst) +
                           LightSampleScattering(light, attenuation, ray.directionWorld, second, atSecond));
        }
    }
    return 0.5 * (step.y - step.x) * scattering;
}

float3 LocalLightScattering(ChordCoverage coverage, MarchRay ray, float skyRise, float stepStart, float stepEnd,
                            float4 layerNoiseDensities, float variation)
{
    float2 step = float2(stepStart, stepEnd);
    float4 litScales =
        LayersLitInStep(stepStart, stepEnd) ? layerNoiseDensities * LayerLightDensityScales(skyRise) : 0;
    bool4 layersCoverStep = LayersCoverInterval(step);
    bool layerBoundaryInStep = any(layersCoverStep ? 0 : litScales);
    bool lightCoversStep = coverage.covered;
    float3 scattering = 0;
    [branch] if (coverage.nextEndpoint < stepEnd || layerBoundaryInStep)
    {
        lightCoversStep = false;
        [loop] for (int index = coverage.firstLight; index < coverage.lightEnd; ++index)
        {
            LocalLight light = LoadLocalLight(index, ray.directionWorld);
            float2 interval = float2(max(stepStart, light.chord.x), min(stepEnd, light.chord.y));
            bool wholeStep = ChordCoversStep(light.chord, step);
            lightCoversStep = lightCoversStep || wholeStep;
            float amount = 0;
            [branch] if (interval.y > interval.x && (!wholeStep || layerBoundaryInStep))
                amount = LightOwnIntervalsScattering(light, LocalLightAttenuation(index), interval, wholeStep,
                                                     layerBoundaryInStep, litScales, ray, variation);
            [branch] if (amount != 0)
                scattering += LocalLightColour(index) * amount;
        }
    }
    float4 stepScales = layersCoverStep ? litScales : 0;
    [branch] if (lightCoversStep && any(stepScales != 0))
        scattering += WholeStepLightScattering(coverage, stepScales, ray, step, variation);
    return scattering;
}
