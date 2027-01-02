#pragma once

#include "client_code.h"

#include <cstdint>

constexpr uint32_t kParticleSizeKeysRead = 64;

struct ParticleSizeTrack
{
    uint32_t unread[2];
    uint32_t count;
    const float (*sizes)[2];
};

struct ParticleOrigin
{
    bool worn = false;
    float radius = 0.0f;
};

float LargestParticleRadius(const ParticleSizeTrack& track);

namespace engine
{
bool ParticleOriginLayoutMatches(const ClientCodeView& code = {});
ParticleOrigin OriginOfParticles(const void* emitter, uintptr_t model);
}
