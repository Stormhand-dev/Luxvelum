#pragma once

#include "config.h"

#include <vector>

struct CostStage
{
    const char* name;
    void (*change)(Config& config);
    bool switchedOff;
};

constexpr int kCostStages = 16;
extern const CostStage kCostStage[kCostStages];

struct CostFrame
{
    double frame = 0.0;
    double world = 0.0;
    double mirror = 0.0;
    double present = 0.0;
    double draws = 0.0;
    double mirroredDraws = 0.0;
};

enum class CostStep
{
    Idle,
    Settling,
    MeasuringBegins,
    Measuring,
    StageEnds,
};

class CostProbe
{
public:
    void Start();
    bool Running() const { return m_stage >= 0; }
    int Stage() const { return m_stage; }
    CostStep Advance(double seconds, const CostFrame& frame);
    bool Finished() const { return m_finished; }
    CostFrame Median(int stage) const;
    unsigned Frames(int stage) const { return static_cast<unsigned>(m_frames[stage].size()); }

private:
    int m_stage = -1;
    bool m_finished = false;
    bool m_measuring = false;
    double m_stageBegan = -1.0;
    std::vector<CostFrame> m_frames[kCostStages];
};

CostProbe& GlobalCostProbe();

struct FrameWork
{
    double presentSeconds = 0.0;
    unsigned draws = 0;
    unsigned mirroredDraws = 0;
};

FrameWork& GlobalFrameWork();
