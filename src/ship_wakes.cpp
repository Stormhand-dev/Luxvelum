#include "ship_wakes.h"

#include <algorithm>

namespace
{
constexpr float kFullWakeSpeed = 10.0f;
constexpr float kDockedShare = 0.05f;
constexpr float kHullPressesTo = -0.6f;
constexpr float kHullFoam = 0.9f;
constexpr float kFootprintEdge = 0.5f;
constexpr float kNarrowestSection = 0.5f;
constexpr float kLeastPressRadius = 3.0f;
}

float ShipWakeShare(float speed)
{
    const float share = std::clamp(speed / kFullWakeSpeed, 0.0f, 1.0f);
    return share > kDockedShare ? share : 0.0f;
}

uint32_t ShipWakeDisturbances(const WaterShipFrame& frame, WaterRippleDisturbance* out, uint32_t capacity)
{
    uint32_t count = 0;
    for (uint32_t i = 0; i < frame.count; ++i)
    {
        const WaterShip& ship = frame.ships[i];
        const float share = ShipWakeShare(ship.speed);
        for (int section = 0; section + 1 < kHullSections && share > 0.0f && count < capacity; ++section)
        {
            const float halfBeam = std::min(ship.halfBeams[section], ship.halfBeams[section + 1]);
            if (halfBeam < kNarrowestSection)
                continue;
            WaterRippleDisturbance& hull = out[count++];
            hull = {};
            std::copy_n(ship.sections[section], 2, hull.from);
            std::copy_n(ship.sections[section + 1], 2, hull.to);
            hull.radius = std::max(halfBeam / kFootprintEdge, kLeastPressRadius);
            hull.amplitude = kHullPressesTo * share;
            hull.held = true;
            hull.foam = kHullFoam * share;
        }
    }
    return count;
}
