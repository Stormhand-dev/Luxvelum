#pragma once

#include <cstdint>
#include <vector>

#include <d3d9.h>

constexpr float kGrassBladeMinHeight = 0.05f;
constexpr float kGrassTexcoordTie = 0.01f;
constexpr unsigned kGrassLayoutMinUpright = 8;
constexpr float kGrassLayoutAgreement = 0.9f;
constexpr float kGrassLayoutMinSpan = 0.05f;
constexpr float kGrassStockTipV = 0.02f;
constexpr float kGrassStockBaseV = 0.98f;
constexpr float kGrassCellAgreement = 0.75f;
constexpr float kGrassCellMinGap = 0.02f;
constexpr float kGrassNoSecondCell = 2.0f;

struct GrassBladeVertex
{
    float z;
    float v;
    float u = 0.0f;
};

struct GrassBladeSpan
{
    float tipV;
    float baseV;
};

struct GrassBladeLayout
{
    std::vector<GrassBladeSpan> cells;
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

struct GrassCellWeighting
{
    float tipV = 0.0f;
    float baseV = 1.0f;
    float offset = 0.0f;
    float scale = 1.0f;
};

struct GrassTexcoordWeighting
{
    bool remapped = false;
    GrassCellWeighting first;
    GrassCellWeighting second;
    float split = kGrassNoSecondCell;
};

bool SameGrassWeighting(const GrassTexcoordWeighting& a, const GrassTexcoordWeighting& b);

GrassTexcoordWeighting StockGrassWeighting();
GrassTexcoordWeighting GrassWeightingForBlades(const GrassBladeLayout& layout);
GrassBladeLayout SurveyGrassBlades(const std::vector<GrassBladeVertex>& vertices,
                                   const std::vector<uint32_t>& triangleIndices);
GrassTexcoordWeighting GrassWeightingForDraw(IDirect3DDevice9* dev, D3DPRIMITIVETYPE type, INT baseVertex,
                                             UINT startIndex, UINT primitives);
void NoteGrassDrawnWithoutIndices(const char* call);
