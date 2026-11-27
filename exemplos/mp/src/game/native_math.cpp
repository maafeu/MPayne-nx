// MPayne-nx (2026-11-25): native versions of Max Payne's small vector and matrix routines (and its 16-bit float
// conversions, below), the hottest cluster of the
// title's thread in the console profile (0x11620-0x11A85: about 18 % of the thread in Docks B-2, with LTO too). Each
// one does to memory, the registers, the stack pointer and the caller's x87 registers what the recompiled original
// does, with the same arithmetic in the same order, each x87 operation rounded as the precision control says (the
// generated code's x87f choice). What it leaves out is work nothing reads after it returns: the x87 stack slots its
// own temporaries used (empty once it has returned) and the flags the generated code loads and never changes.
//
// test_native false (a test aid, never saved), or the B halves of an in-run A/B with ab_target "native", runs the
// recompiled originals instead. test_shadow true (a PC test aid) runs both on every call from the same state,
// compares registers, flags, the stack pointer, the caller's x87 slots and the memory around the object and the
// stack, logs every difference and keeps the original's result.
//
// No fused multiply-adds here: the generated code rounds each x87 operation on its own.
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

#include <atomic>
#include <cstddef>
#include <cstring>

#include "app/app.h"
#include "common/options.h"
#include "core/log.h"
#include "xdk/hle.h"

// the recompiled originals (generated code)
X86_EXTERN_FUNC(__imp__sub_00011630);
X86_EXTERN_FUNC(__imp__sub_00011770);
X86_EXTERN_FUNC(__imp__sub_000117E0);
X86_EXTERN_FUNC(__imp__sub_00011860);
X86_EXTERN_FUNC(__imp__sub_00011891);
X86_EXTERN_FUNC(__imp__sub_000118C0);
X86_EXTERN_FUNC(__imp__sub_000E3390);
X86_EXTERN_FUNC(__imp__sub_000E3300);

namespace game {
std::atomic<bool> g_native{true};
std::atomic<bool> g_native_skin{true};  // native_skin.cpp's and native_bounds.cpp's loops; ab_target "skin" turns them alone off in B halves
std::atomic<bool> g_native_shadow{false};
}  // namespace game

