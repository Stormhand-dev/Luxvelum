#pragma once

#include <cstdint>

struct CallSite
{
    uintptr_t site;
    uintptr_t originalTarget;
    const void* thunk;
};
