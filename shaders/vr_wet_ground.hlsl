#define STEPS 16
#include "vf_common.hlsli"
#include "vr_shelter.hlsli"

sampler2D sDepth : register(s0);
sampler2D sScene : register(s2);
sampler2D sRemembered : register(s3);
float4 cWet : register(c10);
float4 cSkyTop : register(c11);
float4 cSkyMiddle : register(c12);
float4 cSkyHorizon : register(c13);
float4 cToLight : register(c14);
float4 cLight : register(c15);
row_major float4x4 cWorldToView : register(c16);
float4 cSteps[STEPS] : register(c20);

static const float kOutsideTheWall = 0.45;
static const float kWetDarkening = 0.36;
static const float kPuddleDarkening = 0.24;
static const float kWetGloss = 0.22;
static const float kFresnelAtNormal = 0.03;
static const float kGlintSharpness = 500;
static const float kPuddleReach = 70;
static const float kPuddleOnGround = 0.45;
static const float kRippleReach = 18;
static const float kRippleSteepness = 0.55;
static const float kStepSeconds = 1.4;
static const float kRingStart = 0.1;
static const float kRingSpeed = 1.2;
static const float kRingSteepness = 0.55;
static const float kHashCells = 289;
static const int kTraceSteps = 96;
static const float kTraceReach = 120;
static const float kNearestTraced = 0.3;
static const float kTraceThickness = 0.35;
static const float kTraceContact = 0.05;
static const float kSteepestPerPixel = 3;
static const float kTraceContactPerYard = 0.006;
static const float kNothingThere = 100000;
static const float kEdgeShare = 0.08;
static const float kTurn = 6.2831853;
static const float kLowestRow = 0.1;
static const int kRowsBelow = 7;
static const int kRowsAbove = 5;
static const float kRowStep = 0.09;
static const float kApartPerRow = 0.0015;
static const float kGuessedSky = 0.3;
static const float kGuessedMirror = 0.5;
static const float kFaintestMirror = 0.012;
static const float kLevelWithTheGround = 0.15;
static const float kClearOfTheGround = 0.35;
static const float kLowGround = 0.3;
static const float kLowGroundPerYard = 0.12;
static const float kGroundRises = 1.5;
static const int kTraceRefinements = 6;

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

float3 WorldNormalAt(float2 pixel, float3 centre)
{
    float3 across = NearerSide(centre, ViewPositionAt(pixel - float2(1, 0)), ViewPositionAt(pixel + float2(1, 0)));
    float3 down = NearerSide(centre, ViewPositionAt(pixel - float2(0, 1)), ViewPositionAt(pixel + float2(0, 1)));
    float3 normal = normalize(cross(across, down) + float3(0, 0, 1e-9));
    normal = dot(normal, centre) > 0 ? -normal : normal;
    return ViewToWorldDirection(normal);
}

float Wrapped(float value)
{
    return value - kHashCells * floor((value + 0.5) / kHashCells);
}

float Scattered(float value)
{
    float whole = floor(value + 0.5);
    return Wrapped((34 * whole + 1) * whole);
}

float Hash(float2 cell)
{
    float2 q = floor(float2(Wrapped(cell.x), Wrapped(cell.y)) + 0.5);
    return Scattered(Wrapped(floor(Scattered(q.x) + 0.5) + q.y)) / kHashCells;
}

float2 DropRing(float2 place, float seed)
{
    float2 cell = floor(place);
    float beat = cWet.w * 1.4 + Hash(cell + seed);
    float age = frac(beat);
    float2 centre = 0.3 + 0.4 * float2(Hash(cell + floor(beat) * 7.1 + seed), Hash(cell.yx + floor(beat) * 3.7 + seed));
    float2 from = place - cell - centre;
    float distance = length(from) + 1e-4;
    float ring = (distance - age * 0.32) * 34;
    float height = sin(ring) * exp(-ring * ring * 0.12) * (1 - age) * step(distance, 0.3);
    return from / distance * height;
}

