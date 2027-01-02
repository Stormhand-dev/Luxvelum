#include "gpu_parts.h"

#include "gpu_timing.h"

#include <array>

namespace
{
constexpr const char* kNames[kGpuParts] = {
    "fog march",
    "fog history",
    "silhouettes marked",
    "fog on pixels with a match",
    "fog on pixels without one",
    "fog on the near side with a match",
    "fog on the near side without one",
    "fog on the far side with a match",
    "fog on the far side without one",
    "late god rays",
    "water copies",
    "waves",
    "water shading",
    "colour grading",
};

bool g_wanted = false;

GpuTimer* Timers()
{
    static std::array<GpuTimer, kGpuParts> timers = {
        GpuTimer(kNames[0]),  GpuTimer(kNames[1]),  GpuTimer(kNames[2]),  GpuTimer(kNames[3]),  GpuTimer(kNames[4]),
        GpuTimer(kNames[5]),  GpuTimer(kNames[6]),  GpuTimer(kNames[7]),  GpuTimer(kNames[8]),  GpuTimer(kNames[9]),
        GpuTimer(kNames[10]), GpuTimer(kNames[11]), GpuTimer(kNames[12]), GpuTimer(kNames[13]),
    };
    return timers.data();
}

GpuTimer& TimerOf(GpuPart part)
{
    return Timers()[static_cast<int>(part)];
}
}

const char* GpuPartName(GpuPart part)
{
    return kNames[static_cast<int>(part)];
}

void TimeTheGpuParts(bool wanted)
{
    g_wanted = wanted;
}

float TakeMedianOfGpuPart(GpuPart part)
{
    return TimerOf(part).TakeInterval().medianMs;
}

void ReleaseGpuParts()
{
    for (int part = 0; part < kGpuParts; ++part)
        Timers()[part].Release();
}

GpuPartClock::GpuPartClock(IDirect3DDevice9* dev, GpuPart part) : m_part(part), m_timed(g_wanted)
{
    if (m_timed)
        TimerOf(part).Begin(dev);
}

GpuPartClock::~GpuPartClock()
{
    if (m_timed)
        TimerOf(m_part).End();
}
