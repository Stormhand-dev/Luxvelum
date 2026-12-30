float4 cColour : register(c0);

static const float kStreakSharpness = 9;

float4 main(float3 look : TEXCOORD0) : COLOR
{
    float streak = exp(-look.x * look.x * kStreakSharpness);
    float ends = smoothstep(0, 0.25, look.y) * (1 - smoothstep(0.8, 1, look.y) * 0.5);
    return float4(cColour.rgb, saturate(streak * ends * look.z * cColour.a));
}
