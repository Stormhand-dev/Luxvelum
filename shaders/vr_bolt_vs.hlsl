float4 cProjection : register(c0);
float4 cPlace : register(c1);
row_major float4x4 cWorldToView : register(c2);

struct Output
{
    float4 position : POSITION;
    float4 look : TEXCOORD0;
    float rise : TEXCOORD1;
};

Output main(float2 bolt : POSITION, float4 look : TEXCOORD0)
{
    float3 fromCamera = float3(cPlace.xy * cPlace.z + float2(-cPlace.y, cPlace.x) * bolt.x, bolt.y - cPlace.w);
    float3 view = mul(fromCamera, (float3x3)cWorldToView);
    Output output;
    output.position = float4(view.x * cProjection.x + view.z * cProjection.z,
                             view.y * cProjection.y + view.z * cProjection.w, view.z, view.z);
    output.look = look;
    output.rise = bolt.y / cPlace.z;
    return output;
}
