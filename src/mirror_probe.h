#pragma once

#include <vector>

enum class MirrorProbeMode
{
    Whole,
    WithoutThingsKept,
    WithoutModels,
    WithoutBuildings,
    WithoutGround,
    NothingDrawn,
    Off,
};

constexpr int kMirrorProbeModes = 7;

struct MirrorProbeFrame
{
    double frame = 0.0;
    double world = 0.0;
    double mirror = 0.0;
    double present = 0.0;
    double draws = 0.0;
    double mirroredDraws = 0.0;
    double mirroredTriangles = 0.0;
};

class MirrorProbe
{
public:
    void Start();
    bool Running() const { return m_mode >= 0; }
    MirrorProbeMode Mode() const { return Running() ? static_cast<MirrorProbeMode>(m_mode) : MirrorProbeMode::Whole; }
    bool Advance(double seconds, const MirrorProbeFrame& frame);
    MirrorProbeFrame Median(MirrorProbeMode mode) const;
    unsigned Frames(MirrorProbeMode mode) const;

private:
    int m_mode = -1;
    double m_modeBegan = -1.0;
    std::vector<MirrorProbeFrame> m_frames[kMirrorProbeModes];
};

const char* MirrorProbeModeName(MirrorProbeMode mode);
MirrorProbe& GlobalMirrorProbe();

struct FrameWork
{
    double presentSeconds = 0.0;
    unsigned draws = 0;
    unsigned mirroredDraws = 0;
    unsigned long long mirroredTriangles = 0;
};

FrameWork& GlobalFrameWork();
