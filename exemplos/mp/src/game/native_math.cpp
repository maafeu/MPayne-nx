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
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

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
X86_EXTERN_FUNC(__imp__sub_00011890);
X86_EXTERN_FUNC(__imp__sub_000118C0);
X86_EXTERN_FUNC(__imp__sub_000E3390);
X86_EXTERN_FUNC(__imp__sub_000E3300);
X86_EXTERN_FUNC(__imp__sub_00011990);
X86_EXTERN_FUNC(__imp__sub_00011A80);
X86_EXTERN_FUNC(__imp__sub_00012190);
X86_EXTERN_FUNC(__imp__sub_00011680);
X86_EXTERN_FUNC(__imp__sub_00233680);
X86_EXTERN_FUNC(__imp__sub_002C85AB);
X86_EXTERN_FUNC(__imp__sub_002C69C5);
X86_EXTERN_FUNC(__imp__sub_002C7140);
X86_EXTERN_FUNC(__imp__sub_001F6210);
X86_EXTERN_FUNC(__imp__sub_001E8B30);
X86_EXTERN_FUNC(__imp__sub_001A38F0);
X86_EXTERN_FUNC(__imp__sub_00280DE0);
X86_EXTERN_FUNC(__imp__sub_0001A820);
X86_EXTERN_FUNC(__imp__sub_0001A880);
X86_EXTERN_FUNC(__imp__sub_000F42D0);
X86_EXTERN_FUNC(__imp__sub_00281380);
X86_EXTERN_FUNC(__imp__sub_00220230);
X86_EXTERN_FUNC(__imp__sub_000CCE40);
X86_EXTERN_FUNC(sub_000CCE40);
X86_REG_EXTERN(__body__sub_000CC280);
X86_REG_EXTERN(__body__sub_000CD040);
X86_EXTERN_FUNC(__imp__sub_00281C90);
X86_EXTERN_FUNC(__imp__sub_002D8330);

namespace game {
extern bool g_pfobj_on;  // mp.cpp: the prefetch hook at 0x23BF30 (ab_target "pfobj" turns it off in B halves)
extern bool g_pfobj_deep;  // mp.cpp: its two-deep prefetch (ab_target "pfobj2": the one-deep one in B halves)
extern bool g_lastuse_on;  // mp.cpp: the native search at 0x13B19B (ab_target "lastuse": the loop in B halves)
extern bool g_pfcast_on;  // mp.cpp: the prefetch hook at 0x13E1C0 (ab_target "pfcast": off in B halves)
extern bool g_pfvis_on;  // mp.cpp: the prefetch hook at 0x138ED4 (ab_target "pfvis": off in B halves)
extern bool g_pfnode_on;  // mp.cpp: the prefetch hook at 0xCD347 (ab_target "pfnode": off in B halves)
std::atomic<bool> g_native{true};
std::atomic<bool> g_native_skin{true};  // native_skin.cpp's and native_bounds.cpp's loops; ab_target "skin" turns them alone off in B halves
std::atomic<bool> g_native_shadow{false};
std::atomic<bool> g_native_copy{true};  // the 4x3 matrix copies (2026-11-27); ab_target "copy" turns them alone off in B halves
// (2026-11-30, series a36) 0xE3390's register entry and the matrix copies' dead stack left unwritten; ab_target "natb"
// runs the context entry and the dead-stack writes in B halves
std::atomic<bool> g_native_natb{true};
std::atomic<uint64_t> g_regh_calls{0}, g_regh_diffs{0};
std::atomic<bool> g_native_m2{true};    // the 3x3 product and the sort comparison (2026-11-27); ab_target "m2"
std::atomic<bool> g_native_h16{true};   // 0xE3390's integer-register version (2026-11-27); ab_target "h16" runs the earlier one
std::atomic<bool> g_native_hcvt{true};  // 0xE3390 by the CPU's half-precision conversion (2026-11-27); ab_target "hcvt" runs NE3390i
std::atomic<bool> g_native_crt{true};   // the C runtime's floor (2026-11-27); ab_target "crt"
std::atomic<bool> g_native_rt{true};    // type_info::name and the once-only set-up's fast paths (2026-11-27); ab_target "rt"
std::atomic<bool> g_native_sort{true};  // the insertion sort 0x1A38F0 (2026-11-27); ab_target "sort"
std::atomic<bool> g_native_part{true};  // the particles' 16-bit vector add 0x280DE0 (2026-11-27); ab_target "part"
std::atomic<bool> g_native_ftol{true};  // the float-to-int routines 0x1A820 and 0x1A880 (2026-11-27); ab_target "ftol"
std::atomic<bool> g_native_curve{true}; // the curve sample 0xF42D0 (2026-11-27); ab_target "curve"
std::atomic<bool> g_native_pupd{true};  // the particle step 0x281380 (2026-11-28); ab_target "pupd"
std::atomic<bool> g_native_ray{true};   // the ray against a sphere 0x220230 (2026-11-28); ab_target "ray"
std::atomic<bool> g_native_pset{true};  // the particle draw set-up 0x281C90 (2026-11-28); ab_target "pset"
std::atomic<bool> g_native_bfull{true}; // the whole bounds function 0x2FC3C0 (2026-11-28); ab_target "bounds" runs its loops' native
std::atomic<bool> g_native_skin2{false}; // the skinning loop two vertices a pass (2026-11-28): 0.08 ms slower on the console (a1, A4), off; ab_target "skin2" runs it in B halves
std::atomic<bool> g_native_skinv{true};  // the skinning loop's components in vector lanes (native_skin.cpp LoopV, 2026-11-28): 0.08 ms on the console (a4, B5); Ryujinx shadow check 2026-11-29 (p1_l1b-1, p2_l2b-1, A halves): 0 differences; ab_target "skinv" runs LoopT in B halves
std::atomic<bool> g_native_skinv2{true};  // LoopV two vertices a pass (native_skin.cpp LoopV2, 2026-11-30); ab_target "skinv2" runs LoopV in B halves
// MPayne-nx (2026-11-27): the natives inlined into their callers. Each routine below runs its native in place when its
// group's flag is set (the natives on, no shadow check, no A/B half wanting otherwise: UpdateNative, once a frame) and
// otherwise goes through the earlier dispatch, kept out of line. ab_target "inline" clears these in B halves, so the
// same natives run through an out-of-line call there, as before
std::atomic<bool> g_native_fast{true};
std::atomic<bool> g_native_fast_h16{true};
std::atomic<bool> g_native_fast_copy{true};
std::atomic<bool> g_native_fast_m2{true};
std::atomic<bool> g_native_fast_crt{true};
std::atomic<bool> g_native_fast_rt{true};
std::atomic<bool> g_native_fast_sort{true};
std::atomic<bool> g_native_fast_part{true};
std::atomic<bool> g_native_fast_ftol{true};
std::atomic<bool> g_native_fast_curve{true};
std::atomic<bool> g_native_fast_pupd{true};
std::atomic<bool> g_native_fast_ray{true};
std::atomic<bool> g_native_fast_pset{true};
std::atomic<bool> g_native_world{true};  // a renderable's world and inverse matrices 0xCCE40 (2026-11-28); ab_target "world"
std::atomic<bool> g_native_fast_world{true};
std::atomic<bool> g_native_cast{true};  // __RTDynamicCast 0x2C7140's results kept by type (2026-11-29); ab_target "cast"
std::atomic<bool> g_native_fast_cast{true};
std::atomic<bool> g_native_find{true};  // std::map<int, V>::find 0x1F6210 (2026-11-30); ab_target "find"
std::atomic<bool> g_native_fast_find{true};
std::atomic<bool> g_native_tree{true};  // the subtree mark 0xCC280 (2026-12-02, series a48); ab_target "tree"
std::atomic<bool> g_native_fast_tree{true};
std::atomic<bool> g_native_box{true};  // a node's box against the camera's planes 0xCD040 (2026-12-02, series a50); ab_target "box"
std::atomic<bool> g_native_fast_box{true};
}  // namespace game

