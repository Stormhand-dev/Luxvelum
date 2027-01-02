#pragma once

#include <cstdint>
#include <string>
#include <vector>

constexpr uint32_t kSoftParticleConstantFirst = 219;
constexpr uint32_t kSoftParticleFogConstant = 220;
constexpr uint32_t kSoftParticleConstantCount = 4;
constexpr uint32_t kSoftParticleDepthSampler = 13;
constexpr uint32_t kClientFogConstant = 30;
constexpr float kEncodedFogYards = 16384.0f;

struct SoftParticleShader
{
    std::vector<uint32_t> tokens;
    std::string refused;
};

SoftParticleShader WithDepthFade(const uint32_t* code, uint32_t bytes);
bool FogsByClientConstant(const uint32_t* code, uint32_t bytes);

struct SoftParticleBlend
{
    bool fades = false;
    bool fadesColour = false;
    bool fadesAlpha = false;
    float neutral = 0.0f;
};

SoftParticleBlend SoftParticleBlendOf(bool blended, uint32_t source, uint32_t destination);

struct SoftParticleDepth
{
    float texel[2] = {};
    float atInfinity = 0.0f;
    float perInverseViewDepth = 0.0f;
    float deepest = 0.0f;
};

struct SoftParticleConstants
{
    float fogAndEncoding[4];
    float neutralAndFade[4];
    float depth[4];
    float reach[4];
};

static_assert(sizeof(SoftParticleConstants) == kSoftParticleConstantCount * sizeof(float[4]),
              "SoftParticleConstants uploads as c220..c223");

constexpr float kSoftParticleFadePerRadius = 0.5f;

float SoftParticleFadeYards(bool worn, float radius, float settingYards);
SoftParticleConstants SoftParticleConstantsFor(const SoftParticleDepth& depth, const SoftParticleBlend& blend,
                                               const float* clientFog, float fadeYards);
void EncodedDepthFog(float* clientFog);
