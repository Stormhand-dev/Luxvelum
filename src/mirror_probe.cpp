#include "mirror_probe.h"

#include <algorithm>

namespace
{
constexpr double kSecondsToSettle = 1.5;
constexpr double kSecondsMeasured = 4.0;

using FrameValue = double MirrorProbeFrame::*;

constexpr FrameValue kFrameValues[] = {
    &MirrorProbeFrame::frame,         &MirrorProbeFrame::world,
    &MirrorProbeFrame::mirror,        &MirrorProbeFrame::present,
    &MirrorProbeFrame::draws,         &MirrorProbeFrame::mirroredDraws,
    &MirrorProbeFrame::mirroredTriangles,
};

double MedianOf(const std::vector<MirrorProbeFrame>& frames, FrameValue value)
{
    if (frames.empty())
        return 0.0;
    std::vector<double> values;
    values.reserve(frames.size());
    for (const MirrorProbeFrame& frame : frames)
        values.push_back(frame.*value);
    const auto middle = values.begin() + static_cast<ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}
}

void MirrorProbe::Start()
{
    for (std::vector<MirrorProbeFrame>& frames : m_frames)
        frames.clear();
    m_mode = 0;
    m_modeBegan = -1.0;
}

bool MirrorProbe::Advance(double seconds, const MirrorProbeFrame& frame)
{
    if (!Running())
        return false;
    if (m_modeBegan < 0.0)
        m_modeBegan = seconds;
    const double elapsed = seconds - m_modeBegan;
    if (elapsed >= kSecondsToSettle)
        m_frames[m_mode].push_back(frame);
    if (elapsed < kSecondsToSettle + kSecondsMeasured)
        return false;
    m_modeBegan = seconds;
    if (++m_mode < kMirrorProbeModes)
        return false;
    m_mode = -1;
    return true;
}

MirrorProbeFrame MirrorProbe::Median(MirrorProbeMode mode) const
{
    MirrorProbeFrame median;
    for (const FrameValue value : kFrameValues)
        median.*value = MedianOf(m_frames[static_cast<int>(mode)], value);
    return median;
}

unsigned MirrorProbe::Frames(MirrorProbeMode mode) const
{
    return static_cast<unsigned>(m_frames[static_cast<int>(mode)].size());
}

const char* MirrorProbeModeName(MirrorProbeMode mode)
{
    static const char* const kNames[kMirrorProbeModes] = {
        "whole mirror",       "nothing kept for it alone",  "without models", "without buildings", "without ground",
        "cleared, no draws", "off",
    };
    return kNames[static_cast<int>(mode)];
}

MirrorProbe& GlobalMirrorProbe()
{
    static MirrorProbe probe;
    return probe;
}

FrameWork& GlobalFrameWork()
{
    static FrameWork work;
    return work;
}
