// MPayne-nx (2026-11-26): a native version of Max Payne's skinning loop, 0x2E8850 (its caller 0x2E9160 names the work
// "P_XboxMeshImplementation - skinning vb fill"): each vertex's position and normal blended over its bone influences
// into the vertex buffer the mesh locked. 7.9 % of the title's thread in the console's Docks B-2 profile: 3 % in the
// loop itself, the rest in the vector routines it calls for every influence (natives already, src/game/
// native_math.cpp). Here the loop and those routines are one function: the values stay in registers instead of going
// through the game's temporaries in memory and the guest stack for every call.
//
// Only the path every skinned mesh of Docks B-2 takes (counted on the PC, 2026-11-26: every call, two influences):
// the output flags (the fifth argument's dword) with the low nibble 1, bit 5 set and bits 6, 7, 11 and 12 clear,
// and a vertex count over 0; any other call runs the recompiled original. The lock and unlock calls around the loop
// (0xC3140, the mesh's virtual 0xB4 and 0xBC, 0xC31C0) are the game's own, made as the original makes them.
//
// What it leaves is what the original leaves: the vertex buffer, the three temporaries at 0x534A94, 0x534AA0 and
// 0x534AAC with the last vertex's values, their init bits at 0x534AB8, the registers, the x87 status word of the last
// zero test (0xCC5D0's fcomp), the routine's stack locals and the batch size it writes into its third argument's
// slot. Every x87 operation is rounded as the precision control says, in the original's order, without fused
// multiply-adds. Not left: the guest stack below the routine's frame (the called routines' return addresses and
// pushes, read by nothing) and the x87 slots the temporaries used (empty once it returns).
//
// test_native false (or an A/B's B half with ab_target "native", or "skin" for this one alone) runs the original;
// test_shadow true (a PC test aid) runs the original and then this loop from the same inputs into a scratch buffer,
// and compares (MP_SKIN_FULL=1: the whole routine both ways, below).
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/log.h"
#include "xdk/hle.h"

X86_EXTERN_FUNC(__imp__sub_002E8850);
X86_EXTERN_FUNC(sub_000C3140);
X86_EXTERN_FUNC(sub_000C31C0);

namespace game {
extern std::atomic<bool> g_native_skin, g_native_shadow;  // native_math.cpp
}  // namespace game

