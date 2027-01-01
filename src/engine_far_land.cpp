#include "engine_far_land.h"

#include "client_code.h"

#include <algorithm>
#include <cstring>

namespace
{
constexpr uintptr_t kFarLand = 0x00CF0900;
constexpr uintptr_t kFarLandTable = kFarLand + 0x18;
constexpr uintptr_t kTileHeights = 0x44;
constexpr uintptr_t kWorldLightDirection = 0x00D38C9C;

const ClientCodeGuard kFarLandLayout[] = {
    {"far land", 0x007BFDCB, 12, {0xB9, 0x00, 0x09, 0xCF, 0x00, 0x8B, 0xF8, 0xE8, 0x39, 0xC5, 0x00, 0x00}},
    {"far land's tiles", 0x007CC3EA, 4, {0x8D, 0x54, 0x8F, 0x18}},
    {"a far tile's heights", 0x007CC41C, 3, {0x89, 0x70, 0x44}},
    {"world light's direction", 0x007EECA0, 6, {0xD9, 0x1D, 0x9C, 0x8C, 0xD3, 0x00}},
};

template <typename T>
T Load(uintptr_t address)
{
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
    return value;
}
}

namespace engine
{
bool FarLandLayoutMatches()
{
    static const bool matches = std::all_of(std::begin(kFarLandLayout), std::end(kFarLandLayout),
                                            [](const ClientCodeGuard& guard) { return ClientGuardMatches({}, guard); });
    return matches;
}

uintptr_t LoadedFarLand()
{
    return Load<uintptr_t>(kFarLand);
}

float FarLandHeight(int row, int column)
{
    const int tileRow = row / kFarLandCellsPerTile;
    const int tileColumn = column / kFarLandCellsPerTile;
    if (row < 0 || column < 0 || tileRow >= kFarLandTiles || tileColumn >= kFarLandTiles)
        return kNoFarLand;
    const auto tile = Load<uintptr_t>(kFarLandTable + (tileRow * kFarLandTiles + tileColumn) * sizeof(uint32_t));
    const auto heights = tile ? Load<uintptr_t>(tile + kTileHeights) : 0;
    if (!heights)
        return kNoFarLand;
    const int vertex = row % kFarLandCellsPerTile * kFarLandVerticesPerTile + column % kFarLandCellsPerTile;
    return Load<int16_t>(heights + vertex * sizeof(int16_t));
}

void DirectionToTheWorldLight(float (&toLight)[3])
{
    for (int axis = 0; axis < 3; ++axis)
        toLight[axis] = -Load<float>(kWorldLightDirection + axis * sizeof(float));
}
}
