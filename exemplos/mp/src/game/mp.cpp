// Max Payne 2: what src/common needs from the game. No hooks on the game's functions yet: each one goes here (or in
// its own file in this folder) with the address, what the function does and how that was found (docs/MP2-notes.md).
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <string>

#include "app/app.h"
#include "common/options.h"
#include "core/log.h"
#include "kernel/kernel.h"

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace game {

// the game picks its language from the console's settings: the menu's row offers English only
bool HasLanguages() { return false; }
bool LanguageAvailable(const std::string& code) { return code == "int"; }
bool HudShown() { return true; }

// the OLED model's darker darks (src/d3d/d3d8.cpp, SendGamma): the option on, or on AUTO an OLED console out of the
// dock. Kept from the base as it is: it changes the picture only when the player turns it on (AUTO is the default
// there; this port's default is off, see options.h)
bool OledBoost() {
    uint32_t mode = Opt().oled;
    if (mode) return mode == 2;
#ifdef __SWITCH__
    static const bool oled = [] {
        SetSysProductModel model = SetSysProductModel_Invalid;
        if (R_SUCCEEDED(setsysInitialize())) {
            setsysGetProductModel(&model);
            setsysExit();
        }
        LOGI("oled: product model %d", int(model));
        return model == SetSysProductModel_Aula;
    }();
    return oled && appletGetOperationMode() == AppletOperationMode_Handheld;
#else
    return false;
#endif
}

// Max Payne's XBE init flags are 3: mount the utility drive Z: and FORMAT it, at every start of the title. The game copies
// sounds from the disc into Z: and reads them back from there (data\database\sounds\...). The runtime mounts Z: but keeps
// it between runs; a copy cut short (the game closed while it was writing) would then be read at the next start as if it
// were whole. So, as the Xbox does, Z: starts empty: its host folder (hdd/Z beside the NRO or exe, the port's own cache)
// is emptied here, before the boot. About 5 MB of sounds are copied again in a session.
void FormatUtilityDrive() {
    std::error_code ec;
    std::filesystem::path z = app::ExeDir() / "hdd" / "Z";
    if (!std::filesystem::is_directory(z, ec)) return;
    uint32_t removed = 0;
    for (const auto& e : std::filesystem::directory_iterator(z, ec)) {
        std::error_code rec;
        removed += uint32_t(std::filesystem::remove_all(e.path(), rec));
    }
    LOGI("mp: utility drive Z: formatted as the XBE asks (init flag 2), %u entries removed", removed);
}

// MPayne-nx (2026-11-30), files_in_memory (options.h): the files the game streams from during play, read whole into
// memory when it opens them for reading (runtime/kernel/files.cpp, SetInMemoryFilter): the music tracks, all opened at
// boot (30 files, 154 MB) and read 9,216 bytes at a time while one plays, and the sounds it copies from the disc to Z:
// at each level's load (about 290 files, 5-6 MB, none over 210 KB). A read from the card on the title's thread waited
// for the card: in the console's runs of 2026-11-30, 15 reads of 50 ms to 1.3 s during play, all from these files
void FilesInMemory() {
    if (!Opt().files_in_memory) {
        LOGI("mp: files_in_memory false: the music and Z:'s sounds are read from the card");
        return;
    }
    kernel::SetInMemoryFilter([](const std::string& xbox) {
        auto starts = [&xbox](const char* p) {
            const size_t n = std::strlen(p);
            if (xbox.size() < n) return false;
            for (size_t i = 0; i < n; i++)
                if (std::toupper(static_cast<unsigned char>(xbox[i])) != p[i]) return false;
            return true;
        };
        return starts("D:\\DATA\\DATABASE\\MUSIC\\") || starts("Z:\\DATA\\DATABASE\\SOUNDS\\");
    });
}

}  // namespace game

// Remedy's file-access replay (MPayne-nx notes, "The file-access replay"). StartReplay(name), cdecl, 0xF3FC0 (-> 0xF3E60)
// opens D:\<name> (sharedDB.max at boot, a level's own at each level load; both inside the archives) and sets replay
// mode ([0x513354] = 2, [0x51334C] = 1): from then on every file the game opens that is not in the archives' index
// (0xF3820 hands out the fake FILE 0x50B2F0) is served from that recording in the order it was recorded, whatever its
// name (0xF3890 only reads the next recorded name, 0xF3930 the next bytes). A DVD seek optimisation; any change in the
// order or size of the game's requests shifts every later file (Max Payne's first level loaded
// weapons\reload_jackhammer.wav from the middle of another sound). Not started here: the game opens its loose files
// (data\database\sounds, music) from the disc as its PC build does, and everything else from the archives as before.
#include "xdk/hle.h"

