#pragma once

#include "call_site.h"
#include "mirror_sight.h"

constexpr int kMirrorClipSiteCount = 10;
extern const CallSite kMirrorClipSites[kMirrorClipSiteCount];

struct MirrorClippingStats
{
    unsigned groups = 0;
    unsigned groupsDrawn = 0;
    unsigned batches = 0;
    unsigned batchesDrawn = 0;
    unsigned chunks = 0;
    unsigned chunksDrawn = 0;
    unsigned models = 0;
    unsigned modelsDrawn = 0;
    unsigned chunksOnlyMirrored = 0;
    unsigned modelsOnlyMirrored = 0;
};

bool MirrorClippingLayoutMatches();
void ClipToTheMirror(const MirrorSight& sight);
void ClipGroundToTheCamera(const MirrorSight& sight);
void StopClipping();
bool HiddenFromTheMirror(const float* localBox);
const std::vector<uint32_t>& ModelsInTheMirror(const MirrorSight& sight, const void* elements,
                                               const uint32_t* indices, uint32_t count);
const std::vector<uint32_t>& ModelsInView(const MirrorSight& sight, const void* elements, const uint32_t* indices,
                                          uint32_t count);
MirrorClippingStats TakeMirrorClippingStats();
