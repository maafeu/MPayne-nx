#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

#include "x86_context.h"

#if defined(__SWITCH__) && defined(__GNUC__) && !defined(__clang__)
// devkitA64's GCC stops with an internal error (aarch64_function_arg_alignment) when a value of an aligned(1) type is
// passed to a function, as std::pow(double(X86_MEMF64(...)), ...) does. The Switch's CPU loads and stores unaligned
// on normal memory, as the earlier xboxrecomp port's plain guest pointers relied on, so natural types do here.
typedef uint16_t __attribute__((may_alias)) x86_u16u;
typedef uint32_t __attribute__((may_alias)) x86_u32u;
typedef uint64_t __attribute__((may_alias)) x86_u64u;
typedef float __attribute__((may_alias)) x86_f32u;
typedef double __attribute__((may_alias)) x86_f64u;
#else
typedef uint16_t __attribute__((aligned(1), may_alias)) x86_u16u;
typedef uint32_t __attribute__((aligned(1), may_alias)) x86_u32u;
typedef uint64_t __attribute__((aligned(1), may_alias)) x86_u64u;
typedef float __attribute__((aligned(1), may_alias)) x86_f32u;
typedef double __attribute__((aligned(1), may_alias)) x86_f64u;
#endif

#define X86_MEM8(a) (*(uint8_t*)(base + (uint32_t)(a)))
#define X86_MEM16(a) (*(x86_u16u*)(base + (uint32_t)(a)))
#define X86_MEM32(a) (*(x86_u32u*)(base + (uint32_t)(a)))
#define X86_MEM64(a) (*(x86_u64u*)(base + (uint32_t)(a)))
#define X86_MEMF32(a) (*(x86_f32u*)(base + (uint32_t)(a)))
#define X86_MEMF64(a) (*(x86_f64u*)(base + (uint32_t)(a)))
#define X86_PTR(T, a) ((T*)(base + (uint32_t)(a)))

// MPayne-nx (2026-11-27): the generated code's own accesses. Its address temp is either a 32-bit guest address, zero
// extended as above, or, for one register plus a small displacement, a 64-bit offset the generator built so that it
// does not wrap at 4 GB (codegen.cpp, AddrExpr), taken as it is: the displacement then goes into the host load's own
// offset. Host code keeps the macros above.
template <class A>
inline uint64_t x86_goff(A a) {
    if constexpr (sizeof(A) > 4) return uint64_t(a);
    else return uint64_t(uint32_t(a));
}
#define X86_GMEM8(a) (*(uint8_t*)(base + x86_goff(a)))
#define X86_GMEM16(a) (*(x86_u16u*)(base + x86_goff(a)))
#define X86_GMEM32(a) (*(x86_u32u*)(base + x86_goff(a)))
#define X86_GMEM64(a) (*(x86_u64u*)(base + x86_goff(a)))
#define X86_GMEMF32(a) (*(x86_f32u*)(base + x86_goff(a)))
#define X86_GMEMF64(a) (*(x86_f64u*)(base + x86_goff(a)))
#define X86_GPTR(T, a) ((T*)(base + x86_goff(a)))

// MPayne-nx (2026-11-30), [xbe] reg_calls: a recompiled function's body takes eax, ecx, edx and esp as arguments and
// gives them back (a 16-byte struct, returned in x0 and x1 on AArch64), so a direct call between recompiled functions
// passes them in host registers instead of storing them to the context and loading them back on both sides. Its entries:
//   __body__sub_X   the body (X86_BODY), never replaced
//   __reg__sub_X    what direct calls use: weak, forwarding to the body (X86_REG_FWD)
//   __imp__sub_X    the context entry (X86_GEN_FUNC): the registers from the context, the body, back to the context
//   sub_X           weak, calls __imp__sub_X, as before: indirect calls, the runtime, hooks and natives use it
// A host definition of sub_X (X86_FUNC: a native, an HLE function) also defines a strong __reg__sub_X that hands the
// registers to it through the context, so a direct call never goes past a host definition. The context stays exact
// wherever something else can read it: a body writes its registers back before every call through the context, helper,
// hook, trap and tail transfer, as under vol_locals; only between a direct call and its callee's return does the
// context's copy of the four go stale, and nothing reads it there (the PC test build poisons it at each body's entry)
// (X86Regs: cpu/x86_context.h)
#define X86_BODY_SIG(name)                                                                                   \
    X86Regs name(X86Context& __restrict ctx, uint8_t* base, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx, \
                 uint32_t a_esp)
