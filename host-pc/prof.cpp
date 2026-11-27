// MPayne-nx: a sampling profiler for the PC test build, the PC's counterpart of host-switch/prof.cpp. The PC's costs are
// not the console's (a proxy only: it shows what a stretch of the game is made of, not how long it takes there).
// A thread wakes every millisecond, finds the process's threads that ran during the last one (their cycle counts
// moved by over a quarter of a millisecond's worth), pauses each, reads its context and walks its stack with the
// exe's and the system's unwind data (RtlVirtualUnwind), and lets it run again. A record keeps up to seven frames
// inside the exe as offsets from its base; a sample in a DLL (the C library's memcpy, the driver, a wait) keeps the
// DLL's index in a module list and the exe frames under it. Records go every 10 s to <log name>.prof beside the log
// (a new file each run), the modules to <log name>.modules.txt; tools/pcprof_report.py makes tables from them with
// the run's PDB. Nothing is resolved here, and nothing allocates while a thread is paused.
//
// On with MP_PC_PROF=1 in the environment; MP_PC_PROF_AFTER=<s> (default 5) starts it later; MP_PC_PROF_ALL=1 samples
// waiting threads too.
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <intrin.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"

namespace pcprof {
namespace {

struct Rec {
    float t;          // seconds on the profiler's clock (the "pcprof: on" log line gives the log's time of 0)
    uint32_t tid;     // the OS thread id
    uint32_t flags;   // bit 0: the sample's pc was in a DLL, whose module index is in bits 8-15
    uint32_t pc[7];   // offsets into the exe, innermost first; 0 ends the list
};
static_assert(sizeof(Rec) == 40, "40-byte records");

constexpr int kMaxThreads = 96;
constexpr int kMaxModules = 255;

struct Thr {
    DWORD tid = 0;
    HANDLE h = nullptr;
    ULONG64 cycles = 0;
    bool seen = false;
};

uint64_t g_exe_base = 0, g_exe_end = 0;
std::chrono::steady_clock::time_point g_t0;

struct Mod {
    uint64_t base, end;
};
Mod g_mods[kMaxModules];
int g_nmods = 0;
std::vector<std::string> g_mod_names;

void RefreshModules() {
    HMODULE hs[kMaxModules];
    DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), hs, sizeof(hs), &need)) return;
    int n = int(std::min<DWORD>(need / sizeof(HMODULE), kMaxModules));
    for (int i = 0; i < n; i++) {
        MODULEINFO mi{};
        if (!GetModuleInformation(GetCurrentProcess(), hs[i], &mi, sizeof(mi))) continue;
        uint64_t b = uint64_t(uintptr_t(mi.lpBaseOfDll));
        bool known = false;
        for (int k = 0; k < g_nmods; k++)
            if (g_mods[k].base == b) known = true;
        if (known || g_nmods >= kMaxModules) continue;
        char name[MAX_PATH] = {};
        GetModuleBaseNameA(GetCurrentProcess(), hs[i], name, sizeof(name));
        g_mods[g_nmods++] = {b, b + mi.SizeOfImage};
        g_mod_names.push_back(name);
    }
}

int ModuleOf(uint64_t pc) {
    for (int k = 0; k < g_nmods; k++)
        if (pc >= g_mods[k].base && pc < g_mods[k].end) return k;
    return 0xFF;
}

bool InExe(uint64_t pc) { return pc >= g_exe_base && pc < g_exe_end; }

// the paused thread's stack, from its context: no allocation, no locks of our own
void Walk(CONTEXT ctx, Rec& r) {
    const uint64_t sp0 = ctx.Rsp;
    int n = 0;
    for (int i = 0; i < 48 && n < 7; i++) {
        const uint64_t pc = ctx.Rip;
        if (!pc) break;
        if (InExe(pc)) r.pc[n++] = uint32_t(pc - g_exe_base);
        else if (!n && !(r.flags & 1)) r.flags |= 1u | uint32_t(ModuleOf(pc)) << 8;
        DWORD64 base = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(pc, &base, nullptr);
        if (!fn) {  // a leaf: the return address is on top of the stack
            if (ctx.Rsp < sp0 || ctx.Rsp > sp0 + (80ull << 20)) break;
            ctx.Rip = *reinterpret_cast<const DWORD64*>(ctx.Rsp);
            ctx.Rsp += 8;
        } else {
            PVOID data = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, pc, fn, &ctx, &data, &frame, nullptr);
        }
        if (ctx.Rsp < sp0 || ctx.Rsp > sp0 + (80ull << 20)) break;
    }
}