float2 StepRings(float2 fromCamera)
{
    float2 slope = 0;
    [loop] for (int i = 0; i < STEPS; ++i)
    {
        float4 step = cSteps[i];
        [branch] if (step.w > 0)
        {
            float2 from = fromCamera - step.xy;
            float distance = length(from) + 1e-4;
            float behind = distance - kRingStart - kRingSpeed * step.z;
            float left = 1 - step.z / kStepSeconds;
            slope += from / distance * (sin(behind * 24) * exp(-behind * behind * 38) * left * left * step.w);
        }
    }
    return slope * kRingSteepness;
}

float2 RippleSlope(float2 place, float distance)
{
    float strength = cSkyTop.w * kRippleSteepness * saturate(1 - distance / kRippleReach);
    [branch] if (strength <= 0.001)
        return 0;
    return strength * (DropRing(place * 1.7, 0) + DropRing(place * 2.3 + 11.3, 5) + DropRing(place * 3.1 + 4.7, 9));
}

float3 SkyTowards(float3 direction)
{
    float rise = saturate(direction.z);
    float3 sky = lerp(cSkyHorizon.rgb, cSkyMiddle.rgb, smoothstep(0, 0.35, rise));
    return lerp(sky, cSkyTop.rgb, smoothstep(0.35, 0.85, rise));
}

float2 PixelOfView(float3 position)
{
    return NdcToPixel(position.xy / position.z * ViewToNdcScale() + ViewToNdcOffset());
}

float SceneViewZ(float2 pixel)
{
    float depth = SampleDepth(sDepth, pixel);
    return BeyondFarClip(depth) ? kNothingThere : ViewZAtDepth(depth);
}

float3 SceneColour(float2 pixel)
{
    return tex2Dlod(sScene, float4((floor(pixel) + 0.5) * DepthTexelSize(), 0, 0)).rgb;
}

float HighAbove(float3 start, float3 seen)
{
    float low = kLowGround + kLowGroundPerYard * length(seen.xy - start.xy);
    return smoothstep(low, low * kGroundRises, seen.z - start.z);
}

float3 WorldPlace(float2 pixel, float viewZ)
{
    return ViewToWorldDirection(ViewRayAtUnitDepth(pixel) * viewZ);
}

float NotTheGroundAhead(float3 from, float2 pixel, float viewZ)
{
    float3 seen = WorldPlace(pixel, viewZ);
    ShelterCorners shelter = ShelterAround(seen.xy);
    float above = abs(seen.z + cShelter.z - dot(shelter.top, shelter.weights));
    return max(HighAbove(ViewToWorldDirection(from), seen), smoothstep(kLevelWithTheGround, kClearOfTheGround, above));
}

struct Trace
{
    float2 start;
    float2 along;
    float nearness;
    float nearnessAlong;
};

float2 TracePixel(Trace trace, float share)
{
    return trace.start + trace.along * share;
}

float TraceViewZ(Trace trace, float share)
{
    return 1 / (trace.nearness + trace.nearnessAlong * share);
}

float ShareInsideTheView(float2 start, float2 along)
{
    float2 first = ViewportOrigin() + 1;
    float2 last = ViewportOrigin() + ViewportSize() - 1;
    float2 wall = along > 0 ? last : first;
    float2 share = (wall - start) / (abs(along) > 1e-4 ? along : 1e-4);
    return saturate(min(share.x > 0 ? share.x : 1, share.y > 0 ? share.y : 1));
}

Trace TraceFrom(float3 from, float3 direction)
{
    float reach = direction.z < 0 ? min(kTraceReach, (from.z - kNearestTraced) / -direction.z) : kTraceReach;
    float3 end = from + direction * max(reach, 0.01);
    Trace trace;
    trace.start = PixelOfView(from);
    trace.along = PixelOfView(end) - trace.start;
    trace.nearness = 1 / from.z;
    trace.nearnessAlong = 1 / end.z - trace.nearness;
    float share = ShareInsideTheView(trace.start, trace.along);
    trace.along *= share;
    trace.nearnessAlong *= share;
    return trace;
}

