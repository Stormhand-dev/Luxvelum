#pragma once

#include "call_site.h"

#include <cstdint>

constexpr int kFootstepSiteCount = 5;
extern const CallSite kFootstepSites[kFootstepSiteCount];

struct FootstepListener
{
    bool (*inPuddle)(const float* foot) = nullptr;
    void (*footfall)(uint64_t guid, const float* foot, bool sprayed) = nullptr;
};

namespace engine
{
bool FootstepLayoutMatches();
void ListenToTheFootsteps(const FootstepListener& listener);
}
