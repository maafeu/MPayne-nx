// The Vulkan backend on a thread of its own. The title's render thread records each call with what the console
// takes at call time (state changes, resource headers, indices, rects) and goes on; vertex, texture and surface memory
// are read when the draw runs, as the console's GPU reads them after the call returns. The XDK's fences, busy checks
// and locks wait for that.
#if defined(__aarch64__)
#include <arm_neon.h>
#include <pthread.h>
#else
#include <emmintrin.h>  // the PC build (host-pc)
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "app/app.h"
#include "common/options.h"
#include "core/diag.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace gpu {

namespace {

// commands handed over at once, so the render thread keeps close behind and a wait is short
constexpr uint32_t kBatchCommands = 64;

// resource headers the render thread reads: common, data, lock, format, size
constexpr uint32_t kHeaderBytes = 20;
constexpr uint32_t kHeaderSlot = 32;
constexpr uint32_t kHeaderRing = 1u << 20;  // guest memory for header copies; a copy is renewed after half a ring

enum class WaitFor : uint8_t { ReadBack, Resource, Fence, Flush, Copy, Frame, Count };

enum class Op : uint8_t { State, Draw, Clear, Copy, Present, Sync, RecordLate, Flush, Gamma, ClearReport, GetReport, Overlay };

struct Cmd {
    Op op;
    uint32_t a = 0;
    uint32_t b = 0;
    uint32_t c = 0;
    uint32_t d = 0;
    float f = 0;
    // data and size: bytes in Batch::bytes
    uint32_t data = 0;
    uint32_t size = 0;
    // index in Batch::vs / ps: the shader changed
    int32_t vs = -1;
    int32_t ps = -1;
    Surface s1;
    Surface s2;
};

struct Batch {
    uint64_t id = 0;
    std::vector<Cmd> cmds;
    std::vector<uint8_t> bytes;
    std::vector<std::shared_ptr<VertexShader>> vs;
    std::vector<std::shared_ptr<PixelShader>> ps;
};

// the plain data in State, around its shader pointers and the resource headers (sent as copies); of the transforms only
// view, projection, texture and world are drawn with, of the simple render states only those native/vulkan.cpp and
// MakePixelKey read: alpha test to depth offset, the combiner constants and the final combiner constants
struct Range {
    size_t off;
    size_t len;
};
size_t At(const State& s, const void* p) {
    return size_t(static_cast<const uint8_t*>(p) - reinterpret_cast<const uint8_t*>(&s));
}
// bytes of the simple render states from method first to method last
size_t SimpleBytes(uint32_t first, uint32_t last) { return size_t(last - first) + sizeof(uint32_t); }
std::vector<Range> StateRanges() {
    static const State s;
    return {
        {At(s, &s.simple[kMAlphaTestEnable >> 2]), SimpleBytes(kMAlphaTestEnable, kMDepthOffset)},
        {At(s, &s.simple[kMPsConstant0 >> 2]), SimpleBytes(kMPsConstant0, kMPsAlphaOutputs - 4)},
        {At(s, &s.simple[kMPsFinalConstant0 >> 2]), SimpleBytes(kMPsFinalConstant0, kMPsFinalConstant1)},
        {At(s, &s.rs), At(s, &s.textures) - At(s, &s.rs)},
        {At(s, &s.index_buffer), At(s, &s.vs) - At(s, &s.index_buffer)},
        // MP2-nx: the vertex shader constants (3 KB) are ranges_[kVscRange], skipped while vsc_gen has not moved
        {At(s, &s.vsc), sizeof(s.vsc)},
        {At(s, &s.vsc_gen), At(s, &s.rt) - At(s, &s.vsc_gen)},
        {At(s, &s.scissor_count), At(s, &s.transforms) - At(s, &s.scissor_count)},
        {At(s, &s.transforms[2]), 2 * sizeof(s.transforms[0])},
        {At(s, &s.transforms[16]), 4 * sizeof(s.transforms[0])},
        {At(s, &s.transforms[256]), sizeof(s.transforms[0])},
        {At(s, &s.material), sizeof(State) - At(s, &s.material)},
    };
}

constexpr size_t kVscRange = 5;  // StateRanges()'s vertex shader constants
// MPayne-nx: the State::dirty group of each of StateRanges() (gpu/state.h); the constants go by vsc_gen instead
constexpr uint32_t kRangeDirty[] = {kDirtySimple, kDirtySimple, kDirtySimple, kDirtyRsTss, kDirtyBuffers, 0,
                                    kDirtyPsc,    kDirtyScissors, kDirtyView, kDirtyTexXf, kDirtyWorld, kDirtyLights};

// equal bytes, 16 at a time: most of the state is compared on every draw
bool Same(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t i = 0;
#if defined(__aarch64__)
    uint8x16_t diff = vdupq_n_u8(0);
    for (; i + 16 <= n; i += 16) diff = vorrq_u8(diff, veorq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
    if (vmaxvq_u8(diff)) return false;
#else
    __m128i diff = _mm_setzero_si128();
    for (; i + 16 <= n; i += 16)
        diff = _mm_or_si128(diff, _mm_xor_si128(_mm_loadu_si128((const __m128i*)(a + i)), _mm_loadu_si128((const __m128i*)(b + i))));
    if (_mm_movemask_epi8(_mm_cmpeq_epi8(diff, _mm_setzero_si128())) != 0xFFFF) return false;
#endif
    return i == n || !std::memcmp(a + i, b + i, n - i);
}

constexpr size_t kPiece = 64;  // bytes compared and sent at once

// equal 64 byte pieces, the scan over the state on every draw
bool SamePiece(const uint8_t* a, const uint8_t* b) {
#if defined(__aarch64__)
    uint8x16_t diff = vdupq_n_u8(0);
    for (size_t i = 0; i < kPiece; i += 16) diff = vorrq_u8(diff, veorq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
    return vmaxvq_u8(diff) == 0;
#else
    return std::memcmp(a, b, kPiece) == 0;
#endif
}

using Clock = std::chrono::steady_clock;
uint64_t Ns(Clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count());
}

// a polling loop's pause: the core's own hint that the thread spins (Wait)
inline void Relax() {
#if defined(__aarch64__)
    __asm__ volatile("yield");
#else
    _mm_pause();
#endif
}

class Threaded final : public Backend {
public:
    explicit Threaded(std::unique_ptr<Backend> inner) : inner_(std::move(inner)), ranges_(StateRanges()) {
        if (ranges_.size() != std::size(kRangeDirty)) std::abort();  // a range without its group
        ring_ = mem::AllocSystem(kHeaderRing, 64);
        cur_ = NewBatch();
        std::thread([this] { Run(); }).detach();
    }
    ~Threaded() override {
        {
            std::lock_guard lock(m_);
            stop_ = true;
        }
        cv_.notify_all();
        std::unique_lock lock(m_);
        // at exit the worker may be gone mid-batch: then the inner backend is left, not freed under it
        if (!done_cv_.wait_for(lock, std::chrono::milliseconds(500), [&] { return exited_; })) (void)inner_.release();
    }

    bool Init(uint32_t width, uint32_t height) override { return inner_->Init(width, height); }

    void Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) override {
        auto t = Clock::now();
        SendState(s);
        Cmd c{Op::Draw};
        c.a = prim;
        c.b = start;
        c.c = count;
        if (indices) {
            c.d = 1;
            c.data = Put(indices, size_t(count) * 2);
        }
        cur_->cmds.push_back(c);
        for (uint32_t tex : s.textures) Use(tex);
        for (uint32_t pal : s.palettes) Use(pal);
        bool hot = false;
        for (const auto& st : s.streams) {
            Use(st.vb);
            hot = hot || (st.vb && Hot(st.vb));
        }
        Use(s.rt.header);
        Use(s.zs.header);
        Written(s.rt);
        // MPayne-nx (2026-11-28): a draw that reads a vertex buffer the title locks again soon after (one that made a
        // lock wait for the batch not yet sent) goes to the render thread at once, so it runs while the title fills
        // the next vertices instead of after the lock asks for it (every one of Docks B-1's 5-8 resource waits a
        // frame was for the unsent batch, 0.54 ms a frame on the console). The same commands in the same order, sent
        // sooner. ab_target "esub": the B halves send only full batches, as before
        if (cur_->cmds.size() >= kBatchCommands || (hot && !(esub_ab_ && app::AbB()))) Submit();
        g_perf_capture_ns += Ns(t);
    }

    void Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color, float z,
               uint32_t stencil) override {
        auto t = Clock::now();
        SendState(s);
        Cmd c{Op::Clear};
        c.a = count;
        c.b = flags;
        c.c = color;
        c.d = stencil;
        c.f = z;
        if (count && rects) {
            c.data = Put(rects, size_t(count) * 16);
            c.size = count * 16;
        }
        cur_->cmds.push_back(c);
        Use(s.rt.header);
        Use(s.zs.header);
        if (flags & kClearTarget) Written(s.rt);
        g_perf_capture_ns += Ns(t);
    }

