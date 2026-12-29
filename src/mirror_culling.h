#pragma once

#include "call_site.h"

constexpr int kMirrorCullSiteCount = 23;
extern const CallSite kMirrorCullSites[kMirrorCullSiteCount];

void ReflectBoxInWater(const float* box, float waterHeight, float (&reflected)[6]);
void ReflectSphereInWater(const float* sphere, float waterHeight, float (&reflected)[4]);

void KeepWhatTheWaterReflects(bool keep, float waterHeight);
unsigned TakeKeptForTheMirror();
