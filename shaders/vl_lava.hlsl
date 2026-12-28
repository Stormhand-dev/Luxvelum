float4 cClientFogColour : register(c4);
float4 cLavaMotion : register(c220);
sampler2D sLava : register(s0);

static const float kDriftPerSecond = 0.010;
static const float kCoarseScale = 0.37;
static const float kBroadScale = 0.11;
static const float kWarpReach = 0.3;
static const float kFlowsPerSecond = 0.06;
static const float kAverageLevel = 12;
static const float kBroadContrast = 0.6;
static const float kLeastHeat = 0.9;
static const float kMostHeat = 1.5;
static const float kCoolestCrust = 0.65;
static const float kPulse = 0.3;
static const float kPulsesPerSecond = 0.9;
static const float kPulsePlaces = 14;
static const float kLeastBrightness = 0.01;

float Seconds()
{
    return cLavaMotion.x;
}

float Strength()
{
    return cLavaMotion.y;
}

float Brightness(float3 colour)
{
    return dot(colour, float3(0.299, 0.587, 0.114));
}

float3 LavaAt(float2 uv, float2 dx, float2 dy)
{
    return tex2Dgrad(sLava, uv, dx, dy).rgb;
}

float4 main(float3 light : COLOR0, float2 uv : TEXCOORD0, float visibility : FOG) : COLOR0
{
    float2 dx = ddx(uv);
    float2 dy = ddy(uv);
    float motion = saturate(Strength());
    float2 drift = Seconds() * kDriftPerSecond * float2(1, -0.7);
    float3 averageColour = tex2Dlod(sLava, float4(0, 0, 0, kAverageLevel)).rgb;
    float average = max(Brightness(averageColour), kLeastBrightness);
    float coarse = Brightness(LavaAt(uv * kCoarseScale + drift, dx * kCoarseScale, dy * kCoarseScale)) / average - 1;
    float broad = Brightness(LavaAt(uv.yx * kBroadScale - drift * 0.5, dx.yx * kBroadScale, dy.yx * kBroadScale)) /
                  average - 1;
    float2 warp = clamp(float2(coarse, broad), -1, 1) * kWarpReach * Strength();
    float2 phase = frac(Seconds() * kFlowsPerSecond + float2(0, 0.5));
    float3 first = LavaAt(uv + warp * (phase.x - 0.5), dx, dy);
    float3 second = LavaAt(uv + warp * (phase.y - 0.5), dx, dy);
    float3 lava = lerp(LavaAt(uv, dx, dy), lerp(first, second, abs(2 * phase.x - 1)), motion);
    float3 glowing = lava + averageColour * max(kCoolestCrust - Brightness(lava) / average, 0);
    lava = lerp(lava, glowing, motion);
    float heat = clamp(1 + broad * kBroadContrast, kLeastHeat, kMostHeat);
    float hot = saturate(Brightness(lava) / average - 1);
    float pulse = 1 + kPulse * hot * sin(Seconds() * kPulsesPerSecond + broad * kPulsePlaces);
    lava *= lerp(1, heat * pulse, motion);
    return float4(lerp(cClientFogColour.rgb, light * saturate(lava), visibility), 1);
}
