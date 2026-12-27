static const int kFogGrids = 3;

float4 cFogGrids[kFogGrids] : register(c54);
float4 cFogVolumeNoise[2] : register(c57);
float4 cFogVolumeCurve : register(c59);
float4 cFogVolumeReach : register(c60);
sampler3D sFogVolumes : register(s11);

static const float kFogGridSide = 64;
static const float kFogGridLevels = 32;
static const float kFogGridHeightsPerSide = 2;
static const float kFogGridEdgeFades = 8;
static const float kFogVolumeSampleYards = 16;
static const int kMaxFogVolumeSamples = 3;
static const float kFinestCellsPerSample = 3;
static const float kFogVolumeNoiseTexels = 64;
static const float kFogVolumeNoiseFootprint = 0.5;
static const float kMinNoiseReach = 1e-5;

bool FogVolumesInReach(float stepStart, float stepEnd)
{
    return cFogVolumeReach.z > 0 && stepEnd > cFogVolumeReach.x && stepStart < cFogVolumeReach.y;
}

float3 FogGridCoordinate(float4 grid, float3 worldPosition)
{
    return (worldPosition - grid.xyz) * grid.w * float3(1, 1, kFogGridHeightsPerSide);
}

float FogGridFineEnough(float4 grid, float sampleYards)
{
    return saturate(2 - sampleYards * grid.w * (kFogGridSide / kFinestCellsPerSample));
}

float InsideFogGrid(float3 coordinate)
{
    float3 fromEdge = min(coordinate, 1 - coordinate);
    return saturate(min(min(fromEdge.x, fromEdge.y), fromEdge.z) * kFogGridEdgeFades);
}

float4 FogGridTexel(int grid, float3 coordinate)
{
    float level = clamp(coordinate.z, 0.5 / kFogGridLevels, 1 - 0.5 / kFogGridLevels);
    return tex3Dlod(sFogVolumes, float4(coordinate.xy, (level + grid) / kFogGrids, 0));
}

float4 FogVolumesAt(float3 worldPosition, float sampleYards)
{
    float4 fog = 0;
    float coarserShare = 1;
    [unroll] for (int grid = 0; grid < kFogGrids; ++grid)
    {
        float3 coordinate = FogGridCoordinate(cFogGrids[grid], worldPosition);
        float fineEnough = grid == kFogGrids - 1 ? 1 : FogGridFineEnough(cFogGrids[grid], sampleYards);
        float share = coarserShare * InsideFogGrid(coordinate) * fineEnough;
        [branch] if (share > 0)
            fog += FogGridTexel(grid, coordinate) * share;
        coarserShare -= share;
    }
    return fog;
}

float FogVolumeNoiseOctave(int octave, float3 worldPosition, float stepLength)
{
    float4 scroll = octave == 0 ? cFogVolumeNoise[0] : cFogVolumeNoise[1];
    float texelsInFootprint = kFogVolumeNoiseFootprint * stepLength * scroll.w * kFogVolumeNoiseTexels;
    float3 tile = frac((worldPosition - scroll.xyz) * scroll.w);
    return tex3Dlod(sAuthoredNoise, float4(tile, log2(max(texelsInFootprint, 1)))).r;
}

float FogVolumeNoiseCurve(float noise)
{
    float pivot = cFogVolumeCurve.x;
    float shape = cFogVolumeCurve.y;
    bool below = noise < pivot;
    float x = below ? noise : 1 - noise;
    float reach = (below ? pivot : 1 - pivot) * shape + x;
    reach = reach >= 0 ? max(reach, kMinNoiseReach) : min(reach, -kMinNoiseReach);
    float curve = x * x * (shape + 1) / reach;
    return saturate(below ? curve : 1 - curve);
}

float FogVolumeNoise(float3 worldPosition, float stepLength)
{
    [branch] if (cFogVolumeCurve.w <= 0)
        return 1;
    float noise = 0.5 * (FogVolumeNoiseOctave(0, worldPosition, stepLength) +
                         FogVolumeNoiseOctave(1, worldPosition, stepLength));
    return lerp(1, FogVolumeNoiseCurve(noise) * cFogVolumeCurve.z, cFogVolumeCurve.w);
}

float FogVolumeSampleYards(float stepLength)
{
    return stepLength / clamp(ceil(stepLength / kFogVolumeSampleYards), 1, kMaxFogVolumeSamples);
}

void AccumulateFogVolumes(float3 origin, float3 direction, float stepStart, float stepEnd, float jitter,
                          inout float3 radiance, inout float opticalDepth)
{
    float sampleYards = FogVolumeSampleYards(stepEnd - stepStart);
    float sampleDistance = stepStart + jitter * sampleYards;
    float pastLastSample = stepEnd + (jitter - 0.5) * sampleYards;
    float4 fog = 0;
    [unroll] for (int i = 0; i < kMaxFogVolumeSamples; ++i)
    {
        [branch] if (sampleDistance < pastLastSample)
            fog += FogVolumesAt(origin + direction * sampleDistance, sampleYards);
        sampleDistance += sampleYards;
    }
    [branch] if (fog.a > 0)
    {
        float stepLength = stepEnd - stepStart;
        float noise = FogVolumeNoise(origin + direction * (stepStart + stepLength * jitter), stepLength);
        fog *= sampleYards * cFogVolumeReach.z * noise;
        radiance += fog.rgb * cFogVolumeReach.w;
        opticalDepth += fog.a;
    }
}
