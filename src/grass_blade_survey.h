#pragma once

#include <cstdint>
#include <vector>

#include <d3d9.h>

constexpr float kGrassBladeMinHeight = 0.05f;
constexpr float kGrassTexcoordTie = 0.01f;

struct GrassBladeVertex
{
    float z;
    float v;
};

struct GrassBladeLayout
{
    unsigned triangles = 0;
    unsigned upright = 0;
    unsigned tipsLowerInV = 0;
    unsigned tipsHigherInV = 0;
    float tipVMin = 0.0f;
    float tipVMax = 0.0f;
    float baseVMin = 0.0f;
    float baseVMax = 0.0f;
    float tallest = 0.0f;
    float meanTipSway = 0.0f;
};

GrassBladeLayout SurveyGrassBlades(const std::vector<GrassBladeVertex>& vertices,
                                   const std::vector<uint32_t>& triangleIndices);
bool GrassBladeSurveyOpen();
void SurveyGrassDraw(IDirect3DDevice9* dev, D3DPRIMITIVETYPE type, INT baseVertex, UINT startIndex, UINT primitives);
void NoteGrassDrawnWithoutIndices(const char* call);