#define X86_REG_EXTERN(name) extern "C" X86_BODY_SIG(name)
// the generated code's own entries (no forwarder: X86_FUNC below adds one for host definitions)
#define X86_GEN_FUNC(name) extern "C" void name(X86Context& __restrict ctx, uint8_t* base)
#define X86_FUNC(name) X86_FUNC_FWD_(name)
#define X86_FUNC_FWD_(name)                                                                       \
    extern "C" void name(X86Context& __restrict ctx, uint8_t* base);                              \
    extern "C" [[gnu::always_inline]] X86_BODY_SIG(__reg__##name) {                               \
        ctx.eax = a_eax;                                                                          \
        ctx.ecx = a_ecx;                                                                          \
        ctx.edx = a_edx;                                                                          \
        ctx.esp = a_esp;                                                                          \
        name(ctx, base);                                                                          \
        return X86Regs{ctx.eax, ctx.ecx, ctx.edx, ctx.esp};                                       \
    }                                                                                             \
    extern "C" void name(X86Context& __restrict ctx, uint8_t* base)
// (2026-11-30) a host definition that brings its own __reg__ entry (written next to it): no forwarder
#define X86_FUNC_OWNREG(name) extern "C" void name(X86Context& __restrict ctx, uint8_t* base)
#define X86_EXTERN_FUNC(name) extern "C" void name(X86Context& __restrict ctx, uint8_t* base)
// noinline keeps every call going through the weak symbol, so a hand-written definition elsewhere takes it over at
// link time. MPayne-nx (2026-11-25): with link-time optimisation (X86_LTO_INLINE, set by PORT_LTO) the linker tells the
// compiler which definition prevails and a preempted weak body is never inlined, so noinline is not needed there,
// and it kept LTO from inlining anything (Max Payne's console LTO run: the same 141 calls to a 36-byte matrix copy)
#if defined(X86_LTO_INLINE)
#define X86_WEAK_ATTRS __attribute__((weak))
#else
#define X86_WEAK_ATTRS __attribute__((weak, noinline))
#endif
#define X86_WEAK_FUNC(name, impl) \
    extern "C" X86_WEAK_ATTRS void name(X86Context& __restrict ctx, uint8_t* base) { impl(ctx, base); }
// MPayne-nx (2026-11-29), [hot] funcs: the functions a console profile found running go into .text.hot.<name>
// sections, which libnx's switch.ld places together ahead of the rest of .text: about 1.8 MB of hot code instead of
// spread over 17 MB (fewer instruction TLB and cache misses). Placement only; the code is the same. Elsewhere a no-op
#if defined(__SWITCH__)
#define X86_HOT_SECTION(name) __attribute__((section(".text.hot." #name)))
#else
#define X86_HOT_SECTION(name)
#endif
#define X86_FUNC_HOT(name) extern "C" X86_HOT_SECTION(name) void name(X86Context& __restrict ctx, uint8_t* base)
#define X86_WEAK_FUNC_HOT(name, impl)                                                                            \
    extern "C" X86_WEAK_ATTRS X86_HOT_SECTION(name) void name(X86Context& __restrict ctx, uint8_t* base) {         \
        impl(ctx, base);                                                                                          \
    }
// [xbe] reg_calls (above): the body, its weak direct-call entry, the context entry's call of it, a direct call's
// site (eax/ecx/edx/esp in the caller's locals l_*, as vol_locals keeps them) and a body's two kinds of return
#define X86_BODY(name) extern "C" X86_BODY_SIG(name)
#define X86_BODY_HOT(name) extern "C" X86_HOT_SECTION(name) X86_BODY_SIG(name)
#define X86_REG_FWD(name, body) \
    extern "C" X86_WEAK_ATTRS X86_BODY_SIG(name) { return body(ctx, base, a_eax, a_ecx, a_edx, a_esp); }
#define X86_REG_FWD_HOT(name, body)                                       \
    extern "C" X86_WEAK_ATTRS X86_HOT_SECTION(name) X86_BODY_SIG(name) { \
        return body(ctx, base, a_eax, a_ecx, a_edx, a_esp);               \
    }
