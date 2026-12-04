// Native PlayStation and Nintendo controllers through SDL3 (see pads.h).
//
// One thread owns SDL: it opens the pads SDL's HIDAPI drivers find, keeps each one's state in the game's layout, and
// plays the rumble the game asked for. Everything else only reads that state (Read) or leaves a rumble request.
//
// What SDL is asked for:
//   - only its HIDAPI drivers (and its virtual pads, for FM3_PAD_TEST). XInput, raw input, Windows.Gaming.Input,
//     GameInput and DirectInput are off: Xbox pads are read by imports_xam.cpp through XInput as before, and wheels by
//     src/input/wheel through DirectInput, so SDL must not open either a second time. For the same reason a pad whose
//     type is not PlayStation, Switch or GameCube is left alone.
//   - the PS3 driver on (off by default on Windows): a DualShock 3 needs DsHidMini or Sony's sixaxis.sys installed,
//     without one Windows gives no program its input.
//   - Switch 2 pads: SDL's driver needs libusb (libusb-1.0.dll beside fm3.exe, loaded by SDL3.dll; tools/get-sdl3.ps1
//     builds SDL with it) and the pad on a USB cable with a WinUSB driver; Bluetooth is not supported by SDL yet.
//
// Mapping (SDL names buttons by position): south/east/west/north -> A/B/X/Y, so a Switch pad's B is the game's A, as
// through Steam Input. A GameCube pad goes by label instead (A, B, X, Y are the game's A, B, X, Y: its B is left of A,
// where SDL has "west"), so accept and back are where every GameCube game has them. The button icon sets of
// tools/glyphs follow the same rules.
//
// Test without hardware: FM3_PAD_TEST=ps5|ps4|ps3|switch|gamecube attaches an SDL virtual pad of that kind that presses
// each button and pushes each axis once, 4 s after start (FM3_PAD_TEST_AT=<seconds>); FM3_PAD_TRACE=1 logs every change
// of a pad's state.
#include "input/pads.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#include <windows.h>
#include <Xinput.h>

#include "log.h"
#include "settings.h"

#if FM3_SDL3
#include <SDL3/SDL.h>
#endif

bool VirtualPadOnlyInput(); // src/kernel/imports_xam.cpp: FM3_VIRTUAL_PAD_ONLY (automated boots)

