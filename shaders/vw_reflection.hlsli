static const float kSkyLowerBandElevation = 0.06;
static const float kSkyUpperBandElevation = 0.15;
static const float kSkyMiddleElevation = 0.35;
static const float kSkyTopElevation = 0.8;
static const float kSkyHitDepthFraction = 0.99;
static const float kMostReflectionBlur = 5;
static const float kInverseTurn = 0.15915494;
static const float kFilteredLevel = 0.01;
static const float kLeastCertainty = 0.004;
static const float kSurroundingsRows = 256;
static const float kLeastHeading = 1e-4;
static const float kShipOutlineBlur = 2;
static const float kShipOverhang = 1;
static const float kLowDeck = 5;
static const float kHighDeck = 9;
static const float3 kShipShade = float3(0.14, 0.11, 0.08);

float3 ReflectedDirection(float3 V, float3 N)
{
    float3 r = reflect(-V, N);
    return r.z < 0 ? normalize(float3(r.xy, 0)) : r;
}

float3 ReflectionRayNormal(float2 slope)
{
    return normalize(float3(-slope * ReflectionWaviness(), 1));
}

float3 SkyColour(float elevation)
{
    float3 colour = lerp(cSkyHorizon.rgb, cSkyLowerBand.rgb, smoothstep(0, kSkyLowerBandElevation, elevation));
    colour = lerp(colour, cSkyUpperBand.rgb, smoothstep(kSkyLowerBandElevation, kSkyUpperBandElevation, elevation));
    colour = lerp(colour, cSkyMiddle.rgb, smoothstep(kSkyUpperBandElevation, kSkyMiddleElevation, elevation));
    return lerp(colour, cSkyTop.rgb, smoothstep(kSkyMiddleElevation, kSkyTopElevation, elevation));
}

float ReflectionBlurLevel(WaterPixel w, float spread, float hitZ)
{
    float focalPixels = 0.5 * ViewportSize().y * ViewToNdcScale().y;
    float beyond = saturate(1 - w.waterZ / max(hitZ, w.waterZ));
    return clamp(log2(max(spread * focalPixels * beyond, 1)), 0, kMostReflectionBlur);
}

float4 RememberedSurroundings(float3 R)
{
    float row = clamp(sqrt(saturate(R.z)), 0.5 / kSurroundingsRows, 1 - 0.5 / kSurroundingsRows);
    float column = frac(atan2(R.y, R.x) * kInverseTurn);
    return tex2Dlod(sSceneColour, float4(column, lerp(SceneRowsShare(), SurroundingsEnd(), row), 0, kFilteredLevel));
}

#if SSR_STEPS > 0
static const int kReflectionSteps = SSR_STEPS;
static const int kReflectionRefinements = 4;
static const float kMinReflectionViewZ = 1e-3;
static const float kMinInverseViewZ = 1e-8;
static const float kMinScreenStep = 1e-6;
static const float kReflectionThicknessYards = 1.5;
static const float kReflectionRelativeThickness = 0.05;
static const float kNoReflectionHit = 2;
static const float kAwayFromCameraFadeEnd = 0.1;
static const float kEdgeFadeWidth = 0.08;
static const float kOccluderBeyondWaterFraction = 0.9;
static const float kThinOccluderTexels = 3;
static const float kLeastHeightOverWater = 0.2;
static const float kLeastOutlineDepthRatio = 1.25;
static const float kMostSurfaceBend = 0.3;
static const float kThroughSurfaceDepthRatio = 0.8;
static const float kLeastBulkYards = 3;
static const float kLeastOverhangYards = 1;
static const float kFootOfWhatStands = -0.05;

struct ReflectionRay
{
    float2 startPixel;
    float2 vanishingPixel;
    float startInverseZ;
    float eyeHeight;
    float2 sightRise;
};

float3 WorldToViewDirection(float3 direction)
{
    return float3(dot(direction, cViewToWorld[0].xyz), dot(direction, cViewToWorld[1].xyz),
                  dot(direction, cViewToWorld[2].xyz));
}

float2 ViewDirectionToPixel(float3 viewDirection)
{
    return NdcToPixel(viewDirection.xy / viewDirection.z * ViewToNdcScale() + ViewToNdcOffset());
}

float RayViewZ(ReflectionRay ray, float s)
{
    return 1 / max(ray.startInverseZ * (1 - s), kMinInverseViewZ);
}