#define X86_GEN_FUNC_HOT(name) X86_FUNC_HOT(name)
// [xbe] reg_inline (MPayne-nx, 2026-12-01, series a44): the body and its direct-call entry always_inline under link-time
// optimisation, so each X86_RCALL of it takes the body in place with the four in host registers. The entry is not weak
// (GCC does not inline a body that can be replaced at link time), so a listed function cannot have a host __reg__
// entry. Without LTO, as the plain ones
#if defined(X86_LTO_INLINE)
#define X86_BODY_INL(name) extern "C" [[gnu::always_inline]] X86_BODY_SIG(name)
#define X86_REG_FWD_INL(name, body)                                             \
    extern "C" [[gnu::always_inline]] X86_BODY_SIG(name) {                      \
        return body(ctx, base, a_eax, a_ecx, a_edx, a_esp);                     \
    }
#else
#define X86_BODY_INL(name) X86_BODY(name)
#define X86_REG_FWD_INL(name, body) X86_REG_FWD(name, body)
#endif
#define X86_CTX_CALL_BODY(body)                                                          \
    do {                                                                                 \
        const X86Regs x86_r = body(ctx, base, ctx.eax, ctx.ecx, ctx.edx, ctx.esp);      \
        ctx.eax = x86_r.eax;                                                             \
        ctx.ecx = x86_r.ecx;                                                             \
        ctx.edx = x86_r.edx;                                                             \
        ctx.esp = x86_r.esp;                                                             \
    } while (0)
#define X86_RCALL(name)                                                                  \
    do {                                                                                 \
        const X86Regs x86_r = __reg__##name(ctx, base, l_eax, l_ecx, l_edx, l_esp);     \
        l_eax = x86_r.eax;                                                               \
        l_ecx = x86_r.ecx;                                                               \
        l_edx = x86_r.edx;                                                               \
        l_esp = x86_r.esp;                                                               \
    } while (0)
#define X86_RRET_L return X86Regs{l_eax, l_ecx, l_edx, l_esp}
#define X86_RRET_CTX return X86Regs{ctx.eax, ctx.ecx, ctx.edx, ctx.esp}
// the PC test build with XBE_LCS_POISON=1: the context's four poisoned at each body's entry, where they are stale when
// a direct call came in, so a body that read them anyway would compute with garbage. Nothing on the Switch
#if !defined(__SWITCH__)
#define X86_REG_POISON()                                    \
    do {                                                    \
        if (__builtin_expect(x86_lcs_poison, 0)) {          \
            ctx.eax = 0xB0B000A0u;                          \
            ctx.ecx = 0xB0B000C0u;                          \
            ctx.edx = 0xB0B000D0u;                          \
            ctx.esp = 0xB0B000E0u;                          \
        }                                                   \
    } while (0)
#else
#define X86_REG_POISON() ((void)0)
#endif
// MPayne-nx (2026-11-27): an indirect call through x86_icall. With X86_ICALL_INLINE defined (a build option, through
// PORT_LTO_EXTRA) it tests x86_icall's per-thread cache of recent targets in place instead, so a hit calls the target
// straight from the generated code; a miss, or x86_icall_fast false (an in-run A/B's B half), goes through x86_icall.
// The cache never holds a catch continuation (x86_icall's own first step relies on the same), so the target called is
// the same either way. Max Payne's console: the in-place test gained 0.22 ms in an in-run A/B, but the 8,022 copies
// (504 KB) cost the rest of the code more: plain calls ran 0.28 ms a frame faster (docs/MP-notes.md, K and K2)
extern "C" bool x86_icall_fast;
// MPayne-nx (2026-11-28): [icall] sites call their usual target directly while this is true; a game clears it for an
// in-run A/B's B half (ab_target "ipred"), when every indirect call goes through X86_ICALL as before
extern "C" bool x86_ipred_on;
// MPayne-nx (2026-11-29), [xbe] csr_locals: every call in a function that keeps registers in host locals is
// X86_LCS_PRE(mask) ... X86_LCS_POST(mask, site) (bit 0 ebx, 1 esi, 2 edi, 3 ebp; site the return address). On the PC
// test build with XBE_LCS_POISON=1 the context's copies of those registers hold a poison value through the call, so a
// callee that read one as an input would compute with garbage, and must find it unchanged after (a callee that did not
// preserve one is reported), then get the function's entry values back (e_<reg>, which such a function declares).
// Nothing on the Switch
#if !defined(__SWITCH__)
extern "C" bool x86_lcs_poison;
extern "C" void x86_lcs_report(uint32_t site, int reg, uint32_t got);
#define X86_LCS_PRE(m)                                     \
    do {                                                   \
        if (__builtin_expect(x86_lcs_poison, 0)) {         \
            if ((m) & 1) ctx.ebx = 0xB0B00001u;            \
            if ((m) & 2) ctx.esi = 0xB0B00002u;            \
            if ((m) & 4) ctx.edi = 0xB0B00004u;            \
            if ((m) & 8) ctx.ebp = 0xB0B00008u;            \
        }                                                  \
    } while (0)
