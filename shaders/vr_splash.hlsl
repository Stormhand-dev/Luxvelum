float4 cColour : register(c0);

float4 main(float3 look : TEXCOORD0) : COLOR
{
    float fromMiddle = dot(look.xy, look.xy);
    float drop = saturate(1 - fromMiddle);
    return float4(cColour.rgb * (0.75 + 0.5 * drop), saturate(drop * 1.6 * look.z * cColour.a));
}
