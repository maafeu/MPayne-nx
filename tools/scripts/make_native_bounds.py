#!/usr/bin/env python3
"""MPayne-nx (2026-11-26): writes exemplos/mp/src/game/native_bounds.cpp from the recompiled 0x2FC3C0 (the generated C++,
copied as it is) with its two vertex loops replaced by native ones. Run again after the generated code is made again.

    python tools/scripts/make_native_bounds.py
"""
import glob
import os
import sys

kit = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
gen = os.path.join(kit, 'exemplos', 'mp', 'generated', 'game')
out_path = os.path.join(kit, 'exemplos', 'mp', 'src', 'game', 'native_bounds.cpp')
src = None
for f in sorted(glob.glob(os.path.join(gen, 'x86_recomp.*.cpp'))):
    lines = open(f, encoding='utf-8').read().split('\n')
    for i, l in enumerate(lines):
        if l.startswith('X86_FUNC(__imp__sub_002FC3C0)'):
            end = next(j for j in range(i, len(lines)) if lines[j].startswith('X86_WEAK_FUNC'))
            src = lines[i:end]
            break
    if src:
        break
if not src:
    sys.exit('0x2FC3C0 not found in ' + gen)


def find(prefix, start=0):
    for i in range(start, len(src)):
        if src[i].startswith(prefix):
            return i
    raise SystemExit('not found: ' + prefix)


assert src[0].startswith('X86_FUNC(__imp__sub_002FC3C0)')
l1 = find('loc_002FC487:')
l1_end = find('loc_002FC571:')
l2 = find('loc_002FC600:')
l2_end = find('loc_002FC67D:')
close = find('}', l2_end)
# the last line before loop 1 is the skip when the count is 0; before loop 2, the lea ecx, [ecx] nop
part_a = src[1:l1]
part_b = src[l1_end:l2]
part_c = src[l2_end:close]

loop1 = r'''	// MPayne-nx: 0x2FC487-0x2FC56B natively, the box's corners over the vertices (see the file's comment)
	{
		const uint32_t obj = ctx.esi;
		const int32_t n = int16_t(X86_MEM16(obj + 8u));
		const uint32_t first = X86_MEM32(obj + 4u), arr = X86_MEM32(X86_MEM32(obj) + 4u);
		uint32_t cur[3], mn[3], mx[3];
		for (int c = 0; c < 3; c++) {
			cur[c] = X86_MEM32(kCur + 4u * c);
			mn[c] = X86_MEM32(kMin + 4u * c);
			mx[c] = X86_MEM32(kMax + 4u * c);
		}
		const uint16_t keep = uint16_t(ctx.fsw & ~0x4500 & ~0x3800), top = uint16_t((ctx.top & 7) << 11);
		uint32_t eax = ctx.eax;
		uint16_t cc = uint16_t(ctx.fsw & 0x4500);
		auto st = [&](uint16_t c) { eax = (eax & 0xFFFF0000u) | uint16_t(keep | c | top); };
		for (int32_t i = 0; i < n; i++) {
			const uint32_t p = arr + (first + uint32_t(i)) * 12u;
			cur[0] = X86_MEM32(p);
			cur[1] = X86_MEM32(p + 4u);
			cur[2] = X86_MEM32(p + 8u);
			eax = cur[2];
			// the low corner: a coordinate below it (fcomp; test ah, 5; jp)
			cc = Cmp(cur[0], mn[0]); st(cc); if (cc == 0x0100) mn[0] = cur[0];
			cc = Cmp(cur[1], mn[1]); st(cc); if (cc == 0x0100) { eax = cur[1]; mn[1] = cur[1]; }
			cc = Cmp(cur[2], mn[2]); st(cc); if (cc == 0x0100) mn[2] = cur[2];
			// the high corner: above it (test ah, 0x41; jnz)
			cc = Cmp(cur[0], mx[0]); st(cc); if (cc == 0) { eax = cur[0]; mx[0] = cur[0]; }
			cc = Cmp(cur[1], mx[1]); st(cc); if (cc == 0) mx[1] = cur[1];
			cc = Cmp(cur[2], mx[2]); st(cc); if (cc == 0) { eax = cur[2]; mx[2] = cur[2]; }
		}
		for (int c = 0; c < 3; c++) {
			X86_MEM32(kCur + 4u * c) = cur[c];
			X86_MEM32(kMin + 4u * c) = mn[c];
			X86_MEM32(kMax + 4u * c) = mx[c];
		}
		ctx.fsw = uint16_t((ctx.fsw & ~0x4500) | cc);
		ctx.st[(ctx.top + 7) & 7] = double(Flt(cur[2]));
		ctx.eax = eax;
		ctx.ecx = uint32_t(n);
		ctx.edx = uint32_t(n);
	}'''

