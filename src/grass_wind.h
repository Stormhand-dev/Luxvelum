#pragma once

#include <cstdint>
#include <string>
#include <vector>

constexpr int kGrassConstantCount = 8;
constexpr double kSecondsPerTick = 0.001;

struct GrassWindFrame
{
    float camera[3];
    float focus[3];
    bool focusValid;
    double seconds;
};

struct GrassWindTuning
{
    bool sway;
    bool parting;
    float strength;
};

void GrassWindConstants(const GrassWindFrame& frame, const GrassWindTuning& tuning,
                        float out[kGrassConstantCount][4]);
std::vector<uint32_t> AssembleShaderBody(const std::string& source);
const std::vector<uint32_t>& GrassMotionTokens();
const std::vector<uint32_t>& GrassAnchorTokens();
const char* GrassMotionSource();
bool IsGrassShader(const uint32_t* code, uint32_t bytes);
std::vector<uint32_t> WithGrassMotion(const uint32_t* code, uint32_t bytes);
constexpr int kGrassBladeWeightRow = 7;

float GrassStillBase();
float GrassSwayWeightAt(float texcoordV);
const std::vector<uint32_t>* SwayingGrassShaderFor(const uint32_t* code, uint32_t bytes);