float2 RefinedShares(Trace trace, float before, float after)
{
    for (int i = 0; i < kTraceRefinements; ++i)
    {
        float middle = 0.5 * (before + after);
        bool behindIt = TraceViewZ(trace, middle) > SceneViewZ(TracePixel(trace, middle));
        after = behindIt ? middle : after;
        before = behindIt ? before : middle;
    }
    return float2(before, after);
}

float SceneDepthPerPixel(float2 pixel, float2 along, float sceneZ)
{
    float2 next = along / max(length(along), 1e-3) * 1.5;
    return min(abs(SceneViewZ(pixel + next) - sceneZ), abs(SceneViewZ(pixel - next) - sceneZ));
}

float NotAtTheEdge(float2 pixel)
{
    float2 fromFirst = pixel - ViewportOrigin();
    float2 fromLast = ViewportOrigin() + ViewportSize() - pixel;
    return saturate(min(min(fromFirst.x, fromLast.x), fromFirst.y) / (kEdgeShare * ViewportSize().y));
}

float4 SceneTowards(float3 from, float3 direction)
{
    Trace trace = TraceFrom(from, direction);
    float pixels = length(trace.along);
    float stride = 1 / clamp(pixels, 1, kTraceSteps - 1);
    float before = 0;
    float beforeZ = from.z;
    float beforeSceneZ = from.z;
    bool wasBehind = false;
    float4 found = 0;
    [loop] for (int i = 0; i < kTraceSteps; ++i)
    {
        float share = before + stride;
        [branch] if (share > 1)
            break;
        float viewZ = TraceViewZ(trace, share);
        float2 pixel = TracePixel(trace, share);
        float sceneZ = SceneViewZ(pixel);
        bool isBehind = viewZ > sceneZ;
        float thickness = sceneZ - beforeSceneZ > kTraceThickness ? kTraceThickness + abs(viewZ - beforeZ) : 0;
        beforeZ = viewZ;
        beforeSceneZ = sceneZ;
        [branch] if (isBehind && !wasBehind)
        {
            float2 shares = RefinedShares(trace, before, share);
            pixel = TracePixel(trace, shares.y);
            sceneZ = SceneViewZ(pixel);
            viewZ = TraceViewZ(trace, shares.y);
            thickness = kTraceContact + kTraceContactPerYard * viewZ +
                        2 * abs(viewZ - TraceViewZ(trace, shares.x)) +
                        abs(viewZ - TraceViewZ(trace, shares.y - 1 / max(pixels, 1))) +
                        min(SceneDepthPerPixel(pixel, trace.along, sceneZ), kSteepestPerPixel);
        }
        [branch] if (isBehind && viewZ - sceneZ < thickness)
        {
            float seen = NotTheGroundAhead(from, pixel, sceneZ);
            [branch] if (seen > 0)
            {
                found = float4(SceneColour(pixel), seen * NotAtTheEdge(pixel));
                break;
            }
        }
        wasBehind = isBehind;
        before = share;
    }
    return found;
}

float4 RememberedRow(float column, float row, float apart)
{
    return 0.5 * (tex2Dlod(sRemembered, float4(column - apart, row, 0, 0)) +
                  tex2Dlod(sRemembered, float4(column + apart, row, 0, 0)));
}

float4 RememberedTowards(float3 direction)
{
    float column = atan2(direction.y, direction.x) / kTurn;
    float row = clamp(sqrt(saturate(direction.z)), kLowestRow, 1);
    float4 sum = 0;
    for (int i = 0; i < kRowsBelow; ++i)
        sum += (1 - sum.a) * RememberedRow(column, lerp(row, kLowestRow, i / (kRowsBelow - 1.0)), i * kApartPerRow);
    for (int j = 1; j <= kRowsAbove; ++j)
        sum += (1 - sum.a) * RememberedRow(column, min(row + j * kRowStep, 1), j * kApartPerRow);
    return sum;
}

