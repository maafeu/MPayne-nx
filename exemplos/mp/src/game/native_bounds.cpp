// MPayne-nx (2026-11-26): a native version of the two vertex loops of 0x2FC3C0, Max Payne's bounding sphere of a vertex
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
// x87_compare's condition bits (C0, C2, C3). MPayne-nx (2026-11-28): one quiet compare and no branches, as
// x87_compare itself (runtime/cpu/x86_ops.h): the same bits for every pair (19 % of this native's samples in prof_096
// were on the branchy form)
inline uint16_t CmpD(double a, double b) {
    const uint32_t c0 = !__builtin_isgreaterequal(a, b), c3 = !__builtin_islessgreater(a, b),
                   c2 = __builtin_isunordered(a, b);
    return uint16_t((c0 << 8) | (c2 << 10) | (c3 << 14));
}
inline uint16_t Cmp(uint32_t a, uint32_t b) { return CmpD(F(a), F(b)); }

// MPayne-nx (2026-11-27): the second loop's body for both precisions. T = double is the loop as it was with dbl true
// (R the identity); T = float is dbl false, each operation once in float instead of in double and then rounded to
// float: with float operands the same bits (a float product is exact in double; for + - the double result rounded to
// float equals the exact one rounded), and the centre, the vertices and every intermediate here are floats. This file
// keeps each operation apart (fp-contract off above)
template <typename T>
void DistLoop(uint8_t* base, uint32_t arr, uint32_t first, int32_t n, double c0, double c1, double c2, uint32_t* cur,
              uint32_t& best, uint16_t& cc, double& xx, double& l2) {
    const T k0 = T(c0), k1 = T(c1), k2 = T(c2);
    T txx = T(xx), tl2 = T(l2);
    for (int32_t i = 0; i < n; i++) {
        const uint32_t p = arr + (first + uint32_t(i)) * 12u;
        // 0x118C0: the vertex less the centre, each rounded, stored as a float
        cur[0] = Bits(float(T(Flt(X86_MEM32(p))) - k0));
        cur[1] = Bits(float(T(Flt(X86_MEM32(p + 4u))) - k1));
        cur[2] = Bits(float(T(Flt(X86_MEM32(p + 8u))) - k2));
        const T z = T(Flt(cur[2])), y = T(Flt(cur[1])), x = T(Flt(cur[0]));
        const T s = z * z + y * y;
        txx = x * x;
        tl2 = s + txx;
        // fcom: above the largest so far (test ah, 0x41; jnz) -> fstp it there as a float
        cc = CmpD(double(tl2), F(best));
        if (cc == 0) best = Bits(float(tl2));
    }
    xx = double(txx);
    l2 = double(tl2);
}

