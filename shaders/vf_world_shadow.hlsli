static const int kShadowCascades = 4;

float4 cWorldShadowRows[kShadowCascades * 3] : register(c62);
float4 cWorldShadow : register(c74);
sampler2D sWorldShadow0 : register(s12);
sampler2D sWorldShadow1 : register(s13);
sampler2D sWorldShadow2 : register(s14);
sampler2D sWorldShadow3 : register(s15);

static const float kShadowMapEdge = 0.98;
static const float kLastShadowMapFade = 8;

bool WorldShadowsDrawn()
{
    return cWorldShadow.x > 0;
}

float WorldShadowStrength()
{
    return cWorldShadow.x;
}

bool ShadowMapsCompare()
{
    return cWorldShadow.y > 0;
}

float3 ShadowMapPosition(int cascade, float3 fromCamera)
{
    float4 across = cWorldShadowRows[cascade * 3];
    float4 down = cWorldShadowRows[cascade * 3 + 1];
    float4 away = cWorldShadowRows[cascade * 3 + 2];
    return float3(dot(across.xyz, fromCamera) + across.w, dot(down.xyz, fromCamera) + down.w,
                  dot(away.xyz, fromCamera) + away.w);
}

float FromShadowMapCentre(float3 position)
{
    return max(abs(position.x), abs(position.y));
}

float LitInShadowMap(sampler2D map, float3 position)
{
    float stored = tex2Dlod(map, float4(position.xy * 0.5 + 0.5, position.z, 0)).r;
    return ShadowMapsCompare() ? stored : (stored >= position.z ? 1 : 0);
}

float WorldLitAt(float3 fromCamera)
{
    float3 position = ShadowMapPosition(0, fromCamera);
    [branch] if (FromShadowMapCentre(position) < kShadowMapEdge)
        return LitInShadowMap(sWorldShadow0, position);
    position = ShadowMapPosition(1, fromCamera);
    [branch] if (FromShadowMapCentre(position) < kShadowMapEdge)
        return LitInShadowMap(sWorldShadow1, position);
    position = ShadowMapPosition(2, fromCamera);
    [branch] if (FromShadowMapCentre(position) < kShadowMapEdge)
        return LitInShadowMap(sWorldShadow2, position);
    position = ShadowMapPosition(3, fromCamera);
    float share = saturate((1 - FromShadowMapCentre(position)) * kLastShadowMapFade);
    [branch] if (share > 0)
        return lerp(1, LitInShadowMap(sWorldShadow3, position), share);
    return 1;
}
