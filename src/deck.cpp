// The Steam Deck profile (branch `deck`): optimisations measured on a Steam Deck under Proton, kept apart from the
// defaults every other PC gets. Each one changes how the game reaches the same picture (waits, decoder bookkeeping),
// never the picture; each is an environment default, so a switch set by the player or a test script still wins,
// and each has its own switch for A/B tests. Measurements and the method: DECK.md.
//
// settings.ini deck=auto|on|off (default auto); FM3_DECK=0|1 overrides it.
//   auto: on under Wine/Proton on a Steam Deck APU (CPU "AMD Custom APU 0405", LCD, or "0932", OLED).
//
// What it sets (each skipped when already in the environment):
//   REGPU_WINE_WAITS=1   short sleeps and timed waits without wineserver timers (thirdparty/ReGPU
//                        include/regpu/wine_wait.h): vblank ticks, command processor idle, frame limiter, ring waits.
//   FM3_XMA_REUSE=1      XMA decoders reset in place instead of a new FFmpeg codec per stream restart
//                        (src/audio/xma.cpp).
#include "deck.h"

#include "log.h"
#include "settings.h"

#include <intrin.h>
#include <windows.h>

#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
bool g_deck = false;

std::string CpuBrand()
{
    int regs[4]{};
    char brand[49]{};
    __cpuid(regs, int(0x80000000));
    if (unsigned(regs[0]) < 0x80000004u)
        return {};
    for (int i = 0; i < 3; i++)
    {
        __cpuid(regs, int(0x80000002 + i));
        memcpy(brand + i * 16, regs, 16);
    }
    std::string s(brand);
    while (!s.empty() && s.back() == ' ')
        s.pop_back();
    return s;
}

bool OnWine()
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    return ntdll && GetProcAddress(ntdll, "wine_get_version");
}

void Default(const char* name, const char* value)
{
    if (!getenv(name))
        _putenv_s(name, value);
}
} // namespace

bool DeckProfile()
{
    return g_deck;
}

void DeckProfileInit()
{
    const std::string cpu = CpuBrand();
    const bool wine = OnWine();
    const bool deckApu = cpu.find("AMD Custom APU 0405") != std::string::npos || cpu.find("AMD Custom APU 0932") != std::string::npos;
    std::string mode = GetSettings().Extra("deck");
    if (const char* v = getenv("FM3_DECK"); v && *v)
        mode = strcmp(v, "0") == 0 ? "off" : "on";
    if (mode != "on" && mode != "off")
        mode = "auto";
    g_deck = mode == "on" || (mode == "auto" && wine && deckApu);
    Log("deck: Steam Deck profile %s (deck=%s; CPU \"%s\", %s)", g_deck ? "on" : "off", mode.c_str(), cpu.c_str(),
        wine ? "under Wine/Proton" : "not under Wine");
    if (!g_deck)
        return;
    Default("REGPU_WINE_WAITS", "1");
    Default("FM3_XMA_REUSE", "1");
    Log("deck: REGPU_WINE_WAITS=%s FM3_XMA_REUSE=%s", getenv("REGPU_WINE_WAITS"), getenv("FM3_XMA_REUSE"));
}
