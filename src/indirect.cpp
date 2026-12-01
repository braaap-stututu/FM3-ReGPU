// The indirect-call table shared by all recompiled images (see ppc_hooks.h). It lives in
// host memory outside the guest's 4 GB, so module images and their tables cannot overlap.
#include "indirect.h"

#include <mutex>

#include <windows.h>

#include "ppc_hooks.h"
#include <ppc_config.h>
#include <ppc_context.h>

#include "log.h"
#include "memory.h"
#include "recomp_modules.h"

PPCHostFunc** g_indirectTable = nullptr;

std::string CurrentHostStack(int maxFrames); // crash.cpp

namespace
{
bool Readable(const void* p, size_t n)
{
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return false;
    return static_cast<const uint8_t*>(p) + n <= static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
}

uint32_t GuestWord(uint32_t a)
{
    const uint8_t* p = g_base + a;
    return a && a < 0xFFFFFFF0u && Readable(p, 4) ? _byteswap_ulong(*reinterpret_cast<const uint32_t*>(p)) : 0xDEADDEAD;
}

std::string GuestWords(uint32_t a, int n)
{
    std::string s;
    char w[12];
    for (int i = 0; i < n; i++)
    {
        snprintf(w, sizeof(w), i ? " %08X" : "%08X", GuestWord(a + 4 * i));
        s += w;
    }
    return s;
}

// The guest registers at a miss (2026-12-02, GitHub #9): the recompiled caller keeps its PPCContext in a non-volatile
// host register, so unwind one frame and take the register that holds a plausible context (lr in the code range).
void LogGuestContext(uint32_t address)
{
    CONTEXT c{};
    RtlCaptureContext(&c);
    // Up to this function, PPCIndirectMiss and the recompiled caller (whichever got inlined).
    for (int level = 0; level < 3; level++)
    {
    DWORD64 imageBase = 0;
    auto* fn = RtlLookupFunctionEntry(c.Rip, &imageBase, nullptr);
    if (!fn)
        break;
    void* handlerData = nullptr;
    DWORD64 establisher = 0;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, c.Rip, fn, &c, &handlerData, &establisher, nullptr);
    const DWORD64 regs[] = {c.Rsi, c.Rdi, c.Rbx, c.Rbp, c.R12, c.R13, c.R14, c.R15};
    for (DWORD64 r : regs)
    {
        auto* ctx = reinterpret_cast<const PPCContext*>(r);
        if (!r || (r & 0xF) || !Readable(ctx, sizeof(PPCContext)))
            continue;
        if (ctx->lr - kIndirectLow >= kIndirectHigh - kIndirectLow || !ctx->r1.u32 || (ctx->r1.u32 & 7))
            continue;
        Log("indirect call to %08X: guest lr %08llX r1 %08X r3 %08X r4 %08X r5 %08X r6 %08X r7 %08X r8 %08X r9 %08X r10 %08X",
            address, (unsigned long long)ctx->lr, ctx->r1.u32, ctx->r3.u32, ctx->r4.u32, ctx->r5.u32, ctx->r6.u32, ctx->r7.u32,
            ctx->r8.u32, ctx->r9.u32, ctx->r10.u32);
        Log("indirect call to %08X: stack r1+0: %s", address, GuestWords(ctx->r1.u32, 64).c_str());
        if (g_base && ctx->r3.u32)
        {
            const uint32_t vt = GuestWord(ctx->r3.u32);
            Log("indirect call to %08X: r3 object: %s", address, GuestWords(ctx->r3.u32, 16).c_str());
            Log("indirect call to %08X: its vtable %08X: %s", address, vt, GuestWords(vt, 40).c_str());
        }
        return;
    }
    }
    Log("indirect call to %08X: no guest context found in the caller's registers", address);
}
} // namespace

void PPCIndirectMiss(uint32_t address)
{
    // The caller (recompiled frames name the guest functions): a null or stale function pointer is found from there.
    Log("indirect call to %08X: caller stack: %s", address, CurrentHostStack(16).c_str());
    LogGuestContext(address);
    Fatal("indirect call to %08X: no recompiled function there", address);
}