float4 Reflected(float3 from, float3 worldDirection)
{
    float4 near = SceneTowards(from, mul(worldDirection, (float3x3)cWorldToView));
    [branch] if (near.a >= 1)
        return near;
    float4 far = 0;
    [branch] if (cSkyMiddle.w > 0)
        far = RememberedTowards(worldDirection);
    float3 guessed = lerp(cSkyHorizon.rgb, SkyTowards(worldDirection), kGuessedSky);
    float3 around = far.rgb + (1 - far.a) * guessed;
    return float4(lerp(around, near.rgb, near.a), max(near.a, far.a));
}

float4 main(float2 vpos : VPOS) : COLOR
{
    float2 pixel = vpos + 0.5;
    float depth = SampleDepth(sDepth, pixel);
    clip(BeyondFarClip(depth) ? -1 : 1);
    float viewZ = ViewZAtDepth(depth);
    float3 view = ViewRayAtUnitDepth(pixel) * viewZ;
    float3 fromCamera = ViewToWorldDirection(view);
    float distance = length(fromCamera);
    float3 normal = WorldNormalAt(pixel, view);
    float3 outside = fromCamera + normal * kOutsideTheWall;
    ShelterCorners shelter = ShelterAround(outside.xy);
    float height = fromCamera.z + cShelter.z;
    float open = RainReaches(shelter, height);
    float wet = cWet.x * open * smoothstep(-0.2, 0.25, normal.z) * lerp(0.5, 1, smoothstep(0.3, 0.8, normal.z));

    float2 place = fromCamera.xy + CameraPositionWorld().xy;
    float ground = dot(shelter.top, shelter.weights);
    float onGround = saturate(1 - (abs(height - ground) - kPuddleOnGround) * 4);
    float3 puddles = 0;
    [branch] if (distance < kPuddleReach && onGround > 0 && normal.z > 0.5)
        puddles = PuddlesAround(outside.xy);
    float pool = puddles.x * onGround * saturate((puddles.y - 0.875) * 8) *
                 saturate((kPuddleReach - distance) / 20);
    float score = puddles.z + 0.9 * (pool - 0.45);
    float edge = lerp(0.8, 0.6, smoothstep(0.4, 1, cWet.x));
    float puddle = smoothstep(edge, edge + 0.1, score) * smoothstep(0, 0.2, pool) * smoothstep(0.5, 0.8, normal.z) *
                   smoothstep(0.35, 0.8, cWet.x) * open * saturate(cWet.y);

    float2 slope = 0;
    [branch] if (puddle > 0.01)
        slope = RippleSlope(place, distance) + StepRings(fromCamera.xy);
    float3 surface = normalize(lerp(normal, float3(slope, 1), saturate(puddle * 1.5)));
    float3 toCamera = -fromCamera / distance;
    float facing = saturate(dot(surface, toCamera));
    float fresnel = kFresnelAtNormal + (1 - kFresnelAtNormal) * pow(1 - facing, 5);
    float3 mirrored = reflect(-toCamera, surface);
    mirrored.z = max(mirrored.z, 0.02);
    float gloss = wet * smoothstep(0.35, 0.9, normal.z) * kWetGloss;
    float mirror = saturate(fresnel * max(gloss, puddle * cSkyHorizon.w));
    float3 reflected = lerp(cSkyHorizon.rgb, SkyTowards(mirrored), kGuessedSky);
    [branch] if (puddle > 0.02 && mirror > kFaintestMirror && cWet.z > 0)
    {
        float4 seen = Reflected(view, mirrored);
        reflected = seen.rgb;
        mirror *= lerp(kGuessedMirror, 1, seen.a);
    }
    float glint = pow(saturate(dot(mirrored, cToLight.xyz)), kGlintSharpness) * cToLight.w * (1 - cSkyTop.w);
    reflected += cLight.rgb * glint;
    float darkening = (1 - kWetDarkening * wet) * (1 - kPuddleDarkening * puddle);
    return float4(reflected * mirror, darkening * (1 - mirror));
}
