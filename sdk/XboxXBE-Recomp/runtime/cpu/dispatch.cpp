#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/log.h"
#include "cpu/x86_ops.h"
#include "kernel/kernel.h"

#ifdef _WIN32
#include <intrin.h>
#else
#include <x86intrin.h>
#endif

// [xbe] inline (cpu/x86_ops.h): true places the listed functions in their callers; a game clears it for an in-run
// A/B's B half, when the callers use the functions' out-of-line copies
extern "C" {
bool x86_inline_on = true;
// X86_ICALL (cpu/x86_ops.h): true tests the cache of recent targets in place; a game clears it for an A/B's B half
bool x86_icall_fast = true;
// [icall] (cpu/x86_ops.h): true calls each listed site's usual target directly; a game clears it for an A/B's B half
bool x86_ipred_on = true;
}

#if !defined(__SWITCH__)
// MPayne-nx (2026-11-29), [xbe] csr_locals' check on the PC test build (cpu/x86_ops.h, X86_LCS_PRE / X86_LCS_POST):
// XBE_LCS_POISON=1 puts a poison value in the context's copy of each register a function keeps in a host local for
// the length of each of its calls, and reports a callee that does not give it back unchanged
extern "C" {
bool x86_lcs_poison = [] {
    const char* e = std::getenv("XBE_LCS_POISON");
    return e && e[0] == '1';
}();
void x86_lcs_report(uint32_t site, int reg, uint32_t got) {
    static const char* const names[4] = {"ebx", "esi", "edi", "ebp"};
    static std::atomic<uint64_t> n{0};
    if (n.fetch_add(1, std::memory_order_relaxed) < 64)
        LOGW("lcs: the call returning to %08X did not give %s back (%08X)", site, names[reg & 3], got);
}
// (series a19) [xbe] esp_known's check (cpu/x86_ops.h, X86_ESP_POST): a direct call whose callee left esp elsewhere
// than the recompiler computed
void x86_esp_report(uint32_t site, uint32_t got, uint32_t want) {
    static std::atomic<uint64_t> n{0};
    if (n.fetch_add(1, std::memory_order_relaxed) < 64)
        LOGW("esp: the call returning to %08X left esp at %08X, computed %08X", site, got, want);
}
// (2026-11-30) [xbe] save_skip: a restore whose slot no longer held what its save stored (X86_RESTORE_SKIP)
void x86_save_report(uint32_t site, uint32_t got, uint32_t want) {
    static std::atomic<uint64_t> n{0};
    if (n.fetch_add(1, std::memory_order_relaxed) < 64)
        LOGW("save: the restore at %08X found %08X in its slot, the save stored %08X", site, got, want);
}
}
#endif

namespace {

std::vector<X86Func*> g_table;  // one slot per code byte
std::vector<bool> g_continuation;
uint32_t g_lo = 0, g_hi = 0;

struct Export {
    const char* name = nullptr;
    kernel::KernelFn fn = nullptr;
    uint32_t data = 0;
};
Export g_exports[400];

}  // namespace

// synthetic guest addresses for kernel functions reached through a pointer
constexpr uint32_t kKernelThunkBase = 0xFE000000;

namespace dispatch {

void Init() {
    g_lo = X86CodeBase;
    g_hi = X86CodeEnd;
    g_table.assign(g_hi - g_lo, nullptr);
    size_t n = 0;
    for (const X86FuncMapping* m = X86FuncMappings; m->host; m++, n++)
        if (m->guest >= g_lo && m->guest < g_hi) g_table[m->guest - g_lo] = m->host;
    g_continuation.assign(g_hi - g_lo, false);
    for (const uint32_t* c = X86Continuations; *c; c++)
        if (*c >= g_lo && *c < g_hi) g_continuation[*c - g_lo] = true;
    LOGI("dispatch: %zu functions over %08X..%08X", n, g_lo, g_hi);
#if !defined(__SWITCH__)
    if (x86_lcs_poison) LOGI("lcs: the poison check of registers kept in host locals is on (XBE_LCS_POISON)");
#endif
}

X86Func* Find(uint32_t guest) {
    if (guest >= g_lo && guest < g_hi) return g_table[guest - g_lo];
    return nullptr;
}

// host code the guest may call through a pointer gets an address in this range
constexpr uint32_t kHostThunkBase = 0xFD000000;
static std::vector<X86Func*> g_host_thunks;
static std::mutex g_host_lock;

uint32_t HostThunk(X86Func* fn) {
    std::lock_guard<std::mutex> lock(g_host_lock);
    for (size_t i = 0; i < g_host_thunks.size(); i++)
        if (g_host_thunks[i] == fn) return kHostThunkBase + uint32_t(i) * 4;
    g_host_thunks.push_back(fn);
    return kHostThunkBase + uint32_t(g_host_thunks.size() - 1) * 4;
}

uint32_t KernelThunkAddress(uint32_t ordinal) { return kKernelThunkBase + ordinal * 4; }

}  // namespace dispatch

