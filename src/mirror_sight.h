#pragma once

#include "water_mirror.h"

#include <cstdint>
#include <vector>

struct WaterBox
{
    float box[6];
};

struct NdcWindow
{
    float low[2] = {1.0f, 1.0f};
    float high[2] = {-1.0f, -1.0f};

    bool Empty() const { return !(low[0] < high[0] && low[1] < high[1]); }
};

constexpr float kBuildingAtTheWaterYards = 100.0f;
constexpr float kBuildingLeavesTheWaterYards = 125.0f;

bool BuildingAtTheWater(const std::vector<WaterBox>& buildings, const std::vector<WaterBox>& waters,
                        const float* camera, float reachYards);
NdcWindow WindowOfTheWater(const MirrorView& mirrored, const float* camera, const std::vector<WaterBox>& waters);

class MirrorSight
{
public:
    void Look(const MirrorView& mirrored, const float* camera, const NdcWindow& window);

    bool SeesSphere(const float* centre, float radius) const;
    bool SeesBox(const float* localBox, const float* localToWorld) const;

private:
    static constexpr int kPlanes = 6;

    bool Sees(const float* fromCamera, const float (&reach)[kPlanes], float size) const;

    float m_planes[kPlanes][4] = {};
    float m_camera[3] = {};
    float m_leastSizePerYard = 0.0f;
};

struct MirroredElement
{
    uint32_t groupSize = 1;
    bool merging = false;
    bool seen = true;
};

uint16_t GroundFlagsAfterTheMirror(uint16_t before, uint16_t after);
void KeepSeenElements(const MirroredElement* inListOrder, const uint32_t* indices, uint32_t count,
                      std::vector<uint32_t>& kept);