namespace {

using Impl = void (*)(X86Context&, uint8_t*);

// one x87 operation's result: kept in double with the precision control at 53 or 64 bits, else rounded to float
inline double R(bool dbl, double v) { return dbl ? v : double(float(v)); }

// a float in guest memory as the x87 loads it
#define F(a) double(X86_MEMF32(a))

// a native body: always inlined where it runs in place (the routines at the end of this file), so its caller keeps
// the guest registers it holds and reads what the native leaves straight from host registers
#define NATIVE_BODY [[gnu::always_inline]] inline

// (2026-11-30, series a37) the context a native runs on from its register entry ([xbe] reg_calls): eax, ecx, edx and
// esp as plain values (what the register entry was handed, and hands back), everything else the natives below touch
// referring to the real context. The busiest natives are templates over the context type, so the same code runs on
// either; on this one the four never go through memory
struct RegCtx {
    uint32_t eax, ecx, edx, esp;
    uint32_t &ebx, &esi, &edi, &ebp;
    uint32_t &cf, &zf, &sf, &of, &pf, &df;
    uint16_t& fcw;
    X86Context& real;
    RegCtx(X86Context& c, uint32_t a, uint32_t cc, uint32_t d, uint32_t s)
        : eax(a), ecx(cc), edx(d), esp(s), ebx(c.ebx), esi(c.esi), edi(c.edi), ebp(c.ebp), cf(c.cf), zf(c.zf),
          sf(c.sf), of(c.of), pf(c.pf), df(c.df), fcw(c.fcw), real(c) {}
};
// a native's fallback to the recompiled original: on a RegCtx the four go to the context and back around it
inline void CallOrig(X86Context& ctx, uint8_t* base, Impl orig) { orig(ctx, base); }
inline void CallOrig(RegCtx& r, uint8_t* base, Impl orig) {
    r.real.eax = r.eax;
    r.real.ecx = r.ecx;
    r.real.edx = r.edx;
    r.real.esp = r.esp;
    orig(r.real, base);
    r.eax = r.real.eax;
    r.ecx = r.real.ecx;
    r.edx = r.real.edx;
    r.esp = r.real.esp;
}

// 0x11630: a 3x3 matrix copied, *this = *src (thiscall, src on the stack, ret 4); returns this
template <class C>
NATIVE_BODY void N11630(C& ctx, uint8_t* base) {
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
template <class C>
NATIVE_BODY void N11770(C& ctx, uint8_t* base) {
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
template <class C>
NATIVE_BODY void N117E0(C& ctx, uint8_t* base) {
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
template <class C>
NATIVE_BODY void N11860(C& ctx, uint8_t* base) {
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
template <class C>
NATIVE_BODY void N11891(C& ctx, uint8_t* base) {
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

// 0x11890: push ecx, then 0x11891's body. MPayne-nx (2026-12-01, series a44): a template too, for a register entry of
// its own (NATIVE_REG below): direct calls ran it through the context, its four stored and read back around a call
// for three adds (0.93 % of the game's thread in Docks B-2, prof_358)
template <class C>
NATIVE_BODY void N11890(C& ctx, uint8_t* base) {
    ctx.esp -= 4;
    X86_MEM32(ctx.esp) = ctx.ecx;
    N11891(ctx, base);
}

// 0x118C0: v -= w (thiscall, w on the stack, ret 4); returns this
template <class C>
NATIVE_BODY void N118C0(C& ctx, uint8_t* base) {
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
NATIVE_BODY void NE3390(X86Context& ctx, uint8_t* base) {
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

// MPayne-nx (2026-11-27): the same routine with the pushed double built in integer registers. GCC had computed the
// float's bits in a vector register (to read them back as the float the original's fld loads), so the stores at the
// end waited on moves between the register files (the console profile: 54 % of NE3390's samples on one store at its
// end). Every float this routine makes is normal or zero (a 16-bit denormal is normalised, exponent 31 gives 255), and
// a normal float or a zero converts to double exactly: sign, exponent rebased from 127 to 1023, mantissa shifted 29.
// Exponent 255 (infinity, NaN) keeps the float conversion, as the hardware does it. ab_target "h16" runs NE3390
// instead in B halves.
inline double FloatBitsToDouble(uint32_t bits) {
    const uint32_t e = (bits >> 23) & 0xFFu;
    if (e == 0xFFu) {
        float f;
        std::memcpy(&f, &bits, 4);
        return double(f);
    }
    uint64_t d = uint64_t(bits & 0x80000000u) << 32;
    if (bits & 0x7FFFFFFFu) {
        // e is never 0 here with a nonzero value: no float this routine makes is denormal
        d |= (uint64_t(e - 127u + 1023u) << 52) | (uint64_t(bits & 0x7FFFFFu) << 29);
    }
    double r;
    std::memcpy(&r, &d, 8);
    return r;
}

NATIVE_BODY void NE3390i(X86Context& ctx, uint8_t* base) {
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
    if (!(e == -15 && !m)) {
        uint32_t eax = ((uint32_t(e + 0x7F) << 10) + (m & 0x3FFu)) << 13;
        bits = sign + eax;
        ctx.eax = eax;
        ctx.edx = m & 0x3FFu;
    } else {
        ctx.eax = uint32_t(e);
        ctx.edx = 0;
    }
    X86_MEM32(sp - 4) = bits;
    const uint32_t t = (ctx.top + 7) & 7;
    ctx.st[t] = FloatBitsToDouble(bits);
    ctx.top = t;
    ctx.ecx = bits;
    ctx.esp = sp + 4;
}

// MPayne-nx (2026-11-27, later): 0xE3390's format is IEEE 754 half precision (sign, five exponent bits with bias 15,
// ten mantissa bits; denormals normalised, exponent 31 to 255 with the mantissa kept), so the CPU's own conversion
// (fcvt from a half register) gives the same float for every finite value, zeros and denormals included. Exponent 31
// (infinity, NaN) keeps the integer path: the hardware would quieten a signalling NaN. eax and edx as the integer path
// leaves them (the float's bits without the sign and its ten mantissa bits; for a zero -15 and 0). The pushed float's
// slot lies below the returned esp (the dead stack): not written. ab_target "hcvt" runs NE3390i in B halves
NATIVE_BODY void NE3390h(X86Context& ctx, uint8_t* base) {
#if defined(__aarch64__)
    const uint32_t sp = ctx.esp;
    const uint16_t h = X86_MEM16(ctx.ecx);
    if ((h & 0x7C00u) == 0x7C00u) return NE3390i(ctx, base);
    __fp16 hv;
    std::memcpy(&hv, &h, 2);
    const float f = hv;
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    const bool zero = !(h & 0x7FFFu);
    ctx.eax = zero ? 0xFFFFFFF1u : (bits & 0x7FFFFFFFu);
    ctx.edx = zero ? 0u : ((bits >> 13) & 0x3FFu);
    const uint32_t t = (ctx.top + 7) & 7;
    ctx.st[t] = double(f);
    ctx.top = t;
    ctx.ecx = bits;
    ctx.esp = sp + 4;
#else
    NE3390i(ctx, base);
#endif
}

NATIVE_BODY void NE3390sel(X86Context& ctx, uint8_t* base) {
    if (game::g_native_hcvt.load(std::memory_order_relaxed)) NE3390h(ctx, base);
    else if (game::g_native_h16.load(std::memory_order_relaxed)) NE3390i(ctx, base);
    else NE3390(ctx, base);
}

// 0xE3300: the float (its bits, on the stack) stored at [ecx] as a 16-bit float (thiscall, ret 4); returns ecx in eax.
// The mantissa rounded by adding 0x1000 before the shift; exponents over 15 add 0x7C00, under -14 shift a denormal
template <class C>
NATIVE_BODY void NE3300(C& ctx, uint8_t* base) {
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

// MPayne-nx (2026-11-27): the 4x3 matrix (a 3x3 and a translation, 48 bytes) copied and constructed, the next ones
// down the console profile of Docks B-1 (docked, 1785 MHz, the frame rate free; out/console/prof1): 0x11990 with its
// second half 0x119CC 4.2 % of the title's thread, 0x11A80 / 0x11A85 1.5 %, 0x12190 with 0x121A0 1.4 %. The originals
// move the same words two or three times over; here they are moved once, which leaves the same memory when the two
// matrices lie apart from each other and from the stack slots the original writes (and, for 0x12190's rep movsd,
// the direction flag is clear). Otherwise the original runs. The registers, the flags and every stack slot the
// original writes (its own pushes, 0x11630's, the return addresses) are left as it leaves them.

// [a, a + n) and [b, b + m) share no byte
inline bool Apart(uint32_t a, uint32_t n, uint32_t b, uint32_t m) { return a + n <= b || b + m <= a; }

// the two matrices apart, and both clear of the stack from lo (the deepest slot written) to sp + 8
inline bool Clear(uint32_t dst, uint32_t src, uint32_t n, uint32_t lo, uint32_t sp) {
    return Apart(dst, n, src, n) && Apart(dst, n, lo, sp + 8 - lo) && Apart(src, n, lo, sp + 8 - lo);
}

// (2026-11-30, series a36) the matrix copies leave the dead stack (every slot they write below the esp they return
// with) unwritten, as the 2026-11-27 decision allows: not under the shadow check (it compares that window) nor in
// ab_target "natb"'s B halves
inline bool DeadStackTrim() {
    return game::g_native_natb.load(std::memory_order_relaxed) &&
           !game::g_native_shadow.load(std::memory_order_relaxed);
}

// 0x11990: *this = *src for the 4x3 matrix (thiscall, src on the stack, ret 4); returns this. It calls 0x11630 for
// the 3x3, then copies the translation, the rows, the translation again, the rows again
template <class C>
NATIVE_BODY void N11990(C& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, dst = ctx.ecx, src = X86_MEM32(sp + 4);
    if (!Clear(dst, src, 48, sp - 44, sp)) return CallOrig(ctx, base, __imp__sub_00011990);
    std::memcpy(base + dst, base + src, 48);
    // (2026-11-30, series a36) every slot below lies below the returned esp (sp + 8): the dead stack, left unwritten
    // (the 2026-11-27 decision) unless the shadow check compares it or ab_target "natb"'s B half asks for it
    if (!DeadStackTrim()) {
    const uint32_t ebx = ctx.ebx, ebp = ctx.ebp, esi = ctx.esi, edi = ctx.edi;
    X86_MEM32(sp + 4) = src + 0xC;   // mov [esp+0x18], edx: the argument's slot reused for row 1's address
    X86_MEM32(sp - 4) = src + 0x18;  // mov [esp+0x10], edx: the pushed ecx's slot reused for row 2's, popped into ecx
    X86_MEM32(sp - 8) = ebx;         // push ebx, ebp, esi, edi
    X86_MEM32(sp - 12) = ebp;
    X86_MEM32(sp - 16) = esi;
    X86_MEM32(sp - 20) = edi;
    X86_MEM32(sp - 24) = src;        // 0x11630's argument
    X86_MEM32(sp - 28) = 0x119A1u;   // its return address
    X86_MEM32(sp - 32) = dst;        // 0x11630's pushes: ecx (this), ebx, esi (this), edi (src)
    X86_MEM32(sp - 36) = ebx;
    X86_MEM32(sp - 40) = dst;
    X86_MEM32(sp - 44) = src;
    }
    ctx.eax = dst;
    ctx.ecx = src + 0x18;
    ctx.edx = X86_MEM32(src + 0x28);  // the translation's y, the last word moved through edx
    ctx.esp = sp + 8;
    // the flags: the entry's (the original saves its own, untouched, before the jump to 0x119CC)
}

// 0x11A80: the 3x3 matrix constructed from src (thiscall, src on the stack, ret 4); returns this. xor ecx, ecx, the
// nine words zeroed twice (0x11A85), then 0x11630 copies src over them
template <class C>
NATIVE_BODY void N11A80(C& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, dst = ctx.ecx, src = X86_MEM32(sp + 4);
    if (!Clear(dst, src, 36, sp - 28, sp)) return CallOrig(ctx, base, __imp__sub_00011A80);
    std::memcpy(base + dst, base + src, 36);
    if (!DeadStackTrim()) {  // (2026-11-30) all below the returned esp (sp + 8): the dead stack
        X86_MEM32(sp - 4) = ctx.esi;    // push esi
        X86_MEM32(sp - 8) = src;        // 0x11630's argument
        X86_MEM32(sp - 12) = 0x11AC1u;  // its return address
        X86_MEM32(sp - 16) = dst;       // 0x11630's pushes: ecx (this), ebx, esi (this), edi
        X86_MEM32(sp - 20) = ctx.ebx;
        X86_MEM32(sp - 24) = dst;
        X86_MEM32(sp - 28) = ctx.edi;
    }
    ctx.eax = dst;
    ctx.ecx = dst;
    ctx.edx = X86_MEM32(src + 0x1C);  // 0x11630's last word moved through edx
    ctx.cf = 0, ctx.zf = 1, ctx.sf = 0, ctx.of = 0, ctx.pf = 1;  // xor ecx, ecx's, saved for the jump to 0x11A85
    ctx.esp = sp + 8;
}

// 0x12190: the 4x3 matrix copy-constructed from src (thiscall, src on the stack, ret 4); returns this. 0x11A80 for the
// 3x3, the translation and the rows copied, the translation again, then all twelve words once more (rep movsd)
template <class C>
NATIVE_BODY void N12190(C& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, dst = ctx.ecx, src = X86_MEM32(sp + 4);
    if (ctx.df || !Clear(dst, src, 48, sp - 52, sp)) return CallOrig(ctx, base, __imp__sub_00012190);
    std::memcpy(base + dst, base + src, 48);
    if (!DeadStackTrim()) {  // (2026-11-30) all below the returned esp (sp + 8): the dead stack
    const uint32_t ebx = ctx.ebx, ebp = ctx.ebp, esi = ctx.esi, edi = ctx.edi;
    X86_MEM32(sp - 4) = ebx;        // push ebx, ebp, esi, edi
    X86_MEM32(sp - 8) = ebp;
    X86_MEM32(sp - 12) = esi;
    X86_MEM32(sp - 16) = edi;
    X86_MEM32(sp - 20) = src;       // 0x11A80's argument
    X86_MEM32(sp - 24) = 0x121A0u;  // its return address
    X86_MEM32(sp - 28) = src;       // 0x11A80's push esi (esi is src by then)
    X86_MEM32(sp - 32) = src;       // 0x11630's argument
    X86_MEM32(sp - 36) = 0x11AC1u;  // its return address
    X86_MEM32(sp - 40) = dst;       // 0x11630's pushes: ecx, ebx, esi (all this by then), edi
    X86_MEM32(sp - 44) = dst;
    X86_MEM32(sp - 48) = dst;
    X86_MEM32(sp - 52) = edi;
    }
    ctx.eax = dst;
    ctx.ecx = 0;                      // rep movsd's count, run down
    ctx.edx = X86_MEM32(src + 0x28);  // the translation's y, the last word moved through edx
    ctx.esp = sp + 8;
    // the flags: the entry's (the original saves its own before the jump to 0x121A0, after 0x11A80 changed them)
}

// 0x11680: *this = *this * m for the 3x3 matrix (thiscall, m on the stack, ret 4); returns this. Each row (a0, a1, a2)
// of this becomes a0 * m's row 0 + a1 * m's row 1 + a2 * m's row 2: the first two rows' products summed column by
// column, then the third's added, each operation rounded as the precision control says, stored as floats. m is read
// row by row after the earlier rows were stored, as the original reads it (it may be this)
NATIVE_BODY void N11680(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, t = ctx.ecx, m = X86_MEM32(sp + 4);
    X86_MEM32(sp - 4) = ctx.ebp;  // push ebp; push ecx (stored there again through [ebp-4]); push ebx
    X86_MEM32(sp - 8) = t;
    X86_MEM32(sp - 12) = ctx.ebx;
    const bool dbl = (ctx.fcw & 0x300) != 0;
    for (uint32_t row = t; row != t + 36; row += 12) {
        const double a0 = F(row), a1 = F(row + 4), a2 = F(row + 8);
        const double p0 = R(dbl, a0 * F(m)), p1 = R(dbl, a0 * F(m + 4)), p2 = R(dbl, a0 * F(m + 8));
        const double q0 = R(dbl, a1 * F(m + 12)), q1 = R(dbl, a1 * F(m + 16)), q2 = R(dbl, a1 * F(m + 20));
        const double s0 = R(dbl, p0 + q0), s1 = R(dbl, p1 + q1), s2 = R(dbl, p2 + q2);
        const double r0 = R(dbl, a2 * F(m + 24)), r1 = R(dbl, a2 * F(m + 28)), r2 = R(dbl, a2 * F(m + 32));
        const double u0 = R(dbl, s0 + r0), u1 = R(dbl, s1 + r1), u2 = R(dbl, s2 + r2);
        X86_MEMF32(row) = float(u0);
        X86_MEMF32(row + 4) = float(u1);
        X86_MEMF32(row + 8) = float(u2);
    }
    ctx.eax = t;  // mov eax, [ebp-4]
    ctx.edx = 0;  // the row count, run down
    ctx.esp = sp + 8;
}

// 0x233680: a sort's "comes before" for two objects (thiscall, the other on the stack, ret 4): by the float at +0x34,
// then, equal or unordered, by the dword at +0 (unsigned, the other's below this one's). fld / fcomp twice: al 1 when
// this one's float is below (ah the status word's high byte), al 0 when above (likewise), else eax 0 or 1. The pushed
// x87 slot keeps the float, as the original leaves it
NATIVE_BODY void N233680(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, a = ctx.ecx, b = X86_MEM32(sp + 4);
    const double x = F(a + 0x34), y = F(b + 0x34);
    ctx.st[(ctx.top + 7) & 7] = x;
    x87_compare(ctx, x, y);  // the second compare, where it runs, compares the same two values
    const uint32_t ax = (ctx.eax & 0xFFFF0000u) | x87_status(ctx);
    if (x < y) ctx.eax = (ax & ~0xFFu) | 1u;     // test ah, 5 / jp not taken: mov al, 1
    else if (x > y) ctx.eax = ax & ~0xFFu;      // test ah, 0x41 / jnz not taken: xor al, al
    else ctx.eax = X86_MEM32(b) < X86_MEM32(a);  // mov eax, [edx]; cmp eax, [ecx]; sbb eax, eax; neg eax
    ctx.edx = b;
    ctx.esp = sp + 8;
}

// 0x2C85AB (2026-11-27): the C runtime's floor (cdecl, the double on the stack, the result pushed on the x87 stack).
// The original: _ctrlfp (0x2D2164) loads the control word kept at 0x4DC010 (mask 0xFFFF) and returns the old one; a
// finite x goes to _frnd (0x2D1FFF: frndint, through the stack); the result is compared with x, and if it differs
// and the old control word leaves the precision exception unmasked, an exception path; else _ctrlfp loads the old
// control word again and the result is pushed. In place: a finite x whose result is x or whose old control word
// masks the exception (bit 0x20); infinity, NaN or an unmasked inexact result run the original. Left as the original
// leaves them: eax (the control word it loaded, sign extended: _ctrlfp's return), ecx (x's high word's top half with
// the old control word: the second _ctrlfp's argument slot, popped), the pushed x87 slot (the result), the compare's
// condition bits, the control word, and the ten stack slots below the return address its frame and its calls write.
// The flags are the caller's, as after any call (the generated code stores them before a tail jump only)
NATIVE_BODY void N2C85AB(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, xhi = X86_MEM32(sp + 8);
    if (((xhi >> 16) & 0x7FF0u) == 0x7FF0u) return __imp__sub_002C85AB(ctx, base);  // infinity or NaN: _sptype's path
    const double x = X86_MEMF64(sp + 4);
    const uint16_t old_cw = ctx.fcw, cw = uint16_t(X86_MEM32(0x4DC010));
    ctx.fcw = cw;
    const double r = x87_round(ctx, x);  // frndint under the loaded control word
    ctx.fcw = old_cw;
    if (!(r == x) && !(old_cw & 0x20u)) return __imp__sub_002C85AB(ctx, base);  // inexact, unmasked: _except1's path
    const uint32_t hi = xhi & 0xFFFF0000u;
    X86_MEM32(sp - 4) = ctx.ebp;                                       // push ebp
    X86_MEMF64(sp - 12) = r;                                           // fst qword [ebp-8], over the two pushed ecx
    X86_MEM32(sp - 16) = ctx.ebx;                                      // push ebx
    X86_MEM32(sp - 20) = ctx.esi;                                      // push esi
    X86_MEM32(sp - 24) = hi | old_cw;                                  // the second _ctrlfp's mask slot, rewritten
    X86_MEM32(sp - 28) = uint32_t(int32_t(int16_t(old_cw)));           // its new control word (ebx)
    X86_MEM32(sp - 32) = 0x2C864Cu;                                    // its return address
    X86_MEM32(sp - 36) = sp - 4;                                       // its push ebp
    X86_MEM32(sp - 40) = hi | cw;                                      // its push ecx (x's high word), then fnstcw
    const uint32_t t = (ctx.top + 7) & 7;
    ctx.st[t] = r;
    ctx.top = t;
    x87_compare(ctx, r, x);  // fcomp qword [ebp+8]
    ctx.eax = uint32_t(int32_t(int16_t(cw)));
    ctx.ecx = hi | old_cw;
    ctx.esp = sp + 4;
}

// 0x2C69C5 (2026-11-27): type_info::name (thiscall, no arguments): the undecorated name kept at [this+4], made once by
// __unDName and the heap, then returned (1,080 call sites, 1.0 % of the frame in the profile of 0.1.14). Only the kept
// name's path, which the routine below takes when [this+4] is set (else the original runs, once): push esi, push edi,
// mov edi, ecx, cmp [edi+4], 0, jne, mov eax, [edi+4], pop edi, pop esi, ret. The two pushed slots stay written
NATIVE_BODY void N2C69C5(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, self = ctx.ecx;
    X86_MEM32(sp - 4) = ctx.esi;
    X86_MEM32(sp - 8) = ctx.edi;
    ctx.eax = X86_MEM32(self + 4);
    ctx.esp = sp + 4;
}

// 0x1E8B30 (2026-11-27): a once-only set-up (thiscall, one argument, ret 4; 823 call sites, 0.8 % of the frame) whose
// done flag is the byte at [this+4]; with it set the routine still builds its SEH frame (fs:[0]) and takes it down:
// mov eax, fs:[0], push -1, push 0x3175A8, push eax, mov fs:[0], esp, sub esp, 0x4C, push ebp, mov ebp, ecx,
// mov al, [ebp+4], test al, al, jne: mov ecx, [esp+0x50] (the old head), mov byte [ebp+4], 1, pop ebp,
// mov fs:[0], ecx, add esp, 0x58, ret 4. Only that path (the flag set: else the original runs, once); fs:[0] ends as
// it began, the four pushed slots stay written, eax keeps the old head with the flag's byte in al, ecx the old head
NATIVE_BODY void N1E8B30(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, self = ctx.ecx, head = X86_MEM32(ctx.fs_base);
    X86_MEM32(sp - 4) = 0xFFFFFFFFu;
    X86_MEM32(sp - 8) = 0x3175A8u;
    X86_MEM32(sp - 12) = head;
    X86_MEM32(sp - 0x5C) = ctx.ebp;
    ctx.eax = (head & 0xFFFFFF00u) | X86_MEM8(self + 4);
    X86_MEM8(self + 4) = 1;
    ctx.ecx = head;
    ctx.esp = sp + 8;
}

// 0x280DE0 (2026-11-27): this->half3 += *vec (thiscall: vec, three floats; ret 4), from the particle code 0x281380 (2.1 %
// of the frame in prof_061 with what it calls): vec's three floats made 16-bit by 0xE3300, then 0x2808B0 adds each
// component as the x87 does it (both halves loaded as floats by 0xE3390, the first stored as a float, the sum at the
// precision control, stored as a float) and stores it 16-bit by 0xE3300. Twelve calls of the 16-bit natives done in one
// pass. Left as the original leaves them: eax this, ecx the last 16-bit store's, edx its 16 bits (0xE3300's edx has
// none above them), the x87 slot below the top (the last sum, as the register held it before fstp). Everything the
// original writes on the stack lies below the esp it returns with (its frame, 0x2808B0's, and the argument's slot, where
// its first 16-bit value goes): not written (the dead stack, docs/MP-notes.md). vec is read before this is written,
// as in the original; this or vec in the stack the original uses runs the original
struct Half16 {
    uint16_t h;
    uint32_t ecx, edx;
};
inline Half16 FloatToHalf16(uint32_t f) {  // 0xE3300's 16 bits and the ecx and edx it leaves
    const int32_t e = int32_t((f >> 23) & 0xFFu) - 0x7F;
    uint32_t mant = ((f & 0x7FFFFFu) + 0x1000u) >> 13;
    const uint32_t sign = (f >> 16) & 0x8000u;
    if (e > 15) {
        const uint32_t ecx = sign + mant + 0x7C00u;
        return {uint16_t(ecx), ecx, mant};
    }
    if (e > -15) {
        const uint32_t ecx = (uint32_t(e + 15) << 10) + sign + mant;
        return {uint16_t(ecx), ecx, mant};
    }
    const int32_t d = -14 - e;
    const uint32_t ecx = d > 31 ? 31u : uint32_t(d);
    mant = uint32_t(int32_t(mant + 0x400u) >> (ecx & 31));
    mant += sign;
    return {uint16_t(mant), ecx, mant};
}
inline uint32_t Half16ToFloatBits(uint32_t h) {  // 0xE3390's float bits
    const uint32_t sign = (h & 0x8000u) << 16;
    uint32_t m = h & 0x3FFu;
    int32_t e = int32_t((h >> 10) & 0x1Fu) - 15;
    if (e >= 16) {
        e = 0x80;
    } else if (e == -15 && m) {
        e = -14;
        do {
            m <<= 1;
            e--;
        } while (!(m & 0x400u));
    }
    if (e == -15 && !m) return sign;
    return sign + (((uint32_t(e + 0x7F) << 10) + (m & 0x3FFu)) << 13);
}
// 0xE3390's value, as the generated code holds it after the call. MPayne-nx (2026-11-28): by the CPU's half-precision
// conversion for every value but exponent 31, as NE3390h does it (the same float for every finite value, zeros and
// denormals included; infinity and NaN keep the integer path). In the console profile of 0.1.24 the integer path was
// 14 % of PsetPartA. ab_target "hcvt" runs the integer path in B halves (with NE3390i)
inline double H16f(uint16_t h) {
#if defined(__aarch64__)
    if ((h & 0x7C00u) != 0x7C00u && game::g_native_hcvt.load(std::memory_order_relaxed)) {
        __fp16 hv;
        std::memcpy(&hv, &h, 2);
        return double(float(hv));
    }
#endif
    return FloatBitsToDouble(Half16ToFloatBits(h));
}

// the work of 0x280DE0 on three float bit patterns (vec's, read before this is written): the last sum and 16-bit store
inline void Add16(uint8_t* base, uint32_t self, const uint32_t* wb, bool dbl, double& sum, Half16& last) {
    uint16_t t[3];
    for (int i = 0; i < 3; i++) t[i] = FloatToHalf16(wb[i]).h;
    for (int i = 0; i < 3; i++) {
        const float am = float(H16f(t[i]));  // fstp dword
        const double b = H16f(X86_MEM16(self + 2u * i));
        sum = dbl ? (b + double(am)) : double(float(b + double(am)));        // fadd dword
        const float fs = float(sum);                                          // fstp dword
        uint32_t fb;
        std::memcpy(&fb, &fs, 4);
        last = FloatToHalf16(fb);
        X86_MEM16(self + 2u * i) = last.h;
    }
}

NATIVE_BODY void N280DE0(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, self = ctx.ecx, vec = X86_MEM32(sp + 4);
    if (!Apart(self, 6, sp - 0x40, 0x48) || !Apart(vec, 12, sp - 0x40, 0x48)) return __imp__sub_00280DE0(ctx, base);
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const uint32_t wb[3] = {X86_MEM32(vec), X86_MEM32(vec + 4), X86_MEM32(vec + 8)};
    double sum = 0;
    Half16 last{};
    Add16(base, self, wb, dbl, sum, last);
    ctx.st[(ctx.top + 7) & 7] = sum;
    ctx.eax = self;
    ctx.ecx = last.ecx;
    ctx.edx = (last.edx & 0xFFFF0000u) | last.h;
    ctx.esp = sp + 8;
}

// 0x1A38F0 (2026-11-27): an insertion sort (cdecl: first, last; ret) over 56-byte elements (a dword at +0, a 4x3 matrix,
// a float at +0x34) by 0x233680's "comes before" (the float, then the dword), each out-of-place element moved by
// 0x1A1A60 (a rotate through copies). 4.0 % of the frame in prof_061, three quarters of it the moves (each element copied
// through the matrix copies). Natively: the same comparisons in the same order, each move one memmove, the array left
// as the original leaves it. Left as the original leaves them: eax (last), ebx esi edi ebp (pushed and popped), ecx and
// edx (the last comparison's, mov ecx, esi and 0x233680's edx; or, when the last element moved, the rotate's last
// assignment's: 0x11990 leaves ecx at its source + 0x18, the rotate's temporary at entry esp - 0x60, plus 4; edx the
// temporary's dword at +0x34, the element first at dst + 56), the x87 slot below the top (the last comparison's float) and its condition bits.
// Not written: the stack below the returned esp (the original's pushes, the rotate's temporary and the calls' frames),
// which no later code can read without a fresh push: the HLE layer already leaves it unlike the Xbox's libraries
// (docs/MP-notes.md, "Decision: the dead stack"). An unusual range (last before first, not whole elements) runs the original
inline bool SortBefore(uint8_t* base, uint32_t a, uint32_t b) {  // 0x233680 with a = ecx (this), b = its argument
    const double x = F(a + 0x34), y = F(b + 0x34);
    if (x < y) return true;
    if (x > y) return false;
    return X86_MEM32(b) < X86_MEM32(a);
}

NATIVE_BODY void N1A38F0(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, first = X86_MEM32(sp + 4), last = X86_MEM32(sp + 8);
    if (first != last && first + 56 != last && (last < first || (last - first) % 56 != 0))
        return __imp__sub_001A38F0(ctx, base);
    uint32_t ecx = ctx.ecx, edx = ctx.edx;
    double cx = 0, cy = 0;
    bool compared = false;
    if (first != last && first + 56 != last) {
        uint8_t tmp[56];
        for (uint32_t cur = first + 56; cur != last; cur += 56) {
            auto before = [&](uint32_t b) {
                cx = F(cur + 0x34);
                cy = F(b + 0x34);
                compared = true;
                ecx = cur;
                edx = b;
                return SortBefore(base, cur, b);
            };
            uint32_t dst;
            if (before(first)) {
                dst = first;
            } else {
                uint32_t edi = cur - 56;
                if (!before(edi)) continue;
                do {
                    dst = edi;
                    edi -= 56;
                } while (before(edi));
            }
            // the rotate's one cycle (gcd(k + 1, k) = 1) starts at dst + 56: its temporary holds that element, and its
            // last assignment (from the temporary) leaves edx at the element's dword at +0x34
            std::memcpy(&edx, base + dst + 56 + 0x34, 4);
            std::memcpy(tmp, base + cur, 56);
            std::memmove(base + dst + 56, base + dst, cur - dst);
            std::memcpy(base + dst, tmp, 56);
            ecx = sp - 0x60 + 0x1C;
        }
    }
    if (compared) {
        ctx.st[(ctx.top + 7) & 7] = cx;
        x87_compare(ctx, cx, cy);
    }
    ctx.eax = last;
    ctx.ecx = ecx;
    ctx.edx = edx;
    ctx.esp = sp + 4;
}

// 0x1A820 and 0x1A880 (2026-11-27): a float on the stack to an int (stdcall, ret 4), rounded to nearest (0x1A820) or
// truncated (0x1A880) whatever the control word's rounding. The original stores the control word in its frame, sets
// the rounding when it differs, fistp, sets the control word back. 1.5 % of the frame in prof_081 (innermost, inlined
// into their callers), a quarter of the particle set-up 0x281C90's time. Left as the original leaves them: eax the
// int (the integer indefinite out of range, as fistp), ecx the dword it reads back where it stored the control word
// (the word, and above it the two bytes of the stack as they were: it writes the same dword back), the x87 slot below
// the top (the float loaded), the control word and the flags unchanged (its flags are never stored). Its frame (the
// pushes, the saved word, the int) lies below the returned esp: not written (the dead stack, docs/MP-notes.md)
template <bool Trunc>
NATIVE_BODY void NFtol(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp;
    const double v = F(sp + 4);
    const double r = Trunc ? std::trunc(v) : std::nearbyint(v);
    ctx.eax = (r >= -2147483648.0 && r <= 2147483647.0) ? uint32_t(int32_t(r)) : 0x80000000u;
    ctx.ecx = (uint32_t(X86_MEM16(sp - 6)) << 16) | ctx.fcw;
    ctx.st[(ctx.top + 7) & 7] = v;
    ctx.esp = sp + 8;
}
NATIVE_BODY void N1A820(X86Context& ctx, uint8_t* base) { NFtol<false>(ctx, base); }
NATIVE_BODY void N1A880(X86Context& ctx, uint8_t* base) { NFtol<true>(ctx, base); }

// 0xF4140's 16-bit format to float bits: sign bit 15, exponent bits 12-14 (bias 3; 7 is infinity / NaN), 12 mantissa
// bits; exponent 0 with a mantissa is normalised by shifts (as the original's loop), 0 with none is a signed zero
inline uint32_t F4140Bits(uint32_t h) {
    const uint32_t sign = (h & 0x8000u) << 16;
    int32_t e = int32_t((h >> 12) & 7u) - 3;
    uint32_t m = h & 0xFFFu;
    if (e >= 4) {
        e = 0x80;
    } else if (e == -3) {
        if (!m) return sign;
        e = -2;
        do {
            m <<= 1;
            e--;
        } while (!(m & 0x1000u));
    }
    return sign + (((uint32_t(e + 0x7F) << 12) + (m & 0xFFFu)) << 11);
}

// 0xF42D0 (2026-11-27): a curve sampled at t (thiscall: out, t; ret 8), from the particle set-up 0x281C90 (four calls a
// particle) and elsewhere: 1.7 % of the frame in prof_081 (innermost), with the floor, the rounding and 0xF4140 inside.
// [this] a flags byte: bits 0-1 the component count k, bit 2 + 2j component j constant ([this + 3 + 4j] its bits),
// bit 3 + 2j component j in 0xF4140's 16-bit format, else floats ([this + 3 + 4j] the points); [this + 1] the point
// count n. i = floor((n - 1) t) (0x2C85AB), frac = (t - i / (n - 1)) (n - 1) as a float (stored over t's slot), each
// component lerped between points i and i + 1, each x87 operation as the generated code rounds it. Left as the
// original leaves them: eax the flags byte (read again after each component), ecx its k (or, for k = 0, the rounding
// routine's ecx: the floor's pushed ebp's top half over the control word), edx the last component's (out for a lerp,
// 4 << 2j for a constant; 0 for k = 0), the floor's compare bits in the status word, out's k floats. Not written: its
// frame, the floor's and the calls' below the returned esp, t's slot (the dead stack), and the x87 slots its own
// temporaries used (two below the top). The floor's other paths (t infinite or NaN, an inexact result with the
// precision exception unmasked) and an out or this in that stack run the original
NATIVE_BODY void NF42D0(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, self = ctx.ecx, out = X86_MEM32(sp + 4);
    if (!Apart(out, 12, sp - 0x50, 0x5C) || !Apart(self, 15, sp - 0x50, 0x5C)) return __imp__sub_000F42D0(ctx, base);
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const double t = F(sp + 8);
    const double nm1 = double(int32_t(uint32_t(X86_MEM16(self + 1)) - 1u));  // movzx, dec, fild
    const double fn = double(float(nm1));                                       // fst dword [esp+0x10]
    const double x = R(dbl, nm1 * t);                                           // fmul t, fstp qword (the floor's argument)
    if (!std::isfinite(x)) return __imp__sub_000F42D0(ctx, base);
    const uint16_t old_cw = ctx.fcw;
    ctx.fcw = uint16_t(X86_MEM32(0x4DC010));
    const double r = x87_round(ctx, x);  // the floor's frndint under the C runtime's control word
    ctx.fcw = old_cw;
    if (!(r == x) && !(old_cw & 0x20u)) return __imp__sub_000F42D0(ctx, base);
    x87_compare(ctx, r, x);  // the floor's fcomp: its condition bits stay
    const double fl = double(float(r));                 // fstp dword [esp+0x14]
    const double one = F(0x3B21D4);
    const double inv = R(dbl, one / fn);                // fld 1, fdiv
    const double q = R(dbl, inv * fl);                  // fmul
    const double d = R(dbl, t - q);                     // fsubr t
    const double frac = double(float(R(dbl, d * fn)));  // fmul, fstp dword over t
    const uint32_t i = (fl >= -2147483648.0 && fl <= 2147483647.0) ? uint32_t(int32_t(std::nearbyint(fl))) : 0x80000000u;
    uint32_t flags = X86_MEM8(self);
    uint32_t edx = 0;
    if (flags & 3u) {
        for (uint32_t j = 0; j < (flags & 3u); j++) {
            const uint32_t src = X86_MEM32(self + 3 + 4 * j);
            if (flags & (4u << (2 * j))) {
                X86_MEM32(out + 4 * j) = src;
                edx = 4u << (2 * j);
            } else {
                double s;
                if (flags & (8u << (2 * j))) {
                    const uint32_t p = src + 2 * i;
                    const double b = FloatBitsToDouble(F4140Bits(X86_MEM16(p + 2)));
                    const double bf = double(float(R(dbl, b * frac)));  // fmul frac, fstp dword
                    const double a = FloatBitsToDouble(F4140Bits(X86_MEM16(p)));
                    const double om = R(dbl, one - frac);               // fld 1, fsub frac
                    s = R(dbl, R(dbl, a * om) + bf);                    // fmulp, fadd
                } else {
                    const uint32_t p = src + 4 * i;
                    const double om = R(dbl, one - frac);               // fld 1, fsub frac
                    const double p1 = R(dbl, om * F(p));                // fmul [eax]
                    const double p2 = R(dbl, frac * F(p + 4));          // fld frac, fmul [eax+4]
                    s = R(dbl, p1 + p2);                                // faddp
                }
                X86_MEMF32(out + 4 * j) = float(s);
                edx = out;
            }
            flags = X86_MEM8(self);  // movzx eax, byte [ebx]: read again after each component
        }
        ctx.ecx = flags & 3u;
    } else {
        ctx.ecx = (ctx.ebp & 0xFFFF0000u) | ctx.fcw;
    }
    ctx.eax = flags;
    ctx.edx = edx;
    ctx.esp = sp + 12;
}

// a float's value from its bits, as the x87 loads it (denormals too)
inline double Fb(uint32_t b) {
    float f;
    std::memcpy(&f, &b, 4);
    return double(f);
}
inline uint32_t Bits(float f) {
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

// 0x115A0: a reciprocal square root (stdcall, the float on the stack, ret 4): a first guess from the exponent and the
// byte table at 0x4ED138, one Newton step (1.5 y - (0.5 x) y y y), returned as a float
inline double Rsqrt115A0(uint8_t* base, uint32_t xb, bool dbl) {
    const double hx = R(dbl, Fb(xb) * 0.5);
    const uint32_t yb = (((0xBE7FFFFFu - xb) >> 1) & 0xFF800000u) |
                        (uint32_t(X86_MEM8(0x4ED138u + ((xb >> 16) & 0xFFu))) << 15);
    const double y = Fb(yb);
    const double a = R(dbl, hx * y), b = R(dbl, 1.5 * y);
    const double c = R(dbl, R(dbl, a * y) * y);
    return double(float(R(dbl, b - c)));
}

// 0x12420: |v| (thiscall, v three floats): the squares summed (z z + y y, then + x x) and stored as a float s; s == 0
// gives 0 * s, else s times 0x115A0's 1 / sqrt(s). Its compare of s with 0 stays in the status word
inline double Len12420(X86Context& ctx, uint8_t* base, uint32_t v, bool dbl) {
    const double x = F(v), y = F(v + 4), z = F(v + 8);
    const float s = float(R(dbl, R(dbl, R(dbl, z * z) + R(dbl, y * y)) + R(dbl, x * x)));
    const double zero = F(0x3B21D8);
    x87_compare(ctx, double(s), zero);
    if (double(s) == zero) return R(dbl, zero * double(s));
    return R(dbl, Rsqrt115A0(base, Bits(s), dbl) * double(s));
}

// 0x11860's work on three floats: v *= s, each product at the precision, stored as a float
inline void Vscale(float* v, double s, bool dbl) {
    for (int i = 0; i < 3; i++) v[i] = float(R(dbl, s * double(v[i])));
}

// 0x281380 (2026-11-28): a particle's step (thiscall: t, k, m; ret 0xc), 4.1 % of the game thread in prof_096, the
// largest single routine left. The particle: [this] a pointer to its type pointer, a 16-bit position at +0xC and a
// 16-bit velocity at +0x12 (0xE3390 / 0xE3300's halves). The type: gravity at +4, a drag mode at +8 (0 none, 1 by the
// speed, 2 by its square: 0x12420), the drag's m exponent at +0xC and its coefficient at +0x10. Globals: G (0x51F588)
// the velocity with gravity's half step, B (0x51F57C) the velocity change, 0x51F594 their set-up flags. While the
// drag over t exceeds 1 (and t >= 0.001) it steps itself recursively by min(1 / (1.01 D), t / 2) and takes that from t;
// then B = -D t G with gravity's full step taken from B's y, halved; the position moves by half of t v, each velocity
// component takes B unless that would carry it across 0 (then 0), and the position moves by half of t v again. Each
// x87 operation as the generated code rounds it; the compares' condition bits as it leaves them. Left as the original
// leaves them: eax this + 0xC, ecx and edx the last 16-bit store's (0x280DE0's), the x87 slot below the top (its last
// sum), the globals, the particle's position and velocity. Not written: the frames (its own, the callees', the
// recursion's) and its argument slots, where t and the 16-bit zero go: the dead stack; nor the x87 slots its
// temporaries and 0x12420's used (five below the top). A drag mode over 2 (the original would read a stale stack slot)
// or a particle in the stack runs the original
struct PartOut {
    double sum;
    Half16 last;
};

PartOut PartStep(X86Context& ctx, uint8_t* base, uint32_t self, float t, float k, float m, bool dbl) {
    const uint32_t vel = self + 0x12;
    const double one = F(0x3B21D4), half = F(0x3B2684);
    double dt;
    for (;;) {
        uint32_t f = X86_MEM32(0x51F594);
        if (!(f & 1u)) {
            f |= 1u;
            X86_MEM32(0x51F594) = f;
            X86_MEM32(0x51F588) = 0;
            X86_MEM32(0x51F58C) = 0;
            X86_MEM32(0x51F590) = 0;
        }
        if (!(f & 2u)) {
            f |= 2u;
            X86_MEM32(0x51F594) = f;
            X86_MEM32(0x51F57C) = 0;
            X86_MEM32(0x51F580) = 0;
            X86_MEM32(0x51F584) = 0;
        }
        const float ax = float(H16f(X86_MEM16(vel))), ay = float(H16f(X86_MEM16(vel + 2))),
                    az = float(H16f(X86_MEM16(vel + 4)));
        X86_MEMF32(0x51F588) = ax;
        X86_MEMF32(0x51F590) = az;
        const uint32_t type = X86_MEM32(X86_MEM32(self));
        double g = R(dbl, double(t) * F(type + 4));
        g = R(dbl, g * double(k));
        g = R(dbl, g * half);
        X86_MEMF32(0x51F58C) = float(R(dbl, double(ay) - g));
        const uint32_t mode = X86_MEM32(type + 8);
        float l10 = 1.0f;
        if (mode == 1) {
            l10 = float(Len12420(ctx, base, 0x51F588, dbl));
        } else if (mode == 2) {
            const double len = Len12420(ctx, base, 0x51F588, dbl);
            l10 = float(R(dbl, len * len));
        }
        double c = F(type + 0x10);
        const uint32_t mode2 = X86_MEM32(type + 0xC);
        if (mode2 == 2) c = R(dbl, c * double(m));
        if (mode2 == 1 || mode2 == 2) c = R(dbl, c * double(m));
        const double d = R(dbl, c * double(l10));
        dt = R(dbl, d * double(t));
        x87_compare(ctx, dt, one);  // fcom 1.0
        if (!__builtin_isgreater(dt, one)) break;
        const double tmin = F(0x3B2678);
        x87_compare(ctx, double(t), tmin);  // fcomp 0.001
        if (!__builtin_isgreaterequal(double(t), tmin)) break;
        const double tc = R(dbl, double(t) * half);
        double r = R(dbl, double(float(d)) * F(0x3CD060));
        r = R(dbl, one / r);
        x87_compare(ctx, r, tc);  // fcomp st(1)
        const float sub = __builtin_isgreater(r, tc) ? float(r) : float(tc);
        PartStep(ctx, base, self, sub, k, m, dbl);
        t = float(R(dbl, double(t) - double(sub)));
    }
    float b[3] = {X86_MEMF32(0x51F588), X86_MEMF32(0x51F58C), X86_MEMF32(0x51F590)};
    Vscale(b, double(float(-dt)), dbl);
    {
        const uint32_t type = X86_MEM32(X86_MEM32(self));
        double y = R(dbl, double(t) * F(type + 4));
        y = R(dbl, y * double(k));
        b[1] = float(R(dbl, double(b[1]) - y));
    }
    Vscale(b, 0.5, dbl);
    X86_MEMF32(0x51F57C) = b[0];
    X86_MEMF32(0x51F580) = b[1];
    X86_MEMF32(0x51F584) = b[2];
    PartOut o{};
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            // each velocity component takes B, or 0 where B would carry it across 0
            const uint16_t h0 = FloatToHalf16(0).h;
            for (uint32_t j = 0; j < 3; j++) {
                const uint32_t pa = vel + 2 * j;
                const double nb = double(-b[j]);
                uint16_t v = X86_MEM16(pa);
                const bool gt = ((v & 0x8000u) && (h0 & 0x8000u)) ? int16_t(v) < int16_t(h0) : int16_t(v) > int16_t(h0);
                if (gt) {
                    const double vf = H16f(X86_MEM16(pa));
                    x87_compare(ctx, vf, nb);
                    if (__builtin_isless(vf, nb)) {
                        X86_MEM16(pa) = h0;
                        continue;
                    }
                }
                v = X86_MEM16(pa);
                const bool lt = ((v & 0x8000u) && (h0 & 0x8000u)) ? int16_t(v) > int16_t(h0) : int16_t(v) < int16_t(h0);
                if (lt) {
                    const double vf = H16f(X86_MEM16(pa));
                    x87_compare(ctx, vf, nb);
                    if (__builtin_isgreater(vf, nb)) {
                        X86_MEM16(pa) = h0;
                        continue;
                    }
                }
                const float s = float(R(dbl, H16f(X86_MEM16(pa)) + double(b[j])));
                X86_MEM16(pa) = FloatToHalf16(Bits(s)).h;
            }
        }
        // the position moves by half of t v
        float w[3] = {float(H16f(X86_MEM16(vel))), float(H16f(X86_MEM16(vel + 2))), float(H16f(X86_MEM16(vel + 4)))};
        Vscale(w, double(t), dbl);
        Vscale(w, 0.5, dbl);
        const uint32_t wb[3] = {Bits(w[0]), Bits(w[1]), Bits(w[2])};
        Add16(base, self + 0xC, wb, dbl, o.sum, o.last);
    }
    return o;
}

// 0x220230 (2026-11-28): a ray against a sphere (cdecl: out1, out2, p, r, c, d; returns 0-3), 1.5 % of the game thread
// in prof_096. Q = p - c, N = d - c, M = p - d (globals 0x51B644, 0x51B65C, 0x51B638; K at 0x51B650 the unit N; 0x51B668
// their set-up flags); inside = |Q|^2 < r^2. N of length 0 returns inside; inside with |M|^2 < r^2 returns 1; else
// t from K . Q and the discriminant (r^2 - |Q|^2 + (K . Q)^2: none returns 0), out1 = c + t K, out2 = the unit
// (out1 - p), returning 2 + inside. Each x87 operation, square root and compare as the generated code does them
// (0x118C0, 0x11860, 0x11890 and 0x124E0's work inline). Left as the original leaves them: eax, ecx (|Q|^2 as a float:
// the slot it pushed at entry, popped at the end), edx (each exit's last callee's: c, d, or the scale routine's
// argument address), the status word, the globals, and its argument slots, which it uses for r^2, |N|^2 then K . Q,
// and the root (above the returned esp: written as it writes them). Not written: its frame and the callees' below the
// returned esp, nor the x87 slots its temporaries and 0x124E0's used (five below the top). A vector in that stack or
// in the globals runs the original
inline double Sq3(uint8_t* base, uint32_t v, bool dbl) {  // z z + y y, then + x x
    return R(dbl, R(dbl, R(dbl, F(v + 8) * F(v + 8)) + R(dbl, F(v + 4) * F(v + 4))) + R(dbl, F(v) * F(v)));
}
inline void Sub3(uint8_t* base, uint32_t v, uint32_t w, bool dbl) {  // 0x118C0: v -= w
    const double x = R(dbl, F(v) - F(w)), y = R(dbl, F(v + 4) - F(w + 4)), z = R(dbl, F(v + 8) - F(w + 8));
    X86_MEMF32(v) = float(x);
    X86_MEMF32(v + 4) = float(y);
    X86_MEMF32(v + 8) = float(z);
}
inline void Add3(uint8_t* base, uint32_t v, uint32_t w, bool dbl) {  // 0x11891: v += w
    const double x = R(dbl, F(v) + F(w)), y = R(dbl, F(v + 4) + F(w + 4)), z = R(dbl, F(v + 8) + F(w + 8));
    X86_MEMF32(v) = float(x);
    X86_MEMF32(v + 4) = float(y);
    X86_MEMF32(v + 8) = float(z);
}
inline void Scale3(uint8_t* base, uint32_t v, double s, bool dbl) {  // 0x11860: v *= s
    const double x = R(dbl, s * F(v)), y = R(dbl, s * F(v + 4)), z = R(dbl, s * F(v + 8));
    X86_MEMF32(v) = float(x);
    X86_MEMF32(v + 4) = float(y);
    X86_MEMF32(v + 8) = float(z);
}
inline void Copy3(uint8_t* base, uint32_t dst, uint32_t src) {
    const uint32_t a = X86_MEM32(src), b = X86_MEM32(src + 4), c = X86_MEM32(src + 8);
    X86_MEM32(dst) = a;
    X86_MEM32(dst + 4) = b;
    X86_MEM32(dst + 8) = c;
}

// MPayne-nx (2026-11-28): 0xCCE40, a renderable's world and inverse matrices brought up to date (thiscall, no
// arguments, ret). 1.44 % of the title's thread in the console profile of 0.1.24 (prof_120), most of it in the calls it
// makes. Unless bit 5 of [this+0xEC] says they are up to date: the parent's first (this+0x100, through the game's own
// call of this routine), then the world (this+0x68) = the local matrix (this+0x38), times the parent's world when
// there is one (0x11680, 0x11770, 0x11891); the scale at this+0xC8 (0xCC920: the world's largest squared row length
// times 0xCC5D0's table inverse square root of it); the inverse (this+0x98) = the world (0x11990), its 3x3 inverted
// (0x33410: the adjugate over the determinant, through a local matrix that 0x12B00 makes as the identity), its
// translation taken through it (0x11770) and negated (0x11620 three times, through the x87); then bit 5 set. Each
// operation rounded as the precision control says, in the original's order (N11680's, N11770's and N11891's; the
// inverse's below). Left as the original leaves them: eax, ecx and edx (the inverse translation's y, z and x before the
// negation), the other registers, the condition bits of 0xCC5D0's zero test, the x87 top, the object's matrices, scale
// and flags. Not left: what lies below the esp it returns with (its frame, its callees' and the local matrix) and the
// x87 slots its callees used below the top. The original runs instead while 0x127F0's identity matrix is not made yet
// (its first call makes it), or when the object's matrices or the parent's lie in the stack the original uses or
// overlap each other. ab_target "world" runs the original in B halves.

// 0x33410 on the 3x3 matrix at m, in place: the cofactors of the first column, the determinant, its reciprocal (kept
// in the register for the first element, as a float for the rest), the adjugate's elements times it
inline void Inverse33(uint8_t* base, uint32_t m, bool dbl) {
    const double m0 = F(m), m1 = F(m + 4), m2 = F(m + 8), m3 = F(m + 12), m4 = F(m + 16), m5 = F(m + 20),
                 m6 = F(m + 24), m7 = F(m + 28), m8 = F(m + 32);
    const double c0 = R(dbl, R(dbl, m4 * m8) - R(dbl, m7 * m5));
    const double c1 = R(dbl, R(dbl, m6 * m5) - R(dbl, m3 * m8));
    const double c2 = R(dbl, R(dbl, m7 * m3) - R(dbl, m6 * m4));
    const double fc2 = double(float(c2));  // fst [esp+8]
    const double det = R(dbl, R(dbl, R(dbl, c2 * m2) + R(dbl, c1 * m1)) + R(dbl, c0 * m0));
    const double inv = R(dbl, F(0x3B21D4) / det);  // fdivr
    const double fi = double(float(inv));          // fst [esp+4], read back by the rest
    float L[9];
    L[0] = float(R(dbl, inv * c0));
    L[3] = float(R(dbl, fi * c1));
    L[6] = float(R(dbl, fi * fc2));
    L[1] = float(R(dbl, R(dbl, R(dbl, m7 * m2) - R(dbl, m1 * m8)) * fi));
    L[4] = float(R(dbl, R(dbl, R(dbl, m0 * m8) - R(dbl, m6 * m2)) * fi));
    L[7] = float(R(dbl, R(dbl, R(dbl, m6 * m1) - R(dbl, m7 * m0)) * fi));
    L[2] = float(R(dbl, R(dbl, R(dbl, m1 * m5) - R(dbl, m2 * m4)) * fi));
    L[5] = float(R(dbl, R(dbl, R(dbl, m3 * m2) - R(dbl, m0 * m5)) * fi));
    L[8] = float(R(dbl, R(dbl, R(dbl, m4 * m0) - R(dbl, m3 * m1)) * fi));
    for (uint32_t i = 0; i < 9; i++) X86_MEMF32(m + 4 * i) = L[i];  // 0x11630: the local copied over m
}

// N11770's work: v = v * M (M 3x3 by rows)
inline void Vec33(uint8_t* base, uint32_t v, uint32_t m, bool dbl) {
    const double v0 = F(v), v1 = F(v + 4), v2 = F(v + 8);
    const double x = R(dbl, R(dbl, R(dbl, v0 * F(m)) + R(dbl, v1 * F(m + 12))) + R(dbl, v2 * F(m + 24)));
    const double y = R(dbl, R(dbl, R(dbl, v0 * F(m + 4)) + R(dbl, v1 * F(m + 16))) + R(dbl, v2 * F(m + 28)));
    const double z = R(dbl, R(dbl, R(dbl, v0 * F(m + 8)) + R(dbl, v1 * F(m + 20))) + R(dbl, v2 * F(m + 32)));
    X86_MEMF32(v) = float(x);
    X86_MEMF32(v + 4) = float(y);
    X86_MEMF32(v + 8) = float(z);
}

// N11680's work: t = t * m (3x3), m read row by row after the earlier rows were stored
inline void Mul33(uint8_t* base, uint32_t t, uint32_t m, bool dbl) {
    for (uint32_t row = t; row != t + 36; row += 12) {
        const double a0 = F(row), a1 = F(row + 4), a2 = F(row + 8);
        const double p0 = R(dbl, a0 * F(m)), p1 = R(dbl, a0 * F(m + 4)), p2 = R(dbl, a0 * F(m + 8));
        const double q0 = R(dbl, a1 * F(m + 12)), q1 = R(dbl, a1 * F(m + 16)), q2 = R(dbl, a1 * F(m + 20));
        const double s0 = R(dbl, p0 + q0), s1 = R(dbl, p1 + q1), s2 = R(dbl, p2 + q2);
        const double r0 = R(dbl, a2 * F(m + 24)), r1 = R(dbl, a2 * F(m + 28)), r2 = R(dbl, a2 * F(m + 32));
        X86_MEMF32(row) = float(R(dbl, s0 + r0));
        X86_MEMF32(row + 4) = float(R(dbl, s1 + r1));
        X86_MEMF32(row + 8) = float(R(dbl, s2 + r2));
    }
}

// 0xCC920 on the matrix w: the first row's squared length kept in the register (x x + y y, then + z z), the other two
// stored as floats (z z + y y, then + x x: Sq3); the largest (fcom / fcomp; test ah, 0x41: above), then 0xCC5D0 on it
// (fcomp against the 0.0 at 0x3B21D8: equal gives that 0.0, else the table's inverse square root from the bits) times
// it. Returns the scale's float; the condition bits are 0xCC5D0's compare
inline float Scale(X86Context& ctx, uint8_t* base, uint32_t w, bool dbl) {
    const double w0 = F(w), w1 = F(w + 4), w2 = F(w + 8);
    const double l0 = R(dbl, R(dbl, R(dbl, w0 * w0) + R(dbl, w1 * w1)) + R(dbl, w2 * w2));
    const float l1 = float(Sq3(base, w + 12, dbl)), l2 = float(Sq3(base, w + 24, dbl));
    float top = l0 > double(l1) ? float(l0) : l1;
    if (double(l2) > double(top)) top = l2;
    const uint32_t xb = Bits(top);
    const double zero = F(0x3B21D8);
    x87_compare(ctx, double(top), zero);
    double inv;
    if ((ctx.fsw & 0x4400) == 0x4000) {  // test ah, 0x44; jp not taken: C3 alone
        inv = zero;
    } else {
        const uint32_t t = uint32_t(X86_MEM8(0x4ED138u + ((xb >> 16) & 0xFFu)));
        inv = Fb((((0xBE7FFFFFu - xb) >> 1) & 0xFF800000u) | (t << 15));
    }
    return float(R(dbl, inv * double(top)));
}

// 0x127F0's identity made, and the object (the local matrix to the parent pointer) and the parent's matrices clear of
// the stack the original uses and of each other
inline bool CCE40Can(uint8_t* base, uint32_t obj, uint32_t parent, uint32_t sp) {
    if (!(X86_MEM8(0x4DF318u) & 1u)) return false;
    const uint32_t lo = sp - 0xC0, n = 0xC4;
    if (!Apart(obj + 0x38, 0xCC, lo, n)) return false;
    if (parent && (!Apart(parent + 0x38, 0xB8, lo, n) || !Apart(parent + 0x38, 0xB8, obj + 0x38, 0xCC))) return false;
    return true;
}

void NCCE40(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, obj = ctx.ecx;
    const uint8_t flags = X86_MEM8(obj + 0xEC);
    if (flags & 0x20) {  // mov al, [edi+0xEC]; shr al, 5; test al, 1; jne: pop edi; ret
        ctx.eax = (ctx.eax & ~0xFFu) | uint32_t(flags >> 5);
        ctx.esp = sp + 4;
        return;
    }
    const uint32_t parent = X86_MEM32(obj + 0x100);
    if (!CCE40Can(base, obj, parent, sp)) return __imp__sub_000CCE40(ctx, base);
    const uint32_t edi = ctx.edi;
    if (parent) {  // push edi; mov edi, ecx; call 0xCCE40 on the parent
        ctx.edi = obj;
        ctx.ecx = parent;
        ctx.esp = sp - 4;
        X86_PUSH32(0xCCE63u);
        sub_000CCE40(ctx, base);
    }
    const bool dbl = (ctx.fcw & 0x300) != 0;
    std::memcpy(base + obj + 0x68, base + obj + 0x38, 48);  // 0x11990: the world from the local matrix
    if (const uint32_t p = X86_MEM32(obj + 0x100)) {
        const uint32_t pw = p + 0x68;
        Mul33(base, obj + 0x68, pw, dbl);        // 0x11680
        Vec33(base, obj + 0x8C, pw, dbl);        // 0x11770 on the translation
        Add3(base, obj + 0x8C, pw + 0x24, dbl);  // 0x11891
    }
    X86_MEMF32(obj + 0xC8) = Scale(ctx, base, obj + 0x68, dbl);  // 0xCC920
    std::memcpy(base + obj + 0x98, base + obj + 0x68, 48);       // 0x11990: the inverse from the world
    Inverse33(base, obj + 0x98, dbl);                             // 0x33410
    Vec33(base, obj + 0xBC, obj + 0x98, dbl);                     // 0x11770 on its translation
    const uint32_t tx = X86_MEM32(obj + 0xBC);                    // 0x11620 three times: the sign flipped, fld, fstp
    X86_MEMF32(obj + 0xBC) = float(Fb(tx ^ 0x80000000u));
    const uint32_t ty = X86_MEM32(obj + 0xC0);
    X86_MEMF32(obj + 0xC0) = float(Fb(ty ^ 0x80000000u));
    const uint32_t tz = X86_MEM32(obj + 0xC4);
    X86_MEMF32(obj + 0xC4) = float(Fb(tz ^ 0x80000000u));
    X86_MEM8(obj + 0xEC) = uint8_t(X86_MEM8(obj + 0xEC) | 0x20u);
    ctx.eax = ty;
    ctx.ecx = tz;
    ctx.edx = tx;
    ctx.edi = edi;
    ctx.esp = sp + 4;
}

void N220230(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp;
    const uint32_t out1 = X86_MEM32(sp + 4), out2 = X86_MEM32(sp + 8), p = X86_MEM32(sp + 12), c = X86_MEM32(sp + 20),
                   d = X86_MEM32(sp + 24);
    for (const uint32_t v : {out1, out2, p, c, d})
        if (!Apart(v, 12, sp - 0x40, 0x5C) || !Apart(v, 12, 0x51B638, 0x34)) return __imp__sub_00220230(ctx, base);
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const double zero = F(0x3B21D8), one = F(0x3B21D4);
    constexpr uint32_t kM = 0x51B638, kQ = 0x51B644, kK = 0x51B650, kN = 0x51B65C, kFlags = 0x51B668;
    uint32_t f = X86_MEM32(kFlags);
    const uint32_t order[4] = {kN, kK, kQ, kM};
    for (int i = 0; i < 4; i++) {
        if (f & (1u << i)) continue;
        f |= 1u << i;
        X86_MEM32(kFlags) = f;
        X86_MEM32(order[i]) = 0;
        X86_MEM32(order[i] + 4) = 0;
        X86_MEM32(order[i] + 8) = 0;
    }
    Copy3(base, kQ, p);
    Sub3(base, kQ, c, dbl);
    const double q2 = Sq3(base, kQ, dbl);
    const float q2f = float(q2);  // fst [esp+0x10]: the slot ecx was pushed to, popped into ecx at the end
    const float r2f = float(R(dbl, F(sp + 16) * F(sp + 16)));
    X86_MEMF32(sp + 16) = r2f;
    x87_compare(ctx, q2, double(r2f));
    const bool inside = __builtin_isless(q2, double(r2f));
    ctx.ecx = Bits(q2f);
    ctx.esp = sp + 4;
    Copy3(base, kN, d);
    Sub3(base, kN, c, dbl);
    const double n2 = Sq3(base, kN, dbl);
    X86_MEMF32(sp + 12) = float(n2);
    x87_compare(ctx, n2, zero);
    if (n2 == zero) {
        ctx.eax = inside;
        ctx.edx = c;
        return;
    }
    Copy3(base, kM, p);
    Sub3(base, kM, d, dbl);
    if (inside) {
        const double m2 = Sq3(base, kM, dbl);
        x87_compare(ctx, m2, double(r2f));
        if (__builtin_isless(m2, double(r2f))) {
            ctx.eax = 1;
            ctx.edx = d;
            return;
        }
    }
    const float sqnf = float(R(dbl, std::sqrt(double(X86_MEMF32(sp + 12)))));  // fld |N|^2; fsqrt; fstp over d
    X86_MEMF32(sp + 24) = sqnf;
    Copy3(base, kK, kN);
    Scale3(base, kK, double(float(R(dbl, one / double(sqnf)))), dbl);
    const double dot = R(dbl, R(dbl, R(dbl, F(kQ + 8) * F(kK + 8)) + R(dbl, F(kQ + 4) * F(kK + 4))) + R(dbl, F(kQ) * F(kK)));
    const float dotf = float(dot);
    X86_MEMF32(sp + 12) = dotf;
    const double disc = R(dbl, R(dbl, dot * double(dotf)) + R(dbl, double(r2f) - double(q2f)));
    x87_compare(ctx, disc, zero);  // fcom
    if (__builtin_islessequal(disc, zero)) {
        ctx.eax = 0;
        ctx.edx = sp - 24;
        return;
    }
    const double s = R(dbl, std::sqrt(disc));
    const double t1 = R(dbl, double(dotf) - s);
    const float t1f = float(t1);
    X86_MEMF32(sp + 16) = t1f;
    if (inside) {
        x87_compare(ctx, t1, zero);
        bool far = __builtin_isless(t1, zero);
        if (!far) {
            x87_compare(ctx, double(t1f), double(sqnf));
            far = __builtin_isgreater(double(t1f), double(sqnf));
        }
        if (far) X86_MEMF32(sp + 16) = float(R(dbl, s + double(dotf)));
    } else {
        x87_compare(ctx, double(t1f), zero);
        bool miss = __builtin_isless(double(t1f), zero);
        if (!miss) {
            x87_compare(ctx, double(t1f), double(sqnf));
            miss = __builtin_isgreater(double(t1f), double(sqnf));
        }
        if (miss) {
            ctx.eax = 0;
            ctx.edx = sp - 24;
            return;
        }
    }
    Copy3(base, out1, kK);
    Scale3(base, out1, F(sp + 16), dbl);
    Add3(base, out1, c, dbl);
    Copy3(base, out2, out1);
    Sub3(base, out2, p, dbl);
    // 0x124E0: out2 normalised: its length's square root compared with 0 (the condition bits stay), then out2 *= 1 / len
    // as a float (0 for a zero length)
    const double len = R(dbl, std::sqrt(Sq3(base, out2, dbl)));
    x87_compare(ctx, len, zero);
    Scale3(base, out2, double(len == zero ? 0.0f : float(R(dbl, one / len))), dbl);
    ctx.eax = 2u + (inside ? 1u : 0u);
    ctx.edx = sp - 32;
}

void NF281380(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, self = ctx.ecx;
    if (!Apart(self, 0x18, sp - 0x4000, 0x4010) || X86_MEM32(X86_MEM32(X86_MEM32(self)) + 8) > 2)
        return __imp__sub_00281380(ctx, base);
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const PartOut o = PartStep(ctx, base, self, X86_MEMF32(sp + 4), X86_MEMF32(sp + 8), X86_MEMF32(sp + 12), dbl);
    ctx.st[(ctx.top + 7) & 7] = o.sum;
    ctx.eax = self + 0xC;
    ctx.ecx = o.last.ecx;
    ctx.edx = (o.last.edx & 0xFFFF0000u) | o.last.h;
    ctx.esp = sp + 16;
}

// 0x281C90 (2026-11-28): the particle draw set-up (thiscall: this the particle, the renderable on the stack; ret 4),
// the largest of the game thread's own functions in prof_096 (3.3 %, beside the natives it calls). It fills the
// globals 0x51F598-0x51F5D3 (the particle's 16-bit position, size, colour and frame from four curves and the
// template's tables, the frame's texture rectangle), appends the vertex (0x2D8330, the game's own), moves the position
// by the renderable's matrix (0x117E0), and keeps the renderable's radius (its virtual +0x24, normally 0xCC140, and
// 0x21EBA0). Part A runs to the call of 0x2D8330 and leaves everything as the original does there: the registers, the
// status word (the last curve's floor compare), the globals, the frame from the pushed argument up to the renderable's
// slot (the curves write their outputs into it, some over others, and it is read back). Then the call, as the original
// makes it; then part B to the return, with the virtual call made through the vtable unless it is 0xCC140 reading a
// kept radius (bit 12 of the word at +0xEC clear), which is done in place. Each x87 operation as the generated code
// rounds it, with its operands in its order. Its own frame and its callees' lie below the returned esp: written where
// the original reads them back. Run as the original: a once-only set-up not done yet, the particle, its template or
// the renderable in the stack, a frame count idiv cannot divide by. ab_target "pset"
inline uint32_t FtolI(double v, bool trunc) {  // 0x1A820 / 0x1A880's eax (NFtol)
    const double r = trunc ? std::trunc(v) : std::nearbyint(v);
    return (r >= -2147483648.0 && r <= 2147483647.0) ? uint32_t(int32_t(r)) : 0x80000000u;
}
inline uint32_t H16Edx(uint16_t h) {  // 0xE3390's edx (NE3390h, NE3390i)
    return (h & 0x7FFFu) ? (Half16ToFloatBits(h) >> 13) & 0x3FFu : 0u;
}

inline bool PsetCan(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, self = ctx.ecx, ren = X86_MEM32(sp + 4);
    if ((X86_MEM32(0x51F5D4) & 3u) != 3u) return false;  // 0x280A10's construction and the zeroing, done once
    const uint32_t lo = sp - 0x80, n = 0x90;
    if (!Apart(self, 0x28, lo, n) || !Apart(ren, 0x1BC, lo, n)) return false;
    const uint32_t tmpl = X86_MEM32(X86_MEM32(self));
    if (!Apart(tmpl, 0x84, lo, n)) return false;
    if (X86_MEM32(tmpl + 0x14) == 0) {
        const int32_t d = int32_t(X86_MEM32(X86_MEM32(tmpl + 0x78)));
        if (d == 0 || d == -1) return false;
    }
    return true;
}

// part A: from the entry (esp at the return address) to the call of 0x2D8330, its argument pushed (esp - 0x30)
void PsetPartA(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, self = ctx.ecx, ebp0 = ctx.ebp;
    const bool dbl = (ctx.fcw & 0x300) != 0;
    X86_MEM32(sp - 0x24) = ctx.ebx;  // sub esp, 0x20; push ebx; push esi; push edi
    X86_MEM32(sp - 0x28) = ctx.esi;
    X86_MEM32(sp - 0x2C) = ctx.edi;
    const uint32_t tmpl = X86_MEM32(X86_MEM32(self));
    // t = [esi+4] / [esi+8] at [esp0-0x1C]; the 16-bit position at esi+0xC to [esp0-0xC], [esp0-8], [esp0-4]
    X86_MEMF32(sp - 0x1C) = float(R(dbl, F(self + 4) / F(self + 8)));
    X86_MEMF32(sp - 0xC) = float(H16f(X86_MEM16(self + 0xC)));
    X86_MEMF32(sp - 0x8) = float(H16f(X86_MEM16(self + 0xE)));
    const uint32_t tb = X86_MEM32(sp - 0x1C);  // ebx
    X86_MEM32(0x51F5A4) = X86_MEM32(sp - 0xC);
    X86_MEMF32(sp - 0x4) = float(H16f(X86_MEM16(self + 0x10)));
    X86_MEM32(0x51F5A8) = X86_MEM32(sp - 0x8);
    X86_MEM32(0x51F5AC) = X86_MEM32(sp - 0x4);
    // the first curve ([template] + 0x30) at t into [esp0-0x18]
    X86_MEM32(sp - 0x30) = tb;
    X86_MEM32(sp - 0x34) = sp - 0x18;
    X86_MEM32(sp - 0x38) = 0x281D49u;
    ctx.eax = X86_MEM32(sp - 0x4);
    ctx.edx = X86_MEM32(self);
    ctx.ebx = tb;
    ctx.esi = self;
    ctx.edi = tmpl;
    ctx.ecx = tmpl + 0x30;
    ctx.esp = sp - 0x38;
    NF42D0(ctx, base);
    // its first component times the 16-bit size at esi+0x1C: [esp0-0x18], [0x51F5B0], [0x51F5B4]
    {
        const float p = float(R(dbl, H16f(X86_MEM16(self + 0x1C)) * F(sp - 0x18)));
        X86_MEMF32(sp - 0x18) = p;
        X86_MEMF32(0x51F5B0) = p;
        X86_MEMF32(0x51F5B4) = p;
    }
    // the frame index: by the template's mode, from the frame table's count
    const uint32_t mode = X86_MEM32(tmpl + 0x14);
    uint32_t idx = 0;
    if (mode == 1) {
        const uint32_t k = uint32_t(int32_t(int16_t(X86_MEM16(self + 0x22))));
        const uint32_t tab = X86_MEM32(tmpl + 0x78);
        const double nf = double(int32_t(X86_MEM32(tab + k * 4u)));
        X86_MEMF32(sp - 0x30) = float(R(dbl, R(dbl, nf - F(0x3B21D4)) * F(sp - 0x1C)));
        idx = FtolI(F(sp - 0x30), false);
    } else if (mode == 0) {
        const uint32_t k = uint32_t(int32_t(int16_t(X86_MEM16(self + 0x24))));
        const double pr = R(dbl, F(self + 4) * F(tmpl + 0x18));
        X86_MEM32(sp - 0x10) = k;
        X86_MEMF32(sp - 0x30) = float(R(dbl, pr + double(int32_t(X86_MEM32(sp - 0x10)))));
        const int32_t v = int32_t(FtolI(F(sp - 0x30), false));
        idx = uint32_t(v % int32_t(X86_MEM32(X86_MEM32(tmpl + 0x78))));
    }
    const uint32_t k2 = uint32_t(int32_t(int16_t(X86_MEM16(self + 0x22))));
    const uint32_t row = X86_MEM32(X86_MEM32(tmpl + 0x80) + k2 * 4u);
    const uint32_t frame = X86_MEM32(row + idx * 4u);
    // the second curve (template + 0x3F) at t into [esp0-0x20]
    X86_MEM32(sp - 0x30) = tb;
    X86_MEM32(sp - 0x34) = sp - 0x20;
    X86_MEM32(0x51F5D0) = frame;
    X86_MEM32(sp - 0x38) = 0x281DD6u;
    ctx.eax = frame;
    ctx.edx = row;
    ctx.ecx = tmpl + 0x3F;
    ctx.esp = sp - 0x38;
    NF42D0(ctx, base);
    // the colour: its first component times the 16-bit value at esi+0x1E and the constant, plus the one at esi+0x20
    {
        const double a = R(dbl, R(dbl, H16f(X86_MEM16(self + 0x1E)) * F(sp - 0x20)) * F(0x3B2350));
        X86_MEMF32(sp - 0x20) = float(a);
        const double c = R(dbl, H16f(X86_MEM16(self + 0x20)) + F(sp - 0x20));
        X86_MEM32(0x51F5B8) = 0;
        X86_MEM32(0x51F5BC) = 0;
        X86_MEM32(0x51F5C0) = 0x3F800000u;
        X86_MEMF32(0x51F5CC) = float(c);
        X86_MEM32(0x51F5C4) = 0x3F800000u;
        if (X86_MEM8(self + 0x26) & 2u) {
            X86_MEM32(0x51F5B8) = 0x3F800000u;
            X86_MEM32(0x51F5C0) = 0;
        }
        if (X86_MEM8(self + 0x26) & 1u) {
            X86_MEM32(0x51F5BC) = 0x3F800000u;
            X86_MEM32(0x51F5C4) = 0;
        }
    }
    // the frame's rectangle from the renderable's 14-byte entries: each corner the 16-bit size at e+4 / e+6 times the
    // flip above, plus the origin at e / e+2 (the product kept in the renderable's slot, [esp0+4])
    const uint32_t ren = X86_MEM32(sp + 4);
    const uint32_t i14 = X86_MEM32(0x51F5D0) * 14u;
    X86_MEM32(sp - 0x30) = ebp0;  // push ebp
    uint32_t e = 0, h = 0;
    auto corner = [&](uint32_t g, uint32_t om, uint32_t oa) __attribute__((always_inline)) {
        e = i14 + X86_MEM32(ren + 0x1B8);
        X86_MEMF32(sp + 4) = float(R(dbl, H16f(X86_MEM16(e + om)) * F(g)));
        h = X86_MEM16(e + oa);
        X86_MEMF32(g) = float(R(dbl, H16f(uint16_t(h)) + F(sp + 4)));
    };
    corner(0x51F5B8, 4, 0);
    corner(0x51F5BC, 6, 2);
    corner(0x51F5C0, 4, 0);
    const uint32_t e3 = e;  // ebp
    corner(0x51F5C4, 6, 2);
    // the third curve (template + 0x4E) into [esp0-0x14] and the fourth (template + 0x5D) into 0x51F598, both at the
    // value in t's slot now (the second curve may have written over it)
    const uint32_t t2 = X86_MEM32(sp - 0x1C);
    X86_MEM32(sp - 0x34) = t2;
    X86_MEM32(sp - 0x38) = sp - 0x14;
    X86_MEM32(sp - 0x3C) = 0x281F2Bu;
    ctx.eax = sp - 0x14;
    ctx.ecx = tmpl + 0x4E;
    ctx.edx = H16Edx(uint16_t(h));
    ctx.ebx = ren;
    ctx.esi = t2;
    ctx.ebp = e3;
    ctx.esp = sp - 0x3C;
    NF42D0(ctx, base);
    X86_MEM32(sp - 0x34) = t2;
    X86_MEM32(sp - 0x38) = 0x51F598u;
    X86_MEM32(sp - 0x3C) = 0x281F39u;
    ctx.ecx = tmpl + 0x5D;
    ctx.esp = sp - 0x3C;
    NF42D0(ctx, base);
    // the alpha by the template's mode at +0x70: 0 its byte from the third curve, 1 the size vector scaled by it
    uint32_t mode2 = X86_MEM32(tmpl + 0x70);
    ctx.ebp = X86_MEM32(sp - 0x30);  // pop ebp
    if (mode2 == 0) {
        X86_MEM32(sp - 0x30) = X86_MEM32(sp - 0x14);
        X86_MEM8(0x51F5CB) = uint8_t(FtolI(F(sp - 0x30), true));
    } else if (--mode2 == 0) {
        X86_MEMF32(sp - 0x30) = float(R(dbl, F(sp - 0x14) * F(0x3BA860)));
        const double s = F(sp - 0x30);  // 0x11860 on 0x51F598 (N11860's order)
        X86_MEMF32(0x51F598) = float(R(dbl, s * F(0x51F598)));
        X86_MEMF32(0x51F59C) = float(R(dbl, s * F(0x51F59C)));
        X86_MEMF32(0x51F5A0) = float(R(dbl, s * F(0x51F5A0)));
    }
    // the size vector's three bytes
    const uint32_t g0 = X86_MEM32(0x51F598);
    X86_MEM32(sp - 0x30) = g0;
    X86_MEM8(0x51F5CA) = uint8_t(FtolI(F(sp - 0x30), true));
    X86_MEM32(sp - 0x30) = X86_MEM32(0x51F59C);
    X86_MEM8(0x51F5C9) = uint8_t(FtolI(F(sp - 0x30), true));
    X86_MEM32(sp - 0x30) = X86_MEM32(0x51F5A0);
    const uint32_t last = FtolI(F(sp - 0x30), true);
    X86_MEM8(0x51F5C8) = uint8_t(last);
    // push 0x51F5A4; mov ecx, ebx: the call of 0x2D8330 next
    X86_MEM32(sp - 0x30) = 0x51F5A4u;
    ctx.eax = last;
    ctx.ecx = ren;
    ctx.edx = g0;
    ctx.edi = mode2;
    ctx.esp = sp - 0x30;
}

// 0x21EBA0 (stdcall, two floats a and b, ret 8): a when float(a - b)'s bits are a positive int, else b, pushed on the
// x87 stack; eax those bits, ecx float(a - b)'s. Its frame lies below the returned esp
NATIVE_BODY void N21EBA0(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, ab = X86_MEM32(sp + 4), bb = X86_MEM32(sp + 8);
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const uint32_t db = Bits(float(R(dbl, Fb(ab) - Fb(bb))));
    const uint32_t r = int32_t(db) > 0 ? ab : bb;
    ctx.eax = r;
    ctx.ecx = db;
    const uint32_t t = (ctx.top + 7) & 7;
    ctx.st[t] = Fb(r);
    ctx.top = t;
    ctx.esp = sp + 12;
}

// part B: from 0x2D8330's return (its argument popped) to the function's return
void PsetPartB(X86Context& ctx, uint8_t* base) {
    const bool dbl = (ctx.fcw & 0x300) != 0;
    const uint32_t ren = ctx.ebx;
    // mov ecx, ebx; call 0x2D7E80 (lea eax, [ecx+0x150]); push eax; mov ecx, 0x51F5A4; call 0x117E0
    X86_MEM32(ctx.esp - 4) = 0x281FB3u;
    ctx.eax = ren + 0x150;
    X86_PUSH32(ctx.eax);
    ctx.ecx = 0x51F5A4u;
    X86_PUSH32(0x281FBEu);
    N117E0(ctx, base);
    // the once-only zero vector at 0x4DF28C; pop edi
    ctx.eax = X86_MEM32(0x51AF60);
    ctx.edi = X86_MEM32(ctx.esp);
    ctx.esp += 4;
    if (!(ctx.eax & 1u)) {
        ctx.eax |= 1u;
        X86_MEM32(0x51AF60) = ctx.eax;
        X86_MEM32(0x4DF28C) = 0;
        X86_MEM32(0x4DF290) = 0;
        X86_MEM32(0x4DF294) = 0;
    }
    // ((z z + y y) + x x) + s s of the position and the size, as the virtual's argument
    double sum = R(dbl, F(0x51F5AC) * F(0x51F5AC));
    sum = R(dbl, sum + R(dbl, F(0x51F5A8) * F(0x51F5A8)));
    sum = R(dbl, sum + R(dbl, F(0x51F5A4) * F(0x51F5A4)));
    const double ss = R(dbl, F(0x51F5B0) * F(0x51F5B0));
    sum = R(dbl, sum + ss);
    ctx.edx = X86_MEM32(ren);
    X86_PUSH32(ctx.ecx);
    ctx.ecx = ren;
    X86_MEMF32(ctx.esp) = float(sum);
    const uint32_t target = X86_MEM32(ctx.edx + 0x24);
    if (target == 0xCC140u && !(X86_MEM16(ren + 0xEC) & 0x1000u)) {
        // 0xCC140 with its radius kept: push esi; eax = the word at +0xEC >> 12; fld [esi+0xCC]; pop esi; ret
        ctx.last_icall = target;
        X86_MEM32(ctx.esp - 4) = 0x282059u;
        X86_MEM32(ctx.esp - 8) = ctx.esi;
        ctx.eax = uint32_t(X86_MEM16(ren + 0xEC)) >> 12;
        const uint32_t t = (ctx.top + 7) & 7;
        ctx.st[t] = F(ren + 0xCC);
        ctx.top = t;
    } else {
        ctx.st[(ctx.top + 6) & 7] = ss;  // the generated code's x87 locals, written back before the call
        ctx.st[(ctx.top + 7) & 7] = sum;
        X86_PUSH32(0x282059u);
        x86_icall(ctx, base, target);
    }
    // push ecx; fstp [esp]; call 0x21EBA0 (the radius against the sum); fstp [ebx+0xCC]
    X86_PUSH32(ctx.ecx);
    X86_MEMF32(ctx.esp) = float(ctx.st[ctx.top]);
    ctx.top = (ctx.top + 1) & 7;
    X86_PUSH32(0x282062u);
    N21EBA0(ctx, base);
    const uint32_t rb = ctx.ebx;
    X86_MEMF32(rb + 0xCC) = float(ctx.st[ctx.top]);
    ctx.top = (ctx.top + 1) & 7;
    // the zero vector copied to +0xD0 and +0xDC, bit 5 of +0xED set
    uint32_t v0 = X86_MEM32(0x4DF28C);
    X86_MEM32(rb + 0xD0) = v0;
    uint32_t v1 = X86_MEM32(0x4DF290);
    X86_MEM32(rb + 0xD4) = v1;
    uint32_t v2 = X86_MEM32(0x4DF294);
    X86_MEM32(rb + 0xD8) = v2;
    v0 = X86_MEM32(0x4DF28C);
    X86_MEM32(rb + 0xDC) = v0;
    v1 = X86_MEM32(0x4DF290);
    X86_MEM32(rb + 0xE0) = v1;
    v2 = X86_MEM32(0x4DF294);
    X86_MEM8(rb + 0xED) = uint8_t(X86_MEM8(rb + 0xED) | 0x20u);
    X86_MEM32(rb + 0xE4) = v2;
    ctx.eax = v2;
    ctx.ecx = v1;
    ctx.edx = rb + 0xDC;
    // pop esi; pop ebx; add esp, 0x20; ret 4
    ctx.esi = X86_MEM32(ctx.esp);
    ctx.ebx = X86_MEM32(ctx.esp + 4);
    ctx.esp += 8 + 0x20 + 8;
}

void NF281C90(X86Context& ctx, uint8_t* base) {
    if (!PsetCan(ctx, base)) return __imp__sub_00281C90(ctx, base);
    PsetPartA(ctx, base);
    X86_PUSH32(0x281FACu);
    __imp__sub_002D8330(ctx, base);
    PsetPartB(ctx, base);
}

#undef F

// the shadow check: both from the same state, compared, the original's result kept
struct ShadowStats {
    std::atomic<uint64_t> calls{0}, mismatches{0};
};
constexpr int kRoutines = 21;
ShadowStats g_stats[kRoutines];
const uint32_t kVa[kRoutines] = {0x11630, 0x11770, 0x117E0, 0x11860, 0x11891, 0x118C0, 0xE3390, 0xE3300,
                                 0x11990, 0x11A80, 0x12190, 0x11680, 0x233680, 0x2C85AB, 0x2C69C5, 0x1E8B30,
                                 0x280DE0, 0x1A820, 0x1A880, 0x2C7140, 0x11890};

constexpr size_t kCtxBytes = offsetof(X86Context, thread_handle);  // the guest-visible state
// what the routines write: the object (36 bytes for the matrix, 48 with its translation, 12 for a vector: the snapshot
// must not run past it, an object can end at a page's end) and the stack from 16 bytes below the stack pointer to the
// first argument's slot (0x11990 reuses that slot: the original must start from it as the caller left it)
constexpr uint32_t kObjMax = 48, kStkBelow = 16, kStkAbove = 8;

// stack false: a native that leaves the dead stack below its returned esp unwritten (docs/MP-notes.md); the window
// below esp is then not compared
void Shadow(X86Context& ctx, uint8_t* base, Impl native, Impl orig, int idx, int live, uint32_t kObj, bool stack = true) {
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
    if (!what && stack && std::memcmp(stkn, base + sp - kStkBelow, sizeof(stkn)) != 0) what = "the stack";
    if (what) {
        g_stats[idx].mismatches.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(40, "native: %05X differs from the original in %s (eax %08X/%08X edx %08X/%08X esp %08X/%08X, "
                  "fcw %04X, object %08X)", kVa[idx], what, n.eax, ctx.eax, n.edx, ctx.edx, n.esp, ctx.esp, ctx.fcw,
                  obj);
    }
}

// the earlier dispatch, out of line: the original when the natives are off, the shadow check, else the native
template <void (*N)(X86Context&, uint8_t*)>
[[gnu::noinline]] void RunSlow(X86Context& ctx, uint8_t* base, Impl orig, int idx, int live, uint32_t bytes) {
    if (!game::g_native.load(std::memory_order_relaxed)) return orig(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return Shadow(ctx, base, N, orig, idx, live, bytes);
    N(ctx, base);
}

// the sort's shadow check: both from the same state, the registers, the slot below the top and the whole array compared
std::atomic<uint64_t> g_sort_calls{0}, g_sort_diffs{0};
[[gnu::noinline]] void SortShadow(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, first = X86_MEM32(sp + 4), last = X86_MEM32(sp + 8), top0 = ctx.top;
    if (last < first || (last - first) % 56 != 0 || last - first > (1u << 20)) return __imp__sub_001A38F0(ctx, base);
    const size_t n = last - first;
    std::vector<uint8_t> arr0(base + first, base + first + n), arrn;
    uint8_t c0[kCtxBytes], cn[kCtxBytes];
    std::memcpy(c0, &ctx, kCtxBytes);
    N1A38F0(ctx, base);
    std::memcpy(cn, &ctx, kCtxBytes);
    arrn.assign(base + first, base + first + n);
    std::memcpy(&ctx, c0, kCtxBytes);
    std::memcpy(base + first, arr0.data(), n);
    __imp__sub_001A38F0(ctx, base);
    g_sort_calls.fetch_add(1, std::memory_order_relaxed);
    const X86Context& nc = *reinterpret_cast<const X86Context*>(cn);
    const char* what = nullptr;
    if (std::memcmp(cn, &ctx, offsetof(X86Context, st)) != 0) what = "registers, flags or control words";
    else if (std::memcmp(&nc.st[(top0 + 7) & 7], &ctx.st[(top0 + 7) & 7], sizeof(double)) != 0) what = "the x87 slot";
    else if (n && std::memcmp(arrn.data(), base + first, n) != 0) what = "the array";
    if (what) {
        g_sort_diffs.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: 1A38F0 differs from the original in %s (%u elements, eax %08X/%08X ecx %08X/%08X edx "
                  "%08X/%08X)", what, uint32_t(n / 56), nc.eax, ctx.eax, nc.ecx, ctx.ecx, nc.edx, ctx.edx);
    }
}

[[gnu::noinline]] void PartSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_part.load(std::memory_order_relaxed)) return __imp__sub_00280DE0(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed))
        return Shadow(ctx, base, N280DE0, __imp__sub_00280DE0, 16, 8, 6, false);
    N280DE0(ctx, base);
}

// the float-to-int routines: every x87 slot compared (they load one), no object (ecx is not a pointer), not the dead stack
template <void (*N)(X86Context&, uint8_t*), Impl Orig, int Idx>
[[gnu::noinline]] void FtolSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_ftol.load(std::memory_order_relaxed)) return Orig(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return Shadow(ctx, base, N, Orig, Idx, 8, 0, false);
    N(ctx, base);
}

// the curve's shadow check: both from the same state; the registers (the status word's compare bits among them), the
// caller's six live x87 slots and out's 12 bytes compared, not the dead stack
std::atomic<uint64_t> g_curve_calls{0}, g_curve_diffs{0};
[[gnu::noinline]] void CurveShadow(X86Context& ctx, uint8_t* base) {
    const uint32_t self = ctx.ecx, out = X86_MEM32(ctx.esp + 4), top0 = ctx.top;
    uint8_t c0[kCtxBytes], cn[kCtxBytes], o0[12], on[12];
    std::memcpy(c0, &ctx, kCtxBytes);
    std::memcpy(o0, base + out, 12);
    NF42D0(ctx, base);
    std::memcpy(cn, &ctx, kCtxBytes);
    std::memcpy(on, base + out, 12);
    std::memcpy(&ctx, c0, kCtxBytes);
    std::memcpy(base + out, o0, 12);
    __imp__sub_000F42D0(ctx, base);
    g_curve_calls.fetch_add(1, std::memory_order_relaxed);
    const X86Context& n = *reinterpret_cast<const X86Context*>(cn);
    const char* what = nullptr;
    if (std::memcmp(cn, &ctx, offsetof(X86Context, st)) != 0) what = "registers, flags or control words";
    for (int k = 0; !what && k < 6; k++)
        if (std::memcmp(&n.st[(top0 + k) & 7], &ctx.st[(top0 + k) & 7], sizeof(double)) != 0) what = "a caller's x87 slot";
    if (!what && std::memcmp(&n.mm, &ctx.mm, kCtxBytes - offsetof(X86Context, mm)) != 0) what = "mm / xmm";
    if (!what && std::memcmp(on, base + out, 12) != 0) what = "out";
    if (what) {
        g_curve_diffs.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: F42D0 differs from the original in %s (eax %08X/%08X ecx %08X/%08X edx %08X/%08X fsw "
                  "%04X/%04X, this %08X, out %08X)", what, n.eax, ctx.eax, n.ecx, ctx.ecx, n.edx, ctx.edx, n.fsw,
                  ctx.fsw, self, out);
    }
}

[[gnu::noinline]] void CurveSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_curve.load(std::memory_order_relaxed)) return __imp__sub_000F42D0(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return CurveShadow(ctx, base);
    NF42D0(ctx, base);
}

// 0xE3390's dispatch out of line: every x87 slot and the 16-bit value compared, not the pushed float's dead slot
// (NE3390h leaves it unwritten)
[[gnu::noinline]] void H16Slow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native.load(std::memory_order_relaxed)) return __imp__sub_000E3390(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed))
        return Shadow(ctx, base, NE3390sel, __imp__sub_000E3390, 6, 8, 2, false);
    NE3390sel(ctx, base);
}

// the particle step's shadow check: both from the same state; the registers (the status word among them), the caller's
// three live x87 slots, the particle's 24 bytes and the seven globals compared. The original's own recursive calls run
// the original inside it (g_pupd_in_shadow; the game thread only)
std::atomic<uint64_t> g_pupd_calls{0}, g_pupd_diffs{0};
bool g_pupd_in_shadow = false;
[[gnu::noinline]] void PupdShadow(X86Context& ctx, uint8_t* base) {
    const uint32_t self = ctx.ecx, top0 = ctx.top;
    constexpr uint32_t kG = 0x51F57C, kGBytes = 0x1C;
    uint8_t c0[kCtxBytes], cn[kCtxBytes], s0[0x18], sn[0x18], g0[kGBytes], gn[kGBytes];
    std::memcpy(c0, &ctx, kCtxBytes);
    std::memcpy(s0, base + self, 0x18);
    std::memcpy(g0, base + kG, kGBytes);
    NF281380(ctx, base);
    std::memcpy(cn, &ctx, kCtxBytes);
    std::memcpy(sn, base + self, 0x18);
    std::memcpy(gn, base + kG, kGBytes);
    std::memcpy(&ctx, c0, kCtxBytes);
    std::memcpy(base + self, s0, 0x18);
    std::memcpy(base + kG, g0, kGBytes);
    g_pupd_in_shadow = true;
    __imp__sub_00281380(ctx, base);
    g_pupd_in_shadow = false;
    g_pupd_calls.fetch_add(1, std::memory_order_relaxed);
    const X86Context& n = *reinterpret_cast<const X86Context*>(cn);
    const char* what = nullptr;
    if (std::memcmp(cn, &ctx, offsetof(X86Context, st)) != 0) what = "registers, flags or control words";
    for (int k = 0; !what && k < 3; k++)
        if (std::memcmp(&n.st[(top0 + k) & 7], &ctx.st[(top0 + k) & 7], sizeof(double)) != 0) what = "a caller's x87 slot";
    if (!what && std::memcmp(&n.mm, &ctx.mm, kCtxBytes - offsetof(X86Context, mm)) != 0) what = "mm / xmm";
    if (!what && std::memcmp(sn, base + self, 0x18) != 0) what = "the particle";
    if (!what && std::memcmp(gn, base + kG, kGBytes) != 0) what = "the globals";
    if (what) {
        g_pupd_diffs.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: 281380 differs from the original in %s (eax %08X/%08X ecx %08X/%08X edx %08X/%08X fsw "
                  "%04X/%04X, this %08X)", what, n.eax, ctx.eax, n.ecx, ctx.ecx, n.edx, ctx.edx, n.fsw, ctx.fsw, self);
    }
}

[[gnu::noinline]] void PupdSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_pupd.load(std::memory_order_relaxed)) return __imp__sub_00281380(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) {
        if (g_pupd_in_shadow) return __imp__sub_00281380(ctx, base);
        return PupdShadow(ctx, base);
    }
    NF281380(ctx, base);
}

