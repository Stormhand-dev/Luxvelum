#include "cost_probe.h"

#include <algorithm>

namespace
{
constexpr double kSecondsToSettle = 1.2;
constexpr double kSecondsMeasured = 2.8;

using FrameValue = double CostFrame::*;

constexpr FrameValue kFrameValues[] = {
    &CostFrame::frame,   &CostFrame::world, &CostFrame::mirror,
    &CostFrame::present, &CostFrame::draws, &CostFrame::mirroredDraws,
};

double MedianOf(const std::vector<CostFrame>& frames, FrameValue value)
{
    if (frames.empty())
        return 0.0;
    std::vector<double> values;
    values.reserve(frames.size());
    for (const CostFrame& frame : frames)
        values.push_back(frame.*value);
    const auto middle = values.begin() + static_cast<ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

void LeaveAlone(Config&) {}
}

const CostStage kCostStage[kCostStages] = {
    {"everything on", &LeaveAlone, false},
    {"without mirrored reflections", [](Config& c) { c.waterMirror = 0.0f; }, false},
    {"without modern water", [](Config& c) { c.water = false; }, false},
    {"without local lights", [](Config& c) { c.localLights = false; }, false},
    {"without torches on the ground", [](Config& c) { c.terrainLights = false; }, false},
    {"without shadows in the fog", [](Config& c) { c.fogShadows = 0.0f; }, false},
    {"without local fog banks", [](Config& c) { c.fogVolumes = 0.0f; }, false},
    {"without fog noise",
     [](Config& c) {
         c.noiseAmount = 0.0f;
         c.classicNoise = false;
     },
     false},
    {"without god rays", [](Config& c) { c.godRays = 0.0f; }, false},
    {"without fog on see-through things", [](Config& c) { c.transparentFog = false; }, false},
    {"without soft particles", [](Config& c) { c.softParticles = 0.0f; }, false},
    {"without colour grading", [](Config& c) { c.colorGrading = 0.0f; }, false},
    {"without grass wind", [](Config& c) { c.grassWind = false; }, false},
    {"without wet ground", [](Config& c) { c.wetGround = 0.0f; }, false},
    {"without Luxvelum", &LeaveAlone, true},
    {"everything on again", &LeaveAlone, false},
};

void CostProbe::Start()
{
    for (std::vector<CostFrame>& frames : m_frames)
        frames.clear();
    m_stage = 0;
    m_finished = false;
    m_measuring = false;
    m_stageBegan = -1.0;
}

CostStep CostProbe::Advance(double seconds, const CostFrame& frame)
{
    if (!Running())
        return CostStep::Idle;
    if (m_stageBegan < 0.0)
        m_stageBegan = seconds;
    const double elapsed = seconds - m_stageBegan;
    if (elapsed < kSecondsToSettle)
        return CostStep::Settling;
    const bool begins = !m_measuring;
    m_measuring = true;
    if (!begins)
        m_frames[m_stage].push_back(frame);
    if (elapsed < kSecondsToSettle + kSecondsMeasured)
        return begins ? CostStep::MeasuringBegins : CostStep::Measuring;
    m_stageBegan = seconds;
    m_measuring = false;
    m_finished = ++m_stage == kCostStages;
    if (m_finished)
        m_stage = -1;
    return CostStep::StageEnds;
}

CostFrame CostProbe::Median(int stage) const
{
    CostFrame median;
    for (const FrameValue value : kFrameValues)
        median.*value = MedianOf(m_frames[stage], value);
    return median;
}

CostProbe& GlobalCostProbe()
{
    static CostProbe probe;
    return probe;
}

FrameWork& GlobalFrameWork()
{
    static FrameWork work;
    return work;
}
