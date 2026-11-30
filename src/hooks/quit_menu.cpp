// A QUIT item at the bottom of the career MAIN MENU (GO RACE ... SET DIFFICULTY), which quits as FM2:ReGPU's quit
// does: shader/pipeline caches saved, then the process ends.
//
// sub_82394068 builds the menu tree once into the global at 0x82C37C2C: nodes 0-3 are sections (sub_82453048),
// the rest items (sub_824530F8(parent, text, node, 1)); root items 4-7 are STOREFRONT ... SET DIFFICULTY. Selecting
// a node calls sub_82394FE0(menu, node), which looks the node's action up in menu+324. QUIT is node 29, handled
// before that lookup. Its label is the game's own "EXIT" (the help bar's).
//
// Choosing it opens the game's white YES / NO pop-up (screen 105) with "QUIT GAME"; YES quits, NO closes the pop-up.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <windows.h>

#include "kernel/imports.h"
#include "kernel/thread.h"
#include "log.h"
#include "memory.h"
#include "regpu/regpu.h"

namespace
{
constexpr uint32_t kTreeGlobal = 0x82C37C2C;
constexpr uint32_t kStringTable = 0x820096AC; // "HelpButtons" (StringTables HelpButtons.str)
constexpr uint32_t kExitId = 0x7DD2; // its "EXIT"
constexpr uint32_t kQuitNode = 29;

bool Disabled()
{
    static const bool off = getenv("FM3_NO_QUIT_MENU") != nullptr;
    return off;
}
} // namespace

PPC_FUNC_IMPL(__imp__sub_82394068);
PPC_FUNC(sub_82394068)
{
    const bool built = LoadBE32(kTreeGlobal) == 0;
    const uint32_t menu = ctx.r3.u32;
    __imp__sub_82394068(ctx, base);
    const uint32_t root = LoadBE32(kTreeGlobal);
    if (!root || Disabled())
        return;

    const uint32_t keep = ctx.r3.u32, sp = ctx.r1.u32;
    ctx.r1.u32 = sp - 256;
    const uint32_t tmp = ctx.r1.u32 + 80, buf = ctx.r1.u32 + 112;
    if (built)
    {
        // As the game adds each item: a string object by id, wrapped as text, then sub_824530F8(parent, text, node, 1).
        StoreBE32(tmp, 0);
        ctx.r3.u64 = tmp;
        ctx.r4.u64 = kStringTable;
        ctx.r5.u64 = kExitId;
        GuestCall(ctx, 0x828AFC40);
        ctx.r4.u64 = ctx.r3.u64;
        ctx.r3.u64 = buf;
        GuestCall(ctx, 0x827FD148);
        ctx.r4.u64 = ctx.r3.u64;
        ctx.r3.u64 = root;
        ctx.r5.u64 = kQuitNode;
        ctx.r6.u64 = 1;
        GuestCall(ctx, 0x824530F8);
        if (const uint32_t s = LoadBE32(tmp))
        {
            ctx.r3.u64 = s;
            GuestCall(ctx, LoadBE32(LoadBE32(s) + 8));
        }
    }
    // Its action, registered on every call as the game does its own ({1, screen}); never looked up, since
    // sub_82394FE0 takes node 29 first.
    StoreBE32(buf, 1);
    StoreBE32(buf + 4, 36);
    ctx.r3.u64 = menu + 324;
    ctx.r4.u64 = kQuitNode;
    ctx.r5.u64 = buf;
    ctx.r6.u64 = 0;
    GuestCall(ctx, 0x823A3980);
    ctx.r1.u32 = sp;
    ctx.r3.u64 = keep;
    if (built) Log("quit menu: QUIT added to the main menu");
}