// the ray's shadow check: both from the same state; the registers (the status word among them), the caller's three live
// x87 slots, the globals, the six argument slots and both outputs compared
std::atomic<uint64_t> g_ray_calls{0}, g_ray_diffs{0};
[[gnu::noinline]] void RayShadow(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, top0 = ctx.top, o1 = X86_MEM32(sp + 4), o2 = X86_MEM32(sp + 8);
    constexpr uint32_t kG = 0x51B638, kGBytes = 0x34;
    uint8_t c0[kCtxBytes], cn[kCtxBytes], g0[kGBytes], gn[kGBytes], a0[24], an[24], x0[12], xn[12], y0[12], yn[12];
    std::memcpy(c0, &ctx, kCtxBytes);
    std::memcpy(g0, base + kG, kGBytes);
    std::memcpy(a0, base + sp + 4, 24);
    std::memcpy(x0, base + o1, 12);
    std::memcpy(y0, base + o2, 12);
    N220230(ctx, base);
    std::memcpy(cn, &ctx, kCtxBytes);
    std::memcpy(gn, base + kG, kGBytes);
    std::memcpy(an, base + sp + 4, 24);
    std::memcpy(xn, base + o1, 12);
    std::memcpy(yn, base + o2, 12);
    std::memcpy(&ctx, c0, kCtxBytes);
    std::memcpy(base + kG, g0, kGBytes);
    std::memcpy(base + sp + 4, a0, 24);
    std::memcpy(base + o1, x0, 12);
    std::memcpy(base + o2, y0, 12);
    __imp__sub_00220230(ctx, base);
    g_ray_calls.fetch_add(1, std::memory_order_relaxed);
    const X86Context& n = *reinterpret_cast<const X86Context*>(cn);
    const char* what = nullptr;
    if (std::memcmp(cn, &ctx, offsetof(X86Context, st)) != 0) what = "registers, flags or control words";
    for (int k = 0; !what && k < 3; k++)
        if (std::memcmp(&n.st[(top0 + k) & 7], &ctx.st[(top0 + k) & 7], sizeof(double)) != 0) what = "a caller's x87 slot";
    if (!what && std::memcmp(&n.mm, &ctx.mm, kCtxBytes - offsetof(X86Context, mm)) != 0) what = "mm / xmm";
    if (!what && std::memcmp(gn, base + kG, kGBytes) != 0) what = "the globals";
    if (!what && std::memcmp(an, base + sp + 4, 24) != 0) what = "the argument slots";
    if (!what && (std::memcmp(xn, base + o1, 12) != 0 || std::memcmp(yn, base + o2, 12) != 0)) what = "the outputs";
    if (what) {
        g_ray_diffs.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: 220230 differs from the original in %s (eax %08X/%08X ecx %08X/%08X edx %08X/%08X fsw "
                  "%04X/%04X)", what, n.eax, ctx.eax, n.ecx, ctx.ecx, n.edx, ctx.edx, n.fsw, ctx.fsw);
    }
}

