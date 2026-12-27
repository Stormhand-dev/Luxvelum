#pragma once

#include <cstdint>
#include <string>
#include <vector>

constexpr int kMaxTerrainLights = 12;
constexpr int kTerrainLightSteps[] = {4, 8, 12};
constexpr uint32_t kRegistersPerTerrainLight = 3;
constexpr uint32_t kTerrainLightConstantFirst = 183;
constexpr uint32_t kTerrainLightDefinition = 219;
constexpr uint32_t kAddedSurfaceTexcoord = 7;
constexpr uint32_t kShadowedSurfaceTexcoord = 3;

struct TerrainShader
{
    std::vector<uint32_t> tokens;
    std::string refused;
    uint32_t surfaceTexcoord = kAddedSurfaceTexcoord;
};

struct TerrainLight
{
    float viewPosition[3];
    float inverseReachSquared;
    float colour[3];
    float unused;
    float attenuation[3];
    float unusedAttenuation;
};

static_assert(sizeof(TerrainLight) == kRegistersPerTerrainLight * sizeof(float[4]),
              "a TerrainLight uploads as three shader registers");

bool IsTerrainVertexShader(const uint32_t* code, uint32_t bytes);
TerrainShader WithSurfaceForLights(const uint32_t* code, uint32_t bytes);
TerrainShader WithTerrainLights(const uint32_t* code, uint32_t bytes, uint32_t surfaceTexcoord, int lights);
int TerrainLightStep(int lights);
