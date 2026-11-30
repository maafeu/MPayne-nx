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

#if defined(__aarch64__)
#include <arm_neon.h>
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
extern std::atomic<bool> g_native_skin2;                  // native_math.cpp: LoopN (ab_target "skin2")
extern std::atomic<bool> g_native_skinv;                  // native_math.cpp: LoopV (ab_target "skinv": off in B)
extern std::atomic<bool> g_native_skinv2;                 // native_math.cpp: LoopV2 (ab_target "skinv2": LoopV in B)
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
        r.fsw_cc = std::isnan(a) ? 0x4500 : a > 0.0 ? 0 : a < 0.0 ? 0x0100 : 0x4000;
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

#if defined(__aarch64__)
// MPayne-nx (2026-11-28, evening): LoopT<float> with each vector's three components in the lanes of one register. The
// bone matrix is four rows of three floats (m+0, +12, +24 and the translation at +36), so lane j of
// ((v0 * row0 + v1 * row1) + v2 * row2) + row3 is LoopT's component j operation for operation: each multiply and add
// on its own (fp-contract off above, no fused multiply-add), the same operands in each (an IEEE product and sum do not
// depend on the operands' order), and AArch64's vector unit rounds and treats denormals and NaNs as the scalar one
// does under the same FPCR. Lane 3 carries the next row's first float and is never used. Row 3 is read as 9, 10, 11,
// 11 so nothing past the matrix is read. A third of the float operations and the loads: in the profile of 0.1.25
// (prof_133) the loop was the game thread's first routine, 3.6 %. ab_target "skinv": the B halves run LoopT
void LoopV(uint8_t* base, uint32_t a2, uint32_t a4, uint32_t infl, int32_t count, uint8_t* out, Result& r) {
    const uint32_t pos_arr = X86_MEM32(a2 + 0x28), nrm_arr = X86_MEM32(a2 + 0x2C), uv_arr = X86_MEM32(a2 + 0x38);
    const uint32_t bones = X86_MEM32(a4 + 4);
    for (int32_t v = 0; v < count; v++) {
        float32x4_t P = vdupq_n_f32(0.0f), N = vdupq_n_f32(0.0f), last = vdupq_n_f32(0.0f);
        for (uint32_t k = 0; k < infl; k++) {
            const uint32_t wbits = X86_MEM32(X86_MEM32(a2 + 0x48 + 4 * k) + uint32_t(v) * 4);
            const uint32_t m = X86_MEM32(bones + (wbits & 0xFF) * 4);
            const float s = Flt(wbits);
            r.weight = wbits;
            const float* M = reinterpret_cast<const float*>(base + m);
            const float32x4_t r0 = vld1q_f32(M), r1 = vld1q_f32(M + 3), r2 = vld1q_f32(M + 6);
            const float32x4_t r3 = vcombine_f32(vld1_f32(M + 9), vld1_dup_f32(M + 11));
            // the position, 0x117E0 (v * M + t), 0x11860 (*= s), 0x11891 (the sum += it)
            const float* p = reinterpret_cast<const float*>(base + pos_arr + uint32_t(v) * 12);
            float32x4_t t = vmulq_n_f32(r0, p[0]);
            t = vaddq_f32(t, vmulq_n_f32(r1, p[1]));
            t = vaddq_f32(t, vmulq_n_f32(r2, p[2]));
            t = vaddq_f32(t, r3);
            t = vmulq_n_f32(t, s);
            P = vaddq_f32(P, t);
            // the normal, 0x11770 (v * M), *= s, += it
            const float* q = reinterpret_cast<const float*>(base + nrm_arr + uint32_t(v) * 12);
            float32x4_t n = vmulq_n_f32(r0, q[0]);
            n = vaddq_f32(n, vmulq_n_f32(r1, q[1]));
            n = vaddq_f32(n, vmulq_n_f32(r2, q[2]));
            n = vmulq_n_f32(n, s);
            N = vaddq_f32(N, n);
            last = n;
        }
        if (infl) {
            r.tmp[0] = Bits(vgetq_lane_f32(last, 0));
            r.tmp[1] = Bits(vgetq_lane_f32(last, 1));
            r.tmp[2] = Bits(vgetq_lane_f32(last, 2));
        }
        const float nx = vgetq_lane_f32(N, 0), ny = vgetq_lane_f32(N, 1), nz = vgetq_lane_f32(N, 2);
        // 0x2E8ABA: the squared length, z first, stored as a float (LoopT's)
        const float zz = nz * nz, yy = ny * ny;
        const float len2 = (zz + yy) + nx * nx;
        r.len2 = Bits(len2);
        const double a = double(len2);
        r.fsw_cc = std::isnan(a) ? 0x4500 : a > 0.0 ? 0 : a < 0.0 ? 0x0100 : 0x4000;
        r.tested = true;
        float inv;
        if (r.fsw_cc == 0x4000) {
            inv = 0.0f;
        } else {
            const uint32_t xb = r.len2;
            const uint32_t t = uint32_t(base[kRsqrtTable + ((xb >> 16) & 0xFF)]);
            inv = float(double(Flt((((0xBE7FFFFFu - xb) >> 1) & 0xFF800000u) | (t << 15))));
        }
        const float32x4_t Nn = vmulq_n_f32(N, inv);
        uint8_t* o = out + size_t(v) * 32;
        const uint32_t w[6] = {Bits(vgetq_lane_f32(P, 0)),  Bits(vgetq_lane_f32(P, 1)),  Bits(vgetq_lane_f32(P, 2)),
                               Bits(vgetq_lane_f32(Nn, 0)), Bits(vgetq_lane_f32(Nn, 1)), Bits(vgetq_lane_f32(Nn, 2))};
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

// MPayne-nx (2026-11-30, series a23): LoopV two vertices a pass. In the console profile of 0.1.32 (prof_229) LoopV
// waited on each influence's chain (the weight word, the bone's matrix pointer, the matrix rows: 21 % of its samples on
// the add after the last row's load) with one vertex finished before the next began. Here each influence of vertex v
// and of v + 1 is done side by side, so the two chains overlap in the code itself; the weights' array pointers are read
// once (as LoopN does). Each vertex's operations are LoopV's (VInfl and VTail are its body), in the same order; what is
// left besides the vertices (the temporaries, the weight, the squared length, the condition bits) is the last vertex's,
// since the two tails run in order. Both vertices' inputs are read before either is written: the output buffer is
// never one of the inputs. ab_target "skinv2": the B halves run LoopV
struct VAcc {
    float32x4_t P, N, last;
    uint32_t w;
};

[[gnu::always_inline]] inline void VInfl(uint8_t* base, uint32_t bones, uint32_t pos_arr, uint32_t nrm_arr,
                                         uint32_t wbits, uint32_t v, VAcc& a) {
    const uint32_t m = X86_MEM32(bones + (wbits & 0xFF) * 4);
    const float s = Flt(wbits);
    a.w = wbits;
    const float* M = reinterpret_cast<const float*>(base + m);
    const float32x4_t r0 = vld1q_f32(M), r1 = vld1q_f32(M + 3), r2 = vld1q_f32(M + 6);
    const float32x4_t r3 = vcombine_f32(vld1_f32(M + 9), vld1_dup_f32(M + 11));
    const float* p = reinterpret_cast<const float*>(base + pos_arr + v * 12);
    float32x4_t t = vmulq_n_f32(r0, p[0]);
    t = vaddq_f32(t, vmulq_n_f32(r1, p[1]));
    t = vaddq_f32(t, vmulq_n_f32(r2, p[2]));
    t = vaddq_f32(t, r3);
    t = vmulq_n_f32(t, s);
    a.P = vaddq_f32(a.P, t);
    const float* q = reinterpret_cast<const float*>(base + nrm_arr + v * 12);
    float32x4_t n = vmulq_n_f32(r0, q[0]);
    n = vaddq_f32(n, vmulq_n_f32(r1, q[1]));
    n = vaddq_f32(n, vmulq_n_f32(r2, q[2]));
    n = vmulq_n_f32(n, s);
    a.N = vaddq_f32(a.N, n);
    a.last = n;
}

[[gnu::always_inline]] inline void VTail(uint8_t* base, uint32_t infl, uint32_t uv_arr, uint32_t v, const VAcc& a,
                                         uint8_t* out, Result& r) {
    if (infl) {
        r.weight = a.w;
        r.tmp[0] = Bits(vgetq_lane_f32(a.last, 0));
        r.tmp[1] = Bits(vgetq_lane_f32(a.last, 1));
        r.tmp[2] = Bits(vgetq_lane_f32(a.last, 2));
    }
    const float nx = vgetq_lane_f32(a.N, 0), ny = vgetq_lane_f32(a.N, 1), nz = vgetq_lane_f32(a.N, 2);
    const float zz = nz * nz, yy = ny * ny;
    const float len2 = (zz + yy) + nx * nx;
    r.len2 = Bits(len2);
    const double d = double(len2);
    r.fsw_cc = std::isnan(d) ? 0x4500 : d > 0.0 ? 0 : d < 0.0 ? 0x0100 : 0x4000;
    r.tested = true;
    float inv;
    if (r.fsw_cc == 0x4000) {
        inv = 0.0f;
    } else {
        const uint32_t xb = r.len2;
        const uint32_t t = uint32_t(base[kRsqrtTable + ((xb >> 16) & 0xFF)]);
        inv = float(double(Flt((((0xBE7FFFFFu - xb) >> 1) & 0xFF800000u) | (t << 15))));
    }
    const float32x4_t Nn = vmulq_n_f32(a.N, inv);
    uint8_t* o = out + size_t(v) * 32;
    const uint32_t w[6] = {Bits(vgetq_lane_f32(a.P, 0)), Bits(vgetq_lane_f32(a.P, 1)), Bits(vgetq_lane_f32(a.P, 2)),
                           Bits(vgetq_lane_f32(Nn, 0)),  Bits(vgetq_lane_f32(Nn, 1)),  Bits(vgetq_lane_f32(Nn, 2))};
    std::memcpy(o, w, 24);
    std::memcpy(o + 24, base + uv_arr + v * 8, 8);
    r.pos[0] = w[0];
    r.pos[1] = w[1];
    r.pos[2] = w[2];
    r.nrm[0] = w[3];
    r.nrm[1] = w[4];
    r.nrm[2] = w[5];
}

void LoopV2(uint8_t* base, uint32_t a2, uint32_t a4, uint32_t infl, int32_t count, uint8_t* out, Result& r) {
    if (infl > 8) return LoopV(base, a2, a4, infl, count, out, r);
    const uint32_t pos_arr = X86_MEM32(a2 + 0x28), nrm_arr = X86_MEM32(a2 + 0x2C), uv_arr = X86_MEM32(a2 + 0x38);
    const uint32_t bones = X86_MEM32(a4 + 4);
    uint32_t wp[8];
    for (uint32_t k = 0; k < infl; k++) wp[k] = X86_MEM32(a2 + 0x48 + 4 * k);
    const float32x4_t z = vdupq_n_f32(0.0f);
    int32_t v = 0;
    for (; v + 1 < count; v += 2) {
        const uint32_t v0 = uint32_t(v), v1 = uint32_t(v + 1);
        VAcc a{z, z, z, 0}, b{z, z, z, 0};
        for (uint32_t k = 0; k < infl; k++) {
            const uint32_t wa = X86_MEM32(wp[k] + v0 * 4), wb = X86_MEM32(wp[k] + v1 * 4);
            VInfl(base, bones, pos_arr, nrm_arr, wa, v0, a);
            VInfl(base, bones, pos_arr, nrm_arr, wb, v1, b);
        }
        VTail(base, infl, uv_arr, v0, a, out, r);
        VTail(base, infl, uv_arr, v1, b, out, r);
    }
    if (v < count) {
        VAcc a{z, z, z, 0};
        for (uint32_t k = 0; k < infl; k++)
            VInfl(base, bones, pos_arr, nrm_arr, X86_MEM32(wp[k] + uint32_t(v) * 4), uint32_t(v), a);
        VTail(base, infl, uv_arr, uint32_t(v), a, out, r);
    }
}
#endif

// MPayne-nx (2026-11-28): the loop for a fixed influence count, two vertices a pass. In the console profile of 0.1.24
// (prof_120) LoopT<float> waited on each vertex's chain of dependent operations (a quarter of its samples on the zero
// test of the squared length, which waits for all that comes before it): one vertex is some 170 instructions, more
// than the core looks ahead, so one vertex's chain hardly overlapped the next one's. Here every statement is made for
// two vertices side by side (the lanes), which interleaves the two chains in the code itself; the influence loop is
// unrolled (INFL fixed), the weights' arrays read once, and the zero test is a select instead of a branch (the table's
// value is read for every vertex: an index of 0-255, always inside the table). Each vertex's operations are LoopT's,
// in the same order and with the same rounding; what is left besides the vertices (the temporaries, the weight, the
// squared length, the condition bits) is the last vertex's. An odd count's last vertex is a pass of one lane.
// On the console it lost: 21.44 ms a frame against LoopT's 21.37 (series a1, run A4, Docks B-1 at 1020 MHz), so it
// is off; ab_target "skin2" runs it in B halves (LoopT in A halves).
struct Last {
    uint32_t tmp[3], pos[3], nrm[3], weight, len2;
    uint16_t cc;
};

template <typename T, uint32_t INFL, int N>
[[gnu::always_inline]] inline void Lanes(uint8_t* base, const uint32_t* wp, uint32_t bones, uint32_t pos_arr,
                                         uint32_t nrm_arr, uint32_t uv_arr, uint32_t v0, uint8_t* out, Last& last) {
    float px[N], py[N], pz[N], nx[N], ny[N], nz[N], tx[N], ty[N], tz[N];
    uint32_t wb[N];
    for (int j = 0; j < N; j++) px[j] = py[j] = pz[j] = nx[j] = ny[j] = nz[j] = 0.0f;
#pragma GCC unroll 8
    for (uint32_t k = 0; k < INFL; k++) {
        uint32_t m[N];
        T s[N], a0[N], a1[N], a2[N], x[N], y[N], z[N];
        for (int j = 0; j < N; j++) {
            wb[j] = X86_MEM32(wp[k] + (v0 + uint32_t(j)) * 4);
            m[j] = X86_MEM32(bones + (wb[j] & 0xFF) * 4);
            s[j] = T(Flt(wb[j]));
        }
        // the position, 0x117E0: v * M + t; 0x11860: *= s; 0x11891: the sum += it
        for (int j = 0; j < N; j++) {
            const uint32_t p = pos_arr + (v0 + uint32_t(j)) * 12;
            a0[j] = T(X86_MEMF32(p));
            a1[j] = T(X86_MEMF32(p + 4));
            a2[j] = T(X86_MEMF32(p + 8));
        }
        for (int j = 0; j < N; j++) {
            const uint32_t b = m[j];
            x[j] = (a0[j] * T(X86_MEMF32(b)) + a1[j] * T(X86_MEMF32(b + 12))) + a2[j] * T(X86_MEMF32(b + 24));
            y[j] = (a0[j] * T(X86_MEMF32(b + 4)) + a1[j] * T(X86_MEMF32(b + 16))) + a2[j] * T(X86_MEMF32(b + 28));
            z[j] = (a0[j] * T(X86_MEMF32(b + 8)) + a1[j] * T(X86_MEMF32(b + 20))) + a2[j] * T(X86_MEMF32(b + 32));
        }
        for (int j = 0; j < N; j++) {
            const uint32_t b = m[j];
            tx[j] = float(x[j] + T(X86_MEMF32(b + 36)));
            ty[j] = float(y[j] + T(X86_MEMF32(b + 40)));
            tz[j] = float(z[j] + T(X86_MEMF32(b + 44)));
        }
        for (int j = 0; j < N; j++) {
            tx[j] = float(s[j] * T(tx[j]));
            ty[j] = float(s[j] * T(ty[j]));
            tz[j] = float(s[j] * T(tz[j]));
            px[j] = float(T(px[j]) + T(tx[j]));
            py[j] = float(T(py[j]) + T(ty[j]));
            pz[j] = float(T(pz[j]) + T(tz[j]));
        }
        // the normal, 0x11770: v * M; *= s; the sum += it
        for (int j = 0; j < N; j++) {
            const uint32_t p = nrm_arr + (v0 + uint32_t(j)) * 12;
            a0[j] = T(X86_MEMF32(p));
            a1[j] = T(X86_MEMF32(p + 4));
            a2[j] = T(X86_MEMF32(p + 8));
        }
        for (int j = 0; j < N; j++) {
            const uint32_t b = m[j];
            x[j] = (a0[j] * T(X86_MEMF32(b)) + a1[j] * T(X86_MEMF32(b + 12))) + a2[j] * T(X86_MEMF32(b + 24));
            y[j] = (a0[j] * T(X86_MEMF32(b + 4)) + a1[j] * T(X86_MEMF32(b + 16))) + a2[j] * T(X86_MEMF32(b + 28));
            z[j] = (a0[j] * T(X86_MEMF32(b + 8)) + a1[j] * T(X86_MEMF32(b + 20))) + a2[j] * T(X86_MEMF32(b + 32));
        }
        for (int j = 0; j < N; j++) {
            tx[j] = float(s[j] * T(float(x[j])));
            ty[j] = float(s[j] * T(float(y[j])));
            tz[j] = float(s[j] * T(float(z[j])));
            nx[j] = float(T(nx[j]) + T(tx[j]));
            ny[j] = float(T(ny[j]) + T(ty[j]));
            nz[j] = float(T(nz[j]) + T(tz[j]));
        }
    }
    // 0x2E8ABA: the squared length, z first, stored as a float; 0xCC5D0: 0 for 0, else the table's inverse square
    // root, its fcomp's condition bits (C0, C2, C3 as x87_compare makes them); 0x11860: the normal *= it
    float len2[N], inv[N];
    uint16_t cc[N];
    for (int j = 0; j < N; j++) {
        const T zz = T(nz[j]) * T(nz[j]), yy = T(ny[j]) * T(ny[j]);
        len2[j] = float((zz + yy) + T(nx[j]) * T(nx[j]));
    }
    for (int j = 0; j < N; j++) {
        const double a = double(len2[j]);
        cc[j] = uint16_t((uint32_t(!__builtin_isgreaterequal(a, 0.0)) << 8) |
                         (uint32_t(__builtin_isunordered(a, 0.0)) << 10) |
                         (uint32_t(!__builtin_islessgreater(a, 0.0)) << 14));
        const uint32_t xb = Bits(len2[j]);
        const uint32_t t = uint32_t(base[kRsqrtTable + ((xb >> 16) & 0xFF)]);
        const float tab = float(double(Flt((((0xBE7FFFFFu - xb) >> 1) & 0xFF800000u) | (t << 15))));
        inv[j] = a == 0.0 ? 0.0f : tab;
    }
    for (int j = 0; j < N; j++) {
        const T si = T(inv[j]);
        nx[j] = float(si * T(nx[j]));
        ny[j] = float(si * T(ny[j]));
        nz[j] = float(si * T(nz[j]));
    }
    // the vertices: position, normal, the texture coordinate pair
    for (int j = 0; j < N; j++) {
        uint8_t* o = out + size_t(v0 + uint32_t(j)) * 32;
        const uint32_t w[6] = {Bits(px[j]), Bits(py[j]), Bits(pz[j]), Bits(nx[j]), Bits(ny[j]), Bits(nz[j])};
        std::memcpy(o, w, 24);
        std::memcpy(o + 24, base + uv_arr + (v0 + uint32_t(j)) * 8, 8);
    }
    constexpr int L = N - 1;
    last.tmp[0] = Bits(tx[L]);
    last.tmp[1] = Bits(ty[L]);
    last.tmp[2] = Bits(tz[L]);
    last.pos[0] = Bits(px[L]);
    last.pos[1] = Bits(py[L]);
    last.pos[2] = Bits(pz[L]);
    last.nrm[0] = Bits(nx[L]);
    last.nrm[1] = Bits(ny[L]);
    last.nrm[2] = Bits(nz[L]);
    last.weight = wb[L];
    last.len2 = Bits(len2[L]);
    last.cc = cc[L];
}

template <typename T, uint32_t INFL>
void LoopN(uint8_t* base, uint32_t a2, uint32_t a4, int32_t count, uint8_t* out, Result& r) {
    const uint32_t pos_arr = X86_MEM32(a2 + 0x28), nrm_arr = X86_MEM32(a2 + 0x2C), uv_arr = X86_MEM32(a2 + 0x38);
    const uint32_t bones = X86_MEM32(a4 + 4);
    uint32_t wp[INFL];
    for (uint32_t k = 0; k < INFL; k++) wp[k] = X86_MEM32(a2 + 0x48 + 4 * k);
    Last last{};
    int32_t v = 0;
    for (; v + 1 < count; v += 2) Lanes<T, INFL, 2>(base, wp, bones, pos_arr, nrm_arr, uv_arr, uint32_t(v), out, last);
    if (v < count) Lanes<T, INFL, 1>(base, wp, bones, pos_arr, nrm_arr, uv_arr, uint32_t(v), out, last);
    for (int i = 0; i < 3; i++) {
        r.tmp[i] = last.tmp[i];
        r.pos[i] = last.pos[i];
        r.nrm[i] = last.nrm[i];
    }
    r.weight = last.weight;
    r.len2 = last.len2;
    r.fsw_cc = last.cc;
    r.tested = true;
}

template <typename T>
bool LoopFixed(uint8_t* base, uint32_t a2, uint32_t a4, uint32_t infl, int32_t count, uint8_t* out, Result& r) {
    switch (infl) {
        case 1: LoopN<T, 1>(base, a2, a4, count, out, r); return true;
        case 2: LoopN<T, 2>(base, a2, a4, count, out, r); return true;
        case 3: LoopN<T, 3>(base, a2, a4, count, out, r); return true;
        case 4: LoopN<T, 4>(base, a2, a4, count, out, r); return true;
        default: return false;
    }
}

void Loop(uint8_t* base, uint32_t a2, uint32_t a4, uint32_t infl, int32_t count, uint8_t* out, bool dbl, Result& r) {
    if (count > 0 && game::g_native_skin2.load(std::memory_order_relaxed)) {
        if (dbl ? LoopFixed<double>(base, a2, a4, infl, count, out, r)
                : LoopFixed<float>(base, a2, a4, infl, count, out, r))
            return;
    }
#if defined(__aarch64__)
    if (!dbl && game::g_native_skinv.load(std::memory_order_relaxed)) {
        if (game::g_native_skinv2.load(std::memory_order_relaxed)) LoopV2(base, a2, a4, infl, count, out, r);
        else LoopV(base, a2, a4, infl, count, out, r);
        return;
    }
#endif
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
