#include "client_glue.h"

#include <windows.h>

namespace
{
const ClientCodeGuard kInitializeGameTests = {
    "game initialisation test", kInitializeGameTestsInitialised, 6, {0x38, 0x1D, 0x92, 0x07, 0xBD, 0x00}};
const ClientCodeGuard kInitializeGameSets = {
    "game initialisation set", kInitializeGameSetsInitialised, 7, {0xC6, 0x05, 0x92, 0x07, 0xBD, 0x00, 0x01}};
const ClientCodeGuard kDestroyGameClears = {
    "game destruction clear", kDestroyGameClearsInitialised, 6, {0x88, 0x1D, 0x92, 0x07, 0xBD, 0x00}};

bool GameInitialised()
{
    return *reinterpret_cast<const volatile uint8_t*>(kGameInitialised) != 0;
}
}

namespace engine
{
bool GlueScreensReadable(const ClientCodeView& code)
{
    return ClientGuardMatches(code, kInitializeGameTests) && ClientGuardMatches(code, kInitializeGameSets) &&
           ClientGuardMatches(code, kDestroyGameClears);
}

bool OnGlueScreens()
{
    __try
    {
        return !GameInitialised();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}
}
