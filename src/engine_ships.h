#pragma once

#include "client_code.h"

#include <cstdint>

constexpr int kHullSections = 12;
constexpr uint32_t kMaxWaterShips = 4;
constexpr float kShipSeaLevel = 0.0f;

struct HullTriangle
{
    float corners[3][3];
};

struct HullOutline
{
    bool found = false;
    float along[2] = {};
    bool lengthIsX = true;
    float middles[kHullSections] = {};
    float halfBeams[kHullSections] = {};
};

struct WaterShip
{
    uint64_t guid = 0;
    float speed = 0.0f;
    float sections[kHullSections][2] = {};
    float halfBeams[kHullSections] = {};
};

struct ShipFootprint
{
    float centre[2] = {};
    float forward[2] = {};
    float halfLength = 0.0f;
    float halfBeam = 0.0f;
};

struct WaterShipFrame
{
    WaterShip ships[kMaxWaterShips] = {};
    uint32_t count = 0;
};

class HullOutlineBuilder
{
public:
    HullOutlineBuilder(const float* boundsLow, const float* boundsHigh, float waterline);
    void Add(const HullTriangle& triangle);
    HullOutline Finish() const;

private:
    void Widen(float along, float across);

    HullOutline m_outline;
    float m_waterline = 0.0f;
    float m_low[kHullSections];
    float m_high[kHullSections];
};

float ShipWaterline(const float* localToWorld);
ShipFootprint FootprintOf(const WaterShip& ship);
WaterShip PlacedShip(uint64_t guid, float speed, const HullOutline& outline, const float* localToWorld);

namespace engine
{
bool WaterShipsReadable(const ClientCodeView& code);
void CaptureWaterShips(const float centre[3], float range, WaterShipFrame& out);
}