[[gnu::noinline]] void RaySlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_ray.load(std::memory_order_relaxed)) return __imp__sub_00220230(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return RayShadow(ctx, base);
    N220230(ctx, base);
}

// the particle set-up's shadow check. Running both whole would append the vertex twice (0x2D8330), so: part A runs
// natively from the entry state and its result is kept aside, the state is put back, and the original runs; at its
// call of 0x2D8330 (the host definition below) part A is compared (the registers, the status word, five live x87
// slots, the globals 0x51F598-0x51F5D7, the frame from the return address pushed to the renderable's slot) and, after
// that call returns, part B's starting state is kept. When the virtual call is 0xCC140 reading a kept radius (no side
// effect), part B then runs natively from that state once the original has returned, and its end is compared (the
// registers, five live slots, the globals, the radius and vectors at +0xCC-+0xEF, the vector at 0x4DF28C and its flag);
// the original's results are put back either way
struct PsetCheck {
    bool active = false, seen = false, b_ok = false;
    uint32_t sp = 0, ren = 0, top0 = 0;
    uint8_t ca[kCtxBytes], ga[0x40], fa[0x3C];
    uint8_t cb[kCtxBytes], gb[0x40], fb[0x3C], ob[0x24], vb[12], kb[4];
};
PsetCheck g_pck;  // the game thread's
std::atomic<uint64_t> g_pset_calls{0}, g_pset_diffs{0}, g_pset_bcalls{0};
constexpr uint32_t kPsetG = 0x51F598;

