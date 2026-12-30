float4 cProjection : register(c0);
float4 cDepthRow : register(c1);
row_major float4x4 cWorldToView : register(c2);
float4 cBox : register(c6);
float4 cShift : register(c7);
float4 cVelocity : register(c8);
float4 cShelter : register(c9);
float4 cSize : register(c10);
float4 cFade : register(c11);
sampler2D sShelter : register(s0);

static const float kShelterCells = 160;
static const float kFarthestWander = 0.35;

struct Output
{
    float4 position : POSITION;
    float3 look : TEXCOORD0;
};

Output main(float4 seed : POSITION, float4 kind : TEXCOORD0)
{
    float seconds = cShift.w;
    float3 speed = cVelocity.xyz + (kind.xyx * 2 - 1) * cVelocity.w;
    float3 drift = (kind.xyx * 2 - 1) * cVelocity.w * seconds / cBox.w;
    float3 inBox = frac(seed.xyz + cShift.xyz + drift) - 0.5;
    float3 fromCamera = inBox * cBox.w + cBox.xyz;
    fromCamera.xy += kFarthestWander * float2(sin(seconds * 4 * kind.x + seed.w * 60),
                                              cos(seconds * 4 * kind.y + seed.w * 90));

    float2 cell = floor(cShelter.xy + fromCamera.xy);
    float4 shelter = tex2Dlod(sShelter, float4((cell + 0.5) / kShelterCells, 0, 0));
    bool within = dot(fromCamera.xy, fromCamera.xy) < cShelter.w * cShelter.w;
    bool landed = within && shelter.z > 0.5 && fromCamera.z + cShelter.z < shelter.x;

    float distance = length(fromCamera);
    float alpha = 1 - saturate((length(inBox * cBox.w) - (0.5 * cBox.w - 2)) / 2);
    alpha *= saturate((cFade.x - seed.w) * cFade.z * 5);
    alpha *= saturate((distance - 0.5) / 11.5);
    alpha *= landed ? 0 : 1;

    float3 fall = normalize(speed);
    float3 side = normalize(cross(fall, fromCamera) + float3(1e-5, 0, 0));
    float2 size = cSize.xy + abs(kind.xy * 2 - 1) * cSize.zw;
    float pixelWidth = distance * cFade.y;
    float width = max(size.x, pixelWidth * 7);
    alpha *= size.x / width;
    float corner = kind.w;
    float across = corner < 0.5 ? -0.5 : (corner < 1.5 ? 0.5 : 0);
    float along = corner < 1.5 ? -0.5 : 0.5;
    float3 place = fromCamera + side * (across * width) + fall * (along * size.y);

    float3 view = mul(place, (float3x3)cWorldToView);
    Output output;
    output.position = float4(view.x * cProjection.x + view.z * cProjection.z,
                             view.y * cProjection.y + view.z * cProjection.w, view.z * cDepthRow.x + cDepthRow.y,
                             view.z);
    if (alpha <= 0.002)
        output.position = float4(2, 2, 2, 1);
    output.look = float3(across * 2, along + 0.5, alpha);
    return output;
}