// MPayne-nx (2026-11-28) diagnostic, XBE_ICALL_STATS set (the PC build): indirect calls counted by call site (the
// return address the call pushed, [esp]; a jump through a pointer counts under its caller's return address instead)
// and target; every 30 s the 400 most frequent pairs go to the log. They give the recompiler's [icall] table: a direct
// call to a site's usual target, tested in place, before the general dispatch. The PC build only: on the Switch the
// test alone (a function-local static's guard, an acquire load, on every call) gave x86_icall a stack frame and took
// away its tail call, about 0.6 ms a frame in Docks B-1 (series a6: D1 against D2)
#if !defined(__SWITCH__)
namespace {
bool IcallStatsOn() {
    static const bool on = std::getenv("XBE_ICALL_STATS") != nullptr;
    return on;
}
void IcallCount(X86Context& ctx, uint32_t target) {
    static std::mutex m;
    static std::unordered_map<uint64_t, uint64_t> counts;
    static auto t0 = std::chrono::steady_clock::now();
    const uint32_t ret = kernel::R32(ctx.esp);
    std::lock_guard<std::mutex> lock(m);
    counts[uint64_t(ret) << 32 | target]++;
    if (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(30)) return;
    t0 = std::chrono::steady_clock::now();
    std::vector<std::pair<uint64_t, uint64_t>> v(counts.begin(), counts.end());
    counts.clear();
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    uint64_t all = 0;
    for (const auto& e : v) all += e.second;
    LOGI("icall: %llu calls in 30 s, %zu site and target pairs", (unsigned long long)all, v.size());
    for (size_t i = 0; i < v.size() && i < 400; i++)
        LOGI("icall: site %08X target %08X %llu", uint32_t(v[i].first >> 32), uint32_t(v[i].first),
             (unsigned long long)v[i].second);
}
}  // namespace
#endif

void x86_icall(X86Context& ctx, uint8_t* base, uint32_t target) {
#if !defined(__SWITCH__)
    if (IcallStatsOn()) IcallCount(ctx, target);
#endif
    ctx.last_icall = target;
    // MP2-nx: a small per-thread cache of recent targets in front of the address-indexed tables (the function table
    // spans the whole code range, about 25 MB, so a lookup was a cache miss or two: x86_icall was 1.7% of the title's
    // thread on the console, run 9). Only targets that are not catch continuations go in (that set is fixed at boot).
    // MPayne-nx (2026-11-25): the cache lives in the context (one per guest thread), not in a thread_local
    X86Context::ICache& e = ctx.icache[(target ^ (target >> 9)) & 511];
    if (e.guest == target && e.f) {
        e.f(ctx, base);
        return;
    }
    if (target >= g_lo && target < g_hi && g_continuation[target - g_lo]) throw X86Resume{target, ctx.esp};
    if (X86Func* f = dispatch::Find(target)) {
        e.guest = target;
        e.f = f;
        e.rf = nullptr;  // (2026-11-30) never another target's register entry: x86_icall_reg fills it on its own miss
        f(ctx, base);
        return;
    }
    if (target >= kKernelThunkBase && target < kKernelThunkBase + 400 * 4) {
        x86_kernel(ctx, base, (target - kKernelThunkBase) / 4);
        return;
    }
    if (target >= dispatch::kHostThunkBase) {
        size_t i = (target - dispatch::kHostThunkBase) / 4;
        X86Func* f = nullptr;
        {
            std::lock_guard<std::mutex> lock(dispatch::g_host_lock);
            if (i < dispatch::g_host_thunks.size()) f = dispatch::g_host_thunks[i];
        }
        if (f) {
            f(ctx, base);
            return;
        }
    }
    uint32_t ret = kernel::R32(ctx.esp);
    LOGE("indirect call to %08X has no recompiled function (return address %08X, esp %08X)", target, ret, ctx.esp);
    LOGE("add 0x%X to [functions] in the image's config/*.toml and rebuild", target);
    x86_trap(ctx, ret, "indirect call to unknown code");
}

