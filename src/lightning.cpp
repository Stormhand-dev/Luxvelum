#include "lightning.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace
{
constexpr float kLongestStep = 0.1f;
constexpr int kMostNodes = 800;
constexpr int kMostChildren = 4;
constexpr int kStepsPerFrame = 5;
constexpr float kBoltTop = 12000.0f;
constexpr float kSegment = 20.0f;
constexpr float kFullTurn = 6.2831853f;
constexpr uint32_t kSeedFactor = 1664525u;
constexpr uint32_t kSeedIncrement = 1013904223u;
constexpr int kDiscardedSeedBits = 8;
constexpr uint32_t kRandomSteps = 1u << 16;

struct Range
{
    float low;
    float high;
};

constexpr Range kWaitInThunder = {0.3f, 1.6f};
constexpr Range kWaitInHeavyRain = {18.0f, 55.0f};
constexpr Range kRiseSeconds = {0.2f, 0.2f};
constexpr Range kHoldSeconds = {0.2f, 0.25f};
constexpr Range kFallSeconds = {0.2f, 0.3f};
constexpr Range kFirstStrength = {0.2f, 0.3f};
constexpr Range kPeakStrength = {0.6f, 1.0f};
constexpr Range kScatter = {4000.0f, 5000.0f};
constexpr Range kNarrowing = {1.0f, 2.0f};
constexpr Range kHalfWidth = {20.0f, 50.0f};
}

StormStrength StormIn(uint32_t weather, float rainIntensity)
{
    if (!(rainIntensity > 0.0f))
        return StormStrength::None;
    if (weather == kThunderWeather)
        return StormStrength::Thunder;
    return rainIntensity > kLeastRainWithLightning ? StormStrength::HeavyRain : StormStrength::None;
}

float LightningStorm::Random(float low, float high)
{
    m_seed = m_seed * kSeedFactor + kSeedIncrement;
    const uint32_t step = (m_seed >> kDiscardedSeedBits) % (kRandomSteps + 1u);
    return low + (high - low) * static_cast<float>(step) / kRandomSteps;
}

void LightningStorm::Stop()
{
    m_phase = Phase::Waiting;
    m_wait = -1.0f;
    m_flash = {};
    m_vertices.clear();
}

void LightningStorm::BeginBolt()
{
    m_scatter = Random(kScatter.low, kScatter.high);
    m_narrowing = Random(kNarrowing.low, kNarrowing.high);
    m_halfWidth = Random(kHalfWidth.low, kHalfWidth.high);
    m_rise = Random(kRiseSeconds.low, kRiseSeconds.high);
    m_hold = Random(kHoldSeconds.low, kHoldSeconds.high);
    m_fall = Random(kFallSeconds.low, kFallSeconds.high);
    m_firstStrength = Random(kFirstStrength.low, kFirstStrength.high);
    m_peakStrength = Random(kPeakStrength.low, kPeakStrength.high);
    const float angle = Random(0.0f, kFullTurn);
    m_direction[0] = std::cos(angle);
    m_direction[1] = std::sin(angle);
    m_nodes.clear();
    m_nodes.reserve(kMostNodes);
    m_nodes.push_back({-1, 0, 0.0f, kBoltTop, false});
    m_vertices.clear();
    m_grown = false;
    m_phase = Phase::Growing;
}

void LightningStorm::GrowStep()
{
    const float grown = static_cast<float>(m_nodes.size()) / kMostNodes;
    const float spread = 0.5f * m_scatter * (1.0f - std::pow(grown, m_narrowing));
    const float across = Random(-spread, spread);
    const float up = Random(-spread, spread);
    float nearest = FLT_MAX;
    int parent = 0;
    for (int i = 0; i < static_cast<int>(m_nodes.size()); ++i)
    {
        const Node& node = m_nodes[i];
        const float squared = (across - node.across) * (across - node.across) + (up - node.up) * (up - node.up);
        if (squared < nearest && node.children < kMostChildren)
        {
            nearest = squared;
            parent = i;
        }
    }
    const float distance = std::max(std::sqrt(nearest), FLT_MIN);
    const float share = std::min(distance, kSegment) / distance;
    Node& from = m_nodes[parent];
    ++from.children;
    const Node grownNode = {parent, 0, from.across + (across - from.across) * share,
                            from.up + (up - from.up) * share, false};
    m_nodes.push_back(grownNode);
    const bool landed = grownNode.across * grownNode.across + grownNode.up * grownNode.up < kSegment * kSegment;
    if (landed)
        for (int i = static_cast<int>(m_nodes.size()) - 1; i >= 0; i = m_nodes[i].parent)
            m_nodes[i].channel = true;
    m_grown = landed || m_nodes.size() >= kMostNodes;
}