namespace {

using Impl = void (*)(X86Context&, uint8_t*);

// one x87 operation's result: kept in double with the precision control at 53 or 64 bits, else rounded to float
inline double R(bool dbl, double v) { return dbl ? v : double(float(v)); }

// a float in guest memory as the x87 loads it
#define F(a) double(X86_MEMF32(a))

// 0x11630: a 3x3 matrix copied, *this = *src (thiscall, src on the stack, ret 4); returns this
void N11630(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, dst = ctx.ecx, src = X86_MEM32(sp + 4);
    X86_MEM32(sp - 4) = ctx.ecx;  // push ecx, ebx, esi, edi: the slots stay below the stack as the original leaves them
    X86_MEM32(sp - 8) = ctx.ebx;
    X86_MEM32(sp - 12) = ctx.esi;
    X86_MEM32(sp - 16) = ctx.edi;
    uint32_t a = X86_MEM32(src), b = X86_MEM32(src + 4), c = X86_MEM32(src + 8), d = X86_MEM32(src + 12);
    X86_MEM32(dst) = a;
    X86_MEM32(dst + 4) = b;
    X86_MEM32(dst + 8) = c;
    X86_MEM32(dst + 12) = d;
    a = X86_MEM32(src + 16);
    b = X86_MEM32(src + 20);
    c = X86_MEM32(src + 24);
    d = X86_MEM32(src + 28);
    const uint32_t e = X86_MEM32(src + 32);
    X86_MEM32(dst + 16) = a;
    X86_MEM32(dst + 20) = b;
    X86_MEM32(dst + 24) = c;
    X86_MEM32(dst + 28) = d;
    X86_MEM32(dst + 32) = e;
    ctx.eax = dst;  // ebx, esi, edi and ecx come back from the stack unchanged; edx keeps the last word moved
    ctx.edx = d;
    ctx.esp = sp + 8;
}

// 0x11770: v = v * M, M 3x3 by rows (thiscall, M on the stack, ret 4); returns this
void N11770(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, v = ctx.ecx, m = X86_MEM32(sp + 4);
    X86_MEM32(sp - 4) = v;
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const double v0 = F(v), v1 = F(v + 4), v2 = F(v + 8);
    const double x = R(dbl, R(dbl, R(dbl, v0 * F(m)) + R(dbl, v1 * F(m + 12))) + R(dbl, v2 * F(m + 24)));
    const double y = R(dbl, R(dbl, R(dbl, v0 * F(m + 4)) + R(dbl, v1 * F(m + 16))) + R(dbl, v2 * F(m + 28)));
    const double z = R(dbl, R(dbl, R(dbl, v0 * F(m + 8)) + R(dbl, v1 * F(m + 20))) + R(dbl, v2 * F(m + 32)));
    X86_MEMF32(v) = float(x);
    X86_MEMF32(v + 4) = float(y);
    X86_MEMF32(v + 8) = float(z);
    ctx.eax = v;
    ctx.edx = m;
    ctx.esp = sp + 8;
}

// 0x117E0: v = v * M + t, M 4x3 by rows, the translation its fourth row (thiscall, M on the stack, ret 4)
void N117E0(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, v = ctx.ecx, m = X86_MEM32(sp + 4);
    X86_MEM32(sp - 4) = v;
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const double v0 = F(v), v1 = F(v + 4), v2 = F(v + 8);
    const double x = R(dbl, R(dbl, R(dbl, v0 * F(m)) + R(dbl, v1 * F(m + 12))) + R(dbl, v2 * F(m + 24)));
    const double y = R(dbl, R(dbl, R(dbl, v0 * F(m + 4)) + R(dbl, v1 * F(m + 16))) + R(dbl, v2 * F(m + 28)));
    const double z = R(dbl, R(dbl, R(dbl, v0 * F(m + 8)) + R(dbl, v1 * F(m + 20))) + R(dbl, v2 * F(m + 32)));
    const double tx = R(dbl, x + F(m + 36)), ty = R(dbl, y + F(m + 40)), tz = R(dbl, z + F(m + 44));
    X86_MEMF32(v) = float(tx);
    X86_MEMF32(v + 4) = float(ty);
    X86_MEMF32(v + 8) = float(tz);
    ctx.eax = v;
    ctx.edx = m;
    ctx.esp = sp + 8;
}

// 0x11860: v *= s (thiscall, the float s on the stack, ret 4); returns this, edx points at s
void N11860(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, v = ctx.ecx;
    X86_MEM32(sp - 4) = v;
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const double s = F(sp + 4);
    const double x = R(dbl, s * F(v)), y = R(dbl, s * F(v + 4)), z = R(dbl, s * F(v + 8));
    X86_MEMF32(v) = float(x);
    X86_MEMF32(v + 4) = float(y);
    X86_MEMF32(v + 8) = float(z);
    ctx.eax = v;
    ctx.edx = sp + 4;
    ctx.esp = sp + 8;
}

// 0x11891: the body of v += w after 0x11890's push of ecx (w on the stack above the return address, ret 4)
void N11891(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, v = ctx.ecx;
    X86_MEM32(sp) = v;  // mov [esp], ecx (the slot 0x11890 pushed)
    const uint32_t w = X86_MEM32(sp + 8);
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const double x = R(dbl, F(v) + F(w)), y = R(dbl, F(v + 4) + F(w + 4)), z = R(dbl, F(v + 8) + F(w + 8));
    X86_MEMF32(v) = float(x);
    X86_MEMF32(v + 4) = float(y);
    X86_MEMF32(v + 8) = float(z);
    ctx.eax = v;
    ctx.edx = w;
    ctx.ecx = v;  // pop ecx: the value just stored there
    ctx.esp = sp + 12;
}

// 0x118C0: v -= w (thiscall, w on the stack, ret 4); returns this
void N118C0(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, v = ctx.ecx, w = X86_MEM32(sp + 4);
    X86_MEM32(sp - 4) = v;
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const double x = R(dbl, F(v) - F(w)), y = R(dbl, F(v + 4) - F(w + 4)), z = R(dbl, F(v + 8) - F(w + 8));
    X86_MEMF32(v) = float(x);
    X86_MEMF32(v + 4) = float(y);
    X86_MEMF32(v + 8) = float(z);
    ctx.eax = v;
    ctx.edx = w;
    ctx.esp = sp + 8;
}

// 0xE3390: a 16-bit float at [ecx] pushed on the x87 stack as a float (thiscall, no arguments, ret). Zero keeps its
// sign, a denormal is normalised, exponent 31 becomes 255 (infinity / NaN). The pushed slot of the stack keeps the bits
void NE3390(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp;
    const uint32_t h = X86_MEM16(ctx.ecx);
    const uint32_t sign = (h & 0x8000u) << 16;
    uint32_t m = h & 0x3FFu;
    int32_t e = int32_t((h >> 10) & 0x1Fu) - 15;
    uint32_t bits = sign;
    if (e >= 16) {
        e = 0x80;
    } else if (e == -15) {
        if (m) {
            e = -14;
            do {
                m <<= 1;
                e--;
            } while (!(m & 0x400u));
        }
    }
    if (!(e == -15 && !m)) {  // all but a zero: exponent and mantissa added to the sign
        uint32_t eax = ((uint32_t(e + 0x7F) << 10) + (m & 0x3FFu)) << 13;
        bits = sign + eax;
        ctx.eax = eax;
        ctx.edx = m & 0x3FFu;
    } else {
        ctx.eax = uint32_t(e);  // 0xFFFFFFF1
        ctx.edx = 0;
    }
    X86_MEM32(sp - 4) = bits;  // the slot pushed for ecx, then the float's bits, read back by fld and pop ecx
    const uint32_t t = (ctx.top + 7) & 7;
    ctx.st[t] = double(X86_MEMF32(sp - 4));
    ctx.top = t;
    ctx.ecx = bits;
    ctx.esp = sp + 4;
}

// 0xE3300: the float (its bits, on the stack) stored at [ecx] as a 16-bit float (thiscall, ret 4); returns ecx in eax.
// The mantissa rounded by adding 0x1000 before the shift; exponents over 15 add 0x7C00, under -14 shift a denormal
void NE3300(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, out = ctx.ecx, f = X86_MEM32(sp + 4);
    X86_MEM32(sp - 4) = ctx.esi;  // push esi
    const int32_t e = int32_t((f >> 23) & 0xFFu) - 0x7F;
    uint32_t mant = ((f & 0x7FFFFFu) + 0x1000u) >> 13;
    const uint32_t sign = (f >> 16) & 0x8000u;
    uint32_t ecx;
    if (e > 15) {
        ecx = sign + mant + 0x7C00u;
        X86_MEM16(out) = uint16_t(ecx);
    } else if (e > -15) {
        ecx = (uint32_t(e + 15) << 10) + sign + mant;
        X86_MEM16(out) = uint16_t(ecx);
    } else {
        X86_MEM32(sp - 8) = ctx.edi;  // push edi
        const int32_t d = -14 - e;
        ecx = d > 31 ? 31u : uint32_t(d);
        mant = uint32_t(int32_t(mant + 0x400u) >> (ecx & 31));
        mant += sign;
        X86_MEM16(out) = uint16_t(mant);
    }
    ctx.eax = out;
    ctx.ecx = ecx;
    ctx.edx = mant;
    ctx.esp = sp + 8;
}

#undef F

// the shadow check: both from the same state, compared, the original's result kept
struct ShadowStats {
    std::atomic<uint64_t> calls{0}, mismatches{0};
};
constexpr int kRoutines = 8;
ShadowStats g_stats[kRoutines];
const uint32_t kVa[kRoutines] = {0x11630, 0x11770, 0x117E0, 0x11860, 0x11891, 0x118C0, 0xE3390, 0xE3300};

constexpr size_t kCtxBytes = offsetof(X86Context, thread_handle);  // the guest-visible state
// what the routines write: the object (36 bytes for the matrix, 12 for a vector: the snapshot must not run past it,
// an object can end at a page's end) and the stack from 16 bytes below the stack pointer to the slot at it
constexpr uint32_t kObjMax = 36, kStkBelow = 16, kStkAbove = 4;

void Shadow(X86Context& ctx, uint8_t* base, Impl native, Impl orig, int idx, int live, uint32_t kObj) {
    const uint32_t obj = ctx.ecx, sp = ctx.esp, top0 = ctx.top;
    uint8_t c0[kCtxBytes], cn[kCtxBytes];
    uint8_t obj0[kObjMax], objn[kObjMax], stk0[kStkBelow + kStkAbove], stkn[kStkBelow + kStkAbove];
    std::memcpy(c0, &ctx, kCtxBytes);
    std::memcpy(obj0, base + obj, kObj);
    std::memcpy(stk0, base + sp - kStkBelow, sizeof(stk0));
    native(ctx, base);
    std::memcpy(cn, &ctx, kCtxBytes);
    std::memcpy(objn, base + obj, kObj);
    std::memcpy(stkn, base + sp - kStkBelow, sizeof(stkn));
    std::memcpy(&ctx, c0, kCtxBytes);  // back to where both start, then the original
    std::memcpy(base + obj, obj0, kObj);
    std::memcpy(base + sp - kStkBelow, stk0, sizeof(stk0));
    orig(ctx, base);
    g_stats[idx].calls.fetch_add(1, std::memory_order_relaxed);
    const X86Context& n = *reinterpret_cast<const X86Context*>(cn);
    const char* what = nullptr;
    if (std::memcmp(cn, &ctx, offsetof(X86Context, st)) != 0) what = "registers, flags or control words";
    for (int k = 0; !what && k < live; k++)
        if (std::memcmp(&n.st[(top0 + k) & 7], &ctx.st[(top0 + k) & 7], sizeof(double)) != 0) what = "a caller's x87 slot";
    if (!what && std::memcmp(&n.mm, &ctx.mm, kCtxBytes - offsetof(X86Context, mm)) != 0) what = "mm / xmm";
    if (!what && std::memcmp(objn, base + obj, kObj) != 0) what = "the object's memory";
    if (!what && std::memcmp(stkn, base + sp - kStkBelow, sizeof(stkn)) != 0) what = "the stack";
    if (what) {
        g_stats[idx].mismatches.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(40, "native: %05X differs from the original in %s (eax %08X/%08X edx %08X/%08X esp %08X/%08X, "
                  "fcw %04X, object %08X)", kVa[idx], what, n.eax, ctx.eax, n.edx, ctx.edx, n.esp, ctx.esp, ctx.fcw,
                  obj);
    }
}

template <void (*N)(X86Context&, uint8_t*)>
inline void Run(X86Context& ctx, uint8_t* base, Impl orig, int idx, int live, uint32_t bytes) {
    if (!game::g_native.load(std::memory_order_relaxed)) return orig(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return Shadow(ctx, base, N, orig, idx, live, bytes);
    N(ctx, base);
}

}  // namespace

namespace game {
uint64_t SkinShadowCalls();  // native_skin.cpp
uint64_t SkinShadowDiffs();
uint64_t BoundsShadowCalls();  // native_bounds.cpp
uint64_t BoundsShadowDiffs();
// once a frame (d3d8.cpp's swap): the natives on unless the options or the A/B's B half say otherwise; with the shadow
// check on, its counts every 10 s
void UpdateNative() {
    const app::Settings& s = app::Get();
    const bool b_off = s.ab_seconds && s.ab_target == "native" && app::AbB();
    g_native.store(Opt().test_native && !b_off, std::memory_order_relaxed);
    const bool skin_off = s.ab_seconds && s.ab_target == "skin" && app::AbB();
    g_native_skin.store(Opt().test_native && !b_off && !skin_off, std::memory_order_relaxed);
    const bool shadow = Opt().test_shadow;
    g_native_shadow.store(shadow, std::memory_order_relaxed);
    if (!shadow) return;
    static uint32_t frames = 0;
    if (++frames % 600) return;
    for (int i = 0; i < kRoutines; i++)
        LOGI("native: shadow %05X: %llu calls compared, %llu differ", kVa[i],
             (unsigned long long)g_stats[i].calls.load(), (unsigned long long)g_stats[i].mismatches.load());
    LOGI("native: shadow 2E8850 (skinning, src/game/native_skin.cpp): %llu calls compared, %llu differ",
         (unsigned long long)SkinShadowCalls(), (unsigned long long)SkinShadowDiffs());
    LOGI("native: shadow 2FC3C0 (bounds, src/game/native_bounds.cpp): %llu calls compared, %llu differ",
         (unsigned long long)BoundsShadowCalls(), (unsigned long long)BoundsShadowDiffs());
}
}  // namespace game

// the live x87 slots a caller can have under each routine (8 minus its own deepest stack) and the object's bytes
X86_FUNC(sub_00011630) { Run<N11630>(ctx, base, __imp__sub_00011630, 0, 8, 36); }
X86_FUNC(sub_00011770) { Run<N11770>(ctx, base, __imp__sub_00011770, 1, 2, 12); }
X86_FUNC(sub_000117E0) { Run<N117E0>(ctx, base, __imp__sub_000117E0, 2, 2, 12); }
X86_FUNC(sub_00011860) { Run<N11860>(ctx, base, __imp__sub_00011860, 3, 5, 12); }
X86_FUNC(sub_00011891) { Run<N11891>(ctx, base, __imp__sub_00011891, 4, 5, 12); }
X86_FUNC(sub_000118C0) { Run<N118C0>(ctx, base, __imp__sub_000118C0, 5, 5, 12); }
// the 16-bit float conversions (2026-11-25, the next two down the console profile: 2.8 % and 1.4 % of the thread)
X86_FUNC(sub_000E3390) { Run<NE3390>(ctx, base, __imp__sub_000E3390, 6, 8, 2); }
X86_FUNC(sub_000E3300) { Run<NE3300>(ctx, base, __imp__sub_000E3300, 7, 8, 2); }
// 0x11890: push ecx, then 0x11891's body (the original goes on into sub_00011891, which is the native above)
X86_FUNC(sub_00011890) {
    ctx.esp -= 4;
    X86_MEM32(ctx.esp) = ctx.ecx;
    sub_00011891(ctx, base);
}