// live: the caller's x87 slots compared. Five at 0x2D8330's call (part A's callees use at most three of their own);
// two at the end, as for 0x117E0 itself (part B calls it, and its six slots of its own wrap around onto the rest)
const char* PsetCompare(const uint8_t* want, const X86Context& ctx, uint32_t top0, int live) {
    const X86Context& w = *reinterpret_cast<const X86Context*>(want);
    if (std::memcmp(want, &ctx, offsetof(X86Context, st)) != 0) return "registers, flags or control words";
    for (int k = 0; k < live; k++)
        if (std::memcmp(&w.st[(top0 + k) & 7], &ctx.st[(top0 + k) & 7], sizeof(double)) != 0) return "a caller's x87 slot";
    if (std::memcmp(&w.mm, &ctx.mm, kCtxBytes - offsetof(X86Context, mm)) != 0) return "mm / xmm";
    return nullptr;
}

void PsetDiff(const char* part, const char* what, const uint8_t* want, const X86Context& ctx) {
    const X86Context& w = *reinterpret_cast<const X86Context*>(want);
    g_pset_diffs.fetch_add(1, std::memory_order_relaxed);
    LOG_FIRST(20, "native: 281C90 %s differs from the original in %s (eax %08X/%08X ecx %08X/%08X edx %08X/%08X esi "
              "%08X/%08X edi %08X/%08X esp %08X/%08X fsw %04X/%04X)", part, what, w.eax, ctx.eax, w.ecx, ctx.ecx, w.edx,
              ctx.edx, w.esi, ctx.esi, w.edi, ctx.edi, w.esp, ctx.esp, w.fsw, ctx.fsw);
}

constexpr bool kPsetShadowRetired = true;  // PsetShadow below says why

// the original's call of 0x2D8330 while PsetShadow runs it
void PsetHook(X86Context& ctx, uint8_t* base) {
    g_pck.seen = true;
    const char* what = PsetCompare(g_pck.ca, ctx, g_pck.top0, 5);
    if (!what && std::memcmp(g_pck.ga, base + kPsetG, 0x40) != 0) what = "the globals";
    if (!what && std::memcmp(g_pck.fa, base + g_pck.sp - 0x34, 0x3C) != 0) what = "the frame";
    if (what) PsetDiff("part A", what, g_pck.ca, ctx);
    __imp__sub_002D8330(ctx, base);
    const uint32_t ren = ctx.ebx;
    g_pck.ren = ren;
    std::memcpy(g_pck.cb, &ctx, kCtxBytes);
    std::memcpy(g_pck.gb, base + kPsetG, 0x40);
    std::memcpy(g_pck.fb, base + g_pck.sp - 0x34, 0x3C);
    std::memcpy(g_pck.ob, base + ren + 0xCC, 0x24);
    std::memcpy(g_pck.vb, base + 0x4DF28C, 12);
    std::memcpy(g_pck.kb, base + 0x51AF60, 4);
    g_pck.b_ok = X86_MEM32(X86_MEM32(ren) + 0x24) == 0xCC140u && !(X86_MEM16(ren + 0xEC) & 0x1000u);
}

[[gnu::noinline]] void PsetShadow(X86Context& ctx, uint8_t* base) {
    // (2026-11-30) retired: since 0.1.29's csr_locals the original 0x281C90 keeps its ebx/esi/edi/ebp in host locals,
    // so the context during its call of 0x2D8330 holds its caller's values, not the ones part A compares and PsetHook
    // reads (ctx.ebx, the renderable: the shadow run read guest address ebx + 0xEC and faulted). The original runs
    // alone; the native (unchanged) was compared on the console in 0.1.24 (docs/MP-notes.md)
    if (kPsetShadowRetired || g_pck.active || !PsetCan(ctx, base)) return __imp__sub_00281C90(ctx, base);
    const uint32_t sp = ctx.esp, top0 = ctx.top;
    uint8_t c0[kCtxBytes], g0[0x40], f0[0x3C];
    std::memcpy(c0, &ctx, kCtxBytes);
    std::memcpy(g0, base + kPsetG, 0x40);
    std::memcpy(f0, base + sp - 0x34, 0x3C);
    PsetPartA(ctx, base);
    X86_PUSH32(0x281FACu);
    std::memcpy(g_pck.ca, &ctx, kCtxBytes);
    std::memcpy(g_pck.ga, base + kPsetG, 0x40);
    std::memcpy(g_pck.fa, base + sp - 0x34, 0x3C);
    std::memcpy(&ctx, c0, kCtxBytes);
    std::memcpy(base + kPsetG, g0, 0x40);
    std::memcpy(base + sp - 0x34, f0, 0x3C);
    g_pck.active = true;
    g_pck.seen = false;
    g_pck.b_ok = false;
    g_pck.sp = sp;
    g_pck.top0 = top0;
    __imp__sub_00281C90(ctx, base);
    g_pck.active = false;
    g_pset_calls.fetch_add(1, std::memory_order_relaxed);
    if (!g_pck.seen) {
        g_pset_diffs.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(8, "native: 281C90's original returned without calling 0x2D8330");
        return;
    }
    if (!g_pck.b_ok) return;
    // part B natively from where the original was at 0x2D8330's return, against the original's end
    const uint32_t ren = g_pck.ren;
    uint8_t ce[kCtxBytes], ge[0x40], fe[0x3C], oe[0x24], ve[12], ke[4];
    std::memcpy(ce, &ctx, kCtxBytes);
    std::memcpy(ge, base + kPsetG, 0x40);
    std::memcpy(fe, base + sp - 0x34, 0x3C);
    std::memcpy(oe, base + ren + 0xCC, 0x24);
    std::memcpy(ve, base + 0x4DF28C, 12);
    std::memcpy(ke, base + 0x51AF60, 4);
    std::memcpy(&ctx, g_pck.cb, kCtxBytes);
    std::memcpy(base + kPsetG, g_pck.gb, 0x40);
    std::memcpy(base + sp - 0x34, g_pck.fb, 0x3C);
    std::memcpy(base + ren + 0xCC, g_pck.ob, 0x24);
    std::memcpy(base + 0x4DF28C, g_pck.vb, 12);
    std::memcpy(base + 0x51AF60, g_pck.kb, 4);
    PsetPartB(ctx, base);
    g_pset_bcalls.fetch_add(1, std::memory_order_relaxed);
    const char* what = PsetCompare(ce, ctx, top0, 2);
    if (!what && std::memcmp(ge, base + kPsetG, 0x40) != 0) what = "the globals";
    if (!what && std::memcmp(oe, base + ren + 0xCC, 0x24) != 0) what = "the renderable";
    if (!what && (std::memcmp(ve, base + 0x4DF28C, 12) != 0 || std::memcmp(ke, base + 0x51AF60, 4) != 0))
        what = "the zero vector";
    if (what) PsetDiff("part B", what, ce, ctx);
    std::memcpy(&ctx, ce, kCtxBytes);
    std::memcpy(base + kPsetG, ge, 0x40);
    std::memcpy(base + sp - 0x34, fe, 0x3C);
    std::memcpy(base + ren + 0xCC, oe, 0x24);
    std::memcpy(base + 0x4DF28C, ve, 12);
    std::memcpy(base + 0x51AF60, ke, 4);
}

