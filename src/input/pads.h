#pragma once
#include <cstdint>
#include <string>

// Native PlayStation and Nintendo controllers (2026-11-29), read through SDL3 (thirdparty/sdl3, tools/get-sdl3.ps1):
// DualSense, DualShock 4, DualShock 3 (with DsHidMini or Sony's sixaxis driver), Switch Pro, Joy-Cons, the GameCube
// adapter and, over USB with libusb, the Switch 2 pads. Xbox pads stay with XInput (src/kernel/imports_xam.cpp), which
// asks here only for a player that has no XInput pad. See pads.cpp.
namespace pads
{
// The game's own pad layout: XINPUT_GAMEPAD's button bits, triggers 0-255, sticks -32768..32767 (up and right positive).
struct State
{
    uint16_t buttons = 0;
    uint8_t leftTrigger = 0, rightTrigger = 0;
    int16_t lx = 0, ly = 0, rx = 0, ry = 0;
};

constexpr int kSlots = 4;

// Starts the pad thread on first use. Does nothing when the build has no SDL3, SDL3.dll is missing, or
// settings.ini native_pads=0 (FM3_NATIVE_PADS=0).
void Start();
// The pad in slot n (0-3). A pad takes the lowest free slot when it connects and keeps it until it is unplugged.
bool Read(int n, State& s);
// Rumble for slot n: the big (low) and small (high) motors, 0-65535, held until changed.
void Rumble(int n, uint16_t low, uint16_t high);
// Which button icons fit player 1's pad, for button_icons=auto (src/kernel/zip_overlay.cpp): "playstation", "switch"
// or "gamecube" for the native pad in the lowest slot, "" when an Xbox pad is player 1 or there is no pad. Waits up to
// waitMs for the first look at what is plugged in.
std::string AutoIcons(int waitMs);
}
