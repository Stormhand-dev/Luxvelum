#pragma once

#include <d3d9.h>

enum class GpuPart
{
    March,
    FogHistory,
    SilhouetteMarks,
    MatchedComposite,
    MarchedComposite,
    MatchedNearSide,
    MarchedNearSide,
    MatchedFarSide,
    MarchedFarSide,
    GodRays,
    WaterCopies,
    WaterWaves,
    WaterShading,
    Grading,
};

constexpr int kGpuParts = 14;

const char* GpuPartName(GpuPart part);
void TimeTheGpuParts(bool wanted);
float TakeMedianOfGpuPart(GpuPart part);
void ReleaseGpuParts();

class GpuPartClock
{
public:
    GpuPartClock(IDirect3DDevice9* dev, GpuPart part);
    ~GpuPartClock();
    GpuPartClock(const GpuPartClock&) = delete;
    GpuPartClock& operator=(const GpuPartClock&) = delete;

private:
    GpuPart m_part;
    bool m_timed;
};
