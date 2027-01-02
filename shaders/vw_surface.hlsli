static const float kPi = 3.14159265;
static const float kShallowTileAmplitude = 800;
static const float kMaxTanhArgument = 10;
static const float kAdtGridOrigin = 17066.666;
static const float kAdtTilesPerYard = 0.001875;
static const float kSlopeToAdtUv = 0.001;
static const float kMinFoamFade = 1e-4;
static const float kShoreFoamWholeShare = 0.4;
static const float kMinRayRise = 1e-4;
static const float kRippleSlopeScale = 3;
static const float kRippleFullDetailTexels = 2;
static const float kRippleDetailFadeTexels = 2;
static const float kFlowTileTexels = 256;
static const float kFlowWindowTexels = 768;
static const float kFlowDecode = 1.9921875;
static const float kFlowSpeedScale = 0.70710677;
static const float kFlowTravelYards = 50;
static const float kFlowReachYards = 533;
static const float kFlowFadeYards = 133;
static const float kFlowWaveBoost = 20;
static const float kSlowestFlow = 0.001;
static const float kRapidsOnset = 0.22;
static const float kRapidsRise = 3.030303;
static const float kRapidsSecondTapShift = 0.1;
static const float kHeightFadeEndYards = 16;
static const float kHeightFadeYards = 12;
static const float kWakeFullDetailTexels = 4;
static const float kWakeDetailFadeTexels = 4;
static const float2 kWakeFoamAndAir = float2(1, 0.5);
static const float kLeastReliefRise = 0.15;
static const float kMostRelief = 1.5;
static const float kCrestPerDepth = 0.5;
static const float kTroughPerDepth = 0.5;
static const float kShoreTrough = 0.12;
static const int kReliefSteps = 2;
static const int kMostShips = 4;
static const float kShipMargin = 10;
static const float kShipFoamDepthScale = 12;

struct WaterPixel
{
    float2 uv;
    float waterZ;
    float sceneZ;
    float groundZ;
    float3 position;
    float3 toCamera;
    float cameraDistance;
    float columnDepth;
    float2 footprintX;
    float2 footprintY;
};

struct WaterFlow
{
    float2 firstTap;
    float2 secondTap;
    float secondWeight;
    float speed;
};

struct WaveState
{
    float4 moments;
    float2 foam;
    float height;
};

struct ShipWake
{
    float2 slope;
    float foam;
};

struct RippleSample
{
    float height;
    float2 slope;
    float coverage;
};

float2 CopyUv(float2 pixel)
{
    return (pixel - ViewportOrigin()) / ViewportSize();
}

float CopiedViewDepth(sampler2D copy, float2 uv)
{
    return dot(tex2Dlod(copy, float4(uv, 0, 0)).rgb, cDepthDecode.rgb);
}

float3 GammaToLinear(float3 colour)
{
    return pow(max(colour, 0), 2.2);
}

float3 LinearToGamma(float3 colour)
{
    return pow(saturate(colour), 1 / 2.2);
}

float2 PlaneFootprint(float3 ray, float3 rayStep, float viewZ)
{
    float rise = ray.z < 0 ? min(ray.z, -kMinRayRise) : max(ray.z, kMinRayRise);
    return viewZ * (rayStep.xy - ray.xy * rayStep.z / rise);
}

WaterPixel ReconstructWaterPixel(float2 pixel)
{
    WaterPixel w;
    w.uv = CopyUv(pixel);
    float4 waterTexel = tex2Dlod(sWaterDepth, float4(w.uv, 0, 0));
    w.waterZ = dot(waterTexel.rgb, cDepthDecode.rgb);
    w.sceneZ = max(CopiedViewDepth(sSceneDepth, w.uv), w.waterZ);
    w.groundZ = lerp(w.sceneZ, max(LinearDepth(waterTexel.g), w.sceneZ), GroundDepthKept());
    float3 worldRay = ViewToWorldDirection(ViewRayAtUnitDepth(pixel));
    w.position = CameraPositionWorld() + worldRay * w.waterZ;
    w.toCamera = normalize(-worldRay);
    w.cameraDistance = w.waterZ * length(worldRay);
    w.columnDepth = max(0, (w.groundZ - w.waterZ) * -worldRay.z);
    float3 rayStepX = ViewToWorldDirection(ViewRayAtUnitDepth(pixel + float2(1, 0))) - worldRay;
    float3 rayStepY = ViewToWorldDirection(ViewRayAtUnitDepth(pixel + float2(0, 1))) - worldRay;
    w.footprintX = PlaneFootprint(worldRay, rayStepX, w.waterZ);
    w.footprintY = PlaneFootprint(worldRay, rayStepY, w.waterZ);
    return w;
}

