// Research probe for FM3's menus in Godot (Godot repo, frame-ir/MENUS.md): what the game asks of its Anark Gameface
// menu screens. FM3_ANARK_LOG=<file> turns it on (off and free without it):
//  - "ms E presentation target key arg value types": an event from a presentation's queue (sub_827231A8),
//  - "ms C ...": a command the runtime runs (sub_82722598: gotoslidename 1195C23B, setproperty 7E4906FD,
//    gotonextslide 6444A519 at a slide's end, ...); keys / args are the .bgf name hashes (low 27 bits),
//  - with FM3_ANARK_NAMES=1 also "ms N lr name": every name hashed at run time (sub_826FD0C0, h = (h + c) * 65599
//    & 0x7ffffff), i.e. the screens' slot names the game binds (TEXT_TRACK_NAME, MATERIAL_TRACK_IMAGE_1, ...).
// Game event names (FOCUS, SHOW_FOOTER, ...) are hashed once at boot by sub_826FD108 into globals.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>

#include "kernel/imports.h"
#include "log.h"

// The presentation's queue (drained by sub_827232A0 each update; 20-byte entries: +0 target record, +4 key (event or
// command hash), +8 argument, +12 value, +16/+17 the argument's / value's type, +18 flags): an entry with flag 0x80 is
// an event (sub_827231A8), any other a command (sub_82722598: gotoslidename, setproperty, ...). Logged as
// "ms E|C presentation target key arg value types" to the same file (FM3_ANARK_LOG), a string argument (type 5) as text.
namespace
{
FILE* AnarkOut()
{
    static FILE* out = [] {
        const char* p = getenv("FM3_ANARK_LOG");
        FILE* f = p && *p ? fopen(p, "w") : nullptr;
        if (f)
            Log("anark probe: logging to %s", p);
        return f;
    }();
    return out;
}
double AnarkMs()
{
    using Clock = std::chrono::steady_clock;
    static const auto t0 = Clock::now();
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}
std::string GuestString(uint8_t* base, uint32_t s)
{
    std::string name;
    for (uint32_t i = 0; i < 120 && s; ++i)
    {
        const char c = char(*(base + s + i));
        if (!c)
            break;
        name += (c >= 32 && c < 127) ? c : '?';
    }
    return name;
}
void LogEntry(char kind, uint32_t pres, uint32_t e, uint8_t* base)
{
    FILE* out = AnarkOut();
    if (!out || !e)
        return;
    const uint32_t tgt = LoadBE32(e), key = LoadBE32(e + 4), arg = LoadBE32(e + 8), val = LoadBE32(e + 12);
    const uint8_t t1 = *(base + e + 16), t2 = *(base + e + 17), fl = *(base + e + 18);
    std::string extra;
    if (t1 == 5 && arg)
        extra += " arg\"" + GuestString(base, arg) + "\"";
    if (t2 == 5 && val)
        extra += " val\"" + GuestString(base, val) + "\"";
    fprintf(out, "%.0f %c %08X %d %08X %08X %08X %d/%d/%02X%s\n", AnarkMs(), kind, pres, int(tgt), key, arg, val, t1, t2,
            fl, extra.c_str());
    fflush(out);
}
} // namespace

PPC_FUNC_IMPL(__imp__sub_82722598);
PPC_FUNC(sub_82722598)
{
    LogEntry('C', ctx.r3.u32, ctx.r4.u32, base);
    __imp__sub_82722598(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_827231A8);
PPC_FUNC(sub_827231A8)
{
    LogEntry('E', ctx.r3.u32, ctx.r4.u32, base);
    __imp__sub_827231A8(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_826FD0C0);
PPC_FUNC(sub_826FD0C0)
{
    // the names hashed at run time: only with FM3_ANARK_NAMES=1 (they are the screens' slot names, set up once)
    static const bool names = getenv("FM3_ANARK_NAMES") != nullptr;
    FILE* out = names ? AnarkOut() : nullptr;
    if (out)
    {
        static std::unordered_map<std::string, double> last;
        const std::string name = GuestString(base, ctx.r3.u32);
        const uint32_t lr = uint32_t(ctx.lr);
        const double ms = AnarkMs();
        char key[16];
        snprintf(key, sizeof key, "%08X:", lr);
        auto& when = last[key + name];
        if (when == 0.0 || ms - when > 2000.0)
        {
            fprintf(out, "%.0f N %08X %s\n", ms, lr, name.c_str());
            fflush(out);
        }
        when = ms;
    }
    __imp__sub_826FD0C0(ctx, base);
}