loop2 = r'''	// MPayne-nx: 0x2FC600-0x2FC67B natively, the largest squared distance from the centre (see the file's comment)
	{
		const uint32_t obj = ctx.esi;
		const int32_t n = int16_t(X86_MEM16(obj + 8u));
		const uint32_t first = X86_MEM32(obj + 4u), arr = X86_MEM32(X86_MEM32(obj) + 4u);
		const bool dbl = (ctx.fcw & 0x300) != 0;
		const uint32_t slot = ctx.esp + 0x20u;
		uint32_t best = X86_MEM32(slot), cur[3] = {};
		const double c0 = F(X86_MEM32(kMax)), c1 = F(X86_MEM32(kMax + 4u)), c2 = F(X86_MEM32(kMax + 8u));
		uint16_t cc = uint16_t(ctx.fsw & 0x4500);
		double xx = 0, l2 = 0;
		for (int32_t i = 0; i < n; i++) {
			const uint32_t p = arr + (first + uint32_t(i)) * 12u;
			// 0x118C0: the vertex less the centre, each rounded, stored as a float
			cur[0] = Bits(float(R(dbl, F(X86_MEM32(p)) - c0)));
			cur[1] = Bits(float(R(dbl, F(X86_MEM32(p + 4u)) - c1)));
			cur[2] = Bits(float(R(dbl, F(X86_MEM32(p + 8u)) - c2)));
			const double z = F(cur[2]), y = F(cur[1]), x = F(cur[0]);
			const double s = R(dbl, R(dbl, z * z) + R(dbl, y * y));
			xx = R(dbl, x * x);
			l2 = R(dbl, s + xx);
			// fcom: above the largest so far (test ah, 0x41; jnz) -> fstp it there as a float
			cc = CmpD(l2, F(best));
			if (cc == 0) best = Bits(float(l2));
		}
		for (int c = 0; c < 3; c++) X86_MEM32(kCur + 4u * c) = cur[c];
		X86_MEM32(slot) = best;
		ctx.fsw = uint16_t((ctx.fsw & ~0x4500) | cc);
		ctx.st[(ctx.top + 6) & 7] = xx;
		ctx.st[(ctx.top + 7) & 7] = l2;
		ctx.eax = uint32_t(n);
		ctx.edi = uint32_t(n);
		ctx.ecx = kCur;
		ctx.edx = kMax;
	}'''

head = r'''// MPayne-nx (2026-11-26): a native version of the two vertex loops of 0x2FC3C0, Max Payne's bounding sphere of a vertex
// range: the box's low and high corners over the vertices (starting from +-FLT_MAX), its centre (their sum halved,
// stored as three 16-bit floats), then the largest squared distance from the centre, its square root stored as a
// 16-bit float and nudged up a step when that came out below it. 2.3 % of the title's thread in the console's Docks B-2
// profile (0x21EA70's chain), most of it the loops: six compares a vertex in the first, a vector subtraction (0x118C0
// per vertex) and a squared length in the second.
//
// Everything else is the recompiled function as the recompiler wrote it (copied from the generated code by
// tools/scripts/make_native_bounds.py, the loops cut out): the zeroing of the temporaries the first time, the 0x116F0,
// 0x11890, 0x11860, 0xE3300 and 0xE3390 calls, the square root, the 16-bit stores and the nudge. The native loops leave
// what the original's leave: the temporaries at 0x540270 (the last vertex, or its offset from the centre), 0x54027C
// (the high corner, then the centre) and 0x540288 (the low corner), the largest squared distance in the argument's
// slot, the x87 status word of the last compare, the registers as the loop's end has them. The compares are exact; the
// subtraction and the squares rounded as the precision control says, in the original's order, no fused multiply-adds.
// Not left: the guest stack below the frame that the 0x118C0 calls would have written (read by nothing).
//
// test_native false, or an A/B's B half with ab_target "native" or "skin", runs the original; test_shadow true (a PC
// test aid) runs this, then the original from the same state, and compares the registers, the status word, the
// temporaries, the frame, the argument's slot and the output.
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "core/log.h"
#include "xdk/hle.h"

X86_EXTERN_FUNC(__imp__sub_002FC3C0);
X86_EXTERN_FUNC(sub_000116F0);
X86_EXTERN_FUNC(sub_00011890);
X86_EXTERN_FUNC(sub_00011860);
X86_EXTERN_FUNC(sub_000118C0);
X86_EXTERN_FUNC(sub_000E3300);
X86_EXTERN_FUNC(sub_000E3390);

namespace game {
extern std::atomic<bool> g_native_skin, g_native_shadow;  // native_math.cpp: the loop natives' switch
}  // namespace game

namespace {

constexpr uint32_t kCur = 0x540270, kMax = 0x54027C, kMin = 0x540288;

inline double R(bool dbl, double v) { return dbl ? v : double(float(v)); }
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
inline double F(uint32_t bits) { return double(Flt(bits)); }
// x87_compare's condition bits (C0, C2, C3)
inline uint16_t CmpD(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return 0x4500;
    return a > b ? 0 : a < b ? 0x0100 : 0x4000;
}
inline uint16_t Cmp(uint32_t a, uint32_t b) { return CmpD(F(a), F(b)); }

void Native2FC3C0(X86Context& ctx, uint8_t* base) {
'''