float2 RayUv(ReflectionRay ray, float s)
{
    return CopyUv(lerp(ray.startPixel, ray.vanishingPixel, s));
}

float AxisExtent(float start, float rise, float low, float high)
{
    return rise < 0 ? (low - start) / rise : (high - start) / max(rise, kMinScreenStep);
}

float OnScreenExtent(ReflectionRay ray)
{
    float2 rise = ray.vanishingPixel - ray.startPixel;
    float2 low = ViewportOrigin();
    float2 high = low + ViewportSize();
    float horizontal = AxisExtent(ray.startPixel.x, rise.x, low.x, high.x);
    float vertical = AxisExtent(ray.startPixel.y, rise.y, low.y, high.y);
    return saturate(min(horizontal, vertical));
}

float ScreenEdgeFade(float2 uv)
{
    float2 edgeDistance = min(uv, 1 - uv);
    return smoothstep(0, kEdgeFadeWidth, min(edgeDistance.x, edgeDistance.y));
}

float NearestReflectedViewZ(WaterPixel w)
{
    return kOccluderBeyondWaterFraction * w.waterZ;
}

bool ThinOccluderAt(float2 uv, float hitZ)
{
    float behind = hitZ + max(kReflectionThicknessYards, hitZ * kReflectionRelativeThickness);
    float2 step = kThinOccluderTexels / ViewportSize();
    float left = CopiedViewDepth(sSceneDepth, uv - float2(step.x, 0));
    float right = CopiedViewDepth(sSceneDepth, uv + float2(step.x, 0));
    float up = CopiedViewDepth(sSceneDepth, uv - float2(0, step.y));
    float down = CopiedViewDepth(sSceneDepth, uv + float2(0, step.y));
    return min(left, right) > behind || min(up, down) > behind;
}

bool SeenOverWater(ReflectionRay ray, float s, float sceneZ)
{
    return ray.eyeHeight + lerp(ray.sightRise.x, ray.sightRise.y, s) * sceneZ > kLeastHeightOverWater;
}

bool RayCovered(ReflectionRay ray, float s, float sceneZ)
{
    bool covered = RayViewZ(ray, s) > sceneZ && SeenOverWater(ray, s, sceneZ);
    [branch] if (covered)
        covered = !ThinOccluderAt(RayUv(ray, s), sceneZ);
    return covered;
}

bool OutlineBetween(ReflectionRay ray, float2 stretch, float2 sceneZ)
{
    bool outline = sceneZ.y > kLeastOutlineDepthRatio * sceneZ.x;
    [branch] if (outline)
    {
        float middle = 1 / CopiedViewDepth(sSceneDepth, RayUv(ray, 0.5 * (stretch.x + stretch.y)));
        float2 ends = 1 / sceneZ;
        outline = abs(middle - 0.5 * (ends.x + ends.y)) > kMostSurfaceBend * abs(ends.x - ends.y);
    }
    return outline;
}

float NarrowedTo(ReflectionRay ray, float2 stretch, bool coveredEnd, float nearestZ)
{
    [loop] for (int refinement = 0; refinement < kReflectionRefinements; ++refinement)
    {
        float middle = 0.5 * (stretch.x + stretch.y);
        float sceneZ = CopiedViewDepth(sSceneDepth, RayUv(ray, middle));
        bool covered = sceneZ > nearestZ && RayCovered(ray, middle, sceneZ);
        stretch = covered == coveredEnd ? float2(stretch.x, middle) : float2(middle, stretch.y);
    }
    return coveredEnd ? stretch.y : stretch.x;
}

bool RoseThroughTheSurface(ReflectionRay ray, float2 stretch)
{
    float last = NarrowedTo(ray, stretch, false, 0);
    return CopiedViewDepth(sSceneDepth, RayUv(ray, last)) > kThroughSurfaceDepthRatio * RayViewZ(ray, last);
}

bool StandsBelow(ReflectionRay ray, float entry)
{
    float2 entryUv = RayUv(ray, entry);
    float footZ = CopiedViewDepth(sSceneDepth, float2(entryUv.x, RayUv(ray, kFootOfWhatStands).y));
    return SeenOverWater(ray, kFootOfWhatStands, footZ) &&
           abs(footZ - CopiedViewDepth(sSceneDepth, entryUv)) < kLeastOverhangYards;
}

