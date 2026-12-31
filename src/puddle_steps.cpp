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
constexpr float kShallowestPuddle = 0.2f;
constexpr double kForgottenAfterSeconds = 1.0;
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

void PuddleSteps::Put(const Walker& walker, const float (&direction)[2], float side, float strength, double seconds,
                      const PuddleDepthQuery& depth)
{
    const float beside = side * kFootBesideTheMiddle * ScaleOf(walker);
    const float foot[3] = {walker.position[0] - direction[1] * beside, walker.position[1] + direction[0] * beside,
                           walker.position[2]};
    const float deep = depth(foot);
    if (deep < kShallowestPuddle)
        return;
    PuddleStep& step = m_steps[m_count % kMostPuddleSteps];
    std::copy_n(foot, 3, step.position);
    step.direction[0] = direction[0];
    step.direction[1] = direction[1];
    step.strength = strength * deep * ScaleOf(walker);
    step.turn = m_count * kGoldenTurn - std::floor(m_count * kGoldenTurn);
    step.seconds = seconds;
    ++m_count;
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
        if (distance > kFarthestInAFrame || passed <= 0.0)
        {
            track.travelled = 0.0f;
            continue;
        }
        const bool moving = distance > 1.0e-4f;
        const float direction[2] = {moving ? moved[0] / distance : 1.0f, moving ? moved[1] / distance : 0.0f};
        if (landed)
        {
            Put(walker, direction, 0.0f, kLandingStrength, seconds, depth);
            track.travelled = 0.0f;
            continue;
        }
        if (walker.airborne || !moving)
            continue;
        const float speed = static_cast<float>(distance / passed);
        const float stride = std::clamp(kStrideAtRest + kStrideFromSpeed * speed, kShortestStride, kLongestStride) *
                             ScaleOf(walker);
        track.travelled += distance;
        if (track.travelled < stride)
            continue;
        track.travelled = std::fmod(track.travelled, stride);
        track.side = -track.side;
        const float hurry = std::min(speed / kRunningSpeed, 1.0f);
        Put(walker, direction, track.side, kWalkingStrength + (1.0f - kWalkingStrength) * hurry, seconds, depth);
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
