// Debug: a hardware data breakpoint on guest memory (FM3_WATCH_BYTE=<guest hex address>[,<length 1|2|4|8>]).
// Every write to it logs the value after the write and the host stack (fm3.exe offsets: resolve them with
// llvm-symbolizer and the build's fm3.pdb to the recompiled sub_XXXXXXXX that wrote it). Each title thread arms its
// own debug registers as it starts (WatchByteArmThisThread from HostThreadMain).
//   FM3_WATCH_AFTER=<s>     ignore writes before that many seconds (memory reused during the boot)
//   FM3_WATCH_MAX=<n>       log at most n writes (400)
//   FM3_WATCH_FOLLOW=<hex>  when the game's memcpy copies that byte elsewhere, watch the copy (all threads): follows a
//                           database page from its file image into SQLite's page cache
// Found GitHub #5/#6 (2026-12-01): the CRT memset stored a byte past its end (config/fm3.toml, sub_825303A0).
#include <windows.h>
#include <tlhelp32.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "kernel/imports.h"
#include "log.h"
#include "memory.h"

namespace
{
uint32_t g_guest = 0, g_len = 1;
std::atomic<int> g_hits{ 0 };

// Sets DR0 on every thread of the process to the current g_guest (from a helper thread, so the caller is covered too).
void ArmAllThreads()
{
    const DWORD self = GetCurrentThreadId();
    std::thread([self] {
        const DWORD helper = GetCurrentThreadId();
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 te{ sizeof(te) };
        for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        {
            if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == helper)
                continue;
            HANDLE t = OpenThread(THREAD_ALL_ACCESS, FALSE, te.th32ThreadID);
            if (!t)
                continue;
            if (SuspendThread(t) != DWORD(-1))
            {
                CONTEXT c{};
                c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
                if (GetThreadContext(t, &c))
                {
                    const uint64_t len = g_len == 8 ? 2 : g_len == 4 ? 3 : g_len == 2 ? 1 : 0;
                    c.Dr0 = uint64_t(g_base + g_guest);
                    c.Dr7 = (c.Dr7 & ~0xF0003ull) | 1ull | (1ull << 16) | (len << 18);
                    SetThreadContext(t, &c);
                }
                ResumeThread(t);
            }
            CloseHandle(t);
        }
        CloseHandle(snap);
        (void)self;
    }).join();
}

// FM3_WATCH_FOLLOW=<guest hex>: whenever the game's memcpy copies that byte somewhere else, the breakpoint moves to the
// copy (all threads): follows a database page from its file image into SQLite's page cache.
uint32_t FollowAddress()
{
    static const uint32_t a = [] {
        const char* v = getenv("FM3_WATCH_FOLLOW");
        return v && *v ? uint32_t(strtoul(v, nullptr, 16)) : 0u;
    }();
    return a;
}

bool Parse()
{
    static const bool on = [] {
        const char* v = getenv("FM3_WATCH_BYTE");
        if (!v || !*v)
            return false;
        unsigned a = 0, n = 1;
        if (sscanf(v, "%x,%u", &a, &n) < 1)
            return false;
        g_guest = a;
        g_len = (n == 2 || n == 4 || n == 8) ? n : 1;
        return true;
    }();
    return on;
}

