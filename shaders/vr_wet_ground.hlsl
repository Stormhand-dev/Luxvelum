#define STEPS 16
#include "vf_common.hlsli"
#include "vr_shelter.hlsli"

sampler2D sDepth : register(s0);
sampler2D sScene : register(s2);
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
static const int kTraceSteps = 14;
static const float kFirstTraceStep = 0.25;
static const float kTraceGrowth = 1.45;
static const float kTraceThickness = 1.5;
static const float kGroundThickness = 0.6;
static const float kLowGround = 0.3;
static const float kLowGroundPerYard = 0.12;
static const int kTraceRefinements = 4;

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

float BehindTheScene(float3 position)
{
    float depth = SampleDepth(sDepth, PixelOfView(position));
    return BeyondFarClip(depth) ? -1 : position.z - ViewZAtDepth(depth);
}

bool OnTheGroundAhead(float3 from, float2 pixel)
{
    float3 seen = ViewToWorldDirection(ViewPositionAt(pixel));
    float3 start = ViewToWorldDirection(from);
    float low = kLowGround + kLowGroundPerYard * length(seen.xy - start.xy);
    float top = ShelterTexel(floor(cShelter.xy + seen.xy)).x;
    return seen.z - start.z < low && abs(seen.z + cShelter.z - top) < kGroundThickness;
}

float4 SceneTowards(float3 from, float3 direction)
{
    float before = 0;
    float reach = kFirstTraceStep;
    float hit = 0;
    [loop] for (int i = 0; i < kTraceSteps; ++i)
    {
        float3 at = from + direction * reach;
        [branch] if (at.z < 0.3)
            break;
        float2 pixel = PixelOfView(at);
        [branch] if (OutsideViewport(pixel))
            break;
        float behind = BehindTheScene(at);
        [branch] if (behind > 0 && behind < kTraceThickness + (reach - before))
        {
            hit = OnTheGroundAhead(from, pixel) ? 0 : 1;
            [branch] if (hit > 0)
                break;
        }
        before = reach;
        reach *= kTraceGrowth;
    }
    [branch] if (hit <= 0)
        return 0;
    float after = reach;
    for (int j = 0; j < kTraceRefinements; ++j)
    {
        float middle = 0.5 * (before + after);
        bool behindIt = BehindTheScene(from + direction * middle) > 0;
        after = behindIt ? middle : after;
        before = behindIt ? before : middle;
    }
    float2 pixel = PixelOfView(from + direction * after);
    float2 edge = abs(PixelToNdc(pixel));
    float fade = saturate((1 - max(edge.x, edge.y)) * 8);
    return float4(tex2Dlod(sScene, float4(pixel * DepthTexelSize(), 0, 0)).rgb, fade);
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
    float3 puddles = PuddlesAround(outside.xy);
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
    float3 reflected = SkyTowards(mirrored);
    [branch] if (puddle > 0.02 && cWet.z > 0)
    {
        float4 seen = SceneTowards(view, mul(mirrored, (float3x3)cWorldToView));
        reflected = lerp(reflected, seen.rgb, seen.a);
    }
    float glint = pow(saturate(dot(mirrored, cToLight.xyz)), kGlintSharpness) * cToLight.w * (1 - cSkyTop.w);
    reflected += cLight.rgb * glint;
    float gloss = wet * smoothstep(0.35, 0.9, normal.z) * kWetGloss;
    float mirror = saturate(fresnel * max(gloss, puddle * (1 + cWet.y)));
    float darkening = (1 - kWetDarkening * wet) * (1 - kPuddleDarkening * puddle);
    return float4(reflected * mirror, darkening * (1 - mirror));
}
