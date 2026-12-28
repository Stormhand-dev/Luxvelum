#include "vf_common.hlsli"
#include "vw_packed_depth.hlsli"

float4 cMirrorPlacement : register(c9);
float4 cToClientDepth : register(c10);

sampler2D sMirrorColour : register(s0);
sampler2D sMirrorDepth : register(s1);

float4 main(float2 texel : VPOS) : COLOR0
{
    float firstRow = cMirrorPlacement.x;
    float columns = cMirrorPlacement.y;
    float2 texelUv = cMirrorPlacement.zw;
    bool holdsDepth = texel.x >= columns;
    float2 uv = (float2(texel.x - (holdsDepth ? columns : 0), texel.y - firstRow) + 0.5) * texelUv;
    float4 seen = float4(1 - uv.x, uv.y, 0, 0);
    float mirrored = tex2Dlod(sMirrorDepth, seen).r;
    bool open = mirrored >= 1;
    float depth = mirrored * cToClientDepth.x + cToClientDepth.y;
    float4 packed = PackedDepth(open ? 1 : min(ViewZAtDepth(depth), MaxFogDistance()) / MaxFogDistance());
    float4 colour = open ? 0 : float4(tex2Dlod(sMirrorColour, seen).rgb, 1);
    return holdsDepth ? packed : colour;
}