#define X86_LCS_POST(m, site)                                                                     \
    do {                                                                                          \
        if (__builtin_expect(x86_lcs_poison, 0)) {                                                \
            if (((m) & 1) && ctx.ebx != 0xB0B00001u) x86_lcs_report((site), 0, ctx.ebx);         \
            if (((m) & 2) && ctx.esi != 0xB0B00002u) x86_lcs_report((site), 1, ctx.esi);         \
            if (((m) & 4) && ctx.edi != 0xB0B00004u) x86_lcs_report((site), 2, ctx.edi);         \
            if (((m) & 8) && ctx.ebp != 0xB0B00008u) x86_lcs_report((site), 3, ctx.ebp);         \
            if ((m) & 1) ctx.ebx = e_ebx;                                                         \
            if ((m) & 2) ctx.esi = e_esi;                                                         \
            if ((m) & 4) ctx.edi = e_edi;                                                         \
            if ((m) & 8) ctx.ebp = e_ebp;                                                         \
        }                                                                                         \
    } while (0)
#else
#define X86_LCS_PRE(m) ((void)0)
#define X86_LCS_POST(m, site) ((void)0)
#endif
// MPayne-nx (2026-11-29, series a19), [xbe] esp_known: after a direct call to a function whose every ret pops n bytes
// past the return address and which moves esp only in the regular ways (recompiler, CodeGen::EspRet), the caller's
// esp is its esp before the return address's push plus n, so it is computed instead of read back from the context
// (where the callee has just stored it: a store and a load on the path of the next stack access). The PC build checks
// that against the context at every such site, reports a difference, and goes on with the context's value
#if defined(__SWITCH__)
#define X86_ESP_POST(n, site) (l_esp += (n))
#else
extern "C" void x86_esp_report(uint32_t site, uint32_t got, uint32_t want);
#define X86_ESP_POST(n, site)                                                         \
    do {                                                                              \
        if (__builtin_expect(ctx.esp != (uint32_t)(l_esp + (n)), 0))                  \
            x86_esp_report((site), ctx.esp, (uint32_t)(l_esp + (n)));                  \
        l_esp = ctx.esp;                                                              \
    } while (0)
#endif
#if !defined(X86_ICALL_INLINE)
#define X86_ICALL(target) x86_icall(ctx, base, (target))
#else
#define X86_ICALL(target)                                                                               \
    do {                                                                                                \
        const uint32_t x86_t = (target);                                                                \
        X86Context::ICache& x86_e = ctx.icache[(x86_t ^ (x86_t >> 9)) & 511];                           \
        if (__builtin_expect(x86_icall_fast && x86_e.guest == x86_t && x86_e.f != nullptr, 1)) {        \
            ctx.last_icall = x86_t;                                                                     \
            x86_e.f(ctx, base);                                                                         \
        } else {                                                                                        \
            x86_icall(ctx, base, x86_t);                                                                \
        }                                                                                               \
    } while (0)
