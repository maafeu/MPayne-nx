# MP-nx progress log

Times are the PC's local time, 2026-11-25.

| Time | What |
| --- | --- |
| 00:25 | Inputs checked: the game is an original Xbox XBE (x86), not an Xbox 360 XEX; the base at the given path is the XboxSwitchPortKit (Cold Fear), not a ReXGlue tree. Decision 1 in `MP-notes.md`. |
| 00:28 | ISO extracted to `Max Payne\game` (1,389 files) with a new XDVDFS tool; XBE header read: XDK 3911 / 3925. |
| 00:30 | Repo created from the base's `kit/` (commit 1), MP2-nx's base patch applied (commit 2), third-party trees copied. |
| 00:33 | Recompiler tools built (LLVM clang-cl); `xbe_symbols` with the 5849 signatures finds 20 names: XDK 3911 needs hand work. |
| 00:35-01:00 | XDK 3911 D3D8, XPP and DirectSound entry points and structure offsets found from the code (Decision 2). `xdk/3925/layout.toml`, `config/game.toml`; the D3D layer gets a 3911 mode (render state remapping, Present, GetBackBuffer, SetVertexShaderConstant, Reset). |
| 01:01 | First PC build started; the config needed every runtime name listed (tools/config_fill.py). |
| 01:05 | First PC run: 50 s of loading, then a crash in the game's sound code: 0x377431 is DirectSoundCreateStream, not CreateBuffer (fixed). |
| 01:12 | Second run: intro film white, next screen blocky. Trace: 3911 orders the texture stage states combiner-first (fixed, proven by InitDefaultState's table). |
| 01:20 | Intro film, legal screen, main menu and attract scenes correct on the PC. |
| 01:24 | **Gameplay on the PC** (the tutorial level through the menu): 30 fps (the PC host's default cap), game 2.4 ms a frame. |
| 01:25 | Switch build (deko3d, `tools/build_switch.ps1`) started; `Ryujinx\MP` made from the SSX folder's firmware and keys. 3925 signatures signed from the config (a rescan reproduces it). |
| 01:29 | Switch NRO built. Ryujinx run 1 stopped at the clock service (MP2's shipped 1581 MHz default): the defaults are now the stock clocks (the user's target). |
| 01:33-01:41 | Ryujinx runs 2-4: films, menus, attract scenes, then the tutorial level in play, the same picture as the PC (deko3d renderer, render thread). |
| 01:45 | PC: 60 fps cap; the audio meter shows sound throughout (RMS ~0.015, no silent blocks in play). |
| 01:50-02:15 | New Game stopped at Part 1's first load: `_except_handler3` missing as a function (fixed), then `S_LoaderException_InvalidFile`: the game's file-access replay served another sound's bytes. Replay not started (`MpStartReplay`): **New Game -> graphic novel -> the prologue level plays on the PC at 60 fps**. |
| 02:18 | Switch NRO rebuilt with the fix. |
| 02:20-02:40 | Ryujinx: New Game -> `startup_level` -> Part 1's prologue on the Switch build too (runs 7-8); the in-run A/B (`ab_seconds`, `ab_target = none`) added and checked on both builds; settings parse errors now logged; installer page (`installer/`), test sheet, package settings, package script; first package 0.1.0 (`out/package`). |
| 02:43 | Z: starts empty at each boot (the XBE's init flag 2), checked on the PC. |
| 02:45 | Handoff patch for the base (`out/mp-nx-base-fixes.patch`, applies after MP2's) and package 0.1.1. |
| 02:50 | Prologue play on the PC: walking, firing, bullet time, the in-engine cutscene. |
| 02:55 | Max Payne draws 4:3 whatever the TV: shown at 4:3 over black bars (`stretch_wide` option, off), checked in Ryujinx. |
| 03:00-03:10 | The game's developer mode (`T:\EnableDeveloperMode.txt`): Preview Levels; Part II and Part IIIb levels load and play on the PC. |
| 03:05-03:15 | Ten-minute unattended PC soak (boot, intro film, main menu, attract loop): alive at the end, no errors, 60 fps in menus and attract scenes, films at their own 30 fps, longest frame 18 ms outside films. Switch audio meter (`audio_meter = 1`) added and built. |
| 03:16 | Ryujinx: Part II through developer mode, audio meter on (run emu10): Part II loads and plays, sound throughout; both sides nearly equal in play. |
| 03:20-03:40 | The stereo check: XDK 3911 DirectSound takes mix bin masks, the layer read them as pointers, so 3D sounds never went through the HRTF. Fixed (3D voices on bins 6-10); checked on the PC (sides now differ up to 2:1). Meters count clamped samples; `MP_VOICE_METER` added: stacked full-level gunshots clamp 0.45 % of a 10 s window (unchanged, noted). |
| 03:42 | Switch NRO rebuilt with the sound fix. |
| 03:43-03:50 | Ryujinx: Part II again (emu11, the same levels as the PC) and Part IIIb (emu12): loads, plays at 60 fps, no errors; Max dies (no God mode) and the death screen is silent: the game stops its own sounds (voice meter's state counts, PC). Base patch regenerated (20 files, applies clean on 70a8ac6); reference diffs regenerated without user paths (`mp-nx-sound-vs-mp2.diff` now covers the whole sound layer). |
| 03:52-04:05 | Ryujinx: Part Ib (emu13) and IIIa (emu14) play, 60 fps, no errors, panning heard in the meter on the Switch build too; the PC runs Ib and IIIa for the game-time survey (1.0-2.3 ms a frame in play across every part); IIIa's missing HUD is the game's (the PC has none either). Emulator's developer file renamed `.off`. TESTING.md: the stereo fix, the developer menu, where to look for frame rate. |
| 04:05 | Package 0.1.2 (`out/package`, NRO c9039419..., built from 744d246; snapshot bdd9788, the same code): checked for personal details (none in the NRO, the texts, the installer or the snapshot; the ELF's debug information keeps build paths, its README says so). 0.1.1 moved to `out/old`. |
| 04:10-04:20 | A test sweep showed a PC log cut 50 s short: the PC host's heartbeat never flushed the 64 KB log buffer (the Switch host's does), so runs stopped by the scripts lost their end. Fixed. `tools/sweep_levels.ps1`: every level through developer mode on the PC; started 04:20. Base patch regenerated (applies clean), handoff row 15. |
| 04:20-06:05 | The level sweep: 67 entries over the six parts, every level loads and plays, no errors or warnings in any log, every last shot drawn as expected. Steady play at most 6.1 ms of game time a frame (`p1_l4-1`); 60 fps in every window. |
| 06:05-06:20 | Each level has one long frame in its first seconds (median 151 ms, up to 626 ms on the PC). Not the disk (no slow transfer). A PC sampling profiler (`host-pc/prof.cpp`, `MP_PC_PROF=1`; `tools/pcprof_report.py`) shows the longest is the game's own code, under its frame routine, just before the chapter's autosave; the game's timer caps a step at 0.1 s, so it is not a catch-up. Not changed (the game's work; the console should measure it). |
| 06:20-06:25 | PC profile of steady play (`p1_l4-1`): the runtime and layers are a few percent, the rest is the game's recompiled code spread thin; no host function worth hand work; LTO / PGO are the levers left (the user's word). `tools/sweep_play.py` splits the sweep into level start and play. Notes, TESTING.md updated. |
| 06:25-06:35 | The heaviest level's cost is particles (the snow: the particle system and its vertex buffer fill, a quarter to a third of the game thread's work); the C runtime's control-word math about 4 %. Emulator sweep of 12 chosen levels started 06:29 (`tools/sweep_ryujinx.ps1`). |
| 06:29-07:00 | Ryujinx, 12 chosen levels on the Switch build (`tools/sweep_ryujinx.ps1`): all load and run, no errors; captures match the PC's where the views coincide. Renderer load 33-155 draws a frame (`p1_l4-3` the most), MP2's chapter 1 level. The other 54 levels started 07:05. Base patch regenerated with the PC profiler (22 files, applies clean; handoff row 16). |
| 07:05-09:25 | Ryujinx, the other 54 levels: all load and run, no errors. With the first 12 that is every level of the game (Intro's two menu entries are one level) on both builds. Renderer load 9-202 draws a frame; `p2_l2b-2` the most (202, 2.0 MB of uploads), a third over MP2's heaviest. |
| 09:25-09:50 | The pictures, PC beside Switch: they match where the views coincide. Followed up with PC reruns (a shot every second or half second): `p3_l3-3`'s red cast on the PC was a hit flash caught by chance; `part0_level1`'s grey frame is the game's fade, the same on the PC. **The hit flash is blue on the Switch build in Ryujinx** (three levels) and red on the PC. A frame trace shows no draw of its own and no ramp call; the PC on the Switch's GL renderer draws it red; the deko3d and Vulkan renderers' colour code is the same. Open: the console decides (TESTING.md item 6). |
| 09:50-10:05 | Notes, TESTING.md (coverage, the flash item, the renderer's heaviest level) and README updated. Package 0.1.2 refreshed: the same NRO (c9039419...), snapshot of these docs; personal-details scan clean (a place name in this log's time note removed). `out/REPORT.md` written. |