    // rects and points are taken now; the copy itself, CPU or GPU, runs in order like the console's
    void Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t src_rects,
              uint32_t dst_points) override {
        auto t = Clock::now();
        Cmd c{Op::Copy};
        c.a = count;
        c.b = count && src_rects ? Scratch(kernel::HostPtr(src_rects), count * 16) : 0;
        c.c = count && dst_points ? Scratch(kernel::HostPtr(dst_points), count * 8) : 0;
        c.s1 = src;
        c.s1.header = Header(src.header);
        c.s2 = dst;
        c.s2.header = Header(dst.header);
        cur_->cmds.push_back(c);
        Use(src.header);
        Use(dst.header);
        Written(dst);
        g_perf_capture_ns += Ns(t);
    }

    void Present(const Surface& front) override {
        // the switches read once a frame: this backend is made before the game's options are read
        const app::Settings& set = app::Get();
        ab_marks_ = set.ab_seconds && set.ab_target == "state";
        esub_ab_ = set.ab_seconds && set.ab_target == "esub";
        spin_ab_ = set.ab_seconds && set.ab_target == "wspin";
        if (game::Opt().test_shadow && !check_marks_)
            LOGI("render thread: the state's marks are checked against the whole state at every send");
        check_marks_ = game::Opt().test_shadow;
        auto t = Clock::now();
        Cmd c{Op::Present};
        c.s1 = front;
        c.s1.header = Header(front.header);
        cur_->cmds.push_back(c);
        Use(front.header);
        uint64_t id = Submit();
        g_perf_capture_ns += Ns(t);
        // the title records one frame while the one before it draws
        Wait(last_present_, WaitFor::Frame, nullptr);
        last_present_ = id;
    }

    void Sync(uint32_t data, uint32_t) override { ReadBack(data, false); }

    void SyncLate(uint32_t data) override {
        if (!inner_->DeliverLate(data)) {
            if (diag::Perf()) {
                LOG_FIRST(16, "render thread: no finished copy of %08X for a NOOVERWRITE lock, reading it back now", data);
            }
            written_.insert(data);
            ReadBack(data, true);
        }
        Cmd c{Op::RecordLate};
        c.a = data;
        cur_->cmds.push_back(c);
    }

    void Flush() override {
        cur_->cmds.push_back(Cmd{Op::Flush});
        Wait(Submit(), WaitFor::Flush, "flush");
    }

    void SetGamma(const uint8_t* ramp) override {
        Cmd c{Op::Gamma};
        c.data = Put(ramp, 768);
        cur_->cmds.push_back(c);
    }

    void SetOverlay(const uint8_t* bgra, uint32_t w, uint32_t h, const int32_t* rect) override {
        Cmd c{Op::Overlay};
        c.a = bgra ? w : 0;
        c.b = h;
        c.data = Put(reinterpret_cast<const uint8_t*>(rect), 16);
        if (bgra) Put(bgra, w * h * 4);  // right after the rectangle
        cur_->cmds.push_back(c);
    }

    void ClearReport() override { cur_->cmds.push_back(Cmd{Op::ClearReport}); }
    void GetReport(uint32_t report) override {
        Cmd c{Op::GetReport};
        c.a = report;
        cur_->cmds.push_back(c);
    }

    uint32_t Fence() override { return uint32_t(cur_->id); }
    bool FencePending(uint32_t fence) override { return fence > done_.load(); }
    void WaitFence(uint32_t fence) override { Wait(fence, WaitFor::Fence, "fence"); }
    bool Busy(uint32_t resource) override {
        auto it = last_use_.find(resource);
        return it != last_use_.end() && it->second > done_.load();
    }
    void WaitResource(uint32_t resource) override {
        auto it = last_use_.find(resource);
        if (it == last_use_.end()) return;
        // a vertex buffer locked while a draw of the unsent batch still reads it: hot from now on (Draw sends at once
        // after a draw that reads it)
        if (it->second >= cur_->id && it->second > done_.load() && (kernel::R32(resource) & 0x70000) == 0)
            MakeHot(resource);
        if (diag::Perf() && it->second > done_.load()) {
            ResWait& w = res_waits_[resource];
            w.n++;
            if (it->second >= cur_->id) w.in_cur++;
            w.behind += cur_->id - done_.load();
            const auto t = Clock::now();
            Wait(it->second, WaitFor::Resource, "resource");
            w.ns += Ns(t);
            LogResWaits();
            return;
        }
        Wait(it->second, WaitFor::Resource, "resource");
    }

    // every 10 s: the resources the title waited on most, with their common and data words (D3D resource +0, +4; a
    // vertex buffer's header is 12 bytes, so nothing past +8 is read: +16 crossed into an unmapped page on the PC)
    void LogResWaits() {
        if (Clock::now() - res_waits_t0_ < std::chrono::seconds(10)) return;
        res_waits_t0_ = Clock::now();
        std::vector<std::pair<uint32_t, ResWait>> v(res_waits_.begin(), res_waits_.end());
        res_waits_.clear();
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second.ns > b.second.ns; });
        uint64_t all = 0, n = 0;
        for (const auto& e : v) all += e.second.ns, n += e.second.n;
        LOGI("render thread: resource waits in 10 s: %llu, %.2f ms in all, %zu resources", (unsigned long long)n,
             all / 1e6, v.size());
        for (size_t i = 0; i < v.size() && i < 8; i++) {
            const uint32_t r = v[i].first;
            const ResWait& w = v[i].second;
            LOGI("render thread:   %08X (common %08X, data %08X): %u waits, %.2f ms, %u for the unsent batch, %.1f "
                 "batches behind", r, kernel::R32(r), kernel::R32(r + 4), w.n, w.ns / 1e6, w.in_cur,
                 double(w.behind) / std::max(w.n, 1u));
        }
    }

