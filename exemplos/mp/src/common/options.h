#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <string>

// the game's own settings, in the settings file through app::kGame.options
namespace game {

// the languages, saved by these codes: English, French, German, Italian, Spanish, Indonesian. Indonesian is the
// recomp's own text only: the game files have none, so the game itself stays in English
inline constexpr const char* kLanguages[] = {"int", "fra", "deu", "ita", "esp", "ind"};

struct Options {
    bool skip_intros = false;  // logos at boot and the film after pressing start
    bool fps_counter = false;
    uint32_t fmv_scale = 0;  // 4:3 films on a wider screen: 0 fill it, top and bottom cut; 1 kept 4:3
    // a look over the frame: 0 none, 1 and 2 a CRT (light, strong), 3 sharpen, 4 vibrant, 5 noir, 6 sepia,
    // 7 night vision, 8 VHS
    uint32_t screen_filter = 0;
    uint32_t brightness = 5;
    // MP2-nx, the GL renderer: 1 draws the game's targets at the output's full width as well as its height (MP2's
    // anamorphic 16:9 frame at 1280x720 instead of 960x720 stretched to 1280). Sharper, so a picture change: off
    uint32_t render_wide = 0;
    // MPayne-nx: Max Payne draws 4:3 whatever the console reports (checked: the same frames told widescreen or 4:3), so the
    // frame is shown at 4:3 over black bars; 1 stretches it over a wide screen (a picture change: the player's choice)
    uint32_t stretch_wide = 0;
    // MP2-nx, a test aid read from the settings file but never written to it: 2..30 makes New Game start in level NN
    // (game\assets.txt's order: 2 04_Warehouse ... 30 21_The_Manor_B_split2) instead of 03_First_Hospital
    // (src/game/test_level.cpp). 0 (or 1) off. test_level_command: the game mode's script command that changes level
    uint32_t test_level = 0;
    std::string test_level_command = "GM_InitSingleLevel";
    // test aid: seconds after New Game's level starts before the change (0: the usual 90 updates, about 3 s); a long
    // wait measures chapter 1 and then level NN in one run
    uint32_t test_level_after = 0;
    // test aid: a list of levels ("2,8,11"), each changed to test_level_every seconds after the last (a survey of
    // several levels in one run); test_level is then the list's first
    std::string test_levels;
    uint32_t test_level_every = 90;
    // test aid (2026-11-23, never saved): the console's GPU clock in MHz for each change of test_levels in turn
    // ("0,384,461": the system's, then 384, then 460.8), set as the change is sent (host-switch/clocks.cpp TestGpu);
    // one run measures a scene at several GPU steps. The Switch only; ignored elsewhere
    std::string test_gpu_clocks;
    // test aid as well: one script line run on the game mode at the same moment instead (never saved)
    std::string test_script;
    // MP2-nx, test aids (never saved): test_native false runs the recompiled originals of the game functions the port
    // has native versions of (src/game/native_*.cpp), for A/B timing; test_shadow true runs both on every call,
    // compares everything each one writes and keeps the original's result (logs "native: ... mismatch")
    bool test_native = true;
    bool test_shadow = false;
    // MPayne-nx (2026-11-30): the music tracks (D:\data\database\music, all opened at boot and streamed 9 KB at a time)
    // and the sounds the game copies to the utility drive (Z:\data\database\sounds, opened at each level's load) are
    // read whole into memory when the game opens them for reading, and its reads are served from there: a read from
    // the card on the title's thread was the console's in-play freezes (up to 1.3 s when the card was slow). The bytes
    // are the same. false reads them from the card as before
    bool files_in_memory = true;
    // MPayne-nx (2026-11-29): the game's own scope profiler ("Remedy Library", 0xE7760 / 0xE6C70 at 298 call sites; its
    // enable byte 0x46FF0C is 1 in the XBE's data and nothing writes it). Its records are read only by the profiler
    // itself and the picture does not use them; it took 2.5-3 % of the title's thread. Off by default from 0.1.28
    // (cleared at the XBE's entry before any scope opens: src/game/mp.cpp, MpProfilerSwitch): Docks B-1 at stock,
    // series a9, ABBA on one NRO: 20.798 / 20.380 / 20.335 / 20.797 ms, 0.44 ms less. true runs it as the XBE does
    bool game_profiler = false;
    // the darks lifted further for the OLED model's screen: 0 auto (OLED, out of the dock), 1 off, 2 on. MP2-nx: off by
    // default (it changes the picture; and AUTO asks set:sys for the product model, which Ryujinx does not answer)
    uint32_t oled = 1;
    // the lamps' shadows: passes that subtract with REVERSE_SUBTRACT, reading the lamp's depth map. Drawn since the
    // map's border reads as the far plane (host-switch/vulkan.cpp); true leaves them out, as the old port did
    bool skip_revsub = false;
    bool skip_shadow = false;   // test: the draws that read a depth texture (shadow buffer) are left out
    bool reload_blur = true;
    uint32_t draw_distance = 1;  // times the game's LOD and draw distances
    float mouse_sensitivity = 1.0f;
    float touch_sensitivity = 1.0f;  // the touch screen's look, apart from the mouse's
    bool invert_mouse = false;
    bool hold_aim = true;  // scopes too, keyboard and mouse
    uint32_t fov = 70;  // horizontal degrees on a 4:3 frame, 70 is the game's
    uint32_t viewmodel_fov = 70;  // the gun and arms, the same measure
    uint32_t walk_speed = 50;  // percent of running, while the walk key is held
    // a controller's sticks: the radial dead zone as percent of the travel, 0 the game's own, and what the travel
    // past it is scaled by; the left stick moves, the right looks
    uint32_t left_deadzone = 0;
    uint32_t right_deadzone = 0;
    float left_sensitivity = 1.0f;
    float right_sensitivity = 1.0f;
    uint32_t audio_output = 0;  // audio::kOutputAuto, kOutputStereo, kOutputSurround or kOutputMono
    // MPayne-nx: 1 puts a peak limiter on the output (audio/limiter.h) where stacked gunshots would clip; a change to
    // the sound, so 0 here (the game's own) and on in the shipped settings (the user's decision, 2026-11-25)
    uint32_t audio_limiter = 0;
    // MPayne-nx (2026-11-26): the CPU at cpu_clock_level_mhz while one of cpu_clock_levels is loaded (level names as the
    // game's .max files have them, "p2_l2b-1, p2_l2b-2"), back to the run's own rate (cpu_clock, else the system's)
    // at the next level not listed; 0 or an empty list: the clocks never change. The Switch host only, capped at
    // 1785 MHz; a clock manager with a profile for the tile (Horizon-OC) holds the CPU where its profile says
    std::string cpu_clock_levels;
    uint32_t cpu_clock_level_mhz = 0;
    std::string language = "int";  // one of kLanguages
    bool infinite_ammo = false;  // cheat: the player's magazine and reserve never go down
    uint32_t rapid_fire = 1;  // cheat: times the player's rate of fire, 1 the game's
    bool no_recoil = false;  // cheat: the player's shots do not kick the view
    uint32_t game_speed = 100;  // cheat: percent of the game's speed, menus and films keep theirs
    bool god_mode = false;  // cheat: no hit takes the player's health
    bool one_hit_kill = false;  // cheat: any hit of the player's bullets kills
    bool infinite_grenades = false;  // cheat: throwing a grenade keeps the count
    bool unlock_levels = false;  // cheat: every mission open on every difficulty, the save is left as it is
    bool unlock_black_ops = false;  // cheat: Black Ops open on the missions open on another difficulty, the same
    std::map<std::string, std::string> keys;  // action id to key names, absent is the default
};
Options& Opt();
// MPayne-nx: src/game/native_math.cpp, once a frame: the native vector and matrix routines on unless test_native is false
// or an in-run A/B (ab_target "native") is in a B half; test_shadow's counts
void UpdateNative();
bool OledBoost();  // src/game/oled.cpp: the brightness ramp lifts the darks further
// the language setting as this run started, the language the game boots in
const std::string& BootLanguage();
bool HasLanguages();  // language.cpp
bool LanguageAvailable(const std::string& code);  // language.cpp: the LANGUAGE row offers it
inline std::atomic<float> g_fps{0};  // from the host, for the game's own counter
inline std::atomic<bool> g_hide_hud{false};  // the toggle HUD key: the gameplay HUD is not drawn
// the view's zoom as the look update scales the turn by (src/game/mouse.cpp): 1 none, about 0.74 a rifle's sights,
// a scope's levels under that (a half at X2, a quarter at X5)
inline std::atomic<float> g_zoom{1.0f};
inline std::atomic<bool> g_focus_paused{false};  // the game thread waits while the app is in the background
inline std::atomic<uint32_t> g_focus_pauses{0};  // focus pauses ended so far
void WaitWhileUnfocused();  // native/game_host.cpp: game thread, before the present
bool HudShown();  // src/game/hud.cpp: the player's HUD drew lately, a hint's pause too

}  // namespace game