float2 FlowVector(WaterPixel w)
{
    float2 tilePosition = (kAdtGridOrigin - w.position.yx) * kAdtTilesPerYard;
    float2 tile = floor(tilePosition);
    float2 texel = (tile - FlowWindowFirstTile()) * kFlowTileTexels + 0.5 +
                   (tilePosition - tile) * (kFlowTileTexels - 1);
    float2 redGreen = tex2Dlod(sFlowOrWakes, float4(texel / kFlowWindowTexels, 0, 0)).ra;
    return redGreen * kFlowDecode - 1;
}

WaterFlow StillWater(WaterPixel w)
{
    WaterFlow flow;
    flow.firstTap = w.position.xy;
    flow.secondTap = w.position.xy;
    flow.secondWeight = 0;
    flow.speed = 0;
    return flow;
}

WaterFlow FlowAt(WaterPixel w)
{
    WaterFlow flow = StillWater(w);
    float2 away = abs(w.position.xy - CameraPositionWorld().xy);
    float reach = FlowStrength() * saturate((kFlowReachYards - max(away.x, away.y)) / kFlowFadeYards);
    [branch] if (reach > 0)
    {
        float2 vectorHere = FlowVector(w) * reach;
        float speed = length(vectorHere) * kFlowSpeedScale;
        float2 travel = float2(vectorHere.y, -vectorHere.x) * kFlowTravelYards;
        flow.speed = speed > kSlowestFlow ? speed : 0;
        flow.firstTap += travel * FlowPhase();
        flow.secondTap += travel * frac(FlowPhase() + 0.5);
        flow.secondWeight = 2 * abs(FlowPhase() - 0.5);
    }
    return flow;
}

float4 SampleTile(sampler2D tile, WaterPixel w, float2 position, float inverseSize)
{
    return tex2Dgrad(tile, position * inverseSize, w.footprintX * inverseSize, w.footprintY * inverseSize);
}

float3 SampleFoamAndHeight(sampler2D state, float2 position, float inverseSize)
{
    return tex2Dlod(state, float4(position * inverseSize, 0, 0)).xyw;
}

float HeightDetail(WaterPixel w)
{
    float footprint = max(length(w.footprintX), length(w.footprintY));
    return saturate((kHeightFadeEndYards - footprint) / kHeightFadeYards);
}

float Tanh(float x)
{
    float e = exp(2 * min(x, kMaxTanhArgument));
    return (e - 1) / (e + 1);
}

float ShallowTileWeight(float inverseTileSize, float columnDepth)
{
    float shallowAmplitude = kShallowTileAmplitude * inverseTileSize * inverseTileSize;
    return saturate(lerp(shallowAmplitude, 1, Tanh(4 * kPi * columnDepth * inverseTileSize)));
}

float RippleHeight(float2 uv)
{
    float2 state = tex2Dlod(sRipples, float4(uv, 0, 0)).rg;
    return lerp(state.g, state.r, RippleWeight());
}

float RippleCoverage(WaterPixel w, float2 uv)
{
    float2 fromCentre = abs(uv - 0.5) * RippleExtent();
    float window = saturate((RippleFadeEnd() - max(fromCentre.x, fromCentre.y)) * RippleInverseFadeWidth());
    float footprintTexels = max(length(w.footprintX), length(w.footprintY)) / RippleTexelYards();
    return window * saturate(1 - (footprintTexels - kRippleFullDetailTexels) / kRippleDetailFadeTexels);
}