#endif
// [xbe] inline (MPayne-nx, 2026-11-27): a function placed in every caller. Under link-time optimisation its body and its
// entry are always_inline, so the inliner takes it at each call site: the call and the stores and reloads of the guest
// registers around it go, and its work joins the caller's. While x86_inline_on is false (an in-run A/B's B half) the
// callers use an out-of-line copy, as an ordinary call. The entry is not weak (GCC does not inline a body that can be
// replaced at link time), so a listed function cannot also have a host definition. Without LTO, as X86_FUNC
extern "C" bool x86_inline_on;
#if defined(X86_LTO_INLINE)
#define X86_FUNC_INLINE(name) extern "C" [[gnu::always_inline]] void name(X86Context& __restrict ctx, uint8_t* base)
#define X86_WEAK_FUNC_INL(name, impl)                                                                            \
    extern "C" __attribute__((noinline)) void name##_ool(X86Context& __restrict ctx, uint8_t* base) {            \
        impl(ctx, base);                                                                                         \
    }                                                                                                            \
    extern "C" [[gnu::always_inline]] void name(X86Context& __restrict ctx, uint8_t* base) {                     \
        if (__builtin_expect(x86_inline_on, 1)) impl(ctx, base);                                                 \
        else name##_ool(ctx, base);                                                                              \
    }
#else
#define X86_FUNC_INLINE(name) X86_FUNC(name)
#define X86_WEAK_FUNC_INL(name, impl) X86_WEAK_FUNC(name, impl)
#endif
// [xbe] trace: logs the caller and arguments on entry, eax on return
#define X86_TRACED_FUNC(name, impl, va)                                                                    \
    extern "C" __attribute__((weak, noinline)) void name(X86Context& __restrict ctx, uint8_t* base) {      \
        uint32_t x86_ret = x86_trace(ctx, va, 0);                                                         \
        impl(ctx, base);                                                                                  \
        x86_trace(ctx, va, x86_ret);                                                                      \
    }

#define X86_PUSH32(v)            \
    do {                         \
        uint32_t _v = (v);       \
        ctx.esp -= 4;            \
        X86_MEM32(ctx.esp) = _v; \
    } while (0)
// MPayne-nx (2026-11-29), [xbe] vol_locals: a function keeps eax/ecx/edx/esp in host locals (l_*), written back to the
// context before every call and exit and reloaded after every call. A call's return address goes onto the context's
// esp after that write-back (X86_CPUSH32); every other push moves the local esp (X86_LPUSH32)
#define X86_CPUSH32(v) X86_PUSH32(v)
#define X86_LPUSH32(v)           \
    do {                         \
        uint32_t _v = (v);       \
        l_esp -= 4;              \
        X86_MEM32(l_esp) = _v;   \
    } while (0)

// (2026-11-30) [xbe] ret_skip: a direct call's return address not written, its slot only passed over (the callee
// provably never reaches it: CodeGen::EspRet). The PC test build with XBE_LCS_POISON=1 writes a poison value there
// instead, so a callee that read it after all would compute with garbage; otherwise the PC writes the address as before
#if defined(__SWITCH__)
#define X86_LSKIP32(v) (l_esp -= 4)
#else
#define X86_LSKIP32(v)                                                                  \
    do {                                                                                \
        l_esp -= 4;                                                                     \
        X86_MEM32(l_esp) = __builtin_expect(x86_lcs_poison, 0) ? 0xB0B0DEADu : (uint32_t)(v); \
    } while (0)
#endif
// (2026-11-30) [xbe] save_skip: a prologue save of a register kept in a host local, not stored (the slot only passed
// over), and a restore of it that gives the register its entry value e (CodeGen::SaveSlots: nothing else reaches the
// slot). The PC test build stores the value as before (with XBE_LCS_POISON=1 a poison value instead) and checks at each
// restore that the slot still holds what was stored there, reporting a difference (x86_save_report)
#if defined(__SWITCH__)
#define X86_SAVE_SKIP(v) (l_esp -= 4)
#define X86_RESTORE_SKIP(r, e, site) ((r) = (e), l_esp += 4)
#else
extern "C" void x86_save_report(uint32_t site, uint32_t got, uint32_t want);
#define X86_SAVE_SKIP(v)                                                                        \
    do {                                                                                        \
        l_esp -= 4;                                                                             \
        X86_MEM32(l_esp) = __builtin_expect(x86_lcs_poison, 0) ? 0xB0B05AFEu : (uint32_t)(v);   \
    } while (0)
