#pragma once

#include <cstdint>

constexpr int kFarLandTiles = 64;
constexpr int kFarLandCellsPerTile = 16;
constexpr int kFarLandVerticesPerTile = kFarLandCellsPerTile + 1;
constexpr float kFarLandStep = 100.0f / 3.0f;
constexpr float kFarLandEdge = 51200.0f / 3.0f;
constexpr float kNoFarLand = -500.0f;

namespace engine
{
bool FarLandLayoutMatches();
uintptr_t LoadedFarLand();
float FarLandHeight(int row, int column);
void DirectionToTheWorldLight(float (&toLight)[3]);
}
