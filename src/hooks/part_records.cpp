// Profiles that crash at load with "indirect call to 00000000" in sub_827C5FD8 (GitHub #9, 2026-12-02), and reward cars
// that turn out to be another car (GitHub #5: a Brera that shows and drives as a Fiesta).
//
// sub_827C5FD8 builds a car's physics. r5 points to the car's saved setup: +0 the car's Ordinal (Data_Car Id), +4 its
// installed upgrade parts (42 words, slot 0 = List_UpgradeEngine, Id = Ordinal * 1000 + level), +348 a flag that
// makes the game take the car's stock parts from the database instead (sub_827C4548). For each part it calls a
// Create...UpgradeRecord function (sub_827BCD50 for the car's parts), which gives back no record when the part isn't
// that car's ("ERROR: CreateCarPartUpgradeRecord: Ordinal doesn't match part's"), and the caller then calls through
// the null record. #9's profile has a Nissan Versa (1209) whose parts are all a Ford Focus RS's (1086000): saved
// while the recompiled memset damaged the game database (fixed in 0.45, GitHub #5/#6).
//
// A car whose engine slot holds another car's part gets its stock parts written into its setup (the game's own stock
// list, sub_827C4548) before it is built, so the profile loads and the car is the car it says it is; the upgrades
// it had are gone (they were another car's anyway). Logged once per car. FM3_NO_PART_FALLBACK=1 = as the game.
#include <cstdint>
#include <mutex>
#include <set>

#include "kernel/imports.h"
#include "live_switch.h"
#include "log.h"

PPC_FUNC_IMPL(__imp__sub_827C5FD8);
PPC_EXTERN_FUNC(sub_827FD148);
PPC_EXTERN_FUNC(sub_827C4548);
PPC_FUNC(sub_827C5FD8)
{
    static LiveSwitch off("FM3_NO_PART_FALLBACK");
    const uint32_t setup = ctx.r5.u32;
    const uint32_t ordinal = setup ? PPC_LOAD_U32(setup) : 0;
    const int32_t engine = setup ? int32_t(PPC_LOAD_U32(setup + 4)) : -1;
    const bool stockFlag = setup && PPC_LOAD_U8(setup + 348) != 0;
    const bool foreign = !off && ordinal && !stockFlag && engine >= 0 && uint32_t(engine) / 1000 != ordinal;
    if (!foreign)
    {
        __imp__sub_827C5FD8(ctx, base);
        return;
    }
    static std::mutex lock;
    static std::set<uint32_t> logged;
    {
        std::lock_guard<std::mutex> g(lock);
        if (logged.insert(ordinal).second)
            Log("part records: car %u has another car's parts (engine part %d, car %d): given its stock parts", ordinal, engine,
                engine / 1000);
    }
    // The car's stock parts from the game (sub_827C4548: r3 = 42-word list, r4 = a reference to the database connection,
    // which it releases, r5 = Ordinal), into the car's setup itself: later readers (performance index, garage, upgrade
    // shop) then see the same parts, and the profile saves the repaired car.
    const PPCContext in = ctx;
    const uint32_t frame = (in.r1.u32 - 1024) & ~15u; // scratch below the caller's frame
    const uint32_t ref = frame + 512, list = frame + 576;
    ctx.r1.u64 = frame;
    ctx.r3.u64 = ref;
    ctx.r4.u64 = in.r4.u32;
    ctx.lr = 0x827C5FD8;
    sub_827FD148(ctx, base); // copies (and AddRefs) the caller's connection reference
    ctx.r1.u64 = frame;
    ctx.r3.u64 = list;
    ctx.r4.u64 = ref;
    ctx.r5.u64 = ordinal;
    ctx.lr = 0x827C5FD8;
    sub_827C4548(ctx, base);
    const uint32_t stockEngine = PPC_LOAD_U32(list);
    if (stockEngine / 1000 == ordinal)
        for (uint32_t i = 0; i < 42; i++)
            PPC_STORE_U32(setup + 4 + 4 * i, PPC_LOAD_U32(list + 4 * i));
    else
        Log("part records: car %u: the stock parts didn't come back (engine %d); left as saved", ordinal, int32_t(stockEngine));
    ctx = in;
    __imp__sub_827C5FD8(ctx, base);
}

// Other readers of a car's parts (the garage car's performance figures, sub_8230F638, has its own copy of the setup)
// call CreateCarPartUpgradeRecord directly (r3 = result handle, r4 = a reference to the database connection, which
// it releases, r5 = slot, r6 = the car's Ordinal, r7 = the part's Id): a part that gives no record there is asked for
// again as that car's stock part for the slot (Id = Ordinal * 1000, the table's IsStock row).
PPC_FUNC_IMPL(__imp__sub_827BCD50);
PPC_FUNC(sub_827BCD50)
{
    const PPCContext in = ctx;
    __imp__sub_827BCD50(ctx, base);
    const uint32_t handle = in.r3.u32, slot = in.r5.u32, ordinal = in.r6.u32, part = in.r7.u32, stock = ordinal * 1000;
    static LiveSwitch off("FM3_NO_PART_FALLBACK");
    if (PPC_LOAD_U32(handle) != 0 || off || part == stock || ordinal == 0 || ordinal > 4000000)
        return;
    const uint32_t conn = PPC_LOAD_U32(in.r4.u32);
    if (!conn)
        return;
    // Another reference for the second call (the first one released the caller's): sub_827FD148 copies one.
    const uint32_t frame = (in.r1.u32 - 1024) & ~15u, ref = frame + 512;
    ctx = in;
    ctx.r1.u64 = frame;
    ctx.r3.u64 = ref;
    ctx.r4.u64 = in.r4.u32;
    ctx.lr = 0x827BCD50;
    sub_827FD148(ctx, base);
    ctx = in;
    ctx.r1.u64 = frame;
    ctx.r4.u64 = ref;
    ctx.r7.u64 = stock;
    __imp__sub_827BCD50(ctx, base);
    const bool ok = PPC_LOAD_U32(handle) != 0;
    ctx.r1.u64 = in.r1.u64;
    static std::mutex lock;
    static std::set<uint64_t> logged;
    std::lock_guard<std::mutex> g(lock);
    if (logged.insert((uint64_t(ordinal) << 32) | slot).second)
        Log("part records: car %u slot %u: part %d isn't this car's; %s", ordinal, slot, int32_t(part),
            ok ? "using its stock part" : "its stock part gives no record either");
}
