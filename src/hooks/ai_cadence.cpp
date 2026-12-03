// AI updates at the console's rate (2026-12-03; AI cars cornering, braking and reacting wrongly above 60 fps).
//
// Ported from the FM2 port (zer0ducksgiven/Forza-Motorsport-2-ReGPU aea8d1908, src/hooks/ai_cadence.cpp and
// docs/research/ai-framerate.md; MIT), re-addressed for FM3. Its research: the AI system update runs once per
// main-loop frame and much of the AI counts updates rather than time: per-car contact accumulators gain 1 per update
// while a contact flag is set ("stuck" above 6 at low speed starts crash recovery: 100 ms of contact at 60 updates a
// second, under 17 ms at 360), the MetaAI state machine counts frames against fixed thresholds, passing patience and
// the brake ramp step per update. The console ran 60 updates a second; this port runs one per frame at the cap (up to
// 360). Project Forza Plus 3 worked round the symptom by raising CarPhysicsUpdateHz to 5.79 x fps "so that the AI can
// still corner properly".
//
// FM3 (UC 0.0.0.8), found by FM2's shape:
//   sub_822114C0(system, args, flag): the RacingAI system update, called from sub_821F51C8 (by the main loop) with
//     r4 = &{double race time; float dt at +8}. The system (singleton 0x82C21124, 60 bytes, vtable 0x8210AA64) has
//     the car count at +16 and the CAICar* array at +28 (FM2: +0x10 / +0x14); +12 is the one-in-three planner stagger.
//   CAICar (2448 bytes, vtable 0x82001470): slot 1 (0x822145A0) copies the car's 192-byte input block to +2080 each
//     frame (FM2: +0x820). sub_822145B0 adds 1 per update to the contact accumulators +2324..2336 while the contact
//     flags +2184..2187 are set, then decays them with dt (FM2: flags 0x894.., accumulators 0x8F0..). The event bytes
//     latched here are +2184..2199 (FM2 0x894..0x8A3; +2200 is state, as FM2's 0x8A4). FM2's other event bytes
//     (0x878..0x87C, state-change events) were not identified in FM3 and are not latched.
//   sub_82215AD0 (at the start of each car's update) clears the car's one-shot requests +2360..2366 (FM2 0x914..0x91A).
//
// The fix (as FM2): the AI system update runs about FM3_AI_HZ times a second of game time (default 60; 0 = every
// frame) with the dt of the frames held back added up. Between updates the cars keep the controls the AI last set. The
// contact flags are OR-ed over the held-back frames and written back before an update, so none is missed; the requests
// are cleared on the first frame the update doesn't run, so each is seen once. FM3_AI_EVERY_FRAME=1 (live) = as the
// game.
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>

#include "kernel/imports.h"
#include "live_switch.h"
#include "log.h"

namespace
{
constexpr int kMaxCars = 16;
constexpr uint32_t kCount = 16, kCars = 28;
constexpr uint32_t kEvents = 2184, kEventsLen = 16;     // contact flags (FM2 0x894..0x8A3)
constexpr uint32_t kRequests = 2360, kRequestsLen = 7;  // one-shot requests (FM2 0x914..0x91A)

double Period()
{
    static const double period = [] {
        const char* v = getenv("FM3_AI_HZ");
        const double hz = v ? atof(v) : 60.0;
        if (hz > 0)
            Log("ai cadence: AI updates about %d times a second", int(hz));
        else
            Log("ai cadence: AI updates every frame");
        return hz > 0 ? 1.0 / hz : 0.0;
    }();
    return period;
}

struct State
{
    bool valid = false;
    uint32_t system = 0;
    uint32_t count = 0;
    double clock = 0; // game time, the sum of the dt of every call
    double next = 0;  // game time of the next update
    double held = 0;  // dt of the calls since the last update
    double raceTime = 0;
    uint32_t cars[kMaxCars] = {};
    uint8_t events[kMaxCars][kEventsLen] = {};
    uint64_t calls = 0, ticks = 0;
} g;
} // namespace

PPC_FUNC_IMPL(__imp__sub_822114C0);
PPC_FUNC(sub_822114C0)
{
    static LiveSwitch everyFrame("FM3_AI_EVERY_FRAME");
    const double period = Period();
    const uint32_t system = ctx.r3.u32, args = ctx.r4.u32;
    if (period <= 0 || everyFrame || !system || !args)
    {
        g.valid = false;
        __imp__sub_822114C0(ctx, base);
        return;
    }
    const uint32_t count = std::min<uint32_t>(PPC_LOAD_U32(system + kCount), kMaxCars);
    const float frameDt = std::bit_cast<float>(PPC_LOAD_U32(args + 8));
    const double dt = std::max(0.0f, frameDt);
    const double raceTime = std::bit_cast<double>(PPC_LOAD_U64(args));
    bool same = g.valid && g.system == system && g.count == count && raceTime >= g.raceTime;
    g.raceTime = raceTime;
    for (uint32_t i = 0; same && i < count; i++)
        same = g.cars[i] == PPC_LOAD_U32(system + kCars + 4 * i);
    if (!same)
    {
        // A new race, a changed field or race time going back: update now and start the cadence from here.
        g = State{};
        g.valid = true;
        g.raceTime = raceTime;
        g.system = system;
        g.count = count;
        for (uint32_t i = 0; i < count; i++)
            g.cars[i] = PPC_LOAD_U32(system + kCars + 4 * i);
        g.next = period;
        __imp__sub_822114C0(ctx, base);
        return;
    }
    g.clock += dt;
    g.held += dt;
    g.calls++;
    for (uint32_t i = 0; i < count; i++)
        if (const uint32_t car = g.cars[i])
            for (uint32_t k = 0; k < kEventsLen; k++)
                g.events[i][k] |= PPC_LOAD_U8(car + kEvents + k);
    if (g.clock + dt / 2 < g.next)
    {
        // Held back: the AI's requests from its last update have been seen once already.
        for (uint32_t i = 0; i < count; i++)
            if (const uint32_t car = g.cars[i])
                for (uint32_t k = 0; k < kRequestsLen; k++)
                    PPC_STORE_U8(car + kRequests + k, 0);
        return;
    }
    g.next += period;
    if (g.next < g.clock) // fell behind (a long frame): start again from now
        g.next = g.clock + period;
    for (uint32_t i = 0; i < count; i++)
    {
        if (const uint32_t car = g.cars[i])
            for (uint32_t k = 0; k < kEventsLen; k++)
                PPC_STORE_U8(car + kEvents + k, g.events[i][k]);
        memset(g.events[i], 0, kEventsLen);
    }
    if (++g.ticks == 600)
        Log("ai cadence: %llu AI updates over %llu frames (%d cars)", (unsigned long long)g.ticks, (unsigned long long)g.calls, int(count));
    const float held = float(g.held);
    g.held = 0;
    PPC_STORE_U32(args + 8, std::bit_cast<uint32_t>(held));
    __imp__sub_822114C0(ctx, base);
    PPC_STORE_U32(args + 8, std::bit_cast<uint32_t>(frameDt));
}