#define X86_RESTORE_SKIP(r, e, site)                                                            \
    do {                                                                                        \
        const uint32_t x86_w = __builtin_expect(x86_lcs_poison, 0) ? 0xB0B05AFEu : (uint32_t)(e); \
        const uint32_t x86_g = X86_MEM32(l_esp);                                                \
        if (__builtin_expect(x86_g != x86_w, 0)) x86_save_report((site), x86_g, x86_w);         \
        (r) = (e);                                                                              \
        l_esp += 4;                                                                             \
    } while (0)
#endif
#define X86_SAVE_FLAGS() (ctx.cf = cf, ctx.zf = zf, ctx.sf = sf, ctx.of = of, ctx.pf = pf)
// [xbe] reg_icalls: the recompiler's mark for a tail transfer to a register entry (CsrApply makes it X86_SAVE_FLAGS();
// and the callee-saved write-back); as X86_SAVE_FLAGS if one is ever left
#define X86_SAVE_FLAGS_R() X86_SAVE_FLAGS()
#define X86_LOAD_FLAGS() uint32_t cf = ctx.cf, zf = ctx.zf, sf = ctx.sf, of = ctx.of, pf = ctx.pf
// The backward jumps' barrier, so a spin loop reads again the guest memory another thread writes. MPayne-nx
// (2026-11-27): it names the guest's memory (the 4 GB from base) as read and written, no longer all memory. The context
// is __restrict and never guest memory, so the guest registers a loop holds stay in host registers across its jump
// instead of being stored and loaded again every pass; every load of guest memory after the barrier is still made
// again. Each guest thread has its own context, which no other thread writes.
struct X86GuestSpace {
    uint8_t bytes[1ull << 32];
};
#define X86_BARRIER() __asm__ volatile("" : "+m"(*(X86GuestSpace*)base))
#if defined(__aarch64__)
// MPayne-nx (2026-11-27): the same value without __builtin_parity, which AArch64 builds through the vector unit (fmov,
// cnt, addv, fmov: some fifteen cycles on the jump's path after every test that a jp reads). Bit i of 0x9669 is 1 when
// i has an even number of bits set; folding the byte's two halves together keeps its parity.
inline uint32_t x86_parity_even(uint32_t r) { return (0x9669u >> ((r ^ (r >> 4)) & 0xFu)) & 1u; }
#define X86_PARITY(r) x86_parity_even((uint32_t)(r)&0xFF)
#else
#define X86_PARITY(r) ((uint32_t)(__builtin_parity((uint32_t)(r)&0xFF) ^ 1))
#endif

#define X87_ST(i) ctx.st[(ctx.top + (i)) & 7]

// runtime services, implemented in src/cpu/dispatch.cpp
void x86_icall(X86Context& ctx, uint8_t* base, uint32_t target);
// (2026-11-30) [xbe] reg_calls: an indirect call from a register entry's caller, with the four in host registers. A
// target with a register entry is called through it (the per-thread cache holds it next to the context entry);
// anything else (a catch continuation, a kernel or host thunk, a function without one) goes through the context and
// x86_icall, and its four come back from the context
X86Regs x86_icall_reg(X86Context& ctx, uint8_t* base, uint32_t target, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx,
                      uint32_t a_esp);
#define X86_RICALL(target)                                                                         \
    do {                                                                                           \
        const X86Regs x86_r = x86_icall_reg(ctx, base, (target), l_eax, l_ecx, l_edx, l_esp);    \
        l_eax = x86_r.eax;                                                                         \
        l_ecx = x86_r.ecx;                                                                         \
        l_edx = x86_r.edx;                                                                         \
        l_esp = x86_r.esp;                                                                         \
    } while (0)
// a tail transfer from a body to another function's register entry (the flags and the callee-saved four already in
// the context, as before any transfer)
#define X86_RTAIL(name) return __reg__##name(ctx, base, l_eax, l_ecx, l_edx, l_esp)
// a jump to a C++ catch continuation unwinds the host stack to the frame that resumes there (esp as the CRT set it)
struct X86Resume {
    uint32_t target, esp;
};
void x86_resume(X86Context& ctx, uint8_t* base, const X86Resume& r);
void x86_kernel(X86Context& ctx, uint8_t* base, uint32_t ordinal);
[[noreturn]] void x86_trap(X86Context& ctx, uint32_t va, const char* what);
void x86_priv(X86Context& ctx, uint32_t va, const char* what);
uint32_t x86_trace(X86Context& ctx, uint32_t va, uint32_t ret);  // ret 0 on entry, returns the return address
uint64_t x86_rdtsc();
void x86_cpuid(X86Context& ctx);

