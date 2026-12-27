#pragma once

#include <cstdint>
#include <string>
#include <vector>

constexpr int kAuthoredNoiseOctaves = 2;
constexpr int kGradingCurveEntries = 32;

struct AuthoredNoise
{
    float presence;
    float fade[3];
    float octaveShare[kAuthoredNoiseOctaves];
    float tileYards[kAuthoredNoiseOctaves];
    float velocity[kAuthoredNoiseOctaves][3];
    float unmappedToggle;
};

struct AuthoredLayer
{
    float diffuse[3];
    float emissive[3];
    float shadowEmissive[3];
    float start;
    float density;
    float shadowMultiplier;
    float upperDensity;
    float upperHeight;
    float lowerDensity;
    float lowerHeight;
    float intensity;
    float g;
    float strength;
    float exponent;
    float sunless;
    float sunlessByDay;
    float clearSky;
    float shadowed;
    float relativeHeights;
    uint32_t flags;
    AuthoredNoise noise;
};

constexpr int kMaxAuthoredLayers = 3;
constexpr float kMinimumClassicCoverage = 0.5f;
constexpr int kMaxSphereLights = 10;
constexpr int kMaxZoneLightNesting = 5;
constexpr int kMaxBlendedLights = kMaxSphereLights + kMaxZoneLightNesting + 1;
constexpr int kNoScreenEffectLightSlot = -1;
constexpr float kZoneLightEdgeReach = 50.0f;

struct LightParamsSelection
{
    float stormBlend = 0.0f;
    int screenEffectSlot = kNoScreenEffectLightSlot;
    bool underWater = false;
};

struct AuthoredWater
{
    float share;
    float absorption[3];
    float density;
    float scatteringTop[3];
    float scatteringBottom[3];
};

struct AuthoredFog
{
    int layerCount;
    AuthoredLayer layers[kMaxAuthoredLayers];
    int lightCount;
    uint32_t lightIds[kMaxBlendedLights];
    float lightWeights[kMaxBlendedLights];
    float coverage;
    bool hasClassicDirectLight;
    float classicDirectLight[3];
    bool hasGlow;
    float glow;
    bool hasGradingCurve;
    float gradingCurve[kGradingCurveEntries];
    float sunless;
    float sunlessByDay;
    float clearSky;
    float contrast;
    float saturation;
    AuthoredWater water;
};

struct FogBandProbe
{
    uint32_t bandId;
    uint32_t keyIndex;
    uint32_t rgb;
};

class FogData
{
public:
    bool Load(const std::string& path);
    const std::string& Path() const { return m_path; }
    const std::vector<FogBandProbe>& BandProbes() const { return m_bandProbes; }
    bool Loaded() const { return !m_lights.empty(); }

    bool Resolve(int mapId, const float* position, float dayFraction, const LightParamsSelection& selection,
                 AuthoredFog& out) const;

    static constexpr int kLightParamsSlots = 8;
    static constexpr int kClearSlot = 0;
    static constexpr int kClearUnderWaterSlot = 1;
    static constexpr int kStormSlot = 2;
    static constexpr int kStormUnderWaterSlot = 3;
    static constexpr int kDeathSlot = 4;

private:
    struct Light
    {
        uint32_t id;
        int32_t mapId;
        float position[3];
        float falloffStart;
        float falloffEnd;
        uint32_t paramsBySlot[kLightParamsSlots];
    };
    struct Params
    {
        uint32_t id;
        uint32_t firstKey;
        uint32_t keyCount;
        float glow;
    };
    struct Key
    {
        uint16_t halfMinuteOfDay;
        uint16_t layerCount;
        uint32_t firstLayer;
        uint32_t directRgb;
        uint32_t gradingCurve;
    };
    struct Layer
    {
        uint32_t diffuseRgb;
        uint32_t emissiveRgb;
        uint32_t shadowEmissiveRgb;
        uint32_t flags;
        float start;
        float density;
        float shadowMultiplier;
        float upperDensity;
        float upperHeight;
        float lowerDensity;
        float lowerHeight;
        float intensity;
        float g;
        float strength;
        float exponent;
        uint32_t noiseFadeRgb;
        float noiseDirections[kAuthoredNoiseOctaves][3];
        float noiseSpeeds[kAuthoredNoiseOctaves];
        float noiseTilesInHundredYards[kAuthoredNoiseOctaves];
        float unmappedToggle;
    };
    struct GradingCurve
    {
        uint32_t fileDataId;
        uint8_t entries[kGradingCurveEntries];
    };
    struct ZoneLight
    {
        uint32_t id;
        int32_t mapId;
        uint32_t lightId;
        float zMin;
        float zMax;
        uint32_t firstPoint;
        uint32_t pointCount;
    };
    struct ZonePoint
    {
        float x;
        float y;
    };
    struct LightLook
    {
        uint32_t paramsId;
        float saturation;
        float contrast;
        uint32_t waterAbsorptionRgb;
        uint32_t waterTopRgb;
        uint32_t waterBottomRgb;
        float waterDensity;
        float waterPresence;
    };
    static_assert(sizeof(Light) == 60 && sizeof(Params) == 16 && sizeof(Key) == 16 && sizeof(Layer) == 108 &&
                      sizeof(ZoneLight) == 28 && sizeof(ZonePoint) == 8 && sizeof(GradingCurve) == 36 &&
                      sizeof(LightLook) == 32,
                  "records match the struct formats of tools/convert_forever_fog_bake.py");

