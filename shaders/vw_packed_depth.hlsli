static const float kPackedDepthLevels = 16777215;
static const float kHighByteWeight = 65536;
static const float kMidByteWeight = 256;
static const float kByteMax = 255;

float4 PackedDepth(float normalisedDepth)
{
    float packed = floor(saturate(normalisedDepth) * kPackedDepthLevels + 0.5);
    float high = floor(packed / kHighByteWeight);
    float rest = packed - high * kHighByteWeight;
    float mid = floor(rest / kMidByteWeight);
    float low = rest - mid * kMidByteWeight;
    return float4(high, mid, low, kByteMax) / kByteMax;
}

float UnpackedDepth(float3 bytes)
{
    return dot(bytes, float3(kHighByteWeight, kMidByteWeight, 1)) * kByteMax / kPackedDepthLevels;
}