bool HangsInBulk(ReflectionRay ray, float entry, float last, float lastZ)
{
    bool bulk = (ray.sightRise.y - ray.sightRise.x) * (last - entry) * lastZ > kLeastBulkYards;
    [branch] if (bulk)
        bulk = !StandsBelow(ray, entry);
    return bulk;
}

ReflectionRay ReflectionRayFrom(WaterPixel w, float2 pixel, float3 R, float3 viewDirection)
{
    ReflectionRay ray;
    ray.startPixel = pixel;
    ray.vanishingPixel = ViewDirectionToPixel(viewDirection);
    ray.startInverseZ = 1 / w.waterZ;
    ray.eyeHeight = CameraPositionWorld().z - w.position.z;
    ray.sightRise = float2(-ray.eyeHeight / w.waterZ, R.z / viewDirection.z);
    return ray;
}

float TraceScreenReflection(WaterPixel w, float2 pixel, float3 R, out float2 hitUv)
{
    hitUv = 0;
    float3 viewDirection = WorldToViewDirection(R);
    [branch] if (viewDirection.z < kMinReflectionViewZ)
        return 0;
    ReflectionRay ray = ReflectionRayFrom(w, pixel, R, viewDirection);
    float extent = OnScreenExtent(ray);
    float nearestReflectedZ = NearestReflectedViewZ(w);
    float previous = 0;
    float previousZ = w.waterZ;
    bool wasCovered = false;
    bool done = false;
    bool met = false;
    bool roofed = false;
    float2 cover = kNoReflectionHit;
    float open = kNoReflectionHit;
    [loop] for (int step = 1; step <= kReflectionSteps; ++step)
    {
        [branch] if (!done)
        {
            float s = extent * step / kReflectionSteps;
            float sceneZ = CopiedViewDepth(sSceneDepth, RayUv(ray, s));
            bool far = sceneZ > nearestReflectedZ;
            bool covered = RayCovered(ray, s, sceneZ);
            bool overWater = SeenOverWater(ray, s, sceneZ);
            bool sameSurface = false;
            [branch] if (wasCovered && covered)
                sameSurface = !OutlineBetween(ray, float2(previous, s), float2(previousZ, sceneZ));
            [branch] if (wasCovered && !sameSurface)
                sameSurface = RoseThroughTheSurface(ray, float2(previous, s)) ||
                              HangsInBulk(ray, cover.y, previous, previousZ);
            float thickness = max(kReflectionThicknessYards, sceneZ * kReflectionRelativeThickness);
            bool entered = covered && !sameSurface;
            met = entered && far && RayViewZ(ray, previous) < sceneZ + thickness;
            [flatten] if (met || (entered && !roofed))
                cover = float2(wasCovered && !met ? s : previous, s);
            roofed = roofed || (far && covered) || (sameSurface && !covered);
            [flatten] if (RayViewZ(ray, s) <= sceneZ)
                open = overWater ? s : kNoReflectionHit;
            done = met || (sameSurface && !covered);
            wasCovered = covered;
            previousZ = sceneZ;
            previous = s;
        }
    }
    float weight = smoothstep(kMinReflectionViewZ, kAwayFromCameraFadeEnd, viewDirection.z);
    [branch] if (wasCovered && !roofed)
        roofed = open == kNoReflectionHit || HangsInBulk(ray, cover.y, previous, previousZ);
    bool passed = !met && !roofed && open != kNoReflectionHit;
    [branch] if (passed)
    {
        hitUv = RayUv(ray, open);
        return weight * ScreenEdgeFade(hitUv);
    }
    [branch] if (!met && !roofed)
        return 0;
    hitUv = RayUv(ray, NarrowedTo(ray, cover, true, met ? nearestReflectedZ : 0));
    return weight * ScreenEdgeFade(hitUv);
}
#else
float TraceScreenReflection(WaterPixel w, float2 pixel, float3 R, out float2 hitUv)
{
    hitUv = 0;
    return 0;
}
#endif

static const int kReflectionFogLayers = 4;
static const int kReflectionFogLayerRegisters = 5;
static const float kMinPhaseDistance = 1e-6;
static const float kMinProfileHeightSpan = 1e-3;
static const float kMinExponentSpan = 1e-2;
static const float kMinPathLength = 1e-3;