inline void x87_push(X86Context& ctx, double v) {
    ctx.top = (ctx.top - 1) & 7;
    ctx.st[ctx.top] = v;
}
inline void x87_pop(X86Context& ctx) { ctx.top = (ctx.top + 1) & 7; }

// precision control: results round to 24 bits when the control word asks for it
inline double x87_prec(X86Context& ctx, double v) { return (ctx.fcw & 0x300) ? v : double(float(v)); }

// C0 bit 8, C2 bit 10, C3 bit 14
// MPayne-nx (2026-11-27): always inlined. GCC kept it out of line (2,313 call sites in Max Payne), and each call, being
// passed ctx, made the caller store the guest registers it held and load them again after (3.2 % of the title's
// thread on the console, the call alone). The same results: a NaN on either side fails all three tests (0x4500).
// MPayne-nx (2026-11-27): one quiet compare and no branches. The nested a > b / a < b / a == b made GCC emit a signalling
// compare, two branches and a second, quiet compare at every site (3.7 % of the title's thread on the console, 0.1.18,
// innermost). Each bit on its own: C0 less or unordered, C2 unordered, C3 equal or unordered; on AArch64 one fcmp and
// three conditional sets. The same bits as before for every pair (80 million pairs checked: zeros, infinities, NaNs,
// denormals, random bits).
__attribute__((always_inline)) inline void x87_compare(X86Context& ctx, double a, double b) {
    const uint32_t c0 = !__builtin_isgreaterequal(a, b), c3 = !__builtin_islessgreater(a, b),
                   c2 = __builtin_isunordered(a, b);
    ctx.fsw = uint16_t((ctx.fsw & ~0x4500) | (c0 << 8) | (c2 << 10) | (c3 << 14));
}

// TOP lives in status word bits 11 to 13
inline uint16_t x87_status(X86Context& ctx) { return uint16_t((ctx.fsw & ~0x3800) | ((ctx.top & 7) << 11)); }

inline double x87_round(X86Context& ctx, double v) {
    switch ((ctx.fcw >> 10) & 3) {  // control word RC field
        case 0: return std::nearbyint(v);
        case 1: return std::floor(v);
        case 2: return std::ceil(v);
        default: return std::trunc(v);
    }
}

// out of range gives the integer indefinite value, as the FPU does
inline int32_t x87_to_i32(X86Context& ctx, double v) {
    double r = x87_round(ctx, v);
    if (!(r >= -2147483648.0 && r <= 2147483647.0)) return INT32_MIN;
    return int32_t(r);
}
inline int16_t x87_to_i16(X86Context& ctx, double v) {
    double r = x87_round(ctx, v);
    if (!(r >= -32768.0 && r <= 32767.0)) return INT16_MIN;
    return int16_t(r);
}
inline int64_t x87_to_i64(X86Context& ctx, double v) {
    double r = x87_round(ctx, v);
    if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return INT64_MIN;
    return int64_t(r);
}

inline double x87_load80(const uint8_t* p) {
    uint64_t mant;
    uint16_t se;
    std::memcpy(&mant, p, 8);
    std::memcpy(&se, p + 8, 2);
    int sign = se >> 15;
    int exp = se & 0x7FFF;
    double v;
    if (exp == 0 && mant == 0) v = 0.0;
    else if (exp == 0x7FFF) v = (mant << 1) ? NAN : INFINITY;
    else v = std::ldexp(double(mant), exp - 16383 - 63);
    return sign ? -v : v;
}

inline void x87_store80(uint8_t* p, double v) {
    uint64_t mant = 0;
    uint16_t se = std::signbit(v) ? 0x8000 : 0;
    double a = std::fabs(v);
    if (std::isnan(v)) {
        se |= 0x7FFF;
        mant = 0xC000000000000000ull;
    } else if (std::isinf(v)) {
        se |= 0x7FFF;
        mant = 0x8000000000000000ull;
    } else if (a != 0.0) {
        int e;
        double m = std::frexp(a, &e);  // a = m * 2^e, m in [0.5,1)
        mant = uint64_t(std::ldexp(m, 64));
        se |= uint16_t(e - 1 + 16383);
    }
    std::memcpy(p, &mant, 8);
    std::memcpy(p + 8, &se, 2);
}

