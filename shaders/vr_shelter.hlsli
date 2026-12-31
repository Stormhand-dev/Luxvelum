sampler2D sShelter : register(s1);
float4 cShelter : register(c9);

static const float kShelterCells = 160;
static const float kShelterFadeYards = 12;
static const float kRoofStartsAbove = 0.6;
static const float kRoofFullyAbove = 1.6;

struct ShelterCorners
{
    float4 top;
    float4 known;
    float4 weights;
    float within;
};

float4 ShelterTexel(float2 cell)
{
    return tex2Dlod(sShelter, float4((cell + 0.5) / kShelterCells, 0, 0));
}

ShelterCorners ShelterAround(float2 fromCamera)
{
    float2 place = cShelter.xy + fromCamera - 0.5;
    float2 cell = floor(place);
    float2 f = place - cell;
    float4 a = ShelterTexel(cell);
    float4 b = ShelterTexel(cell + float2(1, 0));
    float4 c = ShelterTexel(cell + float2(0, 1));
    float4 d = ShelterTexel(cell + float2(1, 1));
    ShelterCorners corners;
    corners.top = float4(a.x, b.x, c.x, d.x);
    corners.known = float4(a.z, b.z, c.z, d.z);
    corners.weights = float4((1 - f.x) * (1 - f.y), f.x * (1 - f.y), (1 - f.x) * f.y, f.x * f.y);
    corners.within = saturate((cShelter.w - length(fromCamera)) / kShelterFadeYards);
    return corners;
}

float3 PuddlesInRow(float2 cell, float before, float middle, float after)
{
    return ShelterTexel(cell - float2(1, 0)).yzw * before + ShelterTexel(cell).yzw * middle +
           ShelterTexel(cell + float2(1, 0)).yzw * after;
}

float3 PuddlesAround(float2 fromCamera)
{
    float2 place = cShelter.xy + fromCamera;
    float2 cell = floor(place);
    float2 f = place - cell;
    float2 before = 0.5 * (1 - f) * (1 - f);
    float2 after = 0.5 * f * f;
    float2 middle = 1 - before - after;
    return PuddlesInRow(cell - float2(0, 1), before.x, middle.x, after.x) * before.y +
           PuddlesInRow(cell, before.x, middle.x, after.x) * middle.y +
           PuddlesInRow(cell + float2(0, 1), before.x, middle.x, after.x) * after.y;
}

float RainReaches(ShelterCorners corners, float height)
{
    float4 roofed = smoothstep(kRoofStartsAbove, kRoofFullyAbove, corners.top - height) * corners.known;
    return 1 - dot(roofed, corners.weights) * corners.within;
}