namespace game {
// MPayne-nx (2026-11-26), cpu_clock_levels (options.h): a level's .max file names the level as it loads ("p2_l2b-2.max";
// sharedDB.max at boot). Listed: the CPU at cpu_clock_level_mhz; the next level not listed: back to the run's rate.
// Nothing at all while either setting is empty.
void LevelClock(const std::string& file) {
    const Options& o = Opt();
    static bool raised = false;
    std::string name = file;
    if (size_t slash = name.find_last_of("\\/"); slash != std::string::npos) name = name.substr(slash + 1);
    if (name.size() > 4 && (name.compare(name.size() - 4, 4, ".max") == 0 || name.compare(name.size() - 4, 4, ".MAX") == 0))
        name.resize(name.size() - 4);
    bool listed = false;
    if (o.cpu_clock_level_mhz && !name.empty()) {
        size_t at = 0;
        const std::string& l = o.cpu_clock_levels;
        while (at < l.size() && !listed) {
            size_t end = l.find_first_of(", ;", at);
            if (end == std::string::npos) end = l.size();
            listed = l.compare(at, end - at, name) == 0 && end > at;
            at = end + 1;
        }
    }
    if (listed == raised) return;
    raised = listed;
    LOGI("mp: level %s: the CPU %s", name.c_str(), listed ? "raised for it (cpu_clock_levels)" : "back to the run's rate");
    app::LevelCpuClock(listed ? o.cpu_clock_level_mhz : 0);
}
}  // namespace game

void MpStartReplay(X86Context& ctx, uint8_t*) {
    const std::string file = kernel::ReadCString(kernel::R32(ctx.esp + 4));
    LOG_FIRST(8, "mp: file-access replay of %s not started (the files are read directly)", file.c_str());
    game::LevelClock(file);
    app::LevelLoading();  // the Switch host writes its shader pack under the loading screen
    kernel::Return(ctx, 0, 0);
}
X86_FUNC(sub_000F3FC0) { MpStartReplay(ctx, base); }

// Diagnostic ([[hook]] at 0x2B7490 in config/game.toml): the sound loader 0x2B7420 has just read a WAV file's first
// 4 KB into [ebp - 0x102C] through the game's file object ([ebx + 0xB8]) and checks for "RIFF....WAVEfmt". Logs
// any header that is not a WAV, with the file object's first fields (MPayne-nx notes: "The invalid sound file").
#include "kernel/kernel.h"
void MpSoundHeader(X86Context& ctx, uint8_t* base) {
    (void)base;
    uint32_t buf = ctx.ebp - 0x102C;
    uint32_t fo = kernel::R32(ctx.ebx + 0xB8), entry = kernel::R32(fo + 0x14);
    auto dump = [&](const char* what) {
        char e[16 * 9 + 1] = {};
        for (int i = 0; i < 16; i++) std::snprintf(e + i * 9, 10, "%08X ", kernel::R32(entry + i * 4));
        // the entry's bytes at +0x20 (compressed?), +0x21, +0x25 (FILE*), +0x29 as the read path uses them
        LOGI("mp: %s entry %08X: %s| +20 %02X +21 %08X +25 %08X +29 %02X", what, entry, e, kernel::R32(entry + 0x20) & 0xFF,
             kernel::R32(entry + 0x21), kernel::R32(entry + 0x25), kernel::R32(entry + 0x29) & 0xFF);
    };
    static int ok = 0;
    if (kernel::R32(buf) == 0x46464952u) {  // "RIFF"
        if (++ok <= 4 && entry) dump("sound header RIFF,");
        return;
    }
    static int n = 0;
    if (++n > 8) return;
    if (entry) dump("sound header BAD,");
    char hex[3 * 32 + 1] = {};
    for (int i = 0; i < 32; i++) std::snprintf(hex + i * 3, 4, "%02X ", kernel::R32(buf + i) & 0xFF);
    uint32_t file = kernel::R32(ctx.ebx + 0xB8);
    LOGW("mp: sound header not RIFF: %s| file object %08X: %08X %08X %08X %08X %08X %08X", hex, file,
         kernel::R32(file), kernel::R32(file + 4), kernel::R32(file + 8), kernel::R32(file + 12), kernel::R32(file + 16),
         kernel::R32(file + 20));
}

