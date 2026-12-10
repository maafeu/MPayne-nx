# MPayne-nx: Max Payne (Xbox) for the Nintendo Switch and the PC

A static recompilation port of the original Xbox **Max Payne** (Remedy / Rockstar, 2001, NTSC-U `TT-003`): the
XBE's x86 code is translated to C++ and compiled for the Switch's ARM64 (and for Windows as a test build). The Xbox's
Direct3D 8 and DirectSound are rewritten over the host's GPU (deko3d on the Switch, Vulkan on the PC) and audio.

**This repository contains no game files and no code generated from them.** You need your own copy of the game.

## Installing

- **Web installer:** <https://maafeu.github.io/MPayne-nx/> builds the SD card folder from your own disc image (or
  extracted folder) and your own build of `MPayne-nx.nro`, all in your browser: nothing is uploaded. The page does not
  include the NRO, since it holds the game's recompiled code; [Building](#building) says how to make it.
- **Releases:** <https://github.com/maafeu/MPayne-nx/releases> (what changed in each version, and the source).

## Status (0.1.49, 2026-12-10)

- Switch build (deko3d renderer): runs on a real console. Handheld, at the system's 1020 MHz CPU clock, calm play
  holds 60 fps and fights drop to 30-47 fps; the heaviest levels ask for 1224 MHz while loaded. The console checks
  behind each release are in `docs/TESTING.md`.
  On a first play, shaders the card does not have yet are built in the background (0.1.48): an effect
  seen for the first time may appear a few frames late instead of freezing the game.
  The picture keeps the game's own 4:3 shape between black bars (0.1.49); `stretch_wide = 1` in the settings file
  stretches it over the whole screen, as earlier releases did.
- PC test build: boots, plays the films, menus and attract scenes; New Game, the Tutorial, and every level of every
  part (through the game's developer menu) load and play.

Every decision, measurement and fix is in `docs/MP-notes.md` and `docs/progress-log.md`.

## Game version

| Field | Value |
| --- | --- |
| Title ID | `0x54540003` (TT-003), NTSC-U |
| `default.xbe` | 5,152,768 bytes, SHA-256 `21540d3e5592ff89b7d89667d6217762f633d2bf03cad0630600a533d3d52435` |
| XDK | 3911 (D3D8 and DSOUND 3925) |

## Building

Requirements as for the kit (`docs/01-requisitos.md`): LLVM (clang-cl) and the Visual Studio Build Tools' headers for
the recompiler and the PC build, devkitPro with `switch-dev` for the Switch build, Python 3. `third_party/` holds
local copies of glslang, toml++, Dear ImGui, the Vulkan headers, SPIRV-Cross, the GL headers and uam (see
`third_party/README.md`); nothing is downloaded.

1. Extract the disc: `python tools/xiso_extract.py "<disc>.iso" <folder>`; copy its `default.xbe` to
   `exemplos/mp/assets/default.xbe`.
2. Recompile: `powershell -ExecutionPolicy Bypass -File ferramentas\recompilar.ps1 exemplos\mp`.
3. PC: `ferramentas\build_pc.bat exemplos\mp` (output `build\mp-pc\MPayne-nx_pc.exe <game folder>`).
4. Switch: `powershell -ExecutionPolicy Bypass -File tools\build_switch.ps1` (output `build\mp-dk\MPayne-nx.nro`).
5. On the card: `sdmc:/switch/MPayne-nx/MPayne-nx.nro` and the disc files in `sdmc:/switch/MPayne-nx/game/`. Start it from
   hbmenu while holding R on an installed game (title mode, all the memory).

## Credits and licences

- **XboxXBE-Recomp** by TGP482 (MIT): the recompiler and runtime.
- **COLD-FEAR-NX-PORT** by gerisson1996: the XboxSwitchPortKit this port is built from (its `kit/`), MIT; the D3D8 and
  DirectSound layers come from **Black-Android** (MIT, `exemplos/mp/LICENSE-Black-Android`).
- **MP2-nx**, now **MPayne2-nx** (the Max Payne 2 port on the same kit): its 37 fixes for the base, its deko3d / GL renderers, the
  render thread, the profiler and test tools, and its game layer, which this port's starts from.
- **uam** (deko3d's shader compiler, zlib; Mesa's nouveau code generator inside it, MIT), as carried by the
  renut-ultimate base with SwitchWakerHD's and banjo-nx's fixes; glslang, SPIRV-Cross (Apache-2.0), Dear ImGui and
  toml++ (MIT) under their own licences.
- Thanks to the ports whose methods and tools shaped this work: **Renut**'s renderer and **renut-nx** (the method,
  the console and emulator test practice), the renut-ultimate base, **sa2-nx**, **NetherSX2_nx**, **battd_nx** and
  the **bejeweled3-nx** / **zuma** ports. (Renut's Xenos renderer itself is not used here: this game is an original
  Xbox title, drawn through Direct3D 8.)
- This repository's own code follows the base's licence (MIT, `LICENSE`, `NOTICE`).
- **`installer/`**, the web installer page, is a copy of the renut-ultimate base's installer and stays under its
  licence, **GPL-3.0** (`installer/LICENSE`, its third-party notices in `installer/NOTICES.md`); MPayne-nx's changes there
  (`game.json`, `README_MP.md`) are GPL-3.0 too.

Do not distribute the game files, the generated code or a built NRO / exe: they contain the game's recompiled code.