// (2026-11-30) [xbe] reg_calls: the register entry of a guest function, or null (X86RegMappings is sorted by guest)
static X86RegFunc* FindReg(uint32_t guest) {
    size_t lo = 0, hi = X86RegMappingCount;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        const uint32_t g = X86RegMappings[mid].guest;
        if (g == guest) return X86RegMappings[mid].host;
        if (g < guest) lo = mid + 1;
        else hi = mid;
    }
    return nullptr;
}

X86Regs x86_icall_reg(X86Context& ctx, uint8_t* base, uint32_t target, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx,
                      uint32_t a_esp) {
    X86Context::ICache& e = ctx.icache[(target ^ (target >> 9)) & 511];
#if !defined(__SWITCH__)
    if (IcallStatsOn()) {
        ctx.esp = a_esp;
        IcallCount(ctx, target);
    }
#endif
    if (e.guest == target && e.rf) {
        ctx.last_icall = target;
        return e.rf(ctx, base, a_eax, a_ecx, a_edx, a_esp);
    }
    // a miss: a target with a register entry that is not a catch continuation goes into the cache (both entries)
    const bool cont = target >= g_lo && target < g_hi && g_continuation[target - g_lo];
    if (!cont) {
        if (X86RegFunc* rf = FindReg(target)) {
            if (X86Func* f = dispatch::Find(target)) {
                e.guest = target;
                e.f = f;
                e.rf = rf;
                ctx.last_icall = target;
                return rf(ctx, base, a_eax, a_ecx, a_edx, a_esp);
            }
        }
    }
    ctx.eax = a_eax;
    ctx.ecx = a_ecx;
    ctx.edx = a_edx;
    ctx.esp = a_esp;
    x86_icall(ctx, base, target);
    return X86Regs{ctx.eax, ctx.ecx, ctx.edx, ctx.esp};
}

void x86_resume(X86Context& ctx, uint8_t* base, const X86Resume& r) {
    // (2026-11-29) the first few catches noted: whether a run took the path series a13 opened to csr_locals
    static std::atomic<int> resumes{0};
    if (resumes.fetch_add(1, std::memory_order_relaxed) < 5)
        LOGI("eh: resume at catch continuation %08X, esp %08X", r.target, r.esp);
    ctx.esp = r.esp;
    dispatch::Find(r.target)(ctx, base);
}

void x86_kernel(X86Context& ctx, uint8_t* base, uint32_t ordinal) {
    if (ordinal < 400 && g_exports[ordinal].fn) {
        g_exports[ordinal].fn(ctx, base);
        return;
    }
    LOGE("kernel export %u (%s) is not implemented, return address %08X", ordinal, kernel::ExportName(ordinal),
         kernel::R32(ctx.esp));
    x86_trap(ctx, kernel::R32(ctx.esp), "unimplemented kernel export");
}