// MPayne-nx (2026-11-28, evening) [[hook]] at 0x23BF30, the head of the walk 0x23BFC6 makes over a list of objects
// (ebp the node, [ebp + 8] its object, the object's byte at +0x148 tested first, [ebp] the next node): the next node's
// object pointer is read here and its flag's line prefetched, so that miss overlaps this pass instead of following it.
// Reads and a prefetch only: nothing the game computes changes. In the profile of 0.1.25 (prof_133) the walk's loads
// of those two were the function's hottest instructions (6.6 % and 8.7 % of its samples in prof_120).
// ab_target "pfobj": the B halves do nothing here
// (2026-11-29, series a18) two deep: P4 (prof_229) showed this hook's own read of the next node (a miss: nothing had
// brought that node in) as 7 % of the walk's samples, and the object's position (+0x54, another line) as 6.8 %. So the
// node after next is prefetched too (its address is in the line just read), which the next pass's read then finds on
// its way, and the line holding +0x54 with +0x148's. ab_target "pfobj2": the B halves the one-deep prefetch as before
namespace game {
bool g_pfobj_on = true;
bool g_pfobj_deep = true;
}
void MpPrefetchNextObject(X86Context& ctx, uint8_t* base) {
    if (!game::g_pfobj_on) return;
    uint32_t next, obj;
    std::memcpy(&next, base + ctx.ebp, 4);
    if (!next) return;
    std::memcpy(&obj, base + uint64_t(next) + 8, 4);
    __builtin_prefetch(base + uint64_t(obj) + 0x148);
    if (game::g_pfobj_deep) {
        uint32_t n2;
        std::memcpy(&n2, base + uint64_t(next), 4);  // the line just read for next + 8
        if (n2) __builtin_prefetch(base + uint64_t(n2));
        __builtin_prefetch(base + uint64_t(obj) + 0x54);
    }
}

// MPayne-nx (2026-11-30, series a32) [[hook]] at 0x13E1C0, the head of 0x13E150's walk over the same kind of list
// (esi the node: next at +0, object at +8; the head from 0x2EFDD0, as 0x23BFC6's): each object is cast (0x2C7140, the
// cast native) and most casts fail, so the walk is a chain of misses, the node and then the object's vtable word (in
// the profile of Docks B-2, prof_280, 43 % and 32 % of the function's samples, 0.22 ms a frame). Here the next node's
// line is prefetched, and from it (prefetched one pass before) the node after that and the next object's first line.
// Prefetches only; the reads are of nodes the walk reads anyway. ab_target "pfcast": the B halves do nothing here
namespace game {
bool g_pfcast_on = true;
}
void MpPrefetchCastList(X86Context& ctx, uint8_t* base) {
    if (!game::g_pfcast_on) return;
    uint32_t next;
    std::memcpy(&next, base + ctx.esi, 4);
    if (!next) return;
    __builtin_prefetch(base + uint64_t(next));
    uint32_t n2, obj;
    std::memcpy(&n2, base + uint64_t(next), 4);
    std::memcpy(&obj, base + uint64_t(next) + 8, 4);
    if (n2) __builtin_prefetch(base + uint64_t(n2));
    if (obj) __builtin_prefetch(base + uint64_t(obj));
}

// MPayne-nx (2026-12-02, series a51) [[hook]] at 0x138ED4, the head of 0x138CA0's walk over a list of objects (ebx the
// node: next at +0, object at +8; the head from 0x2EFDD0, as the two walks above): each object's byte at +0x11D is
// tested first, and 0x235A30 then reads its word at +0x110; most objects go no further, so the walk is a chain of
// misses (in the console profile P14 of Docks B-2, prof_407, the byte's load was 18 % of the function's samples and
// 0x235A30's another 4 %; the function 2.3 % of the title thread). As MpPrefetchCastList: the next node's line
// prefetched, and from it (prefetched one pass before) the node after that and the next object's line holding +0x110
// and +0x11D. Prefetches only; the reads are of nodes the walk reads anyway. ab_target "pfvis": the B halves do
// nothing here
namespace game {
bool g_pfvis_on = true;
}
void MpPrefetchVisList(X86Context& ctx, uint8_t* base) {
    if (!game::g_pfvis_on) return;
    uint32_t next;
    std::memcpy(&next, base + ctx.ebx, 4);
    if (!next) return;
    __builtin_prefetch(base + uint64_t(next));
    uint32_t n2, obj;
    std::memcpy(&n2, base + uint64_t(next), 4);
    std::memcpy(&obj, base + uint64_t(next) + 8, 4);
    if (n2) __builtin_prefetch(base + uint64_t(n2));
    if (obj) {
        __builtin_prefetch(base + uint64_t(obj) + 0x110);
        __builtin_prefetch(base + uint64_t(obj) + 0x11D);
    }
}

