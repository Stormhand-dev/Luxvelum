#pragma once

#include "world_image.h"

constexpr float kContrastPerUnit = 0.005f;
constexpr float kSaturationPerUnit = 0.01f;

struct ZonePicture
{
    float contrast = 1.0f;
    float saturation = 1.0f;
};

inline ZonePicture ZonePictureFrom(float contrastUnits, float saturationUnits, float strength)
{
    ZonePicture picture;
    picture.contrast = 1.0f + kContrastPerUnit * contrastUnits * strength;
    picture.saturation = 1.0f + kSaturationPerUnit * saturationUnits * strength;
    return picture;
}

inline bool IsNeutral(const ZonePicture& picture)
{
    return picture.contrast == 1.0f && picture.saturation == 1.0f;
}

inline WorldImageAdjustment WithZoneContrast(WorldImageAdjustment image, const ZonePicture& picture)
{
    image.contrast *= picture.contrast;
    return image;
}
