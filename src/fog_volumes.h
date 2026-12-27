#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

constexpr int kFogGridSide = 64;
constexpr int kFogGridLevels = 32;
constexpr int kFogGridCount = 3;
constexpr int kFogGridSlices = kFogGridLevels * kFogGridCount;
constexpr int kFogGridChannels = 4;
constexpr size_t kFogGridTexelValues = size_t{kFogGridSlices} * kFogGridSide * kFogGridSide * kFogGridChannels;
constexpr float kFogGridCellYards[kFogGridCount] = {8.0f, 18.0f, 40.0f};
constexpr int kFogVolumeNoiseOctaves = 2;

struct FogVolume
{
    int32_t mapId;
    int32_t id;
    float centre[3];
    float rotation[4];
    float size[3];
    float colour[3];
    float density;
    float sceneColourShare;
    float edgeFade;
    float edgeExponent;
    float heightLow;
    float heightHigh;
    float heightExponent;
    float nearDistance;
    float nearFade;
    float nearDensity;
    float farDistance;
    float farFade;
    float farDensity;
    float noisy;
    float noiseVelocity[3];
    float noiseTileYards[kFogVolumeNoiseOctaves];
    float noisePivot;
    float noiseContrast;
};

class FogVolumeData
{
public:
    bool Load(const std::string& path);
    bool LoadFromMemory(const uint8_t* bytes, size_t size);
    void Clear();

    const std::vector<FogVolume>& Volumes() const { return m_volumes; }

private:
    const char* Parse(const uint8_t* bytes, size_t size);

    std::vector<FogVolume> m_volumes;
};

FogVolumeData& GlobalFogVolumes();

struct FogVolumeScene
{
    int mapId;
    float camera[3];
    float fogColour[3];
    bool linear;
};

struct FogVolumeNoise
{
    float share = 0.0f;
    float velocity[3] = {};
    float tileYards[kFogVolumeNoiseOctaves] = {};
    float pivot = 0.5f;
    float shape = 0.0f;
    float mean = 1.0f;
};

struct FogGridPlace
{
    float origin[3];
    float cellYards;
};

struct FogVolumeGrid
{
    FogGridPlace places[kFogGridCount] = {};
    std::vector<uint16_t> texels;
    float camera[3] = {};
    float nearestYards = 0.0f;
    float farthestYards = 0.0f;
    int volumeCount = 0;
    int nearestVolumeId = 0;
};

struct FogVolumeRange
{
    float nearest;
    float farthest;
};

FogVolumeRange RangeSeenFrom(const FogVolumeGrid& grid, const float* camera);
float FogVolumeDensity(const FogVolume& volume, const float* position, const float* camera);
float FogVolumeNoiseShape(float contrast);
float FogVolumeNoiseCurve(float noise, float pivot, float shape);
float FogVolumeMeanNoise(const FogVolume& volume);
float DistanceToFogVolume(const FogVolume& volume, const float* position);
float FogVolumeDaylight(const float* linearAmbient, const float* linearDirect);
uint16_t HalfFromFloat(float value);
float FloatFromHalf(uint16_t half);

class FogVolumeBaker
{
public:
    void Advance(const std::vector<FogVolume>& volumes, const FogVolumeScene& scene, double budgetSeconds);
    void Forget();

    const FogVolumeGrid* Grid() const { return m_grid.volumeCount > 0 ? &m_grid : nullptr; }
    uint32_t Revision() const { return m_revision; }

private:
    struct PlacedVolume
    {
        FogVolume volume;
        float axes[3][3];
        float low[3];
        float high[3];
        float colour[3];
        float meanNoise;
    };

    bool Outdated(const FogVolumeScene& scene) const;
    void Begin(const std::vector<FogVolume>& volumes, const FogVolumeScene& scene);
    void BakeSlice(int slice);
    void Finish();

    std::vector<PlacedVolume> m_placed;
    std::vector<float> m_sliceSums;
    FogVolumeScene m_scene = {};
    FogVolumeGrid m_baking;
    FogVolumeGrid m_grid;
    int m_nextSlice = 0;
    bool m_bakes = false;
    uint32_t m_revision = 0;
};

class FogVolumeNoiseScroll
{
public:
    void Advance(const std::vector<FogVolume>& volumes, const FogVolumeScene& scene, double seconds);
    const FogVolumeNoise& Noise() const { return m_noise; }
    void OctaveRegister(int octave, float* offsetAndInverseTile) const;

private:
    const FogVolume* LeadingVolume(const std::vector<FogVolume>& volumes, const FogVolumeScene& scene) const;

    FogVolumeNoise m_noise;
    double m_offset[kFogVolumeNoiseOctaves][3] = {};
    int m_leader = 0;
    int m_leaderMap = -1;
};