// MPayne-nx (2026-12-02, series a52) [[hook]] at 0xCD347, the head of 0xCD340's loop over a node and its siblings (esi
// the node): 0xCD340 walks the scene tree, for each node testing its flags (+0xEC), bringing a stale world matrix up
// to date (0x11990 copies +0x38 to +0x68; the parent at +0x100), running its virtuals, recursing into its first child
// ([+8], when it is drawn) and then taking the next sibling ([+0xF8]). Each node's lines are first touched there (in
// the console profile P14 of Docks B-2, prof_407: the flag byte's load 8.5 % of the function's samples, 0x11990's copy
// 14.2 %, the vtable's load 3.7 %; the function 2.0 % of the title thread). Here the next sibling's and the first
// child's lines are prefetched (a node spans 0x104 bytes), read from the node's own lines the walk reads anyway; the
// sibling is reached after the whole subtree below, the child after this node's own work. Prefetches only: nothing the
// game computes changes. ab_target "pfnode": the B halves do nothing here
namespace game {
bool g_pfnode_on = true;
}
namespace {
inline void PrefetchNode(uint8_t* base, uint32_t n) {
    uint8_t* const p = base + uint64_t(n);
    __builtin_prefetch(p);
    __builtin_prefetch(p + 0x40);
    __builtin_prefetch(p + 0x80);
    __builtin_prefetch(p + 0xC0);
    __builtin_prefetch(p + 0x100);
}
}  // namespace
void MpPrefetchNodeWalk(X86Context& ctx, uint8_t* base) {
    if (!game::g_pfnode_on) return;
    uint32_t sib, child;
    std::memcpy(&sib, base + uint64_t(ctx.esi) + 0xF8, 4);
    std::memcpy(&child, base + uint64_t(ctx.esi) + 8, 4);
    if (sib) PrefetchNode(base, sib);
    if (child) PrefetchNode(base, child);
}

// MPayne-nx (2026-11-29) [[hook]] at 0xBC0A5, the XBE's entry: the game's scope profiler ("Remedy Library") opens a
// scope at 0xE7760 and closes it at 0xE6C70 (298 call sites; 2.5-3 % of the title's thread in 0.1.27's profile, with
// its timer reads), each testing the byte at 0x46FF0C, which the XBE's data sets to 1 and no code writes. Its state
// (the current scope 0x4FD274, the node count 0x4FD27C, its nodes) is read only inside 0xE5xxx-0xE7xxx; its timer
// queries write only the timer object's scratch counter (+0x587). game_profiler false (the default from 0.1.28) clears
// the byte here, once, before any scope opens (both ends test it, so it cannot change while a scope is open); true
// leaves the game as the XBE has it
void MpProfilerSwitch(X86Context&, uint8_t* base) {
    static bool done = false;
    if (done) return;
    done = true;
    if (game::Opt().game_profiler) return;
    base[0x46FF0C] = 0;
    LOGI("mp: the game's scope profiler off (game_profiler false: byte 0x46FF0C cleared at the entry)");
}

