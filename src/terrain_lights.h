#pragma once

#include "engine_lights.h"
#include "terrain_light_shader.h"

#include <vector>

struct TerrainPointLight
{
    float position[3];
    float colour[3];
    float attenuation[3];
    float reach;
};

struct TerrainChunk
{
    float centre[3];
    float radius;
};

struct TerrainView
{
    float origin[3];
    float rotation[3][4];
};

struct TerrainChunkLights
{
    int count = 0;
    TerrainLight lights[kMaxTerrainLights] = {};
};

float TerrainLightReach(const float* colour, const float* attenuation);
std::vector<TerrainPointLight> TerrainPointLightsOf(const std::vector<LocalPointLight>& lights);
TerrainChunkLights LightsOnChunk(const std::vector<TerrainPointLight>& lights, const TerrainChunk& chunk,
                                 const TerrainView& view);