RippleSample SampleRipples(WaterPixel w)
{
    RippleSample ripples = (RippleSample)0;
    float2 uv = (w.position.xy - RippleOrigin()) * RippleInverseExtent();
    ripples.coverage = RippleGain() > 0 ? RippleCoverage(w, uv) : 0;
    [branch] if (ripples.coverage > 0)
    {
        float step = RippleTexelUv();
        ripples.height = RippleHeight(uv);
        float dx = RippleHeight(uv + float2(step, 0)) - ripples.height;
        float dy = RippleHeight(uv + float2(0, step)) - ripples.height;
        float2 gradient = float2(dx, dy) * rsqrt((1 + dx * dx) * (1 + dy * dy));
        ripples.slope = gradient * kRippleSlopeScale * RippleGain() * ripples.coverage;
    }
    return ripples;
}

float2 WakeHeightAndFoam(float2 uv)
{
    float3 state = tex2Dlod(sFlowOrWakes, float4(uv, 0, 0)).rgb;
    return float2(lerp(state.g, state.r, WakeWeight()), state.b);
}

ShipWake ShipWakeAt(WaterPixel w)
{
    ShipWake wake = (ShipWake)0;
    [branch] if (WakeGain() > 0)
    {
        float2 uv = (w.position.xy - WakeOrigin()) * WakeInverseExtent();
        float2 fromCentre = abs(uv - 0.5) / WakeInverseExtent();
        float window = saturate((WakeFadeEnd() - max(fromCentre.x, fromCentre.y)) * WakeInverseFadeWidth());
        [branch] if (window > 0)
        {
            float step = WakeTexelUv();
            float2 here = WakeHeightAndFoam(uv);
            float dx = (WakeHeightAndFoam(uv + float2(step, 0)).x - WakeHeightAndFoam(uv - float2(step, 0)).x) / 2;
            float dy = (WakeHeightAndFoam(uv + float2(0, step)).x - WakeHeightAndFoam(uv - float2(0, step)).x) / 2;
            float footprintTexels = max(length(w.footprintX), length(w.footprintY)) * WakeInverseExtent() / step;
            float detail = saturate(1 - (footprintTexels - kWakeFullDetailTexels) / kWakeDetailFadeTexels);
            wake.slope = float2(dx, dy) * rsqrt((1 + dx * dx) * (1 + dy * dy)) * kRippleSlopeScale * WakeGain() *
                         window * detail;
            wake.foam = here.y * saturate(WakeGain()) * window;
        }
    }
    return wake;
}

float4 TileWeights(float columnDepth)
{
    return float4(ShallowTileWeight(cInverseTileSizes.x, columnDepth),
                  ShallowTileWeight(cInverseTileSizes.y, columnDepth),
                  ShallowTileWeight(cInverseTileSizes.z, columnDepth),
                  ShallowTileWeight(cInverseTileSizes.w, columnDepth));
}

float WaveHeightAt(float2 position, float4 weight)
{
    return dot(weight, float4(SampleFoamAndHeight(sFoamState0, position, cInverseTileSizes.x).z,
                              SampleFoamAndHeight(sFoamState1, position, cInverseTileSizes.y).z,
                              SampleFoamAndHeight(sFoamState2, position, cInverseTileSizes.z).z,
                              SampleFoamAndHeight(sFoamState3, position, cInverseTileSizes.w).z));
}

float FlowingWaveHeight(WaterFlow flow, float2 offset, float4 weight)
{
    float height = WaveHeightAt(flow.firstTap + offset, weight);
    [branch] if (flow.speed > 0)
        height = lerp(height, WaveHeightAt(flow.secondTap + offset, weight), flow.secondWeight);
    return height;
}

void RaiseSurface(inout WaterPixel w, inout WaterFlow flow)
{
    float relief = WaveRelief() * HeightDetail(w);
    [branch] if (relief > 0)
    {
        float rise = max(w.toCamera.z, kLeastReliefRise);
        float4 weight = TileWeights(w.columnDepth);
        float lowest = -min(kMostRelief, kTroughPerDepth * w.columnDepth + kShoreTrough);
        float highest = min(kMostRelief, kCrestPerDepth * w.columnDepth);
        float height = 0;
        [unroll] for (int i = 0; i < kReliefSteps; ++i)
            height = clamp(relief * FlowingWaveHeight(flow, w.toCamera.xy * height / rise, weight), lowest, highest);
        float2 offset = w.toCamera.xy * height / rise;
        float nearer = height / rise;
        w.waterZ -= nearer * w.waterZ / max(w.cameraDistance, kMinFoamFade);
        w.cameraDistance -= nearer;
        w.position += float3(offset, height);
        w.columnDepth = max(0, w.columnDepth + height);
        flow.firstTap += offset;
        flow.secondTap += offset;
    }
}