// MPayne-nx (2026-11-30, series a29) [[hook]] at 0x13B19B in 0x13AB90, with on_true going to 0x13B2C4: the search the
// game makes for each record of the current object (esi: the owner; [esi+0x618..0x61C) a vector of object pointers,
// [esi+0x624] the current one's index, in edi; each object's records [+0x64, +0x68) in the owner's array of 0x38-byte
// records at [esi+0x634], in ebx; ecx the record's key, its first dword) for the same key in any later object's records,
// leaving byte [esp+0x18] 1 when there is none, 0 when there is. In the console profile of Docks B-2 (prof_280) that
// search was 0.23 ms a frame (each record against every later object's records, the vector reloaded at every step), and
// nothing in Docks B-1. Done here in one pass with the same reads (the search only reads); the registers left as the
// loop leaves them at 0x13B2C4: edi, eax and edx (the vector's size, the size and its base), ebp (the last object a
// compare failed in, else unchanged), the flags of its last cmp edi, eax. ab_target "lastuse": the B halves run the
// loop. With test_shadow the loop runs and MpLastUseCheck (a hook at 0x13B2C4) compares what it left with this
namespace game {
extern std::atomic<bool> g_native_shadow;  // native_math.cpp
bool g_lastuse_on = true;
}
namespace {
struct LastUse {
    uint32_t flag, edi, eax, edx, ebp, cf, zf, sf, of, pf;
};
struct LastUseExpect {
    bool pending = false;
    const X86Context* ctx = nullptr;
    uint32_t esp = 0;
    LastUse want{};
};
LastUseExpect g_lu_expect;
std::atomic<uint64_t> g_lu_checked{0}, g_lu_diff{0};

uint32_t LuR32(const uint8_t* base, uint32_t a) {
    uint32_t v;
    std::memcpy(&v, base + a, 4);
    return v;
}

// false: the vector is empty or malformed (the loop runs as before)
bool LastUseSearch(const X86Context& ctx, const uint8_t* base, LastUse& o) {
    const uint32_t esi = ctx.esi, key = ctx.ecx, recs = ctx.ebx, cur = ctx.edi;
    const uint32_t vec = LuR32(base, esi + 0x618);
    if (!vec) return false;
    const int32_t bytes = int32_t(LuR32(base, esi + 0x61C) - vec);
    if (bytes < 0) return false;
    const uint32_t size = uint32_t(bytes >> 2);  // sub, sar 2
    uint32_t e = cur, bp = ctx.ebp;
    bool found = false;
    for (;;) {
        e++;
        if (e >= size) break;  // cmp edi, eax; jnb
        const uint32_t obj = LuR32(base, vec + e * 4);
        int32_t a = int32_t(LuR32(base, obj + 0x64));
        const int32_t last = int32_t(LuR32(base, obj + 0x68));
        if (!(a < last)) continue;  // jnl
        uint32_t rp = uint32_t(a) * 0x38u + recs;
        for (;;) {
            if (LuR32(base, rp) == key) {
                found = true;
                break;
            }
            bp = obj;  // mov ebp, [vector + edi * 4]
            a++;
            rp += 0x38;
            if (!(a < last)) break;
        }
        if (found) break;
    }
    // found: edi = size - 1, then the loop head once more; not found: the first index at or past the size
    o.edi = found ? size : e;
    o.eax = size;
    o.edx = vec;
    o.ebp = bp;
    o.flag = found ? 0 : 1;
    const uint32_t r = o.edi - size;
    o.cf = o.edi < size;
    o.zf = r == 0;
    o.sf = r >> 31;
    o.of = ((o.edi ^ size) & (o.edi ^ r)) >> 31;
    o.pf = uint32_t(__builtin_parity(r & 0xFF) ^ 1);
    return true;
}
}  // namespace

bool MpLastUseSearch(X86Context& ctx, uint8_t* base) {
    if (!game::g_lastuse_on) return false;
    LastUse o;
    if (!LastUseSearch(ctx, base, o)) return false;
    if (game::g_native_shadow.load(std::memory_order_relaxed)) {
        g_lu_expect = {true, &ctx, ctx.esp, o};
        return false;  // the loop runs; MpLastUseCheck compares at 0x13B2C4
    }
    base[ctx.esp + 0x18] = uint8_t(o.flag);
    ctx.edi = o.edi;
    ctx.eax = o.eax;
    ctx.edx = o.edx;
    ctx.ebp = o.ebp;
    ctx.cf = o.cf;
    ctx.zf = o.zf;
    ctx.sf = o.sf;
    ctx.of = o.of;
    ctx.pf = o.pf;
    return true;
}

void MpLastUseCheck(X86Context& ctx, uint8_t* base) {
    LastUseExpect& x = g_lu_expect;
    if (!x.pending || x.ctx != &ctx) return;
    x.pending = false;
    const LastUse& w = x.want;
    g_lu_checked.fetch_add(1, std::memory_order_relaxed);
    const bool same = base[x.esp + 0x18] == w.flag && ctx.edi == w.edi && ctx.eax == w.eax && ctx.edx == w.edx &&
                      ctx.ebp == w.ebp && ctx.esp == x.esp;
    if (!same) {
        g_lu_diff.fetch_add(1, std::memory_order_relaxed);
        LOG_FIRST(16, "mp: 0x13AB90's search differs from the native's (flag %u/%u edi %08X/%08X eax %08X/%08X edx "
                  "%08X/%08X ebp %08X/%08X)", base[x.esp + 0x18], w.flag, ctx.edi, w.edi, ctx.eax, w.eax, ctx.edx,
                  w.edx, ctx.ebp, w.ebp);
    }
    if (g_lu_checked.load(std::memory_order_relaxed) % 100000 == 0)
        LOGI("mp: 0x13AB90's searches checked %llu, %llu differ", (unsigned long long)g_lu_checked.load(),
             (unsigned long long)g_lu_diff.load());
}
