#pragma once

namespace client_glue_checks
{
constexpr unsigned char kGlueCodeFiller = 0xCC;

struct GameStateCode
{
    uintptr_t base = kInitializeGameTestsInitialised;
    std::vector<unsigned char> bytes;

    GameStateCode() : bytes(kDestroyGameClearsInitialised + 0x10 - kInitializeGameTestsInitialised, kGlueCodeFiller)
    {
        Write(kInitializeGameTestsInitialised, {0x38, 0x1D, 0x92, 0x07, 0xBD, 0x00});
        Write(kInitializeGameSetsInitialised, {0xC6, 0x05, 0x92, 0x07, 0xBD, 0x00, 0x01});
        Write(kDestroyGameClearsInitialised, {0x88, 0x1D, 0x92, 0x07, 0xBD, 0x00});
    }
    ClientCodeView View() const { return {base, bytes.data(), bytes.size()}; }
    void Write(uintptr_t address, std::initializer_list<unsigned char> code)
    {
        std::copy(code.begin(), code.end(), bytes.begin() + (address - base));
    }
};

void CheckGlueScreensFollowTheGameInitialisedByte()
{
    const GameStateCode stock;
    GameStateCode otherByte;
    otherByte.Write(kInitializeGameSetsInitialised + 2, {0x93});
    GameStateCode otherClear;
    otherClear.Write(kDestroyGameClearsInitialised, {0x89});
    Check(engine::GlueScreensReadable(stock.View()) && !engine::GlueScreensReadable(otherByte.View()) &&
              !engine::GlueScreensReadable(otherClear.View()),
          "the login and character screens are told by the game initialised byte 0xBD0792, which the 12340 client "
          "sets on entering the world (0x528027) and clears on leaving it (0x528C4B); other code there turns the "
          "screen pass off");
}
}