[[gnu::noinline]] void PsetSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_pset.load(std::memory_order_relaxed)) return __imp__sub_00281C90(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return PsetShadow(ctx, base);
    NF281C90(ctx, base);
}

[[gnu::noinline]] void SortSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_sort.load(std::memory_order_relaxed)) return __imp__sub_001A38F0(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return SortShadow(ctx, base);
    N1A38F0(ctx, base);
}

// 0xCCE40's shadow check: the native, then the original from the same registers and object, compared (the registers,
// the caller's two live x87 slots, the object from the local matrix to the parent pointer). Two slots: the original
// calls 0x11770 (and 0x11680 with a parent), whose generated code uses six slots below the top, which in a ring of
// eight are the caller's st2-st7 (their own checks compare two for the same reason). The parent is brought up to date
// by the native's pass (through its own check, nested); the original's pass finds it so and returns at once
std::atomic<uint64_t> g_world_calls{0}, g_world_diffs{0};
[[gnu::noinline]] void WorldShadow(X86Context& ctx, uint8_t* base) {
    const uint32_t obj = ctx.ecx, top0 = ctx.top;
    constexpr uint32_t kOff = 0x38, kBytes = 0xCC;
    uint8_t c0[kCtxBytes], cn[kCtxBytes], o0[kBytes], on[kBytes];
    std::memcpy(c0, &ctx, kCtxBytes);
    std::memcpy(o0, base + obj + kOff, kBytes);
    NCCE40(ctx, base);
    std::memcpy(cn, &ctx, kCtxBytes);
    std::memcpy(on, base + obj + kOff, kBytes);
    std::memcpy(&ctx, c0, kCtxBytes);
    std::memcpy(base + obj + kOff, o0, kBytes);
    __imp__sub_000CCE40(ctx, base);
    g_world_calls.fetch_add(1, std::memory_order_relaxed);
    const X86Context& n = *reinterpret_cast<const X86Context*>(cn);
    const char* what = nullptr;
    if (std::memcmp(cn, &ctx, offsetof(X86Context, st)) != 0) what = "registers, flags or control words";
    for (int k = 0; !what && k < 2; k++)
        if (std::memcmp(&n.st[(top0 + k) & 7], &ctx.st[(top0 + k) & 7], sizeof(double)) != 0) what = "a caller's x87 slot";
    if (!what && std::memcmp(&n.mm, &ctx.mm, kCtxBytes - offsetof(X86Context, mm)) != 0) what = "mm / xmm";
    if (!what && std::memcmp(on, base + obj + kOff, kBytes) != 0) what = "the object's matrices";
    if (what) {
        g_world_diffs.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: CCE40 differs from the original in %s (eax %08X/%08X ecx %08X/%08X edx %08X/%08X fsw "
                  "%04X/%04X)", what, n.eax, ctx.eax, n.ecx, ctx.ecx, n.edx, ctx.edx, n.fsw, ctx.fsw);
    }
}

[[gnu::noinline]] void WorldSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_world.load(std::memory_order_relaxed)) return __imp__sub_000CCE40(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return WorldShadow(ctx, base);
    NCCE40(ctx, base);
}

// 0xCC280 (2026-12-02, series a48): a node list and every node under it marked; thiscall (ecx the first node), no
// arguments, ret. For each node from ecx along the next links (+0xF8): its flags word at +0xEC gains 0x40 and loses 0x20;
// then, when its child (+8, read through the getter 0x21950) is not 0, the child's list the same way; then the node's
// next is read. Its callers 0xCC760, 0xCC7B0 and 0xCC800 set a node's local transform, mark the node and call this for
// its children: every world matrix under it goes stale. The original recurses for each child (its push of esi, the
// return address and a register call each time); this one keeps the nodes whose next is still to be read on a host
// stack: the same nodes in the same order, the same reads and writes. At a node with a child it also starts the loads of
// the node's next (its flags' line and its child link's), which is reached only after the whole subtree.
// The registers as the original leaves them: eax 0 (the last node marked has no child, so the getter's last result was 0
// and each pending call hands it back), ecx the last node marked, edx as handed, esp past the return address. Its
// pushes are below that esp: dead, not made
constexpr int kTreeStack = 128;
[[gnu::noinline]] uint32_t TreeMarkDeep(uint8_t* base, uint32_t node);
NATIVE_BODY uint32_t TreeMark(uint8_t* base, uint32_t node) {
    uint32_t pending[kTreeStack];
    int depth = 0;
    uint32_t last;
    for (;;) {
        X86_MEM16(node + 0xEC) = uint16_t((X86_MEM16(node + 0xEC) & 0xFFDFu) | 0x40u);
        const uint32_t child = X86_MEM32(node + 8);
        if (child) {
            const uint32_t next = X86_MEM32(node + 0xF8);
            if (next) {
                __builtin_prefetch(base + uint64_t(next) + 0xEC, 1, 3);
                __builtin_prefetch(base + uint64_t(next) + 8, 0, 3);
            }
            if (__builtin_expect(depth < kTreeStack, 1)) {
                pending[depth++] = node;
                node = child;
                continue;
            }
            last = TreeMarkDeep(base, child);  // deeper than the host stack holds: that subtree by a call of its own
        } else {
            last = node;
        }
        node = X86_MEM32(node + 0xF8);
        while (!node) {
            if (!depth) return last;
            node = X86_MEM32(pending[--depth] + 0xF8);
        }
    }
}
[[gnu::noinline]] uint32_t TreeMarkDeep(uint8_t* base, uint32_t node) { return TreeMark(base, node); }

// kShadowNoTls (2026-12-02, series a50): the shadow checks' buffers are locals, not thread_local. Thread-local storage
// ends with libnx's 1025-byte path buffer (__nx_dev_path_buf); Ryujinx's scheduler names a thread by reading a pointer
// at a fixed place in it (the nn::os thread type a libnx thread does not have), and with the three vectors of BoxShadow
// added the path buffer moved down 0x70 bytes, so that place fell 64 bytes into the path: the first long path opened
// was read as a pointer and Ryujinx stopped at startup (a stack overflow in its own fault report). The console never
// reads it; the emulator checks need it to stay clear. Check: tools/check_tls.py on the ELF after a build
// the shadow check: the nodes the walk reaches listed with their flags first (a read-only walk, which also counts the
// tree's shape), the native, its flags kept and the old ones put back, then the original from the same registers;
// the four registers it hands back, the rest of the context and every listed node's flags compared. The original's
// own calls of 0xCC280 (its recursion) run the original too (t_tree_orig)
std::atomic<uint64_t> g_tree_calls{0}, g_tree_diffs{0}, g_tree_nodes{0}, g_tree_inner{0};
std::atomic<uint32_t> g_tree_maxdepth{0}, g_tree_maxnodes{0};
thread_local bool t_tree_orig = false;
[[gnu::noinline]] X86Regs TreeShadow(X86Context& ctx, uint8_t* base, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx,
                                     uint32_t a_esp) {
    std::vector<uint32_t> nodes, pend;  // locals, not thread_local: kShadowNoTls
    std::vector<uint16_t> before, after;
    uint64_t inner = 0;
    uint32_t deepest = 0;
    for (uint32_t node = a_ecx;;) {
        nodes.push_back(node);
        before.push_back(X86_MEM16(node + 0xEC));
        const uint32_t child = X86_MEM32(node + 8);
        if (child) {
            inner++;
            pend.push_back(node);
            if (pend.size() > deepest) deepest = uint32_t(pend.size());
            node = child;
            continue;
        }
        node = X86_MEM32(node + 0xF8);
        while (!node && !pend.empty()) {
            node = X86_MEM32(pend.back() + 0xF8);
            pend.pop_back();
        }
        if (!node) break;
    }
    const uint32_t last = TreeMark(base, a_ecx);
    for (uint32_t n : nodes) after.push_back(X86_MEM16(n + 0xEC));
    for (size_t i = nodes.size(); i-- > 0;) X86_MEM16(nodes[i] + 0xEC) = before[i];
    uint8_t c0[kCtxBytes], c1[kCtxBytes];
    std::memcpy(c0, &ctx, kCtxBytes);
    t_tree_orig = true;
    const X86Regs r = __body__sub_000CC280(ctx, base, a_eax, a_ecx, a_edx, a_esp);
    t_tree_orig = false;
    std::memcpy(c1, &ctx, kCtxBytes);
    X86Context& k1 = *reinterpret_cast<X86Context*>(c1);
    const X86Context& k0 = *reinterpret_cast<const X86Context*>(c0);
    k1.eax = k0.eax;  // the PC test build's poison writes the four at the body's entry
    k1.ecx = k0.ecx;
    k1.edx = k0.edx;
    k1.esp = k0.esp;
    g_tree_calls.fetch_add(1, std::memory_order_relaxed);
    g_tree_nodes.fetch_add(nodes.size(), std::memory_order_relaxed);
    g_tree_inner.fetch_add(inner, std::memory_order_relaxed);
    if (deepest > g_tree_maxdepth.load(std::memory_order_relaxed))
        g_tree_maxdepth.store(deepest, std::memory_order_relaxed);
    if (nodes.size() > g_tree_maxnodes.load(std::memory_order_relaxed))
        g_tree_maxnodes.store(uint32_t(nodes.size()), std::memory_order_relaxed);
    const char* what = nullptr;
    if (r.eax != 0 || r.ecx != last || r.edx != a_edx || r.esp != a_esp + 4) what = "the registers handed back";
    else if (std::memcmp(c0, c1, kCtxBytes) != 0) what = "the context";
    for (size_t i = 0; !what && i < nodes.size(); i++)
        if (X86_MEM16(nodes[i] + 0xEC) != after[i]) what = "a node's flags";
    if (what) {
        g_tree_diffs.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: CC280 differs from the original in %s (first node %08X, %zu nodes; eax %08X ecx %08X/%08X "
                  "edx %08X/%08X esp %08X/%08X)", what, a_ecx, nodes.size(), r.eax, last, r.ecx, a_edx, r.edx,
                  a_esp + 4, r.esp);
    }
    return r;
}

// off (an A/B's B half, natives off), the original's own recursion under the shadow check, the check, or the native
[[gnu::noinline]] X86Regs TreeSlow(X86Context& ctx, uint8_t* base, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx,
                                   uint32_t a_esp) {
    if (t_tree_orig || !game::g_native_tree.load(std::memory_order_relaxed))
        return __body__sub_000CC280(ctx, base, a_eax, a_ecx, a_edx, a_esp);
    if (game::g_native_shadow.load(std::memory_order_relaxed))
        return TreeShadow(ctx, base, a_eax, a_ecx, a_edx, a_esp);
    return X86Regs{0, TreeMark(base, a_ecx), a_edx, a_esp + 4};
}

// 0xCD040 (2026-12-02, series a50): a node's bounding box against the camera's planes; thiscall (ecx the node), the
// camera and a pointer to a plane mask on the stack, ret 8. Its one caller is 0xCDAE0 (the node's visibility test).
// The box's corners are made from its two ends (the node's virtuals +0x28 and +0x2C, 0xCC160 and 0xCC180: node+0xD0 and
// node+0xDC) in the eight 12-byte temporaries at 0x4E7DF8 (zeroed the first time, flag 0x4E7E58 bit 0), then each corner
// in turn is put into world space by the node's world matrix (0xCCE40 first when it is stale, flag 0x20 of +0xEC; then
// 0x117E0, in place) and tested against each plane the mask selects (the camera's count at +0x3D4, the planes from
// +0x218, 0x1C bytes each: the normal, then a point on the plane). A corner is outside a plane when n.c - n.p > 0. The
// mask's word gets every plane any corner is outside of; the function returns al 1 when no plane has all eight outside.
// The original's x87 work stored three stack registers and the compare's condition bits in the context for every plane
// tested (12 % of its time in Docks B-2, P14, and another 12 % in x87_compare): here the values stay in host registers
// and only the last plane's reach the context, before any call that could see them and at the end. Everything else as
// the original does it, in its order: the same reads and writes of guest memory, the same arithmetic (x87 precision
// control as the context holds it). The registers as it leaves them: eax the all-outside mask with al set when it is 0,
// ecx past the last corner's planes (the camera when it has none), edx the all-outside mask, esp past the arguments.
// Its frame (the saved registers, the two locals, the calls' return addresses and arguments) lies below that esp: dead,
// not made. Taken only when the virtuals are 0xCC160 and 0xCC180 and the box needs no update (flag 0x1000), and when
// the mask lies clear of the frame; anything else runs the original
constexpr uint32_t kBoxCorners = 0x4E7DF8u, kBoxInit = 0x4E7E58u;
#define F(a) double(X86_MEMF32(a))  // as at the top (undefined after the earlier natives)

// N117E0's work: v = v * M + t (M 4x3 by rows, the translation its fourth row)
inline void Vec43(uint8_t* base, uint32_t v, uint32_t m, bool dbl) {
    const double v0 = F(v), v1 = F(v + 4), v2 = F(v + 8);
    const double x = R(dbl, R(dbl, R(dbl, v0 * F(m)) + R(dbl, v1 * F(m + 12))) + R(dbl, v2 * F(m + 24)));
    const double y = R(dbl, R(dbl, R(dbl, v0 * F(m + 4)) + R(dbl, v1 * F(m + 16))) + R(dbl, v2 * F(m + 28)));
    const double z = R(dbl, R(dbl, R(dbl, v0 * F(m + 8)) + R(dbl, v1 * F(m + 20))) + R(dbl, v2 * F(m + 32)));
    const double tx = R(dbl, x + F(m + 36)), ty = R(dbl, y + F(m + 40)), tz = R(dbl, z + F(m + 44));
    X86_MEMF32(v) = float(tx);
    X86_MEMF32(v + 4) = float(ty);
    X86_MEMF32(v + 8) = float(tz);
}

NATIVE_BODY bool BoxCan(uint8_t* base, uint32_t node, uint32_t esp0) {
    const uint32_t vt = X86_MEM32(node);
    if (X86_MEM32(vt + 0x28) != 0xCC160u || X86_MEM32(vt + 0x2C) != 0xCC180u) return false;
    if (X86_MEM16(node + 0xEC) & 0x1000u) return false;  // the box's own update ([vt+0x34]) first: the original
    return Apart(X86_MEM32(esp0 + 8), 4, esp0 - 0x40, 0x4C);
}

// the native, once BoxCan has passed; esp0 the esp the call came in with (the return address)
NATIVE_BODY X86Regs BoxPlanes(X86Context& ctx, uint8_t* base, uint32_t node, uint32_t esp0) {
    if (!(X86_MEM8(kBoxInit) & 1u)) {  // the temporaries zeroed the first time
        X86_MEM32(kBoxInit) = X86_MEM32(kBoxInit) | 1u;
        std::memset(base + kBoxCorners, 0, 96);
    }
    const uint32_t lo = node + 0xD0, hi = node + 0xDC;  // 0xCC160 and 0xCC180 hand these back
    const uint32_t lx = X86_MEM32(lo), ly = X86_MEM32(lo + 4), lz = X86_MEM32(lo + 8);
    X86_MEM32(kBoxCorners) = lx;
    X86_MEM32(kBoxCorners + 4) = ly;
    X86_MEM32(kBoxCorners + 8) = lz;
    const uint32_t hx = X86_MEM32(hi), hy = X86_MEM32(hi + 4), hz = X86_MEM32(hi + 8);
    X86_MEM32(kBoxCorners + 0x54) = hx;
    X86_MEM32(kBoxCorners + 0x58) = hy;
    X86_MEM32(kBoxCorners + 0x5C) = hz;
    const uint32_t mid[6][3] = {{hx, ly, lz}, {hx, hy, lz}, {lx, hy, lz}, {lx, ly, hz}, {hx, ly, hz}, {lx, hy, hz}};
    for (int i = 0; i < 6; i++) {  // 0x116F0 six times
        X86_MEM32(kBoxCorners + 12 * (i + 1)) = mid[i][0];
        X86_MEM32(kBoxCorners + 12 * (i + 1) + 4) = mid[i][1];
        X86_MEM32(kBoxCorners + 12 * (i + 1) + 8) = mid[i][2];
    }
    const uint32_t cam = X86_MEM32(esp0 + 4), outp = X86_MEM32(esp0 + 8);
    const uint32_t mask = X86_MEM32(outp);  // [esp+0x14]: the planes to test
    uint32_t all = 0xFFFFu;                 // [esp+0x10]: the planes every corner so far is outside of
    X86_MEM32(outp) = 0;
    uint32_t eax = hz, edx = hy;  // as the last 0x116F0 leaves them, for a call of 0xCCE40
    uint32_t edi = ctx.edi, ecx = cam;
    // the last plane tested: its three x87 registers and compare, not yet in the context
    bool pending = false;
    double s5 = 0, s6 = 0, s7 = 0, zp = 0;
    const auto flush = [&] {
        const uint32_t t = ctx.top;
        ctx.st[(t + 5) & 7] = s5;
        ctx.st[(t + 6) & 7] = s6;
        ctx.st[(t + 7) & 7] = s7;
        x87_compare(ctx, s7, zp);
        pending = false;
    };
    for (uint32_t c = kBoxCorners; c != kBoxCorners + 96; c += 12) {
        const uint8_t flags = X86_MEM8(node + 0xEC);
        if (__builtin_expect(!(flags & 0x20u), 0)) {  // mov ecx, ebx; call 0xCCE40
            if (pending) flush();
            const uint32_t ebp = ctx.ebp;
            ctx.eax = eax;
            ctx.ecx = node;
            ctx.edx = (edx & ~0xFFu) | uint32_t(flags >> 5);
            ctx.ebp = outp;
            ctx.esp = esp0 - 24;
            X86_PUSH32(0xCD195u);
            sub_000CCE40(ctx, base);
            ctx.ebp = ebp;
        }
        const bool dbl = (ctx.fcw & 0x300) != 0;
        Vec43(base, c, node + 0x68, dbl);  // 0x117E0
        const int32_t count = int32_t(X86_MEM32(cam + 0x3D4));
        uint32_t out = 0;
        if (count > 0) {
            const double zero = F(0x3B21D8);
            const double cx = F(c), cy = F(c + 4), cz = F(c + 8);
            uint32_t q = cam + 0x220, bit = 1;
            for (int32_t k = count; k; k--, q += 0x1C, bit += bit) {
                if (!(mask & bit)) continue;
                const double nx = F(q - 8), ny = F(q - 4), nz = F(q);
                double r7 = R(dbl, cy * ny);
                double r6 = R(dbl, cz * nz);
                r7 = R(dbl, r7 + r6);
                r6 = R(dbl, cx * nx);
                r7 = R(dbl, r7 + r6);
                r6 = R(dbl, F(q + 8) * ny);
                double r5 = R(dbl, F(q + 4) * nx);
                r6 = R(dbl, r6 + r5);
                r5 = R(dbl, F(q + 12) * nz);
                r6 = R(dbl, r6 + r5);
                r7 = R(dbl, r7 - r6);
                if (__builtin_isgreater(r7, zero)) out |= bit;
                s5 = r5;
                s6 = r6;
                s7 = r7;
                zp = zero;
                pending = true;
            }
            ecx = q;
            edi = out;
        } else {
            ecx = cam;
            edi = 0;
        }
        eax = X86_MEM32(outp) | edi;
        all &= edi;
        X86_MEM32(outp) = eax;
        edx = all;
    }
    if (pending) flush();
    return X86Regs{(all & ~0xFFu) | uint32_t(all == 0), ecx, all, esp0 + 12};
}
#undef F

