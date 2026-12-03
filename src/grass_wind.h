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
std::string InjectGrassMotion(const std::string& disassembly);
std::string WithoutExponentFloats(const std::string& source);
bool IsGrassDisassembly(const std::string& disassembly);
const std::vector<uint32_t>* SwayingGrassShaderFor(const uint32_t* code, uint32_t bytes);