tail = r'''}

// the shadow check: this, then the original from the same state, compared
std::atomic<uint64_t> g_calls{0}, g_diff{0};
void Shadow(X86Context& ctx, uint8_t* base) {
    constexpr size_t kCtx = offsetof(X86Context, st), kMm = offsetof(X86Context, mm), kEnd = sizeof(X86Context);
    const uint32_t S = ctx.esp, out = X86_MEM32(S + 4), top0 = ctx.top;
    constexpr uint32_t kG0 = kCur, kGn = 0x540298, kF0 = 0x1C, kFn = 8;
    uint8_t c0[kEnd], cn[kEnd], g0[kGn - kG0], gn[kGn - kG0], f0[kF0 + kFn], fn[kF0 + kFn], o0[8], on[8];
    std::memcpy(c0, &ctx, kEnd);
    std::memcpy(g0, base + kG0, sizeof(g0));
    std::memcpy(f0, base + S - kF0, sizeof(f0));
    std::memcpy(o0, base + out, 8);
    Native2FC3C0(ctx, base);
    std::memcpy(cn, &ctx, kEnd);
    std::memcpy(gn, base + kG0, sizeof(gn));
    std::memcpy(fn, base + S - kF0, sizeof(fn));
    std::memcpy(on, base + out, 8);
    std::memcpy(&ctx, c0, kEnd);
    std::memcpy(base + kG0, g0, sizeof(g0));
    std::memcpy(base + S - kF0, f0, sizeof(f0));
    std::memcpy(base + out, o0, 8);
    __imp__sub_002FC3C0(ctx, base);
    g_calls.fetch_add(1, std::memory_order_relaxed);
    const X86Context& n = *reinterpret_cast<const X86Context*>(cn);
    const char* what = nullptr;
    if (std::memcmp(cn, &ctx, kCtx) != 0) what = "the registers or control words";
    for (int k = 0; !what && k < 5; k++)
        if (std::memcmp(&n.st[(top0 + k) & 7], &ctx.st[(top0 + k) & 7], sizeof(double)) != 0) what = "a caller's x87 slot";
    if (!what && std::memcmp(cn + kMm, reinterpret_cast<const uint8_t*>(&ctx) + kMm, kEnd - kMm) != 0) what = "mm / xmm";
    if (!what && std::memcmp(gn, base + kG0, sizeof(gn)) != 0) what = "the temporaries";
    if (!what && std::memcmp(fn, base + S - kF0, sizeof(fn)) != 0) what = "the frame or the argument's slot";
    if (!what && std::memcmp(on, base + out, 8) != 0) what = "the output";
    if (what) {
        g_diff.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(20, "native: bounds 2FC3C0 differs in %s (eax %08X/%08X ecx %08X/%08X edx %08X/%08X edi %08X/%08X "
                  "fsw %04X/%04X, %d vertices)", what, n.eax, ctx.eax, n.ecx, ctx.ecx, n.edx, ctx.edx, n.edi, ctx.edi,
                  n.fsw, ctx.fsw, int(int16_t(X86_MEM16(n.esi + 8u))));
    }
}

}  // namespace

namespace game {
uint64_t BoundsShadowCalls() { return g_calls.load(); }
uint64_t BoundsShadowDiffs() { return g_diff.load(); }
}  // namespace game

X86_FUNC(sub_002FC3C0) {
    if (!game::g_native_skin.load(std::memory_order_relaxed)) return __imp__sub_002FC3C0(ctx, base);
    if (game::g_native_shadow.load(std::memory_order_relaxed)) return Shadow(ctx, base);
    Native2FC3C0(ctx, base);
}
'''

body = part_a + [loop1] + part_b + [loop2] + part_c
open(out_path, 'w', encoding='utf-8', newline='\n').write(head + '\n'.join(body) + '\n' + tail)
print('parts:', len(part_a), len(part_b), len(part_c), 'lines; loops cut at', l1, l1_end, l2, l2_end)