WaveState SampleWavesAt(WaterPixel w, float2 position, float4 weight)
{
    float4 inverseSize = cInverseTileSizes;
    WaveState waves;
    waves.moments = weight.x * SampleTile(sSurface0, w, position, inverseSize.x) +
                    weight.y * SampleTile(sSurface1, w, position, inverseSize.y) +
                    weight.z * SampleTile(sSurface2, w, position, inverseSize.z) +
                    weight.w * SampleTile(sSurface3, w, position, inverseSize.w);
    float3 foamAndHeight = weight.x * SampleFoamAndHeight(sFoamState0, position, inverseSize.x) +
                           weight.y * SampleFoamAndHeight(sFoamState1, position, inverseSize.y) +
                           weight.z * SampleFoamAndHeight(sFoamState2, position, inverseSize.z) +
                           weight.w * SampleFoamAndHeight(sFoamState3, position, inverseSize.w);
    waves.foam = foamAndHeight.xy;
    waves.height = foamAndHeight.z * HeightDetail(w);
    return waves;
}

WaveState SampleWaves(WaterPixel w, WaterFlow flow, float2 rippleSlope)
{
    float4 weight = TileWeights(w.columnDepth);
    WaveState waves = SampleWavesAt(w, flow.firstTap, weight);
    [branch] if (flow.speed > 0)
    {
        WaveState second = SampleWavesAt(w, flow.secondTap, weight);
        float boost = 1 + kFlowWaveBoost * flow.speed;
        waves.moments = lerp(waves.moments, second.moments, flow.secondWeight) *
                        float4(boost, boost, boost * boost, boost * boost);
        waves.foam = lerp(waves.foam, second.foam, flow.secondWeight) * boost;
        waves.height = lerp(waves.height, second.height, flow.secondWeight) * boost;
    }
    waves.moments.xy += rippleSlope;
    return waves;
}

float SlopeVariance(float4 moments)
{
    float2 meanSlope = moments.xy * InverseTileCount();
    return 0.5 * max(0, moments.z * InverseTileCount() - dot(meanSlope, meanSlope));
}

float CrestTilt(float4 moments)
{
    float coarseSlope = moments.w * InverseTileCount();
    return sqrt(coarseSlope / (coarseSlope + 1));
}

float2 AdtUv(float3 position, float2 slope)
{
    return (kAdtGridOrigin - position.yx) * kAdtTilesPerYard + slope * kSlopeToAdtUv;
}

float4 TintedFoam(int slot, float maskCoverage)
{
    float coverage = maskCoverage * MaskPresent(slot);
    return float4(lerp(MaskTintLow(slot), MaskTintHigh(slot), coverage), coverage);
}

float4 FoamLayer(sampler2D mask, int slot, float2 uv, float2 dx, float2 dy)
{
    float4 texel = tex2Dgrad(mask, uv, dx, dy);
    float ownColours = MaskHoldsColours(slot);
    float4 tinted = TintedFoam(slot, lerp(texel.r, texel.a, ownColours));
    return float4(lerp(tinted.rgb, GammaToLinear(texel.rgb), ownColours), tinted.a);
}

float FoamFade(float distance, float fadeDistance)
{
    float t = saturate(1 - distance / max(fadeDistance, kMinFoamFade));
    float eased = t * t * (3 - 2 * t);
    eased *= eased;
    return eased * eased;
}

float4 WaveFoam(float2 adtUv, float2 dx, float2 dy, float f)
{
    float3 scale = cWaveFoamScaling.xyz;
    float4 high = TintedFoam(kHighFoamSlot, tex2Dgrad(sWaveFoamMasks, adtUv * scale.x + cFoamScroll.xy, dx * scale.x,
                                                      dy * scale.x).r);
    float4 mid = TintedFoam(kMidFoamSlot, tex2Dgrad(sWaveFoamMasks, adtUv * scale.y + cFoamScroll.xy, dx * scale.y,
                                                    dy * scale.y).g);
    float4 low = TintedFoam(kLowFoamSlot, tex2Dgrad(sWaveFoamMasks, adtUv * scale.z + cFoamScroll.xy, dx * scale.z,
                                                    dy * scale.z).b);
    float rootF = sqrt(f);
    return saturate(low * rootF + mid * f * rootF + high * pow(f, 4.5)) * WaveFoamIntensity();
}