// the shadow check: the temporaries, the mask's word and the context kept, the native run, its results kept and the
// three put back, then the original from the same registers; the registers handed back, the context (the four aside),
// the temporaries and the mask's word compared. When the node's world matrix is stale, both call 0xCCE40, which updates
// the node and the parents above it: their matrices and flags (+0x68 to +0xF0) are kept and put back too, and compared.
// A chain of more than 64 nodes runs the original alone (counted)
std::atomic<uint64_t> g_box_calls{0}, g_box_diffs{0}, g_box_stale{0}, g_box_other{0}, g_box_long{0};
[[gnu::noinline]] X86Regs BoxShadow(X86Context& ctx, uint8_t* base, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx,
                                    uint32_t a_esp) {
    std::vector<uint32_t> chain;  // locals, not thread_local: kShadowNoTls
    std::vector<uint8_t> w0, wn;
    constexpr uint32_t kW = 0x68, kWn = 0x88;
    const bool stale = !(X86_MEM8(a_ecx + 0xEC) & 0x20u);
    if (stale) {
        for (uint32_t p = a_ecx; p && chain.size() <= 64; p = X86_MEM32(p + 0x100)) chain.push_back(p);
        if (chain.size() > 64) {
            g_box_long.fetch_add(1, std::memory_order_relaxed);
            return __body__sub_000CD040(ctx, base, a_eax, a_ecx, a_edx, a_esp);
        }
        g_box_stale.fetch_add(1, std::memory_order_relaxed);
    }
    w0.resize(chain.size() * kWn);
    wn.resize(chain.size() * kWn);
    for (size_t i = 0; i < chain.size(); i++) std::memcpy(&w0[i * kWn], base + chain[i] + kW, kWn);
    const uint32_t outp = X86_MEM32(a_esp + 8);
    uint8_t t0[100], tn[100];
    std::memcpy(t0, base + kBoxCorners, 100);  // the corners and the flag word
    const uint32_t m0 = X86_MEM32(outp);
    uint8_t c0[kCtxBytes], cn[kCtxBytes], c1[kCtxBytes];
    std::memcpy(c0, &ctx, kCtxBytes);
    const X86Regs n = BoxPlanes(ctx, base, a_ecx, a_esp);
    std::memcpy(tn, base + kBoxCorners, 100);
    const uint32_t mn = X86_MEM32(outp);
    std::memcpy(cn, &ctx, kCtxBytes);
    for (size_t i = 0; i < chain.size(); i++) std::memcpy(&wn[i * kWn], base + chain[i] + kW, kWn);
    for (size_t i = chain.size(); i-- > 0;) std::memcpy(base + chain[i] + kW, &w0[i * kWn], kWn);
    std::memcpy(base + kBoxCorners, t0, 100);
    X86_MEM32(outp) = m0;
    std::memcpy(&ctx, c0, kCtxBytes);
    const X86Regs r = __body__sub_000CD040(ctx, base, a_eax, a_ecx, a_edx, a_esp);
    std::memcpy(c1, &ctx, kCtxBytes);
    X86Context& kn = *reinterpret_cast<X86Context*>(cn);
    X86Context& k1 = *reinterpret_cast<X86Context*>(c1);
    const X86Context& k0 = *reinterpret_cast<const X86Context*>(c0);
    for (X86Context* k : {&kn, &k1}) {  // the four are handed back, not kept (and poisoned at the PC body's entry)
        k->eax = k0.eax;
        k->ecx = k0.ecx;
        k->edx = k0.edx;
        k->esp = k0.esp;
    }
    g_box_calls.fetch_add(1, std::memory_order_relaxed);
    // the context as Shadow compares it: everything before the x87 registers (the status word's condition bits among
    // it), the two slots from the top a caller can hold (as for 0x117E0, which 0xCD040 calls: it uses the other six),
    // then mm / xmm. The slots below are dead once it returns; under this check the original's call of 0x117E0 runs the
    // recompiled one, which leaves its own values there
    bool ctx_same = std::memcmp(cn, c1, offsetof(X86Context, st)) == 0 &&
                    std::memcmp(&kn.mm, &k1.mm, kCtxBytes - offsetof(X86Context, mm)) == 0;
    for (uint32_t k = 0; ctx_same && k < 2; k++)
        ctx_same = std::memcmp(&kn.st[(k0.top + k) & 7], &k1.st[(k0.top + k) & 7], sizeof(double)) == 0;
    const char* what = nullptr;
    if (r.eax != n.eax || r.ecx != n.ecx || r.edx != n.edx || r.esp != n.esp) what = "the registers handed back";
    else if (!ctx_same) what = "the context";
    else if (std::memcmp(tn, base + kBoxCorners, 100) != 0) what = "the corners";
    else if (X86_MEM32(outp) != mn) what = "the mask";
    for (size_t i = 0; !what && i < chain.size(); i++)
        if (std::memcmp(&wn[i * kWn], base + chain[i] + kW, kWn) != 0) what = "a world matrix";
    if (what) {
        g_box_diffs.fetch_add(1, std::memory_order_relaxed);
        size_t at = 0;
        while (at < kCtxBytes && cn[at] == c1[at]) at++;
        uint64_t vn = 0, v1 = 0;
        if (at < kCtxBytes) {
            at &= ~size_t(7);
            std::memcpy(&vn, cn + at, std::min<size_t>(8, kCtxBytes - at));
            std::memcpy(&v1, c1 + at, std::min<size_t>(8, kCtxBytes - at));
        }
        LOG_FIRST(20, "native: CD040 differs from the original in %s (node %08X; eax %08X/%08X ecx %08X/%08X edx "
                  "%08X/%08X esp %08X/%08X mask %08X/%08X fsw %04X/%04X; context offset %zu (st at %zu, top %u): "
                  "%016llX/%016llX)", what, a_ecx, n.eax, r.eax, n.ecx, r.ecx, n.edx, r.edx, n.esp, r.esp, mn,
                  X86_MEM32(outp), kn.fsw, k1.fsw, at, offsetof(X86Context, st), unsigned(k0.top),
                  (unsigned long long)vn, (unsigned long long)v1);
    }
    return r;
}

// off (an A/B's B half, natives off), a call the native does not take, the shadow check, or the native
[[gnu::noinline]] X86Regs BoxSlow(X86Context& ctx, uint8_t* base, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx,
                                  uint32_t a_esp) {
    if (!game::g_native_box.load(std::memory_order_relaxed))
        return __body__sub_000CD040(ctx, base, a_eax, a_ecx, a_edx, a_esp);
    if (!BoxCan(base, a_ecx, a_esp)) {
        g_box_other.fetch_add(1, std::memory_order_relaxed);
        return __body__sub_000CD040(ctx, base, a_eax, a_ecx, a_edx, a_esp);
    }
    if (game::g_native_shadow.load(std::memory_order_relaxed))
        return BoxShadow(ctx, base, a_eax, a_ecx, a_edx, a_esp);
    return BoxPlanes(ctx, base, a_ecx, a_esp);
}

// the same, with a switch of its own for the in-run A/B (g_native_copy, g_native_m2)
template <void (*N)(X86Context&, uint8_t*), std::atomic<bool>* On>
[[gnu::noinline]] void RunCopySlow(X86Context& ctx, uint8_t* base, Impl orig, int idx, int live, uint32_t bytes) {
    if (!On->load(std::memory_order_relaxed)) return orig(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return Shadow(ctx, base, N, orig, idx, live, bytes);
    N(ctx, base);
}

// the native in place when its group's flag is set (no other test on the way), else the dispatch above
template <void (*N)(X86Context&, uint8_t*)>
[[gnu::always_inline]] inline void Run(X86Context& ctx, uint8_t* base, Impl orig, int idx, int live, uint32_t bytes) {
    if (__builtin_expect(game::g_native_fast.load(std::memory_order_relaxed), 1)) return N(ctx, base);
    RunSlow<N>(ctx, base, orig, idx, live, bytes);
}

template <void (*N)(X86Context&, uint8_t*), std::atomic<bool>* On = &game::g_native_copy,
          std::atomic<bool>* Fast = &game::g_native_fast_copy>
[[gnu::always_inline]] inline void RunCopy(X86Context& ctx, uint8_t* base, Impl orig, int idx, int live, uint32_t bytes) {
    if (__builtin_expect(Fast->load(std::memory_order_relaxed), 1)) return N(ctx, base);
    RunCopySlow<N, On>(ctx, base, orig, idx, live, bytes);
}

// 0x2C7140 (2026-11-29): the C runtime's __RTDynamicCast(inptr, VfDelta, SrcType, TargetType, isReference), cdecl,
// 1,030 call sites, 1.7 % of the title's thread with what it calls (0.1.27's profile, prof_169). It finds the complete
// object from the vftable's locator (0x2C6DA8: inptr - offset, less a vtordisp when cdOffset is set), searches the
// class's base array for the target (0x2C6DBE single, 0x2C6E50 multiple, 0x2C6FA4 virtual inheritance) and adds the
// found base's offset (0x2C6E31: its mdisp, plus a vbtable entry read through the object when pdisp >= 0). With
// cdOffset 0 and no virtual inheritance in the class (attribute bit 2) nothing of that reads the object past its vftable
// pointer: the result is inptr plus a constant, or NULL, for each (vftable, VfDelta, SrcType, TargetType), from the
// read-only RTTI data alone. Kept here from the original's own result on the first call (a miss runs the original); a
// hit returns it as the original leaves it: eax, ecx 0x2C715A (the SEH epilog's return address: pop ecx ... push ecx,
// ret), edx as its last helper left it (0x2C6E31: pdisp), esp past the return address. Its SEH frame and the helpers'
// slots lie below that esp (the dead stack: not written). A NULL inptr returns NULL here as the original's own path
// for it does: its SEH prolog (0x2C89C8) and epilog touch neither edx nor, before the epilog's pop, ecx, so eax 0, ecx
// 0x2C715A, edx unchanged. A type with a vtordisp or virtual bases and a failed cast with isReference set (it throws)
// always run the original. Entries are a sequence lock each, so a second guest thread reading one while another fills
// it misses instead. Two slots a key (the hashed one and the next): S1 (2026-11-29) kept 384 results in a 1,024-slot
// table and still ran the original on 15.5 % of 2.29 million calls
struct CastEntry {
    std::atomic<uint32_t> seq{0};  // odd while written; 0 empty
    uint32_t vft = 0, vfd = 0, src = 0, tgt = 0;
    uint32_t off = 0, ecx = 0, edx = 0, ok = 0;
};
constexpr uint32_t kCastSlots = 4096;
CastEntry g_cast[kCastSlots];
std::atomic<uint64_t> g_cast_misses{0}, g_cast_fills{0}, g_cast_skips{0};

// the entry kept for the key, or null; filled out with its values when found
struct CastHit {
    uint32_t ok, off, ecx, edx;
};
inline bool CastFind(const CastEntry& e, uint32_t vft, uint32_t vfd, uint32_t src, uint32_t tgt, CastHit& h) {
    const uint32_t s = e.seq.load(std::memory_order_acquire);
    if (!s || (s & 1) || e.vft != vft || e.vfd != vfd || e.src != src || e.tgt != tgt) return false;
    h = {e.ok, e.off, e.ecx, e.edx};
    std::atomic_thread_fence(std::memory_order_acquire);
    return e.seq.load(std::memory_order_relaxed) == s;
}

inline uint32_t CastSlot(uint32_t vft, uint32_t vfd, uint32_t src, uint32_t tgt) {
    uint32_t h = vft * 0x9E3779B1u ^ src * 0x85EBCA77u ^ tgt * 0xC2B2AE3Du ^ vfd;
    return (h ^ (h >> 15)) & (kCastSlots - 1);
}

// the original, then its result kept when the type allows it
[[gnu::noinline]] void CastMiss(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp;
    const uint32_t inptr = X86_MEM32(sp + 4), vfd = X86_MEM32(sp + 8), src = X86_MEM32(sp + 12),
                   tgt = X86_MEM32(sp + 16);
    const uint32_t vft = inptr ? X86_MEM32(inptr) : 0;
    __imp__sub_002C7140(ctx, base);  // a failed reference cast throws from here
    g_cast_misses.fetch_add(1, std::memory_order_relaxed);
    if (!inptr) return;
    const uint32_t col = X86_MEM32(vft - 4);
    const uint32_t cd = X86_MEM32(col + 8), attr = X86_MEM32(X86_MEM32(col + 0x10) + 4);
    if (cd || (attr & 2)) {
        if (g_cast_skips.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGI("native: cast from vftable %08X not kept (cdOffset %X, class attributes %X)", vft, cd, attr);
        return;
    }
    // the hashed slot, or the next when the hashed one holds another key and the next is free or not newer
    const uint32_t i = CastSlot(vft, vfd, src, tgt), j = (i + 1) & (kCastSlots - 1);
    const CastEntry& a = g_cast[i];
    const bool a_other = a.seq.load(std::memory_order_relaxed) &&
                         (a.vft != vft || a.vfd != vfd || a.src != src || a.tgt != tgt);
    CastEntry& e = g_cast[a_other && !g_cast[j].seq.load(std::memory_order_relaxed) ? j : i];
    uint32_t s = e.seq.load(std::memory_order_relaxed);
    if ((s & 1) || !e.seq.compare_exchange_strong(s, s + 1, std::memory_order_acquire)) return;  // being written
    std::atomic_thread_fence(std::memory_order_release);
    e.vft = vft;
    e.vfd = vfd;
    e.src = src;
    e.tgt = tgt;
    e.ok = ctx.eax != 0;
    e.off = ctx.eax - inptr;
    e.ecx = ctx.ecx;
    e.edx = ctx.edx;
    e.seq.store(s + 2, std::memory_order_release);
    g_cast_fills.fetch_add(1, std::memory_order_relaxed);
}

NATIVE_BODY void N2C7140(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, inptr = X86_MEM32(sp + 4);
    if (!inptr) {  // the original's NULL path
        ctx.eax = 0;
        ctx.ecx = 0x2C715Au;
        ctx.esp = sp + 4;
        return;
    }
    const uint32_t vfd = X86_MEM32(sp + 8), src = X86_MEM32(sp + 12), tgt = X86_MEM32(sp + 16);
    const uint32_t vft = X86_MEM32(inptr);
    const uint32_t i = CastSlot(vft, vfd, src, tgt);
    CastHit h;
    if ((CastFind(g_cast[i], vft, vfd, src, tgt, h) ||
         CastFind(g_cast[(i + 1) & (kCastSlots - 1)], vft, vfd, src, tgt, h)) &&
        (h.ok || !X86_MEM32(sp + 20))) {
        ctx.eax = h.ok ? inptr + h.off : 0;
        ctx.ecx = h.ecx;
        ctx.edx = h.edx;
        ctx.esp = sp + 4;
        return;
    }
    CastMiss(ctx, base);
}

// off, the shadow check (the dead stack not compared), or the native
[[gnu::noinline]] void CastSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_cast.load(std::memory_order_relaxed)) return __imp__sub_002C7140(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed))
        return Shadow(ctx, base, N2C7140, __imp__sub_002C7140, 19, 8, 0, false);
    N2C7140(ctx, base);
}

// 0x1F6210 (2026-11-30): MSVC's std::map<int, V>::find(iterator* out, const int* key), thiscall (ecx the map), ret 8.
// The header at this+4, the root at header+4; a node: left +0, right +8, key +0xC (signed), the nil byte +0x15. A
// lower-bound walk, then end() (the header) unless the candidate's key equals the key. The registers as the original
// leaves them: eax out; found, ecx the map and edx the node; not found, ecx the header and edx the walk's candidate.
// The original's stores below the esp it returns with (its pushes, the key argument's slot) are dead: not made.
// 0x10CCE0 looks the same key up in the same map five times in each pass of its loop (returning to 0x10CD29, 0x10CD6E,
// 0x10CDC8, 0x10CDF4, 0x10CE22). Between the first and the fifth only 0x121FA0 can run, a contains test on another set
// through 0x1AF1D0, itself a find: both read only, and write nothing but their own stack frames. So the first lookup's
// walk is kept, and the next four take it when the thread, the map and the key are the same; every other call walks.
// The natives off (an A/B's B half) drop what is kept, so a kept walk is always the same pass's first
struct FindMemo {
    const X86Context* ctx;
    uint32_t self, key, head, cand;
    bool found, valid;
};
FindMemo g_find_memo{};
uint64_t g_find_kept = 0;  // lookups that took the kept walk (counted without atomics: approximate)

NATIVE_BODY void N1F6210(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, self = ctx.ecx, ret = X86_MEM32(sp), out = X86_MEM32(sp + 4), keyp = X86_MEM32(sp + 8);
    FindMemo& m = g_find_memo;
    uint32_t head, cand;
    bool found;
    if ((ret == 0x10CD6Eu || ret == 0x10CDC8u || ret == 0x10CDF4u || ret == 0x10CE22u) && m.valid && m.ctx == &ctx &&
        m.self == self && m.key == X86_MEM32(keyp)) {
        head = m.head;
        cand = m.cand;
        found = m.found;
        g_find_kept++;
    } else {
        head = X86_MEM32(self + 4);
        uint32_t node = X86_MEM32(head + 4);
        cand = head;
        found = false;
        if (!X86_MEM8(node + 0x15)) {
            const int32_t key = int32_t(X86_MEM32(keyp));
            do {
                if (int32_t(X86_MEM32(node + 0xC)) < key) {
                    node = X86_MEM32(node + 8);
                } else {
                    cand = node;
                    node = X86_MEM32(node);
                }
            } while (!X86_MEM8(node + 0x15));
            found = cand != head && !(key < int32_t(X86_MEM32(cand + 0xC)));
        }
        if (ret == 0x10CD29u) m = FindMemo{&ctx, self, X86_MEM32(keyp), head, cand, found, true};
    }
    X86_MEM32(out) = found ? cand : head;
    ctx.eax = out;
    ctx.ecx = found ? self : head;
    ctx.edx = cand;
    ctx.esp = sp + 12;
}

// the shadow check: both from the same state, the registers and the iterator written compared (not the dead stack)
std::atomic<uint64_t> g_find_calls{0}, g_find_diffs{0};
[[gnu::noinline]] void FindShadow(X86Context& ctx, uint8_t* base) {
    const uint32_t sp = ctx.esp, out = X86_MEM32(sp + 4), out0 = X86_MEM32(out);
    uint8_t c0[kCtxBytes], cn[kCtxBytes];
    std::memcpy(c0, &ctx, kCtxBytes);
    N1F6210(ctx, base);
    std::memcpy(cn, &ctx, kCtxBytes);
    const uint32_t outn = X86_MEM32(out);
    std::memcpy(&ctx, c0, kCtxBytes);
    X86_MEM32(out) = out0;
    __imp__sub_001F6210(ctx, base);
    g_find_calls.fetch_add(1, std::memory_order_relaxed);
    const X86Context& n = *reinterpret_cast<const X86Context*>(cn);
    const char* what = nullptr;
    if (std::memcmp(cn, &ctx, kCtxBytes) != 0) what = "registers, flags or other state";
    else if (outn != X86_MEM32(out)) what = "the iterator";
    if (what) {
        g_find_diffs.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: 1F6210 differs from the original in %s (return to %08X, eax %08X/%08X ecx %08X/%08X edx "
                  "%08X/%08X, iterator %08X/%08X)", what, X86_MEM32(sp), n.eax, ctx.eax, n.ecx, ctx.ecx, n.edx, ctx.edx,
                  outn, X86_MEM32(out));
    }
}

