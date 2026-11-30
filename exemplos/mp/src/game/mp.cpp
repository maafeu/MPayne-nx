// Max Payne 2: what src/common needs from the game. No hooks on the game's functions yet: each one goes here (or in
// its own file in this folder) with the address, what the function does and how that was found (docs/MP2-notes.md).
#include <cstring>
#include <filesystem>
#include <string>

#include "app/app.h"
#include "common/options.h"
#include "core/log.h"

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
