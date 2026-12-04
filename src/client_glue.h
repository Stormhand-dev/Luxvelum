#pragma once

#include "client_code.h"

#include <cstdint>

constexpr uintptr_t kGameInitialised = 0x00BD0792;
constexpr uintptr_t kInitializeGameTestsInitialised = 0x00528019;
constexpr uintptr_t kInitializeGameSetsInitialised = 0x00528027;
constexpr uintptr_t kDestroyGameClearsInitialised = 0x00528C4B;

namespace engine
{
bool GlueScreensReadable(const ClientCodeView& code);
bool OnGlueScreens();
}
