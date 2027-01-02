#pragma once

#include "fog_veil.h"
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

enum class MirroredThing
{
    World,
    Model,
};

struct ReflectedReach
{
    float camera[3] = {};
    float waterHeight = 0.0f;
    float leastSizePerYard = 0.0f;
    FogVeil veil;

    bool LargeEnough(float squaredDistance, float size, MirroredThing thing) const;
    bool Veiled(float squaredDistance, float size, float top) const;
    bool Shows(const float* centre, float size, float top, MirroredThing thing) const;
};

class MirrorSight
{
public:
    void Look(const MirrorView& mirrored, const float* camera, const NdcWindow& window, const FogVeil& veil = {});
    void LookThroughTheCamera(const float* cameraRelativeView, const float* d3dProjection, const float* camera);

    const ReflectedReach& Reach() const { return m_reach; }
    bool SeesSphere(const float* centre, float radius, MirroredThing thing = MirroredThing::World) const;
    bool SeesWorldBox(const float* box) const;
    bool SeesBox(const float* localBox, const float* localToWorld) const;

private:
    static constexpr int kPlanes = 6;

    void PlaceSides(const float (&toClip)[16], const float (&low)[2], const float (&high)[2]);
    bool Sees(const float* fromCamera, const float (&reach)[kPlanes], float size, float top,
              MirroredThing thing) const;

    float m_planes[kPlanes][4] = {};
    ReflectedReach m_reach;
};

struct MirroredElement
{
    uint32_t groupSize = 1;
    bool merging = false;
    bool seen = true;
};

uint16_t GroundFlagsAfterTheMirror(uint16_t before, uint16_t after);
uint16_t GroundFlagsLeftOutOfTheView(uint16_t flags);
void KeepSeenElements(const MirroredElement* inListOrder, const uint32_t* indices, uint32_t count,
                      std::vector<uint32_t>& kept);
