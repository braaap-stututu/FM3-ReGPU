// FM3_REGION_PROBE=1 (2026-12-17, research; Godot frame-ir IMPORT-INGAME.md "Open: which positions hang"): an imported
// track's AI line over its collision hung the game while loading, at some placements, in sub_8284D710 (called from
// sub_82849878 < sub_82217B20): a walk over lists of 132-byte records (an id list ended by -1, 6 ids remembered as
// visited). This logs each call's registers, the id list (r4) and the first words of the records it names (the
// record vector at r3 +16 / +20), the first 40 calls and then every 1000th; the last call logged before a hang is
// the one that never returns. Off unless FM3_REGION_PROBE=1; no effect on the game otherwise.

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "kernel/imports.h"
#include "log.h"

PPC_FUNC_IMPL(__imp__sub_8284D710);
PPC_FUNC(sub_8284D710)
{
    static int on = -1;
    if (on < 0)
    {
        char v[8] = {};
        on = GetEnvironmentVariableA("FM3_REGION_PROBE", v, sizeof(v)) && v[0] == '1';
    }
    if (on)
    {
        static uint64_t calls = 0;
        calls++;
        if (calls <= 40 || calls % 1000 == 0)
        {
            const uint32_t obj = ctx.r3.u32, ids = ctx.r4.u32;
            Log("region probe #%llu: r3 %08X r4 %08X r5 %08X r6 %08X r7 %08X r8 %08X r9 %08X r10 %08X",
                (unsigned long long)calls, obj, ids, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32, ctx.r9.u32,
                ctx.r10.u32);
            if (obj >= 0x40000000 && obj < 0xF0000000)
            {
                // (the vectors at obj +0 .. +32: begin / end pairs, for finding the record vector)
                char vv[300];
                int vl = 0;
                for (int k = 0; k < 12; k++)
                    vl += snprintf(vv + vl, sizeof(vv) - vl, " %08X", PPC_LOAD_U32(obj + 4 * k));
                Log("region probe:   obj words%s", vv);
                const uint32_t b = PPC_LOAD_U32(obj + 16), e = PPC_LOAD_U32(obj + 20);
                const uint32_t n = (e > b && b >= 0x40000000 && e < 0xF0000000) ? (e - b) / 132 : 0;
                Log("region probe:   records %08X..%08X (%u of 132 bytes)", b, e, n);
                if (ids >= 0x40000000 && ids < 0xF0000000)
                {
                    char line[512];
                    int len = 0;
                    for (int k = 0; k < 24; k++)
                    {
                        const int32_t id = int32_t(PPC_LOAD_U32(ids + 4 * k));
                        len += snprintf(line + len, sizeof(line) - len, " %d", id);
                        if (id < 0 || len > 440)
                            break;
                    }
                    Log("region probe:   ids%s", line);
                    for (int k = 0; k < 4; k++)
                    {
                        const int32_t id = int32_t(PPC_LOAD_U32(ids + 4 * k));
                        if (id < 0 || uint32_t(id) >= 4096)
                            break;
                        const uint32_t r = b + uint32_t(id) * 132;
                        char w[400];
                        int wl = 0;
                        for (int j = 0; j < 33; j++)
                        {
                            const uint32_t x = PPC_LOAD_U32(r + 4 * j);
                            float f;
                            std::memcpy(&f, &x, 4);
                            const bool flt = (x > 0x3a000000 && x < 0x4c000000) || (x > 0xba000000 && x < 0xcc000000);
                            if (flt)
                                wl += snprintf(w + wl, sizeof(w) - wl, " %.2f", double(f));
                            else
                                wl += snprintf(w + wl, sizeof(w) - wl, " %X", x);
                        }
                        Log("region probe:   record %d:%s", id, w);
                    }
                }
            }
        }
    }
    __imp__sub_8284D710(ctx, base);
}