struct ReflectedPath
{
    float from;
    float to;
    float startHeight;
    float heightPerYard;
    float skyRise;
    float cosToLight;
};

float ReflectionFogCurveIntegral(float4 curve, float distance)
{
    float travelled = max(distance - curve.x, 0);
    float range = ReflectionFogCurveRange();
    float ramp = saturate(travelled / range);
    float exponent = curve.w + 1;
    return travelled + curve.z * (range * pow(ramp, exponent) / exponent + max(travelled - range, 0));
}

float LogHeightProfile(float4 height, float worldHeight)
{
    return min((height.x - worldHeight) * height.y, 0) + min((worldHeight - height.z) * height.w, 0);
}

float MeanExpAlongRamp(float2 fromLogAndExp, float2 toLogAndExp)
{
    float logSpan = toLogAndExp.x - fromLogAndExp.x;
    return abs(logSpan) < kMinExponentSpan ? fromLogAndExp.y * (1 + 0.5 * logSpan)
                                           : (toLogAndExp.y - fromLogAndExp.y) / logSpan;
}

float2 HeightProfileLogAndExp(float4 height, float worldHeight)
{
    float logProfile = LogHeightProfile(height, worldHeight);
    return float2(logProfile, exp(logProfile));
}

float MeanHeightProfile(float4 height, float lowHeight, float highHeight)
{
    float heightSpan = highHeight - lowHeight;
    float firstKink = clamp(min(height.x, height.z), lowHeight, highHeight);
    float secondKink = clamp(max(height.x, height.z), lowHeight, highHeight);
    float2 atLow = HeightProfileLogAndExp(height, lowHeight);
    float2 atFirstKink = HeightProfileLogAndExp(height, firstKink);
    float2 atSecondKink = HeightProfileLogAndExp(height, secondKink);
    float2 atHigh = HeightProfileLogAndExp(height, highHeight);
    float integral = (firstKink - lowHeight) * MeanExpAlongRamp(atLow, atFirstKink) +
                     (secondKink - firstKink) * MeanExpAlongRamp(atFirstKink, atSecondKink) +
                     (highHeight - secondKink) * MeanExpAlongRamp(atSecondKink, atHigh);
    return heightSpan < kMinProfileHeightSpan ? atLow.y : integral / heightSpan;
}

float ReflectionFogPhase(float4 scattering, float cosToLight)
{
    float g = scattering.x;
    float r = (1 - g) / sqrt(max(1 + g * g - 2 * g * cosToLight, kMinPhaseDistance));
    return lerp(r * r * r, 1, scattering.y);
}

float PathHeight(ReflectedPath path, float distance)
{
    return path.startHeight + path.heightPerYard * (distance - path.from);
}

float4 ReflectedPathFog(ReflectedPath path)
{
    float3 inscatter = 0;
    float opticalDepth = 0;
    [unroll] for (int j = 0; j < kReflectionFogLayers; ++j)
    {
        float4 curve = cReflectionFogLayers[j * kReflectionFogLayerRegisters];
        float4 height = cReflectionFogLayers[j * kReflectionFogLayerRegisters + 1];
        float3 emissive = cReflectionFogLayers[j * kReflectionFogLayerRegisters + 2].rgb;
        float3 diffuse = cReflectionFogLayers[j * kReflectionFogLayerRegisters + 3].rgb;
        float4 scattering = cReflectionFogLayers[j * kReflectionFogLayerRegisters + 4];
        float start = max(path.from, curve.x);
        float end = min(path.to, scattering.z);
        [branch] if (curve.y <= 0 || end <= start)
            continue;
        float span = ReflectionFogCurveIntegral(curve, end) - ReflectionFogCurveIntegral(curve, start);
        float startHeight = PathHeight(path, start);
        float endHeight = PathHeight(path, end);
        float profile = MeanHeightProfile(height, min(startHeight, endHeight), max(startHeight, endHeight));
        float layerDepth = curve.y * span * profile * exp(-path.skyRise * scattering.w);
        inscatter += (diffuse * ReflectionFogPhase(scattering, path.cosToLight) + emissive) * layerDepth;
        opticalDepth += layerDepth;
    }
    float transmittance = exp(-opticalDepth);
    return float4(opticalDepth > 0 ? inscatter / opticalDepth * (1 - transmittance) : 0, transmittance);
}