void Native2FC3C0(X86Context& ctx, uint8_t* base) {
	X86_LOAD_FLAGS();
	uint32_t ca = 0, cb = 0;
	(void)ca; (void)cb;
	double x87r0 = 0, x87r1 = 0, x87r2 = 0, x87r3 = 0, x87r4 = 0, x87r5 = 0, x87r6 = 0, x87r7 = 0;
	uint32_t x87t = 0; bool x87f = true;
	(void)x87r0; (void)x87r1; (void)x87r2; (void)x87r3; (void)x87r4; (void)x87r5; (void)x87r6; (void)x87r7;
	(void)x87t; (void)x87f;
	// 002FC3C0 mov eax, dword ptr [0x540294]
	{ uint32_t ea = (uint32_t)(0x540294u); ctx.eax = (uint32_t)(X86_MEM32(ea)); }
	// 002FC3C5 sub esp, 0x10
	{ uint32_t a = (uint32_t)(ctx.esp); uint32_t b = (uint32_t)(0x10u); uint32_t r = (uint32_t)(a - b); ctx.esp = (uint32_t)(r); cf = a < b; of = (uint32_t)(((a ^ b) & (a ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC3C8 test al, 0x1
	{ uint8_t a = (uint8_t)(((uint8_t)ctx.eax)), b = (uint8_t)(0x1u); uint8_t r = (uint8_t)(a & b); ca = a; cb = b; cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 7) & 1; pf = X86_PARITY(r); }
	// 002FC3CA push esi
	{ uint32_t v = (uint32_t)(ctx.esi); X86_PUSH32(v); }
	// 002FC3CB mov esi, ecx
	{ ctx.esi = (uint32_t)(ctx.ecx); }
	// 002FC3CD jnz 0x2FC3F5
	if (((uint8_t)(ca & cb)) != 0) { goto loc_002FC3F5; }
	// 002FC3CF or eax, 0x1
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(0x1u); uint32_t r = (uint32_t)(a | b); ctx.eax = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC3D2 mov dword ptr [0x540294], eax
	{ uint32_t ea = (uint32_t)(0x540294u); X86_MEM32(ea) = (uint32_t)(ctx.eax); }
	// 002FC3D7 mov dword ptr [0x540288], 0x0
	{ uint32_t ea = (uint32_t)(0x540288u); X86_MEM32(ea) = (uint32_t)(0x0u); }
	// 002FC3E1 mov dword ptr [0x54028C], 0x0
	{ uint32_t ea = (uint32_t)(0x54028Cu); X86_MEM32(ea) = (uint32_t)(0x0u); }
	// 002FC3EB mov dword ptr [0x540290], 0x0
	{ uint32_t ea = (uint32_t)(0x540290u); X86_MEM32(ea) = (uint32_t)(0x0u); }
loc_002FC3F5:
	// 002FC3F5 test al, 0x2
	{ uint8_t a = (uint8_t)(((uint8_t)ctx.eax)), b = (uint8_t)(0x2u); uint8_t r = (uint8_t)(a & b); ca = a; cb = b; cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 7) & 1; pf = X86_PARITY(r); }
	// 002FC3F7 jnz 0x2FC41F
	if (((uint8_t)(ca & cb)) != 0) { goto loc_002FC41F; }
	// 002FC3F9 or eax, 0x2
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(0x2u); uint32_t r = (uint32_t)(a | b); ctx.eax = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC3FC mov dword ptr [0x540294], eax
	{ uint32_t ea = (uint32_t)(0x540294u); X86_MEM32(ea) = (uint32_t)(ctx.eax); }
	// 002FC401 mov dword ptr [0x54027C], 0x0
	{ uint32_t ea = (uint32_t)(0x54027Cu); X86_MEM32(ea) = (uint32_t)(0x0u); }
	// 002FC40B mov dword ptr [0x540280], 0x0
	{ uint32_t ea = (uint32_t)(0x540280u); X86_MEM32(ea) = (uint32_t)(0x0u); }
	// 002FC415 mov dword ptr [0x540284], 0x0
	{ uint32_t ea = (uint32_t)(0x540284u); X86_MEM32(ea) = (uint32_t)(0x0u); }
loc_002FC41F:
	// 002FC41F test al, 0x4
	{ uint8_t a = (uint8_t)(((uint8_t)ctx.eax)), b = (uint8_t)(0x4u); uint8_t r = (uint8_t)(a & b); ca = a; cb = b; cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 7) & 1; pf = X86_PARITY(r); }
	// 002FC421 jnz 0x2FC449
	if (((uint8_t)(ca & cb)) != 0) { goto loc_002FC449; }
	// 002FC423 or eax, 0x4
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(0x4u); uint32_t r = (uint32_t)(a | b); ctx.eax = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC426 mov dword ptr [0x540294], eax
	{ uint32_t ea = (uint32_t)(0x540294u); X86_MEM32(ea) = (uint32_t)(ctx.eax); }
	// 002FC42B mov dword ptr [0x540270], 0x0
	{ uint32_t ea = (uint32_t)(0x540270u); X86_MEM32(ea) = (uint32_t)(0x0u); }
	// 002FC435 mov dword ptr [0x540274], 0x0
	{ uint32_t ea = (uint32_t)(0x540274u); X86_MEM32(ea) = (uint32_t)(0x0u); }
	// 002FC43F mov dword ptr [0x540278], 0x0
	{ uint32_t ea = (uint32_t)(0x540278u); X86_MEM32(ea) = (uint32_t)(0x0u); }
loc_002FC449:
	// 002FC449 push 0x7F7FFFFF
	{ uint32_t v = (uint32_t)(0x7F7FFFFFu); X86_PUSH32(v); }
	// 002FC44E push 0x7F7FFFFF
	{ uint32_t v = (uint32_t)(0x7F7FFFFFu); X86_PUSH32(v); }
	// 002FC453 push 0x7F7FFFFF
	{ uint32_t v = (uint32_t)(0x7F7FFFFFu); X86_PUSH32(v); }
	// 002FC458 mov ecx, 0x540288
	{ ctx.ecx = (uint32_t)(0x540288u); }
	// 002FC45D call 0x116F0
	X86_PUSH32(0x2FC462u); sub_000116F0(ctx, base);
	// 002FC462 push 0xFF7FFFFF
	{ uint32_t v = (uint32_t)(0xFF7FFFFFu); X86_PUSH32(v); }
	// 002FC467 push 0xFF7FFFFF
	{ uint32_t v = (uint32_t)(0xFF7FFFFFu); X86_PUSH32(v); }
	// 002FC46C push 0xFF7FFFFF
	{ uint32_t v = (uint32_t)(0xFF7FFFFFu); X86_PUSH32(v); }
	// 002FC471 mov ecx, 0x54027C
	{ ctx.ecx = (uint32_t)(0x54027Cu); }
	// 002FC476 call 0x116F0
	X86_PUSH32(0x2FC47Bu); sub_000116F0(ctx, base);
	// 002FC47B xor ecx, ecx
	{ uint32_t a = (uint32_t)(ctx.ecx); uint32_t b = (uint32_t)(ctx.ecx); uint32_t r = (uint32_t)(a ^ b); ctx.ecx = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC47D cmp word ptr [esi+0x8], cx
	{ uint32_t ea = (uint32_t)(ctx.esi + 0x8u); uint16_t a = (uint16_t)(X86_MEM16(ea)), b = (uint16_t)(((uint16_t)ctx.ecx)); uint16_t r = (uint16_t)(a - b); ca = a; cb = b; cf = a < b; of = (uint32_t)(((a ^ b) & (a ^ r)) >> 15) & 1; zf = r == 0; sf = (uint32_t)(r >> 15) & 1; pf = X86_PARITY(r); }
	// 002FC481 jle 0x2FC571
	if ((int16_t)ca <= (int16_t)cb) { goto loc_002FC571; }
	// MPayne-nx: 0x2FC487-0x2FC56B natively, the box's corners over the vertices (see the file's comment)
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
	}
loc_002FC571:
	// 002FC571 push ebx
	{ uint32_t v = (uint32_t)(ctx.ebx); X86_PUSH32(v); }
	// 002FC572 push edi
	{ uint32_t v = (uint32_t)(ctx.edi); X86_PUSH32(v); }
	// 002FC573 push 0x540288
	{ uint32_t v = (uint32_t)(0x540288u); X86_PUSH32(v); }
	// 002FC578 mov ecx, 0x54027C
	{ ctx.ecx = (uint32_t)(0x54027Cu); }
	// 002FC57D call 0x11890
	X86_PUSH32(0x2FC582u); sub_00011890(ctx, base);
	// 002FC582 push 0x3F000000
	{ uint32_t v = (uint32_t)(0x3F000000u); X86_PUSH32(v); }
	// 002FC587 mov ecx, 0x54027C
	{ ctx.ecx = (uint32_t)(0x54027Cu); }
	// 002FC58C call 0x11860
	X86_PUSH32(0x2FC591u); sub_00011860(ctx, base);
	// 002FC591 mov eax, dword ptr [0x54027C]
	{ uint32_t ea = (uint32_t)(0x54027Cu); ctx.eax = (uint32_t)(X86_MEM32(ea)); }
	// 002FC596 push eax
	{ uint32_t v = (uint32_t)(ctx.eax); X86_PUSH32(v); }
	// 002FC597 lea ecx, [esp+0x10]
	ctx.ecx = (uint32_t)((uint32_t)(ctx.esp + 0x10u));
	// 002FC59B call 0xE3300
	X86_PUSH32(0x2FC5A0u); sub_000E3300(ctx, base);
	// 002FC5A0 mov ecx, dword ptr [0x540280]
	{ uint32_t ea = (uint32_t)(0x540280u); ctx.ecx = (uint32_t)(X86_MEM32(ea)); }
	// 002FC5A6 push ecx
	{ uint32_t v = (uint32_t)(ctx.ecx); X86_PUSH32(v); }
	// 002FC5A7 lea ecx, [esp+0x12]
	ctx.ecx = (uint32_t)((uint32_t)(ctx.esp + 0x12u));
	// 002FC5AB call 0xE3300
	X86_PUSH32(0x2FC5B0u); sub_000E3300(ctx, base);
	// 002FC5B0 mov edx, dword ptr [0x540284]
	{ uint32_t ea = (uint32_t)(0x540284u); ctx.edx = (uint32_t)(X86_MEM32(ea)); }
	// 002FC5B6 push edx
	{ uint32_t v = (uint32_t)(ctx.edx); X86_PUSH32(v); }
	// 002FC5B7 lea ecx, [esp+0x14]
	ctx.ecx = (uint32_t)((uint32_t)(ctx.esp + 0x14u));
	// 002FC5BB call 0xE3300
	X86_PUSH32(0x2FC5C0u); sub_000E3300(ctx, base);
	// 002FC5C0 mov ax, word ptr [esp+0xC]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0xCu); ctx.eax = (ctx.eax & 0xFFFF0000u) | (uint16_t)(X86_MEM16(ea)); }
	// 002FC5C5 mov cx, word ptr [esp+0xE]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0xEu); ctx.ecx = (ctx.ecx & 0xFFFF0000u) | (uint16_t)(X86_MEM16(ea)); }
	// 002FC5CA mov ebx, dword ptr [esp+0x20]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x20u); ctx.ebx = (uint32_t)(X86_MEM32(ea)); }
	// 002FC5CE mov word ptr [esp+0x16], ax
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x16u); X86_MEM16(ea) = (uint16_t)(((uint16_t)ctx.eax)); }
	// 002FC5D3 mov ax, word ptr [esp+0x10]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x10u); ctx.eax = (ctx.eax & 0xFFFF0000u) | (uint16_t)(X86_MEM16(ea)); }
	// 002FC5D8 mov word ptr [esp+0x18], cx
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x18u); X86_MEM16(ea) = (uint16_t)(((uint16_t)ctx.ecx)); }
	// 002FC5DD mov ecx, dword ptr [esp+0x16]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x16u); ctx.ecx = (uint32_t)(X86_MEM32(ea)); }
	// 002FC5E1 mov edx, ebx
	{ ctx.edx = (uint32_t)(ctx.ebx); }
	// 002FC5E3 mov dword ptr [edx], ecx
	{ uint32_t ea = (uint32_t)(ctx.edx); X86_MEM32(ea) = (uint32_t)(ctx.ecx); }
	// 002FC5E5 xor edi, edi
	{ uint32_t a = (uint32_t)(ctx.edi); uint32_t b = (uint32_t)(ctx.edi); uint32_t r = (uint32_t)(a ^ b); ctx.edi = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC5E7 mov word ptr [edx+0x4], ax
	{ uint32_t ea = (uint32_t)(ctx.edx + 0x4u); X86_MEM16(ea) = (uint16_t)(((uint16_t)ctx.eax)); }
	// 002FC5EB cmp word ptr [esi+0x8], di
	{ uint32_t ea = (uint32_t)(ctx.esi + 0x8u); uint16_t a = (uint16_t)(X86_MEM16(ea)), b = (uint16_t)(((uint16_t)ctx.edi)); uint16_t r = (uint16_t)(a - b); ca = a; cb = b; cf = a < b; of = (uint32_t)(((a ^ b) & (a ^ r)) >> 15) & 1; zf = r == 0; sf = (uint32_t)(r >> 15) & 1; pf = X86_PARITY(r); }
	// 002FC5EF mov dword ptr [esp+0x20], 0x0
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x20u); X86_MEM32(ea) = (uint32_t)(0x0u); }
	// 002FC5F7 jle 0x2FC67D
	if ((int16_t)ca <= (int16_t)cb) { goto loc_002FC67D; }
	// 002FC5FD lea ecx, [ecx]
	ctx.ecx = (uint32_t)((uint32_t)(ctx.ecx));
	// MPayne-nx: 0x2FC600-0x2FC67B natively, the largest squared distance from the centre (see the file's comment)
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
		if (dbl) DistLoop<double>(base, arr, first, n, c0, c1, c2, cur, best, cc, xx, l2);
		else DistLoop<float>(base, arr, first, n, c0, c1, c2, cur, best, cc, xx, l2);
		for (int c = 0; c < 3; c++) X86_MEM32(kCur + 4u * c) = cur[c];
		X86_MEM32(slot) = best;
		ctx.fsw = uint16_t((ctx.fsw & ~0x4500) | cc);
		ctx.st[(ctx.top + 6) & 7] = xx;
		ctx.st[(ctx.top + 7) & 7] = l2;
		ctx.eax = uint32_t(n);
		ctx.edi = uint32_t(n);
		ctx.ecx = kCur;
		ctx.edx = kMax;
	}
