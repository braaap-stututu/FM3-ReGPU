// The title menu (FORZA MOTORSPORT 3, FREE PLAY, Xbox LIVE MARKETPLACE, INSTALL DISC 2) without the last two, as
// PGR4:ReGPU's main menu: there is no Xbox LIVE to buy from, and Disc 2's content is installed from the launcher
// (its "Install from .iso"), never from a second disc in a tray.
//
// The title screen (sub_823DFxxx) adds its rows with the menu list's add (vtable 8202F4AC +92, sub_824226B8(list,
// value, text, 1)): the marketplace is value 2, added from 823E0168, INSTALL DISC 2 value 3, from 823E01F0. Those
// adds are skipped; the other rows keep their values, so choosing them is unchanged. FM3_KEEP_MARKETPLACE=1 keeps the
// marketplace, FM3_KEEP_INSTALL_DISC2=1 the install.
#include <cstdint>
#include <cstdlib>

#include "kernel/imports.h"
#include "log.h"

PPC_FUNC_IMPL(__imp__sub_824226B8);
PPC_FUNC(sub_824226B8)
{
    static const bool keepMarket = getenv("FM3_KEEP_MARKETPLACE") != nullptr;
    static const bool keepInstall = getenv("FM3_KEEP_INSTALL_DISC2") != nullptr;
    const uint32_t from = uint32_t(ctx.lr);
    const bool market = from == 0x823E016C && ctx.r4.u32 == 2, install = from == 0x823E01F4 && ctx.r4.u32 == 3;
    if ((market && !keepMarket) || (install && !keepInstall))
    {
        static bool logged[2] = {};
        if (!logged[install])
            logged[install] = true, Log("title menu: %s left out", install ? "INSTALL DISC 2" : "Xbox LIVE MARKETPLACE");
        return;
    }
    __imp__sub_824226B8(ctx, base);
}
