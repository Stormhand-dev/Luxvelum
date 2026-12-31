#pragma once

#include <cstdint>

constexpr uint32_t kMaxWaterContacts = 32;
constexpr float kWaterContactRange = 48.0f;

struct WaterContact
{
    uint64_t guid = 0;
    float position[3] = {};
    float surface = 0.0f;
    float radius = 0.0f;
    float height = 0.0f;
    bool swimming = false;
    bool onTransport = false;
};

struct WaterContactFrame
{
    WaterContact contacts[kMaxWaterContacts] = {};
    uint32_t count = 0;
    bool truncated = false;
};

constexpr uint32_t kMaxWalkers = 48;
constexpr float kWalkerRange = 30.0f;

struct Walker
{
    uint64_t guid = 0;
    float position[3] = {};
    float height = 0.0f;
    bool airborne = false;
};

struct WalkerFrame
{
    Walker walkers[kMaxWalkers] = {};
    uint32_t count = 0;
};

float WaterContactDepth(const WaterContact& contact);
float ClientRippleDepthLimit(float height);

namespace engine
{
bool SelectWaterContact(WaterContactFrame& frame, const WaterContact& contact, const float centre[3]);
bool CaptureWaterContactsFrom(uintptr_t objectManager, const float centre[3], WaterContactFrame& out);
bool CaptureWalkersFrom(uintptr_t objectManager, const float centre[3], WalkerFrame& out);
bool CaptureWalkers(const float centre[3], WalkerFrame& out);
bool WaterContactsSupported();
bool CaptureWaterContacts(const float centre[3], WaterContactFrame& out);
}
