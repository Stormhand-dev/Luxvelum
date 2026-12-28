float4 cRippleStep : register(c0);
float4 cRippleMemory : register(c1);
float4 cRippleSegments[48] : register(c2);
float4 cRippleShapes[48] : register(c50);

sampler2D sRippleState : register(s0);

static const int kMaxDisturbances = 48;
static const float kEdgeRampPerUv = 16;
static const float kNeighbourWeight = 0.5;
static const float kFoamSpread = 0.15;
static const float kLevelKept = 0.999;
static const float kFootprintCore = 0.20;
static const float kFootprintRim = 0.79;

float2 WindowShift()
{
    return cRippleStep.xy;
}

float InverseTexels()
{
    return cRippleStep.z;
}

float DisturbanceCount()
{
    return cRippleStep.w;
}

float Damping()
{
    return cRippleMemory.x;
}

float FoamKept()
{
    return cRippleMemory.y;
}

float Tension()
{
    return cRippleMemory.z;
}

float Viscosity()
{
    return cRippleMemory.w;
}

float3 State(float2 uv)
{
    return tex2Dlod(sRippleState, float4(uv, 0, 0)).rgb;
}

float EdgeRamp(float2 uv)
{
    float2 inward = min(uv, 1 - uv) * kEdgeRampPerUv;
    return saturate(min(inward.x, inward.y));
}

float3 Propagate(float2 uv)
{
    float texel = InverseTexels();
    float3 centre = State(uv);
    float3 around = State(uv - float2(texel, 0)) + State(uv - float2(0, texel)) + State(uv + float2(texel, 0)) +
                    State(uv + float2(0, texel));
    float next = Damping() * EdgeRamp(uv) * (kNeighbourWeight * around.r - centre.g);
    [branch] if (Tension() > 0)
    {
        float velocity = lerp(centre.r - centre.g, (around.r - around.g) / 4, Viscosity());
        next = EdgeRamp(uv) * (kLevelKept * centre.r + Damping() * velocity + Tension() * (around.r - 4 * centre.r));
    }
    return float3(next, centre.r, FoamKept() * lerp(centre.b, around.b / 4, kFoamSpread));
}

float SegmentDistance(float2 p, float2 from, float2 to)
{
    float2 along = to - from;
    float lengthSquared = dot(along, along);
    float t = lengthSquared > 0 ? saturate(dot(p - from, along) / lengthSquared) : 0;
    return length(p - from - along * t);
}

float Footprint(float distance, float inverseRadius)
{
    return 1 - smoothstep(kFootprintCore, kFootprintRim, distance * inverseRadius);
}

float3 Disturb(float3 state, float2 texelCentre, float4 segment, float4 shape)
{
    float weight = Footprint(SegmentDistance(texelCentre, segment.xy, segment.zw), shape.x);
    float held = weight * shape.z;
    float height = lerp(state.x, shape.y, held) + shape.y * (weight - held);
    return float3(height, lerp(state.y, height, held), max(state.z, weight * shape.w));
}

float4 main(float2 pixel : VPOS) : COLOR0
{
    float2 texel = floor(pixel);
    float3 state = Propagate((texel + WindowShift() + 0.5) * InverseTexels());
    [unroll] for (int i = 0; i < kMaxDisturbances; i++)
    {
        [branch] if (i < DisturbanceCount())
            state = Disturb(state, texel + 0.5, cRippleSegments[i], cRippleShapes[i]);
    }
    return float4(state, 0);
}