ReflectedPath SkyReflectionPath(WaterPixel w, float3 R)
{
    ReflectedPath path;
    path.from = w.cameraDistance;
    path.to = max(ReflectionFogSkyEnd(), w.cameraDistance);
    path.startHeight = w.position.z;
    path.heightPerYard = max(R.z, 0);
    path.skyRise = path.heightPerYard;
    path.cosToLight = dot(R, ToLight());
    return path;
}

ReflectedPath SurfaceReflectionPath(WaterPixel w, float3 R, float2 hitUv, float hitZ)
{
    float2 hitPixel = ViewportOrigin() + hitUv * ViewportSize();
    float3 hit = CameraPositionWorld() + ViewToWorldDirection(ViewRayAtUnitDepth(hitPixel)) * hitZ;
    float pathLength = distance(hit, w.position);
    ReflectedPath path;
    path.from = w.cameraDistance;
    path.to = w.cameraDistance + pathLength;
    path.startHeight = w.position.z;
    path.heightPerYard = (hit.z - w.position.z) / max(pathLength, kMinPathLength);
    path.skyRise = 0;
    path.cosToLight = dot(R, ToLight());
    return path;
}

float3 FoggedSkyReflection(WaterPixel w, float3 R, float3 sky)
{
    [branch] if (!ReflectionFogActive())
        return sky;
    float4 fog = ReflectedPathFog(SkyReflectionPath(w, R));
    return sky * fog.a + fog.rgb;
}

float GlintFogTransmittance(WaterPixel w, float3 L)
{
    [branch] if (!ReflectionFogActive())
        return 1;
    return ReflectedPathFog(SkyReflectionPath(w, L)).a;
}

float ShipAcross(float3 from, float3 R, float4 placed, float2 halfSize)
{
    float2 across = float2(-placed.w, placed.z);
    float2 offset = from.xy - placed.xy;
    float2 start = float2(dot(offset, placed.zw), dot(offset, across));
    float2 heading = float2(dot(R.xy, placed.zw), dot(R.xy, across));
    float2 side = heading < 0 ? -1 : 1;
    float2 pace = side * max(abs(heading), kLeastHeading);
    float2 enter = (-side * halfSize - start) / pace;
    float2 leave = (side * halfSize - start) / pace;
    float met = max(max(enter.x, enter.y), 0);
    float inside = min(leave.x, leave.y) - met;
    return smoothstep(0, kShipOutlineBlur, inside) * (1 - smoothstep(kLowDeck, kHighDeck, met * R.z));
}

float ShipInTheWay(float3 from, float3 R)
{
    float share = 0;
    [loop] for (int i = 0; i < kMostShips; ++i)
    {
        [branch] if (cShips[2 * i + 1].x > 0 && cShips[2 * i + 1].z <= 0)
            share = max(share, ShipAcross(from, R, cShips[2 * i], cShips[2 * i + 1].xy + kShipOverhang));
    }
    return share;
}

float3 SkyReflection(WaterPixel w, float3 R)
{
    float3 sky = FoggedSkyReflection(w, R, SkyColour(R.z));
    [branch] if (SurroundingsRemembered() > 0)
    {
        float4 remembered = RememberedSurroundings(R);
        float3 seen = GammaToLinear(remembered.rgb / max(remembered.a, kLeastCertainty));
        sky = lerp(sky, seen, remembered.a * SurroundingsRemembered());
        sky *= lerp(1, kShipShade, ShipInTheWay(w.position, R) * SurroundingsRemembered());
    }
    return sky;
}

float3 FoggedScreenReflection(WaterPixel w, float3 R, float spread, float2 hitUv)
{
    float hitZ = CopiedViewDepth(sSceneDepth, hitUv);
    float3 colour = GammaToLinear(SceneColourAt(hitUv, ReflectionBlurLevel(w, spread, hitZ)).rgb);
    [branch] if (!ReflectionFogActive())
        return colour;
    ReflectedPath path = SkyReflectionPath(w, R);
    [flatten] if (hitZ < kSkyHitDepthFraction * MaxFogDistance())
        path = SurfaceReflectionPath(w, R, hitUv, hitZ);
    float4 fog = ReflectedPathFog(path);
    return colour * fog.a + fog.rgb;
}