inline uint32_t x87_examine(X86Context& ctx) {
    // FXAM class into C3 C2 C0, C1 = sign
    double v = X87_ST(0);
    uint16_t c;
    if (std::isnan(v)) c = 0x0100;
    else if (std::isinf(v)) c = 0x0500;
    else if (v == 0.0) c = 0x4000;
    else if (std::fpclassify(v) == FP_SUBNORMAL) c = 0x4400;
    else c = 0x0400;
    if (std::signbit(v)) c |= 0x0200;
    ctx.fsw = uint16_t((ctx.fsw & ~0x4700) | c);
    return 0;
}

inline float sse_min(float a, float b) { return a < b ? a : b; }
inline float sse_max(float a, float b) { return a > b ? a : b; }

inline uint32_t sse_cmp(float a, float b, int pred) {
    bool r;
    switch (pred & 7) {
        case 0: r = a == b; break;
        case 1: r = a < b; break;
        case 2: r = a <= b; break;
        case 3: r = std::isnan(a) || std::isnan(b); break;
        case 4: r = !(a == b); break;
        case 5: r = !(a < b); break;
        case 6: r = !(a <= b); break;
        default: r = !(std::isnan(a) || std::isnan(b)); break;
    }
    return r ? 0xFFFFFFFFu : 0u;
}

inline int32_t sse_cvt(float v) {
    float r = std::nearbyint(v);
    if (!(r >= -2147483648.0f && r < 2147483648.0f)) return INT32_MIN;
    return int32_t(r);
}
inline int32_t sse_cvtt(float v) {
    if (!(v >= -2147483648.0f && v < 2147483648.0f)) return INT32_MIN;
    return int32_t(v);
}

template <typename T>
constexpr T sat(int64_t v) {
    constexpr int64_t lo = std::numeric_limits<T>::min(), hi = std::numeric_limits<T>::max();
    return T(v < lo ? lo : v > hi ? hi : v);
}
static_assert(sat<int16_t>(-300) == -300 && sat<int16_t>(40000) == 32767 && sat<int8_t>(-5) == -5);

// lane wise helpers on 64 bit MMX values
template <typename T, typename F>
inline uint64_t mmx_map2(uint64_t a, uint64_t b, F f) {
    constexpr int n = 8 / sizeof(T);
    T x[n], y[n], r[n];
    std::memcpy(x, &a, 8);
    std::memcpy(y, &b, 8);
    for (int i = 0; i < n; i++) r[i] = T(f(x[i], y[i]));
    uint64_t out;
    std::memcpy(&out, r, 8);
    return out;
}

// rep movs: element by element semantics, fast path when the ranges cannot interfere
inline void x86_rep_movs(X86Context& ctx, uint8_t* base, uint32_t w) {
    uint32_t n = ctx.ecx;
    if (!n) return;
    uint32_t bytes = n * w;
    if (!ctx.df && (ctx.edi - ctx.esi >= bytes || ctx.edi <= ctx.esi)) {
        std::memmove(base + ctx.edi, base + ctx.esi, bytes);
        ctx.esi += bytes;
        ctx.edi += bytes;
        ctx.ecx = 0;
        return;
    }
    int32_t d = ctx.df ? -int32_t(w) : int32_t(w);
    for (; n; n--) {
        std::memcpy(base + ctx.edi, base + ctx.esi, w);
        ctx.esi += d;
        ctx.edi += d;
    }
    ctx.ecx = 0;
}

inline void x86_rep_stos(X86Context& ctx, uint8_t* base, uint32_t w) {
    uint32_t n = ctx.ecx;
    if (!n) return;
    if (!ctx.df && w == 1) {
        std::memset(base + ctx.edi, uint8_t(ctx.eax), n);
        ctx.edi += n;
        ctx.ecx = 0;
        return;
    }
    int32_t d = ctx.df ? -int32_t(w) : int32_t(w);
    uint32_t v = ctx.eax;
    for (; n; n--) {
        std::memcpy(base + ctx.edi, &v, w);
        ctx.edi += d;
    }
    ctx.ecx = 0;
}
