#pragma once
#include <cstdint>

union X86Xmm {
    float f[4];
    uint32_t u[4];
    int32_t i[4];
    uint64_t q[2];
};

struct X86Context;
using X86Func = void(X86Context& __restrict ctx, uint8_t* base);

struct alignas(64) X86Context {
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
    uint32_t cf, zf, sf, of, pf;  // only live across tail calls, functions keep flags in locals
    uint32_t df;
    uint32_t xflags;  // AC and ID, kept so feature probes see them toggle
    uint32_t fs_base;
    uint32_t top;  // x87 stack top
    uint16_t fcw, fsw;
    uint32_t mxcsr;
    double st[8];
    uint64_t mm[8];
    X86Xmm xmm[8];
    // runtime owned
    uint32_t thread_handle;
    uint32_t last_icall;
    void* host;
    // MPayne-nx (2026-11-25): x86_icall's cache of recent indirect-call targets, per thread here rather than thread_local
    // (devkitA64 reaches thread_local through a call to __aarch64_read_tp on every access: 0.8 % of Max Payne's
    // title thread on the console). Zeroed with the context.
    struct ICache {
        uint32_t guest;
        X86Func* f;
    } icache[512] = {};
};

struct X86FuncMapping {
    uint32_t guest;
    X86Func* host;
};

// produced by the recompiler
extern const X86FuncMapping X86FuncMappings[];
extern const uint32_t X86Continuations[];  // zero terminated
extern const uint32_t X86CodeBase, X86CodeEnd, X86ImageBase, X86ImageEnd, X86EntryPoint, X86KernelThunk;