namespace kernel {

void RegisterExport(uint32_t ordinal, const char* name, KernelFn fn) {
    g_exports[ordinal].name = name;
    g_exports[ordinal].fn = fn;
}

static uint32_t g_kdata_next = mem::kKernelDataBase + 0x1000;

uint32_t RegisterData(uint32_t ordinal, const char* name, uint32_t size) {
    static std::mutex m;
    std::lock_guard<std::mutex> lock(m);
    if (g_exports[ordinal].data) return g_exports[ordinal].data;
    uint32_t a = (g_kdata_next + 15) & ~15u;
    g_kdata_next = a + ((size + 15) & ~15u);
    g_exports[ordinal].name = name;
    g_exports[ordinal].data = a;
    return a;
}

uint32_t DataAddress(uint32_t ordinal) { return ordinal < 400 ? g_exports[ordinal].data : 0; }
const char* ExportName(uint32_t ordinal) { return ordinal < 400 && g_exports[ordinal].name ? g_exports[ordinal].name : OrdinalName(ordinal); }
bool HasExport(uint32_t ordinal) { return ordinal < 400 && (g_exports[ordinal].fn || g_exports[ordinal].data); }

uint32_t CallGuest(X86Context& ctx, uint32_t fn, const uint32_t* args, size_t count) {
    // the D3D and DirectSound hooks call this several times a draw: no heap, only the registers put back are kept
    struct {
        uint32_t eax, ecx, edx, ebx, esi, edi, ebp;
    } saved{ctx.eax, ctx.ecx, ctx.edx, ctx.ebx, ctx.esi, ctx.edi, ctx.ebp};
    uint32_t esp = ctx.esp;
    for (const uint32_t* p = args + count; p != args;) {
        ctx.esp -= 4;
        W32(ctx.esp, *--p);
    }
    ctx.esp -= 4;
    W32(ctx.esp, 0xFFFFFFF0u);  // never used as a target, calls return through the host stack
    x86_icall(ctx, g_base, fn);
    uint32_t result = ctx.eax;
    ctx.eax = saved.eax;
    ctx.ecx = saved.ecx;
    ctx.edx = saved.edx;
    ctx.ebx = saved.ebx;
    ctx.esi = saved.esi;
    ctx.edi = saved.edi;
    ctx.ebp = saved.ebp;
    ctx.esp = esp;
    return result;
}

}  // namespace kernel

namespace kernel {
// return addresses found on the guest stack, the cheapest way to place a guest event
void LogGuestStack(X86Context& ctx, int words) {
    LOGE("  eax %08X ecx %08X edx %08X ebx %08X esp %08X ebp %08X esi %08X edi %08X", ctx.eax, ctx.ecx, ctx.edx, ctx.ebx,
         ctx.esp, ctx.ebp, ctx.esi, ctx.edi);
    for (int i = 0; i < words; i++) {
        uint32_t a = ctx.esp + uint32_t(i) * 4;
        if (!mem::IsCommitted(a)) break;
        uint32_t v = R32(a);
        if (v >= X86CodeBase && v < X86CodeEnd) LOGE("  [esp+%03X] %08X", i * 4, v);
    }
}
}  // namespace kernel

void x86_trap(X86Context& ctx, uint32_t va, const char* what) {
    LOGE("guest trap at %08X: %s", va, what);
    kernel::LogGuestStack(ctx, 64);
    logx::Flush();
#ifdef _WIN32
    __debugbreak();
#endif
    std::abort();
}

uint32_t x86_trace(X86Context& ctx, uint32_t va, uint32_t ret) {
    using kernel::R32;
    if (!ret) {
        ret = R32(ctx.esp);
        LOGI("trace %08X from %08X (%08X, %08X, %08X, %08X) ecx %08X", va, ret, R32(ctx.esp + 4), R32(ctx.esp + 8),
             R32(ctx.esp + 12), R32(ctx.esp + 16), ctx.ecx);
    } else {
        LOGI("trace %08X returned %08X to %08X", va, ctx.eax, ret);
    }
    return ret;
}

void x86_priv(X86Context& ctx, uint32_t va, const char* what) {
    static std::mutex m;
    static std::unordered_set<uint32_t> seen;
    std::lock_guard<std::mutex> lock(m);
    if (seen.insert(va).second) LOGW("privileged instruction %s at %08X ignored", what, va);
    (void)ctx;
}

// the guest measured time against a 733.33 MHz time stamp counter
uint64_t x86_rdtsc() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    auto ns = duration_cast<nanoseconds>(steady_clock::now() - start).count();
    uint64_t sec = uint64_t(ns) / 1000000000ull, rem = uint64_t(ns) % 1000000000ull;
    return sec * 733333333ull + rem * 733333333ull / 1000000000ull;
}

void x86_cpuid(X86Context& ctx) {
    switch (ctx.eax) {
        case 0:
            ctx.eax = 2;
            ctx.ebx = 0x756E6547;  // GenuineIntel
            ctx.edx = 0x49656E69;
            ctx.ecx = 0x6C65746E;
            break;
        case 1:
            ctx.eax = 0x0000068A;  // family 6 model 8, Pentium III Coppermine
            ctx.ebx = 0;
            ctx.ecx = 0;
            ctx.edx = 0x0383F9FF;  // fpu tsc cx8 cmov mmx fxsr sse
            break;
        default:
            ctx.eax = ctx.ebx = ctx.ecx = ctx.edx = 0;
            break;
    }
}