loc_002FC67D:
	// 002FC67D fld dword ptr [esp+0x20]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x20u); x87t = ctx.top; x87f = (ctx.fcw & 0x300) != 0; double v = (double)X86_MEMF32(ea); x87r7 = v;  }
	// 002FC681 fsqrt
	{ x87r7 = (x87f ? (std::sqrt(x87r7)) : (double)(float)(std::sqrt(x87r7))); }
	// 002FC683 fstp dword ptr [esp+0x10]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x10u); X86_MEMF32(ea) = (float)x87r7; }
	// 002FC687 mov ecx, dword ptr [esp+0x10]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x10u); ctx.ecx = (uint32_t)(X86_MEM32(ea)); }
	// 002FC68B push ecx
	{ uint32_t v = (uint32_t)(ctx.ecx); X86_PUSH32(v); }
	// 002FC68C lea ecx, [esp+0x24]
	ctx.ecx = (uint32_t)((uint32_t)(ctx.esp + 0x24u));
	ctx.st[(x87t + 7) & 7] = x87r7; 
	// 002FC690 call 0xE3300
	X86_PUSH32(0x2FC695u); sub_000E3300(ctx, base);
	// 002FC695 mov dx, word ptr [esp+0x20]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x20u); ctx.edx = (ctx.edx & 0xFFFF0000u) | (uint16_t)(X86_MEM16(ea)); }
	// 002FC69A lea esi, [ebx+0x6]
	ctx.esi = (uint32_t)((uint32_t)(ctx.ebx + 0x6u));
	// 002FC69D mov ecx, esi
	{ ctx.ecx = (uint32_t)(ctx.esi); }
	// 002FC69F mov word ptr [esi], dx
	{ uint32_t ea = (uint32_t)(ctx.esi); X86_MEM16(ea) = (uint16_t)(((uint16_t)ctx.edx)); }
	// 002FC6A2 call 0xE3390
	X86_PUSH32(0x2FC6A7u); sub_000E3390(ctx, base);
	// 002FC6A7 fcomp dword ptr [esp+0x10]
	{ uint32_t ea = (uint32_t)(ctx.esp + 0x10u); x87t = ctx.top; x87f = (ctx.fcw & 0x300) != 0; x87r0 = ctx.st[(x87t + 0) & 7]; x87_compare(ctx, x87r0, (double)X86_MEMF32(ea)); }
	// 002FC6AB pop edi
	{ uint32_t v = X86_MEM32(ctx.esp); ctx.esp += 4; ctx.edi = (uint32_t)(v); }
	// 002FC6AC pop ebx
	{ uint32_t v = X86_MEM32(ctx.esp); ctx.esp += 4; ctx.ebx = (uint32_t)(v); }
	// 002FC6AD fnstsw ax
	{ ctx.eax = (ctx.eax & 0xFFFF0000u) | (uint16_t)((ctx.fsw & ~0x3800) | (((x87t + 1) & 7) << 11)); }
	// 002FC6AF test ah, 0x5
	{ uint8_t a = (uint8_t)(((uint8_t)(ctx.eax >> 8))), b = (uint8_t)(0x5u); uint8_t r = (uint8_t)(a & b); ca = a; cb = b; cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 7) & 1; pf = X86_PARITY(r); }
	ctx.top = (x87t + 1) & 7; 
	// 002FC6B2 jp 0x2FC737
	if (pf) { goto loc_002FC737; }
	// 002FC6B8 xor ecx, ecx
	{ uint32_t a = (uint32_t)(ctx.ecx); uint32_t b = (uint32_t)(ctx.ecx); uint32_t r = (uint32_t)(a ^ b); ctx.ecx = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6BA mov cx, word ptr [esi]
	{ uint32_t ea = (uint32_t)(ctx.esi); ctx.ecx = (ctx.ecx & 0xFFFF0000u) | (uint16_t)(X86_MEM16(ea)); }
	// 002FC6BD mov eax, ecx
	{ ctx.eax = (uint32_t)(ctx.ecx); }
	// 002FC6BF shr eax, 0xA
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t c = (uint32_t)(0xAu) & 31; if (c) { uint32_t r = (uint32_t)((uint32_t)a >> c); cf = c <= 32 ? ((uint32_t)a >> (c - 1)) & 1 : 0; of = (uint32_t)(a >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); ctx.eax = (uint32_t)(r); } }
	// 002FC6C2 mov edx, ecx
	{ ctx.edx = (uint32_t)(ctx.ecx); }
	// 002FC6C4 and eax, 0x1F
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(0x1Fu); uint32_t r = (uint32_t)(a & b); ctx.eax = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6C7 and edx, 0x8000
	{ uint32_t a = (uint32_t)(ctx.edx); uint32_t b = (uint32_t)(0x8000u); uint32_t r = (uint32_t)(a & b); ctx.edx = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6CD sub eax, 0xF
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(0xFu); uint32_t r = (uint32_t)(a - b); ctx.eax = (uint32_t)(r); cf = a < b; of = (uint32_t)(((a ^ b) & (a ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6D0 test dx, dx
	{ uint16_t a = (uint16_t)(((uint16_t)ctx.edx)), b = (uint16_t)(((uint16_t)ctx.edx)); uint16_t r = (uint16_t)(a & b); ca = a; cb = b; cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 15) & 1; pf = X86_PARITY(r); }
	// 002FC6D3 jz 0x2FC70E
	if (((uint16_t)(ca & cb)) == 0) { goto loc_002FC70E; }
	// 002FC6D5 cmp eax, 0xF
	{ uint32_t a = (uint32_t)(ctx.eax), b = (uint32_t)(0xFu); uint32_t r = (uint32_t)(a - b); ca = a; cb = b; cf = a < b; of = (uint32_t)(((a ^ b) & (a ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6D8 jnl 0x2FC737
	if ((int32_t)ca >= (int32_t)cb) { goto loc_002FC737; }
	// 002FC6DA test ecx, 0x3FF
	{ uint32_t a = (uint32_t)(ctx.ecx), b = (uint32_t)(0x3FFu); uint32_t r = (uint32_t)(a & b); ca = a; cb = b; cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6E0 jz 0x2FC6ED
	if (((uint32_t)(ca & cb)) == 0) { goto loc_002FC6ED; }
	// 002FC6E2 dec ecx
	{ uint32_t a = (uint32_t)(ctx.ecx);  uint32_t r = (uint32_t)(a - 1); ctx.ecx = (uint32_t)(r); of = a == (uint32_t)(1u << 31); zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6E3 mov word ptr [esi], cx
	{ uint32_t ea = (uint32_t)(ctx.esi); X86_MEM16(ea) = (uint16_t)(((uint16_t)ctx.ecx)); }
	// 002FC6E6 pop esi
	{ uint32_t v = X86_MEM32(ctx.esp); ctx.esp += 4; ctx.esi = (uint32_t)(v); }
	// 002FC6E7 add esp, 0x10
	{ uint32_t a = (uint32_t)(ctx.esp); uint32_t b = (uint32_t)(0x10u); uint32_t r = (uint32_t)(a + b); ctx.esp = (uint32_t)(r); cf = r < a; of = (uint32_t)(((a ^ r) & (b ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6EA ret 0x4
	ctx.esp += 8; return;
loc_002FC6ED:
	// 002FC6ED dec eax
	{ uint32_t a = (uint32_t)(ctx.eax);  uint32_t r = (uint32_t)(a - 1); ctx.eax = (uint32_t)(r); of = a == (uint32_t)(1u << 31); zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6EE cmp eax, 0xFFFFFFF1
	{ uint32_t a = (uint32_t)(ctx.eax), b = (uint32_t)(0xFFFFFFF1u); uint32_t r = (uint32_t)(a - b); ca = a; cb = b; cf = a < b; of = (uint32_t)(((a ^ b) & (a ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6F1 mov ecx, 0x3FF
	{ ctx.ecx = (uint32_t)(0x3FFu); }
	// 002FC6F6 jnl 0x2FC6FA
	if ((int32_t)ca >= (int32_t)cb) { goto loc_002FC6FA; }
	// 002FC6F8 xor ecx, ecx
	{ uint32_t a = (uint32_t)(ctx.ecx); uint32_t b = (uint32_t)(ctx.ecx); uint32_t r = (uint32_t)(a ^ b); ctx.ecx = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
loc_002FC6FA:
	// 002FC6FA add eax, 0xF
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(0xFu); uint32_t r = (uint32_t)(a + b); ctx.eax = (uint32_t)(r); cf = r < a; of = (uint32_t)(((a ^ r) & (b ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC6FD shl eax, 0xA
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t c = (uint32_t)(0xAu) & 31; if (c) { uint32_t r = (uint32_t)((uint32_t)a << c); cf = c <= 32 ? ((uint32_t)a >> (32 - c)) & 1 : 0; of = ((uint32_t)(r >> 31) & 1) ^ cf; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); ctx.eax = (uint32_t)(r); } }
	// 002FC700 add eax, edx
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(ctx.edx); uint32_t r = (uint32_t)(a + b); ctx.eax = (uint32_t)(r); cf = r < a; of = (uint32_t)(((a ^ r) & (b ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC702 add eax, ecx
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(ctx.ecx); uint32_t r = (uint32_t)(a + b); ctx.eax = (uint32_t)(r); cf = r < a; of = (uint32_t)(((a ^ r) & (b ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC704 mov word ptr [esi], ax
	{ uint32_t ea = (uint32_t)(ctx.esi); X86_MEM16(ea) = (uint16_t)(((uint16_t)ctx.eax)); }
	// 002FC707 pop esi
	{ uint32_t v = X86_MEM32(ctx.esp); ctx.esp += 4; ctx.esi = (uint32_t)(v); }
	// 002FC708 add esp, 0x10
	{ uint32_t a = (uint32_t)(ctx.esp); uint32_t b = (uint32_t)(0x10u); uint32_t r = (uint32_t)(a + b); ctx.esp = (uint32_t)(r); cf = r < a; of = (uint32_t)(((a ^ r) & (b ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC70B ret 0x4
	ctx.esp += 8; return;
loc_002FC70E:
	// 002FC70E cmp eax, 0xF
	{ uint32_t a = (uint32_t)(ctx.eax), b = (uint32_t)(0xFu); uint32_t r = (uint32_t)(a - b); ca = a; cb = b; cf = a < b; of = (uint32_t)(((a ^ b) & (a ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC711 jnl 0x2FC737
	if ((int32_t)ca >= (int32_t)cb) { goto loc_002FC737; }
	// 002FC713 mov edx, ecx
	{ ctx.edx = (uint32_t)(ctx.ecx); }
	// 002FC715 and edx, 0x3FF
	{ uint32_t a = (uint32_t)(ctx.edx); uint32_t b = (uint32_t)(0x3FFu); uint32_t r = (uint32_t)(a & b); ctx.edx = (uint32_t)(r); cf = 0; of = 0; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC71B cmp edx, 0x3FF
	{ uint32_t a = (uint32_t)(ctx.edx), b = (uint32_t)(0x3FFu); uint32_t r = (uint32_t)(a - b); ca = a; cb = b; cf = a < b; of = (uint32_t)(((a ^ b) & (a ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC721 jz 0x2FC72E
	if ((uint32_t)ca == (uint32_t)cb) { goto loc_002FC72E; }
	// 002FC723 inc ecx
	{ uint32_t a = (uint32_t)(ctx.ecx);  uint32_t r = (uint32_t)(a + 1); ctx.ecx = (uint32_t)(r); of = r == (uint32_t)(1u << 31); zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC724 mov word ptr [esi], cx
	{ uint32_t ea = (uint32_t)(ctx.esi); X86_MEM16(ea) = (uint16_t)(((uint16_t)ctx.ecx)); }
	// 002FC727 pop esi
	{ uint32_t v = X86_MEM32(ctx.esp); ctx.esp += 4; ctx.esi = (uint32_t)(v); }
	// 002FC728 add esp, 0x10
	{ uint32_t a = (uint32_t)(ctx.esp); uint32_t b = (uint32_t)(0x10u); uint32_t r = (uint32_t)(a + b); ctx.esp = (uint32_t)(r); cf = r < a; of = (uint32_t)(((a ^ r) & (b ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC72B ret 0x4
	ctx.esp += 8; return;
loc_002FC72E:
	// 002FC72E add eax, 0x10
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t b = (uint32_t)(0x10u); uint32_t r = (uint32_t)(a + b); ctx.eax = (uint32_t)(r); cf = r < a; of = (uint32_t)(((a ^ r) & (b ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC731 shl eax, 0xA
	{ uint32_t a = (uint32_t)(ctx.eax); uint32_t c = (uint32_t)(0xAu) & 31; if (c) { uint32_t r = (uint32_t)((uint32_t)a << c); cf = c <= 32 ? ((uint32_t)a >> (32 - c)) & 1 : 0; of = ((uint32_t)(r >> 31) & 1) ^ cf; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); ctx.eax = (uint32_t)(r); } }
	// 002FC734 mov word ptr [esi], ax
	{ uint32_t ea = (uint32_t)(ctx.esi); X86_MEM16(ea) = (uint16_t)(((uint16_t)ctx.eax)); }
loc_002FC737:
	// 002FC737 pop esi
	{ uint32_t v = X86_MEM32(ctx.esp); ctx.esp += 4; ctx.esi = (uint32_t)(v); }
	// 002FC738 add esp, 0x10
	{ uint32_t a = (uint32_t)(ctx.esp); uint32_t b = (uint32_t)(0x10u); uint32_t r = (uint32_t)(a + b); ctx.esp = (uint32_t)(r); cf = r < a; of = (uint32_t)(((a ^ r) & (b ^ r)) >> 31) & 1; zf = r == 0; sf = (uint32_t)(r >> 31) & 1; pf = X86_PARITY(r); }
	// 002FC73B ret 0x4
	ctx.esp += 8; return;
}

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
