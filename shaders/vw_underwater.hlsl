#include "vf_common.hlsli"
#include "vw_constants.hlsli"
#include "vw_surface.hlsli"

static const float kMinPhaseDenominator = 1e-4;

float UnderwaterLight()
{
    return cGlintShadow.z;
}

float3 MediumColour(float3 V)
{
    return lerp(TroughScatteringColour(), CrestScatteringColour(), saturate(V.z * 0.5 + 0.5));
}

float SunPhase(float3 V)
{
    float g = ScatteringAnisotropy();
    float cosTheta = dot(V, ToLight());
    return (1 - g * g) / pow(max(1 + g * g - 2 * g * cosTheta, kMinPhaseDenominator), 1.5);
}

float3 MediumLight(float3 V)
{
    float3 direct = SunPhase(V) * SunVisibility() * SunTransmission() * SunColour();
    return (IsotropicLight() + direct) * UnderwaterLight();
}

float4 main(float2 pixelIndex : VPOS) : COLOR0
{
    float2 pixel = pixelIndex + 0.5;
    float2 uv = CopyUv(pixel);
    float viewZ = CopiedViewDepth(sSceneDepth, uv);
    float3 worldRay = ViewToWorldDirection(ViewRayAtUnitDepth(pixel));
    float3 V = normalize(worldRay);
    float distance = viewZ * length(worldRay);
    float3 copied = tex2Dlod(sSceneColour, float4(uv, 0, 0)).rgb;
    float3 scene = GammaToLinear(WithoutStockFog(copied, viewZ));
    float3 transmittance = exp(-AbsorptionPerYard() * distance);
    float3 inScattered = (1 - transmittance) * MediumColour(V) * MediumLight(V);
    return float4(LinearToGamma(scene * transmittance + inScattered), 1);
}
