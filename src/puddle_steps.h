#pragma once

#include "engine_actors.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

constexpr size_t kMostPuddleSteps = 16;
constexpr double kPuddleStepSeconds = 1.4;
constexpr float kShallowestPuddle = 0.2f;

struct PuddleStep
{
    float position[3] = {};
    float direction[2] = {};
    float strength = 0.0f;
    float turn = 0.0f;
    float drops = 1.0f;
    double seconds = -1.0e9;
};

using PuddleDepthQuery = std::function<float(const float* foot)>;

class PuddleSteps
{
public:
    void Clear();
    void Follow(const WalkerFrame& walkers, double seconds, const PuddleDepthQuery& depth);
    void Footfall(uint64_t guid, const float* foot, bool sprayed, double seconds, const PuddleDepthQuery& depth);
    bool AnyLive(double seconds) const;
    const std::array<PuddleStep, kMostPuddleSteps>& Steps() const { return m_steps; }
    unsigned Count() const { return m_count; }

private:
    struct Track
    {
        uint64_t guid = 0;
        float position[3] = {};
        float travelled = 0.0f;
        float side = 1.0f;
        float direction[2] = {1.0f, 0.0f};
        float strength = 0.0f;
        float scale = 1.0f;
        bool airborne = false;
        double seenAt = 0.0;
        double footfallAt = -1.0e9;
    };

    Track& TrackOf(const Walker& walker, double seconds, bool& created);
    void PutBeside(const Walker& walker, const Track& track, float side, float strength, double seconds,
                   const PuddleDepthQuery& depth);
    void Put(const Track& track, const float* foot, float strength, float drops, double seconds,
             const PuddleDepthQuery& depth);

    std::vector<Track> m_tracks;
    std::array<PuddleStep, kMostPuddleSteps> m_steps;
    unsigned m_count = 0;
};