LONG CALLBACK OnHit(EXCEPTION_POINTERS* e)
{
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !(e->ContextRecord->Dr6 & 1))
        return EXCEPTION_CONTINUE_SEARCH;
    e->ContextRecord->Dr6 = 0;
    // FM3_WATCH_AFTER=<seconds>: ignore writes before that (memory reused during the boot).
    static const ULONGLONG start = GetTickCount64();
    static const double after = getenv("FM3_WATCH_AFTER") ? atof(getenv("FM3_WATCH_AFTER")) : 0;
    if (double(GetTickCount64() - start) < after * 1000)
        return EXCEPTION_CONTINUE_EXECUTION;
    const int n = g_hits.fetch_add(1);
    static const int maxHits = getenv("FM3_WATCH_MAX") ? atoi(getenv("FM3_WATCH_MAX")) : 400;
    if (n < maxHits)
    {
        const uint64_t image = uint64_t(GetModuleHandleW(nullptr));
        char stack[512];
        int len = 0;
        CONTEXT c = *e->ContextRecord;
        for (int depth = 0; depth < 10 && c.Rip; depth++)
        {
            len += snprintf(stack + len, sizeof(stack) - len, " %llX", (unsigned long long)(c.Rip - image));
            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &imageBase, nullptr);
            if (!f)
                break;
            void* handlerData = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, c.Rip, f, &c, &handlerData, &frame, nullptr);
        }
        uint8_t v[8] = {};
        memcpy(v, g_base + g_guest, g_len);
        Log("watch: %08X now %02X %02X %02X %02X (hit %d, thread %lu), fm3.exe+:%s", g_guest, v[0], v[1], v[2], v[3], n,
            GetCurrentThreadId(), stack);
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}
} // namespace

// The game's memcpy entry (sub_826F0680: r3 dest, r4 src, r5 bytes): with FM3_WATCH_BYTE set, a copy whose destination
// covers the watched byte logs where that byte came from, so the next run can watch the source instead.
PPC_FUNC_IMPL(__imp__sub_826F0680);
PPC_FUNC(sub_826F0680)
{
    if (const uint32_t f = FollowAddress(); f && Parse() && f - ctx.r3.u32 < ctx.r5.u32 && ctx.r5.u32 <= 4096)
        Log("watch: follow: memcpy %08X <- %08X (%u bytes) writes %08X back: %02X (was %02X) (lr %08X)", ctx.r3.u32, ctx.r4.u32,
            ctx.r5.u32, f, g_base[ctx.r4.u32 + (f - ctx.r3.u32)], g_base[f], uint32_t(ctx.lr));
    if (const uint32_t f = FollowAddress(); f && Parse() && f - ctx.r4.u32 < ctx.r5.u32 && ctx.r5.u32 <= 4096)
    {
        const uint32_t to = ctx.r3.u32 + (f - ctx.r4.u32);
        Log("watch: follow: memcpy %08X <- %08X (%u bytes): byte %08X = %02X copied to %08X; watching that (lr %08X)",
            ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, f, g_base[f], to, uint32_t(ctx.lr));
        __imp__sub_826F0680(ctx, base);
        g_guest = to;
        ArmAllThreads();
        return;
    }
    if (Parse() && g_guest - ctx.r3.u32 < ctx.r5.u32)
        Log("watch: memcpy %08X <- %08X (%u bytes) covers %08X: source byte %08X = %02X (lr %08X)", ctx.r3.u32, ctx.r4.u32,
            ctx.r5.u32, g_guest, ctx.r4.u32 + (g_guest - ctx.r3.u32), g_base[ctx.r4.u32 + (g_guest - ctx.r3.u32)],
            uint32_t(ctx.lr));
    __imp__sub_826F0680(ctx, base);
}

void WatchByteArmThisThread()
{
    if (!Parse())
        return;
    static const bool handler = [] {
        Log("watch: data breakpoint on guest %08X (%u bytes, host %p)", g_guest, g_len, (void*)(g_base + g_guest));
        return AddVectoredExceptionHandler(1, OnHit) != nullptr;
    }();
    (void)handler;
    HANDLE self = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self, THREAD_ALL_ACCESS, FALSE, 0);
    std::thread([self] {
        if (SuspendThread(self) == DWORD(-1))
            return;
        CONTEXT c{};
        c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        if (GetThreadContext(self, &c))
        {
            const uint64_t len = g_len == 8 ? 2 : g_len == 4 ? 3 : g_len == 2 ? 1 : 0;
            c.Dr0 = uint64_t(g_base + g_guest);
            c.Dr7 = (c.Dr7 & ~0xF0003ull) | 1ull /* L0 */ | (1ull << 16) /* write */ | (len << 18);
            SetThreadContext(self, &c);
        }
        ResumeThread(self);
    }).join();
    CloseHandle(self);
}
