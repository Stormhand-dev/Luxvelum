float4 cStroke : register(c0);
float4 cColour : register(c1);

static const float kCoreSharpness = 90;
static const float kGlowSharpness = 5;
static const float kBranchBrightness = 0.35;
static const float kHazeRise = 0.18;

float4 main(float4 look : TEXCOORD0, float rise : TEXCOORD1) : COLOR
{
    float across = look.x * look.x;
    float ends = saturate(min(look.y, 1 - look.y) * 4 + 1);
    float core = exp(-across * kCoreSharpness);
    float glow = exp(-across * kGlowSharpness) * (1 - across) * 0.35;
    float revealed = saturate((cStroke.x * 1.05 - look.z) * 20);
    float channel = lerp(kBranchBrightness * cStroke.y, 1, look.w);
    float brightness = revealed * channel * ends * cStroke.z * smoothstep(0, kHazeRise, rise);
    return float4((cColour.rgb * glow + lerp(cColour.rgb, 1, 0.8) * core) * brightness, 0);
}
