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
//   REGPU_VK_NO_MSAA_GENERAL=1  multisampled EDRAM colour surfaces in the optimal layouts, not GENERAL. GENERAL was
//                        made the default for AMD's Windows driver, which decompressed the whole surface at every
//                        resolve (9800X3D iGPU: 22 -> 56 fps). RADV doesn't, and in GENERAL it can't fast-clear: the
//                        main scene's clear after each resolve cost 0.66 ms of the Deck's ~9.8 ms GPU frame, 0.23 ms
//                        in the optimal layout. Deck race: +4.3%; grid picture the same (15 isolated pixels of 518,400
//                        outside the crowd, as between two boots).
//   frame cap 120        when settings.ini asks for more (max_fps 121-360) and FM3_MAX_FPS isn't set: in memory only,
//                        settings.ini keeps its value. The Deck's screen shows 90 frames a second at most (OLED; LCD
//                        60), so frames past 120 are never seen; at a cap of 144 or less ReGPU's vblank ticks at twice
//                        the cap instead of 720 Hz and its command processor sleeps when idle (src/gpu_host.cpp),
//                        CPU work that the Deck pays for in GPU clock. Race: 93.2 -> 100.7 fps (+8%), p99 16.3 ->
//                        13.2 ms; the race never reached 120.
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
constexpr uint32_t kDeckMaxFps = 120;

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
    Default("REGPU_VK_NO_MSAA_GENERAL", "1");
    if (Settings& st = GetSettings(); st.maxFps > kDeckMaxFps && !getenv("FM3_MAX_FPS"))
    {
        Log("deck: frame cap %u -> %u (the screen shows 90 at most; settings.ini unchanged)", st.maxFps, kDeckMaxFps);
        st.maxFps = kDeckMaxFps;
    }
    Log("deck: REGPU_WINE_WAITS=%s FM3_XMA_REUSE=%s REGPU_VK_NO_MSAA_GENERAL=%s", getenv("REGPU_WINE_WAITS"), getenv("FM3_XMA_REUSE"),
        getenv("REGPU_VK_NO_MSAA_GENERAL"));
}