namespace
{
constexpr uint32_t kYesNode = 30, kNoNode = 31; // the options' values
uint32_t g_sentinel = 0;
constexpr uint32_t kYesId = 0xEA08, kNoId = 0xD4A2; // HelpButtons "YES" / "NO"

uint32_t Call(PPCContext& ctx, uint32_t fn)
{
    GuestCall(ctx, fn);
    return ctx.r3.u32;
}

// A guest block no game object can share an address with: the owner our pop-up's callbacks name.
uint32_t Sentinel(PPCContext& ctx)
{
    if (!g_sentinel)
    {
        ctx.r3.u64 = 16;
        g_sentinel = Call(ctx, 0x827800D0);
    }
    return g_sentinel;
}

// A CUserString (the game's literal-text string, sub_828AEED8(obj, text, -1)) holding text, its pointer stored at holder.
void UserString(PPCContext& ctx, uint32_t holder, const char* text)
{
    const uint32_t n = uint32_t(strlen(text));
    ctx.r3.u64 = 2 * (n + 1);
    const uint32_t w = Call(ctx, 0x827800D0);
    for (uint32_t i = 0; i <= n; i++)
        *GuestPtr<uint16_t>(w + 2 * i) = __builtin_bswap16(uint16_t(uint8_t(text[i])));
    ctx.r3.u64 = 16;
    const uint32_t s = Call(ctx, 0x827800D0);
    ctx.r3.u64 = s;
    ctx.r4.u64 = w;
    ctx.r5.u64 = uint32_t(-1);
    GuestCall(ctx, 0x828AEED8);
    StoreBE32(holder, s);
}

// Opens the game's white YES / NO pop-up (screen 105) over the menu, built as the pause menu's "QUIT RACE" one is
// (sub_823995D8). The choice comes back to the menu as its node: YES 30, NO 31.
void Confirm(PPCContext& ctx, uint32_t menu)
{
    const uint32_t sp = ctx.r1.u32;
    ctx.r1.u32 = sp - 512;
    const uint32_t f = ctx.r1.u32;
    const uint32_t vec = f + 112, flags = f + 160, opt = f + 192;
    for (uint32_t o = 80; o < 320; o += 4)
        StoreBE32(f + o, 0);
    ctx.r3.u64 = vec;
    ctx.r4.u64 = f + 84;
    GuestCall(ctx, 0x8270CBF0);
    StoreBE32(vec + 12, 0);
    StoreBE32(vec + 16, 0);
    StoreBE32(vec + 20, 0);
    ctx.r3.u64 = vec;
    ctx.r4.u64 = 2;
    GuestCall(ctx, 0x82340A88);
    // {text, button icon (0 = A, 1 = B), node}
    const uint32_t options[2][3] = { { kYesId, 0, kYesNode }, { kNoId, 1, kNoNode } };
    for (const auto& o : options)
    {
        // Choosing an option runs its callback. sub_8233FA50 makes the kind sub_82340D38 gives its options, which
        // calls sub_8233F908(owner, value): here the owner is Sentinel(), which that hook answers.
        StoreBE32(flags + 28, 0);
        StoreBE32(f + 104, Sentinel(ctx));
        StoreBE32(f + 108, o[2]);
        ctx.r3.u64 = flags;
        ctx.r4.u64 = f + 104;
        GuestCall(ctx, 0x8233FA50);
        StoreBE32(f + 136, 0);
        ctx.r3.u64 = f + 136;
        ctx.r4.u64 = kStringTable;
        ctx.r5.u64 = o[0];
        GuestCall(ctx, 0x828AFC40);
        ctx.r4.u64 = ctx.r3.u64;
        ctx.r3.u64 = f + 80;
        const uint32_t text = Call(ctx, 0x827FD148);
        ctx.r3.u64 = opt;
        ctx.r4.u64 = o[1];
        ctx.r5.u64 = o[2];
        ctx.r6.u64 = text;
        ctx.r7.u64 = flags;
        GuestCall(ctx, 0x823BDDA8);
        ctx.r4.u64 = ctx.r3.u64;
        ctx.r3.u64 = vec;
        GuestCall(ctx, 0x823BE1E0);
        ctx.r3.u64 = opt;
        GuestCall(ctx, 0x8233F978);
        if (const uint32_t s = LoadBE32(f + 136))
        {
            ctx.r3.u64 = s;
            GuestCall(ctx, LoadBE32(LoadBE32(s) + 8));
        }
    }
    UserString(ctx, f + 92, "QUIT GAME");
    UserString(ctx, f + 96, "Are you sure you want to quit Forza Motorsport 3?");
    ctx.r3.u64 = f + 88;
    ctx.r4.u64 = f + 92;
    GuestCall(ctx, 0x827FD148);
    ctx.r3.u64 = f + 80;
    ctx.r4.u64 = f + 96;
    GuestCall(ctx, 0x827FD148);
    ctx.r3.u64 = 48;
    const uint32_t dialog = Call(ctx, 0x827800D0);
    StoreBE32(f + 144, LoadBE32(vec));
    StoreBE32(f + 148, LoadBE32(vec + 12));
    StoreBE32(f + 152, LoadBE32(vec));
    StoreBE32(f + 156, LoadBE32(vec + 16));
    ctx.r3.u64 = dialog;
    ctx.r4.u64 = 0;
    ctx.r5.u64 = f + 88;
    ctx.r6.u64 = f + 80;
    ctx.r7.u64 = LoadBE64(f + 144);
    ctx.r8.u64 = LoadBE64(f + 152);
    GuestCall(ctx, 0x82340BF8);
    StoreBE32(f + 100, dialog);
    ctx.r3.u64 = menu;
    // 105 is the solid white box the game's own option dialogs use (sub_82340D38); 106 is the see-through one.
    static const char* scr = getenv("FM3_QUIT_SCREEN");
    ctx.r4.u64 = scr ? uint32_t(atoi(scr)) : 105;
    ctx.r5.u64 = f + 100;
    GuestCall(ctx, 0x823311F8);
    ctx.r3.u64 = vec;
    GuestCall(ctx, 0x823404F0);
    ctx.r1.u32 = sp;
}
} // namespace

PPC_FUNC_IMPL(__imp__sub_82394FE0);
PPC_FUNC(sub_82394FE0)
{
    if (ctx.r4.u32 == kQuitNode && !Disabled())
    {
        Confirm(ctx, ctx.r3.u32);
        return;
    }
    __imp__sub_82394FE0(ctx, base);
}

// A pop-up option's callback (owner, value). Ours have Sentinel() as the owner: YES quits, NO only closes.
PPC_FUNC_IMPL(__imp__sub_8233F908);
PPC_FUNC(sub_8233F908)
{
    if (g_sentinel && ctx.r3.u32 == g_sentinel)
    {
        if (ctx.r4.u32 == kYesNode)
        {
            Log("quit: chosen from the main menu");
            regpu::SaveCaches();
            fflush(nullptr);
            ExitProcess(0);
        }
        return;
    }
    __imp__sub_8233F908(ctx, base);
}

