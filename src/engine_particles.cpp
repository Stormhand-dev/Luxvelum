#include "engine_particles.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
constexpr uintptr_t kEmitterSizeTrack = 0xE0;
constexpr uintptr_t kEmitterFlags = 0x134;
constexpr uintptr_t kEmitterTransformScale = 0x1EC;
constexpr uint32_t kEmitterInLocalSpace = 0x200;
constexpr uint32_t kEmitterScaledByItsTransform = 0x400;
constexpr uintptr_t kModelParent = 0x48;

const ClientCodeGuard kParticleOriginLayout[] = {
    {"particle size track of an emitter", 0x0097A795, 6, {0x8B, 0x8E, 0xE0, 0x00, 0x00, 0x00}},
    {"particle size track sampled", 0x0097A7A5, 5, {0xE8, 0xD6, 0xEC, 0xFF, 0xFF}},
    {"particle size track's keys", 0x00979487, 9, {0x83, 0x7F, 0x08, 0x01, 0x75, 0x15, 0x8B, 0x7F, 0x0C}},
    {"particle emitter flags", 0x0097A7B7, 11,
     {0x8B, 0x86, 0x34, 0x01, 0x00, 0x00, 0xA9, 0x00, 0x02, 0x00, 0x00}},
    {"particles scaled by the transform", 0x0097A7DA, 13,
     {0xA9, 0x00, 0x04, 0x00, 0x00, 0x74, 0x16, 0xD9, 0x86, 0xEC, 0x01, 0x00, 0x00}},
    {"M2 model parent read", 0x0082E36A, 13,
     {0x8B, 0x46, 0x48, 0x85, 0xC0, 0x74, 0x0E, 0xF6, 0x40, 0x04, 0x01, 0x75, 0x08}},
};

template <typename T>
T ReadAt(uintptr_t address)
{
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
    return value;
}

float TransformScaleOf(uintptr_t emitter)
{
    const uint32_t flags = ReadAt<uint32_t>(emitter + kEmitterFlags);
    const bool scaled = (flags & kEmitterScaledByItsTransform) && !(flags & kEmitterInLocalSpace);
    return scaled ? ReadAt<float>(emitter + kEmitterTransformScale) : 1.0f;
}
}

float LargestParticleRadius(const ParticleSizeTrack& track)
{
    float largest = 0.0f;
    if (!track.sizes)
        return largest;
    for (uint32_t key = 0; key < std::min(track.count, kParticleSizeKeysRead); ++key)
        largest = std::max({largest, std::fabs(track.sizes[key][0]), std::fabs(track.sizes[key][1])});
    return largest;
}

namespace engine
{
bool ParticleOriginLayoutMatches(const ClientCodeView& code)
{
    return std::all_of(std::begin(kParticleOriginLayout), std::end(kParticleOriginLayout),
                       [&code](const ClientCodeGuard& guard) { return ClientGuardMatches(code, guard); });
}

ParticleOrigin OriginOfParticles(const void* emitter, uintptr_t model)
{
    ParticleOrigin origin;
    __try
    {
        if (model)
            origin.worn = ReadAt<uintptr_t>(model + kModelParent) != 0;
        const uintptr_t address = reinterpret_cast<uintptr_t>(emitter);
        if (const uintptr_t track = address ? ReadAt<uintptr_t>(address + kEmitterSizeTrack) : 0)
            origin.radius = LargestParticleRadius(*reinterpret_cast<const ParticleSizeTrack*>(track)) *
                            TransformScaleOf(address);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return {};
    }
    return origin;
}
}