namespace {

constexpr uint32_t kTmp = 0x534A94, kNrm = 0x534AA0, kPos = 0x534AAC, kInit = 0x534AB8;
constexpr uint32_t kRsqrtTable = 0x4ED138;  // 0xCC5D0's 256-byte mantissa table

inline uint32_t Bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
inline float Flt(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

bool FastPath(uint32_t f) {
    return (f >> 5 & 1) && !(f >> 6 & 1) && !(f >> 7 & 1) && (f & 0xF) == 1 && !(f & 0x1800);
}

// what the loop leaves besides the vertices
struct Result {
    uint32_t tmp[3], pos[3], nrm[3];  // the temporaries' last values (bits)
    uint32_t weight = 0;              // [esp+0x14]: the last influence's packed weight
    uint32_t len2 = 0;                // [esp+0x3C]: the last normal's squared length
    uint16_t fsw_cc = 0;              // the last zero test's condition bits (C0, C2, C3)
    bool tested = false;
};

// 0x2E8982-0x2E8B94: count vertices from the mesh a2 and the bones a4 into out (host memory), infl influences each,
// the x87 at the precision dbl says; the temporaries start as tmp0 (only read when infl is 0: none are)
// MPayne-nx (2026-11-27): one body for both precisions. T = double is the loop as it was with dbl true (R was the
// identity there). T = float is dbl false: every operation was computed in double and rounded to float (R), and with
// float operands that is the float operation itself, bit for bit (a product of two floats is exact in double; for
// + - * / double's 53 bits are enough that rounding the double result to float equals rounding the exact one), so it
// is done once, in float, without the two conversions each time on the dependency chains. Every operand is a float
// (the mesh, the matrices, the weights, the sums, which are stored as floats), and this file keeps each operation
// apart (fp-contract off above: no fused multiply-add)
template <typename T>
void LoopT(uint8_t* base, uint32_t a2, uint32_t a4, uint32_t infl, int32_t count, uint8_t* out, Result& r) {
    const uint32_t pos_arr = X86_MEM32(a2 + 0x28), nrm_arr = X86_MEM32(a2 + 0x2C), uv_arr = X86_MEM32(a2 + 0x38);
    const uint32_t bones = X86_MEM32(a4 + 4);
    for (int32_t v = 0; v < count; v++) {
        // 0x116F0 twice: the position and the normal sums from 0
        float px = 0, py = 0, pz = 0, nx = 0, ny = 0, nz = 0;
        for (uint32_t k = 0; k < infl; k++) {
            const uint32_t wbits = X86_MEM32(X86_MEM32(a2 + 0x48 + 4 * k) + uint32_t(v) * 4);
            const uint32_t m = X86_MEM32(bones + (wbits & 0xFF) * 4);
            const T s = T(Flt(wbits));
            r.weight = wbits;
            // the position (copied by integer moves), 0x117E0: v * M + t
            uint32_t p = pos_arr + uint32_t(v) * 12;
            T v0 = T(X86_MEMF32(p)), v1 = T(X86_MEMF32(p + 4)), v2 = T(X86_MEMF32(p + 8));
            auto M = [&](uint32_t o) { return T(X86_MEMF32(m + o)); };
            T x = (v0 * M(0) + v1 * M(12)) + v2 * M(24);
            T y = (v0 * M(4) + v1 * M(16)) + v2 * M(28);
            T z = (v0 * M(8) + v1 * M(20)) + v2 * M(32);
            float tx = float(x + M(36)), ty = float(y + M(40)), tz = float(z + M(44));
            // 0x11860: *= s, 0x11891: the sum += it
            tx = float(s * T(tx));
            ty = float(s * T(ty));
            tz = float(s * T(tz));
            px = float(T(px) + T(tx));
            py = float(T(py) + T(ty));
            pz = float(T(pz) + T(tz));
            // the normal, 0x11770: v * M
            p = nrm_arr + uint32_t(v) * 12;
            v0 = T(X86_MEMF32(p));
            v1 = T(X86_MEMF32(p + 4));
            v2 = T(X86_MEMF32(p + 8));
            x = (v0 * M(0) + v1 * M(12)) + v2 * M(24);
            y = (v0 * M(4) + v1 * M(16)) + v2 * M(28);
            z = (v0 * M(8) + v1 * M(20)) + v2 * M(32);
            tx = float(s * T(float(x)));
            ty = float(s * T(float(y)));
            tz = float(s * T(float(z)));
            nx = float(T(nx) + T(tx));
            ny = float(T(ny) + T(ty));
            nz = float(T(nz) + T(tz));
            r.tmp[0] = Bits(tx);
            r.tmp[1] = Bits(ty);
            r.tmp[2] = Bits(tz);
        }
        // 0x2E8ABA: the squared length, z first, stored as a float
        const T zz = T(nz) * T(nz), yy = T(ny) * T(ny);
        const T l2 = (zz + yy) + T(nx) * T(nx);
        const float len2 = float(l2);
        r.len2 = Bits(len2);
        // 0xCC5D0: 0 for 0, else the table's inverse square root; its fcomp sets C0, C2, C3
        const double a = double(len2);
        // (2026-11-28) one quiet compare, no branches: the same bits as the nested form (x87_compare's formula)
        r.fsw_cc = uint16_t(((!__builtin_isgreaterequal(a, 0.0)) << 8) | (__builtin_isunordered(a, 0.0) << 10) |
                            ((!__builtin_islessgreater(a, 0.0)) << 14));
        r.tested = true;
        float inv;
        if (r.fsw_cc == 0x4000) {
            inv = 0.0f;
        } else {
            const uint32_t xb = r.len2;
            const uint32_t t = uint32_t(base[kRsqrtTable + ((xb >> 16) & 0xFF)]);
            inv = float(double(Flt((((0xBE7FFFFFu - xb) >> 1) & 0xFF800000u) | (t << 15))));
        }
        // 0x11860: the normal *= it
        const T si = T(inv);
        nx = float(si * T(nx));
        ny = float(si * T(ny));
        nz = float(si * T(nz));
        // the vertex: position, normal, the texture coordinate pair
        uint8_t* o = out + size_t(v) * 32;
        const uint32_t w[6] = {Bits(px), Bits(py), Bits(pz), Bits(nx), Bits(ny), Bits(nz)};
        std::memcpy(o, w, 24);
        std::memcpy(o + 24, base + uv_arr + uint32_t(v) * 8, 8);
        r.pos[0] = w[0];
        r.pos[1] = w[1];
        r.pos[2] = w[2];
        r.nrm[0] = w[3];
        r.nrm[1] = w[4];
        r.nrm[2] = w[5];
    }
}

void Loop(uint8_t* base, uint32_t a2, uint32_t a4, uint32_t infl, int32_t count, uint8_t* out, bool dbl, Result& r) {
    if (dbl) LoopT<double>(base, a2, a4, infl, count, out, r);
    else LoopT<float>(base, a2, a4, infl, count, out, r);
}

// the stack locals the original leaves for count vertices (L: its esp after the four pushes), and its third
// argument's slot (the last batch's size)
void Locals(uint8_t* base, uint32_t L, int32_t count, uint32_t infl, uint32_t out_end, const Result& r) {
    const int32_t batches = (count + 63) / 64;
    const uint32_t last_start = uint32_t(batches - 1) * 64;
    X86_MEM32(L + 0x10) = out_end;
    if (infl) X86_MEM32(L + 0x14) = r.weight;
    X86_MEM32(L + 0x1C) = infl;
    X86_MEM32(L + 0x24) = uint32_t(count);
    X86_MEM32(L + 0x28) = last_start + 64;
    X86_MEM32(L + 0x2C) = last_start + 64;
    X86_MEM32(L + 0x30) = uint32_t(batches) * 0x300;
    X86_MEM32(L + 0x34) = uint32_t(count) - uint32_t(batches) * 64;
    if (infl) X86_MEM32(L + 0x38) = 0;
    X86_MEM32(L + 0x3C) = r.len2;
    X86_MEM32(L + 0x58) = uint32_t(count) - last_start;  // the third argument's slot: the last batch's size
}

std::atomic<uint64_t> g_shadow_calls{0}, g_shadow_diff{0};

void Shadow(X86Context& ctx, uint8_t* base, uint32_t S, uint32_t a2, uint32_t a4, uint32_t infl, int32_t count) {
    const bool dbl = (ctx.fcw & 0x300) != 0;
    __imp__sub_002E8850(ctx, base);
    const uint32_t L = S - 0x4C;
    const uint32_t out_end = X86_MEM32(L + 0x10), out0 = out_end - uint32_t(count) * 32;
    std::vector<uint8_t> mine(size_t(count) * 32);
    Result r;
    Loop(base, a2, a4, infl, count, mine.data(), dbl, r);
    g_shadow_calls.fetch_add(1, std::memory_order_relaxed);
    const char* what = nullptr;
    if (std::memcmp(mine.data(), base + out0, mine.size()) != 0) what = "the vertices";
    for (int i = 0; !what && i < 3; i++)
        if (X86_MEM32(kPos + 4 * i) != r.pos[i] || X86_MEM32(kNrm + 4 * i) != r.nrm[i] ||
            (infl && X86_MEM32(kTmp + 4 * i) != r.tmp[i]))
            what = "the temporaries";
    if (!what && (ctx.fsw & 0x4500) != r.fsw_cc) what = "the status word";
    if (!what) {
        std::vector<uint8_t> before(0x4C + 0x18);
        std::memcpy(before.data(), base + L, before.size());
        Locals(base, L, count, infl, out_end, r);
        if (std::memcmp(before.data(), base + L, before.size()) != 0) what = "the stack locals";
        std::memcpy(base + L, before.data(), before.size());
    }
    if (what) {
        g_shadow_diff.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: skinning 2E8850 differs from the original in %s (%d vertices, %u influences, fcw %04X)",
                  what, count, infl, ctx.fcw);
    }
}

void Native(X86Context& ctx, uint8_t* base, uint32_t S, uint32_t a2, uint32_t a4, uint32_t a5, uint32_t infl,
            int32_t count);

// MP_SKIN_FULL=1 (a PC test aid, 2026-11-26): the whole routine both ways, the native first, then the original from
// the same registers, temporaries and frame; compared in full (registers, the status word, the vertices, the
// temporaries, the frame and the arguments). Valid where the lock hands back the same buffer both times (it says
// when it does not); the lock and unlock calls run twice.
std::atomic<uint64_t> g_full_calls{0}, g_full_diff{0}, g_full_moved{0};
void Full(X86Context& ctx, uint8_t* base, uint32_t S, uint32_t a2, uint32_t a4, uint32_t a5, uint32_t infl,
          int32_t count) {
    constexpr size_t kCtx = offsetof(X86Context, st);
    constexpr uint32_t kG0 = kTmp, kGn = kInit + 4, kF0 = 0x4C, kFn = 0x18;
    uint8_t c0[kCtx], cn[kCtx], g0[kGn - kG0], gn[kGn - kG0], f0[kF0 + kFn], fn[kF0 + kFn];
    std::memcpy(c0, &ctx, kCtx);
    std::memcpy(g0, base + kG0, sizeof(g0));
    std::memcpy(f0, base + S - kF0, sizeof(f0));
    Native(ctx, base, S, a2, a4, a5, infl, count);
    std::memcpy(cn, &ctx, kCtx);
    std::memcpy(gn, base + kG0, sizeof(gn));
    std::memcpy(fn, base + S - kF0, sizeof(fn));
    const uint32_t out_n = X86_MEM32(S - kF0 + 0x10) - uint32_t(count) * 32;
    std::vector<uint8_t> vn(base + out_n, base + out_n + size_t(count) * 32);
    std::memcpy(&ctx, c0, kCtx);
    std::memcpy(base + kG0, g0, sizeof(g0));
    std::memcpy(base + S - kF0, f0, sizeof(f0));
    __imp__sub_002E8850(ctx, base);
    g_full_calls.fetch_add(1, std::memory_order_relaxed);
    const uint32_t out_o = X86_MEM32(S - kF0 + 0x10) - uint32_t(count) * 32;
    const char* what = nullptr;
    if (out_o != out_n) {
        g_full_moved.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (std::memcmp(cn, &ctx, kCtx) != 0) what = "the registers or control words";
    else if (std::memcmp(gn, base + kG0, sizeof(gn)) != 0) what = "the temporaries";
    else if (std::memcmp(fn, base + S - kF0, sizeof(fn)) != 0) what = "the frame or the arguments";
    else if (std::memcmp(vn.data(), base + out_o, vn.size()) != 0) what = "the vertices";
    if (what) {
        g_full_diff.fetch_add(1, std::memory_order_relaxed);
        const X86Context& n = *reinterpret_cast<const X86Context*>(cn);
        LOG_FIRST(20, "native: skinning 2E8850 (full) differs in %s: eax %08X/%08X ecx %08X/%08X edx %08X/%08X ebx "
                  "%08X/%08X esi %08X/%08X edi %08X/%08X ebp %08X/%08X esp %08X/%08X fsw %04X/%04X",
                  what, n.eax, ctx.eax, n.ecx, ctx.ecx, n.edx, ctx.edx, n.ebx, ctx.ebx, n.esi, ctx.esi, n.edi, ctx.edi,
                  n.ebp, ctx.ebp, n.esp, ctx.esp, n.fsw, ctx.fsw);
    }
    static std::atomic<uint64_t> n{0};
    if (++n % 5000 == 0)
        LOGI("native: skinning 2E8850 full check: %llu calls, %llu differ, %llu with the buffer moved",
             (unsigned long long)g_full_calls.load(), (unsigned long long)g_full_diff.load(),
             (unsigned long long)g_full_moved.load());
}

}  // namespace

namespace game {
uint64_t SkinShadowCalls() { return g_shadow_calls.load(); }
uint64_t SkinShadowDiffs() { return g_shadow_diff.load(); }
}  // namespace game

namespace {
void Native(X86Context& ctx, uint8_t* base, uint32_t S, uint32_t a2, uint32_t a4, uint32_t a5, uint32_t infl,
            int32_t count) {
    // 0x2E8850: the temporaries zeroed the first time (their bits at 0x534AB8)
    uint32_t init = X86_MEM32(kInit);
    const uint32_t zero_at[3] = {kPos, kNrm, kTmp};
    for (int i = 0; i < 3; i++) {
        if (init & (1u << i)) continue;
        init |= 1u << i;
        X86_MEM32(kInit) = init;
        X86_MEM32(zero_at[i]) = 0;
        X86_MEM32(zero_at[i] + 4) = 0;
        X86_MEM32(zero_at[i] + 8) = 0;
    }
    // sub esp, 0x3C; the four pushes; the lock calls as the original makes them
    const uint32_t a1 = X86_MEM32(S + 4);
    ctx.esp = S - 0x3C;
    X86_PUSH32(ctx.ebx);
    X86_PUSH32(ctx.ebp);
    X86_PUSH32(ctx.esi);
    X86_PUSH32(ctx.edi);
    const uint32_t L = ctx.esp;
    ctx.eax = a5;
    ctx.edi = infl;
    X86_MEM32(L + 0x1C) = infl;
    ctx.ecx = a1;
    X86_PUSH32(0x2E88F3u);
    sub_000C3140(ctx, base);
    ctx.ecx = X86_MEM32(L + 0x50);
    ctx.edx = X86_MEM32(ctx.ecx);
    {
        const uint32_t t = X86_MEM32(ctx.edx + 0xB4u);
        X86_PUSH32(0x2E88FFu);
        x86_icall(ctx, base, t);
    }
    ctx.ecx = X86_MEM32(L + 0x50);
    ctx.eax = X86_MEM32(ctx.ecx);
    {
        const uint32_t t = X86_MEM32(ctx.eax + 0xBCu);
        X86_PUSH32(0x2E890Bu);
        x86_icall(ctx, base, t);
    }
    const uint32_t out0 = ctx.eax;
    if (!FastPath(X86_MEM32(a5)))
        LOG_FIRST(4, "native: skinning 2E8850: the output flags changed under the lock calls (%08X)", X86_MEM32(a5));

    Result r;
    Loop(base, a2, a4, infl, count, base + out0, (ctx.fcw & 0x300) != 0, r);
    const uint32_t out_end = out0 + uint32_t(count) * 32;
    for (int i = 0; i < 3; i++) {
        X86_MEM32(kPos + 4 * i) = r.pos[i];
        X86_MEM32(kNrm + 4 * i) = r.nrm[i];
        if (infl) X86_MEM32(kTmp + 4 * i) = r.tmp[i];
    }
    ctx.fsw = uint16_t((ctx.fsw & ~0x4500) | r.fsw_cc);
    Locals(base, L, count, infl, out_end, r);

    // the registers at 0x2E8B98, then the unlock call and the epilogue
    const int32_t batches = (count + 63) / 64;
    const uint32_t last_start = uint32_t(batches - 1) * 64;
    ctx.eax = last_start + 64;
    ctx.edx = uint32_t(count);
    ctx.ebx = last_start;
    ctx.esi = out_end;
    ctx.edi = uint32_t(batches) * 0x300;
    ctx.ebp = uint32_t(count);
    ctx.ecx = X86_MEM32(L + 0x50);
    X86_PUSH32(0x2E8B9Du);
    sub_000C31C0(ctx, base);
    ctx.edi = X86_MEM32(ctx.esp);
    ctx.esi = X86_MEM32(ctx.esp + 4);
    ctx.ebp = X86_MEM32(ctx.esp + 8);
    ctx.ebx = X86_MEM32(ctx.esp + 12);
    ctx.esp += 16 + 0x3C + 4 + 0x14;  // the pops, add esp 0x3C, ret 0x14
}
}  // namespace

X86_FUNC(sub_002E8850) {
    const uint32_t S = ctx.esp;
    const uint32_t a2 = X86_MEM32(S + 8), a4 = X86_MEM32(S + 0x10), a5 = X86_MEM32(S + 0x14);
    const int32_t count = int32_t(X86_MEM32(S + 0xC));
    if (!game::g_native_skin.load(std::memory_order_relaxed) || count <= 0 || !FastPath(X86_MEM32(a5)))
        return __imp__sub_002E8850(ctx, base);
    const uint32_t infl = (X86_MEM32(a5) >> 8) & 7;
    if (game::g_native_shadow.load(std::memory_order_relaxed)) {
        static const bool full = std::getenv("MP_SKIN_FULL") != nullptr;
        if (full) return Full(ctx, base, S, a2, a4, a5, infl, count);
        return Shadow(ctx, base, S, a2, a4, infl, count);
    }
    Native(ctx, base, S, a2, a4, a5, infl, count);
}