// off (what is kept dropped), the shadow check, or the native
[[gnu::noinline]] void FindSlow(X86Context& ctx, uint8_t* base) {
    if (!game::g_native_find.load(std::memory_order_relaxed)) {
        g_find_memo.valid = false;
        return __imp__sub_001F6210(ctx, base);
    }
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return FindShadow(ctx, base);
    N1F6210(ctx, base);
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
    const bool copy_off = s.ab_seconds && s.ab_target == "copy" && app::AbB();
    g_native_copy.store(Opt().test_native && !b_off && !copy_off, std::memory_order_relaxed);
    const bool m2_off = s.ab_seconds && s.ab_target == "m2" && app::AbB();
    g_native_m2.store(Opt().test_native && !b_off && !m2_off, std::memory_order_relaxed);
    const bool crt_off = s.ab_seconds && s.ab_target == "crt" && app::AbB();
    g_native_crt.store(Opt().test_native && !b_off && !crt_off, std::memory_order_relaxed);
    const bool rt_off = s.ab_seconds && s.ab_target == "rt" && app::AbB();
    g_native_rt.store(Opt().test_native && !b_off && !rt_off, std::memory_order_relaxed);
    const bool sort_off = s.ab_seconds && s.ab_target == "sort" && app::AbB();
    g_native_sort.store(Opt().test_native && !b_off && !sort_off, std::memory_order_relaxed);
    const bool part_off = s.ab_seconds && s.ab_target == "part" && app::AbB();
    g_native_part.store(Opt().test_native && !b_off && !part_off, std::memory_order_relaxed);
    const bool ftol_off = s.ab_seconds && s.ab_target == "ftol" && app::AbB();
    g_native_ftol.store(Opt().test_native && !b_off && !ftol_off, std::memory_order_relaxed);
    const bool curve_off = s.ab_seconds && s.ab_target == "curve" && app::AbB();
    g_native_curve.store(Opt().test_native && !b_off && !curve_off, std::memory_order_relaxed);
    const bool pupd_off = s.ab_seconds && s.ab_target == "pupd" && app::AbB();
    g_native_pupd.store(Opt().test_native && !b_off && !pupd_off, std::memory_order_relaxed);
    const bool ray_off = s.ab_seconds && s.ab_target == "ray" && app::AbB();
    g_native_ray.store(Opt().test_native && !b_off && !ray_off, std::memory_order_relaxed);
    const bool pset_off = s.ab_seconds && s.ab_target == "pset" && app::AbB();
    g_native_pset.store(Opt().test_native && !b_off && !pset_off, std::memory_order_relaxed);
    const bool world_off = s.ab_seconds && s.ab_target == "world" && app::AbB();
    g_native_world.store(Opt().test_native && !b_off && !world_off, std::memory_order_relaxed);
    const bool cast_off = s.ab_seconds && s.ab_target == "cast" && app::AbB();
    g_native_cast.store(Opt().test_native && !b_off && !cast_off, std::memory_order_relaxed);
    const bool find_off = s.ab_seconds && s.ab_target == "find" && app::AbB();
    g_native_find.store(Opt().test_native && !b_off && !find_off, std::memory_order_relaxed);
    const bool tree_off = s.ab_seconds && s.ab_target == "tree" && app::AbB();
    g_native_tree.store(Opt().test_native && !b_off && !tree_off, std::memory_order_relaxed);
    const bool box_off = s.ab_seconds && s.ab_target == "box" && app::AbB();
    g_native_box.store(Opt().test_native && !b_off && !box_off, std::memory_order_relaxed);
    g_native_bfull.store(!(s.ab_seconds && s.ab_target == "bounds" && app::AbB()), std::memory_order_relaxed);
    g_native_skin2.store(s.ab_seconds && s.ab_target == "skin2" && app::AbB(), std::memory_order_relaxed);
    g_native_skinv.store(!(s.ab_seconds && s.ab_target == "skinv" && app::AbB()), std::memory_order_relaxed);
    g_native_skinv2.store(!(s.ab_seconds && s.ab_target == "skinv2" && app::AbB()), std::memory_order_relaxed);
    g_native_h16.store(!(s.ab_seconds && s.ab_target == "h16" && app::AbB()), std::memory_order_relaxed);
    g_native_hcvt.store(!(s.ab_seconds && s.ab_target == "hcvt" && app::AbB()), std::memory_order_relaxed);
    g_native_natb.store(!(s.ab_seconds && s.ab_target == "natb" && app::AbB()), std::memory_order_relaxed);
    const bool shadow = Opt().test_shadow;
    g_native_shadow.store(shadow, std::memory_order_relaxed);
    // the natives in place unless the earlier dispatch has something to decide (natives off, the shadow check, an A/B
    // half), or ab_target "inline" asks for the out-of-line call in B halves
    const bool in_place = !shadow && !(s.ab_seconds && s.ab_target == "inline" && app::AbB());
    const bool fast = in_place && g_native.load(std::memory_order_relaxed);
    g_native_fast.store(fast, std::memory_order_relaxed);
    g_native_fast_h16.store(fast && g_native_h16.load(std::memory_order_relaxed) &&
                                g_native_hcvt.load(std::memory_order_relaxed),
                            std::memory_order_relaxed);
    g_native_fast_copy.store(in_place && g_native_copy.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_m2.store(in_place && g_native_m2.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_crt.store(in_place && g_native_crt.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_rt.store(in_place && g_native_rt.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_sort.store(in_place && g_native_sort.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_part.store(in_place && g_native_part.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_ftol.store(in_place && g_native_ftol.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_curve.store(in_place && g_native_curve.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_pupd.store(in_place && g_native_pupd.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_ray.store(in_place && g_native_ray.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_pset.store(in_place && g_native_pset.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_world.store(in_place && g_native_world.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_cast.store(in_place && g_native_cast.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_find.store(in_place && g_native_find.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_tree.store(in_place && g_native_tree.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_native_fast_box.store(in_place && g_native_box.load(std::memory_order_relaxed), std::memory_order_relaxed);
    // the game's own functions that the config's [xbe] inline places in their callers: ab_target "ginline" sends B
    // halves through their out-of-line copies (cpu/x86_ops.h, X86_WEAK_FUNC_INL)
    x86_inline_on = !(s.ab_seconds && s.ab_target == "ginline" && app::AbB());
    // indirect calls testing x86_icall's cache in place (cpu/x86_ops.h, X86_ICALL): ab_target "icall" in B halves
    x86_icall_fast = !(s.ab_seconds && s.ab_target == "icall" && app::AbB());
    x86_ipred_on = !(s.ab_seconds && s.ab_target == "ipred" && app::AbB());
    g_pfobj_on = !(s.ab_seconds && s.ab_target == "pfobj" && app::AbB());
    g_pfobj_deep = !(s.ab_seconds && s.ab_target == "pfobj2" && app::AbB());
    g_lastuse_on = !(s.ab_seconds && s.ab_target == "lastuse" && app::AbB());
    g_pfcast_on = !(s.ab_seconds && s.ab_target == "pfcast" && app::AbB());
    g_pfvis_on = !(s.ab_seconds && s.ab_target == "pfvis" && app::AbB());
    g_pfnode_on = !(s.ab_seconds && s.ab_target == "pfnode" && app::AbB());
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
    LOGI("native: shadow 1A38F0 (the insertion sort): %llu calls compared, %llu differ",
         (unsigned long long)g_sort_calls.load(), (unsigned long long)g_sort_diffs.load());
    LOGI("native: shadow F42D0 (the curve sample): %llu calls compared, %llu differ",
         (unsigned long long)g_curve_calls.load(), (unsigned long long)g_curve_diffs.load());
    LOGI("native: shadow 281380 (the particle step): %llu calls compared, %llu differ",
         (unsigned long long)g_pupd_calls.load(), (unsigned long long)g_pupd_diffs.load());
    LOGI("native: shadow 220230 (the ray against a sphere): %llu calls compared, %llu differ",
         (unsigned long long)g_ray_calls.load(), (unsigned long long)g_ray_diffs.load());
    LOGI("native: shadow 281C90 (the particle set-up): %llu calls compared (%llu with part B), %llu differ",
         (unsigned long long)g_pset_calls.load(), (unsigned long long)g_pset_bcalls.load(),
         (unsigned long long)g_pset_diffs.load());
    LOGI("native: shadow CCE40 (the world and inverse matrices): %llu calls compared, %llu differ",
         (unsigned long long)g_world_calls.load(), (unsigned long long)g_world_diffs.load());
    LOGI("native: casts (2C7140): %llu ran the original, %llu results kept, %llu of types not kept",
         (unsigned long long)g_cast_misses.load(), (unsigned long long)g_cast_fills.load(),
         (unsigned long long)g_cast_skips.load());
    LOGI("native: shadow E3390's register entry: %llu calls compared, %llu differ",
         (unsigned long long)g_regh_calls.load(), (unsigned long long)g_regh_diffs.load());
    LOGI("native: shadow 1F6210 (std::map find): %llu calls compared, %llu differ; %llu lookups took a kept walk",
         (unsigned long long)g_find_calls.load(), (unsigned long long)g_find_diffs.load(),
         (unsigned long long)g_find_kept);
    LOGI("native: shadow CC280 (the subtree mark): %llu calls compared, %llu differ; %llu nodes (%llu with a child), "
         "deepest %u, most nodes in a call %u", (unsigned long long)g_tree_calls.load(),
         (unsigned long long)g_tree_diffs.load(), (unsigned long long)g_tree_nodes.load(),
         (unsigned long long)g_tree_inner.load(), unsigned(g_tree_maxdepth.load()), unsigned(g_tree_maxnodes.load()));
    LOGI("native: shadow CD040 (a box against the planes): %llu calls compared (%llu with a stale world matrix), "
         "%llu differ; %llu with a long chain of parents and %llu others ran the original alone",
         (unsigned long long)g_box_calls.load(), (unsigned long long)g_box_stale.load(),
         (unsigned long long)g_box_diffs.load(), (unsigned long long)g_box_long.load(),
         (unsigned long long)g_box_other.load());
}
}  // namespace game

// The routines below inline into the generated code that calls them (link-time optimisation: the prevailing definition
// is this one, and always_inline makes the inliner take it at every call site, a few hundred each). The native's work
// is the same; the call, the dispatch's tests and the caller's stores and reloads of the guest registers around it go.
#define NATIVE_ROUTINE(name) extern "C" [[gnu::always_inline]] void name(X86Context& __restrict ctx, uint8_t* base)
NATIVE_ROUTINE(sub_00011630);
NATIVE_ROUTINE(sub_00011770);
NATIVE_ROUTINE(sub_000117E0);
NATIVE_ROUTINE(sub_00011860);
NATIVE_ROUTINE(sub_00011891);
NATIVE_ROUTINE(sub_000118C0);
NATIVE_ROUTINE(sub_000E3390);
NATIVE_ROUTINE(sub_000E3300);
NATIVE_ROUTINE(sub_00011990);
NATIVE_ROUTINE(sub_00011A80);
NATIVE_ROUTINE(sub_00012190);
NATIVE_ROUTINE(sub_00011680);
NATIVE_ROUTINE(sub_00233680);
NATIVE_ROUTINE(sub_002C85AB);
NATIVE_ROUTINE(sub_002C69C5);
NATIVE_ROUTINE(sub_002C7140);
NATIVE_ROUTINE(sub_001F6210);
NATIVE_ROUTINE(sub_001E8B30);
NATIVE_ROUTINE(sub_00280DE0);
NATIVE_ROUTINE(sub_0001A820);
NATIVE_ROUTINE(sub_0001A880);
NATIVE_ROUTINE(sub_000F42D0);

// (2026-11-30, series a37) a busy native's register entry ([xbe] reg_calls: what direct calls from the recompiled code
// use). In place: its RegCtx instantiation on the four it was handed, nothing through the context but what the native
// itself touches there. Otherwise (the group's in-place flag clear: natives off, the shadow check, an A/B half; or
// ab_target "natb"'s B halves) the context entry, out of line. Under the shadow check the RegCtx instantiation itself
// is compared with the original (RegViaCtx: it run on the context's four)
template <void (*NR)(RegCtx&, uint8_t*)>
void RegViaCtx(X86Context& ctx, uint8_t* base) {
    RegCtx r(ctx, ctx.eax, ctx.ecx, ctx.edx, ctx.esp);
    NR(r, base);
    ctx.eax = r.eax;
    ctx.ecx = r.ecx;
    ctx.edx = r.edx;
    ctx.esp = r.esp;
}
template <void (*NR)(RegCtx&, uint8_t*), std::atomic<bool>* On>
[[gnu::noinline]] X86Regs RegRunSlow(X86Context& ctx, uint8_t* base, Impl entry, Impl orig, int idx, int live,
                                     uint32_t bytes, uint32_t a, uint32_t c, uint32_t d, uint32_t s) {
    ctx.eax = a;
    ctx.ecx = c;
    ctx.edx = d;
    ctx.esp = s;
    if (On->load(std::memory_order_relaxed) && game::g_native_shadow.load(std::memory_order_relaxed))
        Shadow(ctx, base, RegViaCtx<NR>, orig, idx, live, bytes);
    else
        entry(ctx, base);
    return X86Regs{ctx.eax, ctx.ecx, ctx.edx, ctx.esp};
}
template <void (*NR)(RegCtx&, uint8_t*), std::atomic<bool>* Fast, std::atomic<bool>* On>
[[gnu::always_inline]] inline X86Regs RegRun(X86Context& ctx, uint8_t* base, Impl entry, Impl orig, int idx, int live,
                                             uint32_t bytes, uint32_t a, uint32_t c, uint32_t d, uint32_t s) {
    if (__builtin_expect(Fast->load(std::memory_order_relaxed) && game::g_native_natb.load(std::memory_order_relaxed),
                         1)) {
        RegCtx r(ctx, a, c, d, s);
        NR(r, base);
        return X86Regs{r.eax, r.ecx, r.edx, r.esp};
    }
    return RegRunSlow<NR, On>(ctx, base, entry, orig, idx, live, bytes, a, c, d, s);
}
#define NATIVE_REG(addr, N, Fast, On, idx, live, bytes)                                                          \
    extern "C" [[gnu::always_inline]] X86_BODY_SIG(__reg__sub_##addr) {                                         \
        return RegRun<N<RegCtx>, Fast, On>(ctx, base, sub_##addr, __imp__sub_##addr, idx, live, bytes, a_eax, \
                                           a_ecx, a_edx, a_esp);                                               \
    }

// the live x87 slots a caller can have under each routine (8 minus its own deepest stack) and the object's bytes
X86_FUNC_OWNREG(sub_00011630) { Run<N11630<X86Context>>(ctx, base, __imp__sub_00011630, 0, 8, 36); }
X86_FUNC_OWNREG(sub_00011770) { Run<N11770<X86Context>>(ctx, base, __imp__sub_00011770, 1, 2, 12); }
X86_FUNC_OWNREG(sub_000117E0) { Run<N117E0<X86Context>>(ctx, base, __imp__sub_000117E0, 2, 2, 12); }
X86_FUNC_OWNREG(sub_00011860) { Run<N11860<X86Context>>(ctx, base, __imp__sub_00011860, 3, 5, 12); }
X86_FUNC_OWNREG(sub_00011891) { Run<N11891<X86Context>>(ctx, base, __imp__sub_00011891, 4, 5, 12); }
X86_FUNC_OWNREG(sub_000118C0) { Run<N118C0<X86Context>>(ctx, base, __imp__sub_000118C0, 5, 5, 12); }
NATIVE_REG(00011630, N11630, &game::g_native_fast, &game::g_native, 0, 8, 36)
NATIVE_REG(00011770, N11770, &game::g_native_fast, &game::g_native, 1, 2, 12)
NATIVE_REG(000117E0, N117E0, &game::g_native_fast, &game::g_native, 2, 2, 12)
NATIVE_REG(00011860, N11860, &game::g_native_fast, &game::g_native, 3, 5, 12)
NATIVE_REG(00011891, N11891, &game::g_native_fast, &game::g_native, 4, 5, 12)
NATIVE_REG(000118C0, N118C0, &game::g_native_fast, &game::g_native, 5, 5, 12)
// the 16-bit float conversions (2026-11-25, the next two down the console profile: 2.8 % and 1.4 % of the thread)
X86_FUNC_OWNREG(sub_000E3390) {
    if (__builtin_expect(game::g_native_fast_h16.load(std::memory_order_relaxed), 1)) return NE3390h(ctx, base);
    H16Slow(ctx, base);
}
// (2026-11-30, series a36) its register entry ([xbe] reg_calls: what direct calls from the recompiled code use). NE3390h's
// work with eax, ecx, edx and esp handed back in registers instead of through the context; the pushed float goes to
// the x87 slot as before (the caller reads it there). What NE3390h would not take (exponent 31), the natives' slow
// dispatch (natives off, the shadow check, an A/B half) and ab_target "natb"'s B halves go through the context entry.
// Under the shadow check the values it would have returned are compared with what the context entry leaves
// everything but the fast path, out of line: an inlined copy of it at each call site grew the NRO 455 KB (BP_natb)
[[gnu::noinline]] X86Regs RegH16Slow(X86Context& ctx, uint8_t* base, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx,
                                     uint32_t a_esp);
extern "C" [[gnu::always_inline]] X86_BODY_SIG(__reg__sub_000E3390) {
#if defined(__aarch64__)
    if (__builtin_expect(game::g_native_fast_h16.load(std::memory_order_relaxed) &&
                             game::g_native_natb.load(std::memory_order_relaxed),
                         1)) {
        const uint16_t h = X86_MEM16(a_ecx);
        if (__builtin_expect((h & 0x7C00u) != 0x7C00u, 1)) {
            __fp16 hv;
            std::memcpy(&hv, &h, 2);
            const float f = hv;
            uint32_t bits;
            std::memcpy(&bits, &f, 4);
            const bool zero = !(h & 0x7FFFu);
            const uint32_t t = (ctx.top + 7) & 7;
            ctx.st[t] = double(f);
            ctx.top = t;
            return X86Regs{zero ? 0xFFFFFFF1u : (bits & 0x7FFFFFFFu), bits, zero ? 0u : ((bits >> 13) & 0x3FFu),
                           a_esp + 4};
        }
    }
#endif
    return RegH16Slow(ctx, base, a_eax, a_ecx, a_edx, a_esp);
}
[[gnu::noinline]] X86Regs RegH16Slow(X86Context& ctx, uint8_t* base, uint32_t a_eax, uint32_t a_ecx, uint32_t a_edx,
                                     uint32_t a_esp) {
    ctx.eax = a_eax;
    ctx.ecx = a_ecx;
    ctx.edx = a_edx;
    ctx.esp = a_esp;
    if (__builtin_expect(game::g_native_shadow.load(std::memory_order_relaxed), 0)) {
        const uint16_t h = X86_MEM16(a_ecx);
        const uint32_t top0 = ctx.top;
        sub_000E3390(ctx, base);
        if ((h & 0x7C00u) != 0x7C00u) {
            const uint32_t bits = Half16ToFloatBits(h);
            float f;
            std::memcpy(&f, &bits, 4);
            const double fd = double(f);
            const bool zero = !(h & 0x7FFFu);
            const uint32_t t = (top0 + 7) & 7;
            const bool same = ctx.eax == (zero ? 0xFFFFFFF1u : (bits & 0x7FFFFFFFu)) && ctx.ecx == bits &&
                              ctx.edx == (zero ? 0u : ((bits >> 13) & 0x3FFu)) && ctx.esp == a_esp + 4 &&
                              ctx.top == t && std::memcmp(&ctx.st[t], &fd, 8) == 0;
            game::g_regh_calls.fetch_add(1, std::memory_order_relaxed);
            if (!same) game::g_regh_diffs.fetch_add(1, std::memory_order_relaxed);
        }
        return X86Regs{ctx.eax, ctx.ecx, ctx.edx, ctx.esp};
    }
    sub_000E3390(ctx, base);
    return X86Regs{ctx.eax, ctx.ecx, ctx.edx, ctx.esp};
}
X86_FUNC_OWNREG(sub_000E3300) { Run<NE3300<X86Context>>(ctx, base, __imp__sub_000E3300, 7, 8, 2); }
NATIVE_REG(000E3300, NE3300, &game::g_native_fast, &game::g_native, 7, 8, 2)
// the 4x3 matrix copy and the constructors (2026-11-27): no x87, the matrix's bytes
X86_FUNC_OWNREG(sub_00011990) { RunCopy<N11990<X86Context>>(ctx, base, __imp__sub_00011990, 8, 8, 48); }
X86_FUNC_OWNREG(sub_00011A80) { RunCopy<N11A80<X86Context>>(ctx, base, __imp__sub_00011A80, 9, 8, 36); }
X86_FUNC_OWNREG(sub_00012190) { RunCopy<N12190<X86Context>>(ctx, base, __imp__sub_00012190, 10, 8, 48); }
NATIVE_REG(00011990, N11990, &game::g_native_fast_copy, &game::g_native_copy, 8, 8, 48)
NATIVE_REG(00011A80, N11A80, &game::g_native_fast_copy, &game::g_native_copy, 9, 8, 36)
NATIVE_REG(00012190, N12190, &game::g_native_fast_copy, &game::g_native_copy, 10, 8, 48)
// the 3x3 product (six x87 slots of its own: two of the caller's live) and the sort comparison (one of its own)
X86_FUNC(sub_00011680) {
    RunCopy<N11680, &game::g_native_m2, &game::g_native_fast_m2>(ctx, base, __imp__sub_00011680, 11, 2, 36);
}
X86_FUNC(sub_00233680) {
    RunCopy<N233680, &game::g_native_m2, &game::g_native_fast_m2>(ctx, base, __imp__sub_00233680, 12, 7, 4);
}
// the C runtime's floor (2026-11-27): every x87 slot compared (it pushes one), no object (ecx is not a pointer here)
X86_FUNC(sub_002C85AB) { RunCopy<N2C85AB, &game::g_native_crt, &game::g_native_fast_crt>(ctx, base, __imp__sub_002C85AB, 13, 8, 0); }
// type_info::name and the once-only set-up (2026-11-27): their natives cover the kept-name and done-flag paths only;
// the other path runs the original here, once (it allocates and initialises: the shadow check must not run it twice)
X86_FUNC(sub_002C69C5) {
    if (!X86_MEM32(ctx.ecx + 4)) return __imp__sub_002C69C5(ctx, base);
    RunCopy<N2C69C5, &game::g_native_rt, &game::g_native_fast_rt>(ctx, base, __imp__sub_002C69C5, 14, 8, 8);
}
// __RTDynamicCast (2026-11-29): its results kept by type (N2C7140 above; a miss runs the original)
X86_FUNC(sub_002C7140) {
    if (__builtin_expect(game::g_native_fast_cast.load(std::memory_order_relaxed), 1)) return N2C7140(ctx, base);
    CastSlow(ctx, base);
}
// std::map<int, V>::find (2026-11-30): a walk, or 0x10CCE0's pass's first walk kept (N1F6210 above)
X86_FUNC(sub_001F6210) {
    if (__builtin_expect(game::g_native_fast_find.load(std::memory_order_relaxed), 1)) return N1F6210(ctx, base);
    FindSlow(ctx, base);
}
X86_FUNC(sub_001E8B30) {
    if (!X86_MEM8(ctx.ecx + 4)) return __imp__sub_001E8B30(ctx, base);
    RunCopy<N1E8B30, &game::g_native_rt, &game::g_native_fast_rt>(ctx, base, __imp__sub_001E8B30, 15, 8, 8);
}
// the particles' 16-bit vector add (2026-11-27): the object (6 bytes) and every x87 slot compared, not the dead stack
X86_FUNC(sub_00280DE0) {
    if (__builtin_expect(game::g_native_fast_part.load(std::memory_order_relaxed), 1)) return N280DE0(ctx, base);
    PartSlow(ctx, base);
}
// the insertion sort (2026-11-27): its own shadow check compares the whole array (SortShadow)
X86_FUNC(sub_001A38F0) {
    if (__builtin_expect(game::g_native_fast_sort.load(std::memory_order_relaxed), 1)) return N1A38F0(ctx, base);
    SortSlow(ctx, base);
}
// the float-to-int routines (2026-11-27): every x87 slot compared, no object, not the dead stack (FtolSlow)
X86_FUNC(sub_0001A820) {
    if (__builtin_expect(game::g_native_fast_ftol.load(std::memory_order_relaxed), 1)) return N1A820(ctx, base);
    FtolSlow<N1A820, __imp__sub_0001A820, 17>(ctx, base);
}
X86_FUNC(sub_0001A880) {
    if (__builtin_expect(game::g_native_fast_ftol.load(std::memory_order_relaxed), 1)) return N1A880(ctx, base);
    FtolSlow<N1A880, __imp__sub_0001A880, 18>(ctx, base);
}
// the curve sample (2026-11-27): its own shadow check compares out (CurveShadow)
X86_FUNC(sub_000F42D0) {
    if (__builtin_expect(game::g_native_fast_curve.load(std::memory_order_relaxed), 1)) return NF42D0(ctx, base);
    CurveSlow(ctx, base);
}
// the particle step (2026-11-28): out of line (a large body; its own recursion calls PartStep directly), its own
// shadow check (PupdShadow)
X86_FUNC(sub_00281380) {
    if (__builtin_expect(game::g_native_fast_pupd.load(std::memory_order_relaxed), 1)) return NF281380(ctx, base);
    PupdSlow(ctx, base);
}
// the ray against a sphere (2026-11-28): out of line, its own shadow check (RayShadow)
X86_FUNC(sub_00220230) {
    if (__builtin_expect(game::g_native_fast_ray.load(std::memory_order_relaxed), 1)) return N220230(ctx, base);
    RaySlow(ctx, base);
}
// the particle draw set-up (2026-11-28): out of line, its own shadow check (PsetShadow)
X86_FUNC(sub_00281C90) {
    if (__builtin_expect(game::g_native_fast_pset.load(std::memory_order_relaxed), 1)) return NF281C90(ctx, base);
    PsetSlow(ctx, base);
}
// 0x2D8330 (the vertex appended), the game's own: here only so that the shadow check of 0x281C90 can stop at the
// original's call of it (PsetHook); every call runs the original
X86_FUNC(sub_002D8330) {
    if (__builtin_expect(!g_pck.active, 1) || g_pck.seen || X86_MEM32(ctx.esp) != 0x281FACu)
        return __imp__sub_002D8330(ctx, base);
    PsetHook(ctx, base);
}
// a renderable's world and inverse matrices (2026-11-28): out of line (its recursion for the parent goes through this
// entry), its own shadow check (WorldShadow)
X86_FUNC(sub_000CCE40) {
    if (__builtin_expect(game::g_native_fast_world.load(std::memory_order_relaxed), 1)) return NCCE40(ctx, base);
    WorldSlow(ctx, base);
}
// 0x11890: push ecx, then 0x11891's body (the original goes on into sub_00011891, which is the native above).
// MPayne-nx (series a44): with its own register entry, in place at each direct call as the six above (shadow index 20)
X86_FUNC_OWNREG(sub_00011890) { Run<N11890<X86Context>>(ctx, base, __imp__sub_00011890, 20, 5, 12); }
NATIVE_REG(00011890, N11890, &game::g_native_fast, &game::g_native, 20, 5, 12)
// the subtree mark 0xCC280 (2026-12-02, series a48; TreeMark above): its register entry, in place at the direct calls of
// 0xCC760, 0xCC7B0 and 0xCC800 (and the original's own recursion, where the original runs); everything but the native
// (natives off, an A/B's B half, the shadow check) out of line. The context entry for anything else that calls it
extern "C" [[gnu::always_inline]] X86_BODY_SIG(__reg__sub_000CC280) {
    if (__builtin_expect(game::g_native_fast_tree.load(std::memory_order_relaxed), 1))
        return X86Regs{0, TreeMark(base, a_ecx), a_edx, a_esp + 4};
    return TreeSlow(ctx, base, a_eax, a_ecx, a_edx, a_esp);
}
X86_FUNC_OWNREG(sub_000CC280) {
    const X86Regs r = __reg__sub_000CC280(ctx, base, ctx.eax, ctx.ecx, ctx.edx, ctx.esp);
    ctx.eax = r.eax;
    ctx.ecx = r.ecx;
    ctx.edx = r.edx;
    ctx.esp = r.esp;
}
// a node's box against the camera's planes 0xCD040 (2026-12-02, series a50; BoxPlanes above): its register entry, in
// place at 0xCDAE0's direct call; everything but the native (natives off, an A/B's B half, a call it does not take, the
// shadow check) out of line. The context entry for anything else that calls it
extern "C" [[gnu::always_inline]] X86_BODY_SIG(__reg__sub_000CD040) {
    if (__builtin_expect(game::g_native_fast_box.load(std::memory_order_relaxed), 1) &&
        __builtin_expect(BoxCan(base, a_ecx, a_esp), 1))
        return BoxPlanes(ctx, base, a_ecx, a_esp);
    return BoxSlow(ctx, base, a_eax, a_ecx, a_edx, a_esp);
}
X86_FUNC_OWNREG(sub_000CD040) {
    const X86Regs r = __reg__sub_000CD040(ctx, base, ctx.eax, ctx.ecx, ctx.edx, ctx.esp);
    ctx.eax = r.eax;
    ctx.ecx = r.ecx;
    ctx.edx = r.edx;
    ctx.esp = r.esp;
}
