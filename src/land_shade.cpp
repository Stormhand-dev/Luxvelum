#include "land_shade.h"

#include "cloud_cover.h"

#include <algorithm>

namespace
{
constexpr float kRainThatHidesTheSun = 0.3f;
constexpr float kLowestShadingLight = 0.05f;
constexpr float kDarkestHillShade = 0.3f;
constexpr float kDarkestCloudShade = 0.45f;
}

LandShadeLook LandShade::LookFor(const FrameInputs& in, const Config& cfg, const float* toLight, float rain,
                                 double seconds, uintptr_t land, FarShadow::HeightQuery height)
{
    LandShadeLook look;
    if (toLight[2] < kLowestShadingLight)
        return look;
    std::copy_n(toLight, 3, look.toLight);
    look.seconds = seconds;
    look.cloudShade = kDarkestCloudShade * cfg.cloudShadows * SunThroughTheDay(in.dayFraction) *
                      (1.0f - std::clamp(rain / kRainThatHidesTheSun, 0.0f, 1.0f));
    if (land && height && cfg.mountainShadows > 0.0f)
    {
        m_hills.Update(land, in.camPos, toLight, height);
        look.hills = &m_hills;
        look.hillShade = m_hills.ReachesTheView() ? kDarkestHillShade * cfg.mountainShadows : 0.0f;
    }
    return look;
}