namespace pads
{
namespace
{
std::mutex g_mutex;
bool g_used[kSlots] = {};
State g_state[kSlots];
std::string g_kind[kSlots];
uint32_t g_rumble[kSlots] = {}; // low | high << 16, as asked
std::atomic<bool> g_started{ false }, g_scanned{ false };

#if FM3_SDL3
bool Enabled()
{
    // (2026-12-04) automated boots don't open the player's PlayStation / Nintendo pads at all (SDL's HIDAPI drivers
    // take the device: its lightbar, rumble, player LEDs), so a game the player runs meanwhile keeps them to itself
    if (VirtualPadOnlyInput() && !getenv("FM3_PAD_TEST"))
        return false;
    std::string v = GetSettings().Extra("native_pads");
    if (const char* e = getenv("FM3_NATIVE_PADS"))
        v = e;
    return v != "0";
}

const char* KindOf(SDL_GamepadType type)
{
    switch (type)
    {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return "playstation";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return "switch";
    case SDL_GAMEPAD_TYPE_GAMECUBE:
        return "gamecube";
    default:
        return nullptr;
    }
}

int16_t Flip(Sint16 v) { return v == -32768 ? int16_t(32767) : int16_t(-v); } // SDL's sticks are positive down

State Map(SDL_Gamepad* g, bool gamecube)
{
    State s;
    auto on = [&](SDL_GamepadButton b, uint16_t bit) {
        if (SDL_GetGamepadButton(g, b))
            s.buttons |= bit;
    };
    on(SDL_GAMEPAD_BUTTON_SOUTH, XINPUT_GAMEPAD_A);
    on(gamecube ? SDL_GAMEPAD_BUTTON_WEST : SDL_GAMEPAD_BUTTON_EAST, XINPUT_GAMEPAD_B);
    on(gamecube ? SDL_GAMEPAD_BUTTON_EAST : SDL_GAMEPAD_BUTTON_WEST, XINPUT_GAMEPAD_X);
    on(SDL_GAMEPAD_BUTTON_NORTH, XINPUT_GAMEPAD_Y);
    on(SDL_GAMEPAD_BUTTON_BACK, XINPUT_GAMEPAD_BACK);
    on(SDL_GAMEPAD_BUTTON_START, XINPUT_GAMEPAD_START);
    on(SDL_GAMEPAD_BUTTON_LEFT_STICK, XINPUT_GAMEPAD_LEFT_THUMB);
    on(SDL_GAMEPAD_BUTTON_RIGHT_STICK, XINPUT_GAMEPAD_RIGHT_THUMB);
    on(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, XINPUT_GAMEPAD_LEFT_SHOULDER);
    on(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER);
    on(SDL_GAMEPAD_BUTTON_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP);
    on(SDL_GAMEPAD_BUTTON_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN);
    on(SDL_GAMEPAD_BUTTON_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT);
    on(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT);
    auto trigger = [&](SDL_GamepadAxis a) {
        const int v = SDL_GetGamepadAxis(g, a);
        return uint8_t(v <= 0 ? 0 : (v * 255 + 16383) / 32767);
    };
    s.leftTrigger = trigger(SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    s.rightTrigger = trigger(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    s.lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
    s.ly = Flip(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY));
    s.rx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX);
    s.ry = Flip(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY));
    return s;
}

struct Open
{
    SDL_Gamepad* pad = nullptr;
    SDL_JoystickID id = 0;
    bool gamecube = false;
    uint32_t rumbleSent = 0;
    Uint64 rumbleAt = 0;
};

// ---- FM3_PAD_TEST: an SDL virtual pad that presses everything once ---------------------------------------

struct TestPad
{
    SDL_Joystick* joy = nullptr;
    Uint64 start = 0;
    int step = -2; // (-1 = waiting, everything at rest)
};

void StartTestPad(TestPad& t)
{
    const char* kind = getenv("FM3_PAD_TEST");
    if (!kind || !*kind)
        return;
    struct Id { const char* name; Uint16 vendor, product; };
    static const Id ids[] = { { "ps5", 0x054C, 0x0CE6 }, { "ps4", 0x054C, 0x09CC }, { "ps3", 0x054C, 0x0268 },
        { "switch", 0x057E, 0x2009 }, { "gamecube", 0x057E, 0x0337 } };
    const Id* id = nullptr;
    for (const Id& i : ids)
        if (!strcmp(kind, i.name))
            id = &i;
    if (!id)
    {
        Log("pads: FM3_PAD_TEST=%s: use ps5, ps4, ps3, switch or gamecube", kind);
        return;
    }
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.vendor_id = id->vendor;
    d.product_id = id->product;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1; // virtual button n is SDL's gamepad button n
    d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    d.name = "FM3 test pad";
    const SDL_JoystickID jid = SDL_AttachVirtualJoystick(&d);
    t.joy = jid ? SDL_OpenJoystick(jid) : nullptr;
    t.start = SDL_GetTicks();
    Log("pads: test pad %s (%04X:%04X) %s", kind, id->vendor, id->product, t.joy ? "attached" : SDL_GetError());
}

// From 4 s on: each button for 300 ms, then each axis at +full and -full for 300 ms.
void RunTestPad(TestPad& t)
{
    if (!t.joy)
        return;
    static const char* const buttons[] = { "SOUTH", "EAST", "WEST", "NORTH", "BACK", "GUIDE", "START", "LEFT_STICK", "RIGHT_STICK",
        "LEFT_SHOULDER", "RIGHT_SHOULDER", "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT" };
    static const char* const axes[] = { "LEFTX", "LEFTY", "RIGHTX", "RIGHTY", "LEFT_TRIGGER", "RIGHT_TRIGGER" };
    const int nb = int(sizeof(buttons) / sizeof(buttons[0])), na = 6;
    static const Sint64 at = getenv("FM3_PAD_TEST_AT") ? Sint64(atof(getenv("FM3_PAD_TEST_AT")) * 1000) : 4000; // (seconds after start)
    const Sint64 ms = Sint64(SDL_GetTicks() - t.start) - at;
    const int step = ms < 0 ? -1 : int(ms / 300);
    if (step == t.step)
        return;
    // release what the last step held, then hold this step's
    for (int b = 0; b < nb; b++)
        SDL_SetJoystickVirtualButton(t.joy, b, false);
    for (int a = 0; a < na; a++)
        SDL_SetJoystickVirtualAxis(t.joy, a, a >= 4 ? Sint16(-32768) : Sint16(0)); // (a trigger's rest is the axis minimum)
    t.step = step;
    if (step < 0)
        return;
    if (step < nb)
    {
        SDL_SetJoystickVirtualButton(t.joy, step, true);
        Log("pads: test pad holds %s", buttons[step]);
    }
    else if (step < nb + na * 2)
    {
        const int a = (step - nb) / 2;
        const bool plus = (step - nb) % 2 == 0;
        SDL_SetJoystickVirtualAxis(t.joy, a, plus ? Sint16(32767) : Sint16(-32768));
        Log("pads: test pad pushes %s to %s", axes[a], plus ? "+full" : "-full");
    }
    else if (step == nb + na * 2)
        Log("pads: test pad done");
}

void Trace(int slot, const State& s)
{
    static const bool on = [] { const char* v = getenv("FM3_PAD_TRACE"); return v && *v && strcmp(v, "0") != 0; }();
    if (on)
        Log("pads: slot %d buttons %04X lt %3u rt %3u lx %6d ly %6d rx %6d ry %6d", slot, s.buttons, s.leftTrigger, s.rightTrigger, s.lx,
            s.ly, s.rx, s.ry);
}

void Run()
{
    // (delay-loaded: the game runs without the DLL, then without native pads)
    if (!LoadLibraryW(L"SDL3.dll"))
    {
        Log("pads: SDL3.dll is not beside fm3.exe: no native PlayStation / Nintendo pads");
        g_scanned = true;
        return;
    }
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); // as XInput pads: read whichever window is in front
    for (const char* off : { SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_GAMEINPUT,
             SDL_HINT_JOYSTICK_DIRECTINPUT, SDL_HINT_JOYSTICK_HIDAPI_XBOX })
        SDL_SetHint(off, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS3, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS3_SIXAXIS_DRIVER, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD))
    {
        Log("pads: SDL could not start (%s): no native pads", SDL_GetError());
        g_scanned = true;
        return;
    }
    const int v = SDL_GetVersion();
    Log("pads: native controllers through SDL %d.%d.%d; libusb (Switch 2 pads over USB) %s", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v),
        SDL_VERSIONNUM_MICRO(v), GetModuleHandleW(L"libusb-1.0.dll") ? "loaded" : "not loaded");

    Open open[kSlots];
    TestPad test;
    StartTestPad(test);

    auto add = [&](SDL_JoystickID id) {
        for (const Open& o : open)
            if (o.pad && o.id == id)
                return;
        SDL_Gamepad* g = SDL_OpenGamepad(id);
        if (!g)
            return;
        const char* name = SDL_GetGamepadName(g);
        const SDL_GamepadType type = SDL_GetRealGamepadType(g);
        const char* kind = KindOf(type);
        int slot = -1;
        for (int i = 0; kind && i < kSlots && slot < 0; i++)
            if (!open[i].pad)
                slot = i;
        if (slot < 0)
        {
            Log("pads: %s (%04X:%04X) left alone: %s", name ? name : "pad", SDL_GetGamepadVendor(g), SDL_GetGamepadProduct(g),
                kind ? "four pads are in use already" : "not a PlayStation, Switch or GameCube pad");
            SDL_CloseGamepad(g);
            return;
        }
        open[slot] = { g, id, type == SDL_GAMEPAD_TYPE_GAMECUBE, 0, 0 };
        SDL_SetGamepadPlayerIndex(g, slot); // (the pad's player lights)
        {
            std::lock_guard lock(g_mutex);
            g_used[slot] = true;
            g_state[slot] = {};
            g_kind[slot] = kind;
            g_rumble[slot] = 0;
        }
        Log("pads: slot %d: %s (%04X:%04X, %s icons)", slot, name ? name : "pad", SDL_GetGamepadVendor(g), SDL_GetGamepadProduct(g), kind);
    };
    auto remove = [&](SDL_JoystickID id) {
        for (int i = 0; i < kSlots; i++)
            if (open[i].pad && open[i].id == id)
            {
                SDL_CloseGamepad(open[i].pad);
                open[i] = {};
                std::lock_guard lock(g_mutex);
                g_used[i] = false;
                g_state[i] = {};
                g_kind[i].clear();
                Log("pads: slot %d: unplugged", i);
            }
    };

    for (;;)
    {
        SDL_Event e;
        while (SDL_PollEvent(&e))
        {
            if (e.type == SDL_EVENT_GAMEPAD_ADDED)
                add(e.gdevice.which);
            else if (e.type == SDL_EVENT_GAMEPAD_REMOVED)
                remove(e.gdevice.which);
        }
        if (!g_scanned) // whatever was plugged in before SDL started
        {
            int n = 0;
            if (SDL_JoystickID* ids = SDL_GetGamepads(&n))
            {
                for (int i = 0; i < n; i++)
                    add(ids[i]);
                SDL_free(ids);
            }
        }
        RunTestPad(test);
        const Uint64 now = SDL_GetTicks();
        for (int i = 0; i < kSlots; i++)
        {
            Open& o = open[i];
            if (!o.pad)
                continue;
            const State s = Map(o.pad, o.gamecube);
            uint32_t want;
            {
                std::lock_guard lock(g_mutex);
                if (memcmp(&g_state[i], &s, sizeof(s)) != 0)
                    Trace(i, s);
                g_state[i] = s;
                want = g_rumble[i];
            }
            // SDL's rumble runs for a set time: sent again when it changes, and every second while it is on
            if (want != o.rumbleSent || (want && now - o.rumbleAt > 1000))
            {
                SDL_RumbleGamepad(o.pad, Uint16(want & 0xFFFF), Uint16(want >> 16), 1500);
                o.rumbleSent = want;
                o.rumbleAt = now;
            }
        }
        g_scanned = true;
        // 500 reads a second while a pad is open; with none, a look ten times a second for one being plugged in
        bool any = test.joy != nullptr;
        for (const Open& o : open)
            any = any || o.pad != nullptr;
        SDL_Delay(any ? 2 : 100);
    }
}
#endif
} // namespace

void Start()
{
    if (g_started.exchange(true))
        return;
#if FM3_SDL3
    if (!Enabled())
    {
        Log("pads: native controllers off (native_pads=0)");
        g_scanned = true;
        return;
    }
    std::thread(Run).detach();
#else
    g_scanned = true;
#endif
}

bool Read(int n, State& s)
{
    Start();
    if (n < 0 || n >= kSlots)
        return false;
    std::lock_guard lock(g_mutex);
    if (!g_used[n])
        return false;
    s = g_state[n];
    return true;
}

void Rumble(int n, uint16_t low, uint16_t high)
{
    if (n < 0 || n >= kSlots)
        return;
    std::lock_guard lock(g_mutex);
    g_rumble[n] = uint32_t(low) | uint32_t(high) << 16;
}

std::string AutoIcons(int waitMs)
{
    XINPUT_STATE x{};
    if (XInputGetState(0, &x) == ERROR_SUCCESS) // an Xbox pad is player 1: the game's own icons
        return {};
    Start();
    for (const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
         !g_scanned && std::chrono::steady_clock::now() < until;)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    std::lock_guard lock(g_mutex);
    for (int i = 0; i < kSlots; i++)
        if (g_used[i])
            return g_kind[i];
    return {};
}
}