void Run(double after) {
    std::this_thread::sleep_for(std::chrono::duration<double>(after));
    MODULEINFO mi{};
    GetModuleInformation(GetCurrentProcess(), GetModuleHandleW(nullptr), &mi, sizeof(mi));
    g_exe_base = uint64_t(uintptr_t(mi.lpBaseOfDll));
    g_exe_end = g_exe_base + mi.SizeOfImage;
    RefreshModules();
    // the cycle counter's rate, for "ran during the last millisecond"
    const uint64_t c0 = __rdtsc();
    const auto w0 = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const double per_ms = double(__rdtsc() - c0) /
                          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - w0).count();
    // MP_PC_PROF_ALL=1: every thread every time, waiting ones too (where a thread waits: the DLL table below its frame)
    const char* all = std::getenv("MP_PC_PROF_ALL");
    const ULONG64 busy = all && *all == '1' ? 0 : ULONG64(per_ms / 4);

    std::string base = logx::Path();
    if (base.size() > 4 && base.compare(base.size() - 4, 4, ".log") == 0) base.resize(base.size() - 4);
    const std::string path = base + ".prof", mods_path = base + ".modules.txt";
    g_t0 = std::chrono::steady_clock::now();
    LOGI("pcprof: on, every 1 ms, %s; records to %s", busy ? "threads that ran over 0.25 ms of the last" : "every thread",
         path.c_str());

    std::vector<Rec> recs;
    recs.reserve(200000);
    Thr thr[kMaxThreads];
    int nthr = 0;
    const DWORD self = GetCurrentThreadId(), pid = GetCurrentProcessId();
    auto t_list = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    auto t_flush = std::chrono::steady_clock::now();
    for (;;) {
        Sleep(1);
        const auto now = std::chrono::steady_clock::now();
        if (now - t_list > std::chrono::milliseconds(100)) {  // the process's threads
            t_list = now;
            for (int i = 0; i < nthr; i++) thr[i].seen = false;
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            THREADENTRY32 te{sizeof(te)};
            for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
                if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
                int k = 0;
                while (k < nthr && thr[k].tid != te.th32ThreadID) k++;
                if (k == nthr && nthr < kMaxThreads) {
                    HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE,
                                          te.th32ThreadID);
                    if (!h) continue;
                    thr[nthr++] = {te.th32ThreadID, h, 0, true};
                    QueryThreadCycleTime(h, &thr[k].cycles);
                    continue;
                }
                if (k < nthr) thr[k].seen = true;
            }
            CloseHandle(snap);
            for (int i = 0; i < nthr;) {  // gone threads
                if (thr[i].seen) { i++; continue; }
                CloseHandle(thr[i].h);
                thr[i] = thr[--nthr];
            }
        }
        const float t = std::chrono::duration<float>(now - g_t0).count();
        for (int i = 0; i < nthr; i++) {
            ULONG64 c = 0;
            if (!QueryThreadCycleTime(thr[i].h, &c)) continue;
            const ULONG64 d = c - thr[i].cycles;
            thr[i].cycles = c;
            if (d < busy || recs.size() == recs.capacity()) continue;
            if (SuspendThread(thr[i].h) == DWORD(-1)) continue;
            CONTEXT ctx{};
            ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
            if (GetThreadContext(thr[i].h, &ctx)) {
                Rec r{};
                r.t = t;
                r.tid = thr[i].tid;
                Walk(ctx, r);
                if (r.pc[0] || (r.flags & 1)) recs.push_back(r);
            }
            ResumeThread(thr[i].h);
        }
        if (now - t_flush > std::chrono::seconds(10)) {
            t_flush = now;
            RefreshModules();
            if (FILE* f = std::fopen(path.c_str(), "ab")) {
                std::fwrite(recs.data(), sizeof(Rec), recs.size(), f);
                std::fclose(f);
            }
            if (FILE* f = std::fopen(mods_path.c_str(), "w")) {
                for (size_t k = 0; k < g_mod_names.size(); k++)
                    std::fprintf(f, "%zu %s %llX %llX\n", k, g_mod_names[k].c_str(),
                                 (unsigned long long)g_mods[k].base, (unsigned long long)(g_mods[k].end - g_mods[k].base));
                std::fprintf(f, "exe %llX %llX\n", (unsigned long long)g_exe_base,
                             (unsigned long long)(g_exe_end - g_exe_base));
                std::fclose(f);
            }
            LOGI("pcprof: %zu samples written", recs.size());
            recs.clear();
        }
    }
}

}  // namespace

void Start() {
    const char* on = std::getenv("MP_PC_PROF");
    if (!on || !*on || *on == '0') return;
    const char* a = std::getenv("MP_PC_PROF_AFTER");
    const double after = a ? std::atof(a) : 5.0;
    std::thread([after] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        Run(after);
    }).detach();
}

}  // namespace pcprof