void LightningStorm::BuildVertices()
{
    const float count = static_cast<float>(m_nodes.size());
    m_vertices.clear();
    m_vertices.reserve(6 * m_nodes.size());
    for (size_t i = 1; i < m_nodes.size(); ++i)
    {
        const Node& to = m_nodes[i];
        const Node& from = m_nodes[to.parent];
        const float length = std::max(std::hypot(to.across - from.across, to.up - from.up), FLT_MIN);
        const float along[2] = {(to.across - from.across) / length * m_halfWidth,
                                (to.up - from.up) / length * m_halfWidth};
        const float channel = to.channel ? 1.0f : 0.0f;
        const auto corner = [&](bool end, float side) {
            const Node& node = end ? to : from;
            const float reach = end ? 1.0f : -1.0f;
            return BoltVertex{node.across + along[0] * reach - along[1] * side,
                              node.up + along[1] * reach + along[0] * side, side,
                              end ? 1.0f + m_halfWidth / length : -m_halfWidth / length,
                              static_cast<float>(end ? i : static_cast<size_t>(to.parent)) / count, channel};
        };
        const BoltVertex quad[4] = {corner(false, -1.0f), corner(false, 1.0f), corner(true, -1.0f),
                                    corner(true, 1.0f)};
        for (int index : {0, 1, 2, 2, 1, 3})
            m_vertices.push_back(quad[index]);
    }
}

void LightningStorm::BeginStrike()
{
    BuildVertices();
    m_phase = Phase::Striking;
    m_time = 0.0f;
    m_flash = {};
    m_flash.direction[0] = m_direction[0];
    m_flash.direction[1] = m_direction[1];
    ++m_strikes;
}

void LightningStorm::Strike(float step)
{
    m_time += step;
    const float held = m_time - m_rise;
    const float falling = held - m_hold;
    if (falling >= m_fall)
    {
        Stop();
        return;
    }
    if (held < 0.0f)
        m_flash.strength = m_firstStrength * m_time / m_rise;
    else if (falling < 0.0f)
        m_flash.strength = m_firstStrength + (m_peakStrength - m_firstStrength) * held / m_hold;
    else
        m_flash.strength = m_peakStrength * (1.0f - falling / m_fall);
    m_flash.revealed = std::clamp(m_time / m_rise, 0.0f, 1.0f);
    m_flash.fade = std::clamp(1.0f - falling / m_fall, 0.0f, 1.0f);
}

void LightningStorm::Advance(double seconds, StormStrength storm)
{
    const float step = m_lastSeconds < 0.0
                           ? 0.0f
                           : std::clamp(static_cast<float>(seconds - m_lastSeconds), 0.0f, kLongestStep);
    m_lastSeconds = seconds;
    if (m_phase == Phase::Striking)
    {
        Strike(step);
        return;
    }
    if (storm == StormStrength::None)
    {
        Stop();
        return;
    }
    if (m_phase == Phase::Waiting)
    {
        const Range wait = storm == StormStrength::Thunder ? kWaitInThunder : kWaitInHeavyRain;
        if (m_wait < 0.0f)
            m_wait = Random(wait.low, wait.high);
        m_wait = std::min(m_wait, wait.high) - step;
        if (m_wait <= 0.0f)
            BeginBolt();
        return;
    }
    for (int i = 0; i < kStepsPerFrame && !m_grown; ++i)
        GrowStep();
    if (m_grown)
        BeginStrike();
}