    struct ZoneOutline
    {
        const ZoneLight* zone;
        const Light* light;
    };
    struct Sphere
    {
        const Light* light;
        float distance;
        float weight;
    };
    struct Contribution
    {
        const Light* light;
        float weight;
    };
    struct LightBlend
    {
        Contribution lights[kMaxBlendedLights];
        int count;
        float uncovered;
        void Add(const Light* light, float share);
        void CoverWith(const Light* light, float weight);
        void CoverWithSpheres(const std::vector<Sphere>& spheres);
    };
    struct GradingBlend
    {
        float curve[kGradingCurveEntries];
        float weight;
        void Add(const GradingBlend& other, float factor);
        void AddCurve(const GradingCurve& curve, float factor);
        void Result(float* curve) const;
    };
    struct ConditionFog
    {
        AuthoredLayer layers[kMaxAuthoredLayers];
        int layerCount;
        bool hasFog;
        float directLight[3];
        float directLightPresence;
        float glow;
        float glowPresence;
        const LightLook* look;
        GradingBlend grading;
    };
    class WaterBlend
    {
    public:
        void Add(const LightLook* look, float weight);
        AuthoredWater Result() const;

    private:
        AuthoredWater m_sum = {};
    };
    struct WeatherFog
    {
        ConditionFog clear;
        ConditionFog storm;
        float stormShare;
    };

    static bool IsMapWide(const Light& light);
    static float DistanceTo(const Light& light, const float* position);
    static float SphereWeight(const Light& light, float distance);
    static float ShareOverSphere(const Sphere& sphere, const Sphere& under);
    std::vector<Sphere> SpheresAround(int mapId, const float* position) const;
    const Light* FindLight(uint32_t id) const;
    const Light* MapWideLight(int mapId) const;
    const Params* FindParams(uint32_t id) const;
    const LightLook* FindLook(uint32_t paramsId) const;
    const LightLook* PictureLook(const Light& light, const LightParamsSelection& selection) const;
    float ZoneWeight(const ZoneLight& zone, const float* position) const;
    bool ValidateRecords() const;
    bool BuildZoneOutlines();
    bool HasFogInAnySlot(const Light& light) const;
    void CollectMapsWithFog();
    LightBlend BlendLights(int mapId, const float* position) const;
    static AuthoredLayer Unpack(const Layer& layer);
    static AuthoredNoise UnpackNoise(const Layer& layer);
    bool HasFogKeys(const Params& params) const;
    static void FillMissingFog(const ConditionFog& source, ConditionFog& fog);
    WeatherFog MapWideFog(int mapId, float halfMinuteOfDay, const LightParamsSelection& selection) const;
    ConditionFog InterpolateKeys(const Params& params, float halfMinuteOfDay) const;
    GradingBlend InterpolateGrading(const Params& params, float halfMinuteOfDay) const;
    ConditionFog ParamsCondition(const Params* params, float halfMinuteOfDay) const;
    WeatherFog LightWeatherFog(const Light& light, float halfMinuteOfDay,
                               const LightParamsSelection& selection) const;

    std::vector<Light> m_lights;
    std::vector<Params> m_params;
    std::vector<Key> m_keys;
    std::vector<Layer> m_layers;
    std::vector<ZoneLight> m_zoneLights;
    std::vector<ZonePoint> m_zonePoints;
    std::vector<GradingCurve> m_gradingCurves;
    std::vector<LightLook> m_looks;
    std::vector<FogBandProbe> m_bandProbes;
    std::string m_path;
    std::vector<ZoneOutline> m_zonesByIdentity;
    std::vector<int32_t> m_mapsWithFog;
};

constexpr uint32_t kMaxBandProbes = 4096;

FogData& GlobalFogData();
bool ReadFogBandProbes(const std::string& path, std::vector<FogBandProbe>& probes);

constexpr float kMinLoggedLightWeight = 0.005f;
bool CountsInLoggedBlend(float weight);
uint32_t BlendSetSignature(const AuthoredFog& fog);
