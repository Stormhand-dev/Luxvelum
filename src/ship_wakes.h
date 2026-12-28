#pragma once

#include "engine_ships.h"
#include "water_contacts.h"

#include <cstdint>

constexpr float kShipWakeRange = 320.0f;

float ShipWakeShare(float speed);
uint32_t ShipWakeDisturbances(const WaterShipFrame& frame, WaterRippleDisturbance* out, uint32_t capacity);