private:
    Batch* NewBatch() {
        Batch* b;
        {
            std::lock_guard lock(m_);
            if (free_.empty()) {
                b = new Batch;
            } else {
                b = free_.back();
                free_.pop_back();
            }
        }
        b->id = ++next_id_;
        return b;
    }

    uint32_t Put(const void* p, size_t n) {
        size_t at = (cur_->bytes.size() + 3) & ~size_t(3);
        cur_->bytes.resize(at + n);
        std::memcpy(cur_->bytes.data() + at, p, n);
        return uint32_t(at);
    }

    void ReadBack(uint32_t data, bool late) {
        // only surfaces the GPU wrote since the last read-back hold anything newer than guest memory
        if (!written_.erase(data)) return;
        (late ? g_perf_sync_late : g_perf_sync_block)++;
        if (diag::Perf() && logged_.insert(uint64_t(data) << 1 | (late ? 1 : 0)).second) {
            const char* why = late ? "a NOOVERWRITE lock without a finished copy" : "a lock / BlockOnResource";
            LOGI("render thread: read-back of %08X for %s", data, why);
        }
        Cmd c{Op::Sync};
        c.a = data;
        cur_->cmds.push_back(c);
        Wait(Submit(), WaitFor::ReadBack, "read-back");
    }

    // bytes the render thread reads through a guest address, in the header ring
    uint32_t Scratch(const void* p, uint32_t n) {
        uint32_t size = (n + kHeaderSlot - 1) & ~(kHeaderSlot - 1);
        if (ring_pos_ % kHeaderRing + size > kHeaderRing) ring_pos_ += kHeaderRing - ring_pos_ % kHeaderRing;
        uint32_t at = ring_ + uint32_t(ring_pos_ % kHeaderRing);
        ring_pos_ += size;
        std::memcpy(kernel::HostPtr(at), p, n);
        return at;
    }

    // A header as it is now. The console's push buffer takes a texture's format and address, and a surface's or vertex
    // buffer's address, when they are set; the title points the same header elsewhere before the GPU gets there.
    uint32_t Header(uint32_t header) {
        if (!header || !ring_) return header;
        // vertex buffer, index buffer and palette headers are 12 bytes: reading 20 can run off the end of the heap
        const uint32_t type = kernel::R32(header) & 0x70000;  // 0 vertex, 0x10000 index, 0x30000 palette
        uint8_t now[kHeaderBytes] = {};
        std::memcpy(now, kernel::HostPtr(header), type < 0x20000 || type == 0x30000 ? 12 : kHeaderBytes);
        Recent<HeaderCopy>& r = recent_headers_[(header >> 3) & 63];
        HeaderCopy& c = r.key == header ? *r.value : headers_[header];
        r = {header, &c};
        if (c.made && !std::memcmp(c.bytes, now, kHeaderBytes) && ring_pos_ - c.made < kHeaderRing / 2) return c.at;
        c.at = Scratch(now, kHeaderBytes);
        c.made = ring_pos_;
        std::memcpy(c.bytes, now, kHeaderBytes);
        return c.at;
    }

    // a field of the render thread's State, when it differs from what was sent
    void Delta(const void* field, const void* value, size_t n) {
        uint8_t* sent = reinterpret_cast<uint8_t*>(&sent_) + At(sent_, field);
        if (Same(sent, static_cast<const uint8_t*>(value), n)) return;
        std::memcpy(sent, value, n);
        uint32_t head[2] = {uint32_t(At(sent_, field)), uint32_t(n)};
        size_t at = cur_->bytes.size();
        cur_->bytes.resize(at + 8 + n);
        std::memcpy(cur_->bytes.data() + at, head, 8);
        std::memcpy(cur_->bytes.data() + at + 8, value, n);
    }

    // the pieces of a range that changed, the last one shorter when the range ends inside it
    void SendRange(const uint8_t* now, const Range& r) {
        const uint8_t* sent = reinterpret_cast<const uint8_t*>(&sent_);
        size_t off = r.off;
        size_t end = r.off + r.len;
        for (; off + kPiece <= end; off += kPiece) {
            if (!SamePiece(sent + off, now + off)) Delta(sent + off, now + off, kPiece);
        }
        if (off < end) Delta(sent + off, now + off, end - off);
    }

    // what changed since the last command, in 64 byte pieces
    void SendState(const State& s) {
        const uint8_t* now = reinterpret_cast<const uint8_t*>(&s);
        Cmd c{Op::State};
        size_t first = cur_->bytes.size();
        // MP2-nx: the D3D layer moves vsc_gen at every write to the constants (vsc_gen_tracked): unmoved since the last
        // send, they equal what the render thread has, and the 3 KB comparison is skipped (2026-11-23: the state scan
        // was most of the 1.4 ms a frame the hand-over cost the title's thread at level 27)
        // MPayne-nx: the B halves of an in-run A/B with ab_target "state" compare everything, as before 2026-11-28
        const bool track = !(ab_marks_ && app::AbB());
        const bool vsc_same =
            track && s.vsc_gen_tracked && sent_.vsc_gen_tracked && s.vsc_gen == sent_.vsc_gen && vsc_sent_;
        // moved with the written registers known (vsc_lo..vsc_hi, gpu/state.h): only those are compared; moved
        // without (a write the layer did not record): all 192, as before
        const bool vsc_span = track && !vsc_same && vsc_sent_ && s.vsc_gen_tracked && sent_.vsc_gen_tracked &&
                              s.vsc_lo <= s.vsc_hi && s.vsc_hi < s.vsc.size();
        // MPayne-nx: of the other ranges only the groups written since the last send (State::dirty), when the layer
        // marks every write and this is the state sent last time; else all of them
        const uint32_t dirty = track && s.dirty_tracked && &s == last_state_ ? s.dirty : kDirtyAll;
        for (size_t i = 0; i < ranges_.size(); i++) {
            if (i != kVscRange) {
                if (dirty & kRangeDirty[i]) SendRange(now, ranges_[i]);
            } else if (vsc_span) {
                SendRange(now, Range{At(s, &s.vsc[s.vsc_lo]), size_t(s.vsc_hi - s.vsc_lo + 1) * sizeof(s.vsc[0])});
            } else if (!vsc_same) {
                SendRange(now, ranges_[i]);
            }
        }
        // test_shadow: anything still unlike what was sent changed without its mark (or outside the constants' span);
        // logged and sent, so the picture stays right
        if (check_marks_) {
            for (size_t i = 0; i < ranges_.size(); i++) {
                const Range& r = ranges_[i];
                const uint8_t* sent = reinterpret_cast<const uint8_t*>(&sent_);
                if (Same(sent + r.off, now + r.off, r.len)) continue;
                mark_misses_++;
                LOG_FIRST(32, "render thread: state range %zu (bytes %zu-%zu) changed without its mark (dirty %X, send %llu)",
                          i, r.off, r.off + r.len, dirty, (unsigned long long)sends_);
                SendRange(now, r);
            }
            if (++sends_ % 100000 == 0) LOGI("render thread: %llu sends checked, %llu without their mark",
                                             (unsigned long long)sends_, (unsigned long long)mark_misses_);
        }
        vsc_sent_ = true;
        s.vsc_lo = 0xFFFF;  // taken: the next span starts empty
        s.vsc_hi = 0;
        s.dirty = 0;  // taken: the next send compares what is written from here on
        last_state_ = &s;
        std::array<uint32_t, 4> textures;
        for (size_t i = 0; i < 4; i++) textures[i] = Header(s.textures[i]);
        Delta(&sent_.textures, &textures, sizeof(textures));
        std::array<uint32_t, 4> palettes;
        for (size_t i = 0; i < 4; i++) palettes[i] = Header(s.palettes[i]);
        Delta(&sent_.palettes, &palettes, sizeof(palettes));
        auto streams = s.streams;
        for (auto& st : streams) st.vb = Header(st.vb);
        Delta(&sent_.streams, &streams, sizeof(streams));
        Surface rt = s.rt;
        Surface zs = s.zs;
        rt.header = Header(rt.header);
        zs.header = Header(zs.header);
        Delta(&sent_.rt, &rt, sizeof(rt));
        Delta(&sent_.zs, &zs, sizeof(zs));
        if (s.vs.get() != sent_.vs.get()) {
            sent_.vs = s.vs;
            c.vs = int32_t(cur_->vs.size());
            cur_->vs.push_back(s.vs);
        }
        if (s.ps.get() != sent_.ps.get()) {
            sent_.ps = s.ps;
            c.ps = int32_t(cur_->ps.size());
            cur_->ps.push_back(s.ps);
        }
        if (cur_->bytes.size() == first && c.vs < 0 && c.ps < 0) return;
        c.data = uint32_t(first);
        c.size = uint32_t(cur_->bytes.size() - first);
        cur_->cmds.push_back(c);
    }

    // the hot vertex buffers (WaitResource, Draw): a handful at most, the newest replacing the oldest
    bool Hot(uint32_t header) const {
        for (uint32_t h : hot_)
            if (h == header) return true;
        return false;
    }
    void MakeHot(uint32_t header) {
        if (Hot(header)) return;
        hot_[hot_next_++ % hot_.size()] = header;
        if (diag::Perf()) LOG_FIRST(16, "render thread: vertex buffer %08X is hot (a lock waited for the unsent batch)",
                                    header);
    }

    // resources by guest header: the batch that last read them
    void Use(uint32_t header) {
        if (!header) return;
        Recent<uint64_t>& r = recent_uses_[(header >> 3) & 63];
        if (r.key != header) r = {header, &last_use_[header]};
        *r.value = cur_->id;
    }
    void Written(const Surface& s) {
        if (s.header) written_.insert(mem::VirtualFromPhysical(s.data));
    }

    uint64_t Submit() {
        uint64_t id = cur_->id;
        {
            std::lock_guard lock(m_);
            queue_.push_back(cur_);
        }
        cv_.notify_one();
        cur_ = NewBatch();
        return id;
    }

    void Wait(uint64_t id, WaitFor kind, const char* why) {
        if (!id || done_.load() >= id) return;
        if (id >= cur_->id) id = Submit();
        auto t = Clock::now();
        // MPayne-nx (2026-11-28): the title's thread polls first, up to 100 us, and sleeps on the condition variable
        // only after that: a wait here is mostly one batch of the render thread's, and waking from the condition
        // variable adds the scheduler's latency to each of them. The title's thread does nothing else meanwhile either
        // way. ab_target "wspin": the B halves sleep at once, as before
        if (!(spin_ab_ && app::AbB())) {
            for (uint32_t i = 0; done_.load(std::memory_order_acquire) < id; i++) {
                if ((i & 31) == 31 && Clock::now() - t > std::chrono::microseconds(100)) break;
                Relax();
            }
        }
        if (done_.load() < id) {
            std::unique_lock lock(m_);
            done_cv_.wait(lock, [&] { return done_.load() >= id; });
        }
        uint64_t ns = Ns(t);
        g_perf_wait_ns += ns;
        g_perf_wait_kind_ns[size_t(kind)] += ns;
        if (why) {
            g_perf_waits++;
            if (diag::Perf()) LOG_FIRST(32, "render thread: the title waited %.2f ms for a %s", ns / 1e6, why);
        }
    }

    void Run() {
#if defined(__aarch64__)
        pthread_setname_np(pthread_self(), "render");
#endif
        // MP2-nx: the renderer is this thread's from here on (deko3d's checks its caller; Init ran on the title's)
        inner_->Adopt();
        for (;;) {
            Batch* b;
            {
                std::unique_lock lock(m_);
                cv_.wait(lock, [&] { return stop_ || !queue_.empty(); });
                if (queue_.empty()) break;
                b = queue_.front();
                queue_.pop_front();
            }
            for (const Cmd& c : b->cmds) Execute(*b, c);
            uint64_t id = b->id;
            b->cmds.clear();
            b->bytes.clear();
            b->vs.clear();
            b->ps.clear();
            {
                std::lock_guard lock(m_);
                free_.push_back(b);
                done_.store(id);
            }
            done_cv_.notify_all();
        }
        std::lock_guard lock(m_);
        exited_ = true;
        done_cv_.notify_all();
    }

    void Execute(const Batch& b, const Cmd& c) {
        const uint8_t* data = b.bytes.data() + c.data;
        switch (c.op) {
            case Op::State: {
                uint8_t* s = reinterpret_cast<uint8_t*>(&state_);
                for (const uint8_t* p = data; p < data + c.size;) {
                    uint32_t head[2];
                    std::memcpy(head, p, 8);
                    std::memcpy(s + head[0], p + 8, head[1]);
                    p += 8 + head[1];
                }
                if (c.vs >= 0) state_.vs = b.vs[size_t(c.vs)];
                if (c.ps >= 0) state_.ps = b.ps[size_t(c.ps)];
                break;
            }
            case Op::Draw: inner_->Draw(state_, c.a, c.b, c.c, c.d ? data : nullptr); break;
            case Op::Clear: inner_->Clear(state_, c.a, c.size ? data : nullptr, c.b, c.c, c.f, c.d); break;
            case Op::Copy: inner_->Copy(c.s1, c.s2, c.a, c.b, c.c); break;
            case Op::Present: inner_->Present(c.s1); break;
            case Op::Sync: inner_->Sync(c.a, 0); break;
            case Op::RecordLate: inner_->RecordLate(c.a); break;
            case Op::Flush: inner_->Flush(); break;
            case Op::Gamma: inner_->SetGamma(data); break;
            case Op::ClearReport: inner_->ClearReport(); break;
            case Op::GetReport: inner_->GetReport(c.a); break;
            case Op::Overlay: {
                int32_t rect[4];
                std::memcpy(rect, data, 16);
                inner_->SetOverlay(c.a ? data + 16 : nullptr, c.a, c.b, rect);
                break;
            }
        }
    }

    std::unique_ptr<Backend> inner_;
    std::vector<Range> ranges_;

    // the title's thread
    struct HeaderCopy {
        uint32_t at = 0;
        uint64_t made = 0;  // ring_pos_ after it was written
        uint8_t bytes[kHeaderBytes];
    };
    std::unordered_map<uint32_t, HeaderCopy> headers_;
    // the last few lookups, in front of the maps (their elements stay put)
    template <typename T>
    struct Recent {
        uint32_t key = 0;
        T* value = nullptr;
    };
    std::array<Recent<HeaderCopy>, 64> recent_headers_{};
    std::array<Recent<uint64_t>, 64> recent_uses_{};
    uint32_t ring_ = 0;
    uint64_t ring_pos_ = 0;
    Batch* cur_ = nullptr;
    State sent_;  // the state as the render thread will have it
    bool vsc_sent_ = false;  // the constants were compared and sent at least once
    const State* last_state_ = nullptr;  // the state the last send took (its marks are relative to that send)
    bool ab_marks_ = false;              // an in-run A/B with ab_target "state": its B halves compare everything
    bool check_marks_ = false;           // test_shadow: every send also compares the whole state
    uint64_t sends_ = 0, mark_misses_ = 0;
    std::unordered_map<uint32_t, uint64_t> last_use_;
    // MPayne-nx (2026-11-28) perf diagnostic (XBE_PERF): the title's waits on a resource, by resource: how many, how
    // long, how many for a use in the batch not yet sent, and how many batches behind the render thread was
    struct ResWait {
        uint32_t n = 0, in_cur = 0;
        uint64_t ns = 0, behind = 0;
    };
    std::unordered_map<uint32_t, ResWait> res_waits_;
    std::array<uint32_t, 8> hot_{};  // vertex buffers a lock waited on in the unsent batch (Draw sends after them)
    uint32_t hot_next_ = 0;
    bool esub_ab_ = false, spin_ab_ = false;  // in-run A/Bs "esub" and "wspin": their B halves as before
    Clock::time_point res_waits_t0_ = Clock::now();
    std::unordered_set<uint32_t> written_;  // surfaces drawn since their last read-back, by data address
    std::unordered_set<uint64_t> logged_;   // perf diagnostic: read-backs named once, by address and kind
    uint64_t next_id_ = 0;
    uint64_t last_present_ = 0;

    // the render thread
    State state_;

    std::mutex m_;
    std::condition_variable cv_;
    std::condition_variable done_cv_;
    std::deque<Batch*> queue_;
    std::vector<Batch*> free_;
    std::atomic<uint64_t> done_{0};
    bool stop_ = false;
    bool exited_ = false;
};

}  // namespace

std::unique_ptr<Backend> CreateThreadedBackend(std::unique_ptr<Backend> inner) {
    return std::make_unique<Threaded>(std::move(inner));
}

}  // namespace gpu
