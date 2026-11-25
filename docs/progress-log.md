# MP-nx progress log

Times are the PC's local time (Alberta), 2026-11-25.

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