float4 RapidsTap(WaterPixel w, float2 position, float shift)
{
    float scale = RapidsFoamScale();
    float coverage = tex2Dgrad(sWaveFoamMasks, position * scale + RapidsFoamScroll() + shift, w.footprintX * scale,
                               w.footprintY * scale).a;
    return float4(lerp(cRapidsTintLow.rgb, cRapidsTintHigh.rgb, coverage), coverage);
}

float RapidsAmount(float speed)
{
    float t = saturate((sqrt(speed) - kRapidsOnset) * kRapidsRise);
    return t * t * (3 - 2 * t) * RapidsFoamIntensity();
}

float3 GroundUnderWater(WaterPixel w)
{
    return CameraPositionWorld() - w.toCamera * w.cameraDistance * (w.groundZ / max(w.waterZ, kMinFoamFade));
}

float OpenGroundShare(WaterPixel w)
{
    float2 ground = GroundUnderWater(w).xy;
    float away = kShipMargin;
    [loop] for (int i = 0; i < kMostShips; ++i)
    {
        float4 placed = cShips[2 * i];
        float2 fromCentre = ground - placed.xy;
        float2 beyond = abs(float2(dot(fromCentre, placed.zw), dot(fromCentre, float2(-placed.w, placed.z)))) -
                        cShips[2 * i + 1].xy;
        away = cShips[2 * i + 1].x > 0 ? min(away, max(beyond.x, beyond.y)) : away;
    }
    return smoothstep(0, kShipMargin, away);
}

float GroundFoamFade(float depth, float fadeDistance, float openGround)
{
    return lerp(FoamFade(kShipFoamDepthScale * depth, fadeDistance), FoamFade(depth, fadeDistance), openGround);
}

float ShoreFoamInSight(float distance)
{
    float yards = ShoreFoamSightYards();
    return yards > 0 ? 1 - smoothstep(kShoreFoamWholeShare * yards, yards, distance) : 1;
}

float4 FoamAlbedo(WaterPixel w, WaterFlow flow, WaveState waves)
{
    float openGround = OpenGroundShare(w);
    float2 adtUv = AdtUv(w.position, waves.moments.xy);
    float2 dx = -w.footprintX.yx * kAdtTilesPerYard;
    float2 dy = -w.footprintY.yx * kAdtTilesPerYard;
    float f = max(waves.foam.x, 0);
    float shoreDistance = w.columnDepth * ShoreDistancePerDepth();
    float inSight = ShoreFoamInSight(w.cameraDistance);
    float shoreWeight = inSight * cShoreFoam.x * GroundFoamFade(shoreDistance, cShoreFoam.z, openGround);
    float depthWeight = inSight * cDepthFadeFoam.x *
                        GroundFoamFade(w.groundZ - w.waterZ, cDepthFadeFoam.z, openGround);
    float4 foam = 0;
    [branch] if (f * WaveFoamIntensity() > 0)
        foam = WaveFoam(adtUv, dx, dy, f);
    [branch] if (shoreWeight > 0)
        foam += shoreWeight * FoamLayer(sShoreFoamMask, kShoreFoamSlot, adtUv * cShoreFoam.y + cFoamScroll.zw,
                                        dx * cShoreFoam.y, dy * cShoreFoam.y);
    [branch] if (depthWeight > 0)
        foam += depthWeight * FoamLayer(sDepthFoamMask, kDepthFoamSlot, adtUv * cDepthFadeFoam.y + cDepthFoamScroll.xy,
                                        dx * cDepthFadeFoam.y, dy * cDepthFadeFoam.y);
    float rapids = RapidsAmount(flow.speed);
    [branch] if (rapids > 0)
        foam += rapids * lerp(RapidsTap(w, flow.firstTap, 0), RapidsTap(w, flow.secondTap, kRapidsSecondTapShift),
                              flow.secondWeight);
    return saturate(foam);
}
