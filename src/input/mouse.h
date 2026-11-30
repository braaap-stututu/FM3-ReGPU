#pragma once
#include <cstdint>

// The mouse as player 1's input (2026-11-29): a pointer in the menus, the camera while driving. See mouse.cpp.
namespace mouse
{
// Adds the mouse to player 1's pad state as the game reads it (ReadPad, src/kernel/imports_xam.cpp): XINPUT_GAMEPAD
// button bits and the right stick. Does nothing with settings.ini mouse=0 (FM3_MOUSE=0) or while the game's window is
// not in front.
void Apply(uint16_t& buttons, int16_t& rx, int16_t& ry);
}

struct PPCContext;
namespace mouse
{
// On the game's thread, right after it read the pad (XamInputGetState): moves the menu list's highlight straight to the
// row under the pointer with the list's own call, instead of d-pad presses one row at a time.
void Jump(PPCContext& ctx);
}
