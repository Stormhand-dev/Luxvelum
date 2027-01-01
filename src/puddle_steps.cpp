#include "puddle_steps.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kHumanHeight = 2.0f;
constexpr float kSmallestScale = 0.4f;
constexpr float kLargestScale = 2.0f;
constexpr float kShortestStride = 1.1f;
constexpr float kLongestStride = 2.3f;
constexpr float kStrideFromSpeed = 0.17f;
constexpr float kStrideAtRest = 0.9f;
constexpr float kFootBesideTheMiddle = 0.17f;
constexpr float kRunningSpeed = 7.0f;
constexpr float kWalkingStrength = 0.45f;
constexpr float kLandingStrength = 1.7f;
constexpr float kFarthestInAFrame = 5.0f;
constexpr double kForgottenAfterSeconds = 1.0;
constexpr double kFootfallsTellTheStepsSeconds = 2.0;
constexpr float kGoldenTurn = 0.618034f;

float ScaleOf(const Walker& walker)
{
    return std::clamp(walker.height / kHumanHeight, kSmallestScale, kLargestScale);
}
}

void PuddleSteps::Clear()
{
    m_tracks.clear();
    m_steps = {};
}

PuddleSteps::Track& PuddleSteps::TrackOf(const Walker& walker, double seconds, bool& created)
{
    const auto known = std::find_if(m_tracks.begin(), m_tracks.end(),
                                    [&](const Track& track) { return track.guid == walker.guid; });
    created = known == m_tracks.end();
    if (!created)
        return *known;
    Track track;
    track.guid = walker.guid;
    std::copy_n(walker.position, 3, track.position);
    track.airborne = walker.airborne;
    track.seenAt = seconds;
    m_tracks.push_back(track);
    return m_tracks.back();
}

void PuddleSteps::PutBeside(const Walker& walker, const Track& track, float side, float strength, double seconds,
                            const PuddleDepthQuery& depth)
{
    const float beside = side * kFootBesideTheMiddle * track.scale;
    const float foot[3] = {walker.position[0] - track.direction[1] * beside,
                           walker.position[1] + track.direction[0] * beside, walker.position[2]};
    Put(track, foot, strength, 1.0f, seconds, depth);
}

void PuddleSteps::Put(const Track& track, const float* foot, float strength, float drops, double seconds,
                      const PuddleDepthQuery& depth)
{
    const float deep = depth(foot);
    if (deep < kShallowestPuddle)
        return;
    PuddleStep& step = m_steps[m_count % kMostPuddleSteps];
    std::copy_n(foot, 3, step.position);
    std::copy_n(track.direction, 2, step.direction);
    step.strength = strength * deep * track.scale;
    step.turn = m_count * kGoldenTurn - std::floor(m_count * kGoldenTurn);
    step.drops = drops;
    step.seconds = seconds;
    ++m_count;
}

void PuddleSteps::Footfall(uint64_t guid, const float* foot, bool sprayed, double seconds,
                           const PuddleDepthQuery& depth)
{
    const auto known =
        std::find_if(m_tracks.begin(), m_tracks.end(), [&](const Track& track) { return track.guid == guid; });
    if (known == m_tracks.end())
        return;
    known->footfallAt = seconds;
    const float place[3] = {foot[0], foot[1], known->position[2]};
    Put(*known, place, std::max(known->strength, kWalkingStrength), sprayed ? 0.0f : 1.0f, seconds, depth);
}

void PuddleSteps::Follow(const WalkerFrame& walkers, double seconds, const PuddleDepthQuery& depth)
{
    for (uint32_t i = 0; i < walkers.count; ++i)
    {
        const Walker& walker = walkers.walkers[i];
        bool created = false;
        Track& track = TrackOf(walker, seconds, created);
        if (created)
            continue;
        const double passed = seconds - track.seenAt;
        const float moved[2] = {walker.position[0] - track.position[0], walker.position[1] - track.position[1]};
        const float distance = std::hypot(moved[0], moved[1]);
        const bool landed = track.airborne && !walker.airborne;
        std::copy_n(walker.position, 3, track.position);
        track.airborne = walker.airborne;
        track.seenAt = seconds;
        track.scale = ScaleOf(walker);
        if (distance > kFarthestInAFrame || passed <= 0.0)
        {
            track.travelled = 0.0f;
            continue;
        }
        const bool moving = distance > 1.0e-4f;
        track.direction[0] = moving ? moved[0] / distance : 1.0f;
        track.direction[1] = moving ? moved[1] / distance : 0.0f;
        if (landed)
        {
            PutBeside(walker, track, 0.0f, kLandingStrength, seconds, depth);
            track.travelled = 0.0f;
            continue;
        }
        if (walker.airborne || !moving)
            continue;
        const float speed = static_cast<float>(distance / passed);
        const float stride = std::clamp(kStrideAtRest + kStrideFromSpeed * speed, kShortestStride, kLongestStride) *
                             track.scale;
        track.strength = kWalkingStrength + (1.0f - kWalkingStrength) * std::min(speed / kRunningSpeed, 1.0f);
        if (seconds - track.footfallAt < kFootfallsTellTheStepsSeconds)
            continue;
        track.travelled += distance;
        if (track.travelled < stride)
            continue;
        track.travelled = std::fmod(track.travelled, stride);
        track.side = -track.side;
        PutBeside(walker, track, track.side, track.strength, seconds, depth);
    }
    m_tracks.erase(std::remove_if(m_tracks.begin(), m_tracks.end(),
                                  [&](const Track& track) { return seconds - track.seenAt > kForgottenAfterSeconds; }),
                   m_tracks.end());
}

bool PuddleSteps::AnyLive(double seconds) const
{
    return std::any_of(m_steps.begin(), m_steps.end(),
                       [&](const PuddleStep& step) { return seconds - step.seconds < kPuddleStepSeconds; });
}
