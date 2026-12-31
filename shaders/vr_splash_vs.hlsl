#define SPLASH_STEPS 16

float4 cProjection : register(c0);
float4 cDepthRow : register(c1);
row_major float4x4 cWorldToView : register(c2);
float4 cLook : register(c6);
float4 cStepPlace[SPLASH_STEPS] : register(c7);
float4 cStepWay[SPLASH_STEPS] : register(c23);

static const float kGravity = 10.7;
static const float kTwoPi = 6.2831853;
static const float kDropSeconds = 0.6;

struct Output
{
    float4 position : POSITION;
    float3 look : TEXCOORD0;
};

Output main(float4 seed : POSITION, float2 corner : TEXCOORD0)
{
    int step = (int)seed.w;
    float4 place = cStepPlace[step];
    float4 way = cStepWay[step];
    float3 share = frac(seed.xyz + way.w * float3(1, 3, 7));
    float age = place.w;
    float force = sqrt(saturate(way.z * 0.6)) * 1.29;

    float angle = share.x * kTwoPi;
    float outward = lerp(0.35, 1.5, share.y);
    float upward = lerp(1.0, 2.7, share.z * share.z) * (1.25 - 0.4 * share.y);
    float3 speed = float3(cos(angle), sin(angle), 0) * outward + float3(way.xy * 0.7, upward);
    speed *= force;
    float3 now = speed - float3(0, 0, kGravity * age);
    float3 at = float3(cos(angle), sin(angle), 0) * 0.08 + speed * age;
    at.z -= 0.5 * kGravity * age * age;
    bool alive = way.z > 0 && age < kDropSeconds && at.z >= -0.02;

    float3 fromCamera = place.xyz + at + float3(0, 0, 0.03);
    float distance = length(fromCamera);
    float3 along = normalize(now);
    float3 side = normalize(cross(along, fromCamera) + float3(1e-5, 0, 0));
    float size = lerp(0.005, 0.015, share.y * share.x + 0.3 * share.z);
    float width = max(size, distance * cLook.x);
    float stretch = max(width * 1.2, 0.014 * length(now));
    float3 cornerPlace = fromCamera + side * (corner.x * width) + along * (corner.y * stretch);

    float3 view = mul(cornerPlace, (float3x3)cWorldToView);
    Output output;
    output.position = float4(view.x * cProjection.x + view.z * cProjection.z,
                             view.y * cProjection.y + view.z * cProjection.w, view.z * cDepthRow.x + cDepthRow.y,
                             view.z);
    if (!alive)
        output.position = float4(2, 2, 2, 1);
    float alpha = (1 - smoothstep(0.35, kDropSeconds, age)) * saturate(size / width * 2) * saturate(way.z * 1.5);
    output.look = float3(corner, alpha);
    return output;
}