void IndirectInit()
{
    // Reserve one pointer per instruction over the whole range, then commit only the
    // pages that cover each image's code.
    const size_t entries = (kIndirectHigh - kIndirectLow) / 4;
    auto* table = static_cast<PPCHostFunc**>(VirtualAlloc(nullptr, entries * sizeof(PPCHostFunc*), MEM_RESERVE, PAGE_NOACCESS));
    if (!table)
        Fatal("indirect calls: reserving the table failed (error %lu)", GetLastError());
    size_t mapped = 0;
    for (size_t i = 0; i < g_recompiledModuleCount; i++)
    {
        const RecompiledModule& m = g_recompiledModules[i];
        if (m.codeBase < kIndirectLow || m.codeBase + m.codeSize > kIndirectHigh || m.codeSize == 0)
            Fatal("indirect calls: %s code %08X+%X is outside %08X-%08X", m.guestPath, m.codeBase, m.codeSize, kIndirectLow, kIndirectHigh);
        PPCHostFunc** first = table + (m.codeBase - kIndirectLow) / 4;
        if (!VirtualAlloc(first, size_t(m.codeSize / 4) * sizeof(PPCHostFunc*), MEM_COMMIT, PAGE_READWRITE))
            Fatal("indirect calls: committing the table for %s failed (error %lu)", m.guestPath, GetLastError());
        size_t count = 0;
        for (const PPCFuncMapping* f = m.mappings; f->host; f++, count++)
        {
            if (f->guest < m.codeBase || f->guest >= m.codeBase + m.codeSize)
                Fatal("indirect calls: %s maps %08llX outside its code", m.guestPath, uint64_t(f->guest));
            table[(f->guest - kIndirectLow) / 4] = f->host;
        }
        Log("indirect calls: %s, %zu functions", m.guestPath, count);
        mapped += count;
    }
    g_indirectTable = table;
    Log("indirect calls: %zu functions in %zu images", mapped, g_recompiledModuleCount);
}

// Host functions the game calls by address sit in the last 4 KB of the table's range, above every
// image (IndirectInit checks that none reaches it). The addresses are call targets only: nothing is
// mapped or executed there.
constexpr uint32_t kHostLow = kIndirectHigh - 0x1000;

uint32_t IndirectAddHost(PPCHostFunc* func)
{
    static std::mutex mutex;
    static uint32_t next = kHostLow;
    std::lock_guard lock(mutex);
    if (!g_indirectTable)
        return 0;
    for (size_t i = 0; i < g_recompiledModuleCount; i++)
        if (g_recompiledModules[i].codeBase + g_recompiledModules[i].codeSize > kHostLow)
            Fatal("indirect calls: %s reaches the host function slots at %08X", g_recompiledModules[i].guestPath, kHostLow);
    PPCHostFunc** first = g_indirectTable + (kHostLow - kIndirectLow) / 4;
    if (next == kHostLow && !VirtualAlloc(first, 0x1000 / 4 * sizeof(PPCHostFunc*), MEM_COMMIT, PAGE_READWRITE))
        Fatal("indirect calls: committing the host function slots failed (error %lu)", GetLastError());
    for (uint32_t a = kHostLow; a < next; a += 4)
        if (g_indirectTable[(a - kIndirectLow) / 4] == func)
            return a;
    if (next >= kIndirectHigh)
        return 0;
    g_indirectTable[(next - kIndirectLow) / 4] = func;
    next += 4;
    return next - 4;
}

PPCHostFunc* IndirectFind(uint32_t address)
{
    // Only image code has committed table pages; the hot path (PPCLookupIndirect) skips
    // this check, so a call to any other address faults in the table instead.
    for (size_t i = 0; i < g_recompiledModuleCount; i++)
    {
        const RecompiledModule& m = g_recompiledModules[i];
        if (address - m.codeBase < m.codeSize)
            return g_indirectTable[(address - kIndirectLow) / 4];
    }
    return nullptr;
}
