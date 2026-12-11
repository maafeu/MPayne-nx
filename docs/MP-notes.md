# Max Payne (Xbox) — port notes

Every decision and game-specific fix of this port, with how it was found and tested. Newest last in each section.
(The task text calls this file `docs/MP2-notes.md`; that name belongs to the sibling Max Payne 2 port, so this port's
notes are `docs/MP-notes.md`, the `<SHORT>-notes.md` of the task with SHORT = MP.)

## The game

| Field | Value |
| --- | --- |
| Game | Max Payne (Xbox, Remedy / Rockstar, 2001) |
| Disc image | `Max Payne (USA).xiso.iso`, 1,738,866,688 bytes, an xiso (XDVDFS volume descriptor at sector 32) |
| Title ID | `0x54540003` (TT-003), region 1 (North America), certificate version 1 |
| `default.xbe` | 5,152,768 bytes, SHA-256 `21540d3e5592ff89b7d89667d6217762f633d2bf03cad0630600a533d3d52435`, built 2001-11-29 15:03:54 |
| Entry point | `0x000BC0A5` (retail key); kernel thunk `0x003B1F20` |
| XDK | XAPILIB, D3DX8, XGRAPHC, XBOXKRNL, LIBC, LIBCPMT **3911**; D3D8 and DSOUND **3925** |
| Code sections | `.text` 0x11000–0x346F30, `D3D` 0x346F40, `D3DX`, `XGRPH`, `DSOUND` 0x375620, Bink (`BINK*`), `XPP` 0x3AABE0 |
| Disc contents | `default.xbe`, `x_*.ras` archives (levels, data, English, streams: 1.25 GB), `attract*.bik`, `intro.bik`, `credits.bik` (Bink), `data/database/...` (wav music and sounds), 1,389 files |

There is no title update or DLC for this original-Xbox title (the task's `<UPDATE_AND_DLC>` was left unfilled):
nothing to extract into `update` or `dlc`.

## Decision 1: the base and the code generator (2026-11-25 00:30)

The task asks for a ReXGlue port from "the ultimate base (COLD-FEAR-NX-PORT)". What is on disk:

- Max Payne on this disc is an **original Xbox** title: an x86 `default.xbe` (Direct3D 8 on the NV2A, DirectSound on
  the MCPX). ReXGlue recompiles Xbox 360 XEX files (PowerPC, Xenos); it cannot read an XBE, and Renut's renderer
  translates Xenos command streams, not Direct3D 8.
- `COLD-FEAR-NX-PORT-main` is gerisson1996's Cold Fear (original Xbox) port on the **XboxSwitchPortKit** (`kit/`):
  TGP482's XboxXBE-Recomp (x86 -> C++, MIT) with Switch changes, Direct3D 8 and DirectSound rewritten over the host's
  GPU and audio, a Windows test build (`host-pc`). It is the tool this game needs.
- The same user's **Max Payne 2** port (`Desktop\Max Payne 2\MP2-nx`, same kit, finished 2026-11-24) handed the base
  a patch of 37 fixes (`Max Payne 2\out\mp2-nx-base-fixes.patch`, `HANDOFF.md`): XDK 5558, an x86 decoder written to
  avoid downloads (`tools/zydis-lite`), builds without VS 2022 or downloads, `tools/patch_gcs.py` for Ryujinx, OpenGL /
  deko3d / CPU renderers for the Switch (no NVK on this PC), the render thread, the thread and memory leak fixes, the
  console profiler, scripted input, log and wait-report fixes.

So MP-nx is the base's `kit/` copied to the repo root (its own layout, so a fix here is a plain patch against the
base's `kit/`), plus MP2's base patch applied (`git apply -p2`, commit 2), plus the local third-party trees MP2 copied
(`third_party/`, not in git: glslang, toml++, ImGui, Vulkan headers, SPIRV-Cross, GL headers, uam). The game folder
`exemplos/mp` starts from MP2's game layer (`exemplos/mp2/src`: the D3D8 and DirectSound layers with MP2's fixes to
them, rows 17, 26, 29-31 of its handoff), without MP2's own hooks (test levels, the Bink colour conversion, the
mouse). The ReXGlue-specific steps of the task (katamari's files, `tools/codegen.ps1`, `post_codegen.py`, the CG-13
and calling-convention censuses of PPC code, the Renut keys and tomls, the katamari Ryujinx folder) have no
counterpart here; each step that has one is done with the kit's tool and written down where it differs.

## Decision 2: XDK 3911 / 3925 (2026-11-25 00:40-01:00)

The kit knows XDK 5849 (and 5558 from MP2). Max Payne was built in November 2001 with XDK 3911 (D3D8 and DSOUND
3925): `xbe_symbols` with the 5849 signatures found 20 names, several of them false matches. Every function the host
replaces and every structure offset it reads was found by hand. New tools:

- `tools/xdk_match.py`: ranks the functions of a section for each name of the 5849 / 5558 signature files by their
  constants (NV2A methods, error codes and masks survive between builds; structure offsets do not), `ret` size and
  length.
- `tools/callers.py`: which functions of a section the game calls directly, how often and from where (the API entry
  points are the targets of the game's own calls).
- `tools/showfn.py`, `tools/ds_thunks.py`: print functions and the DirectSound C wrappers.

The disassembly comes from `sdk/.../tools/symbols/xbe2pe.py` (a flat PE with the recompiler's functions as exports)
and LLVM's `llvm-objdump` (the PC has LLVM 23). Each name in `config/game.toml` carries the address that proves it;
`sdk/XboxXBE-Recomp/xdk/3925/layout.toml` names the instruction behind each offset.

### What differs from 5849

- **The device** is a static object at 0x356990 (`D3D_pDevice` 0x359520 points at it, set by CreateDevice at
  0x34DF00), size 0x2B90. Push pointer +0, limit +4, **dirty flags +8** (5849 keeps them in a separate global),
  state flags +0xC (Begin's 0x800), time +0x1C, render target +0x40C, depth +0x410, pixel shader +0x414, vertex shader
  +0x470, base vertex +0x478, index buffer +0x47C, transforms +0x880, viewport +0xB00, material +0xB18, textures +0xBA0,
  swap count +0x2B60.
- **The back and front buffers are surfaces embedded in the device** (+0x2150 back buffer 0, +0x2168 front, +0x2180
  back buffer 1), not pointers. The layer hooks `GetBackBuffer` and `Present` and leaves those bytes alone.
- **The API**: `D3DDevice_Present(src, dst, window, dirty)` (0x347830, pops 16) instead of `Swap`;
  `GetBackBuffer(index, type, out)` and `GetDepthStencilSurface(out)` with out pointers; one
  `SetVertexShaderConstant(register, data, count)` (0x34B3A0, adds 96 itself) instead of the 1 / 4 / Fast forms;
  `Reset` (0x347D80) exists and the game calls it from three places.
- **Render states are numbered differently.** The game's own inlined `SetRenderState` (a switch at 0x2EF9D0) shows
  the split: simple states 0x00-0x51 go through the encode table at 0x3B2500 to `SetRenderState_Simple` (0x3498A0),
  deferred 0x52-0x73 to the store 0x3498D0 (`D3D__RenderState` at 0x356748), complex 0x74-0x8F to one function each.
  The deferred states are 5849's 92-125 in the same order (read from their consumers: fog 0x34C940 reads 0x52-0x57,
  lighting / specular 0x5C-0x5D, the material sources 0x34C060 read 0x5F-0x67, ambient 0x68-0x69, the point sprite
  setup 0x34C250 reads 0x6A-0x71); 3911 has no SWAPFILTER or PRESENTATIONINTERVAL. The complex functions were named
  by the hardware method each writes: PSTextureModes (device +0x420), VertexBlend, FogColor, FillMode (0x38C),
  BackFillMode, TwoSidedLighting, NormalizeNormals (0x3A4), ZEnable (0x30C), StencilEnable (0x32C), StencilFail,
  FrontFace (0x3A0), CullMode, TextureFactor (0xA60 x16), ZBias (simple states 0x4D-0x51), LogicOp (0x17BC),
  EdgeAntiAlias (0x320/0x324), MultiSampleAntiAlias / Mask (0x1D7C), **one MultiSampleType** (0x86: sets the render
  target again), ShadowFunc (0x1E6C), LineWidth, a state 0x89 (method 0x1D8C for some target formats: Dxt1Noise or
  SampleAlpha, unused by the game), YuvEnable (the control word), OcclusionCullEnable / StencilCullEnable (0x1D84),
  RopZCmpAlwaysRead, RopZRead, DoNotCullUncompressed. `src/d3d/d3d8.cpp` maps 3911 indices to the renderer's (5849)
  ones (`RsFrom3911`, checked by static_asserts) wherever it reads or writes `D3D__RenderState`.
- **Texture stage states**: 32 per stage at 0x356548, the deferred ones 0x00-0x15 through the fastcall store
  0x349950. 3911 orders the deferred ones **combiner first**: COLOROP 0, COLORARG0-2 1-3, ALPHAOP 4, ALPHAARG0-2 5-7,
  RESULTARG 8, TEXTURETRANSFORMFLAGS 9, then ADDRESSU/V/W 10-12, MAG/MIN/MIPFILTER 13-15, MIPMAPLODBIAS 16,
  MAXMIPLEVEL 17, MAXANISOTROPY 18, COLORKEYOP 19, COLORSIGN 20, ALPHAKILL 21 (5849 has the sampler states first).
  Found from the first picture: the intro film was white (stage 0's "COLOROP" read 1, DISABLE) and the next screen
  blocky (its "MAXMIPLEVEL" was an argument). D3D_InitDefaultState proves the order: its byte table 0x355328 holds
  WRAP for 10-12, POINT for 13-14, TEXTURE for 2 and 6, CURRENT for 3, 7, 8, and it then sets stage 0's state 0 to
  MODULATE and state 4 to SELECTARG1. BumpEnv 0x16-0x1B, TexCoordIndex 0x1C, BorderColor 0x1D, ColorKeyColor 0x1E are
  as in 5849 (each writes the matching hardware method). `TssFromGuest` in `src/d3d/d3d8.cpp` maps them.
- The render state defaults in the same function's table 0x355348 (states 0x39-0x8F) confirm the render state map:
  FOGEND / FOGDENSITY 1.0 at 0x55 / 0x56, LIGHTING TRUE at 0x5C, LOCALVIEWER and COLORVERTEX TRUE, the material
  sources COLOR2 / COLOR1 / MATERIAL at 0x60-0x67, POINTSIZE 1.0, POINTSIZE_MAX 64.0 at 0x71, PATCHSEGMENTS 1.0 at
  0x73; FillMode SOLID 0x77-0x78, StencilFail KEEP 0x7D, FrontFace CW 0x7E, CullMode CCW 0x7F, TextureFactor white,
  MultiSampleMask all ones, ShadowFunc NEVER 0x87, LineWidth 1.0 0x88, OcclusionCull and StencilCull TRUE.
- **Nothing may wait for the GPU**: KickOff (0x34BB30) writes PFIFO and spins, BlockOnTime (0x34BC80), SetFence
  (0x34BBE0), KickOffAndWaitForIdle (0x34BF60), BlockOnResource (0x34BF80) and MakeSpace (0x34BD70, reached through
  the reserve helper 0x34C010) are hooked. Every other routine that touches the GPU's registers (through the pointers
  at device +0x2304 / +0x2308) is reached only from CreateDevice, Reset, Release or Present, all hooked.
- **XPP** (input) is as in 5849: XInputOpen 0x3AC024, XInputGetState 0x3AC0A5, XInitDevices 0x3ACC6F, the gamepad
  type record 0x3AAC78 (the game passes it at 0xF717C), current / changed / previous at +0 / +4 / +8.
- **DirectSound** C wrappers adjust the interface pointer (IDirectSound -8, IDirectSoundBuffer -0x1C, streams +4) and
  call the C++ method directly. DirectSoundCreate 0x377393 (the singleton at 0x392100), DirectSoundCreateBuffer
  0x377431, IDirectSound_CreateSoundBuffer 0x377263, **IDirectSound_CreateSoundStream** 0x37723F (no
  DirectSoundCreateStream in 3911), DirectSoundDoWork 0x37672F. The buffer wrappers sit in the interface's order and
  match 5849's sequence by argument count; the ones the host uses were checked on their methods (config comments).
  Streams are driven through their media-object vtable (0x3D1B70: AddRef, Release, GetInfo, GetStatus, Process,
  Discontinuity, Flush), so the host's stream objects carry that vtable and the kit's `CDirectSoundStream_*`
  handlers are bound to its targets. The wrappers the host has no use for (cones, a listener factor) return S_OK by
  address (`src/game/dsound3911.cpp`).
- Resource creation, locking (Lock2DSurface 0x34FF30, the vertex buffer lock 0x354C20), the IDirect3D8 queries
  (0x354280-0x3546D0), XGraphics and the shader assembler stay recompiled.

### DirectSound: streams, not buffers

The first PC run stopped in the game's sound code (0x2B3280) after "buffers" whose size read as an address: the
function I had taken for DirectSoundCreateBuffer (0x377431) gets a stream description from the game (0x2B29A3:
flags 0x10 or 0, 3 packets, the format of a WAV media object). So 0x377431 is DirectSoundCreateStream, 0x377263
IDirectSound_CreateSoundStream (its object's constructor 0x376FDE stores the media-object vtable 0x3D1B70 at +0 and
0x3D1B64 at +4) and 0x37723F IDirectSound_CreateSoundBuffer. Music and speech come from `data/database/music` WAV
files through XWaveFile-style media objects (0x377A6D, software, left recompiled) into those streams.

## The PC build

- Build: `ferramentas\build_pc.bat exemplos\mp` (LLVM clang, `build\mp-pc\MP-nx_pc.exe`); run: `tools\run_pc.ps1`
  (`-Seconds`, `-Shots`, `-Script` with `TRACE` / `SHOT` / button steps; scripts in `tools\scripts`); shots:
  `tools\shots.py` (PNG and a contact sheet).
- 2026-11-25 01:20: the intro film (`intro.bik`), the legal screen, the main menu and the attract scenes draw
  correctly. 01:24: **gameplay** (`tools/scripts/newgame.txt`: the menu's DOWN from the first entry lands on
  Tutorial, so it is the tutorial level): Max in the snowy alley with the HUD and the tutorial's prompts, 30 fps with
  the game taking 2.3-2.5 ms a frame (the PC caps at 30 by the base's default).

## The file-access replay (New Game stopped at the first level; fixed 02:15)

**Symptom.** New Game showed the first graphic novel page; the next press (loading Part 1's prologue) ended in
`KeBugCheck`. The runtime's throw log (now with the type, the object's strings and the guest call chain) showed
`S_LoaderException_InvalidFile` for `weapons\reload_jackhammer.wav`, re-wrapped up to
`X_AnimationMessagesException_MessageParsingFailed`, then the game's fatal path.

**Before that**: the first C++ exception had also reached an address with no function: 0x2D29FC, the C runtime's
`_except_handler3`, pushed as an SEH handler (0x2C89C8) but swallowed by a function the analysis decoded from its
8-byte "VC20XC00" marker. `config/game.toml` now names it in `[functions]` and marks the marker as data
(`tools/seh_scan.py` checks every pushed SEH handler: it was the only one).

**Cause.** The sound loader (0x2B7420) read 4 KB through the game's file object and found no `RIFF` header: the bytes
(`11 32 09 00 ...`, Xbox ADPCM blocks) are not in the loose WAV and are found only in `x_data.ras`. The game has a
**file-access replay** (0xF3820 / 0xF3890 / 0xF3930): `StartReplay(name)` (0xF3FC0 -> 0xF3E60) opens `D:\<name>` —
`sharedDB.max` at boot, `part0_level1.max` and so on per level, all inside the archives — and switches to replay mode
(`[0x513354] = 2`); from then on every file that is not in the archives' index is served from that recording, in the
recorded order, whatever name is asked for (the fake `FILE` 0x50B2F0). A seek optimisation for the DVD: any difference
in the order or size of the game's requests shifts every later file. Something in the port's run differs from the
recorded one (not the Z: cache: an empty one gave the same failure), and the first level's loader got another
sound's bytes.

**Fix** (`src/game/mp.cpp`, `MpStartReplay`): StartReplay does nothing, so replay mode never starts. The files the
replay would have served are the disc's loose `data\database\sounds` and `music` WAVs (the archive lookup 0xEB170
returns nothing for them, so the game opens them from the disc, as Max Payne's PC version does); everything else comes
from the archives as before. Checked on the PC: New Game -> graphic novel -> Part 1's prologue (Max's house, "New
Jersey, three years ago"), autosave, play at 60 fps; the level loads in about 3 s.

Found on the way: the XBE's init flags are 3 (mount **and format** the utility drive Z:), but the runtime keeps Z: between
runs (MP2-nx chose not to format: its level cache is large and the title overwrites it). Not the cause here, but Max
Payne copies sounds from the disc into Z: and reads them back, and a copy cut short (the game closed mid-load) would be
read whole at the next start. **Decision (02:43)**: as the Xbox does, Z: starts empty — `game::FormatUtilityDrive`
(`src/game/mp.cpp`, called from `game::Init`) empties the port's own `hdd/Z` folder before boot (PC: 78 entries, about
5 MB of sounds copied again in a session). The base keeps its behaviour; the handoff names it as an option.

## Settings and test aids added (02:30-02:45)

- **Stock clocks by default** (`host-switch/main.cpp`): MP2-nx shipped `cpu_clock = 1581`, `mem_clock = 1600`; the
  user's target is 60 fps at stock clocks, so both are 0 (the system's). Also needed for Ryujinx, which stops at the
  clock service's SetClockRate.
- **In-run A/B** (`ab_seconds`, `ab_target` in the settings; test aids, never written back): every `ab_seconds` the
  run switches between half A and half B of the named target and logs the half (`ab: half N A|B target T: fps, frame,
  game, longest`). `none` is the control (nothing changes between halves). `package/MP-nx_ab.toml`: 30 s halves of
  `none`. Checked on the PC and in Ryujinx.
- **A malformed settings file is reported** (both hosts): it used to leave every setting at its default silently (a
  missing newline in the first A/B file did exactly that).
- **Package settings** (`package/`): `MP-nx.toml` (shipped), `MP-nx_play.toml` (the same, every diagnostic off: they are
  only ever on when a file or line asks), `MP-nx_ab.toml`.

## The picture's shape: 4:3 over black bars (02:55)

The kit tells a title its TV is widescreen when the output is 3:2 or wider, and the renderers then show the frame at the
output's shape — right for MP2, which draws anamorphic 16:9 when told so. **Max Payne ignores it**: on the PC, the
main menu's frames told widescreen and told 4:3 (`MP_43=1`, a new PC test switch) are byte-identical, and a gameplay
frame from the same save has the same field of view either way. So the Switch build was stretching a 4:3 picture
over 16:9 (everything a third too wide). `src/common/aspect.h`: the frame is shown at 4:3 (960x720 in the middle of
1280x720, black bars), the game's own proportions; **`stretch_wide = 1`** in the settings fills the screen instead (a
picture change: the user's choice, off by default). Checked in Ryujinx (the renderer's `*_screen.bmp`).

Also seen in that emulator run: "Unable to load saved game" on Resume Game. The save it loaded was written at the very
second the previous emulator run was stopped by the test script (2:39:40, the end of its 200 s): a save cut short by
the harness, which the game reports with its own message. Resume Game works on the PC.

## Reaching every part: the game's developer mode (03:00-03:10)

The game probes `T:\EnableDeveloperMode.txt` at boot. With that file in the port's save folder
(`hdd/E/TDATA/54540003/`, a test aid only: it adds a `[developer]` entry to the main menu, so it is renamed `.off`
after testing because it shifts the menu for the other scripts), the entry offers God Mode, Get Bullet Time, Get All
Weapons, Display FPS, gamma / contrast / brightness and **Preview Levels**: Intro, Part Ia, Ib, II, IIIa, IIIb, each with
its levels. `tools/scripts/make_dev_level.py PART LEVEL out.txt` writes a script that loads one and plays a little.

Checked on the PC (the archives each part reads): Part I (`x_level1.ras`, through New Game: the prologue), Part II's
Hotel (`x_level2.ras`, `p2_l1-2`), Part IIIb's Aesir building (`x_level3.ras`, `p3_l5-3`): each loads (its replay
skipped), plays at 60 fps with the game at about 2 ms a frame, walking, firing and taking damage drawn as expected.

## Every part on both builds, and the PC's game time (03:50-04:05)

Through developer mode, the same scripts on the PC and in Ryujinx (`tools/scripts/dev_part*.txt`, `*_switch.txt`):

| Part (level) | Switch build, Ryujinx | PC: the game's own code a frame in play |
| --- | --- | --- |
| I, prologue (New Game) | plays (runs 7-8) | 2.0-2.1 ms |
| Ib, Tenement Buildings B-2 (`p1_l3b-2`) | plays, autosave, run emu13 | 1.0-1.1 ms |
| II, Hotel (`p2_l1-2`) | plays, runs emu10-11 | 1.6-1.9 ms |
| IIIa, Drug Trip (`p3_l1-2`) | plays, run emu14 (no HUD: the PC has none there either, a dream level) | 1.8-1.9 ms |
| IIIb, Aesir building (`p3_l5-3`) | plays until Max dies, run emu12 | 2.1-2.3 ms |

No errors in any log; 60 fps in every window of play on both. Each part has one frame of 17-28 ms of game time just
after the level starts (first use of its sounds and textures). For the console: MP2-nx's heaviest level took 3.5 ms
on the PC and 15-18 ms on this console at 1020 MHz, about five times; by that ratio Max Payne needs roughly 8-12 ms a
frame of its 16.7, and the level-start frame could be a hitch of 100 ms or more. An estimate from a proxy: the console
decides (TESTING.md says where to look). **The level sweep below has the whole picture**: these windows were measured
from the load line, and most of them missed each chapter's longest frame (up to 626 ms on the PC).

## The PC log lost its end (fixed 04:15)

The log is buffered (64 KB, `core/log.cpp`, MP2-nx's choice: flushing every line cost the console frames); warnings and
errors flush at once and the Switch host's 5 s heartbeat flushes the rest. The PC host's heartbeat did not, so a PC run
stopped from outside (every scripted test run ends with a kill) lost up to 64 KB of its end: the 10-minute soak's log
stopped about 100 s early, and the first level sweep's Nightmare run kept nothing after its load. `host-pc/main.cpp`
flushes with the heartbeat now. The Switch build was never affected.

## Every level on the PC: the level sweep (04:20-06:05)

`tools/sweep_levels.ps1` loads every level of every part through Preview Levels, one PC run each with the same short
script (wait for the load, press A through the opening, walk, fire, take a shot), and `tools/sweep_play.py` splits each
run's frame times into the level's start and the play after it. 67 entries over the six parts (Intro 2, Ia 14, Ib 12,
II 14, IIIa 14, IIIb 11; the Intro's two load the same level):

- **Every level loads and plays**: alive at the end, no errors and no warnings in any of the 67 logs. A contact sheet of
  the last shots shows each level's scene drawn as expected; a few end on the death screen (no God Mode in the walk),
  one on a graphic novel panel.
- **Steady play** (the 300-frame windows after the start): the game's own code at most 6.1 ms a frame over a window
  (Part Ib's `p1_l4-1`, the snowy street; most levels 1-4 ms). Every window holds 60 fps, but five levels have one
  longer frame: 189 ms in `p2_l4-3`, in a window with an A press and the PC harness's screenshot (not looked into
  further), and 41-62 ms in four others.
- **Level start**: each level has one long frame in its first seconds, median 151 ms, 49 of 67 over 100 ms, at most
  626 ms (`p3_l3-1`), 300-610 ms in seven levels. There are two kinds:
  - The level's first frames, once the 3D scene starts for good. A level can open in 3D, go back to 2D for the graphic
    novel's panels and start at the last Reset with a depth buffer.
  - The longest ones: a frame just before the chapter's autosave. The save starts with the time zone query that dates
    it, then writes `T:\LastSave.txt` and `U:\<save>\SaveMeta.xbx`, `SaveImage.xbx` and `SaveData.Mps` (254 KB).
- **Not the disk**: no file transfer took over 8 ms anywhere (the kernel logs slower ones).
- **Profiled** (the PC profiler below, every thread sampled), `p3_l3-1`:
  - The long frame is 737 ms of the game thread busy in the game's own code: 163 samples, none waiting, none in the
    runtime's or the layers' code.
  - It runs under the game's frame routine (0x19CB0, from the main loop) across many of the game's subsystems
    (0x286310, 0x95F90, 0x15F690, 0x176080, 0x1B3C70 ...).
  - It ends 0.4 s before the save's time zone query, and the save's file code (0x42000-0x44000) is not in it.
  - The game's frame timer (0x17A30) caps a step at 0.1 s and averages the last frames, so this is not a catch-up of
    lost time.

  What the game computes there was not found. It is the game's own work, the same on any host, so the console will show
  it longer: by MP2-nx's PC-to-console ratio (about 5×), up to about 3 s once per chapter start and 0.5-1 s typically.
  A console profile (TESTING.md) is how to see it there. Removing it would change the game's behaviour: a decision.

## A profiler for the PC test build (06:10)

How it works:

- `MP_PC_PROF=1` (`host-pc/prof.cpp`). Every millisecond, each of the process's threads that ran over a quarter of the
  last one is paused, its stack walked with the unwind data (seven exe frames kept) and resumed.
- `MP_PC_PROF_ALL=1` samples every thread, to see where one waits.
- Records go to `logs/mp_NNN.prof` beside the log.
- `tools/pcprof_report.py logs/mp_NNN.log --from S --to S [--guest] [--timeline]` names the frames from the run's PDB:
  recompiled functions are `sub_<Xbox address>`.
- The PDB names only public symbols, so a sample in a file's static function shows under the public function before it
  (`gpu::CreateThreadedBackend` is the D3D layer's hand-off code, `kernel::InitKernelData` the kernel's exports).
- It shows what a stretch is made of. The PC's costs are not the console's.

Steady play in `p1_l4-1` (the sweep's heaviest window, 32 s): of the game thread's working samples, the runtime and the
layers are a few percent:

| Where | Share |
| --- | --- |
| The D3D layer's hand-off to the render thread | about 2.6 % |
| The PC harness's command file, polled under `input::Poll` (not in the Switch build) | about 3 % |
| Indirect-call lookup (`x86_icall`) | 1.5 % |
| `mem::Query`, reached every frame through GlobalMemoryStatus and MmQueryStatistics | under 0.1 % |

The rest is the game's own recompiled code, spread over many functions (none over 3.5 % self). No host function is
worth hand work, and the recompiled code's cost depends on how it is compiled. The Switch build already compiles it at
-O2, tuned for the A57 by devkitPro's toolchain. The two levers left are LTO and PGO (`PORT_LTO`, `PORT_PGO`, from
MP2-nx), which wait for the user's word. Hand-written functions wait for a console profile.

**Candidates for the console profile** (PC samples only, nothing changed):

- The C runtime's float control: `_control87` (0x2D2164: `fnstcw`, mask, `fldcw`) is 1.9 % self of all samples.
  Its callers are runtime math functions of the floor / ceil kind (0x2C85AB: save the control word, check for NaN or
  infinity, error path code 0xB, restore; 0x2D1E6E / 0x2D1FFF: the math error path). Each call does two or three
  control word round trips. With the callers, about 4 % of the game thread's work in `p1_l4-1`. The generator's
  `fldcw` is only a store (`ctx.fcw`), so the cost is the guest calls themselves. A host replacement with the same
  results is the kind of hand work the console profile should confirm first.
- A 36-byte copy (0x11630, 1.8 % self) and the vector helpers beside it (0x11770-0x119CC): the game's own small
  routines, called very often. LTO would let them inline into their callers (MP2-nx's reason for `PORT_LTO`).
- **Particles make the snowy street heavy**. In `p1_l4-1` the game thread did about 1,720 working samples, outside
  its present and pacing:
  - The particle system (0x280000-0x284000, `PS_ParticleSystem`: its file loader's message is referenced at 0x2806AC)
    is in 380 of them, about 22 %.
  - The particle vertex buffer fill (0x2E8000-0x2EB000, `P_XboxParticlePrimitive`: "particle vb fill" at 0x2EA707) is
    in 190, about 11 %, partly the same samples.

  So about a quarter to a third of that level's game time is its falling snow. The game's particle data has detail
  levels (`AvailableInDetailLevels` 0-2, checked by the shared database). Lowering the detail would change the
  picture: a separate setting and the user's decision, not done.
- What a level asks of the Switch renderer (`tools/emu_draws.py`, from the deko3d renderer's 300-frame lines in
  Ryujinx; these are what the game submits, not timings): 33-155 draws and 0.2-1.3 MB of uploads a frame over the 17
  levels counted first. The most is `p1_l4-3` (about 153 draws, 1.3 MB), then the snowy street `p1_l3-1` / `p1_l4-1`
  (about 125) and `p3_l7-3` (110). MP2-nx's chapter 1, at about 150 draws, held 60 fps on the console with the same
  renderer, so the renderer's load is within what has been seen to work. Over all 66 levels (below) the range is 9-202,
  and only `p2_l2b-2` (202) and `p2_l2a-2` (161) go past that. The risk for 60 fps is mostly the game's CPU time.

## The Switch build in Ryujinx, level by level (06:29-07:00, then the rest)

`tools/sweep_ryujinx.ps1` runs chosen levels on the Switch build in Ryujinx, one emulator run each, through the
developer menu with the Ryujinx timing of `make_dev_level.py`. The emulator SD has had no `MP-nx.toml` since 03:07 (an
earlier run found none and left it so), so these runs use the built-in defaults. In what matters these equal the
shipped settings: 60 cap, vsync, adaptive cap, render thread, cores, stock clocks. The one warning in each log says
so. Emulator frame rates are not kept.

The first 12, chosen for weight and variety:

- the heaviest levels on the PC (`p1_l4-1`, `p1_l4-3`, `p2_l2b-1`)
- the longest chapter start (`p3_l3-1`)
- the first and last levels (`p1_l1-1`, `p3_l7-3`)
- the red dream scene (`p3_l2b-3`)
- five others (`p1_l3-1`, `p1_l2b-1`, `p2_l4-1`, `p3_l2-1`, `p3_l6-1`)

Results:

- Every one loaded and kept running, with no errors.
- Their last frame captures beside the PC's: where the two show the same view (`p1_l1-1`, `p1_l2b-1`, `p1_l4-3`,
  `p2_l4-1`, `p3_l7-3`) the pictures match, with the same textures, lighting, fog and HUD. The others are different
  moments of the same level (the emulator's timing puts Max elsewhere), with nothing drawn wrong.

**The other 54 (07:05-09:25)**, run unattended the same way. The developer menu's 67 entries are 66 levels: Intro's
two entries both load `part0_level1`. So every level of the game has now run on both builds.

- All 54 loaded and kept running with no errors; the one warning in each log is the missing settings file.
- The renderer's load (`tools/emu_draws.py`, from the deko3d renderer's own counters; no emulator times): 9-202 draws
  and 15 KB-2.0 MB of uploads a frame. Most levels are 25-100 draws. The heaviest are `p2_l2b-2` (202 draws, 2.0 MB),
  `p2_l2a-2` (161, 1.4 MB), `p1_l4-3` (153, 1.3 MB), `p2_l2a-1` (125-130) and `p1_l3-1` (126). MP2-nx's chapter 1
  held 60 on the console at about 150 draws with this renderer, so `p2_l2b-2`'s 202 is a third over that.
- Pictures, the PC's last shot beside the Switch build's (`tools/sweep_ryujinx.ps1` keeps the last capture; three
  contact sheets): where the views coincide they match. Three differences were followed up:
  - `p3_l3-3`: the PC's shot had a red cast, the Switch build's none. A PC rerun with a shot every second (log
    mp_124) reached the same console room with no cast (red/green 0.99): the PC's shot had caught a hit flash.
  - `part0_level1`: one Switch capture is flat grey inside letterbox bars. The PC shows the same frame after the load
    (mp_125, a shot every half second): the game's own fade from white.
  - `p2_l2b-2` and two more (`p3_l5-3`, `p3_l5b-1`): a **blue cast over the whole screen, HUD included**, each time
    just after Max was hit. Below: the emulator's.

### The hit flash is blue on the Switch build in Ryujinx: the emulator's vertex colours (09:25-10:10)

When Max is hit, the screen flashes red for a moment. On the PC it's red. The sweep's `p3_l3-3` shot caught it, and
two reruns of `p2_l2b-2` with a shot every second caught it at 82.7 s, peaking at a mean colour of (91, 21, 19) and
fading through (68, 27, 24). In Ryujinx, the Switch build's captures right after a hit show a blue cast instead:
(31, 28, 58) in `p2_l2b-2`, the PC's fading flash with red and blue exchanged. That holds in both the game's own frame
(the guest capture, before the colour ramp) and the screen capture.

**How the game draws the flash.** The PC build's frame trace (a `trace` file beside the exe, log mp_127, frames traced
every 0.2 s through the hit) has one draw in the red frame that the frames after it lack: an indexed quad (6 indices),
FVF 0x142 (position, **vertex colour**, one texture), alpha blended (SRCALPHA / INVSRCALPHA), stage 0 colour =
texture × vertex colour, alpha = vertex colour. So the flash's red is a D3DCOLOR in its vertices. No colour ramp call
in the traced frames, and the Switch's guest capture, taken before the ramp, is already blue.

**Every vertex colour is swapped in these emulator runs, not only the flash.** The HUD's bullet-time hourglass is
vertex-coloured. Its bright pixels average (106, 112, 116) on the PC and (118, 111, 103) on the Switch build, in all
three levels measured (`p1_l1-2`, `p2_l2b-2`, `p3_l5-1`): red and blue exchanged. Most of the game's vertex colours
are white or grey, which a swap leaves unchanged, so nothing else showed.

**The cause is the emulator, not the port**:

- The deko3d renderer gives every D3DCOLOR vertex colour (`DXGI_FORMAT_B8G8R8A8_UNORM`) deko3d's
  `DkVtxAttribState.isBgra` (`dk_backend.cpp` `VertexFormat`, then `attribs[r].isBgra`). That is the hardware's
  VERTEX_ATTRIB_FORMAT bit 31, which swaps R and B on the way in.
- The console honours that bit, and upstream Ryujinx ignores it, so vertex colours come out swapped in the emulator
  only. banjo-nx's deko3d FAQ records this; the Peggle 2 and Banjo ports met it.
- The fork's source in `Desktop\Ryujinx\src` has the fix (`StateUpdater.UpdateVertexAttribState`, 2026-10-20). But
  the `publish\Ryujinx.exe` these runs use (a single-file build, Vulkan backend) evidently doesn't apply it: it shows
  exactly the swap. It wasn't rebuilt here, since that's outside this port's folders.
- The PC draws the flash red with its Vulkan renderer and with the Switch's OpenGL renderer (`MP2_GL=1`, run mp_128:
  (66, 28, 24)). Both take the colour as BGRA, so the layer hands over the right bytes.
- The constant packing for lights, materials, ambient, fog, texture factor and blend colour is line for line the same
  in the deko3d and Vulkan renderers (`Color`, `FillFogConstants`, the first 185 lines of the state code).

Not changed: the port asks the GPU for the right thing. On the console the flash should be red and the hourglass
pale blue; TESTING.md item 6 checks it. For the emulator: rebuild `Desktop\Ryujinx` from its source (the user's or
the Ryujinx owner's call). Until then, judge vertex colours in Ryujinx captures with care, as banjo-nx's FAQ says.

## The task's ReXGlue checks, as they apply here

- **CG-13 (float flush mode)**: the ReXGlue Switch build runs Xenon float code in the host's flush-to-zero mode. This
  kit never touches the host's mode: `ldmxcsr` only stores the guest's MXCSR in the context (`codegen_fp.cpp`), the
  PC and the Switch both run with denormals kept (FPCR.FZ off on the A57, the C runtimes' default on the PC), and
  Max Payne's code has no `ldmxcsr` at all (its 0x1F80 default: no FTZ / DAZ, like the Xbox's). The x87 code's
  precision control (`fldcw`, about 40 sites) is followed by the generator. So there is nothing to count: the
  Switch build computes denormals as the Xbox does.
- **Calling-convention censuses** (`cc_entry_census.py`, `cc_exit_census.py`): they check ReXGlue's PPC register
  liveness claims for its machine-optimised copies. XboxXBE-Recomp keeps every x86 register in the context across
  calls and has no liveness-based copies, so there is no claim to check.
- **The 3911 signatures**: `xbe_symbols --sign` over this config wrote `xdk/3925/signatures.toml` (127 functions,
  2 anchors, 12 data); a fresh `xbe_symbols` scan of the XBE with it reproduces every bound address of the config.

## Sound: an output meter on both hosts (01:45, 03:05)

Nobody listens to a test run, so both hosts can log the output's level: `MP_AUDIO_METER=1` on the PC
(`host-pc/audio.cpp`), `audio_meter = 1` in the settings on the Switch (`host-switch/audio.cpp`, a test aid read but
never written back): every 10 s the RMS and peak of each side and the share of silent 10 ms blocks. The Switch's line is
taken after the 5.1-to-stereo fold, so it is what the speakers get, and its two sides show whether the game's mix is
stereo (positional sounds pan) or the same on both sides. Both lines also count the samples the fold clamped.
`MP_VOICE_METER=1` (the PC) logs every 10 s each voice that played: its source peak, its largest speaker gain, its
volume and headroom.

## The stereo check: 3D sounds did not pan (fixed 03:40)

The first Switch run with the meter (Part II, run emu10) showed the two sides within 1-6 % of each other through play.
Cause: **XDK 3911's DirectSound takes a mix bin mask** in `DSBUFFERDESC` / `DSSTREAMDESC` (offset 16 / 20; bit n is
bin n), where 5849's takes a `DSMIXBINS` pointer. The library (0x375A6A, reached from 0x376801 for buffers and
0x376BE3 for streams) gives a 3D voice bins 6-10 whatever the mask (0x7C0: the crosstalk pairs, which the HRTF's two
ears feed, and the I3DL2 send) and a mask of 0 the default of its channel count (table 0x37F408: mono 0x3F, stereo
0x3, 3: 0x7, 4: 0x33, 5: 0x37, 6: 0x3F). Max Payne zeroes both descriptors (`rep stosd` at 0x2AF671 and 0x2B2995),
so it always gets the defaults. The layer read the 0 as "no bins" and put every voice on the front pair: the 3D
voices played dry and centred, never through the ears.

Fix (`sound/mixer.cpp` `SetBinMask`, `MP_DSOUND3911` in `sound/sound.h`): a 3D voice gets bins 6-10 as on the Xbox, so
the mixer's existing HRTF path places it (the front crosstalk pair on a stereo output, the back pair joins in 5.1;
bin 10, the I3DL2 send, is dropped, and the game never sets an I3DL2 listener). A 2D voice with mask 0 stays on the front
pair: its 0x3F default (a mono sound on all six speakers) would come out 2.7 times as loud through the stereo fold
(`L = FL + 0.707 C + BL`), and how the Xbox's own stereo output treats the centre and back bins is not known here.
Checked on the PC, same script before and after: off-axis sounds now differ by up to 2:1 between the sides (0.0098 /
0.0049 RMS) where they were equal.

**Observed, not changed**: firing in Part II's Hotel stacks up to eight 3D gunshot voices at full level (source peaks
about 1.0, gain up to 1.0, 0 dB headroom, which 3911 also gives 3D voices: 0x376801), and the fold clamps about 0.45 %
of the samples of that 10 s window (4331 of 960000); the same before the fix. Whether the Xbox clips there too is
unknown. A limiter would change the sound: the user's decision, not done.

**Silence after Max dies is the game's**: in Part IIIb (no God mode) Max is shot and the death camera circles him under
"Press A to load the last saved game"; the output is silent there on the Switch build (Ryujinx, run emu12) and the PC.
The voice meter's state line shows why: 0 buffers playing, one stream the game paused itself (`Pause(1)`) and one it
stopped feeding, none held by the layer. DirectSound 3911's `Pause` honours 1 and 0 only (0x37CBE2), and Max Payne passes
nothing else (0x2B358E, 0x2B60B7), so the layer's reading of other values never matters here.

## The user's decisions of the afternoon (2026-11-25 16:42-)

The user: a console run ("go ahead and arrange it"), `stretch_wide` on, the gunfire limiter on, Ryujinx rebuilt, and
the question whether to turn on PGO and LTO.

### Stretched to the screen (`stretch_wide = 1`, shipped)

On in the three shipped settings files (`MP-nx.toml`, `_play`, `_ab`); the code's default stays 0, the game's own 4:3
between black bars, so the choice lives in the settings and `stretch_wide = 0` gives the original proportions back.
No other change: the frame is drawn as before and only shown wider (`src/common/aspect.h`).

### The limiter (`audio_limiter = 1`, shipped)

Before it, heavy gunfire (up to eight 3D gunshots at full level) made the stereo fold clamp about 0.45 % of a 10 s
window's samples (above: hard clipping). `src/audio/limiter.h`, used by both hosts' `Fold` just before the 16-bit
clamp: a stereo-linked peak limiter with a 1 ms look-ahead. For each frame the gain it needs to stay under the
ceiling (0.99, -0.09 dB) is known 48 frames ahead; the gain played is the mean, over 48 frames, of the window's lowest
need, released back towards 1 with a 60 ms time constant. That mean never rises above the need of the frame it scales,
so the ceiling holds without clipping, and the gain moves in steps of about 1 % a frame at most. Where nothing reaches
the ceiling the gain is exactly 1: the samples pass unchanged, 1 ms later. A game option (`audio_limiter`, written to
the settings file; 0 in code), applied at start through `audio::SetLimiter`; with `audio_meter` (Switch) or
`MP_AUDIO_METER` (PC) the meter adds a line: `audio: limiter lowered N of M frames, deepest X dB`.

- Synthetic check (a 3 s test signal with a burst of peaks to 2.5): output peak 0.990, no sample changed more than
  0.6 s away from the burst, largest gain step 0.012 a frame.
- PC, Part II's `p2_l1-2` firefight, the same script as the run that clamped 4331 samples (log mp_130): **0 samples
  clamped** in the heaviest 10 s window, 128,291 of its 480,000 frames lowered, deepest -4.5 dB; the next window 57,252
  frames, -1.3 dB; every quiet window 0 frames lowered. A ceiling of 1.0 was tried first (mp_129): 34 samples landed
  exactly on the 16-bit limit and the meter counts those as clamped, hence 0.99.
- Cost: a few operations a frame on the audio thread; the window scan (48 values) only near a peak.
- Ryujinx, the Switch build (run emu_limiter, the same level and script): 154,022 frames lowered in the heaviest
  10 s, deepest -4.1 dB, 0 clamped; the settings log shows `audio_limiter = 1` and `stretch_wide = 1`, and the
  renderer's screen capture fills 1280x720 with no bars.

### Ryujinx rebuilt from the fork's source (17:15-17:30; the user: "download SDK 10.0.301 plus its packages")

First found blocked: no .NET SDK on this PC (only the 8.0 runtime) and no NuGet cache, while the source in
`Desktop\Ryujinx` asks for SDK 10.0.301 (`global.json`). With the user's word: the SDK as Microsoft's portable zip
(`dotnet-sdk-10.0.301-win-x64.zip`, 297 MB, from builds.dotnet.microsoft.com; its SHA-512 checked against Microsoft's
.NET 10 release list), unpacked into `Max Payne\ext\dotnet` (no installer, nothing system-wide); packages restored
from nuget.org and the fork's LibHac feed into `Max Payne\ext\nuget` (`NUGET_PACKAGES`), telemetry off, the CLI's
home in `ext\clihome`. Built as the fork's CI publishes (`dotnet publish -c Release -r win-x64 -p:DebugType=embedded
-p:ExtraDefineConstants=DISABLE_UPDATER src/Ryujinx --self-contained`) into **`Desktop\Ryujinx\publish-fork`**, about
4 minutes. The shared `publish\Ryujinx.exe` is left as it was (the other ports' runs use it).

The fork's `BANJO-NX.md` says its test build was `dotnet build ... -o build`, a folder; the shared exe is a 73 MB
single-file publish, so it was evidently not that build, which fits the swap.

**The vertex colours, same NRO, same level and script (`p2_l1-2`), old exe against the rebuilt one** (runs emu_limiter
and emu_fork, capture 0006, the HUD's hourglass): old exe mean RGB (122, 115, 106), red over blue by 16, pinkish;
rebuilt (110, 115, 119), blue over red by 9, the pale blue the PC shows; the health figure loses its warm cast too.
**The rebuilt Ryujinx honours deko3d's `isBgra`, and the port's colours are right**: the swap was the shared exe's.
`tools/run_ryujinx.ps1 -Exe publish-fork\Ryujinx.exe` runs it. The newer build migrates the data folder's
`Config.json` (version 70 to 73); the original is put back after each such run (copies in `out/old/ryujinx_mp_config`),
so the shared exe still reads it.

### The console: asleep during the upload (16:55)

No other port session was running (ListAgents: none), so the console was free. It was on the Home menu, the
full-memory tile (Arkanoid - Eternal Battle) selected, sys-botbase 2.5 answering. `sdmc:/switch/MP-nx` did not exist:
made (`mkdir`), and the game folder (1,389 files, 1.66 GB) went up through sys-ftpd-light at about 1 MB/s (MP2's
receiver did 2.4). After four of the large archives the console stopped answering: sys-botbase and the file server
both timed out from 16:55, through five minutes of retries. The console, handheld and on the Home menu, had had no
press since about 16:44: the system's auto-sleep, which nothing over the network can undo. A press on the console wakes
it; the upload then goes on where it stopped (`put-tree` keeps whole files and redoes the cut ones), with a harmless
press every few minutes so the Home menu does not sleep again.

`tools/switch_remote.py` here is MP2-nx's, plus `mv`: a rename inside the port's folder, refused when the new name is
taken. The developer menu's file is needed on the card for the level runs and must be switched back off after (as on
the PC and the emulator's card, by renaming it `.off`); the tool still has no delete.

### On the console (runs c1-c3, 18:26-19:03 PC time; the console's clock an hour behind)

How each run went: the Home menu read on a screenshot (the selected tile "Arkanoid - Eternal Battle", the full-memory
tile), `launch-r` (A with R held), the title checked (`010091D01597C000`, hbmenu's host), the hbmenu entry "Max Payne /
Author: MP-nx" read on a screenshot, A, the title checked again; closed with HOME, X, the dialog read, A; logs fetched.
The first sys-botbase press after a launch is lost (the base's note), so every menu step was checked on a screenshot.
On the Home menu the D-pad wraps (left on the first tile went to the row's end), so the keep-awake press during the
upload was a left-stick click, checked to do nothing there.

**The clocks were not stock.** Every run's log starts `clock: CPU measured at 1581 MHz before any change`: the
Horizon-OC profile MP2-nx's session placed on 2026-11-23 for `010091D01597C000` (`handheld_cpu=1581`,
`docked_cpu=1581`, `handheld_mem=1600`) holds those clocks for anything started from that tile. It is the console's
own configuration, outside the port's folder, and not touched. **Every figure below is at 1581 MHz CPU and 1600 memory,
not the target's stock 1020.** The port's `cpu_clock` cannot undo it (Horizon-OC re-applies its profile; MP2's runs saw
the two fight).

- **c1** (package NRO 3e4fc628; the shipped settings plus the A/B control and the audio meter; driven by hand): the
  intro film 8 s after launch, the logos, the legal screen at 49 s, the game's loading screen, the main menu by about
  95 s with no presses at all; Docks B-2 (`p2_l2b-2`, the renderer's heaviest level) loaded in about 10 s. **The
  colours are right**: the HUD's hourglass on the console's screenshot, mean RGB (126, 132, 137), the pale blue of the
  PC and the rebuilt Ryujinx. **The stretched picture fills the screen.** No error lines, `Exit (0)`; sound throughout
  (RMS 0.06-0.08), no sample clamped (no gunfire in these idle runs, so the limiter had nothing to do). In the level a
  steady 30 fps: the adaptive cap.
- **c2** (NRO 59774c07: two test aids, an `adaptive` A/B target and a line splitting what the cap weighs, both only in
  an A/B run; `p2_l2b-2` again, through Resume Game, from c1's autosave): **in the level the title's thread takes
  23.7 ms of CPU a frame, the render thread 3.0 ms, the GPU 4.3 ms.** The A halves (the cap) 30.1 fps, the B halves
  (free) 41.6 fps, 24.0 ms a frame. The menus 60 fps (the title's thread 0.8-1.3 ms). Loading the level: one 3.7 s
  frame and a 158 ms one after. So the cap's 30 is right there: frames that take 24 ms would show 41 fps unevenly.
  The input script of this run went astray (the [developer] press at 110 s probably came before the menu took input,
  and seven DOWNs then wrapped the main menu, whose Save is greyed out, back to [developer]); the level was reached by
  hand. A later start or screenshot-checked presses next time.
- **c3** (the same NRO; the cap off, the console profiler from 130 s; `p2_l2b-2` through Resume Game): 41.6 fps, game
  24.0 ms, the title's thread waiting 0.24 ms a frame: all of it work. The profile of the title's thread (slot 0,
  180-420 s, 234,766 samples; `prof_report.py ... --slot 0`): spread thin, the top function under 3 %. The one
  cluster: small helpers at 0x11620-0x11A85 (0x11630 is a 3x3 matrix copy, nine dwords; its neighbours vector and
  matrix routines of the same size), **18.6 %** of the thread together, called from everywhere; then the D3D layer's
  `SendState` 2.4 %, `x86_icall` (indirect calls) 2.0 %. By inclusive time: `sub_000C8420` 26.8 %, `sub_0001B950`
  22.8 %, `sub_0006E9D2` 21.4 %, `sub_0028DCF0` 18.6 %.
- **Against the PC:** the PC's sweep gave this level 3.8 ms of game time a frame; the console at 1581 MHz 23.7 ms, 6.2
  times (MP2-nx: about 5 times at 1020 MHz). At 1020 MHz that would be roughly 9.6 times. Applied to every level's PC
  figure (an estimate from one level): 23 of the 67 entries over 16 ms a frame at 1581 MHz, 43 at 1020. **The target
  (60 fps locked at stock clocks) is far off: the title's thread needs to be about twice as fast at 1020 MHz.**
- The card afterwards: the package's NRO (3e4fc628) and settings (62e6f787) read back identical, the inert input
  script, the developer file renamed `EnableDeveloperMode.txt.off`; c1's autosave and the shader cache stay. Logs, the
  profile and the screenshots in `out/console/c1..c3`.

### PGO and LTO: the advice

MP2-nx measured both on this console with this kit, compiler (GCC 16.1) and renderer: PGO within the noise (12.70 ms
against 12.50 in chapter 1, 20.35 against 20.60 in level 27), LTO no difference beyond the noise of the scenes. Both are
kept as build options there and here, neither shipped. A console comparison of two builds is two NROs, not an in-run
A/B, so a small gain could not be shown anyway. Advice: leave both off; decide after the console's figures. If a level
falls short of 60, removing work from what a console profile names comes first; LTO is a 3-minute build to try after
that, and PGO needs instrumented console training runs and a new profile after every change.

**Updated after the console runs (19:10): LTO is now worth a console test.** Max Payne's profile is not MP2's: nearly a
fifth of the title's thread is tiny helpers (a matrix copy, vector routines) called from everywhere. The generated
code calls every function through its weak alias, and GCC never inlines a call to a weak symbol; with LTO the linker
says which definition prevails, so those calls can be inlined, their x87 values kept in registers instead of going
through `ctx.st`. That is the shape of cost LTO removes, which MP2's profile did not have. Still the user's word
(the rule: PGO and LTO only when the user says). Measured as two NROs, so only a clear difference would count.

### LTO on the console (the user: "Yes, try LTO"; 19:20-)

`PORT_LTO=ON` (8 link-time jobs) into `build/mp-dk-lto`: about 7 minutes, free commit memory never under 8.8 GB; the
NRO 25.7 MB against 26.5 MB (8dc8b944 against ed74e6e9, the plain build of the same source). Ryujinx (the rebuilt fork,
Docks B-2): boots, plays, no error lines.

Console, Docks B-2 through Resume Game, the cap off, the do-nothing control's 30 s halves in each run, the CPU at 1581:

| Run | NRO | In-level halves (8 each) | Frame |
| --- | --- | --- | --- |
| A1 (19:53) | plain | 42.62-42.70 fps | 23.42-23.46 ms |
| B1 (20:03) | LTO | 42.64-42.70 fps (one half 42.47 with a 146 ms frame) | 23.42-23.45 ms |

No difference: 0.01 ms between the runs, inside the control's own spread (0.04 fps). The planned second pair was
not run: it could not turn a nil difference into a gain. **Why**: LTO inlined almost nothing. The matrix copy keeps
its 141 call sites in both ELFs, and the LTO build has 248,723 direct calls against 251,207 (1 % fewer). The generated
code calls every function through its weak alias, and `X86_WEAK_FUNC` declares those `noinline` (so a hand-written
definition takes the symbol over); `noinline` holds under LTO too. MP2's LTO result was the same, for the same reason.

The fix: without `noinline` under LTO only (`X86_LTO_INLINE`, set by `PORT_LTO` for the generated sources;
`runtime/cpu/x86_ops.h`). The linker's resolution keeps a preempted weak body from being inlined, so a hand-written
replacement still wins; the normal build keeps `noinline`. Built in 203 s; the NRO 26.65 MB (16367400), larger than the
plain one now; no call to the matrix copy left (141 inlined), 231,615 direct calls (7 % fewer). Ryujinx: Docks B-2
plays, no error lines. The port's replacements (`dsound3911.cpp`'s address stubs) log the same lines as with the plain
build, so they still run.

The same console session, the same scene and settings, completed as ABBA:

| Run | NRO | In-level halves | Frame |
| --- | --- | --- | --- |
| A1 (19:53) | plain | 42.62-42.70 fps | 23.42-23.46 ms |
| B1 (20:03) | LTO, `noinline` kept | 42.64-42.70 fps | 23.42-23.45 ms |
| C1 (20:23) | LTO, inlining | 46.19-46.24 fps | 21.62-21.65 ms |
| C2 (20:32) | LTO, inlining | 46.18-46.25 fps | 21.62-21.65 ms |
| A2 (20:41) | plain | 42.42-42.57 fps (one half with a 132 ms frame) | 23.49-23.57 ms |

**LTO with inlining: 21.63 ms a frame against 23.47 (the two plain runs), 1.84 ms less (-7.8 %), 42.6 to 46.2 fps.** The
control's spread within a run is under 0.1 fps, the A runs drift 0.06 ms (the console warmer at the end), the gain is
about forty times either. Every run: no error line, `Exit (0)`, the CPU at 1581 MHz.

One property to know: GCC's default `-ffp-contract=fast` already fuses multiplies and adds inside each generated
function in both builds; inlining lets it do so across what were calls, so a float can differ in its last bit from
the plain build (as the plain build already differs from the PC build and from the Xbox's 80-bit x87). Not a picture
setting; no difference was seen in the runs.

Where it leaves the target: Docks B-2 at 1581 MHz goes from 42.6 to 46.2 fps free; at stock 1020 MHz still roughly
twice too slow. LTO is a step, not the answer.

### The next step from a console profile: native math routines (21:15-; the user: "Yes, keep going")

A console profile of the LTO build (run p4, Docks B-2, cap off, 45.1 fps with the profiler): the title's thread 22.1 ms
a frame, its cost as spread as before; the cluster of small routines at 0x11620-0x11A85 still about 18 % of it (LTO
took away the double call through each alias, not their bodies); then `SendState` 2.7 %, `x86_icall` 2.1 %,
`__aarch64_read_tp` 0.8 %.

What those routines are (their x86): Max Payne's vector and matrix library. 0x11630 a 3x3 matrix copy; 0x11770
`v = v * M` (3x3); 0x117E0 `v = v * M + t` (4x3); 0x11860 `v *= s`; 0x11890 / 0x11891 `v += w`; 0x118C0 `v -= w`. Their
compiled bodies are already tight (0x11891: 59 instructions), but a third to a half of each is work nothing reads
after it returns: the guest-stack copy of `ecx` read back, the x87 slots its temporaries used written back (empty once
it returns), the flags loaded.

Not done, and why:
- dropping the per-operation precision choice (`x87f ? d : (double)(float)d`, 9,990 sites): 48 places load the FPU
  control word, and some of them (the C runtime's `_controlfp`, Direct3D's routines at 0x35Dxxx restoring a saved
  word) can set the precision bits, so the choice cannot be fixed without a runtime census;
- skipping the write-back of popped x87 slots in the recompiler: only about 282 of the 3,009 exit write-backs are
  into popped slots;
- `x86_icall` already has a per-thread cache (MP2's).

Done:
- **`src/game/native_math.cpp`**: those six routines by hand (and 0x11890 as its push plus the native 0x11891), with
  the same arithmetic in the same order and each x87 operation rounded as the precision control says, compiled
  without fused multiply-adds. They write what the originals write to memory (the object, and the guest stack slots
  the originals push), set the registers and the stack pointer the same way, and leave the caller's x87 slots alone.
  `test_native = false` runs the originals; an in-run A/B with `ab_target = "native"` runs the originals in its B
  halves (same NRO both ways); `test_shadow = true` (PC) runs both from the same state on every call and compares.
- **The shadow check on the PC**: four levels (Docks B-2, Part Ib's `p1_l4-1`, Part II's `p2_l1-2` firefight, Part
  IIIa's `p3_l3-1`), 15 to 92 million calls of each routine compared per level: **0 differences** in registers,
  flags, the stack pointer, the caller's x87 slots, the object or the stack. (The first try snapshotted 48 bytes
  past every object and read off the end of a 12-byte vector at a page's end: a fault in the harness, fixed to the
  bytes each routine writes.)
- **`x86_icall`'s cache in the context**: `X86Context::icache` (512 entries, zeroed with the context) instead of a
  `thread_local`, which devkitA64 reaches through a call to `__aarch64_read_tp` on every indirect call.

Console, run N1 (22:01, NRO a0a3cbcc: LTO with inlining, the natives, the cache in the context; Docks B-2 through
Resume Game, 1581 MHz, cap off, **an in-run A/B with `ab_target = "native"`: the same NRO both ways**):

| Halves | Routines | Frame | fps |
| --- | --- | --- | --- |
| A (5 halves) | native | 20.92-20.97 ms | 47.69-47.78 |
| B (5 halves) | the recompiled originals | 21.57-21.59 ms | 46.32-46.35 |

**The natives: 0.64 ms a frame less (-3.0 %), +3.1 % frame rate**, about ten times the halves' spread. No error line,
`Exit (0)`. The B halves (21.58 ms) against 0.1.4's two runs (21.63): the cache in the context makes no measurable
difference (0.05 ms, inside the drift between runs); kept, as harmless. Less than the routines' share suggested: of
their 12 % of the thread, about a quarter went; the rest is the calls into them and their memory traffic, which a
native body does not remove.

**The day's steps on the console, Docks B-2 at 1581 MHz, the title's thread a frame:** plain 23.47 ms, LTO with
inlining 21.63, plus the natives 20.94: **-10.8 %, 42.6 to 47.7 fps free.** At stock 1020 MHz that is still roughly
1.9 times too slow for 60 there. The remaining cost is spread thin across the game's code; the next routines down the
profile each hold 1-3 %.

### The 16-bit float conversions, and a try at stock clocks (22:20-23:10)

Next down the profile: 0xE3390 (a 16-bit float at [ecx] pushed on the x87 stack as a float: zero, denormals, exponent
31) and 0xE3300 (a float stored as a 16-bit float, the mantissa rounded by adding 0x1000), 2.8 % and 1.4 % of the
title's thread. Natives in `native_math.cpp`, each x86 path with the registers and stack slots it leaves. PC shadow
check: Docks B-2 54 / 35 million calls, Part Ib's `p1_l4-1` 305 / 124 million (3 million conversions a second there):
0 differences. Package 0.1.6 (NRO 2c54c84f).

**Stock clocks could not be measured.** Run S1 (23:02, the shipped settings with the cap off, `cpu_clock = 1020`,
`mem_clock = 1331`, the native A/B, Docks B-2): the port set the CPU 1581 -> 1020 MHz and the memory 1600 -> 1065 (the
step the clock service took for 1331), and Horizon-OC put both back within the second, four times in the log; every
census from 20 s on measured the CPU at 1575-1583 MHz. Horizon-OC's profile for the full-memory tile wins over the
port's own request, so a stock-clock figure needs that profile changed (the console's configuration, the user's
decision). The run's halves are not comparable with the earlier runs (about 1.2 ms slower, likely the memory clock
pulled back and forth), but its in-run A/B still is: all natives 22.09 ms, none 22.77 (-3.0 %, as N1's -3.0 % with the
six math routines alone): the conversions add little in this scene.

Run S2 (23:34, after the user switched the tile's profile off, the same request): the same picture, the CPU at 1581 MHz
before the port asked anything and reset to 1581 / 1600 within the second; a profile still applies (a global one, or the
change not saved). Its halves 22.0-22.1 ms (45.3 fps): the memory pulled between 1065 and 1600 costs about 1.1 ms.

Run S3 (23:47, after the user checked Horizon-OC again, the same request): about four minutes in, on the main menu, the
console stopped answering and was found frozen. Its log (read after the restart) ends at 36.5 s, in the intro film, right after the file-server
read of that log while the game wrote it; the clocks had been pulled back every second as in S1 and S2, which ran for
minutes. **The read froze the console**: sys-ftpd-light does not survive reading a file the game has open for writing. From now on: stock measured with `cpu_clock` and `mem_clock` both 0 (the system's own rates), and no log
read during a run.

Why: Horizon-OC's config.ini, read with the user's word (only read, `switch_remote.py hoc-read`), still has the tile's
section: `handheld_cpu=1581`, `docked_cpu=1581`, `handheld_mem=1600`, and since the user's change `handheld_gpu=460`.

Estimate for stock clocks meanwhile (the title's thread scaled by the CPU clock, from N1's 20.94 ms at 1581): Docks B-2
about 32 ms a frame, about 31 fps free, a steady 30 with the adaptive cap; by the PC's per-level figures about half the
levels at 60. Part Ib's street well under 30.

### The heaviest levels at 1581 / 1600 on the console (00:13-01:10; the user: "Yes, measure them")

Package 0.1.6's NRO, Horizon-OC's 1581 MHz CPU and 1600 memory, the shipped settings with the cap off and the
do-nothing control's halves; each level a launch of its own through the developer menu, the menus driven over
sys-botbase with a screenshot checked at each step (the scripted presses had gone astray twice: **the main menu starts
an attract film after about 14 s without a press**, here at 109 s, so a script's first press at 110-130 s lands in the
film). Each level measured from about 40 s after it was chosen, standing at its start.

| Level | What was on screen | fps free | ms a frame | Draws a frame |
| --- | --- | --- | --- | --- |
| `p2_l2b-2` (Docks B-2, run N1) | play | 47.7 | 20.9 | 202 |
| `p2_l2b-1` (Docks B-1) | play | 50.2 | 19.9 | 92 |
| `p1_l4-3` (Rooftops and Alleys-3) | play | 56.4 | 17.7 | 151 |
| `p3_l3-1` (Military Bunker-1) | a cutscene at 40 s, then play | 60.0 (one 1.8 s frame at the start) | 16.7 | 58 |
| `p1_l4-1` (Rooftops and Alleys-1) | the chapter's graphic novel page | (46.6, not play) | | 130 |
| `p1_l3-1` (Tenements A-1) | the chapter's graphic novel page | (not play) | | 121 |

**60 locked at 1581 / 1600: not yet in the heaviest play.** Docks B-2 needs about 20 % less work a frame, Docks B-1
about 17 %, Rooftops-3 about 6 %; the Bunker holds 60. With the CPU at 1785 MHz (the official boost rate; Horizon-OC's
profile would have to say so) the title's thread would take about 11 % less: Rooftops-3 at 60, Docks B-1 about 56,
Docks B-2 about 54 (estimates from the clock ratio).

**A graphic novel page left open slows down on the console:** on `p1_l3-1`'s page the title's thread went 19.4, 23.7,
28.1, 33.7, 40.2, 48.2, 57.6 ms a frame over about 70 s (10 s lines), the GPU steady at 4.17 ms and the draws steady
(121 a frame): some work on the game's side grows the longer a page is shown (52 fps down to 17). Found and fixed
below: it was not the page but the level after it, and the cause was the port's memory count.

### The slowdown that grew: no free memory, no projectile meshes (fixed 07:10; the user: "Yes please look into it")

**Reproduced on the PC** (06:00): the PC host does not pause in the background; the earlier PC check had been held by
Vulkan's vsync present in a background window (`gpu wait` 234 ms, 4 fps) and had not reached the level either (the PC's
developer file was `.off`). With `vsync = false` in the PC's test settings and the developer file on, `p1_l3-1`
(Tenements A-1) left standing: the graphic novel page goes on by itself into the level's opening cutscene (about 60 s)
and play; from about 25 s into play the title's thread grew from 1 ms to 8.9 ms at 230 s (run mp_142). On the console
the growth also began in the level, about two minutes after it was chosen (run 5's log).

**What grew** (the PC profiler, early against late; then a counter on the two game functions): 40 % of the thread in
`mem::Query` (MmQueryStatistics, through XAPI's GlobalMemoryStatus) from 0xF5720, a "is there this much free memory"
check, called by 0x1DDA60, whose profiler name is the game's own string `AllocateProjectileMesh`, called for each
projectile object by the scene walk `getSceneToRender` (0x13AB90). The check asks for 3.5 MB free; **the port told the
game 0 KB free in play**, so every projectile was refused its mesh, never drawn, never finished, and asked again every
frame: about 14 new ones a second (falling snow and the car's wheel spray), 1,132 asks a frame at 232 s. Each ask
walked every reserved page's commit byte (tens of thousands) to count the memory.

**Why no free memory**: by the port's own count 77 MB of the Xbox's 64 in play: the game's virtual memory 39 MB, its
contiguous memory 11 MB, the pool 1 MB, and the port's graphics layer **21.6 MB in 18 frame-buffer surfaces** plus its
4 MB ring for vertices drawn from the title's memory. Each `Reset` that changed the buffers (a graphic novel page has no
depth buffer, its level has one; menu, page, cutscene and level each reset) made new surfaces and kept the old: 3.6 MB
each time. The Xbox's library frees them; three surfaces at a time (front, back, depth) is what the Xbox holds.

**The fix** (commit 3e1caca): a Reset's old surfaces become spares, reused by the next Reset that asks for the same
size (the renderers, Vulkan and deko3d, know a target by its address, size and whether it is depth, never by the
title's format, so a spare of the same size serves any format; its header is written as a new one's); a spare is not
counted while it waits. The port's own vertex ring and scratch push buffer (the Xbox has neither) are not counted.
MmQueryStatistics now keeps running counts instead of walking pages. PC, the same run (mp_147, mp_149): **10.6 MB free
in play**, three surfaces, about 20 projectiles, the title's thread steady at 2.4-2.6 ms to the end (was 8.9 ms and
climbing).

**The picture**: the snow is back. Forcing the old answer (always "not enough memory") on the same build and run
showed the difference at the same moments: before, no spray at the car's wheels and no falling snow; after, both, as
the game draws them on the Xbox. So the port had been leaving out the snow (and any other projectile meshes) in every
level reached through a Reset that changed the buffers, which is every level after its page. A correction toward the
original, not a new option.

**What it means for the measurements**: the console survey (Docks B-2 47.7 fps, Docks B-1 50.2, Rooftops-3 56.4) ran
40-100 s into each level, without snow drawn and with the pile-up starting. The figures need measuring again with this
build: the pile-up's cost goes, the snow's draws come.

### A higher CPU clock for the hardest levels only (the user's question, 07:20; not done)

Possible in the port: it sets the clocks itself (`cpu_clock`, `host-switch/clocks.cpp`, capped at 1785 MHz, kept
every second) and knows each level as it loads (the file-access replay's `p1_l3-1.max` line), so a list of levels in
the settings could raise the CPU for those and put it back after. Two things stand in the way: Horizon-OC's profile for
the full-memory tile sets the CPU back to 1581 within a second of any change (the user's console setting; the port
cannot win against it), and 1785 MHz (the highest rate Nintendo's firmware uses, in its loading boost) was estimated
short for the Docks (B-2 about 54 fps, B-1 about 56, before the fix above). Over 1785 is overclocking, the user's
decision. MP2's run 3 also once read CPU-only work no faster at a reported 1785, so the log's measured MHz decides
whether a rate took. The order that follows: the console survey again with this build at 1581, then at 1785 if the
user changes the profile, then decide per level.

### Stock clocks on the console, through the forwarder (2026-11-26 14:50-16:00; the user: "Yes, I'll make it")

The user made the Sphaira forwarder (its title ID came out as computed, `051CF0FC0E6CD000`); Horizon-OC's
`config.ini` (read only) holds the Arkanoid section and nothing else, so nothing sets clocks for the forwarder. Package
0.1.7's NRO (6bff28dd, read back from the card identical), the shipped settings with the adaptive cap off and the
A/B's 30 s halves, `input_script.txt` with one empty step (the port turns auto-sleep off for a scripted run), the
developer menu driven over sys-botbase with a screenshot at each step, the tile read before each A and the title ID
checked after (`051CF0FC0E6CD000` every launch). Every log: `Display: 1280x720 (handheld)`, **`clock: CPU measured at
1020 MHz before any change`**, 0 error lines, `Exit (0)`. The memory and GPU rates are the system's handheld ones (the
port asks none, so it opens no clock session and logs none).

| Run | Level | Setting | ms a frame (steady halves) | fps free |
| --- | --- | --- | --- | --- |
| F1 | Docks B-2 (`p2_l2b-2`) | `ab_target = "skin"` | A (natives) 33.15-33.22, B (skin and bounds natives off) 34.92-34.95 | 30.1 / 28.6 |
| F2 | Docks B-2 | control (`none`) | A 33.18-33.24, B 33.14-33.23 | 30.1 |
| F3 | Docks B-1 (`p2_l2b-1`) | control | 34.67-34.74 | 28.8 |
| F4 | Rooftops and Alleys-3 (`p1_l4-3`) | control | 26.73-26.76 | 37.4 |
| F5 | Tenements A-1 (`p1_l3-1`), 5 min in play | control | 20.23-20.26, no growth | 49.4 |
| F6 | Docks B-1 | control, `cpu_clock_levels = 'p2_l2b-1'`, 1785 MHz | 21.16-21.26 | 47.2 |

- **The skinning and bounding-sphere natives: -5.0 % in Docks B-2** (1.76 ms of 34.94), against a control spread of
  0.05 ms in the same session.
- **The slowdown is gone on the console**: Tenements A-1, where 0.1.6 went 19.4 -> 57.6 ms in 70 s (at 1581), holds
  20.25 ms for five minutes with the snow drawn.
- **Stock against 1581**: Docks B-2 without the new natives 34.94 ms here against 20.94 at 1581 (x1.67 for a clock ratio
  of 1.55: the stock handheld memory rate and the work the memory fix gave back). Docks B-1 is now the heaviest (19.9 ms
  at 1581 with 0.1.6, 34.7 here).
- **What 60 locked at stock needs**: the game's thread 2.1 times faster in Docks B-1, 2.0 in B-2, 1.6 in Rooftops-3,
  1.2 in Tenements A-1. With the shipped adaptive cap (`fps_adaptive_ms = 20`) all four show a steady 30.
- **The per-level clock works on the console** (F6): at the level's load `clock: CPU 1020 -> 1785 MHz`, measured 1784;
  the system set it back to 1020 once 0.4 s later and the keeper put it back. 1785 MHz takes Docks B-1 from 34.7 to
  21.2 ms (x1.64 for 1.75 in clock): 47 fps free, still short of 60 there. It stays off by default (the target is stock).
- `tools/switch_remote.py` now refuses button names sys-botbase does not know: it presses an unknown name as A ("click
  LEFT" opened the Home menu's close dialog over the Max Payne tile twice before the series; cancelled each time).
- The card afterwards: 0.1.7's NRO (kept: these runs are its console check), the shipped settings, `input_script.txt`
  with no steps, the developer file `.off` (all read back). `out\package` is 0.1.7 now; 0.1.6 in `out\old`.

### The user's profile: 30 locked in handheld, 60 docked (2026-11-26 16:30-; the user: "Can we create a profile and have it set to 30 locked handheld and 60 locked on docking station?")

The port does both halves itself; no Horizon-OC profile is needed (none covers the forwarder). New settings, each 0
for the old behaviour: `fps_cap_handheld` / `fps_cap_docked` (the cap in each mode, else `fps_cap`) and
`cpu_clock_handheld` / `cpu_clock_docked` (the CPU in each mode, else `cpu_clock`). `app::Pace` takes the mode's cap
every frame; the applet loop, which already saw docking, logs `app: docked: frame cap 60, CPU 1785 MHz` and hands the
mode's CPU to `clocks::ModeCpu`, which makes it the run's rate (a listed level keeps its own rate until the next
level). MAX FRAME RATE in the options panel clears both modes' caps, so a cap chosen there holds everywhere.

Decisions (written down, the user's request being "locked"):
- **Handheld: a steady 30** (vsync every second refresh). At stock the measured levels take 20-35 ms a frame, so 30
  holds except in Docks B-1 (34.7) and B-2 (33.2, no margin): those two are listed at 1785 MHz (`cpu_clock_levels`),
  21 ms there. Other levels as heavy would need adding to the list: only four levels are measured at stock.
- **Docked: 60 with the CPU at 1785 MHz** (the highest rate Nintendo's firmware uses; above it is overclocking, the
  user's call). At stock the docked CPU is the handheld's 1020 MHz, so 60 would hold in almost no level in play; at
  1785 the measured scaling (x1.64) gives Tenements A-1 about 12 ms and Rooftops-3 about 16, the Docks about 21.
- **Docked below 60: a steady 30 at once** (`fps_adaptive_ms = 16` in place of 20): either a steady 60 or a steady 30,
  never the uneven 45-58 between. The Docks will show 30 docked.
- The profile is the shipped `MP-nx.toml` (and `MP-nx_play.toml`); `package/MP-nx_stock.toml` keeps the earlier
  shipped settings (no clocks, 60 with the adaptive cap at 20 ms in both modes). Ryujinx stops at the clock requests, so
  an emulator run takes the profile without its clocks (`build/MP-nx_emu_profile.toml`).

Checked: the LTO NRO (99629831 after `tools/patch_gcs.py`) in Ryujinx docked (`app: docked: frame cap 60`, the
boot's loads at 30 then 60.0 fps in the menu) and handheld (`app: handheld: frame cap 30`, 30.0 fps in the menu), no
error lines, the emulator's Config.json back as it was. Not yet on the console: a handheld run of a listed and an
unlisted level, and a docked run, which needs the console in its dock.

## Open problems

- No failures in what was tried: every level of every part loads and plays on the PC and on the Switch build in
  Ryujinx.
- Vertex colours: settled. The shared Ryujinx exe swaps red and blue; the fork rebuilt from its source
  (`Desktop\Ryujinx\publish-fork`) does not, and shows this NRO's colours as the PC does (above).
- **60 fps at stock clocks is far off**, measured (2026-11-26, the forwarder, 1020 MHz): Docks B-1 34.7 ms of the
  title's thread a frame, Docks B-2 33.2, Rooftops-3 26.8, Tenements A-1 20.3 (above). The earlier figure
  (2026-11-25): Docks B-2 needs 23.7 ms of the title's thread a
  frame at 1581 MHz (41.6 fps free), and by the PC's figures about two thirds of the levels would miss 60 at 1020 MHz.
  The title's thread is the limit (the GPU 4.3 ms, the render thread 3.0). Levers, in order: LTO (the user's word), the
  recompiler's code for small functions and x87, hand-written natives from the console profile. A stock-clock
  measurement needs the Horizon-OC profile for the full-memory tile out of the way (the user's console settings).
- **One long frame at each level's start**: the game's own work just before the chapter's autosave, or its first
  frames. Up to 626 ms on the PC; the console will show it longer. Not changed: it is the game's own work, and a console
  measurement should decide whether anything is done about it.
- Not tried: a whole playthrough (the levels were reached through New Game and the game's developer mode); on the
  console only Docks B-2, at Horizon-OC's 1581 MHz.

### Decisions while the user is away (2026-11-26 07:30-; the user: "continue to work uninterrupted ... make sensible decisions, write them down")

- **The console series** (the user: "Yes, arrange it"): no other port session runs on this PC, so the console is this
  session's. At 07:31 it answered neither sys-botbase nor ping (asleep since the survey; it cannot be woken over the
  network). A background watcher pings it every minute; the series runs as soon as it answers, with the usual checks
  (the tile's name read before A, the running title checked, only `sdmc:/switch/MP-nx` touched, no file read during a
  run). The user's message is taken as the word for the runs of this series.
- **PGO**: the profile of the title's thread is 88 % the game's recompiled code with no routine over 3 %, and the host's
  own share (the render thread hand-over 3.8 %, `x86_icall` 2.9 %) is already delta-coded; the broad lever left is the
  compiler's. LTO gave this game 7.8 % where it gave MP2 nothing, so PGO is tried here too (MP2's PGO was in the noise).
  Trained in Ryujinx: block and edge counts depend on the code paths taken, not on the machine. The instrumented build
  is not LTO; the use build is LTO with the profile, in the same build folder. It ships only if a console A/B (ABBA
  against the current LTO NRO, a control in the same session) shows a clear gain, and only with the picture unchanged.
- **PGO, tried and dropped (08:00-09:10)**: the instrumented NRO (`build/mp-dk-pgo`, not LTO) trained in Ryujinx on
  five levels (Docks B-2 and B-1, Rooftops-3, Tenements A-1, Part II's `p2_l1-2`; counters zeroed a minute into each
  level, written 140 s later; each run the right level, no error lines, 111 profiles), merged with devkitA64's
  `gcov-tool merge`. The LTO build with the profile **crashes GCC 16.1's whole-program step** (`lto1`: internal compiler
  error, segmentation fault) one second into reading the objects: with the host's objects profiled or not, and with
  ipa-icf, ipa-cp, ipa-sra, ipa-modref and devirtualisation off (`lto1.exe` has a 64 MB stack: not an overflow). The
  one change left to try, dropping `-fprofile-partial-training`, would compile everything the five levels never ran
  for size, a risk in every level the training did not cover; PGO without LTO would give up LTO's 7.8 %. Dropped:
  `host-switch/CMakeLists.txt` unchanged, the profiles kept in `build/pgo_runs` (merged in `merged`).
- **The memory fix reaches further than the snow**: the free-memory check (0xF5720) has three more callers, all
  answered "no" before: 0x1D9D50 (another mesh allocator, 3.5 MB, the same shape as AllocateProjectileMesh) and
  0x192590 / 0x192690 (a cache that stores a new entry only with 5 MB free: before, every lookup of a new key missed and
  was built again). With 10.6 MB free in play both now work as the game meant; any scene that leaned on them may be
  faster on the console as well.
- **`cpu_clock_levels` / `cpu_clock_level_mhz` (09:20, commit 7ac05e9)**: the mechanism for the user's question, off by
  default. At each level's load (the game's `.max` name through the file-access replay hook) a listed level sets the
  CPU to `cpu_clock_level_mhz` (capped at 1785, kept every second like `cpu_clock`); the next level not listed goes
  back to `cpu_clock`, or the system's rate. Saved with the settings. PC: the hook fires at Tenements A-1. On the
  console it only works once Horizon-OC's profile for the tile no longer pins the CPU (the user's setting).
- **The skinning loop as a native (09:30-10:00, commit cace7e1, `src/game/native_skin.cpp`)**: 0x2E8850, Max Payne's
  CPU skinning ("P_XboxMeshImplementation - skinning vb fill"), 7.9 % of the title's thread in the console's Docks B-2
  profile (3 % in the loop, the rest in the vector routines it calls per influence). Counted on the PC first: every
  call in Docks B-2 takes one path (the output flags' low nibble 1, bit 5 set, bits 6, 7, 11, 12 clear), two
  influences, about 300 vertices a call. That path is one native function: the position (`v * M + t`) and normal
  (`v * M`) per influence, scaled by the weight packed with the bone index in its low byte, summed; the normal's
  squared length and 0xCC5D0's table inverse square root (0 for 0, its fcomp's status bits kept); the vertex written
  (position, normal, the texture pair). Same arithmetic, same order, each x87 operation rounded as the precision
  control says, no fused multiply-adds; the lock and unlock calls are the game's own with the original's return
  addresses; the frame, the third argument's slot (the last batch's size), the temporaries at 0x534A94 / 0x534AA0 /
  0x534AAC and the registers at the unlock call as the original leaves them. Other paths run the original.
  PC checks: the loop against the original from the same inputs (Docks B-2, 51,068 calls) and the whole routine both
  ways, registers, control and status words, temporaries, frame, arguments and vertices compared (Docks B-2 45,000
  calls, Part II's `p2_l1-2` firefight 25,000; the locked buffer the same address each time): **0 differences**.
  `ab_target = "skin"` turns it alone off in an A/B's B halves, for the console's in-run measurement.
- **The bounding-sphere loops as natives (10:10-10:40, commit 7d5c29b, `src/game/native_bounds.cpp`)**: 0x2FC3C0, 2.3 %
  of the title's thread in Docks B-2 and about 500 calls a frame there (counted by the shadow check: 2 million in
  70 s). It finds a vertex range's box (six exact compares a vertex, from +-FLT_MAX), its centre as three 16-bit floats,
  then the largest squared distance from the centre (a 0x118C0 subtraction and a squared length a vertex), its square
  root as a 16-bit float nudged up a step if it came out below. Only the two loops are native; the rest of the function
  is the recompiled code as generated, copied by `tools/scripts/make_native_bounds.py` (run it again whenever the
  generated code is made again). PC shadow check, the whole function both ways from the same state (registers,
  control and status words, the caller's x87 slots, mm/xmm, the temporaries, the frame, the output): Docks B-2
  2,039,684 calls, Part II's `p2_l1-2` 1,587,200, **0 differences**; the earlier natives in the same run (tens of
  millions of calls each) 0 as well. `ab_target = "skin"` turns both loop natives off in B halves.
- **What is left on the title's thread** (the console profile of Docks B-2, before today's natives): the game's own
  code 86.6 %, the host 11.6 %, the Xbox D3D library's recompiled code only 1.1 % (so no gain in taking more of D3D
  over); after the vector, skinning and bounds natives, nothing over about 1.6 % a routine. The remaining matrix
  helpers (0x11680, 0x119CC, 0x11990, 0x11A85, 0x12B00) are constructors and copies, integer moves with little to cut.
- **A forwarder for the stock-clock runs (the user's question, 2026-11-26)**: title takeover borrows the tile's title
  ID, and Horizon-OC's profile for Arkanoid's ID pins 1581 / 1600 / 460. A forwarder is a title of its own, so no
  profile applies (unless Horizon-OC has one for every title: the log's first `clock:` lines say), and it is how the
  game will be started in the end. Made on the console with Sphaira (the user's, as for banjo-nx): MP-nx in its list,
  X, Options, Install Forwarder, Address Space 39-bit (what retail games use, and what title takeover gave), Create
  Forwarder. Sphaira's id is the first 8 bytes of the SHA-256 of the NRO's path written twice (banjo-nx's
  `threading_switch.cpp`; the formula gives the user's banjo-nx and renut-nx ids): for `sdmc:/switch/MP-nx/MP-nx.nro`
  **051CF0FC0E6CD000** (011CF0FC0E6CC000 in Sphaira's native-game mode; without `sdmc:` 050DC6E5E43C3000 /
  010DC6E5E43C2000). That is the title the launch check expects. It starts the NRO on the card, so a new NRO needs no
  new forwarder while the path stays. Kept plain: three cores, as with title takeover; banjo-nx's four-core NPDM would
  move work to another core, which the user's rules exclude. Installing it is the user's (outside
  `sdmc:/switch/MP-nx`).

## Renamed MPayne-nx (2026-11-26)

- **The user's word** (2026-11-26, 20:00): "rename all our work from MP-nx to MPayne-nx in all the areas we did for
  MPayne2", and, for later, "when we do [create the GitHub repository], can we make the repo name MPayne-nx". These
  notes above and `progress-log.md` keep the name each step had (MP-nx); everything current says MPayne-nx.
- **What MPayne2 did, and what of it applies here** (its commits bd56d71, d2887a0, f52f320, 9755d4b): the source and
  the game's file names, the local folders, the build folders made again from nothing, the emulator's SD folder, the
  console's folder moved (with the owner's word), the owner's PC folder, the private installer, the GitHub repository,
  its page and a release. This port has no GitHub repository (no remote, nothing pushed), no published page or
  release, and no PC folder of the user's, so those parts do not apply; the repository's name when it is made is
  MPayne-nx.
- **The source (commit 0cb3ee9):** `PORT_NAME MPayne-nx` in `exemplos/mp/port.cmake`, which names the NRO
  (`MPayne-nx.nro`), its folder on the card (`sdmc:/switch/MPayne-nx`, written into the NRO) and the PC exe
  (`MPayne-nx_pc.exe`); `PORT_AUTHOR`; the settings file `MPayne-nx.toml` (`game_info.cpp`, and the "put the game in
  the MPayne-nx folder" message); the package's settings files `package/MPayne-nx{,_ab,_play,_stock}.toml` (git mv);
  the scripts (`make_package.ps1`, `run_ryujinx.ps1`, `run_pc.ps1`, `sweep_ryujinx.ps1`, `make_release_mp.py`); the
  installer (`game.json` package and nro, `app.js`, the release's file names); `README.md`, `TESTING.md` and every
  comment: 201 places in 61 files, replaced byte for byte (line endings and encodings kept). Kept: `exemplos/mp`, the
  notes' file names (`MP-notes.md`), the environment variables (`MP_*`), the save folder inside the port's folder,
  and the earlier files in `out/` (`mp-nx-base-fixes.patch` and the diffs, made before the rename).
- **`tools/switch_remote.py` gains `move-root /switch/OLD`** (from MPayne2's): the port's folder renamed under
  `/switch` to `--root`, refused when the target exists, the state read back, never retried (a rename whose reply was
  lost must not be sent twice). Still no delete command.
- **The local folders:** `Max Payne\MP-nx` -> `Max Payne\MPayne-nx` (the first try failed while this session's
  working directory was inside it: the desktop app watches that folder; with the session in the parent folder the
  rename went through), `MP-nx-tools-staging` -> `MPayne-nx-tools-staging`, the emulator's SD folder
  `Ryujinx\MP\sdcard\switch\MP-nx` -> `MPayne-nx` (its `game` link points at `Max Payne\game` by an absolute path, so
  it still works; the old NRO there kept as `out\old\ryujinx-sd-MP-nx.nro`; there was no settings file on the
  emulator's card, and there is none now), the build helpers `build\MPayne-nx_emu_profile.toml` / `_emu_test.toml`.
- **The build folders made again from nothing** (their CMake caches held the old path; the old ones kept in
  `out\old\build-MP-nx`, not deleted): the LTO NRO `build\mp-dk-lto` in 4.5 min (SHA-256 ae43d45f..., 26,642,338
  bytes, the GCS step's 8 instructions rewritten by the build); the PC exe `build\mp-pc` in 1.1 min (six jobs:
  started from PowerShell through `Start-Process cmd.exe`, as a bare `cmd /c` in the agent's PowerShell ran nothing);
  the plain deko3d NRO `build\mp-dk` in 3.9 min (6cd63a26..., 26,498,978 bytes; the emulator script's default NRO;
  three `sdmc:/switch/MPayne-nx`, no `MP-nx`). The PGO build folder `mp-dk-pgo` was not made again: PGO was not
  adopted. The PC folder's test settings and saves copied over from the old one (`MPayne-nx.toml`, `hdd`). The
  recompiler's own build (`ferramentas\recompilador\build`) made again too, in 0.2 min (step 1 of `recompilar.ps1`
  only, nothing generated): its cache and its `sdk_dir.txt`, which `xbe_recomp` reads, named the old folder, so the
  next code generation would have failed. The helper scripts in `build\` (`emu_level.ps1`, `snow_emu.ps1`,
  `lto_sweep.ps1`, `pgo_*`) renamed alike.
- **Checked:** the NRO holds no `MP-nx` (13 `MPayne-nx`, `MPayne-nx.toml`, three `sdmc:/switch/MPayne-nx`); the code
  is the same source but the layout moved with the longer names (2.4 million bytes differ from the 0.1.8 candidate
  NRO 99629831, the same length). Ryujinx, one run (150 s, the emulator profile: clocks 0): `Path:
  sdmc:/switch/MPayne-nx`, the game read from `sdmc:/switch/MPayne-nx/game` (sha1 3badc17e...), docked frame cap 60,
  the menu at 60.0 fps, no errors. The PC: the menu and its music after 60 s, the settings read from the new folder,
  no errors.
- **The console's folder moved (the user's word, "Yes, move it", 2026-11-26 ~20:50).** The console was asleep at the
  first try (no answer to ping: nothing touched); once the user woke it, the Max Payne 2 session (idle, finished)
  agreed to keep off the console, and was told when it was done. Before: the Home menu with nothing running (no title,
  the screenshot), the folder listed (`out/console/rename/before_ls.txt`: `game`, `hdd`, `logs`, `shadercache`,
  `MP-nx.nro`, `MP-nx.toml` 1,135 bytes, SHA-256 62e6f787 (0.1.7's shipped settings), `input_script.txt`) and the
  settings kept on the PC. Then, through `switch_remote.py` with `SWITCH_SD_ROOT=/switch/MPayne-nx`: `move-root
  /switch/MP-nx` (read back: done), `mv MP-nx.toml MPayne-nx.toml`, `put` of the 0.1.8 candidate's `MPayne-nx.nro`
  (read back: ae43d45f, the package's), `mv MP-nx.nro MP-nx.nro.old` (hbmenu lists only `.nro` files: kept, out of
  the way, not deleted). The settings read back after the move: 62e6f787, unchanged. So the card now has 0.1.8's NRO
  with the user's 0.1.7 settings: they name none of the per-mode keys, so the NRO runs as 0.1.7 did (one cap, no clock
  asked); the 30/60 profile is `MPayne-nx.toml` from the package, for its console test. **The forwarder must be made
  again:**
  Sphaira's forwarder starts `sdmc:/switch/MP-nx/MP-nx.nro` by its path, and its title ID comes from the path, so the
  new one is a different title, **05F335E311153000** (for `sdmc:/switch/MPayne-nx/MPayne-nx.nro`, by the formula
  above that gave 051CF0FC0E6CD000). The old forwarder's tile is the user's to remove.
- **The new forwarder checked on the console** (the user made it in Sphaira and removed the old tile, then "Yes,
  check it", 2026-11-26 ~21:35; the Max Payne 2 session told before and after). The Home menu had one Max Payne tile
  (beside a new Max Payne 2 one) and Arkanoid suspended: closed first (X, the dialog read on a screenshot, Close). The
  selected tile read "Max Payne" on a screenshot before A; the running title then **05F335E311153000**, as computed.
  The menu on screen at 95 s ("Resume Game" offered: the saves came along with the folder); closed with HOME, X,
  Close; the log read after the close (`out/console/rename/mp_026.log`): `Path: sdmc:/switch/MPayne-nx`, the CPU
  measured at **1020 MHz** at the start (no Horizon-OC profile for the new title either), handheld, frame cap 60
  (the user's 0.1.7 settings, kept), the game from `sdmc:/switch/MPayne-nx/game` (sha1 3badc17e...), no error, the
  menu at 60.0 fps, `Exit (0)`. The boot as in the six runs before the rename (the first 1,500 frames 5.5 fps, the
  longest 21.7 s against 21.5-22.7). The one 14 s stall at the end is the game suspended behind the Home menu
  before the close.

## The 30/60 profile on the console, handheld (2026-11-26 21:55-22:20)

- **The user's word:** "Put the 30/60 profile on the card and test it". The Max Payne 2 session told before and after
  (it was idle, its work finished). Records in `out/console/p/` (screenshots, `times.txt`, the three logs).
- **The card:** the user's settings (0.1.7's, 62e6f787) kept beside as `MPayne-nx_0.1.7.toml`; the package's
  `MPayne-nx.toml` (aa65e618, read back) put in their place; the developer file on and `input_script.txt` `99999
  NONE` (auto-sleep off) for the runs. Afterwards the developer file `.off` again and the script `# no presses`
  again; **the profile stays as the card's settings** (that was the request). The console handheld throughout.
  Each run: the tile read "Max Payne" on a screenshot before A, the title 05F335E311153000, the main menu at ~97 s,
  the developer menu to the level (its list read on a screenshot before A), 150 s standing at the level's start, then
  HOME, X, the dialog read, Close; each log read only after the close.
- **Run 1, Docks B-1 (`p2_l2b-1`, on the 1785 list), `mp_027`:** at boot `app: handheld: frame cap 30, CPU 0 MHz`;
  at the level `mp: level p2_l2b-1: the CPU raised for it`, `CPU 1020 -> 1785`, measured at 1785. **Then the clock
  was pulled back to 1020 within a second, every second**: the keeper (once a second) found clkrst reporting 1020
  and set 1785 again (it logs the first 8 of these, then goes on silently), and the census every 10 s measured
  1016-1022 MHz on its own ticks each time (16 `measured ... under the 1785 asked` lines to the end). Frames: 30.0
  fps in every 10 s window but one (29.9, one 163 ms frame), 0-2 game-thread intervals over 40 ms per 300 (the
  longest 39-44 ms), no error, `Exit (0)`. At a constant 1020 MHz this spot took 34.7 ms a frame (F3), which cannot
  hold 30, so part of each second still runs at 1785.
- **Run 2, Rooftops and Alleys-3 (`p1_l4-3`, not listed: the system's 1020 MHz), `mp_028`:** 30.0 fps in every 10 s
  window, 3-7 intervals over 40 ms per 300 (the longest 41-46 ms), the census 1017-1019 MHz, no error, `Exit (0)`.
  With each frame shown for two refreshes, a window of exactly 30.0 fps has no missed refresh (a frame held for
  three refreshes could not be made up); the 40-46 ms figures are the game thread's own timing around the queue.
- **Run 3, a diagnostic, Docks B-1 again with `fps_cap_handheld = 0`** (so handheld used `fps_cap` 60 with the
  adaptive cap, the conditions of 16:50's F6), `mp_029`: the adaptive cap took it to 30 (frames over 16 ms); **the
  same pull-back** (16 `under the 1785` lines, the census 1017-1022 MHz). So the 30 cap is not the cause.
- **At 16:50 the same request held** (F6: 0.1.7, the old forwarder 051CF0FC0E6CD000, also a title without a
  Horizon-OC section; one reset 0.4 s after the raise, then the census at 1781-1788 MHz to the end). Unchanged since:
  Horizon-OC's `config.ini` (read again: only the `[010091D01597C000]` section, which is Max Payne 2's profile under
  the Arkanoid title it starts from, so the Max Payne 2 session pointed out; never to be changed from here), the
  battery icon (full, not charging, on both screenshots). Changed since: the forwarder (a new title), the NRO (0.1.8:
  nothing in the host sets a clock outside `clocks.cpp`, which logs every set it makes), the console slept and woke,
  and the user used hbmenu through the Arkanoid tile (Horizon-OC's 1581 profile) and Sphaira. **The cause is open.**
  Something outside the port sets the CPU back to 1020 within a second of each set: Horizon-OC's sysmodule (a
  temporary override or a governor from its overlay is not kept in `config.ini`) is the first suspect.
- **Is Horizon-OC running? Yes (22:45).** The user opened Ultrahand (L + D-pad Down + right stick): its only clock
  entry, sys-clk, says "Fatal error: sys-clk is not running", and there is no Horizon-OC overlay. So nothing on the
  console shows Horizon-OC's live settings. The user then started MPayne-nx from hbmenu, under the Arkanoid title, and
  left it suspended; on the user's word it was closed (an X on the Home menu, the dialog did not show, the title
  empty after it), and the log read after that (`out/console/p/hb_mp_030.log`): **`clock: CPU measured at 1581 MHz
  before any change`**. Horizon-OC is running and applying the `[010091D01597C000]` profile; the sys-clk overlay is a
  leftover that cannot reach Horizon-OC's own service. Horizon-OC is the first suspect for the pull-back, and why it
  let 1785 stand at 16:50 is open. One difference: tonight the Arkanoid title (with its profile) ran before the
  runs; whether Horizon-OC goes on resetting later titles after a profiled one could be tested by a run straight
  after a restart.
- **Run 4, Docks B-1 straight after a restart** (the user restarted the console; no hbmenu or Arkanoid before it),
  `mp_031`: **the same pull-back**, the first reset 0.5 s after the raise, 15 `under the 1785` lines, the census
  1017-1021 MHz; 30.0 fps, no error, `Exit (0)`. So it is not state left by the Arkanoid session. The port is not
  the cause either: one `app: handheld` line at boot and no mode change after it (nothing in the host sets a clock
  but `clocks.cpp`, which logs every set). On the way the main menu was still loading at 97 s (the first boot after a
  restart is slower), so the scripted presses landed one menu early and ticked the developer menu's "Display FPS":
  seen on the screenshot, unticked again before going on (the sliders untouched, as the screenshots show).
- **Not looked at:** a listing of `/config/horizon-oc` (to see whether Horizon-OC keeps a log or other profile files
  beside `config.ini`) was refused by this session's permission check; the command added for it was taken out again.
  Remaining differences from 16:50: the forwarder's title (05F335E311153000 against 051CF0FC0E6CD000) and the NRO
  (0.1.8 against 0.1.7).
- **Horizon-OC's own overlay put on the card** (the user asked about installing sys-clk; advised against a second
  clock manager beside Horizon-OC, whose `hoc-clk` sysmodule sits at sys-clk's own title 00FF0000636C6BFF; the user:
  "Please proceed with option 1 i give you permission", the overlay of the Horizon-OC that is installed). No download:
  the PC has `Desktop\Downloads Old\MegaPackage 23.0.0 V2` with Horizon-OC (`hoc.kip`, the `hoc-clk` sysmodule,
  `config/horizon-oc/config.ini.template`, `switch/.overlays/horizon-oc-overlay.ovl`, all built 07-26). The card's
  `config.ini` begins byte for byte with that package's template, so its Horizon-OC is that one. The card's
  `/switch/.overlays` (listed first, `out/console/p/overlays_before.txt`) had the old `sys-clk-overlay.ovl` (which
  talks to sys-clk's service, so "not running") and no Horizon-OC overlay. `horizon-oc-overlay.ovl` put there
  (1,540,156 bytes, read back: SHA-256 eb78e9aa..., the package's). Nothing else changed: the old overlay left in
  place, the package's `config/horizon-oc/lang` not copied (needed only if the overlay shows no texts).
- **Horizon-OC's settings read through its overlay** (the user opened each page, the screenshots read here,
  `out/console/p/hoc_overlay_*.jpg`; nothing changed). The overlay works (Ultrahand lists "Horizon OC 2.5.1"; it
  shows live clocks, so it and the sysmodule match). Under hbmenu (the Arkanoid title) it shows Max Payne 2's profile
  in force (CPU 1581, GPU 460.8, memory 1600) and the profile "USB Charger" (the console was on a charger then; the
  test runs were on battery). Temporary Overrides: CPU, GPU, memory "Do not override", its Governor CPU and GPU "Do
  Not Override". Global profile: Docked, Handheld and PD Charger all "Do not override" (CPU, GPU, memory), the
  Handheld Governor "Do Not Override". Settings: Governor Settings only "CPU Governor Minimum 612 MHz"; Safety:
  Uncapped Clocks off, Thermal Throttle on at 70 C (the console ran at 44-48 C; the pull-back came half a second after
  a fresh restart); General: polling interval 300 ms, experimental settings off. **Nothing visible sets 1020 for an
  unprofiled title.** Two things fit what the logs show: the pull-back lands on exactly 1020 every time (stock, not a
  governor's varying steps) within 0.4-0.9 s of each set, which matches Horizon-OC's 300 ms polling: it likely puts
  the CPU back to the mode's stock rate when it sees a change on a title with nothing set. Why it let 1785 stand at
  16:50 under the old forwarder is still unexplained.
- **The way round it (a proposal, the user's decision):** a Horizon-OC app profile for the forwarder's title
  05F335E311153000, made through the overlay's Edit App Profile while Max Payne runs, with the docked CPU at 1785, so
  that Horizon-OC itself holds what the port asks docked, as it holds 1581 for Max Payne 2. Handheld can stay unset:
  the tests show a steady 30 there even with the pull-back. A profile is per title and mode, not per level.
- **The Horizon-OC app profile made (the user, "Yes, guide me", then "Done", 2026-11-26 ~23:45):** through the
  overlay, by the user, with Max Payne running from its tile. Read back afterwards (the game closed, nothing
  running): `config.ini` gained, after Max Payne 2's untouched section, `[05F335E311153000]` `docked_cpu=1785` and
  nothing else (`out/console/p/hoc_config_after_profile.ini`). Docked play will show whether Horizon-OC now holds
  1785 for the port (the log's `threads:` lines at about 1785, no `was reset` lines); not tested yet (handheld).
  TESTING.md says how to make the profile.
- **Docked, with the Horizon-OC profile (the user: "Docked, run it", 2026-11-26 ~23:55; the Max Payne 2 session
  told before and after).** The start split in two (a screenshot of the main menu read at 95 s before any menu
  press, after run 4's early presses). **Run d1, Tenements A-1 (`p1_l3-1`), `mp_033`:** the CPU measured at **1785
  MHz before any change** (Horizon-OC's profile already applied), the port's 1785 asked on top, `app: docked: frame
  cap 60, CPU 1785 MHz`; **no `was reset` and no `under` line**, the census 1779-1789 MHz all run. In the level 60.0
  fps in nearly every 5 s window; two dips 140 s in (frames of 1.1 s and 0.2 s, the adaptive cap at 30 for 8 s then
  back to 60), an event of the level or a save (not followed up). **Run d2, Docks B-1 (`p2_l2b-1`), `mp_034`:**
  1785 at the start and held (census 1779-1789, no reset); the level's raise logged `1785 -> 1785`; the adaptive cap
  at 30 from the level's start, then 30.0 fps in every window with the longest frame 34 ms (an even 30), as
  expected (this level takes about 21 ms at 1785). No error, `Exit (0)` both. So Horizon-OC holds what a title's
  own profile sets and resets a title to stock where that title and mode have nothing set. The user's
  profile-making run (`mp_032`, handheld): 1020 at the start, as the profile sets nothing handheld.
- **Decision (2026-11-26, the user's "continue to work uninterrupted ... without stopping to ask me anything"):** the
  console runs that the plan needs go ahead without a separate word for each series, with everything else the rules
  ask unchanged: the Max Payne 2 session told before and after, the tile read on a screenshot before A, the title
  checked after it (stop on a wrong one), logs read only after the close, the card's state restored after each
  series, nothing outside `sdmc:/switch/MPayne-nx` touched.
- **What it means for the profile:** handheld gives a steady 30 in both levels tried (Docks B-1 even with the
  pull-back). Docked, with the Horizon-OC profile, 1785 holds: 60 in Tenements A-1, an even 30 in Docks B-1. On a
  console with Horizon-OC the profile needs that app profile (TESTING.md says how); the handheld per-level raise
  stays partly pulled back (enough for a steady 30 in Docks B-1).

## The console profile after LTO and the natives; the 4x3 matrix copies as natives (2026-11-27, night)

- **On the user's "Continue working, I'm going to sleep. Do whatever needs to be done and document it all."** The
  next target after the profile: the heavy levels' frame time (60 at stock needs the title's thread about twice as
  fast; docked at 1785 Docks B-1 holds an even 30). First a fresh console profile, the last one being from before
  LTO and the five natives since.
- **The profile** (`out/console/prof1`, `mp_035` / `prof_035.bin`; the console was still docked, so 1785 MHz, not
  stock; the frame rate free at 60 without the adaptive cap; `cpu_clock_levels` empty; the sampler from 150 s; Docks
  B-1 from its start, 180-390 s, 205,051 samples of the title's thread): 48.7 fps, 20.5 ms of the title's thread a
  frame. Still flat. Self time: the native 16-bit float load `NE3390` 6.1 % (tens of thousands of calls a frame, its
  body already small), `x87_compare` 3.2 % (an out-of-line call from every x87 compare), the skinning loop 2.6 %,
  `0x119CC` 2.4 %, `N11630` 2.3 %, `0x233680` 2.1 %, the bounds native 1.8 %, the render thread wait 1.8 %, `0x11990`
  1.75 %, `0x11680` and `0x11A85` 1.45 % each, the other vector natives about 1 % each. `report_slot0.txt` has the
  tables.
- **0x11990 / 0x119CC, 0x11A80 / 0x11A85, 0x12190 / 0x121A0** (the recompiler split each at a jump target, so each
  pair is one routine): the 4x3 matrix (a 3x3 and a translation, 48 bytes) copied (`0x11990`, 251 call sites), the 3x3
  constructed from another (`0x11A80`: zeroed twice, then `0x11630`), and the 4x3 copy-constructed (`0x12190`, 104
  sites: `0x11A80`, the translation and rows copied, the translation again, then all twelve words once more with `rep
  movsd`). Natives in `native_math.cpp` (commit ed7f60c): the 48 (36) bytes moved once, which leaves the same memory
  when the matrices lie apart from each other and from the stack slots the original writes, and for `0x12190` the
  direction flag is clear; otherwise the original runs. Every register, the flags (the generated code's own: the
  entry's for `0x11990` and `0x12190`, whose tail calls save the flags they loaded; `xor ecx, ecx`'s for `0x11A80`)
  and every stack slot written (their pushes, `0x11630`'s, the return addresses, `0x11990`'s reuse of its argument's
  slot and of the pushed `ecx`'s, which makes its `ecx` come back as `src + 0x18`) as the original leaves them.
  `ab_target = "copy"` turns these three alone off in B halves.
- **The shadow check had a blind spot:** its stack window ended at the return address, so a routine that writes its
  own argument's slot (`0x11990` does) left the original to start from the changed slot: every call "differed" and
  the run crashed, the original copying from the wrong address. The window now runs to the first argument's slot
  (`kStkAbove` 8). Then, on the PC (`build/docks_b1_pc.txt`, `docks_b2_pc.txt`, `test_shadow = true` for the runs
  only): Docks B-1 88.4 million / 38.5 / 35.6 million calls compared, Docks B-2 51.7 / 23.3 / 21.5 million, **0
  differences**; the earlier natives 0 as well.
- **The NRO** (`build/mp-dk-lto`, SHA-256 abfdfbca..., 26,650,530 bytes, from ed7f60c). Ryujinx, one run (Docks B-1
  through the developer menu, `build/emu_level.ps1`): the level loaded, no error. A slip there: the command started
  the level script a second time; the first run had finished, the second stopped at its first step (the developer
  file already on), so only one emulator ran, but the first's clean-up had been cut off (its output piped into
  `Select-Object -First 3`): the emulator card's developer file and Ryujinx's `Config.json` put back by hand at once,
  both checked.
- **Console, in-run A/B, the same NRO both ways** (`out/console/ab1`; docked, 1785 MHz held, the frame rate free at
  60; Docks B-1 from its start; 30 s halves; the Max Payne 2 session told before and after): `ab_target = "copy"`
  (`mp_036`), the halves in the level: A (the natives) 19.30-19.33 ms, B (the originals) 20.48-20.58 ms, five pairs:
  **1.18 ms less a frame, 5.8 %**. The control `ab_target = "none"` (`mp_037`): its halves in the level 18.01-18.06
  ms, A and B within 0.05 ms. (The two runs' levels differ, 19.3 against 18.0 ms, because the scene at the level's
  start changes with time and the control stood later in it: only halves of one run are compared.) No error in
  either. In the control's start the menu showed at 96 s but did not take the first press yet: the presses landed a
  menu early and ticked "Display FPS", seen on the screenshot and unticked before the level, as in run 4: a menu
  shot is not proof that the menu takes input; the next scripts wait a few seconds more after it.
- **The card** keeps this NRO (exact, so the picture is unchanged, and about 6 % faster in Docks B-1), with the
  shipped settings, the script `# no presses` and the developer file `.off`. Package 0.1.9.
- **0x11680 (the 3x3 product, 1.5 %) and 0x233680 (a sort's comparison, 2.1 %) as natives** (commit 0a3149f):
  `0x11680` is `this = this * m` for the 3x3 (each row: the first two products summed column by column, then the
  third's added, each operation rounded as the precision control says, stored as floats; m read row by row after
  the earlier rows were stored, as the original does, since m may be this). `0x233680` is a "comes before" for two
  objects: two fld / fcomp / fnstsw compares of the float at +0x34 (al 1 below, al 0 above, ah the status word's
  high byte as `fnstsw ax` left it), equal or unordered by the dword at +0 (unsigned). `ab_target = "m2"` turns
  these two alone off. PC shadow check: Docks B-1 15.1 / 56.1 million calls, Docks B-2 12.0 / 25.5 million, 0
  differences. LTO NRO 85434f54 (from 0a3149f); Ryujinx Docks B-1 clean (one uncut run this time, the clean-up
  checked). **Console, in-run A/B** (`out/console/ab2`, `mp_038`, docked at 1785, Docks B-1, the frame rate free):
  A (the natives) 17.85-17.94 ms, B 18.30-18.43 ms, four pairs: **0.46 ms less a frame, 2.5 %**; the control of the
  same night's session (`ab1`, `mp_037`) put the halves within 0.05 ms. No error.
- **Why the scripted presses landed a menu early (runs 4, b1, m1):** not input that was not ready. The main menu
  shows at about 95 s, and the game's attract film starts about 14 s after it when nothing is pressed; my reading
  of the 95 s screenshot took 10-20 s, so the first A sometimes skipped the film instead of choosing [developer],
  and every later press landed one menu early (seven DOWNs wrap the main menu back to [developer]; then A, three
  DOWNs and A tick "Display FPS"). Each time seen on the levels screenshot and put right (unticked, then on to the
  level). Next time: the presses right after the menu screenshot, in the same command, or a check against a
  reference picture of the menu.
- **The card** keeps NRO 85434f54 with the shipped settings. Package 0.1.10. Together tonight's five natives take
  about 8 % off Docks B-1's frame (docked at 1785: from about 20.5 to 18.9 ms by the A/Bs' halves; the two runs'
  scenes differ, so the figures are each run's own).

## The recompiler's code toward 60 at stock (2026-11-27, morning; the user: "Yes, start it")

- **Where the generated code spends** (the LTO ELF of 0.1.10 read statically, `objdump` over the `sub_*` functions):
  stores 933 k, loads 654 k, 141 k calls. The calls the generated code makes into the runtime, apart from the guest's
  own functions and the exception paths: `x86_icall` 7,444 sites and **`x87_compare` 2,313**, which GCC kept out of
  line. A call that is passed `ctx` makes the caller store every guest register it holds in a host register and load
  them again after, so each x87 compare cost a call plus those stores and loads (3.2 % self in `prof_035` before the
  rest). And 4,652 parity computations (`X86_PARITY`, for `jp` / `jnp`) went through the vector unit (`fmov`, `cnt`,
  `addv`, `fmov`), on the jump's path.
- **The x87 compare chain.** 2,337 compares in the game's code; about 2,100 are read by `fnstsw ax`, `test ah, imm`
  (imm within C0 C2 C3: 0x41, 0x05, 0x44, 0x01, ...) and `jz` / `jnz` / `jp` / `jnp`. The generator now keeps the
  compare's two values (`x87ca`, `x87cb`, in the cached x87 path) and gives the jump the condition those bits stand
  for: for each of the four results (greater: ah 0, less: C0, equal: C3, unordered: all three) `ah & imm` decides
  the jump, so the jump is a fixed set of results, written as one comparison (`test ah, 0x41; jnz` is
  `!(a > b)`, `test ah, 5; jp` is `!(a < b)`, `test ah, 0x44; jp` is `!(a == b)`). The compare, the status word,
  ax and the flags are still written as before; only the jump stops waiting on them. `fwait` and `fstp st0` may stand
  between (neither touches ax or C0 C2 C3); any other instruction, a label or a hook ends the chain. 2,133 jumps.
  `RECOMP_X87_FUSE=0` turns it off. The 16 sets' expressions checked against their results (a script over the
  generator's table), and **a checked PC build** (`RECOMP_X87_FUSE_CHECK=1`: every fused jump also evaluates the
  flags' condition and traps where they differ): Docks B-1, Docks B-2 and `p2_l1-2`, 160-170 s each, no trap.
- **`x87_compare` always inlined** (`x86_ops.h`), written as three ordered tests (a NaN fails all three: 0x4500, as
  before). **`X86_PARITY` on AArch64** from the table 0x9669 (bit i set when i has an even number of bits) indexed
  by the byte's two halves folded together: equal to `__builtin_parity(r & 0xFF) ^ 1` for all 256 bytes (checked).
  The PC keeps `__builtin_parity` (one instruction there). Commit 96e862d. The LTO NRO with these (**B**,
  `out/console/cg1/B_fuse.nro`, 1661e9bb..., 26,646,434 bytes): no call to `x87_compare` and no `cnt` left in the
  game's code.
- **The loop barrier.** Every backward jump (27,563 of them, and `loop`, and hooks' backward exits) has
  `X86_BARRIER()`, there so a spin loop reads again what another thread writes. It was `asm volatile("" ::: "memory")`,
  which also makes the compiler store every guest register it holds and load it again on every pass of every loop.
  Now it names only the guest's memory (the 4 GB from `base`, an `"+m"` operand): `ctx` is `__restrict` and never
  guest memory, so a loop's registers stay in host registers, and every load of guest memory after the barrier is
  still made again (checked on a copy loop and a spin loop compiled with devkitA64's GCC: the copy loop lost its
  context loads, the spin loop still loads each pass; clang-cl accepts it too). Each guest thread has its own context.
  PC: Docks B-1 and `p2_l1-2` with it, no trap, no hang. One property: with the context no longer reloaded at a loop's
  jump, GCC may fuse a multiply and an add across it, as it already does across forward jumps and across what LTO
  inlined (the note under "LTO on the console"): a last-bit difference of the kind the builds already have, not a
  picture setting.
- **The PC as a proxy that morning:** its GPU sat in its lowest power state (display asleep), so the PC ran the
  levels at 4-15 fps with the host waiting on the GPU; the game's own time a frame was normal (2.3 ms). Correctness
  only, as always.
- **Register + small displacement addresses as 64-bit offsets** (commit 9e136d3). About 780 k of the game code's 4.1
  million host instructions were 32-bit adds and subtracts with an immediate, most of them an address's displacement:
  `(uint32_t)(reg + disp)` wraps at 4 GB, so GCC adds in 32 bits and loads with `[base, w, uxtw]`. A memory operand
  that is one 32-bit register plus a displacement within 64 KB (no index, no `fs`) is now a 64-bit offset from base
  (`(uint64_t)ctx.esi + 0x1C`), read through the generated code's own `X86_GMEM*` / `X86_GPTR` (a 32-bit address
  still zero extended as before, by `x86_goff`; host code keeps `X86_MEM*`); `lea` stays 32-bit. It differs from the
  32-bit sum only where that would wrap past 0 or 4 GB, which no pointer the game can use plus such an offset does.
  `RECOMP_ADDR64=0` turns it off. In the LTO ELF (**D**, cebc713a..., 26,261,410 bytes): 226 k fewer 32-bit adds, 191 k
  more 64-bit ones (`add x, base, w, uxtw`, shared by about four accesses each), 45 k fewer single loads and stores
  (immediate offsets pair into `ldp` / `stp`); 0.6 % fewer instructions in all. On the A57 an add with an extend may
  take the single multi-cycle pipe, so whether D gains is the console's to say. PC (Docks B-1, B-2, `p2_l1-2`) and
  Ryujinx (Docks B-1) clean.
- **The inliner's limit, tried and dropped**: `PORT_LTO_EXTRA` (new, empty by default; `host-switch/CMakeLists.txt`)
  passes options to the generated code's compile and the link-time compile. On the link alone
  `--param=max-inline-insns-auto=30` changed nothing (GCC records the inliner's limits per function at compile time);
  on both (**E**): 6 % more instructions in the game's code for 1,280 fewer calls of 138,767 (0.9 %). Not worth the
  code size; not taken to the console. The build folder set back to empty after.
- **Candidates for the console** (`out/console/cg1`): A 0.1.10 (85434f54), B fused compares (1661e9bb), C B + the
  barrier (b602b1bb), D C + 64-bit addresses (cebc713a); each one Ryujinx run in Docks B-1, clean. Two NROs, so ABBA
  order with the do-nothing control's halves in each run.
- **0xE3390 (the 16-bit float load) without the vector unit.** `NE3390` was 6.1 % of the title's thread in `prof_035`
  for about 30 instructions on its common path. Its samples, placed by finding its bytes in the 0.1.8 NRO that the
  profile ran (offset 0x79F30): 9.6 % on the half's load, **54 % and 10 % on the last two stores**, which waited on
  GCC's choice to build the float's bits in a vector register (`fmov`, a vector add, `fcvt`) to read them back as the
  float the original's `fld` loads. The PC counted 12.9 million calls in about 110 s of Docks B-1 (tens of thousands a
  frame, set by the particles). `NE3390i` builds the pushed double in integer registers: every float the routine makes
  is normal or zero (a 16-bit denormal is normalised; exponent 31 gives 255), and those convert to double exactly
  (sign; exponent from 127 to 1023; mantissa shifted 29); exponent 255 keeps the float conversion. Checked against
  `double(float)` for all 65,536 halves (bit for bit, 2,046 NaNs among them), and the PC shadow check in Docks B-1:
  12.9 million calls, 0 differences (the other natives 0 too). `ab_target = "h16"` runs the earlier `NE3390` in B
  halves. The LTO NRO with it (**F**, D + this, d544413e..., 26,261,410 bytes): one register move left before the
  store; Ryujinx Docks B-1 clean.
- **The console, series cg1** (2026-11-27 07:00-08:35; the user woke the console: "It's awake", and allowed the runs:
  "Allowed, go on"). The console was in **handheld at the system's clock (1020 MHz)**, not docked at 1785 as in the
  earlier series: the stock-clock case the target is about. Settings `out/console/ab1/none.toml` (in-run A/B with the
  do-nothing control, 30 s halves, the frame rate free under 60, no level clock); Docks B-1 through `[developer]`,
  held 270 s with no input; the title's thread 98 % busy, so a frame's time is the CPU's own. Each run's in-level
  halves (the load's half and the next dropped, the HOME press's half dropped; `cg_halves.py` in the session's
  scratchpad), mean frame time:

  | Run | NRO | ms a frame | spread of its halves |
  | --- | --- | --- | --- |
  | A1 | A 0.1.10 | 31.733 | 0.07 |
  | B1 | B fused compares | 31.549 | 0.12 |
  | C1 | C + barrier | 30.708 | 0.07 |
  | F1 | F + addresses + 0xE3390 | 30.106 | 0.08 |
  | F2 | F | 30.293 | 0.17 |
  | C2 | C | 29.857 | 0.14 |
  | B2 | B | 31.459 | 0.07 |
  | A2 | A | 32.150 | 0.07 |

  Inside a run the halves agree within 0.07-0.17 ms; **between runs of the same NRO they differ by 0.3-2.8 %** (C1
  and C2 by 0.85 ms), more than any one step but the barrier. Each NRO's two runs averaged (the ABBA order cancels a
  steady drift): **A 31.94 ms (31.3 fps), B 31.50 (-1.4 %), C 30.28 (-5.2 %, the barrier -3.9 % of it), F 30.20
  (-5.45 %, 33.1 fps)**. The step from C to F (64-bit addresses and the 0xE3390 native together) is 0.3 %, inside the
  run-to-run spread: not shown to gain, not shown to lose. **In-run A/B of 0xE3390** (run Fh, F with `ab_target =
  "h16"`, `out/console/cg1/h16.toml`): A halves (NE3390i) 30.247 ms, B halves (the earlier NE3390) 30.283 ms, 0.12 %,
  about the halves' own spread: the 6.1 % the profile gave the routine was mostly the load and stores it must make.
  Logs `out/console/cg1/mp_040.log` to `mp_048.log` (mp_039 is a launch closed at the menu).
- **The session's procedure, as it ran.** The first launch missed the menu (polling from 80 s, the attract film
  already playing) and the second's matcher took the **Loading** screen for the menu (its wide area held the title,
  which both show: 4.8 against the threshold 6), so B1's first presses were lost and its navigation was finished by
  hand from the screenshot. Fixed for the rest: `menu_match.py` scores only the menu list (the real menu is 0.0 against
  one of its two looks, the Loading screen 13, the film 19 or more), the match is confirmed on a second screenshot,
  and each screen on the way (`[developer]`, the parts, the levels) is scored against A1's before the next press and
  the script stops on a miss. The level's line was read on its screenshot before every A, the tile's name before
  every launch, the title ID after it. The card: the settings backed up (`card_toml_before.toml`, aa65e618) and put
  back, the developer file back to `.off`, 0.1.10 back as the NRO; the Max Payne 2 session told before and after.
- **The spread between runs, and the guest space's placement** (commit below; not yet measured on the console). The 4
  GB guest space sat wherever `virtmemFindAslr` put it (any 4 KB boundary: 0x...5C3000, 0x...239000, ... in cg1) and
  its backing heap blocks at 4 KB boundaries. The kernel maps a range with 2 MB (or 64 KB) entries only where the
  virtual address, the physical one and the length all allow it, so the game's memory was almost certainly mapped
  4 KB at a time, and the A57's translation cache (about 4 MB of reach at 4 KB) misses on its scattered reads, by an
  amount that may change with the launch's address. **`guest_align`** (new setting, boot only, read but never written
  back, default 1; `kernel/memory.cpp`): the space at a 2 MB boundary (found with 2 MB to spare and rounded up), each
  backing block 2 MB-aligned when it is 2 MB or more at a 2 MB guest address (the two 64 MB blocks, the 8 MB ones),
  64 KB-aligned otherwise; the 4 KB placement if an aligned block cannot be had. `guest_align = 0` is the earlier
  placement, so one NRO measures both ways. Only where the memory sits changes. The LTO NRO (**G**, F + this,
  `out/console/cg1/G_align.nro`, 3a9ef4ae..., 26,265,506 bytes); Ryujinx Docks B-1 clean, the log showing the space
  at 0xB53400000 and every block on a 2 MB boundary. Its console runs first did not start (the session's permission
  check refused the launch as an addition to the series the user had allowed); the card was restored meanwhile.
- **G on the console** (the user: "Yes, run G"; the console asleep, then "It's awake"; 09:05-09:40). The same NRO G
  four times in Docks B-1, handheld at 1020 MHz, the settings `goff.toml` / `gon.toml` (none.toml plus `guest_align`),
  order off, on, on, off:

  | Run | guest_align | guest space | ms a frame | spread of its halves |
  | --- | --- | --- | --- | --- |
  | G0a | 0 | 0x214172D000 | 30.292 | 0.15 |
  | G1a | 1 | 0x6AC1C00000 | 29.470 | 0.17 |
  | G1b | 1 | 0x45E5000000 | 29.443 | 0.11 |
  | G0b | 0 | 0x5268E32000 | 30.293 | 0.07 |

  **Aligned: 29.46 ms against 30.29, 2.8 % less**, both pairs within 0.03 ms of each other. With all five changes
  Docks B-1 at the stock clock takes **29.46 ms (33.9 fps) against 0.1.10's 31.94 (31.3 fps): 7.8 % less**. The
  logs show every aligned block on a 2 MB boundary (heap blocks 0x53CCE00000, 0x53D1000000, ...); no error lines.
  The default stays 1. Logs `out/console/cg1/mp_049.log` to `mp_052.log`. The card keeps NRO G with the shipping
  settings (aa65e618) and the developer file off; the Max Payne 2 session told before and after (and of the finding:
  its runtime has the same placement). **Carried over to Max Payne 2** (that session's message, 2026-11-28, after its
  console series): ABBA at 1581 MHz on an idle scene (Resume Game, 118 draws a frame), game work 9.007 / 8.962 ms with
  `guest_align` 0 against 8.707 / 8.732 ms with 1: 2.9 % less, the same direction and size as here.
- **Where this leaves 60 at stock.** Docks B-1 at 1020 MHz now takes 27.0 ms a frame against 31.9 ms in 0.1.10 (with
  the game's own calls below); 60 needs 16.7 ms, 1.62 times less. The day's changes are worth 15.5 %. The inlining showed what the calls between the
  generated code and its helpers cost; the same holds for the calls between the game's own functions (the guest
  registers kept in memory across every call that is passed the context), which is where the next large gain is.
- **A console profile of 0.1.11** (the user: "Yes, keep going", then "It's awake"; `out/console/prof2`, `mp_053` /
  `prof_053.bin`; handheld at 1020 MHz, the frame rate free under 60, the sampler from 150 s, Docks B-1, 200-420 s,
  214,134 samples of the title's thread; 33.5-33.7 fps with the sampler on, about 1 % under the measured 33.9). Before
  the launch the Home menu had System Settings selected (the user had been in the settings), then Max Payne 2 after
  one press up: two presses left reached the Max Payne tile, read on its screenshot before A. **`x87_compare` is gone
  from the table.** Self time: the 16-bit float load (`NE3390sel`) 7.13 %, the skinning loop 3.05 %, the 4x3 copy
  `N11990` 2.68 %, the bounds native 2.17 %, the render thread's wait 1.88 %, the 16-bit float store `NE3300` 1.76 %,
  `N11860` 1.55 %, the render thread's hand-off 1.50 %, then a flat run of game functions near 1 % each. **The natives
  together take about 22 %.** Inside `NE3390sel` (samples per instruction, `prof_pcs.py` in the session's scratchpad):
  52 % on its last store (`ctx.esp`), 12 % on the store of the pushed double (still behind one `fmov` to the vector
  register), 7 % on the 16-bit load; the arithmetic between holds almost none. Its callers (`prof_callers.py`):
  0x281380 21 %, 0x281C90 21 %, 0x2808B0 16 % (0x2808B0 adds two 16-bit 3-vectors: six loads, three float adds,
  three stores, every one a call). The particle code under 0x282360 is the largest hot tree: **15.9 % inclusive**.
  Around each call the generated caller stores `esp` and the return address, calls the routine (its tests of the
  natives' flags, then the native), and reloads `top`, `esp` and the pushed slot the native has just stored.
- **The natives inlined into their callers** (commit 645ded3). Each routine (`sub_00011630` ... `sub_00233680`) runs
  its native in place when its group's flag is set, with no other test on the way: `g_native_fast` (natives on, no
  shadow check), `g_native_fast_h16` (and 0xE3390's in-run switch on its integer version), `g_native_fast_copy`,
  `g_native_fast_m2` (UpdateNative, once a frame); otherwise the earlier dispatch, now out of line (`RunSlow`,
  `RunCopySlow`). The bodies and the routines are `always_inline`, so link-time optimisation places them at every call
  site: **no call to any of the thirteen left in the ELF, 2,058 out-of-line slow paths in their place, the NRO 635 KB
  larger** (26,900,386 bytes, db4ecd78..., **H**, `out/console/cg1/H_inline.nro`). The natives' code is unchanged, and
  the shadow check still compares them through the out-of-line path. `ab_target = "inline"` clears the four flags in
  B halves, so the same natives run through an out-of-line call there, as before: one NRO measures it
  (`out/console/inl1/inline.toml`, with `none.toml` as the same session's control). The generated code and the
  natives are both compiled -O2 with the same aliasing and char options, so GCC inlined across them without complaint
  (its warning that `always_inline` wants `inline` too, 13 times, is only a note). Ryujinx Docks B-1 clean (the
  script's output kept whole this time, its clean-up seen to run). As with LTO, a multiply in a native and an add in
  its caller can now meet in one fused instruction: a last-bit difference of the class the builds already have.
  The console runs first did not start (the session's permission check refused the launch as more than the profile
  run the user had allowed; the card was put back at once).
- **H on the console** (the user: "Yes, run H"; `out/console/inl1`, 10:55-11:15, handheld at 1020 MHz, Docks B-1, the
  same NRO both runs). **In-run A/B** (`ab_target = "inline"`, `mp_054`): A halves (in place) 27.47, 27.46, 27.46 ms;
  B halves (the out-of-line call) 30.70, 30.79, 30.78, 30.86 ms: 3.32 ms, B/A 1.121. **The control** (`ab_target =
  "none"`, `mp_055`): every half 27.49-27.52 ms (spread 0.03). So **H takes 27.51 ms a frame (36.4 fps) against
  0.1.11's 29.46 (6.6 % less) and 0.1.10's 31.94 (13.9 % less)**. The B halves stand 1.3 ms above 0.1.11: their
  out-of-line path is the same call as before plus one more test, but the code around it is 635 KB larger, so the
  in-run figure overstates the step from 0.1.11; the control against G's runs is the measure of it. No error lines.
  The card keeps NRO H with the shipping settings (aa65e618) and the developer file off; the Max Payne 2 session told
  before and after (and of the finding: its natives are called the same way). Package 0.1.12.

## The game's own calls (2026-11-27, midday; the user: "Yes, start it")

- **What a call costs here.** Each call in the generated code is the return address pushed on the guest stack and a C
  call that is passed the context; GCC stores only the guest registers it holds that changed, and reloads after the
  call only those it needs next (0x282360's call of 0xF42D0: two context stores, the push, `esp`, one x87 slot; two
  reloads). Flags are not saved before a call nor reloaded after it (compiled code never carries flags across one), and
  a `ret` only moves `esp`: no flag traffic to remove. What the boundary costs is that the callee's work cannot join
  the caller's: values go out to the context and come back, as the natives' calls showed (6.6 % when they were placed
  in their callers). PGO, the compiler's own lever for this, is out: GCC 16.1's link-time step crashes on it (above).
- **The candidates** (`inline_cands.py` in the session's scratchpad, from `prof_053` and G's ELF): the game's functions
  by self time with their host code size, their x86 call sites and the callers the samples saw. Small, hot and called
  from few places: 0x1A820 (0.97 %, 356 bytes, 31 sites), 0x1F6210 (1.00 %, 468, 39), 0x233CA0, 0xE68A0, 0x1A1A60,
  0xF42D0 (1.48 %), the C runtime's `floor` 0x2C85AB (1.19 %) with 0x2D2164 and 0x2D1FFF, 0x12420, 0x1A880, ... 24 in
  all, about 15 % of the frame. Left out: 0xCC280 (calls itself), and the C runtime's `__RTDynamicCast` 0x2C7140 and
  its neighbour 0x2C69C5 (1,030 and 1,080 call sites; the runtime's type code 0x2C6000-0x2D2FFF is 4.4 % of the frame
  with `floor`: a native with a per-(type, target) cache is a later candidate), and 0x1E8B30 (823 sites).
- **`[xbe] inline`** (commit f8721d4; recompiler `main.cpp`, `codegen_emit.cpp`; `x86_ops.h`): a listed function's
  body is `X86_FUNC_INLINE` and its entry `X86_WEAK_FUNC_INL`, both `always_inline` under LTO (`X86_LTO_INLINE`), so the
  inliner places it at every call site. The entry is strong, not weak (GCC does not inline a body that can be replaced
  at link time), so a listed function cannot also have a host definition (checked: none of the 24 has one; 0x116F0 is
  only called by the bounds native, which now gets it in place). The entry tests `x86_inline_on` (runtime
  `cpu/dispatch.cpp`): while false the callers use an out-of-line copy (`name_ool`), so `ab_target = "ginline"`
  measures it with one NRO (UpdateNative clears it in B halves). A function whose body calls itself is left out of
  line with a message. Without LTO the macros are the earlier ones, so the PC build is unchanged (it compiles).
  Generation: "functions inlined into their callers 24 of 24 listed". The LTO NRO (**I**, `out/console/cg1/
  I_ginline.nro`, 1cdd6ff3..., 27,539,362 bytes, 639 KB over H): no direct call to any of the 24 left, 11 to 314
  out-of-line fallbacks each. Ryujinx Docks B-1 clean.
- **I on the console** (the user: "Yes, run I"; `out/console/gin1`, 12:15-12:40, handheld at 1020 MHz, Docks B-1, the
  same NRO both runs). **In-run A/B** (`ab_target = "ginline"`, `mp_056`): A halves (in place) 26.99, 26.99, 26.97 ms;
  B halves (out-of-line copies) 27.75, 27.61, 27.77, 27.59 ms: 0.70 ms, B/A 1.026. **The control** (`mp_057`): every
  half 26.96-26.99 ms (spread 0.03). So **I takes 26.98 ms a frame (37.1 fps) against H's 27.51 (1.9 % less) and
  0.1.10's 31.94 (15.5 % less)**. As with H, the B halves stand a little above the earlier NRO (27.68 against 27.51:
  the larger code and the flag's test), so the control against H is the measure. No error lines. The card keeps NRO I
  with the shipping settings (aa65e618) and the developer file off; the Max Payne 2 session told before and after.
  Package 0.1.13. The list can grow by the next profile; `floor` and `__RTDynamicCast` as natives are the next
  candidates in the C runtime (about 1.9 % and 2.5 % of the frame).
- **The C runtime's floor as a native** (the user: "Yes, go on"; commit bb356a1). 0x2C85AB with `_ctrlfp` (0x2D2164)
  and `_frnd` (0x2D1FFF), about 1.9 % of the frame in `prof_053`: `_ctrlfp` loads the whole control word kept at
  0x4DC010 (mask 0xFFFF) and returns the old one; a finite x goes through `_frnd` (`frndint` via the stack); the result
  is compared with x (`fcomp`, then `fnstsw`, `test ah, 0x44`, `jp`); a differing result with the precision exception
  unmasked in the old word (bit 0x20 clear) takes `_except1`'s path; else `_ctrlfp` puts the old word back. `N2C85AB`
  does that path in place and runs the original for infinity, NaN and the unmasked inexact case. Left as the original
  leaves them, traced instruction by instruction: `eax` the loaded word sign extended (the second `_ctrlfp`'s
  `movsx`), `ecx` x's high word's top half with the old word (that call's rewritten mask slot, popped), `edx`, `edi`
  untouched, `ebx`, `esi`, `ebp` restored, the result in the pushed x87 slot, `fcomp`'s condition bits, the old control
  word, and the ten stack slots below the return address (saved `ebp`, the result over the two pushed `ecx`, saved
  `ebx` / `esi`, the second `_ctrlfp`'s two argument slots, its return address, its saved `ebp`, and its pushed `ecx`
  with `fnstcw`'s word in its low half). The flags stay the caller's: the generated code stores flags before a tail
  jump only, and floor makes none. Inlined into its callers like the other natives (35 places: 0xF42D0, one of its
  callers, is on the inline list at 11 sites); group switch `g_native_crt`, `ab_target = "crt"` for an in-run A/B.
  Floor left the `[xbe] inline` list (a listed function cannot also have a native); its helpers stay on it. **PC
  shadow check** (the pad script `build/docks_b1_pc.txt` reached Docks B-2, 200 s): 8.09 million calls compared, 0
  differences; every other native 0 (E3390 185.7 million, 11860 192.2 million, ...). The PC settings file restored
  (bce6c37a). LTO NRO **J** (`out/console/cg1/J_floor.nro`, 33d0d357..., 27,506,594 bytes); Ryujinx Docks B-1 clean.
- **`__RTDynamicCast` (0x2C7140) not taken now.** An exact native would have to leave the SEH frame (about twenty stack
  slots and `fs:[0]`), the search helpers' frames, the registers their name-compare loop leaves and the `bad_cast` throw
  for reference casts as the original does, most of it below the shadow check's 16-byte window; the cast with its
  helpers is about 1.5 % of the frame, so a per-(type, target) cache might give 1 %. Left for after a fresh profile.
- **J on the console** (the user: "Yes, run J"; `out/console/crt1`, 13:40-14:00, handheld at 1020 MHz, Docks B-1, one
  NRO both runs). The Max Payne 2 session had ended (no other session on the machine): nobody to tell; the Home menu
  had Virtual Game Cards selected (someone had used the console), then Max Payne 2 after one press up, then the Max
  Payne tile after two presses left, read before A. **In-run A/B** (`ab_target = "crt"`, `mp_058`): A halves (the
  native) 26.83, 26.79, 26.83 ms; B halves (the original floor) 27.06, 27.06, 27.08, 27.05 ms: 0.25 ms, B/A 1.009.
  **The control** (`mp_059`): every half 26.76-26.84 ms. So **J takes 26.80 ms a frame (37.3 fps), 0.7 % less than
  I and 16.1 % less than 0.1.10's 31.94**. No error lines. The card keeps NRO J with the shipping settings (aa65e618)
  and the developer file off. Package 0.1.14.
- **Decision (14:00, the user: "Please continue to work uninterrupted until game is completed without stopping to ask
  me anything ... I'll be out for a number of hours, so please proceed with steps that need my attention").** Console
  runs the plan needs go ahead without a separate word per series while the user is away. Every other rule stays:
  another port session told before and after when one is running (none is now), the tile's name read before A, the
  title ID checked after it, logs read only after closing, the card's settings and developer file restored after
  each series, only `sdmc:/switch/MPayne-nx` touched, nothing pushed or published.
- **The profile of 0.1.14** (`out/console/prof3`, `mp_061` / `prof_061.bin`, Docks B-1 at 1020 MHz, 185-420 s, 228,684
  samples). The first try (`mp_060`) loaded no level: the level list's screenshot read for 36 s let the attract film
  start (about 35 s idle on a menu), and the level's A only skipped the film. **The navigation now checks the
  highlighted row** (the Docks B-1 row's box against A1's: 0.0 in every run, the unselected rows 14-15; threshold 5)
  and the level's A follows in the same command; the screenshots are read after. With the inlined functions counted
  in their callers: the particle tree about 11.5 % (0x281C90 5.0 %, 0x281380 3.1 %, 0x280DE0 2.1 %, 0x2829D0 1.35 %),
  0x1A38F0 4.0 %, the bounds native 3.5 %, skinning 3.3 %, `x86_icall` 1.6 %, `type_info::name` (0x2C69C5, 1,080 call
  sites) 1.0 %, a once-only set-up (0x1E8B30, 823 sites) 0.8 %, `__RTDynamicCast` 0.7 %.
- **Candidate K** (commit 51bb4dc): natives for `type_info::name`'s kept-name path and 0x1E8B30's done-flag path
  (`ab_target = "rt"`; their other paths run the original once, so the shadow check compares the fast paths only: PC
  33.2 million calls each, 0 differences; the two counts equal, always called as a pair); `X86_ICALL`, the indirect
  call's cache tested in place at 8,022 sites (`ab_target = "icall"`); six more on the inline list. NRO 7cc13bd4
  (819 KB over J); Ryujinx clean. **Console** (`out/console/k1`, one NRO, four runs): `rt` A 26.75 / B 27.34 ms
  (0.60 ms); `icall` A 26.66 / B 26.87 ms (0.22 ms); `ginline` A 26.73 / B 27.08 ms (0.35 ms, the whole list of 29);
  **the control 26.70 ms**, against J's 26.80: only 0.1 ms, where the three A/Bs add to 1.2 ms. An in-run A/B moves a
  switch inside one layout of the code; what the larger code costs everywhere (the instruction cache) is in both
  halves and in neither difference. About half of the 819 KB is the 8,022 in-place checks. **Trial K2**: the same
  code built with `X86_ICALL_PLAIN` (every indirect call through `x86_icall` again; `PORT_LTO_EXTRA=-DX86_ICALL_PLAIN`),
  its control run against K's, to see what the checks' size costs.
- **K2 on the console** (`out/console/k2`, control settings only, order K2, K, K2): K2 26.49 and 26.35 ms, K 26.70 ms
  (both K runs 26.70). **The 8,022 in-place checks cost more than they save**: K2 runs 0.28 ms faster than K, its
  in-run gain (0.22 ms) eaten by what 504 KB more code costs everywhere. **K2 is 0.1.15: 26.42 ms a frame (37.9 fps),
  1.4 % less than 0.1.14, 17.3 % less than 0.1.10's 31.94.** No error lines; Ryujinx Docks B-1 clean (NRO 9c29948b,
  27,821,986 bytes, built from this commit's source with `PORT_LTO_EXTRA=-DX86_ICALL_PLAIN`). The card keeps K2 with
  the shipping settings. The next commit makes the plain call `X86_ICALL`'s default (the in-place check opt-in,
  `X86_ICALL_INLINE`) and empties `PORT_LTO_EXTRA` again, so a build without options gives K2's code.
- **The lesson for the next steps:** an in-run A/B shows a change's work, not what its size costs the rest; a change
  that grows the code by hundreds of KB needs a control run against the earlier NRO too (as each of the day's steps
  had: I, J, K, K2).
- **The skinning and bounds natives in float** (candidate L). Both computed every x87 operation in double and rounded it
  to float (`R(dbl, ...)`), two conversions per operation on their dependency chains (skinning 3.3 % of the frame,
  bounds 3.5 % in `prof_061`). With the precision control at 24 bits (the game's), every operand is a float (the mesh,
  the matrices, the weights, the centre, the sums the original stores as floats), and for float operands the double
  operation rounded to float is the float operation itself, bit for bit (a product of two floats is exact in double;
  for + - * / double's 53 bits are at least 2 x 24 + 2, so rounding twice equals rounding once). So `LoopT<float>`
  (skinning) and `DistLoop<float>` (the bounds' second loop) do each operation once in float; `<double>` is the
  earlier code with the precision at 53 or 64 bits. Both files keep fused multiply-add off (`#pragma GCC
  optimize("fp-contract=off")`, clang's `fp contract(off)`), which the PC cannot check (its x64 build has no FMA):
  the Switch ELF is checked for fused instructions in the float loops. PC shadow check (Docks B-2; the PC's GPU idle
  again, 4 fps): skinning 4,560 calls, bounds 280,275 calls, 0 differences.
- **L on the console** (`out/console/l1`, control settings only, order L, K2, K2, L; L and K2 have the same size, so
  the card's NRO was read back and its hash checked before each run): L 26.19 and 26.23 ms, K2 26.46 and 26.46 ms.
  **The float loops take 0.25 ms a frame (0.9 %).** **L is 0.1.16: 26.21 ms a frame (38.2 fps), 17.9 % less than
  0.1.10's 31.94.** No error lines. The card keeps L with the shipping settings (aa65e618).
- **Decision: the dead stack (2026-11-27, 17:15, while the user is away).** Until now every native also wrote the stack
  slots below the returned esp as the original leaves them (its pushes, its calls' return addresses). From the
  insertion sort on, a native may leave the stack below the esp it returns with as it was: no code can read those slots
  without first pushing over them, short of a bug that reads uninitialised locals, and such a bug already sees other
  values on this port than on the Xbox, since the HLE layer's host functions (D3D, DirectSound, the kernel) never write
  the guest stack the way the Xbox's libraries did. Everything else stays exact: every register, the x87 slots and
  condition bits, the control words, all memory at or above the returned esp, all other memory. The shadow check
  compares those.
- **The insertion sort 0x1A38F0 as a native** (candidate M). 4.0 % of the frame in `prof_061`: an insertion sort over
  56-byte elements (a dword, a 4x3 matrix, a float at +0x34) by 0x233680's "comes before", called once a frame from
  0x1A5340; three quarters of its time was the moves (0x1A1A60, a rotate by cycles through the 56-byte copy
  constructor and assignment, which go through the matrix copies). `N1A38F0` makes the same comparisons in the same
  order and each move one memmove. Left as the original: eax (last), ecx and edx (the last comparison's, or when the
  last element moved the rotate's last assignment's: ecx the rotate's temporary + 0x1C, the temporary at entry esp -
  0x60; edx the dword at +0x34 of the element first at dst + 56, where the rotate's one cycle starts, since
  gcd(k + 1, k) = 1: the first try took the moved element's and the shadow check found it), the x87 slot below the top
  and the condition bits of the last comparison. Its own shadow check (`SortShadow`) compares the registers, the slot
  and the whole array on every call: PC Docks B-2, 13,965 calls, 0 differences (every other native 0). Group switch
  `g_native_sort`, `ab_target = "sort"`.
- **M on the console** (`out/console/m1`, 17:15-17:55): in-run A/B `ab_target = "sort"` (`mp_073`): A (the native)
  25.43-25.47 ms, B (the original sort) 26.35-26.45 ms: 0.95 ms. Control runs M, L, M (the card's NRO hash checked):
  M 25.61 and 25.61 ms, L 26.28 ms. **M is 0.1.17: 25.61 ms a frame (39.0 fps), 2.5 % less than 0.1.16 and 19.8 % less
  than 0.1.10's 31.94.** No error lines. The card keeps M with the shipping settings (aa65e618).
- **The particles' 16-bit vector add 0x280DE0 as a native** (candidate P). `this->half3 += *vec` for the particle code
  0x281380 (2.1 % of the frame with what it calls): vec's floats made 16-bit by 0xE3300, then 0x2808B0 loads both halves
  as floats (0xE3390), stores the first as a float, adds at the precision control, stores the sum as a float and makes it
  16-bit: twelve 16-bit native calls. `N280DE0` does them in one pass with the same helpers' arithmetic
  (`FloatToHalf16`, `Half16ToFloatBits`). Left as the original: eax this, ecx the last 16-bit store's, edx its 16 bits
  (0xE3300's edx has none above them), the x87 slot below the top (the last sum as the register held it). Its frame,
  0x2808B0's and the argument's slot (where the first 16-bit value goes) all lie below the esp it returns with: not
  written (the dead stack). `Shadow` takes a `stack` switch for such natives (the window below esp not compared). PC
  shadow check (Docks B-2): 140,456 calls, 0 differences; every other native 0. Group switch `g_native_part`,
  `ab_target = "part"`.
- **P on the console** (`out/console/p1`, 18:10-18:50): in-run A/B `ab_target = "part"` (`mp_077`): A (the native)
  24.87-24.89 ms, B (the original) 25.19-25.33 ms: 0.39 ms. Control runs P, M, P (the card's NRO hash checked): P
  25.07 and 25.18 ms, M 25.61 ms (as in both its runs before). **P is 0.1.18: 25.13 ms a frame (39.8 fps), 1.9 % less
  than 0.1.17 and 21.3 % less than 0.1.10's 31.94.** No error lines. The card keeps P with the shipping settings.
- **The profile of 0.1.18** (`out/console/prof4`, `mp_081` / `prof_081.bin`, Docks B-1 at 1020 MHz, 185-420 s, 230,233
  samples): the particle routines 0x281C90 5.2 % and 0x281380 4.3 % (now with the vector add in it), the bounds native
  3.8 %, the float skinning loop 2.8 %, 0x23BFC6 2.5 %, the render thread's wait 2.4 %, 0x1B3C70 2.0 %, `x86_icall`
  1.8 %, the render thread's hand-off 1.7 %, then a flat run of game functions near 1 % each. 0x281380 is 438 lines of
  x86 with 81 x87 instructions, 18 calls of 0xE3390, 15 of 0xE3300, six of 0x11860, two of the vector add and one of
  itself; 0x281C90 316 lines, 57 x87 instructions, 32 calls. Natives for them are the next large step (each a few
  hours with the shadow check), with the render thread's wait and the hand-off on the host side.
- **The day at the stock clock (handheld, 1020 MHz), Docks B-1, ms a frame:** 0.1.10 31.94; F (the recompiler's four
  changes) 30.20; G (aligned guest memory) 29.46; H (natives inlined) 27.51; I (game functions inlined) 26.98; J (floor)
  26.80; K2 (type_info::name and the set-up's fast paths, six more inlined) 26.42; L (float skinning and bounds) 26.21;
  M (the depth sort) 25.61; **P (the particles' vector add) 25.13, 39.8 fps: 21.3 % less**. 60 at stock needs 16.7 ms,
  1.5 times less than now.
- **The next candidates, read but not started** (from `prof_081`):
  - **0x23BD80 / 0x23BFC6** (2.4 %): the per-object loop that builds the depth-sort list: each object's world matrix
    (0x11680, 0x117E0, 0x11770: natives, 40 % of the samples), its depth (three products and sums), the 56-byte element
    copy-constructed (0x12190) and pushed (0x23A080: with capacity, 0x1A2820 copies it in under an SEH frame; else
    0x239500 reallocates), then 0x1A5340, whose insertion sort is native. Half the samples are the generated glue between
    the natives; a native would be the whole loop.
  - **0x281C90** (5.2 %): the particle draw set-up: the globals at 0x51F598-0x51F5D4 filled from the particle's 16-bit
    fields, colour and size interpolation (0xF42D0, 0x1A820), two branches by particle type, an `idiv`. **0x281380**
    (4.3 %): the particle update, 81 x87 instructions, 33 16-bit loads and stores, recursion. Each a few hours with the
    shadow check.
  - **The render thread's wait** (2.4 %): 8 waits a frame, 0.58 ms, all "resource": the title locks a buffer the render
    thread's queue still reads (BlockOnResource / BlockUntilNotBusy). Removing them means copying such a buffer's
    contents into the queue at record time: a renderer change with the picture at stake, not taken while the user is away.
- **The PC as a proxy, again:** the PC's GPU idled with the display asleep (4 fps), so its scripted menu presses landed
  before the menus were ready and a twelve-level sweep loaded no level after the first. The shadow sweep was moved to
  the emulator (the Switch build has the same shadow check: `test_shadow = true` in a toml passed by `-Toml`).
- **The shadow check on the Switch build: the generated code fuses, the natives do not** (2026-11-27, 19:20-20:05). Nine
  levels in Ryujinx with `test_shadow = true` (`p1_l1b-1`, `p1_l2-1`, `p1_l3b-3`, `p1_l4-2`, `p2_l1-3`, `p3_l1-3`,
  `p3_l2b-2`, `p3_l5b-1`, `p3_l6-2`; parts Ia to IIIb; the script `emu_shadow_sweep.ps1` in the session's scratchpad,
  each run's toml put back by `run_ryujinx.ps1`, the developer file and `Config.json` after): no error lines, every
  native 0 differences in every level **except** 0x11770 (about 30 % of its calls), 0x117E0 (about 20 %), 0x11680 (about
  5 %) and the skinning loop (every call), all in "the object's memory" (the computed floats), never in registers or
  the stack. The PC build had 0 for all four. **The cause, checked in the Switch ELF:** the generated originals contain
  fused multiply-adds (`fmadd` / `fmsub`): 6 each in `__imp__sub_00011770`, `__imp__sub_000117E0`,
  `__imp__sub_00011680`, 64 in `__imp__sub_002E8850`; the natives' copies none. GCC compiles the generated code with
  its default `-ffp-contract=fast`: where the x87 code rounds a product to float and then adds, GCC narrows the casts
  to float operations and fuses them, skipping that rounding. The natives' files have `fp-contract=off`, so **on the
  Switch the natives give the x87's results and the generated code they replace does not**, by a last bit here and
  there. The PC (x64 without FMA) cannot fuse, which is why its shadow check found nothing. This has held since the
  first natives (2026-11-25): on the Switch each native moved some last bits from the generated code's result to the
  x87's. The notes called the generated code's fusing "a last-bit difference of the kind the builds already have";
  that stands, and it now has a measure. **Not changed here:** compiling the generated code with `-ffp-contract=off`
  would make the whole Switch build compute as the x87 (and as the PC build), changing last bits of the picture against
  every Switch build so far: the user's decision ("anything that changes the picture is a separate config and my
  decision"). A trial build with it (`PORT_LTO_EXTRA=-ffp-contract=off`) is measured below so the decision has numbers.
- **Trial Q: the generated code without fused multiply-adds** (`PORT_LTO_EXTRA=-ffp-contract=off`, the same source as
  0.1.18; NRO 89a6fe4b..., 27,867,042 bytes, `out/console/cg1/Q_nofma.nro`). Fused instructions in the ELF: 711 against
  P's 11,401 (the 711 are in the host code: libraries, the renderer). **Ryujinx with the shadow check** (`p1_l1b-1`,
  `p2_l2b-1`): every native 0 differences on every call, the skinning loop and the three vector routines included,
  no error lines: the Switch build then computes as the x87 and as the PC build. **Console** (`out/console/q1`, control
  settings, Q, P, Q): Q 24.96 and 25.01 ms, P 25.09 ms: **no cost, 0.4 % faster.** No error lines. **Not shipped**: it
  changes last bits of the picture against every Switch build so far (towards the x87's), which is the user's decision;
  the card keeps 0.1.18 (P). The build folder `build/mp-dk-lto` holds Q's build and its cache has
  `PORT_LTO_EXTRA=-ffp-contract=off`: the next build passes `-DPORT_LTO_EXTRA=` (or the user's choice) explicitly.
- **0.1.19: no fusion, the user's decision** (2026-11-27, 21:55-22:05; "Yes, ship Q"). `-ffp-contract=off` is now the
  default for the generated sources (appended after the LTO options, so their order equals Q's) and the link-time
  compile (`host-switch/CMakeLists.txt`, commit 622c7f1); `PORT_LTO_EXTRA` is empty again in `build/mp-dk-lto`. The
  build with `-DPORT_LTO_EXTRA=` recompiled nothing (the flags files unchanged: 65 compile lines and the link line carry
  the option) and gave Q's NRO, 89a6fe4b..., 27,867,042 bytes, the one measured on the console (24.96 / 25.01 ms against
  P's 25.09). **Package 0.1.19** (`out/package`, from 622c7f1; 0.1.18 in `out/old/package-0.1.18`). The card: the NRO
  and the shipping settings (aa65e618) read back by FTP and hashed; the developer file `.off`. From here on the
  emulator's shadow check holds every native to the Switch build's own generated code, bit for bit: a native that
  differs there is wrong, not a fusing artefact. The PC build needs no change (x64 without FMA does not fuse).
- **The profile by innermost function** (2026-11-27, 22:00; `prof_inner.py` in the session's scratchpad: every sample
  of `prof_081` resolved to the innermost inlined function, so a routine inlined into many callers shows its total):
  `x87_compare` 3.74 %, `NE3390i` 3.18 %, the float skinning loop 2.75 %, the render thread's wait 2.47 %, the bounds
  native 2.14 %, `svcSendSyncRequest` 1.73 %, 0xF42D0 1.66 %, 0x281380 1.66 %, `x86_icall` 1.49 %, 0x281C90 1.34 %, ...,
  0x1A820 0.88 %, 0x1A880 0.63 %; the natives' flag loads 0.99 % (spread over 502 sites: the samples land on the load
  after a store; the flags have a cache line of their own, nothing to fix there). Inside 0x281C90 (`prof_lines.py`):
  27 % its own code, 24 % 0xF42D0, 22 % the two float-to-int routines (with `x87_to_i32` 4 %), 12 % `NE3390i`.
- **The x87 compare, branch-free** (`runtime/cpu/x86_ops.h`): `a > b ? 0 : a < b ? 0x100 : a == b ? 0x4000 : 0x4500`
  compiled to a signalling compare, two branches and a second, quiet compare at each of its thousands of inlined sites.
  Now each bit on its own (C0 = !(a >= b), C3 = !(a <> b), C2 = unordered, with the quiet builtins): one `fcmp` and
  three conditional sets, no branch. The same bits for every pair: 80,681,445 pairs checked on the PC (zeros,
  infinities, NaNs, denormals, random bit patterns, five starting status words), 0 differ. The NRO 61 KB smaller.
- **The float-to-int routines 0x1A820 / 0x1A880 as natives** (`NFtol`): round to nearest / truncate whatever the
  control word says; the original stores the control word in its frame, changes the rounding when it differs, fistp,
  restores. The native leaves eax (the int; the integer indefinite out of range), ecx (the dword it reads back where
  it stored the control word: that word and the two stack bytes above it, as they were), the x87 slot it loaded, the
  control word and the flags as the original does; its frame is dead stack. Both left the `[xbe] inline` list (a
  listed function cannot have a host definition). ab_target "ftol".
- **The curve sample 0xF42D0 as a native** (`NF42D0`): the particles' colour and size curves (four calls a particle
  in 0x281C90, and elsewhere). i = floor((n - 1) t) through the floor's in-place path (its condition bits stay in the
  status word), frac as the original computes it (stored over t's slot), each of up to three components constant,
  16-bit (0xF4140's format: 3 exponent bits, bias 3, 12 mantissa bits; `F4140Bits`) or float, lerped with every x87
  operation rounded as the generated code does. Left as the original: eax the flags byte, ecx its component count (for
  none, the rounding routine's ecx: the floor's pushed ebp's top half over the control word), edx the last
  component's, out's floats; not its frame, the floor's, t's slot (dead stack) nor its own two x87 slots. The floor's
  other paths and an out or this in the dead stack run the original. Its own shadow check compares out (`CurveShadow`).
  Off the inline list too. ab_target "curve".
- **R and S** (R: the compare and the float-to-int natives, NRO dd692dba, 27,805,602 bytes, built to check it links;
  S: R plus the curve, 3f1640c6, 27,793,314 bytes, commit 1d36e23). **Ryujinx with the shadow check** (`p1_l1b-1`,
  `p2_l2b-1`, 120 s each): no error lines, every native 0 differences; in Docks B-1 0x1A820 4,164,584 calls, 0x1A880
  3,823,603, 0xF42D0 2,974,691 (and the earlier natives as before, e.g. 0xE3390 51.6 million).
  **Console** (`out/console/s1`, `mp_085`-`mp_090`, handheld, 1020 MHz, Docks B-1, 30 s halves; runs S1-S6 in
  `out/console/cg1/times.txt`): S 24.32, Q 25.15, S curve A/B (A 24.26, B 24.64), S ftol A/B (A 24.24, B 24.25), Q
  24.99, S 24.32 ms. **S 24.32 against Q 25.07: 0.75 ms, 3.0 % less**; the curve 0.38 ms of it (A/B); the float-to-int
  natives nothing measurable (most of their calls were in the curve, which now rounds its index itself; the rest cost
  about the same either way: kept, exact and neutral), so about 0.37 ms is the compare. No error lines. **S is 0.1.20:
  24.32 ms (41.1 fps), 23.9 % less than 0.1.10's 31.94.** The card keeps S with the shipping settings (aa65e618), the
  developer file `.off`.
- **The fused branches' quiet compares** (2026-11-27, 23:30; the recompiler, `codegen.cpp` `FusedCond` and
  `codegen_fp.cpp`'s fcomi / comiss): C's < > <= >= are signalling, so GCC emitted an `fcmpe` for each fused branch
  beside `x87_compare`'s quiet `fcmp` of the same two values. Now the quiet builtins (`__builtin_isgreater` and the
  rest; the same truth for every pair, NaNs included: only the host's exception flags, which nothing reads, differ):
  one `fcmp` serves both (checked in the ELF). The NRO 61 KB smaller again.
- **0xE3390 by the CPU's half conversion** (`NE3390h`): the format is IEEE 754 half precision, so `fcvt` gives the
  same float for every finite value; eax and edx as the integer path leaves them. Checked on the PC for all 63,488
  finite values (bits, eax, edx: 0 differ; against F16C's IEEE conversion); infinity and NaN keep the integer path
  (the hardware would quieten a signalling NaN). The pushed float's dead slot is not written; `H16Slow`'s shadow check
  skips it. ab_target "hcvt" (its B halves go through the out-of-line dispatch, so that A/B overstates the gain).
- **T** (both; commit a24362f; NRO 4b5d47a3, 27,731,874 bytes). Ryujinx shadow check (`p1_l1b-1`, `p2_l2b-1`): no
  error lines, every native 0 differences (0xE3390 44.7 million calls in Docks B-1). **Console** (`out/console/t1`,
  `mp_091`-`mp_095`, handheld, 1020 MHz, Docks B-1; runs T1-T5): T 24.00, S 24.28, T hcvt A/B (A 24.00, B 25.28: B
  out of line), S 24.32, T 24.10 ms. **T 24.05 against S 24.30: 0.25 ms, 1.0 % less.** No error lines. **T is
  0.1.21: 24.05 ms (41.6 fps), 24.7 % less than 0.1.10's 31.94.** The card keeps T with the shipping settings, the
  developer file `.off`.
- **The profile of 0.1.21** (`out/console/prof5`, `mp_096` / `prof_096.bin`, Docks B-1 at 1020 MHz, from 150 s;
  `report_all.txt`, `report_slot0.txt`, `inner_096.txt`). This time the profiler also sampled the render thread (slot
  1, 11.8 % of the samples): 88 % of its samples wait for work, so it has room; the game thread (slot 0) waits 2.3 %.
  Game thread, self time: 0x281380 4.1 %, the bounds native 3.6 %, 0x281C90 3.3 %, the float skinning loop 2.9 %,
  0x23BFC6 2.6 %, 0x1B3C70 2.1 %, 0x10CCE0 1.8 %, `x86_icall` 1.8 %, the render hand-off 1.8 %. Innermost (all
  threads): `x87_compare` 0.88 % (3.74 in 0.1.18), `NE3390h` 2.1 % (`NE3390i` 3.2).
- **The particle step 0x281380 as a native** (`NF281380` / `PartStep`, 2026-11-28): a leaf once its callees are
  natives (0xE3390, 0xE3300, 0x11860, 0x280DE0; 0x12420 the vector length and 0x115A0 the reciprocal square root it
  calls, both reproduced: `Len12420`, `Rsqrt115A0` with the byte table at 0x4ED138). Gravity, a drag mode (none, by
  the speed, by its square), sub-steps by recursion while the drag over t exceeds 1, the position moved by half of t v
  before and after the velocity takes the drag (a component the drag would carry across 0 becomes 0). Every x87
  operation and compare as the generated code does them; the globals 0x51F57C-0x51F597 and the particle's 16-bit
  position and velocity as it leaves them; eax, ecx, edx and the slot below the top from the last 16-bit add. 0x280DE0's
  work is shared with its own native (`Add16`). A drag mode over 2 (the original would read a stale stack slot) or a
  particle in the stack runs the original. Its own shadow check (`PupdShadow`: registers, status word, the caller's
  three live x87 slots, the particle's 24 bytes, the globals; the original's own recursion runs the original inside
  it). ab_target "pupd".
- **U** (T plus the particle step; NRO 2199edd3, 27,731,874 bytes: the same size as T, so the card's NRO hash was read
  back before every run). Ryujinx could not run (free commit memory 6.9 GB, under the 8 GB rule, with the user's
  Photoshop open: left alone), so the shadow check ran **on the console** (`test_shadow = true`, run U0, `mp_097`): no
  error lines, 0x281380 736,621 calls compared, 0 differ, every other native 0 (0xE3390 59.7 million). **Console**
  (`out/console/u1`, `mp_098`-`mp_102`, handheld, 1020 MHz, Docks B-1; runs U1-U5): U 23.53, T 24.01, U pupd A/B (A
  23.55, B 24.14), T 23.89, U 23.55 ms. **U 23.54 against T 23.95: 0.41 ms, 1.7 % less.** No error lines. **U is
  0.1.22: 23.54 ms (42.5 fps), 26.3 % less than 0.1.10's 31.94.** The card keeps U with the shipping settings, the
  developer file `.off`.
- **The ray against a sphere 0x220230 as a native** (`N220230`, 2026-11-28; 1.5 % of the game thread): cdecl with six
  arguments (out1, out2, p, r, c, d), returns 0-3. Q = p - c, N = d - c, M = p - d, K the unit N (globals 0x51B638-
  0x51B66B), the discriminant from K . Q, out1 = c + t K, out2 the unit (out1 - p). 0x118C0, 0x11860, 0x11891 and
  0x124E0's work inline (`Sub3`, `Scale3`, `Add3`, the normalisation). It reuses its argument slots for r^2, |N|^2
  then K . Q, the root and t: those lie above the returned esp, so the native writes them as the original does (unlike
  the dead stack); ecx is |Q|^2 as a float (the slot it pushed at entry), edx each exit's last callee's. Its own
  shadow check (`RayShadow`: registers, status word, three live x87 slots, the globals, the six argument slots, both
  outputs). ab_target "ray".
- **V** (U plus the ray; commit 94803ea; NRO cdecc41a, 27,740,066 bytes). Ryujinx shadow check (`p1_l1b-1`,
  `p2_l2b-1`; free commit 8.8 GB again): no error lines, 0x220230 2,892,601 and 1,384,368 calls, 0 differ, every other
  native 0. **Console** (`out/console/v1`, `mp_103`-`mp_107`, handheld, 1020 MHz, Docks B-1; runs V1-V5): V 23.36, U
  23.56, V ray A/B (A 23.31, B 23.42), U 23.47 (spread 0.53), V 22.96 ms. The session ran faster towards its end, so
  the control runs (V 23.16 against U 23.51: 0.35 ms) overstate it; the in-run A/B gives 0.12 ms (0.5 %). No error
  lines. **V is 0.1.23: about 23.2 ms (43 fps), 27 % less than 0.1.10's 31.94.** The card keeps V with the shipping
  settings, the developer file `.off`.
- **Tried and dropped: W, the bounds and skinning natives' condition bits without branches** (commit 4257878,
  reverted). `CmpD` in `native_bounds.cpp` (19 % of that native's samples in `prof_096`) and the skinning loop's
  length test in x87_compare's branch-free form; Ryujinx shadow check 0 differences (bounds 1.59 million calls,
  skinning 46,043). **Console** (`out/console/w1`, `mp_108`-`mp_111`, W V V W, the card's NRO hash checked each run):
  W 23.03 and 22.99, V 22.90 and 22.89 ms: **W 0.11 ms slower.** There the bits feed a branch at once, which GCC folds
  into the compare in the nested form; in `x87_compare` they are stored, which is where the branch-free form wins. Not
  shipped; the card keeps 0.1.23 (V).
- **Next candidates** (from `prof_096`, the game thread): 0x281C90 (3.3 %, the particle draw set-up: its calls of
  0x2D8330 and a virtual call need a native that calls back into the game), the bounds and skinning natives (3.6 % and
  2.9 %: already native, their loops could be made tighter), 0x23BFC6 (2.6 %, the per-object loop), 0x1B3C70 (2.1 %),
  0x10CCE0 (1.8 %), `x86_icall` (1.8 %), the render hand-off (1.8 %).
- **The candidates read again** (2026-11-28, 04:40; `prof_guest.py` in the session's scratchpad maps a function's
  samples to the guest instruction each comes from, `prof_callers.py` and `prof_incl.py` give call chains and inclusive
  shares, all from `prof_096` and T's ELF): **0x1B3C70** spreads over a 0x1300-byte function (the hottest 1 KB loop
  45 % of it, about 1 % of the frame), **0x10CCE0** is half five inlined calls of 0x1F6210 a pass (MSVC's
  `std::map<int, T>::find`, a tree walk: pointer chasing a native would not shorten), **`x86_icall`** is two thirds the
  cache test itself (an in-place test was tried in K and cost more than it gained). Not taken. Two host-side items were:
  - **The render hand-off** (`SendState`, 1.76 %): 70 % of it the scan that compares the state with what was sent, in
    64-byte pieces, on every draw (about 3.2 KB besides the constants). **And the constants were compared too**:
    `CreateDevice` set `vsc_gen_tracked` and then made the state anew (`g_state = gpu::State{}`), which cleared it, so
    since the first commit (copied from MP2-nx's order) every draw compared the 3 KB of vertex constants (48 pieces) on
    the title's thread, and the renderer compared them again on the render thread (`dk_backend.cpp`'s check of the
    same flag). Now set after the reset. **And the rest by marks**: `State::dirty` (gpu/state.h) holds the groups
    written since the last send (the simple states, render and stage states, buffers and the vertex shader handle,
    the pixel constants with the viewport and `vsc_gen`, the scissors, the view, texture and world transforms, the
    lights with the material and offsets); each write in `d3d8.cpp` marks its group (`Dirty`; `SyncDeferred`, which
    reads the deferred states from guest memory before every draw, marks them only when one differs), and `SendState`
    compares only the marked ranges, then clears the marks. A state other than the one sent last, or a layer that does
    not set `dirty_tracked`, compares everything as before. **The check**: with `test_shadow`, every send also compares
    the whole state after the marked pass and logs any range still unlike what was sent ("changed without its mark"),
    sending it. ab_target "state": the B halves compare everything, the constants included.
  - **The game's file queries** (0.7 % of the game thread inclusive, in the card's file system's requests): during play
    the game asks for files' attributes (`NtQueryFullAttributesFile`) and opens sounds (`NtCreateFile`), and below D:
    each path step cost a stat in `MatchCase` (several requests each: open, entry type, time stamp, close), then exists,
    is_directory and two stats again. D: is the game's own folder and never changes while it runs, so its path
    resolutions and attributes are now kept (`files.cpp`: `Info`, the resolution in `Resolve`); a create, delete or
    rename below D: forgets them all, "." and ".." are never kept, other drives ask every time as before (Z:, the
    cache partition the game copies sounds to, is written). ab_target "files": the B halves ask every time.
  - **X and Y** (X: the render hand-off alone, NRO 124aaba9, 27,735,970 bytes; Y: X plus the file queries, 871da082,
    27,744,162 bytes). X's first Ryujinx check (`p1_l1b-1`, `p2_l2b-1`, 120 s each) found no error lines and every
    native 0 differences, but its state check had not run: the backend is made before the game's options are read, so
    `test_shadow` was read too early; both switches are now read at every `Present`. **Y in Ryujinx** (the same two
    levels): no error lines, every native 0 differences, and **700,000 sends checked, 0 changed without their mark**
    ("render thread: N sends checked, 0 without their mark", every 100,000).
- **The particle draw set-up 0x281C90 as a native** (`NF281C90`, 2026-11-28; `PsetPartA`, `PsetPartB`): the globals
  0x51F598-0x51F5D3 from four curves (`NF42D0`, called as the original calls it), the 16-bit values (`H16f`), the
  float-to-int routines (`FtolI`), the template's frame tables (an `idiv` by the frame count) and the renderable's
  texture rectangle; then the game's own 0x2D8330 (the vertex appended) called as the original calls it; then the
  position moved by the renderable's matrix (`N117E0`), the squared size, the renderable's virtual +0x24 (0xCC140,
  reading the kept radius, in place; anything else through the vtable) and 0x21EBA0 (`N21EBA0`). Its frame is kept
  in guest memory where the original reads it back: the curves write their outputs over each other there (the
  second's over t, which the last two curves then read). **The shadow check cannot run both whole** (the vertex would
  be appended twice), so `PsetShadow` runs part A natively and keeps its result, puts the state back, runs the
  original, and compares at the original's call of 0x2D8330 (a host definition of 0x2D8330 that does nothing else
  for any other caller); after that call returns it keeps the state, and when the original has returned it runs part
  B natively from there (only when the virtual is 0xCC140 on a kept radius: no side effect) and compares the ends.
  ab_target "pset".
  - **Z's first Ryujinx check** (NRO d240bab3): no error lines; part A equal at the call of 0x2D8330 in every call
    (1,856 in `p1_l1b-1`, 572,075 in `p2_l2b-1`); part B "differed" in a caller's x87 slot in all but 79: the check's
    own mistake. It compared five of the caller's slots at the end, but the original calls 0x117E0 in part B, whose
    generated code uses six slots of its own below the top, and in a ring of eight those are the caller's st2-st4: so
    a caller of 0x281C90 has at most two live slots (0x117E0's own shadow check compares two for the same reason).
    Part B now compares two.
  - **Z2** (the check fixed, the rectangle's lambda inlined; commits 6866c64 and 2df2e82; NRO 7986e578, 27,760,546
    bytes, the same size as Z: the card's NRO hash read back before every run). **Ryujinx** (`p1_l1b-1`, `p2_l2b-1`):
    no error lines; 0x281C90 1,821 and 558,964 calls compared, every one with part B, 0 differ; every other native 0;
    the state marks 0 misses.
- **The z1 series** (2026-11-28, 06:05-07:20; `out/console/z1`, `mp_112`-`mp_119`, handheld, 1020 MHz, Docks B-1, 30 s
  halves; the card's NRO hash checked before each run): Z1 Y 22.65; Z2 V 22.82; Z3 Z2 22.52; Z4 Z2 pset A/B (A 22.61,
  B 22.84: **0.23 ms**); Z5 Z2 state A/B (A 22.57, B 22.88: **0.31 ms**); Z6 Z2 files A/B (A 22.55, B 22.54:
  nothing); Z7 Z2 22.53; Z8 V 22.88 ms. **Z2 22.53 against V 22.85 in mirrored order (V Z2 ... Z2 V): 0.33 ms, 1.4 %
  less.** The two A/Bs add up to more than the controls show (a B half's way through the out-of-line dispatch costs
  something of its own): the controls are the measure. The file cache is kept although neutral in a held level (exact,
  and the queries come in bursts when sounds load). No error lines in any run. The console ran faster this session
  than in the v1 series (V 22.85 here against 23.2 there): numbers across sessions are not compared.
  **Z2 is 0.1.24: 22.5 ms (44.4 fps) in this session, 1.4 % less than 0.1.23 measured beside it.** Package 0.1.24
  (`out/package`, NRO from 2df2e82; 0.1.23 in `out/old/package-0.1.23`); the card holds it with the shipping settings
  (aa65e618), the developer file `.off`, all read back.
- **The profile of 0.1.24** (`out/console/prof6`, `mp_120` / `prof_120.bin`, Docks B-1 at 1020 MHz, from 150 s; Z2's
  ELF): game thread self time: the bounds native 4.04 %, the float skinning loop 3.17 %, 0x23BFC6 2.71 %, the render
  thread's wait 2.31 %, 0x1B3C70 2.18 %, `PsetPartA` 1.94 % (0x281C90 was 3.32 %), `x86_icall` 1.87 %, 0x10CCE0
  1.87 %, `PartStep` 1.63 %, 0x235A60 1.50 %, 0xCCE40 1.44 %, 0x2E9960 1.39 %, `N220230` 1.34 %; `SendState` 0.70 %
  (1.76 % in prof_096).

## The bounds function whole, the skinning loop two vertices a pass, the 16-bit floats, 0xCCE40 (2026-11-28, from 10:45; the user: "Please go ahead")

From `prof_120` (0.1.24, Docks B-1). Every change is exact and has its own ab_target; commit 4d1f67f for the first three.

- **Where the bounds native's time went**: `prof_pcs.py` over `Native2FC3C0` put a fifth of its samples in its two
  loops and the rest on single instructions around them (each push and call of the seven calls it still made, about
  2.5 % apiece). The function runs some 1,600 times a second in Ryujinx's `p2_l2b-1`, on few vertices each, so what
  a call costs besides its loops is most of it. **`Full2FC3C0`** (native_bounds.cpp) is the whole function: 0x116F0
  twice (the corners at +-FLT_MAX), the first loop with selects, 0x11891 and 0x11860 (the centre), 0xE3300 three
  times, the second loop, the square root, 0xE3300 on the radius, 0xE3390 on its 16 bits and the fcomp that decides
  the nudge, all in place, each operation rounded as the precision control says in the original's order. It leaves
  the registers (0xE3390's and fnstsw's eax, ecx and edx, or the nudge's), the condition bits of the last fcomp, the
  temporaries and the output's eight bytes; not the frame, the callees' pushes or the argument's slot (all below the
  esp it returns with) nor the x87 slots its callees used below the top. Its shadow check compares everything but the
  frame and the argument's slot. ab_target "bounds" runs `Native2FC3C0` in B halves.
- **The skinning loop** (`LoopT<float>`): a quarter of its samples sat on the zero test of the squared length, which
  waits for the whole chain before it; a vertex is some 170 instructions, more than the core looks ahead.
  **`LoopN<T, INFL>`** (native_skin.cpp) writes every statement for two vertices side by side, with the influence loop
  unrolled for 1-4 influences, the weights' arrays read once and the zero test a select; each vertex's operations are
  `LoopT`'s. Other counts keep `LoopT`. The skinning shadow check covers it (it calls `Loop`). ab_target "skin2" runs
  `LoopT` in B halves.
- **`H16f` by the CPU's conversion**: the 16-bit floats that `PsetPartA`, `PartStep` and `N280DE0` read went through
  the integer path (`Half16ToFloatBits`, a loop for denormals, then `FloatBitsToDouble`): 14 % of `PsetPartA`'s
  samples and 12 % of `PartStep`'s. Now the CPU's half-precision conversion for every exponent but 31, as `NE3390h`
  already does (the same float for every finite value). ab_target "hcvt" runs the integer path in B halves, with
  `NE3390i`. (`PartStep`'s other 15 %, the float-to-16-bit rounding, stays: the game rounds half up in magnitude and
  has its own overflow and denormal handling, which the CPU's conversion does not reproduce.)
- **Ryujinx** (`p1_l1b-1` and `p2_l2b-1`, 120 s each, every shadow check on): **AA** (bounds and skinning; NRO
  9cc663e9, 27,801,506 bytes; `mp_145`, `mp_146`): no error lines; bounds 1,147,496 and 487,534 calls compared,
  skinning 27,388 and 14,864, every other native 0 differences, the state marks 200,000 sends checked with 0 misses.
  **AB** (AA plus `H16f`; NRO 0e168504, the same size as AA, so the card's NRO hash decides; `mp_147`, `mp_148`): no
  error lines, every native 0 differences (the particle set-up 557,415 calls with part B, the particle step 557,416,
  the 16-bit vector add 1,117,248; bounds 1,171,619 and 397,183; skinning 28,404 and 14,743).
- **0xCCE40 as a native** (`NCCE40`, a renderable's world and inverse matrices, 1.44 % of the game thread): unless
  bit 5 of +0xEC says they are current, the parent's first (the game's own call of this routine), the world from the
  local matrix times the parent's world (`Mul33`, `Vec33`, `Add3`: N11680's, N11770's and N11891's work), the scale
  at +0xC8 (0xCC920: the largest squared row length times 0xCC5D0's table inverse square root of it), the inverse
  (the world copied, its 3x3 inverted as 0x33410 does it: the adjugate over the determinant, the reciprocal kept in
  the register for the first element and read back as a float for the others; its translation taken through it and
  negated through the x87), then bit 5 set. The original runs while 0x127F0's identity matrix is not made (its first
  call makes it) or when the matrices lie in the stack the original uses. Its shadow check runs the native, then the
  original; the parent is made current by the native's pass (its own check, nested), and the original's pass finds it
  so. ab_target "world". **The first Ryujinx check** (NRO 984a524e): about 40 % of calls "differed" in a caller's x87
  slot, the registers and status word equal in every one logged: the check's own mistake again. It compared three of
  the caller's slots, but the original calls 0x11770 (and 0x11680 with a parent), whose generated code uses six slots
  below the top, the caller's st2-st7 in a ring of eight (their own checks compare two). Now two. **AC** (that fix;
  NRO 939761bd, 27,809,698 bytes; `mp_151`, `mp_152`): no error lines; 0xCCE40 1,117,197 and 1,112,846 calls
  compared, 0 differ, the matrices compared in every one; every other native 0.
- **The console: not run.** The a1 series (`out/console/a1`: none, bounds, skin2, hcvt and world tomls; the plan Z2,
  AB, AB bounds, AB skin2, AB hcvt, AB, Z2) got as far as A1's preparation: the card took 0.1.24's NRO (7986e578, as
  it was) and the A/B settings, and the Home menu's selected tile was **Arkanoid - Eternal Battle** (another title
  had been played since), so the selection was moved one tile right and read again ("Max Payne"). The launch itself
  was then refused by this session's permission check: a console run needs the user's word, and the note that runs
  go ahead while the user is away (written by this session) does not count as that. Nothing was launched. The card
  was put back at once: the shipping settings (aa65e618, read back), the developer file `.off`; the NRO is 0.1.24.
  The user gave their word later ("Yes, run it"); the series ran with AC, which holds every change: Z2, AC, AC
  bounds, AC skin2, AC hcvt, AC world, AC, Z2 (each A/B turns one change off in its B halves). Results below.
- **The a1 series** (2026-11-28, 13:19-14:36 PC time; the user: "Yes, run it"; `out/console/a1`, `mp_121`-`mp_128`,
  handheld, 1020 MHz, Docks B-1, 30 s halves; the card's NRO hash read before each run; the Max Payne 2 session told
  before and after). The Home menu's selection was on Arkanoid (the Max Payne 2 session launches from it): moved one
  tile right and read again before A1; after that each launch left Max Payne selected. No error lines in any run.

  | Run | NRO | Settings | ms a frame |
  |---|---|---|---|
  | A1 | Z2 (0.1.24, 7986e578) | none | 22.43 |
  | A2 | AC (939761bd) | none | 21.27 |
  | A3 | AC | bounds | A 21.45, B 22.18 (`Native2FC3C0`): **0.73** |
  | A4 | AC | skin2 | A 21.44, B 21.37 (`LoopT`): **-0.08**, the two lanes slower |
  | A5 | AC | hcvt | A 21.27, B 22.04: 0.77, but the B halves also run 0xE3390 through the slower dispatch (`NE3390i`, the fast path off), so not all of it is `H16f` |
  | A6 | AC | world | A 21.41, B 21.66 (the original 0xCCE40): **0.26** |
  | A7 | AC | none | 21.38 |
  | A8 | Z2 | none | 22.56 |

  **AC 21.33 against 0.1.24's 22.50 in mirrored order (Z2 AC ... AC Z2): 1.17 ms, 5.2 % less.** The A/Bs add up to
  more (1.68) than the controls show, as before: a B half's way through the out-of-line dispatch costs something of
  its own. The two-lane skinning loop lost (as the branch-free condition bits did in W): `LoopN` is now off,
  `LoopT` runs, and ab_target "skin2" turns `LoopN` on in B halves. The card was put back at once: NRO 7986e578,
  toml aa65e618, the developer file `.off`, all read back.
- **What the numbers say about the user's two questions** (estimates, not measured): **30 locked in handheld at
  stock**: Docks B-1, the heaviest level measured, now takes 21.3 ms of the game thread's work at 1020 MHz against the
  33.3 ms a frame at 30, so the 1785 MHz raise for Docks B-1 and B-2 (`cpu_clock_levels`, chosen when they took 33-35
  ms) looks no longer needed; the render thread and the GPU are not measured at 30. **60 in handheld at 1785 MHz**:
  the measured scaling from 1020 to 1785 (x1.64) gives Docks B-1 about 13 ms against 16.7; not measured, and
  handheld keeps the stock memory (1331 MHz) and GPU clocks, and 1785 held for a session costs battery and heat.
- **Leads read on the way, not taken**: the game thread's 2.31 % in `svcWait` is `BlockOnResource` waiting for the
  render thread to pass the last draw that read a buffer the game is about to write; the hand-off already goes in
  batches of 64 commands, so the wait is fine-grained and means the render thread really is behind there.
  0x1B3C70 spreads over its whole 0x1300 bytes (no 64-byte block over 8 %). The per-object loop at 0x23BF30 (2.1 %)
  is ten calls an object pair (the matrix natives inlined, 0x23A080 a vector's insert of a 0x38-byte record): a
  candidate for a native that keeps its temporaries in registers.
- **Series a2, prepared, not run** (the user: "Yes, add them", to two console runs at stock clocks with the 30 cap):
  H1 Docks B-1 and H2 Docks B-2 with the shipping candidate (AD, 0d2debe2) and the shipped settings with
  `cpu_clock_levels` empty (`out/console/a2/stock30.toml`, 5d4654e5), counting the frames over 40 ms (a missed 33.3 ms
  slot shows 50 ms) and the game's ms a frame. The card was prepared and read back (NRO and toml hashes right, the
  Max Payne tile read on the Home screenshot, no title running, the Max Payne 2 session told), but the launch was
  refused by the session's permission check; not retried. The card went back at once: 0.1.24 (7986e578), the
  shipped toml (aa65e618), the developer file `.off`. B-2 is reached one DDOWN past B-1, with the selection bracket's
  red pixels counted on the list's screenshot before the level's A (B-1 selected: 406 in its row, 0 in B-2's).

## The clock keeper as a floor (2026-11-28, afternoon; the user: "Yes, make it a floor")

The keeper (`host-switch/clocks.cpp`, once a second while the game has focus) set a clock back to the asked rate
whenever it differed, higher included: an overclock tool's rate (Horizon-OC's 1963 MHz, say) went down to the port's
1785 within the second. Max Payne 2's session found the same in a player's logs and made its keeper a floor (MPayne2-nx
4783ece); the user's answer here was the same.

What changed (the design follows 4783ece; the per-level clock is this port's own and needed two additions):
- **A floor** (`min_hz`): the keeper and the 10 s census leave a clock at or above it as it is, and raise one that
  fell under it (dock, undock, sleep).
- **Left to whatever holds it after three pulls a minute** (`Raise`): a fourth raise inside a minute stops the keeping
  until the next request (a listed level's load, a dock or undock), logged once (`clock: CPU pulled under 1785 MHz 4
  times in a minute (now 1020 MHz): left to whatever holds it`). Why for this port too: on the developer console
  Horizon-OC set our 1785 back to 1020 every second and won anyway (runs r1 and r4 of 2026-11-26: the census measured
  1016-1022 MHz to the end of each run while the keeper re-asked every second), so the fight bought nothing measurable
  and switched the CPU's clock every second for the whole level. Without a clock manager the system resets clocks
  only on dock, undock and sleep, well under three a minute, so the 1785 request holds as before (F6, 2026-11-26:
  one reset 0.4 s after the raise, then 1781-1788 MHz to the end).
- **`Want` at or above the rate**: a clock already at or above the request is left (`clock: CPU stays at N MHz (asked
  at least M)`) and its floor kept, except when the clock is at this run's own higher rate (a listed level's 1785
  going back to a lower `cpu_clock`): that one comes down as before.
- **`PutBack`** (a listed level's end with no `cpu_clock`, `test_gpu_clocks 0`): the rate before is put back only while
  the clock is still at the rate this run set; a manager's own rate since is left.
- `test_gpu_clocks` keeps its exact rate (`exact`), as in Max Payne 2.
- Unchanged: the exit's put-back of the rates before the run, the caps (1785 / 921.6 / 1600), the log lines of a set.

What it means for the shipped settings: nothing on a console without a clock manager (the requests are 1785 for
docked and the two listed levels; the system's resets are raised as before). With Horizon-OC, a profile at 1785 or
higher for the title is kept as it is; without one Horizon-OC's stock rate is left after three raises instead of being
fought every second (the docked 60 then needs the profile, as TESTING.md said already). Not yet run on the console.

- **Ryujinx check of build AE** (86d30cf3, the floor and the a1 natives with the two-lane skinning loop off): `p1_l1b-1` and `p2_l2b-1`, 120 s each, 0 error lines, every native 0 differences (0xCCE40 1,144,879 and 1,134,097 calls, 0x2FC3C0 1,187,680 and 493,955). The package 0.1.25 is this NRO.

### Series a2: 30 locked in handheld at stock clocks (2026-11-28, 18:35-19:00; the user: "Yes, run them")

Package 0.1.25's NRO (86d30cf3), the shipped settings with `cpu_clock_levels` empty (`out/console/a2/stock30.toml`,
5d4654e5: handheld 30 cap and vsync, no clock asked anywhere), handheld, each level held 270 s from its start with no
input. The measure: the time each 300-frame window took in 60 Hz refreshes, from the log's `d3d: Swap` lines (600 when
every frame made its two-refresh slot; a frame that misses its slot adds a refresh), the load's window and the one
after it dropped, and the last (the HOME press). `a2_count.py` read r1 of 2026-11-26 (Docks B-1, the CPU pulled
between 1785 and 1020) as 3 refreshes missed in 130 s (its one 163 ms frame).

| Run | Level | Log | CPU measured | Windows | Missed refreshes | Longest frame |
| --- | --- | --- | --- | --- | --- | --- |
| H1 | Docks B-1 (`p2_l2b-1`) | mp_129 | 1017-1020 MHz | 24 (7,200 frames, 240 s) | 0 (every window 600) | 34 ms |
| H2b | Docks B-2 (`p2_l2b-2`) | mp_131 | 1017-1021 MHz | 23 (6,900 frames, 230 s) | 0 (every window 600) | 44 ms (2 frames over 40 by the game thread's timing; no refresh missed) |

Both: 30.0 fps in every window and every 30 s half, 0 error lines, no `clock:` line after boot (nothing asked), the
end screenshot in play with the HUD. H2's first launch (mp_130) stopped before the level's A: the list's check
wanted Docks B-1's band under 100 red pixels, and Docks B-2's bracket reaches 4 px into it (126 against B-2's 415,
B-2 selected on the screenshot); the game was closed from its dialog and H2b run with the check B-2 over 300 and over
twice B-1 (B-1 selected: 406 / 0).

**30 holds at stock in the two heaviest levels measured**, so the 1785 MHz raise for them (`cpu_clock_levels`, chosen
on 2026-11-26 when they took 33-35 ms a frame) is no longer needed in handheld: the a1 series has Docks B-1 at 21.3 ms
of the game's thread at 1020 MHz, 12 ms inside the 33.3 ms slot. Whether to drop it from the shipped settings is the
user's (the shipped settings are the user's profile); the other levels measured are lighter (Rooftops-3 26.8 ms and
Tenements A-1 20.3 ms on 2026-11-26, before a day of natives). The floor's keeper did not run here (no clock asked):
it is still to be seen on the console with a request (docked, or a listed level).

The card back after the series: 0.1.24 (7986e578), the shipped toml (aa65e618), the developer file `.off`, no title.

**The Docks' raise dropped from the shipped settings** (the user: "Yes, drop it", after series a2):
`package/MPayne-nx.toml` and `MPayne-nx_play.toml` now have `cpu_clock_levels = ''` (was `'p2_l2b-1, p2_l2b-2'`), so
handheld asks no clock anywhere; `cpu_clock_level_mhz` stays 1785, so a level name added to the list is enough to raise
one again. The shipped toml's values are now a2's `stock30.toml` without its two A/B lines (the toml 5b0b86d9; the card
keeps aa65e618 until 0.1.25 goes on it). Docked is unchanged: 60 with `cpu_clock_docked = 1785`, now a floor. The NRO is
unchanged (the code's default list was already empty).

**0.1.25 on the console** (the user: "Yes, put it on", 19:15): the package's NRO (86d30cf3) and shipped toml (5b0b86d9) copied to `sdmc:/switch/MPayne-nx` and read back by hash; the developer file stays `.off`; not launched. The card's restore point for later series is now this pair.

### The thin light bar at the right edge (2026-11-28, 19:35; the user asked whether it can be removed)

A bar 2 guest pixels wide (x 638-639 of the 640x480 picture; 3 at the 960x720 render, 4 on the stretched 1280x720
screen), light grey (about 210 and 158 in the guest capture), from the top to about 10 pixels above the bottom, the
same in menus and in play. **It is the game's developer mode**, not the port: the emulator's captures have it in every
run with `T:\EnableDeveloperMode.txt` (emu10 on 2026-11-25 logs `open T:\EnableDeveloperMode.txt` and shows it from
the main menu's first frame with `[developer]`) and in none without it (emu9 logs `missing T:\EnableDeveloperMode.txt`,
and rename_lto's main menu without `[developer]` has a clean edge, 20-29 there). The console showed it in every series
because the series switch the developer file on to reach Preview Levels; the shipped card has it `.off`. The PC run
of the evening (a level reached through Resume Game, no developer file) had none either. Nothing changed; the picture
stays as the game draws it.

## The render thread's waits, the skinning loop in vector lanes, indirect calls to their usual target (2026-11-28, evening; the user: "Yes, keep going", then "just go ahead and execute them without my permissions")

**The profile of 0.1.25** (`out/console/a3`, run K1b, `prof_133.bin`, Docks B-1 at 1020 MHz, AE's ELF; game thread):
the skinning loop 3.64 %, 0x23BFC6 2.86 %, the wait for the render thread 2.47 %, 0x1B3C70 2.24 %, 0x10CCE0 2.02 %,
`x86_icall` 1.92 %, `PsetPartA` 1.76 %, 0x235A60 1.62 %, `N220230` 1.46 %, 0x2E9960 1.44 %, 0x1130B0 1.37 %,
`PartStep` 1.36 %, ... the bounds function whole now 1.21 % (4.04 % in prof_120). Inclusive: 0x1B3C70 6.7 %,
0x10CCE0 6.3 % (MSVC's map finds), 0x23BFC6 6.3 %. By kind over the 30 hottest recompiled functions: loads 38 %,
stores 31.5 %, float loads and stores 17.8 %, float arithmetic and conversions 3.2 %: the game's code waits on memory
far more than on the x87's emulation. Its code is not the problem either: 90 % of the samples lie in 295 pages
(1.15 MB), well inside the second-level TLB.

- **The render thread's waits.** The title's thread waited 0.54 ms a frame for resources (8 waits a frame). A
  diagnostic (XBE_PERF, render_thread.cpp: the waits by resource) on the PC: three dynamic vertex buffers, 5 waits a
  frame, **every one for a draw in the batch not yet sent**: the title draws from a buffer, fills it again, locks it,
  and the lock sent the batch and waited for the render thread to run it. Now a vertex buffer such a lock waited on is
  *hot*, and a draw that reads a hot buffer sends its batch at once (`esub`), so the render thread runs it while the
  title fills the next vertices: the same commands in the same order, sent sooner. And the title's thread polls for
  up to 100 us before it sleeps on the condition variable (`wspin`): it does nothing else while it waits either way.
- **The skinning loop in vector lanes** (`LoopV`, native_skin.cpp, AArch64): each vector's three components in the
  lanes of one register, lane j's operations LoopT's component j's (the matrix is four rows of three floats; each
  multiply and add on its own, no fused multiply-add; IEEE products and sums do not depend on the operands' order; the
  vector unit rounds, flushes and propagates NaNs as the scalar one under the same FPCR). `skinv`.
- **Console series a4** (`out/console/a4`, `mp_134`-`mp_140`; handheld, 1020 MHz, Docks B-1, the cap off, 30 s
  halves; AE = 0.1.25 86d30cf3, AF = AE plus the three, 03feb4e5):

| Run | NRO | Setting | ms a frame |
| --- | --- | --- | --- |
| B1 | AE | control | 21.230 |
| B2 | AF | control | 21.045 (resource waits 0.35 ms a frame, 0.55 in B1; recording 0.63, 0.51 in B1) |
| B3 | AF | `esub` A/B | A 21.073, B 21.180: **0.107 ms** |
| B4 | AF | `wspin` A/B | A 20.963, B 20.997: **0.034 ms** (every A half under every B half) |
| B5 | AF | `skinv` A/B | A 21.073, B 21.153: **0.080 ms** |
| B6 | AF | control | 21.150 |
| B7 | AE | control | 21.298 |

  **AF 21.098 against AE 21.264 in mirrored order: 0.17 ms, 0.8 % less.** No error lines in any run. The vector loop
  gained less than its 0.77 ms share suggested: the loop waits on its loads and its chain more than it issues.

### "Unable to load saved game" on the console: the save file was never cut (2026-11-28, 21:00-21:50)

Found while checking the user's report of the line at the right edge (the developer mode's, above): with the developer
file off, Resume Game on the shipped 0.1.25 said **"Unable to load saved game. Press A to continue."**, and with the
developer file on as well. The save (`U:\8DD53EC93D8B`, the autosave slot, written by the series' Preview Levels runs)
failed on the PC too, while the PC loaded the saves the PC wrote.

- **The signature.** A Max Payne save ends with HMAC-SHA1 over the rest of the file: the PC's verify under a 16-byte
  zero key (the kernel's `XboxSignatureKey`, which this kernel never sets: zero on both, logged at 0x80001130 by a
  diagnostic in `XcSHAInit`). No span of the console's save matched its last 20 bytes.
- **The cause** (diagnostic CRC-32s of what `XcSHAUpdate` hashed and what `Transfer` wrote to `SaveData`): the game
  hashed 287,115 bytes and wrote 287,135 (the data and its signature) at offset 0, both faithfully (the file's first
  287,115 bytes had the hashed CRC), **but the file was 374,765 bytes**: the tail of an earlier, longer save. The game
  writes the new save over the old file and sets its end with `NtSetInformationFile` (end of file); on the Switch that
  was `truncate()` by path while the game held the file open for writing, which the card's file system refuses (a
  file open for writing is locked against any other open), and the error was dropped. Every console save in the slot
  had stayed at its first and longest size (0.1.8's and 0.1.25's alike: 374,765 bytes) and failed its signature as
  soon as a shorter one was written over it. The PC resizes through the file system and was never affected.
- **The fix** (files.cpp): `ftruncate()` on the open handle's descriptor, and a logged error should it ever fail.
- **Console checks of the fix**: the fixed build's autosave (SFX) came out at the length written, 287,135 bytes, and
  verifies under the zero key; Resume Game with the developer file off loaded it (V2: the Docks in play). The same for
  the 0.1.26 candidate (SAJ: 287,136 bytes, verified; V3: Resume Game loads). Saves that an earlier build wrote over a
  longer one stay unloadable (their tails are gone): a new save is needed.

### Series a5 and a6, and package 0.1.26 (2026-11-28, 21:10 to 2026-11-29, 00:15)

- **a5** (`out/console/a5`; AF = 03feb4e5; AG = AF plus the [icall] table, 63f67263; AH = AG plus the prefetch hook,
  6b9fb25b): C1 AF 21.068; C2 AH 21.107; C3 AG `ipred` A/B: A 20.967, B 21.703; C4 AH `pfobj` A/B: A 21.207, B 21.253
  (**0.046 ms**). C3's B halves were 0.63 ms slower than AF although they run AF's dispatch: see a6.
- **a6** (the 0.1.26 candidate; the [icall] table off, `LoopV` off until a Ryujinx check): **AJ** (d15712ae) D1
  21.978 against 0.1.25's D2 21.413: **0.57 ms slower**. The cause: the PC-only indirect call counter added to
  `x86_icall` for the [icall] table tested a function-local static on every call; on the Switch that gave `x86_icall`
  a frame (eight registers saved), an acquire load (`ldar`) of the guard and a normal call in place of its tail call,
  some 2,400 times a frame (C3's B halves paid the same). Compiled on the PC only now (commit c1274b6): **AJ2**
  (95715a6c), `x86_icall` the same 0x204 bytes as AF's. D3 0.1.25 21.245, D4 AJ2 21.295, D5 AJ2 21.320, D6 0.1.25
  21.510: **AJ2 21.31 against 0.1.25's 21.39 (D2, D3, D6)**, the same within the session's spread; no error lines.
  The in-run gains (esub 0.107, wspin 0.034, pfobj 0.046 ms) do not show beyond the run-to-run spread of 0.1-0.25 ms.
- D1's first launch lost a down press in the developer menu (the cursor on Brightness passed the stage check, the A did
  nothing): `h_nav.sh` now reads the selected row (`dev_sel.py`, the brackets' red) and moves it to Preview Levels.
- **Package 0.1.26** = AJ2: the save fix, the render hand-off's early sends and poll, the prefetch hook; `LoopV` and
  the [icall] table off. The Ryujinx shadow check of these builds waits for 8 GB of free commit memory (7.0-7.7 GB all
  evening, held by the user's applications); 0.1.26's natives are 0.1.25's (checked), and its new code reads guest
  memory (the hook) or changes host timing (the hand-off) only.
- **[icall] again** (2026-11-29, 00:20): with `x86_icall` back to its frameless fast path and the generated fallback
  without `__builtin_expect` (it had put `X86_ICALL` in a cold section), **AK** (96c87dc4; 0.1.26 plus the table
  included from `icall_docks_b1.toml`, 219 sites in the code) in-run A/B `ipred` (E1, `mp_162`): A 21.063, B 21.250:
  **0.187 ms** (0.9 %), every A half under every B half, B at the plain dispatch's level (0.1.26 21.30-21.32). Kept on
  for 0.1.27, with `LoopV`, once a Ryujinx shadow check has run on them. The card went back to 0.1.26.

### The file reads, [icall] from two levels, the vector skinning loop checked (2026-11-29, 00:30-01:10)

- **The streamed ambience's reads.** In the level the only reads from D: are `docks_loading_area.wav`, 9,216 bytes
  about three times a second (PC trace, `MP_FILE_TRACE`); on the console they cost the title's thread 0.6 % in
  `svcSendSyncRequest` (fsFileRead under stdio's refill). A read-only file now gets a 32 KB stream buffer
  (`ReadBuffer`, files.cpp; logged: 32768) and a read that goes on where the last ended skips the seek. During loading
  the game makes many small reads (1,087 of 64-1,023 bytes in a run, `x_headers.ras` and `x_data.ras`), which the
  larger buffer serves too. Console F1 (AL, 00f1841d: AK plus this): 21.100 ms; slow reads (over 8 ms) 14 against 26.
- **[icall] from two levels.** The Docks B-1 table covered 2.4 % of the Hotel firefight's (`p2_l1-2`) indirect calls;
  that level's own sites took another 32.5 %, and 9 sites had another usual target there. A site may now list two
  targets; `icall_levels.toml` holds 445 sites from both levels (87 with two), 547 sites in the generated code (a site
  in more than one function). AM (8c0eb62a).
- **Ryujinx shadow check of AM** with `ab_target = "skinv"` (A halves `LoopV`, B halves `LoopT`), `p1_l1b-1` and
  `p2_l2b-1`, 120 s each: 0 error lines, every native 0 differences (skinning 29,056 and 15,080 calls compared). Free
  commit memory had come back to 8.4 GB. **`LoopV` on by default** from here (AN, acc68505: the 0.1.27 candidate).
- Navigation: F2's first launch lost the A into Preview Levels; each A into a list is now followed by a check of the
  list's heading (`arrive` in h_nav.sh) and pressed once more if the screen before is still there.
- **a7** (2026-11-29, 01:10-02:30; AN against 0.1.26, mirrored order, none.toml, Docks B-1, stock clocks, developer
  mode on): F2 0.1.26 (AJ2) **21.281**, F3 AN **20.956**, F4 AN **20.948**, F5 0.1.26 **21.073** (each 6-7 halves,
  spread 0.02-0.13 ms). AN 20.952 against 21.177: **0.225 ms less** (1.1 %); both AN runs under both 0.1.26 runs. F1
  (AL, AN without `LoopV`) 21.100. The session's two 0.1.26 runs differ by 0.21 ms (F2's halves are the noisier ones);
  the mirrored order is what makes the comparison.
- **Package 0.1.27** = AN (acc68505, toml 5b0b86d9, commit 7383f18): the [icall] table from two levels, the file read
  buffers, `LoopV`. 0.1.26 moved to out/old/package-0.1.26.
- **[icall] from six levels.** PC runs with `XBE_ICALL_STATS=1` (developer file on, then back to .off) in one level of
  each other part: `p1_l1b-3` (mp_041), `p1_l4-3` (mp_042), `p3_l2-1` (mp_043), `p3_l5-3` (mp_044), each script
  walking and firing from 72 s. `tools/icall_merge.py` applies the rule above (the second and third 30 s
  windows; sites with 2,000 calls or more; targets with a quarter or more of a site's calls in a level, two at most,
  ordered by their calls over the levels where they qualified); from mp_031 and mp_040 alone it gives the current
  445 sites and 87 pairs (7 sites with their two targets in the other order or another second target). From all six:
  **516 sites, 109 with two targets**: four more levels add 71 sites, so the hot sites are largely the same through
  the game. Generated: 637 predicted sites in the code (547 before). NRO **AO** (3a21415a, 27,867,042 bytes, commit
  6f6e8a7).

## Where the game thread's time goes now; series a8 (2026-11-29, from 02:35)

- **The profile of 0.1.27** (P1, `out/console/a5/prof_169.bin`, Docks B-1 at 1020 MHz, the package's ELF; 253,493
  samples of the title's thread): the skinning loop 3.35 %, 0x23BFC6 2.79 %, 0x1B3C70 2.45 %, 0x10CCE0 2.05 %,
  `PsetPartA` 1.78 %, 0x235A60 1.60 %, 0x2E9960 1.52 %, ... **`x86_icall` is no longer in the first 45** (1.92 % in
  0.1.25): the predicted calls took it. The render thread's waits 1.6 % (`svcWaitProcessWideKeyAtomic` 1.08 %,
  `Wait` 0.55 %). Flat: no function over 3.4 %. The log's windows: 47.4 fps free, the game thread 21.1 ms, the GPU
  5.2 ms, the renderer 2.2 ms on its own thread: the game thread alone sets the rate.
- **Inside the hottest recompiled functions** (`prof_pcs.py`): 0x23BFC6's top instructions are loads of the game's
  objects that miss the cache (7.6 % and 7.5 % of the function on single loads, the list walk the prefetch hook reads
  ahead in): memory latency, which the code generator cannot remove.
- **The code generator's own bookkeeping** (`prof_x87.py`, `prof_ctx.py` in the session's scratchpad; the 40 hottest
  recompiled functions, 38 % of the thread): the guest registers' loads and stores in the context **21 %** of their
  samples (stores 13.3 %, loads right after a call 2.4 %, other loads 5.7 %); the x87 stack's slots, index math, top
  and precision checks together about 3 %. The stores sit in the call sequences (the registers written back before a
  call, the return address pushed): esp 4.3 %, eax 2.7 %, ecx 2.6 %, edx 1.1 %, the four the calling convention
  preserves (ebx, esi, edi, ebp) 2.7 % of stores and 4.4 % of loads. So a call between two game functions costs its
  register traffic; the lever is fewer calls (more functions in their callers, natives for the hot callees) or a
  convention that keeps the preserved four out of the context across calls (each callee shown to preserve them).
- **G1/G2: the memory clock** (AO, Docks B-1, stock CPU): docked play runs memory at 1600 MHz, handheld at 1331, and
  the profile is memory-bound, so G2 asked `mem_clock = 1600` in handheld. The clock keeper set it (1331 -> 1600) and
  something on this console (its clock manager) set it back to 1331 every second; after four in a minute the keeper
  left it (by design, 4.5 s in). So G2 ran G1's clocks: **G1 21.120, G2 20.856** ms: the same NRO and clocks in two
  consecutive runs differ by 0.26 ms. A memory-clock test needs the console docked. Single runs cannot resolve gains
  under about 0.3 ms; the in-run A/B can.
- **G3: Cold Steel A-1** (`p3_l2-1`, one of the levels the new [icall] sites came from; AO, `ab_target = "ipred"`):
  from 221 s every half, A and B, **60.00 fps, 16.67 ms**, the longest frame 17.0-17.2 ms: this level holds 60 at
  the console's own clock in handheld where Max stood. The cap hides the A/B (both halves at it). New scripts:
  `g_start.sh RUN PART LEVEL`, `g_nav.sh`, `g_level.sh` (any level; the levels screenshot read before the level's A,
  five more As for the opening pages).
- **A native for `__RTDynamicCast`** (0x2C7140; 0.91 % self, 1.72 % with its helpers in P1; 1,030 call sites):
  its result for a given (vftable, VfDelta, SrcType, TargetType) is inptr plus a constant, or NULL, whenever the class
  has no virtual inheritance and the locator's cdOffset is 0, since nothing else read on the way depends on the
  object. `N2C7140` keeps those results (1,024 entries, a sequence lock each) from the original's own result on the
  first call, and returns them as the original leaves the registers (ecx 0x2C715A from the SEH epilog, edx as its last
  helper left it, both kept with the entry). A NULL pointer, a class with a vtordisp or virtual bases and a failed
  reference cast (it throws) run the original. `ab_target = "cast"` runs the original in B halves. NRO **AP**
  (f79d2066, 28,153,762 bytes: 286 KB more, the check in place at the call sites). The PC shadow check did not reach
  a level (the scripted menu presses drift with the check's cost); Ryujinx refused to start twice (free commit memory
  7.8-7.9 GB, the rule's 8); so the shadow check ran on the console (S1, below).
- **S1** (AP, `test_shadow = true`, Docks B-1, the console): **2,288,775 casts compared, 0 differ**, every other native
  0 as well, 0 error lines; 384 results kept, no type refused. But 356,026 calls (15.5 %) still ran the original: NULL
  pointers (the original's own path then) and keys sharing a slot (384 keys in 1,024 direct-mapped slots).
- **C1** (AP, `ab_target = "cast"`, Docks B-1): A 20.69-20.71, B 20.92-20.93: **A 20.700, B 20.923 ms: 0.22 ms less
  with the native** (1.1 %), as the profile's 1.7 % suggested.
- **AQ** (e491ca0a, 28,338,082 bytes): NULL handled in place as the original's NULL path leaves the registers (its SEH
  prolog 0x2C89C8 and epilog touch neither edx nor, before the epilog's `pop ecx`, ecx: eax 0, ecx 0x2C715A), 4,096
  slots and two probes a key. To be checked (shadow) and measured.
- **The right-edge line again** (the user, 03:35: "thin white line is still visible on the right"): the card had
  `EnableDeveloperMode.txt` on (the series), so the line was there; the card went back to 0.1.27 with the file `.off`
  at 03:36 (C1's end): NRO acc68505 and toml 5b0b86d9 read back. `r_card.sh` (scratchpad) does that after a series.
- **The game's own scope profiler** ("Remedy Library"): 0xE7760 opens a scope (101 call sites), 0xE6C70 closes it
  (298 sites with both); each tests the byte at 0x46FF0C, 1 in the XBE's data, written by no instruction. A scope looks
  its node up (0xE76A0, 0xE68A0), reads the timer (0xE5E30 a field, 0xE5E70 the performance counter, 0xE64D0
  `rdtsc`) and keeps counts and times in its nodes; its name temporary is compiled out (0x2D97D0 `mov eax, ecx`,
  0x2EF920 `ret`). Its globals (0x4FD274 the current scope, 0x4FD27C the node count) are used only inside
  0xE5xxx-0xE7xxx; the timer object 0x4ED238 is the game's, but the profiler only reads it (0xE5E70 writes its scratch
  counter +0x587, which every query rewrites). In P1: 0xE7760 1.56 % inclusive, 0xE6C70 0.37 %, the timer helpers
  about 1 %: **2.5-3 % of the title's thread for bookkeeping nothing outside it reads**. Both ends test the global
  byte (not the scope's own), so it cannot be switched while a scope is open: no in-run A/B. **`game_profiler`** (a
  test aid, default true: the game as shipped) false clears the byte at the XBE's entry 0xBC0A5 (`[[hook]]`,
  `MpProfilerSwitch` in mp.cpp), before any scope. PC (mp_047, Docks B-1, developer mode): the switch logged at
  0.064 s, the level loaded, 0 errors, 60 fps; the developer mode's right-edge bar is still drawn (columns 638-639 at
  194 / 151 as before), so the bar is not the profiler's display. Whether the shipped default changes is for the
  console's numbers and a picture check: it would be the first change that is not a native's exact copy (the game's
  memory differs in the profiler's own records only).

## Series a9 (2026-11-29, 03:48-04:33): AR on the console

- **AR** (7943ecce, 28,338,082 bytes, commit 95e5461): AQ with the profiler switch (default on then).
- **S2** (AR, `test_shadow = true`, Docks B-1): **2,256,938 casts compared, 0 differ**, every other native 0, 0 error
  lines; the original ran **299** times in the run (one each cast type: 299 kept), against 356,026 in S1: NULL in
  place and two slots a key took the rest.
- **The profiler, ABBA on AR** (none.toml, and noprof.toml = none.toml + `game_profiler = false`; Docks B-1, stock):
  Q1 on **20.798**, Q2 off **20.380**, Q3 off **20.335**, Q4 on **20.797** ms (6 halves each, spread 0.01-0.03 ms, 0
  error lines; Q2/Q3 log the switch at 1.8 s). **Off: 0.44 ms less (2.1 %).** The pictures: Q2's frame 60 s into the
  level against Q1's (no input either run) differs as much as two runs with it on do (2.1 % of pixels over 15 against
  5.2 % for G1/Q1, all in the lower middle where Max's idle animation and the particles move), and shows the same scene
  and HUD.
- **Decision (mine, under "make sensible decisions, write them down"): the profiler is off by default from 0.1.28.**
  It changes no picture (so not a picture decision under the user's rules); its records are bookkeeping that only the
  profiler reads; it is 2 % of the frame. It is the first change that is not an exact copy of what the game computes,
  so it is said in TESTING.md, and `game_profiler = true` in the settings file runs the profiler as the XBE does.
  Code default changed (options.h); the shipped settings file is unchanged.
- The card went back to 0.1.27 (acc68505, 5b0b86d9, developer file .off) at 04:34, after Q4.
- **AS** (d31e374b, 28,338,082 bytes, commit 0cee5d8): AR with the profiler off by default.
- **Release ABBA** (none.toml, Docks B-1, stock; developer file on for the runs): R1 0.1.27 **20.948**, R2 AS
  **20.385**, R3 AS **20.447**, R4 0.1.27 **20.900** ms (6 halves each, spread 0.01-0.04 ms, 0 error lines; R2 logs the
  profiler off at 1.8 s). AS 20.416 against 20.924: **0.51 ms less (2.4 %)**, both AS runs under both 0.1.27 runs.
  The parts: the cast native about 0.2 (C1), the profiler 0.44 (a9); the six-level [icall] table adds sites Docks
  B-1 hardly uses.
- **Package 0.1.28** = AS (d31e374b, toml 5b0b86d9; NRO from 0cee5d8, snapshot cdc705a). 0.1.27 moved to
  out/old/package-0.1.27. On the card at 05:16 with the developer file `.off` (`r_card.sh`: both read back by hash).
- **Resume check of 0.1.28** (05:18-05:30): W1 (`save_run.sh`, developer file on, the package's NRO and settings):
  Docks B-1's autosave, `SaveData.Mps` 287,141 bytes, signed with the zero key (`sig_check.py`). V4 (`v_128.sh`,
  the developer file `.off`): the main menu without `[developer]`, Resume Game, 45 s later in play in Docks B-1; 0
  error lines. The right edge measured on the menu frames: V4 (developer mode off) 46-51 over the last 8 columns, no
  bar; R1 (on) 77 / 214 / 212 / 183 / 157 at the last five: the line is the developer mode's, and gone without it.
  The card holds 0.1.28 (d31e374b, 5b0b86d9) with the developer file `.off`.

## After 0.1.28: where the rest of the frame is, five more inlined functions tried (2026-11-29, from 05:30)

- **The thread by region** (P1, 0.1.27; the XBE's own section table: `.text` 0x11000-0x346F30, `D3D`
  0x346F40-0x359744, `XGRPH` to 0x375608): the game's code about 78 %, the port's natives 11.3 %, the renderer hand-off
  2.6 %, the C runtime (in `.text`) 2.2 %, the XDK's Direct3D library under 1 %. No library layer left to replace: the
  rest is the game's own code.
- **0x10CCE0** (2.05 % self, 6.3 % with its callees): a loop over a model's elements that looks the same key up in a
  `std::map` four times a pass (0x1F6210, placed in it: its tree walk's node loads, `ldrb [x0, #17]` / `#21` and
  `ldr [x0, #8]`, are its hottest instructions). A native would look each key up once per call; it would also have to
  copy eight callees and an x87 compare exactly, and prove that nothing in the loop changes the map: about 0.15 ms for
  that work, set aside.
- **What a call costs, measured** (`prof_ctx2.py`, the 40 hottest recompiled functions): the guest registers written
  back to the context 13.3 % of their samples, reloaded 2.4 % right after a call and 5.7 % elsewhere, the host's own
  frame saves and restores 1.9 %: about a fifth of their time is the calls between them.
- **Series a10: five more functions in their callers** (AT, 0973b54a, 106 KB over AS): 0x23A080, 0x222220, 0x2223B0,
  0x21EA70 and 0x2EFC30 (`inline_cands.py` on P1: 0.3-0.55 % each, 0.6-3.4 KB, 2-14 sites; "31 of 31 listed"). ABBA in
  Docks B-1: T1 0.1.28 **20.338**, T2 AT **20.520**, T3 AT **20.493**, T4 0.1.28 **20.413** ms (0 error lines):
  **0.13 ms slower** with them. Dropped (the list back to 26, the code regenerated; the trial noted in game.toml):
  functions of this size cost more in code than their calls did; the earlier 26 were smaller.
- The card back to 0.1.28 (d31e374b, 5b0b86d9, developer file `.off`) at 06:10.

## The calling-convention study (2026-11-29, from 06:20; the user: "keep going with the calling-convention study")

**The question.** Every guest register is a field of the context, and every call between game functions is a C++ call
that is passed the context, so the compiler writes back the registers it changed before a call and reloads them
after. The x86 convention says a callee leaves ebx, esi, edi and ebp as it found them. If the generator could rely on
that, a function could keep those four in host locals across its calls. How much would that save, and is it safe?

**How exceptions resume** (it decides what "safe" means). A function that writes `fs:[0]` gets a host `try`; when the
C runtime's `jmp eax` reaches a catch continuation, `x86_icall` throws `X86Resume{target, esp}`, which unwinds host
frames only up to the function whose guest frame holds that esp; it runs the continuation (a separate recompiled
function: the rest of its code from the catch) and returns. Callers above keep their host frames, so a caller's
locals survive an exception thrown below it. The catch continuation itself reads registers from the context.

**The design that would pay: the four kept in host locals for a whole function.** In a function that saves a register
in its prologue and restores it in its epilogue, every read, write, push and pop of it uses a local loaded once at
entry; the context's copy is never written by the function, so it keeps the caller's value, which is what the
function's epilogue would have restored anyway. The function computes exactly what it did. It is correct when:
(a) the function really does restore the register; (b) no callee reads the register as an input (it would see the
caller's value, not the function's); (c) no callee hands a value back in it (the frame helpers do: the SEH prolog
points ebp at the new frame); (d) the function has no exception frame (its catch continuation reads registers from the
context); (e) the local is written back to the context before any jump into another entry (the generator splits
shared tails and epilogues off as their own functions). One thing differs from the original: a callee that saves the
register pushes the caller's value instead of the function's into its own frame's slot, which nothing but that
callee's own pop reads, short of a stack walker. A smaller variant that writes the local back before every call and
only skips the reload after it is exact in memory too, but gains far less (it turns loads into stores).

**The survey** (`XBE_CSR_SURVEY=<report>` on the recompiler, `Analysis::CsrSurvey` in analysis.cpp: reads only, the
generated code unchanged). For each function and register, the set of states each path can be in: E (the entry
value), S (saved), X (changed with no save); a push in E saves, a pop in an epilogue (straight-line code from it
reaches a ret or a jump into another entry with no push, call or branch on the way) restores, any other pop or write
is data; a call is judged by the callee's own result, the program iterated to a fixed point; jumps into other entries
are followed with the function's own state (that code finishes its frame), falls into them are not (a call that never
returns falls into the next function). The XDK's frame helpers act for their callers: the SEH prolog 0x2C89C8 saves
all four, the SEH epilog 0x2C8A01 restores them, the C++ EH prolog 0x2C96DC saves ebp. Each of these corrections came
from a false result (in order: shrink-wrapped prologues and split tails in a linear sweep; one helper, the SEH prolog,
blamed for 7,999 functions; argument pushes taken for nested saves; epilogues with a return value moved between the
pops; an allocator's epilogue split off as its own entry; walking past a throw into the next function).
Result (38,460 functions, 15,005 named by a direct call; 5 rounds): functions that do not preserve ebx 1,340, esi
749, edi 1,021, ebp 879 (the real roots are the Bink decoder's hand-written routines, reached by pointer, a few CRT
and DirectSound routines, and code reached from them); that read the caller's value: ebx 540, esi 42, edi 138, ebp
95 (C++ throws capture the registers); eligible (saves, preserves, no input, no saved tail): ebx 4,389, esi 10,691,
edi 6,075, ebp 3,338 functions, with 31,000-56,000 calls each made while the register is saved.

**What it is worth** (`tools/csr_join.py`: the console profile of 0.1.27, P1, joined with the survey's CSV; a function
counts for a register when it is eligible, has no exception frame, and none of its direct callees breaks or reads
it). In the 60 hottest recompiled functions (45.2 % of the title's thread), the context loads and stores of the four
take **3.02 % of the thread**: ebx 0.74, esi 1.41, edi 0.60, ebp 0.27; in eligible pairs **1.47 %** (esi 0.95, edi
0.22, ebx 0.18, ebp 0.13). The two hottest (0x23BFC6, 0x1B3C70) and 0xE7760 are not eligible for any (no saves, an
exception frame, callees that break the convention). So the full design could remove at most about 1.5 % of the
thread in these functions and perhaps 2-2.5 % over all the game's code; less in practice, since each register is
still loaded once at entry and large functions would spill some locals to the host stack: about **0.25-0.35 ms a
frame**, the size of one good native but spread over the whole game, against a change to how every function is
generated. The rest of the call cost found earlier (esp 4.3 % and eax/ecx/edx 6.4 % of the hot functions' samples,
in stores) is not touched by it: esp has to be in the context for the callee, and eax/ecx/edx carry arguments and
results.

**Where this leaves it.** Feasible and measurable: the conditions can be checked statically (above), the transformation
is local to the generator (a register's name in an eligible function becomes a local; a load at entry; a write-back
before jumps into other entries), and a PC test build could check the one assumption the static survey cannot cover
(indirect callees) by comparing the four after every call. The gain is modest for the work and the new kind of risk
(a register's value in the context no longer matches the original while a function runs).

### The prototype (series a11; the user: "Yes, prototype it")

- **Switch:** `[xbe] csr_locals = true` in game.toml (off by default; `XBE_CSR_LOCALS=0/1` overrides it for a trial,
  `XBE_CSR_RANGE=lo-hi` keeps only entries in a range, for bisecting). The survey (`CsrSurvey` with a map) gives each
  eligible function its mask; `CsrApply` (codegen_emit.cpp) rewrites its body: `ctx.<reg>` becomes `l_<reg>`
  (loaded at entry); before every tail transfer (they all begin with `X86_SAVE_FLAGS();`) the locals go back to the
  context; around the runtime helpers that use the registers through the context (`x86_rep_movs`, `x86_rep_stos`,
  `x86_cpuid`, `x86_priv`) they go to the context and come back, and the context's copies get the entry values again
  (`e_<reg>`). Calls carry `/*LCS<*/ /*LCS>site*/` markers, which become `X86_LCS_PRE(mask)` / `X86_LCS_POST(mask,
  site)` in converted functions and nothing elsewhere.
- **The PC check:** `XBE_LCS_POISON=1` (x86_ops.h, dispatch.cpp; nothing on the Switch): through each call of a
  converted function the context's copies of its local registers hold 0xB0B0000n (a callee that read one as an input
  computes with garbage), must come back unchanged (else `lcs: the call returning to X did not give R back`), and
  then get the entry values back.
- **Two faults found, both by bisecting with `XBE_CSR_RANGE`** (a PC build and a run a step, 20-70 s each):
  1. *The helper wrapper left the function's own values in the context* (it reloaded the locals after `rep movs` but
     did not put the entry values back): WaitForMultipleObjectsEx 0xBD621 returned with its frame pointer and handle
     pointers in the context's ebp / esi / edi, and its callers, which rely on the convention, crashed later (thread
     start-up, writes just past a stack's top). Fixed: the reload ends with `ctx.<reg> = e_<reg>`.
  2. *Pieces of functions taken for functions*: 0xA9DA7 is the middle of a larger function that the generator split
     off as its own entry; its `push edi` passed the enclosing function's edi as an argument and its epilogue's
     `pop edi` restored the enclosing function's saved value; the model read them as a save and its restore, so edi
     went into a local and the enclosing function's caller got the wrong edi (the menu's first frames: a null read
     in 0x286310). Fixed by two rules: the save must be a real prologue's (a push in straight-line code from the
     entry, before any call, branch or other use of the register), and the function must be no such piece (no other
     function jumps, branches or falls into its entry). Converted now: **9,168 functions** (ebx 2,034, esi 8,349,
     edi 3,289, ebp 1,933; 20,355 before the rules).
- **PC runs after both fixes:** start-up and the menu clean; five level scripts with the poison check: 0 `lcs:`
  reports, 0 errors, 0 crashes, Max walking and firing in Docks B-1 for 50 s with it on. But the scripts reached a
  level in only one run of five, poison or not, and the same scripts failed on a build with nothing converted (the
  control): the PC game presented frames slowly enough that each scripted press was held across the menu's
  auto-repeat (three menu moves for one DOWN, others missed; no frame reports after the third swap). It ran at 60 in
  the menus at 03:40 on the same kind of build, so the PC's own state (the display asleep at 05:00, the window
  throttled) is the likely cause, not the code. The console decides (its navigation checks each screen).
- **AU** (d3e3c157, 28,088,226 bytes: **250 KB smaller** than 0.1.28, the context loads and stores gone from 9,168
  functions; the full conversion, `XBE_CSR_LOCALS=1`; commit to follow).
- **Series a11 on the console** (ABBA, none.toml, Docks B-1, stock; developer file on for the runs): U1 0.1.28
  **20.399**, U2 AU **19.893**, U3 AU **19.899**, U4 0.1.28 **20.399** ms (7 halves each, spread 0.02-0.04 ms, 0 error
  lines; the stall warnings the same as 0.1.28's: the intro films and the suspended game after HOME). **AU: 0.50 ms
  less (2.5 %)**, both AU runs half a millisecond under both 0.1.28 runs, more than the study's 0.25-0.35 ms. U2's
  frame 60 s into the level: the usual scene and HUD.
- **PC with the poison check after U4** (AU's code on the PC; the display awake again): five scripts, 0 `lcs:`
  reports, 0 errors, 0 crashes; two reached a level (Cold Steel `p3_l1-1`, Docks B-1; the scripts' presses still
  land on other rows than in the evening) and played it walking and firing for 50 s each with the poison on.
- The card back to 0.1.28 (d31e374b, 5b0b86d9, developer file `.off`). `[xbe] csr_locals` stays off in game.toml
  until it ships: not yet checked on the console in other levels, with a save and its resume, or in Ryujinx.

### Shipped as 0.1.29 (the user: "Yes, check and ship")

- `[xbe] csr_locals = true` in game.toml (commit cecb96b). The NRO built from it, **AV**, is byte for byte AU
  (d3e3c157), so series a11's ABBA is its measurement: **19.896 against 20.399 ms, 0.50 ms less (2.5 %)**.
- **Other levels on the console** (AV, none.toml, developer file on): X1 Subway Station B-3 (`p1_l1b-3`, mp_194) and
  X2 Hotel II-1 (`p2_l1-1`, mp_195): the level loaded, 0 error lines, the frames 60 s in show the usual scenes and HUD,
  and both held **60 fps at the console's own clock in handheld** (16.67 ms, the longest frame 17-22 ms) where Max
  stood.
- **Resume check** (W3, V5): Docks B-1's autosave written by AV, 287,141 bytes, signed with the zero key; with the
  developer file `.off` and the shipped settings, Resume Game loads it and play goes on in Docks B-1; 0 error lines.
- **Not run:** Ryujinx (free commit memory 7.4 GB through the afternoon, under the 8 GB rule). The PC's poison check
  (above) and the console runs stand for it.
- **Package 0.1.29** = AV (d3e3c157, toml 5b0b86d9; NRO from cecb96b). 0.1.28 moved to out/old/package-0.1.28. On the
  card with the developer file `.off` (`r_card.sh`, both read back by hash). TESTING.md says what changed and that
  the game's copy of the four registers no longer always matches the original while such a function runs.

## After 0.1.29: the level sweep, the profile (2026-11-29, from 11:00; the user: "Yes, start the sweep", then
"continue to work uninterrupted ... make sensible decisions, write them down")

- **The PC's slow frames explained:** the runs since 07:48 that drew 4 frames a second spent 228 ms a frame in "gpu
  wait" (Vulkan with vsync, the game's own work 10.5 ms): the swap chain waiting on the display, which was off; at
  11:00 the same build drew 30-60 fps with no GPU wait. The PC's scripted presses depend on it (a press is held for 8
  polls: at 4 fps that is two seconds, through the menu's auto-repeat). Not the code. Decision: run the PC sweep while
  the PC draws normally, and treat a PC run without frame reports as the PC's, not the game's.
- **The level sweep of 0.1.29** (`tools/sweep_levels.ps1 -Out build\sweep129`, the PC build of 0.1.29's generated
  code, 11:00-13:58): **all 66 levels** (the Intro's index 1 opens its one level again, so 67 rows) loaded, the game
  alive in each, **0 errors and 0 warnings** in every log, 6-8 play windows each; the contact sheet of the 67 shots
  shows each level drawn (three flagged as dark are dark rooms; some shots show the scripted run's death screen or
  a comic panel). The game's own work a frame on the PC: at most 4.2 ms in a play window (`p3_l3-1`). 47 levels never
  dropped under 59.5 fps; the 10 under 58 (lowest 54.2) each had one long frame of 150-490 ms, and the one looked
  at (`p1_l3-1`, `build/mp-pc/logs/mp_132.log`) was the scripted run dying and reloading: the reload's d3d Reset and
  the level's autosave write (`SaveData.Mps`) inside one frame. Not gameplay, and a PC number: the console decides.
  The CSV and shots are in `build/sweep129` (not committed: game data).
- **The profile of 0.1.29** (P2, `prof_198.bin`, Docks B-1 at 1020 MHz, the package's ELF; 247,182 samples of the
  title's thread): the skinning loop 3.51 %, 0x23BFC6 3.02 %, 0x1B3C70 2.54 %, 0x10CCE0 2.11 %, `PsetPartA` 1.83 %,
  0x235A60 1.70 %, 0x2E9960 1.51 %, `PartStep` 1.50 %, `N220230` 1.47 %, ...; the cast routine and the profiler are
  gone from the list. The port's own natives (skinning, particle set-up and step, the ray test, the bounds function)
  are about 9.5 % together; `PsetPartA`'s samples are spread over its loads of the particles and constant set-up, no
  single hot spot. The four registers' context traffic in the 60 hottest functions: **1.66 % of the thread** (3.02 %
  in 0.1.27; esi 0.52 against 1.41): what is left lies in functions the rules exclude (exception frames, entries that
  a tail call jumps to, saves after an early-exit branch, callees that break or read a register). Widening the rules
  safely is the next candidate: up to about 1 % of the thread.

## Wider csr_locals rules (series a12; 2026-11-29 from 14:00, my decision under the user's "make sensible decisions,
write them down, and keep going")

- **What changed in the recompiler** (`analysis.cpp`, CsrSurvey): 0.1.29 counted every entry that another function
  jumps to as a piece of a larger function (0xA9DA7's lesson) and excluded it. The final pass now records each edge
  into another entry by kind: a fall into it, a jump with all four registers at their entry values (after the
  jumper's epilogue: a tail call), or a jump mid-frame (a register saved or changed). A piece is now an entry that
  something falls into or jumps into mid-frame, or that a piece (or a catch continuation, which the model starts at
  entry values although it runs mid-frame) tail-jumps to; a tail call's target is a function of its own. And the
  prologue walk (where a save must be) follows the not-taken side of conditional branches before the first call: an
  early exit before the saves.
- **Result:** 9,729 functions keep registers in host locals (9,168 in 0.1.29; ebx 2,352, esi 9,012, edi 3,846, ebp
  2,122). 37 of P2's 60 hottest functions keep at least one. **The PC poison check** (every call of a converted
  function checks the four, `lcs_levels.ps1`, five levels, Docks B-1 and one level of each part): 0 reports, 0
  errors, 0 crashes; the developer file back to `.off`.
- **What is still excluded among P2's 60 hottest** (23 functions): 14 have a C++ exception frame (8.6 % of the
  thread's samples together; 0x1B3C70 2.54 %), two have one of the port's hooks (0x23BFC6, the prefetch hook), the
  rest save after a call (0x2829D0) or after a one-time init block that calls (0x2223B0). How a catch resumes here:
  the CRT's jump to the continuation throws `X86Resume`, the host stack unwinds to the function's frame, and
  `x86_resume` runs the continuation as its own entry on the context, which ends the function (its epilogue pops the
  saved registers from the guest stack into the context); the function's host frame runs nothing after that. So an
  exception frame need not exclude ebx/esi/edi if no continuation reads them at entry (MSVC treats them as undefined
  there). The next candidate after a12.
- **Series a12 on the console** (ABBA, none.toml, Docks B-1, stock, developer file on for the runs; NRO AW_csr2
  e9450d70 against 0.1.29 d3e3c157): Y1 0.1.29 19.848, Y2 AW 19.726, Y3 AW 19.519, Y4 0.1.29 19.880 ms; 0 errors in
  every log. Both AW runs under both controls: **19.62 against 19.86 ms, about 0.24 ms less (1.2 %)**. AW's two
  runs are 0.2 ms apart (the controls 0.03), wider than a11's pairs; the order is the same both ways. The card
  restored after the series (`r_card.sh`: 0.1.29's NRO and settings read back by hash, developer file `.off`).
- **Series a13: exception frames allowed** (recompiler, my decision): the exception-frame exclusion dropped in the
  survey and in codegen (`XBE_CSR_NO_EH=1` puts it back for a test), with what continuations read at entry
  reported. That report first said 16 of the 717 continuations read ebx, 2 esi, 8 edi: each was an idiom Zydis names
  as a read (`xor ebx, ebx`, `or edi, -1`, `mov edi, edi`); the effect model now treats xor/sub/sbb of a register
  with itself, `or r, -1` and `and r, 0` (32-bit) as writes only, and `mov r, r` / `lea r, [r]` / `xchg r, r` as
  nothing. After that: **0 continuations read ebx, esi or edi with their own code**, all 717 read ebp (the CRT sets it
  from the registration record before the jump). Reads a callee brings in still count (anything that can throw
  "reads" all four: raising an exception stores them in the exception record), which keeps those callers out as
  before. **14,913 functions** keep registers in host locals (ebx 4,490, esi 13,562, edi 6,431, ebp 3,307), 5,179
  of them with an exception frame. `x86_resume` now logs the first five catches (`eh: resume at catch
  continuation`), to see whether a run takes that path at all.
- **The PC's display again** (15:00): the first poison run of a13 spent 235 ms a frame in "gpu wait" (4 fps) and
  reached no level. Decision: the PC test runs now set `vsync = false` in the PC build's settings file for the run
  (`lcs_novsync.ps1`, the file restored after; the game paces itself with `fps_cap = 60`), so they no longer depend
  on the display. With that: five levels, poison check 0 reports, 0 errors, 0 crashes; no catch resumed in any run.
- **Series a13 on the console** (AX_eh 0193df01 against AW e9450d70, ABBA): Y5 AW 19.754, Y6 AX 19.626, Y7 AX 19.631,
  Y8 AW 19.620 ms, 0 errors. AX is not slower, but the closing control matched it: the exception-frame part alone is
  not resolved by this series (AW's four runs spread 19.52-19.75, AX's two 0.005 apart).
- **Series a14, the release ABBA** (AX against 0.1.29, same session): Y9 0.1.29 19.893, Y10 AX 19.647, Y11 AX 19.633,
  Y12 0.1.29 19.890 ms, 0 errors: **19.640 against 19.892 ms, 0.25 ms less (1.3 %)**, both AX runs under both
  controls. Checks of AX: Subway Station B-3 (X3) and Hotel II-1 (X4) at 60 fps, 0 errors, the same load-time stall
  warnings as 0.1.29's X1 and X2 (one 132 ms frame in Hotel II-1: `files: slow read, 9216 bytes in 125.6 ms` of a
  music file on the game thread, the card); a Docks B-1 autosave written by AX (W4, signed with the zero key) loaded
  with Resume Game without developer mode (V6), 0 errors, the right edge clean. The card restored after the series.
- **Shipped as 0.1.30** (my decision: the release ABBA is clean, the checks pass): the wider rules, exception frames,
  and the idiom fix. TESTING.md says what changed.

## After 0.1.30: the profile, hot code together (series a15; 2026-11-29 from 17:25)

- **Volatile registers in locals: dropped before trying.** Every recompiled function takes `X86Context& __restrict
  ctx`, so the compiler already keeps eax/ecx/edx (and the rest) in host registers between calls, across the game's
  memory stores; what is left is the traffic at calls and returns, which the x86 convention needs for eax/ecx/edx
  (arguments, return values, and helpers with their own conventions). csr_locals gained because ebx/esi/edi/ebp
  need none of that.
- **The profile of 0.1.30** (P3, `prof_215.bin`, Docks B-1, the package's ELF; 261,369 samples of the title's
  thread): flat. The skinning loop 3.65 %, 0x23BFC6 3.01 %, 0x1B3C70 2.38 %, 0x10CCE0 2.09 %, `PsetPartA` 1.81 %,
  0x235A60 1.68 %, 0x2E9960 1.51 %, `N220230` 1.50 %, `PartStep` 1.43 %; nothing else above 1.3 %. No single function
  closes the 3 ms to 16.7 ms.
- **The code's layout:** 99 % of the recompiled code's samples (both threads) fall in 759 functions, 1.38 MB of code
  (all with a sample: 1,245 functions, 1.84 MB), but those functions are spread over 17.5 MB of addresses in 16.8 MB of
  recompiled code: each hot function shares its pages and cache lines with cold ones (the A57: 48-entry L1 instruction
  TLB, 1,024-entry L2 TLB, 48 KB L1 instruction cache). libnx's `switch.ld` places `.text.hot.*` sections together
  ahead of the rest of `.text`. **Decision (series a15):** a `[hot] funcs` list (`tools/hot_funcs.py` from P3 and P2,
  each against its own ELF: 1,237 functions with a sample, `exemplos/mp/config/hot_funcs.toml`), and codegen emits
  those into `.text.hot.<name>` sections (`X86_FUNC_HOT` / `X86_WEAK_FUNC_HOT`; a no-op off the Switch). Placement
  only: the code is the same, so the picture is the same by construction.
- **Built:** in AY_hot (f2d0d6ba) the listed functions' symbols span 2.44 MB (`b5c0-27ac78`) against 17.53 MB in
  0.1.30; the NRO is the same size (27,920,290 bytes).
- **Series a15 on the console** (ABBA, none.toml, Docks B-1, stock, developer file on for the runs): Y13 0.1.30
  19.631, Y14 AY 19.486, Y15 AY 19.425, Y16 0.1.30 19.623 ms, 0 errors: **19.456 against 19.627 ms, 0.17 ms less
  (0.9 %)** from placement alone. Checks: Subway Station B-3 (X5, a level outside the profile) 40 of 40 frame windows
  at 60.0 fps, 0 errors, the usual load-time stall warnings; Resume Game without developer mode (V7) loaded the
  latest autosave, 0 errors. The card restored after the series.
- **Shipped as 0.1.31** (my decision: a clean ABBA, the code unchanged). What the gain says: the instruction side
  costs real time here (27 MB of code), so a wider hot list (more levels, and the port's own hot natives and runtime)
  and the order inside the hot region are the next layout candidates.

## Volatile registers in locals (series a16; 2026-11-29 from 18:50)

- **A correction to "dropped before trying" above:** the restrict lets GCC forward loads of the context, but a
  context field stays memory: every write to `ctx.eax` is a store (GCC keeps memory in registers only across loops,
  store motion). P3 by register (`prof_gpr.py`, the 150 hottest recompiled functions, 57 % of the title's thread):
  context register accesses 9.5 % of the thread; esp 2.98 %, ecx 2.03 %, eax 1.68 %, edx 0.69 %, the four csr
  registers 2.1 % (functions the rules leave out); the stores away from any call alone: eax 1.35, esp 0.97, ecx 0.94,
  edx 0.49 % of the thread.
- **`[xbe] vol_locals`** (recompiler, my decision; `XBE_VOL_LOCALS=0/1` overrides it for a trial): every function
  keeps eax/ecx/edx/esp in host locals. CsrApply writes them back to the context wherever control or the context
  leaves the function's code: before each call (the `/*LCS<*/` marker), each runtime helper (rep movs/stos, cpuid,
  privileged instructions), each hook (the `X86_SAVE_FLAGS();` before it), each trap, each tail transfer (the same
  anchor), each jump to a kernel import and each `ret` (a new `/*RET*/` marker); it reads them back after each call,
  helper and hook (`/*VRL*/` after a hook). A call's return address goes onto the context's esp after the write-back
  (`X86_CPUSH32`), every other push moves the local (`X86_LPUSH32`). Nothing else in the generated code passes the
  context to anything that reads those four (checked: the calls, `x86_resume` in the catch outside the body, the x87
  helpers, which touch only the FPU state, traps, helpers, kernel calls, the three hooks). No analysis is needed: the
  context is exact at every point another function or the runtime can see it.
- **PC:** the five levels with vsync off (`lcs_novsync.ps1`): each loaded, 60 fps, 0 poison reports, 0 errors, 0
  crashes. The NRO grew 45 KB (the write-back sequences).
- **Series a16 on the console** (AZ_vol fac4871c against 0.1.31, ABBA): Y17 0.1.31 19.433, Y18 AZ 19.236, Y19 AZ
  19.283 ms; Y20 (0.1.31) was invalid: the level's A was lost and the menu ran its attract film (`Attract00.bik`, no
  level load in the log), so its control ran again as Y21: 19.450 ms. 0 errors in every log. **19.260 against 19.442
  ms, 0.18 ms less (0.9 %)**. Checks: Hotel II-1 (X6) 40 of 40 frame windows at 60.0 fps, 0 errors, the usual
  load-time stalls; Resume Game without developer mode (V8) loaded the latest autosave, 0 errors. The card restored.
- **Shipped as 0.1.32** (my decision): `vol_locals = true` in game.toml (regenerated from it: byte-identical to the
  measured build's code).

## After 0.1.32: the profile, vol_all tried and dropped (series a17; 2026-11-29 from 20:20)

- **The profile of 0.1.32** (P4, `prof_229.bin`, Docks B-1): flat as P3 (the skinning loop 3.69 %, 0x23BFC6 2.97 %,
  0x1B3C70 2.36 %, `PsetPartA` 1.88 %, 0x10CCE0 1.84 %, ...). The context's register traffic in the 150 hottest
  functions is still 9.4 % of the thread, now mostly at calls and exits: esp 3.65 % (stores 2.86), ecx 1.70, eax
  1.55, edx 1.06; ebx/esi/edi/ebp 1.4 % together. The call sites themselves are compact (the write-backs of the
  registers that changed, merged into `stp`/`stur`): what is left is the stack pointer and arguments passing through
  memory at every call, which only a different function signature (registers as host arguments) would remove.
- **Series a17, `[xbe] vol_all`** (ebx/esi/edi/ebp synced like the volatile four where csr_locals does not keep
  them; PC five levels clean; BA_volall fcd42501): Y22 0.1.32 19.090, Y23 BA 19.364, Y24 BA 19.279, Y25 0.1.32
  19.174 ms: **0.19 ms slower**. Those functions keep the four live across many calls, so a sync at every call costs
  more than the stores it saves. Dropped (the option stays, off; `XBE_VOL_ALL=1` for trials). Note the controls:
  0.1.32 ran 19.24 / 19.28 in a16 and 19.09 / 19.17 here, an hour apart: why every comparison has its own controls.
- **PGO again?** Not now: GCC 16.1's link-time step crashed on the profiled objects (above), and a new attempt needs
  a new instrumented training run for the current code plus bisecting the crash, hours with an uncertain end.
- **Where 0x23BFC6's time goes** (P4 by instruction, `prof_annot.py`): memory, not the generated code. Its walk over
  a list of objects (node: next at +0, object at +8; the object's flag at +0x148 and byte at +0x145 tested first, most
  passes leave there) spends 7.0 % of the function on the prefetch hook's own read of the next node (nothing had
  brought that node in), 6.8 % on the object's position at +0x54 (another line than +0x148), and about 10 % on a
  block of matrix floats. **Series a18 (my decision): the hook two deep**: it also prefetches the node after next
  (its address is in the line it just read), so the next pass's read finds it on its way, and the object's line
  holding +0x54. Prefetches only. Measured with an in-run A/B (ab_target "pfobj2": the B halves the one-deep
  prefetch of 0.1.25-0.1.32), one NRO both ways in one run.
- **Series a18 on the console** (D10: BB_pf2 651768e7 with pfobj2.toml, Docks B-1, stock): A halves (two deep)
  19.14 / 19.14 / 19.13, B halves (one deep) 19.22 / 19.17 / 19.16 ms: **A 19.137, B 19.183 ms, 0.05 ms less**, each A
  half under the B halves beside it; 0 errors. Kept on (`g_pfobj_deep` true by default; prefetches only), to ship with
  the next change. The card restored.
- **What 0x10CCE0 and 0x235A60 spend:** 0x10CCE0 walks red-black trees (MSVC `std::map` nodes: the key at +12, the
  right child at +8, the nil byte at +21), each step waiting on the last node's load: only a native that looks up
  less would help. 0x235A60's samples sit on the pushes of arguments and the context stores at its many calls.

## esp computed after regular calls (series a19; 2026-11-29 from 21:45, my decision)

- After every call the caller reads esp back from the context, where the callee's `ret` has just stored it: a store
  and a load on the path of the next stack access, at every call. A callee whose every `ret` pops the same n bytes
  past the return address, and which moves esp only in the regular ways, returns with the caller's esp (before the
  return address's push) plus n. **`[xbe] esp_known`** (`XBE_ESP_KNOWN=0/1`; with vol_locals): `CodeGen::EspRet`
  finds those functions (a ret, rets that agree, no jump out of its code, esp written only by push/pop and the
  instructions that push and pop, add/sub/and with a constant, `mov esp, ebp`, `lea esp, [ebp/esp + d]`; the
  helpers that move their caller's stack, the SEH prolog and epilog and alloca's probe, fail it), and a direct call
  to one ends with `X86_ESP_POST(n, site)`: `l_esp += n` on the Switch; on the PC a check against the context at
  every such site (`esp: the call returning to ... left esp at ...`) that goes on with the context's value.
  23,539 functions, 99,243 direct call sites.
- **The first rule was wrong, and the PC check caught it:** it counted only how a function writes esp, so the SEH
  epilog (0x2C8A01), whose `leave` restores its caller's frame, passed; every run hit the 64-report cap at its call
  sites (the PC build went on with the context's value, so nothing broke). It would also have passed the EH prolog,
  which pushes four words for its caller and returns with them. **The rule now (`CodeGen::EspRet`) is a stack-height
  pass**: esp as an offset from entry, ebp's offset when set from esp, push/pop/add/sub/enter/leave/`mov esp, ebp`/
  `lea esp, [ebp/esp + k]` tracked, a direct call to a function already proven moving it by that function's n, an
  indirect or kernel call (or a call to an unproven function) making it unknown, and every `ret` required to find esp
  known and at its entry value; repeated over the call graph until a pass proves nothing more (6 passes). **6,515
  functions, 37,101 direct call sites** (the first rule: 23,539 and 99,243). PC, five levels: **0 esp reports**, 60
  fps, 0 errors, 0 crashes.
- **Series a19 on the console** (BC_esp 3370bcb3: esp_known and the two-deep prefetch, against 0.1.32, ABBA): Y26
  0.1.32 19.204, Y27 BC 19.096, Y28 BC 19.144, Y29 0.1.32 19.154 ms, 0 errors: 19.120 against 19.179 ms, 0.06 ms
  less, of which the prefetch alone measured 0.05 (a18). **Decision: esp_known stays off** (the option and the PC
  check kept for trials, `XBE_ESP_KNOWN=1`): about 0.01 ms, inside the noise, is not worth an analysis the game's
  correctness would rest on. The stack pointer's load after a call costs less than its samples suggested, as the
  stores did before it (a16: 3.75 % of samples on stores gave 0.18 ms): the A57 hides much of that latency.
  **0.1.33 = 0.1.32 with the two-deep prefetch.** The card restored.
- **0.1.33's NRO** (fa131167) was built again from the committed state: it differs from the measured BB_pf2
  (651768e7) in 40 bytes only, the 20-byte build ID in the NRO's header and its copy (the build ID hashes the ELF with
  its debug information, where x86_ops.h's new macro moved line numbers); the code is the same. Checks on fa131167:
  Subway Station B-3 (X7) 40 of 40 windows at 60.0 fps, 0 errors; Resume Game without developer mode (V9) loaded the
  latest autosave, 0 errors. The card restored, then 0.1.33 put on it.

## 0.1.33 in the PC sweep's heaviest level (series a20; 2026-11-29 23:20)

- **The Military Bunker-1** (`p3_l3-1`, the PC sweep's heaviest level, 4.2 ms of game work there; LV1, 0.1.33,
  none.toml, handheld at stock, no input after the opening pages): the in-run halves of steady play after the level
  settled (11-14) all **16.67 ms, held at 60 by vsync** (longest frame 23.7 ms), 0 errors. Slow windows (game 36-60
  ms a frame, 250-298 s) were the opening in-engine cutscene's end, the checkpoint's autosave (263 s), Max shot
  while standing idle, his death camera and a reload (a 1.9 s frame): the screenshots show the letterboxed cutscene at
  60 s and Max dead at the end. Not steady play, and not comparable across builds; a scripted survey that plays
  (moves, fires) would be needed to measure fights. The card restored (0.1.33, developer file `.off`).

## std::map's find: a native that walks less (series a21; 2026-11-30 from 00:00, the user: "start on the red-black tree native. Keep pushing the testing through the night")

- **What the tree time is:** 0x10CCE0's hot loads were the inlined body of 0x1F6210, MSVC's
  `std::map<int, V>::find(iterator* out, const int* key)` (thiscall, `ret 8`): the header at `this+4`, the root at
  `header+4`, a node's left `+0`, right `+8`, signed key `+0xC`, nil byte `+0x15`; a lower-bound walk, then end()
  unless the candidate's key equals the key. 0x10CCE0 calls it **five times in each pass of its loop with the same
  map (`esi+0x169`, in ebx) and the same key** (its second argument): returns to 0x10CD29, 0x10CD6E, 0x10CDC8,
  0x10CDF4, 0x10CE22. Between the first and the fifth only 0x121FA0 can run: a contains test on another set through
  0x1AF1D0, itself a find (unsigned keys, nil byte `+0x11`); both read only and write nothing but their own frames.
  The calls after the fifth (0x113480, 0x10B8C0, 0x11860, 0x10B870, 0x11890, 0x11990, 0xCC2C0) may change things,
  so nothing is kept across passes.
- **N1F6210** (`src/game/native_math.cpp`; 0x1F6210 left the `[xbe] inline` list, a host definition cannot replace
  an inlined body): the walk in C++, and at the pass's first call (return address 0x10CD29) the result kept with the
  thread's context, the map and the key; the four later calls of the same pass take it when all three match. Every
  other caller (about 20 functions) walks. The registers as the original leaves them (eax out; found: ecx the map,
  edx the node; not found: ecx the header, edx the walk's candidate); the original's stores below the esp it returns
  with are dead and not made. With the natives off (an A/B's B half) what is kept is dropped. `ab_target "find"`:
  the original in B halves. The shadow check (`FindShadow`) runs both from the same state and compares the whole
  guest state and the iterator written.
- **A test-harness fault found on the way:** the PC shadow runs crashed at about 50 s in every level, in the hook
  the particle set-up's shadow check puts on 0x2D8330 (`PsetHook`): it reads the renderable from ctx.ebx during
  0x281C90's call, but since 0.1.29's csr_locals the original 0x281C90 keeps ebx in a host local, so ctx.ebx held
  its caller's value (3, or the poison value 0xB0B00001 with `XBE_LCS_POISON=1`) and `ebx + 0xEC` faulted. Shadow
  mode only: the shipped path never runs it. The particle set-up's shadow check is retired (`kPsetShadowRetired`;
  the native, unchanged, was compared on the console in 0.1.24); every other shadow check stays.
- **PC, five levels with the shadow and poison checks (vsync off):** 25.6 million finds compared, **0 differ**; 14.4
  million (58 %) took the kept walk (about 1,200 a frame in Docks B-1); no crash, 0 errors, 0 poison reports, every
  other native 0 differences.
- **Console:** FS1 lost its A on the level (the attract film ran; no level load in the log) and was rerun; then
  (`cg_level2.sh`, which checks 8 s after the A that the level list is gone and presses A again if not) **FS2, the
  shadow check in Docks B-1: 3,173,767 finds compared, 0 differ, 1,843,924 took the kept walk**, 0 errors. FA1, the
  in-run A/B (ab_target "find"): A (the native) 18.84-18.85, B (the original) 18.99 ms in every half: **0.14 ms**.
- **Release ABBA (a22; against 0.1.33 fa131167):** Y30 0.1.33 19.006, Y31 BE 18.851, Y32 BE 18.859, Y33 0.1.33
  18.973 ms, 0 errors: **18.855 against 18.990 ms, 0.14 ms less (0.7 %)**.
- **A slip, written down:** between runs I called the close script (`cg_close.sh`, which starts with an A) without
  a close dialog on screen: the A landed on the Home menu with Max Payne's tile selected and launched it (the title
  checked: Max Payne's). It was closed at once the proper way (HOME, X, the dialog's screenshot read, then A). The
  close script is only ever run right after reading a close dialog.
- **Checks of BE_find (9bef9956):** Hotel II-1 (X8) 40 of 40 frame windows at 60.0 fps, 0 errors, the usual load
  stalls; Resume Game without developer mode (V10) loaded the Hotel autosave X8 wrote, 0 errors. **Shipped as
  0.1.34** (my decision: shadow clean on both machines, in-run A/B and release ABBA agree at 0.14 ms).
- **Next looked at while the runs went:** 0x1B3C70 (2.4 %) is a 23 KB function whose samples are spread thin (its
  hottest instructions 3.5 % and 3.2 % of its own): no target for a native or a prefetch; left. The skinning loop
  (`LoopV`, 3.7 %, the port's own) waits on each influence's chain (weight word, bone matrix pointer, rows: 21 % of
  its samples on the add after the last row's load), one vertex finished before the next: series a23 tries
  `LoopV2`, two vertices a pass (each vertex's operations LoopV's, in order).

## The two-vertex skinning loop (series a23; 2026-11-30 from 01:40)

- `LoopV2` (`src/game/native_skin.cpp`; ARM only, so the PC cannot run it): BF_skin2 3766e8c6. **Console shadow
  (SV1, Docks B-1): 26,034 skinning calls compared (each a batch of vertices), 0 differ**, 0 errors.
- **Looked at while the runs went, and left:** `PsetPartA` (1.9 %, the port's own): its samples spread over many
  loads of particle data, the largest 6.5 % of its own, no chain to shorten. 0x23BFC6's remaining matrix loads:
  0x2407D0 is `lea eax, [ecx+0x10]`, the matrix sits in the list node itself, which the two-deep prefetch already
  brings in two passes ahead; its twelve loads have even samples (about 0.7 % of the function each), not the first
  one's miss: no further prefetch to add. (Annotations of prof_229 must use 0.1.32's own ELF, `cg1/AZ_vol.elf`:
  the earlier ones made against 0.1.33's matched the report's per-function totals exactly, so those functions sat
  at the same addresses.)
- **In-run A/B (SA1, skinv2.toml):** A (LoopV2) 18.72-18.74, B (LoopV) 18.90 ms in every half: **0.17 ms**, 0
  errors. **Release ABBA (a24, against 0.1.34 9bef9956):** Y34 0.1.34 18.848, Y35 BF 18.706, Y36 BF 18.689, Y37
  0.1.34 18.840 ms, 0 errors: **18.698 against 18.844 ms, 0.15 ms less (0.8 %)**. (The scalar two-vertex LoopN was
  0.08 ms slower than LoopT in series a1; with the vector lanes the overlap pays.)
- **Next, prepared while the runs went (series a25): `FloatToHalf16` without branches.** PartStep (1.5 %) spent 17 % of
  its samples on the first instruction after this conversion's exponent tests (`cmn w13, #0xe`, e > -15): particle
  values fall on both sides, so the branch mispredicts. The same three results computed and one selected; **checked
  on every one of the 2^32 inputs against the branchy form (the 16 bits, ecx and edx): 0 differ** (h16b_test.cpp, a
  standalone exhaustive test, 9 s on the PC). ab_target "h16b" runs the branchy form in B halves.
- **Checks of BF_skin2 (3766e8c6):** Subway Station B-3 (X9) 40 of 40 frame windows at 60.0 fps, 0 errors, the usual
  load stalls; Resume Game without developer mode (V11) loaded the Subway autosave X9 wrote, 0 errors. **Shipped as
  0.1.35** (my decision).
- **Series a25 on the console** (HA1: BG_h16b 0196fae1 with h16b.toml, Docks B-1): A (branchless) 18.53 / 18.53 /
  18.54 / 18.53, B (branchy) 18.55 / 18.54 / 18.54 ms: **0.01 ms, noise. Dropped**: the source is back to the
  shipped form. The 17 % on the instruction after the exponent tests was most likely the sampling's skid from the
  long-latency work before it (the half-float decode and its conversions), not a mispredicted branch. (The whole run
  at 18.53 against 0.1.35's 18.70 in a24 is the session's drift, which is why only the run's own A/B halves count.)

## The render thread's resource waits: vertex copies at the draw (series a26; 2026-11-30 from 03:25)

- **The profile of 0.1.35** (P5, `prof_261.bin`, BF_skin2's ELF): flat; 0x23BFC6 2.96 %, the skinning loop 2.91 %
  (3.69 % before LoopV2), the particle set-up 2.46 %, 0x1B3C70 2.43 %, 0x235A60 1.76 %, 0x2E9960 1.62 %, `N220230`
  1.58 %, `PartStep` 1.54 %, 0x10CCE0 1.44 % (1.84 % before the find native). The renderer's own log of Docks B-1: the
  title's thread still **waits 0.38 ms a frame for resources (7 named waits)**: series a4 found them all to be locks
  of three dynamic vertex buffers that a draw still in the queue reads (`esub` sends that draw at once, but the lock
  still waits for the render thread to take it).
- **Why the lock waits:** the render thread reads a draw's vertices from the title's memory when it runs the draw
  (dk_backend.cpp `Put(stream_, b.src, b.bytes)`, gpu/vertex.cpp `AddRawBuffer` / `AssembleConverted`: the range
  `first_vertex * stride` for `span * stride` bytes, through the header captured at the draw by `Header()`), so the
  title must not refill the buffer before then.
- **The change (`render_thread.cpp`, my decision):** at the draw, each *hot* buffer's range (the same `first_vertex`
  and `span` the assembler uses: the start and count, or the indices' lowest to highest plus base_vertex) and 64 bytes
  more are copied into a 4 MB ring of guest contiguous memory (`mem::AllocContiguous(..., host)`, as the UP ring),
  and the draw's stream reads them through a header like the buffer's whose data address is the copy's less the
  range's offset. The buffer is not marked as used by that draw, so the lock does not wait. A half of the ring is
  written again only once the batches that read it are done; when one is not (or a stream has no stride of its own,
  or the range is over 1 MB) the draw reads the buffer in place as before, never waiting for room. The bytes drawn are
  the bytes at the draw, which is what the lock's wait guaranteed before, so the picture is the same.
- **The check (test_shadow):** the copy is made and drawn from, but the buffer is still marked as used, so the lock
  waits as before; a `SnapCheck` command just before the draw compares the copy with the buffer's range on the render
  thread, i.e. with exactly what the draw read before this change. ab_target "vsnap" reads in place in B halves. A
  log line every 600 frames: copies a frame, KB, ranges read in place for want of room, checked, differ.
- **PC, five levels with the check on (test_shadow, vsync off):** Docks B-1 12.0 copies a frame (97.8 KB), **57,696
  copies compared with the buffer at the draw, 0 differ**; p1_l4-3 15.0 a frame (115.6 KB), 34,616, 0 differ;
  p3_l5-3 9,750 and p3_l2-1 1,086 compared, 0 differ; p1_l1b-3 had no hot buffer; no range ever read in place for
  want of room; 0 errors, 0 crashes, every native's shadow 0 differ.
- **Console (BH_vsnap b3f2ebe4):** VS1, the check in Docks B-1: 12.0 copies a frame (97.8 KB), **14,439 compared, 0
  differ**, 0 errors. VA1, the in-run A/B (vsnap.toml): **A (the copies) 18.35-18.36, B (in place) 18.76-18.77 ms in
  every half: 0.41 ms**; the renderer's line: the title's resource waits 0.00 ms a frame in A halves, 0.39 in B.
  More than the waits themselves: without them the hot draws no longer go out early in batches of their own (esub),
  and the title's thread no longer stalls the render thread's queue behind it.
- **Release ABBA (a27, against 0.1.35 3766e8c6):** Y38 0.1.35 18.751, Y39 BH 18.379, Y40 BH 18.246, Y41 0.1.35 18.713
  ms, 0 errors: **18.313 against 18.732 ms, 0.42 ms less (2.2 %)**, both BH runs under both controls.
- **Checks of BH_vsnap (b3f2ebe4):** Hotel II-1 (X10) 40 of 40 frame windows at 60.0 fps, 0 errors, the usual load
  stalls (no hot buffer there in steady play: 0 copies a frame, the path unchanged); Resume Game without developer
  mode (V12) loaded the Hotel autosave X10 wrote, 0 errors. **Shipped as 0.1.36** (my decision: the copy compared
  equal on both machines, the in-run A/B and the release ABBA agree at 0.41-0.42 ms).

## After 0.1.36: the profile, then the level map at stock (series a28; 2026-11-30 from 05:10)

- **The profile of 0.1.36** (P6, `prof_270.bin`, BH_vsnap's ELF): the title's waits are gone (svcWaitProcessWideKey
  0.12 %, svcArbitrateLock 0.15 %, svcSendSyncRequest 0.25 %). What the hand-over to the render thread still costs
  the title (`Threaded::Draw` 3.6 % inclusive, about 0.65 ms a frame for some 73 draws): SendState 0.92 % self, the
  copies and other memmoves 0.94 %, Draw itself 0.69 % (with the hot draws' scalar index scan), Header 0.59 %, Same
  0.21 %: several small pieces, none worth a series alone. The rest is the game's code, flat as before (0x23BFC6
  3.02 %, the skinning loop 2.95 %, 0x1B3C70 2.59 %, the particle set-up 2.55 %, ...).
- **Decision:** before more of these, a map of the target itself: the heaviest levels of the PC sweep (by their game
  work) run on the console at stock with the frame rate free (none.toml: the halves show each level's real ms a
  frame even where it holds 60), on 0.1.36. Docks B-1 is the known worst; this says which others miss 16.7 ms.
- **The level map at stock on 0.1.36** (handheld, 1020 MHz, the frame rate free, steady play after the opening
  pages, no input; each run's in-run halves, 0 errors in every run):

| Level | Run | ms a frame | 60 fps |
| --- | --- | --- | --- |
| The Docks B-2 (`p2_l2b-2`) | LM1 | **19.51** | no |
| The Docks B-1 (`p2_l2b-1`) | Y39/Y40 | **18.25-18.38** | no |
| Rooftops and Alleys-1 (`p1_l4-1`) | LM2 | 16.67 (one early half 18.14) | yes |
| The Asgard Building B-2 (`p3_l5b-2`) | LM3 | 16.67 | yes |
| The Aesir Corp HQ-1 (`p3_l6-1`) | LM4 | 16.67 | yes |
| The Tenements A-1 (`p1_l3-1`) | LM5 | 16.67 | yes |
| The Manor-1 (`p2_l4-1`) | LM6 | 16.67 | yes |
| The Hotel A-1 (`p1_l2-1`) | LM7 | 16.67 (one early half 16.85) | yes |
| Nicole Horne's Penthouse-1 (`p3_l7-1`) | LM8 | 16.67 | yes |
| The Military Bunker-1 (`p3_l3-1`) | LV1 (0.1.33) | 16.67 | yes |
| Subway Station B-3 (`p1_l1b-3`), Hotel II-1 (`p2_l1-1`) | X5-X10 | 60.0 in every window | yes |

  The PC sweep's game work does not predict the console here: Docks B-1 was 3.1 ms on the PC against 4.2 for the
  Military Bunker, which holds 60 on the console. What the Docks have that the others lack shows in their profile:
  the particle natives (set-up, step, ray test, bounds: 7-9 % of the thread together), the rain. **Decision:** the
  Docks levels are the target now; next a survey of the Docks A levels and a profile of Docks B-2. Docks A-1
  (`p2_l2a-1`, LM9): 16.67 in every half, 60 fps: only the Docks B section misses.

## Docks B-2's extra time; 0x13AB90's search (series a29; 2026-11-30 from 06:50)

- **Profile P7, Docks B-2** (`prof_280.bin`, BH_vsnap's ELF, 0 errors) against P6 (Docks B-1), each function's share
  times its level's frame time: B-2's extra 1.2 ms is not the particles; it is a group of the game's functions near
  0x13A000 (0x13AB90 +0.44 ms, 0x138CA0 +0.35, 0x13E150 +0.22, which hardly runs in B-1), the per-object ones near
  0xCD000 (0xCD040 +0.23, 0xCD340 +0.19, 0xCC280 +0.17) and the scene's (0x2F0270, 0x2EFC30 +0.16-0.17), with more
  draws to hand over (SendState and Header +0.28): more objects of that kind in view.
- **0x13AB90's search** (its samples' hot loop, host 0xadb28-0xadbd8: **0.229 ms a frame in B-2, none in B-1**): for
  each record of the current object (an owner's vector of object pointers at +0x618, the current index at +0x624, each
  object's records [+0x64, +0x68) in the owner's array of 0x38-byte records at +0x634), the game scans every record of
  every later object for the same key (the record's first dword) and leaves byte [esp+0x18] 1 when there is none,
  re-reading the vector and the range's end at every step. 0x138CA0's samples are spread thin (its top instruction
  3.9 %): no target.
- **The change (my decision):** a `[[hook]]` at 0x13B19B (where each record's search starts) with `on_true` going to
  0x13B2C4 (where the loop exits), `MpLastUseSearch` (src/game/mp.cpp): the same reads in one tight pass, then the byte
  and the registers as the loop leaves them (edi, eax, edx, ebp, the flags of its last `cmp edi, eax`); it falls back to
  the loop for a null or malformed vector. The search only reads, so nothing else differs. With test_shadow it lets the
  loop run and a second hook at 0x13B2C4 (`MpLastUseCheck`) compares what the loop left with the native's.
  ab_target "lastuse" runs the loop in B halves. (0x13AB90 keeps no callee-saved register in locals, so the hook costs
  it nothing there.)
- **Checks (BI_lastuse d5e8c499):** PC, Docks B-2 with test_shadow: **2.4 million searches compared, 0 differ**, 0
  errors; console SL1, Docks B-2 with test_shadow: **over 1 million compared, 0 differ**, 0 errors. **In-run A/B
  (LA1, lastuse.toml, Docks B-2):** A (native) 19.39-19.40, B (the loop) 19.45-19.47 ms: **0.065 ms**, every A half
  under every B half. Less than the loop's 0.23 ms of samples: the native makes the same reads, which are most of the
  cost. Kept on (my decision), to ship with the next change, as the two-deep prefetch was.

## The header and use caches; the hot list from Docks B-2 (series a30; 2026-11-30 from 07:25)

- **Header()** in P7 (Docks B-2, 1.18 % of the thread): most of its samples on its 64-entry recent cache's miss test
  (8.7 %) and the `std::unordered_map` lookup behind it (the bucket's load after the modulo's `udiv`, 10.6 %); `Use()`
  has the same 64-entry cache over its map. Both now 512 entries (render_thread.cpp; the maps are never erased, so their
  elements stay put: a cache only). PC Docks B-2 with the checks: 0 errors, 1.1 million state sends checked, 0 without
  their mark. **In-run A/B (HC1, hcache.toml, Docks B-2, BJ_hcache 958a6acb):** A (512) 19.28-19.29, B (64) 19.32-19.33
  ms: **0.04 ms**, every A half under every B half, 0 errors. Kept on.
- **The hot list** came from P3 and P2 (Docks B-1): 83 functions sampled in P7 (Docks B-2) were not in it, 1.56 % of
  the thread there (0x13E150 alone 1.11 %). Rebuilt from P2-P7, each profile against its own build's ELF.
- **The bundle** (the search hook, the 512-entry caches and the hot list of 1,477 functions; BK_bundle 2d697eea).
  **Release ABBA in Docks B-2 (a31, against 0.1.36 b3f2ebe4):** Y42 0.1.36 19.537, Y43 BK 19.336, Y44 BK 19.246, Y45
  0.1.36 19.489 ms, 0 errors: **19.291 against 19.513 ms, 0.22 ms less (1.1 %)**, both BK runs under both controls.
  The two in-run gains add to 0.105 ms, so the wider hot list likely brought about 0.12 ms in B-2.
- **Checks of BK_bundle (2d697eea):** Subway Station B-3 (X11) 40 of 40 frame windows at 60.0 fps, 0 errors, the usual
  load stalls; Resume Game without developer mode (V13) loaded the Subway autosave X11 wrote, 0 errors. **Shipped as
  0.1.37** (my decision).

## Plain hooks in register-local functions; 0x13E150's cast walk (series a32; 2026-11-30 from 08:40)

- **0x13E150** (1.11 % of the thread in Docks B-2, P7; 0.22 ms a frame, almost nothing in B-1): an outer loop over
  cells, each giving a list (0x2EFDD0, the same list type 0x23BFC6 walks: next at +0, object at +8); for every node
  the object is cast (0x2C7140, the cast native) and most casts fail, so the walk is a chain of misses: 43 % of its
  samples on the node's load, 32 % on the object's vtable word.
- **The recompiler (my decision):** a hook used to exclude its whole function from csr_locals (hooks read the
  context). A plain (void) hook now does not: before it the function's registers are written back (as before, at the
  `X86_SAVE_FLAGS();` the hook line starts with), and after it they are read back and the context's copies of the
  callee-saved four set to the caller's again (the `/*VRL*/` marker now gets the helpers' `rl` as well as `rlv`), the
  same wrap a runtime helper gets. Hooks with an exit (on_true / on_false) still exclude, since they may leave the
  function without its epilogue (`XBE_CSR_NO_HOOKS=1` excludes all, as before). 14,916 functions (14,913).
- **MpPrefetchCastList**, a plain hook at 0x13E1C0 (the walk's head; 0x13E150 keeps its four registers in locals with
  it): the next node's line prefetched, and from that node (prefetched a pass before) the node after it and the next
  object's first line. Reads and prefetches only. ab_target "pfcast" does nothing in B halves.
- **Checks of BL_pfcast (60c04390) on the PC:** the poison run over five levels 0 reports, 0 errors, no crash; Docks
  B-2 0 errors at 60 fps. **Console in-run A/B (PF1) not run:** the card was prepared (BL_pfcast, pfcast.toml,
  developer file on), the launch was then not permitted in this session, and the card was restored (0.1.37's NRO and
  settings, developer file .off). The hook stays in, and the A/B is the first run of the next console series. Not
  shipped: 0.1.37 is the release.

## Where the game thread's time goes, by x86 instruction (2026-11-30, from P7; no console runs)

- **`tools/prof_x86.py`** (new): each console sample in recompiled code mapped through the ELF's line table (the
  console builds carry `.debug_line`) to the generated line, and from it to the x86 instruction whose comment heads that
  stretch; a sample counts only when that x86 address lies in the function the line belongs to, since the sources move
  a little between builds. Samples under a call line whose innermost location is another source (a native inlined at
  the call site) are counted apart.
- **P7 (Docks B-2, BH_vsnap's ELF), the game thread:** 276,071 samples, 80.4 % in recompiled code, 89 % of those
  mapped. By class, as a share of the mapped samples:

  | class | share |
  |---|---|
  | loads from game memory (not the stack) | 21.6 % |
  | natives inlined at their call sites | 17.0 % (the vector helpers 0x11630-0x12190 9.5 %, 0xE3390/0xE3300 3.7 %, the cast 1.65 %, find 0.55 %) |
  | call lines (write-back, return address, call, read-back) | 13.6 %, spread over thousands of sites (the top one 0.31 %) |
  | x87 | 11.2 % |
  | push and pop | 10.0 % |
  | ret | 6.0 % |
  | the stack's slots (`[esp+n]`, `[ebp+n]` loads, stores, ALU, lea) | 7.1 % |
  | register ALU, compares, jumps, other | 13 % |

- **What it says (my reading):** the game thread is memory-bound and call-bound, not spread over slow instructions.
  The hottest single x86 instruction (2.0 %) is 0x21950's getter `mov eax, [ecx+8]`, inlined into 0xCC280, a
  recursive walk over a node tree (child at +8, next sibling at +0xF8, the flags at +0xEC it sets): 47 % of 0xCC280's
  host samples are the flags' load, a cache miss per node. 0xCD040's hot loop (a plane test per mask bit) is already
  float arithmetic in host code; a native would only drop its status-word and x87-slot stores (about 0.05 ms): not a
  target. 0x138CA0 stays no target (spread thin).
- **Decisions (mine):**
  - Promoting the stack's slots to host locals is **not worth its risk**: at most 7 % of the thread, and the
    stores of arguments and the frames of functions with exception records would stay.
  - The **call path** (call lines, push/pop, ret: about 30 % of the mapped samples) is the broad target. On a call,
    the caller stores eax/ecx/edx/esp to the context and the return address to the guest stack. The callee then
    reloads them, saves its host registers, and stores them back at its ret, and the caller reloads them. The
    candidate: a second entry for each recompiled function taking and returning the four in host registers (a
    16-byte struct comes back in x0/x1), used by direct calls between recompiled functions. The context entry stays
    for indirect calls, the runtime, hooks and natives, and functions a native replaces keep the context call. It is
    a large recompiler change: it gets the poison checks on the PC and a console ABBA before it ships.
  - The tree walk 0xCC280 (1.94 % of the thread): a plain hook at its loop head that prefetches the next sibling's
    two lines. This only helps where nodes have children, since a list of leaves is a chase prefetching can't get
    ahead of. A PC count of the tree's shape comes first.
- **Console runs queued** (none ran in this session: the launch was not permitted): PF1, the in-run A/B of "pfcast" in
  Docks B-2 on BL_pfcast (60c04390; settings pfcast.toml 3311212c), then, if it gains, the release ABBA against
  0.1.37 (2d697eea).

## Series a32 on the console (2026-11-30 from 11:10, the user's go-ahead)

- **PF1, in-run A/B of "pfcast" in Docks B-2** (BL_pfcast 60c04390, `mp_290.log`, 0 errors): A (the prefetch)
  19.28 / 19.28 / 19.29 / 19.28, B (none) 19.38 / 19.39 / 19.39 / 19.39 ms: **A 19.282, B 19.387 ms, 0.105 ms
  less** in every pair. On to the release ABBA (Y46 0.1.37, Y47 and Y48 BL, Y49 0.1.37; none.toml 4e979130).

## Register calls: eax/ecx/edx/esp passed in host registers (series a33; 2026-11-30 from 12:00)

- **Why:** the survey above puts about 30 % of the game thread's recompiled samples on calls, pushes and rets, two
  thirds of them on stores. Under vol_locals a direct call still stores the four to the context. The callee loads
  them, stores them back at its ret, and the caller reloads them.
- **`[xbe] reg_calls`** (recompiler and runtime/cpu/x86_ops.h, my decision; `XBE_REG_CALLS=0/1` overrides it). Every
  function but the inlined and traced ones is emitted as a body taking the four as arguments and returning them (a
  16-byte struct: x0 and x1 on AArch64), plus three entries:

  | entry | what it is | who calls it |
  |---|---|---|
  | `__body__sub_X` | the body itself, never replaced | the two entries below |
  | `__reg__sub_X` | weak, forwards to the body | direct calls |
  | `__imp__sub_X` | the context entry: the four from the context, the body, back to the context | `sub_X`, natives' slow paths |
  | `sub_X` | weak, calls `__imp__sub_X`, as before | indirect calls, the runtime, hooks, natives |

  - A direct call site is now `X86_LPUSH32(return address); X86_RCALL(sub_T)`, with no context traffic. The csr
    check's PRE/POST markers stay.
  - A body's ret returns its locals. Its other returns follow a transfer through the context (a tail call, a jump
    to an import or through a pointer, a catch's continuation) and return the context's four.
  - An exception frame's entry esp comes from the argument.
- **Host definitions are never bypassed:** `X86_FUNC` (which every native and every HLE macro goes through) now also
  defines a strong, always-inline `__reg__sub_X`. It hands the four to the host function through the context, so the
  linker picks it over the generated weak one, and a native is inlined at the call site as before. No list to keep.
  `X86_GEN_FUNC` is the old `X86_FUNC` for the generated code's own entries.
- **The context stays exact** wherever anything else can read it (written back before every call through the
  context, helper, hook, trap and tail transfer, as under vol_locals). The one exception: between a direct call and
  its callee's return the context's four are stale, and only the callee runs there. The PC test build with
  `XBE_LCS_POISON=1` poisons them at every body's entry (`X86_REG_POISON`), so a body that read them would compute
  with garbage.
- **Generated:** 38,435 functions with the register entry, 110,442 direct call sites using it. Only the 25 inlined
  functions read the context's four at entry; 7,715 exception frames take esp from the argument. GCC specialises many
  bodies (`.isra`). The recursive tree walk 0xCC280 keeps no context access around its call: one store of the return
  address, and the result unpacked from x0/x1. The NRO is 28,772,258 bytes (BL 27,969,442: the entries).
- **PC checks (the register-call build):**
  - The five levels with poison (`lcs_novsync.ps1`): 0 csr reports, 0 errors, 0 crashes.
  - Docks B-2 with test_shadow (`lcs_b2.ps1`, mp_264): 0 errors, 60 fps, 2.4 million searches 0 differ, every native's
    shadow 0 differ.
  - The natives' call counts match BL's runs within run-to-run spread (the cast 15.55 M against 15.54 and 15.56 M; find
    5.338 M against 5.335 and 5.342 M), so no direct call goes past them.
- **The release ABBA of a32 (BL_pfcast 60c04390 against 0.1.37, Docks B-2):**

  | run | build | ms a frame |
  |---|---|---|
  | Y46 | 0.1.37 | 19.326 |
  | Y47 | BL | 19.240 |
  | Y48 | BL | 19.274 |
  | Y49 | 0.1.37 | 19.213 |

  BL 19.257 against 19.270 ms, 0.013 ms. The control drifted 0.11 ms between its two runs, more than the prefetch's
  in-run 0.105 ms, so this ABBA neither confirms nor refutes the in-run gain. Not shipped on its own: BM below
  contains it.
- **The release ABBA of BM_rc** (a227de14: BL's code with reg_calls; Docks B-2, order M K K M, 0 errors in every log):

  | run | build | ms a frame |
  |---|---|---|
  | Y50 | BM | 18.123 |
  | Y51 | 0.1.37 | 19.347 |
  | Y52 | 0.1.37 | 19.369 |
  | Y53 | BM | 18.050 |

  **BM 18.087 against 19.358 ms: 1.27 ms less (6.6 %)**, the largest single gain of the port so far. The calls were
  the cost: this removes no work but the context traffic around 110,000 call sites. game.toml now sets
  `reg_calls = true`; regenerating from it gives the measured build's 68 generated files byte for byte.
- **Checks of BM_rc (a227de14):**
  - Docks B-1 (X12, mp_299): **17.29 ms a frame** in every half (0.1.37's runs: 18.2-18.3), 0 errors. It is 0.62 ms
    from 16.67.
  - Hotel II-1 (X13, mp_300): 16.67 in every half, 39 of 39 frame windows of play at 60.0 fps, 0 errors. The 40th is
    the usual window behind the HOME press at the run's end (17.6 s; X12 and X11 show the same there).
  - Resume Game without developer mode (V14, mp_301, the shipped settings 5b0b86d9): the menu, then the Hotel II-1
    autosave X13 wrote, in play; no line at the right edge; 0 errors.
- **Shipped as 0.1.38** (my decision): the package built from build/mp-rc-lto (the measured NRO).

## After 0.1.38: profile P8; register indirect calls and tail transfers (series a34; 2026-11-30 from 14:05)

- **P8, Docks B-1 on 0.1.38** (`prof_302.bin`, BM_rc's ELF, 0 errors), still flat: 0x23BFC6's object walk 3.2 %,
  the skinning loop 3.0 %, the particle set-up native 2.7 %, 0x1B3C70 2.5 %. By x86 instruction (`prof_x86.py`,
  87 % of the recompiled samples mapped; P7 was another level on 0.1.37, so the comparison is rough):

  | class | P8 (0.1.38, B-1) | P7 (0.1.37, B-2) |
  |---|---|---|
  | natives inlined at their call sites | 25.6 % | 17.0 % |
  | loads from game memory | 17.9 % | 21.6 % |
  | x87 | 13.8 % | 11.2 % |
  | push and pop | 9.0 % | 10.0 % |
  | call lines | 7.4 % (direct 4.2, indirect 3.2) | 13.6 % |
  | ret | 3.1 % | 6.0 % |

  The register calls halved the call and ret lines. What is left there is mostly the indirect calls, and the stores of
  the return address and of pushed arguments. The natives' sites: the half-float load 0xE3390 4.4 % in all, the
  4x3 matrix copies 0x11990 2.6 % and 0x12190 2.6 % (single sites up to 0.7 %: 0x14586, 0x234CB3, 0x23C027,
  0x233CB7).
- **`[xbe] reg_icalls`** (my decision; `XBE_REG_ICALLS=0/1`; with reg_calls):
  - **Indirect calls:** a body's indirect calls go through `x86_icall_reg` (runtime/cpu/dispatch.cpp) with the four
    in host registers. The per-thread target cache now holds the register entry (`rf`) next to the context entry.
    `x86_icall` clears `rf` whenever it fills a slot, so a slot never pairs one target with another's entry. On a
    miss the entry is found by binary search in `X86RegMappings` (38,435 entries the generator emits sorted by
    address), not in a second address-indexed table: that would have been one pointer per byte of the code range
    again. A catch continuation, a kernel or host thunk, or a function without a register entry goes through the
    context and `x86_icall` as before.
  - **Tail transfers:** a tail transfer from one register entry to another returns the callee's register entry
    (`X86_RTAIL`) after writing the flags and the callee-saved locals to the context, as any transfer does. A tail
    inside an exception frame's try stays inside it.
  - 6,950 indirect call sites and 15,108 tail transfers converted.
- **PC checks (the reg_icalls build):** the five levels with poison 0 reports, 0 errors, 0 crashes.
- **BN_ri (42bf3cac), not run on the console:** its NRO was 32.2 MB, 3.4 MB more than 0.1.38 (text 1.7 MB more).
  - The table listed every register entry, so it took each one's address. 38,430 forwarders became real functions
    (1.0 MB), and 9,563 bodies the inliner had placed in all their callers needed a standalone copy as well (5.6 MB,
    partly offset elsewhere).
  - At 0.9 MB of hot code, growth like that risks the gain (0.1.31's placement measured how much the instruction side
    costs here).
- **The narrowed form (BO_ri2):**
  - The sites in the measured [icall] table (the hottest indirect calls, 2,000 or more a minute) were still calling
    their usual targets through the context. They now call them through their register entries, and the rest of
    each such site goes through `x86_icall_reg`. 637 predicted sites, 7,587 indirect sites in all.
  - `X86RegMappings` lists only those measured targets: 269 entries. An indirect call to anything else goes through
    the context, as before.
  - The NRO is 28,747,682 bytes, 24 KB less than 0.1.38 (text 74 KB less).
  - PC: the five levels with poison 0 reports, 0 errors, 0 crashes.
- **The release ABBA of BO_ri2** (1a504dce against 0.1.38 a227de14, Docks B-2, order O M M O, 0 errors in every log):

  | run | build | ms a frame |
  |---|---|---|
  | Y55 | BO | 17.931 |
  | Y56 | 0.1.38 | 18.033 |
  | Y57 | 0.1.38 | 18.061 |
  | Y58 | BO | 17.953 |

  **BO 17.942 against 18.047 ms: 0.105 ms less (0.6 %).** Y58 counts halves 10-12 only. Half 8 held one 1.3 s
  frame: the card took 1,303 ms to read 9 KB of `docks_loading_area.wav` on the game thread. That is the card's
  latency, not this code; the other halves read 17.94-17.95.
- **Checks of BO_ri2:**
  - Docks B-1 (X14, mp_307): **17.17 ms** in every half (0.1.38: 17.29), 0 errors: 0.50 ms from 16.67.
  - Docks A-1 (X15, mp_308): 16.67 in every half, 53 of 53 frame windows after the load at 60.0 fps, 0 errors.
  - Resume Game without developer mode (V15, mp_309, the shipped settings): the Docks A-1 autosave in play, no line
    at the right edge, 0 errors.
- game.toml sets `reg_icalls = true`; regenerating from it gives BO's 68 generated files byte for byte. **Shipped as
  0.1.39** (my decision).
- **Noted for later:** the music and sound files are read on the game thread, so a slow card read is a hitch the
  player sees (1.3 s here; 125 ms in Hotel II-1 under 0.1.30). It does not touch the frame-time target, but a
  locked 60 needs those reads off the frame's path.

## Natives B: the half-float load's register entry, the copies' dead stack (series a36; 2026-11-30 from 16:00)

- **Where P8's native time goes** (`prof_lines.py`: samples by their innermost source line; Docks B-1 on 0.1.38):
  - 0xE3390, the half-float load: the 16-bit load itself 0.94 % of the thread (a cache miss on particle data); its
    entry's dispatch 0.86 %; its writes of eax/edx and the x87 slot about 0.8 %.
  - The matrix copies 0x11990/0x12190: the 48-byte copies 1.2 %, their overlap checks (`Apart`, `Clear`) 0.9 %. On
    top of that, 10 to 12 stores of the dead stack each.
- **The changes** (my decision; ab_target "natb" runs the old paths in B halves):
  - **`__reg__sub_000E3390`**, a register entry written next to the native (`X86_FUNC_OWNREG`: a host definition
    that brings its own, so `X86_FUNC` adds no forwarder). It does NE3390h's work with eax/ecx/edx/esp returned in
    registers; the pushed float still goes to the x87 slot, where the caller reads it. Exponent 31, the natives' slow
    dispatch and the B halves go through `RegH16Slow`, out of line. With that path inlined at every call site
    (BP_natb) the NRO grew 455 KB.
    - Under the shadow check the slow path compares the values the register entry would return with what the
      context entry leaves (`g_regh_calls`/`g_regh_diffs`).
  - **The copies' dead stack:** N11990, N11A80 and N12190 leave every slot below the esp they return with
    unwritten, as the 2026-11-27 decision allows. Not under the shadow check (it compares that window), so its exact
    comparison stays valid.
  - **25 more hot functions:** the ones P8 found running that the list lacked (now 1,502).
- **PC checks of BQ_natb2 (7f1f5005, the slow path out of line):**
  - Docks B-2 with test_shadow: the register entry 147.4 million calls compared, 0 differ; every native's shadow 0
    differ; 0 errors; 60 fps.
  - The earlier form, the same logic: the five levels with poison 0 reports, 0 errors, 0 crashes.
  - The NRO is 28,727,202 bytes (0.1.39: 28,747,682).
- **In-run A/B NB1, Docks B-1** (mp_314, 0 errors): A 16.69 / 16.69 / 16.71 / 16.72, B 17.68 / 17.68 / 17.67 / 17.67:
  **A 16.703, B 17.675 ms**.
  - The B halves run slower than 0.1.39 (X14: 17.17): the out-of-line context path costs more than 0.1.39's inlined
    one. So the in-run difference overstates the gain over 0.1.39.
  - The A halves sit at the 60 cap (a level that holds 60 reads 16.67).
  - Against X14 (another session) the gain is about 0.47 ms: Docks B-1 at 60. The release ABBA runs in Docks B-2,
    which stays above the cap.
- **The release ABBA of BQ_natb2** (7f1f5005 against 0.1.39 1a504dce, Docks B-2, order Q O O Q, 0 errors in every
  log):

  | run | build | ms a frame |
  |---|---|---|
  | Y59 | BQ | 17.561 |
  | Y60 | 0.1.39 | 17.987 |
  | Y61 | 0.1.39 | 17.919 |
  | Y62 | BQ | 17.532 |

  **BQ 17.547 against 17.953 ms: 0.41 ms less (2.3 %).** About four times my estimate: the half-float load runs
  roughly a million times a second here (the PC's shadow counts), so the context traffic its entry dropped was on the
  path of every call.
- **Checks of BQ_natb2:**
  - Docks B-1 (X16, mp_319): **16.82 ms** in every half (59.4-59.5 fps; 0.1.39: 17.17), 0 errors. It is 0.15 ms
    from 60; NB1's A halves (16.70) ran a little faster than this whole run.
  - Subway Station B-3 (X17, mp_320): 16.67 in every half, 53 of 53 frame windows at 60.0 fps, 0 errors.
  - Resume Game without developer mode (V16, mp_321, the shipped settings): the Subway B-3 autosave in play, no line
    at the right edge, 0 errors.
- **Shipped as 0.1.40** (my decision): the package from build/mp-rc-lto (the measured NRO).

## The level map at stock on 0.1.39 and 0.1.40 (series a35; 2026-11-30 from 16:15)

- Handheld, 1020 MHz, none.toml (the frame rate free up to 60), steady play after the opening pages with no input;
  the same levels as 0.1.36's map (series a28), so that the register calls' change of every function's calls was run
  through each part of the game. The runs began on 0.1.39 and went on with 0.1.40 once it shipped. 0 errors in every
  run:

| Level | Run | Build | ms a frame | 60 fps |
| --- | --- | --- | --- | --- |
| The Docks B-2 (`p2_l2b-2`) | Y59/Y62 | 0.1.40 | **17.55** | no |
| The Docks B-1 (`p2_l2b-1`) | X16 | 0.1.40 | **16.82** (59.4-59.5 fps) | 0.15 ms short |
| The Docks A-1 (`p2_l2a-1`) | X15 | 0.1.39 | 16.67, 53 of 53 windows at 60 | yes |
| Rooftops and Alleys-1 (`p1_l4-1`) | LM10 | 0.1.39 | 16.67 after two heavy opening halves (19.04, 17.24) | yes, after the opening |
| The Asgard Building B-2 (`p3_l5b-2`) | LM11 | 0.1.39 | 16.67 | yes |
| The Aesir Corp HQ-1 (`p3_l6-1`) | LM12 | 0.1.39 | 16.67 | yes |
| The Tenements A-1 (`p1_l3-1`) | LM13 | 0.1.39 | 16.67 (one half 17.49: a 0.9 s card read) | yes |
| The Manor-1 (`p2_l4-1`) | LM14 | 0.1.40 | 16.67 (the first half 16.71) | yes |
| The Hotel A-1 (`p1_l2-1`) | LM15 | 0.1.40 | 16.67 (one half 16.89) | yes |
| Nicole Horne's Penthouse-1 (`p3_l7-1`) | LM16 | 0.1.40 | 16.67 | yes |
| The Military Bunker-1 (`p3_l3-1`) | LM17 | 0.1.40 | 16.67 | yes |
| Subway Station B-3 (`p1_l1b-3`) | X17 | 0.1.40 | 16.67, 53 of 53 windows at 60 | yes |
| The Hotel II-1 (`p2_l1-1`) | LM19 | 0.1.40 | 16.67 | yes |

- **Rooftops-1's opening:** two halves at 19.04 and 17.24 ms with many slow frames (the worst 348 ms), not one stall.
  0.1.36 had one early half at 18.14 there: the level's opening stretch is the second heaviest place found, after the
  Docks B section.
- **The two card stalls** (Tenements A-1, 891 ms on `fire_large.wav`; Docks B-2 in Y58, 1,303 ms on
  `docks_loading_area.wav`): the game's sound files read on its main thread waiting on the card. Not the test
  tooling: Y58's mid-run screenshot was some 40 s before its stall.
- **Where 60 stands, handheld at stock:** every level tried holds it in steady play but the Docks B section (B-1
  0.15 ms short, B-2 0.88 ms) and Rooftops-1's opening.
- **Profile P9, Docks B-2 on 0.1.40** (`prof_327.bin`, BQ_natb2's ELF, 0 errors), the game thread, still flat:
  - The skinning loop 2.57 %, `SendState` (the hand-over to the render thread) 2.03 %, 0x138CA0 2.01 %, 0xCD040 1.88 %.
  - Then the ray test native 1.86 %, 0x2F0270 1.81 %, 0xCD340 1.80 %, the bounds native 1.78 %, 0xCC280's tree walk
    1.72 %, 0x1B3C70 1.61 %, 0x23BFC6 1.59 %, 0x13AB90 1.57 %.
  - The next targets for the Docks B section come from this profile.

## Natives C: register entries for the ten busiest natives (series a37; 2026-11-30 from 18:30)

- **Why:** the half-float load's register entry gave most of 0.1.40's 0.41 ms. The PC run's shadow counts rank the
  natives by calls in 150 s of Docks B-2: 0x11860 134 M, 0xE3300 113 M, 0x11891 109 M, 0x11630 98 M, 0x118C0 89 M,
  0x11770 66 M, 0x117E0 58 M, 0x11990 54 M, 0x11A80 23 M, 0x12190 21 M (0xE3390 147 M, done).
- **The change** (my decision; ab_target "natb" runs the context entries in B halves, with 0xE3390's):
  - Those ten natives are templates over the context type (`template <class C> ... N11860(C& ctx, ...)`), so the
    same code runs on the real context or on `RegCtx`.
  - `RegCtx` holds eax/ecx/edx/esp as plain values, and refers to the real context for what else they touch: the
    callee-saved four, the flags, the direction flag, the FPU control word.
  - Their fallbacks to the original (the copies, when the matrices overlap the stack) go through `CallOrig`, which
    syncs the four with the context around the call.
  - `NATIVE_REG` writes each one's `__reg__` entry: `RegRun` runs the `RegCtx` instantiation in place. Otherwise it
    calls `RegRunSlow` out of line, which goes through the context entry, or under the shadow check compares the
    `RegCtx` instantiation itself with the original (`RegViaCtx`: it run on the context's four).
- **PC checks:**
  - Docks B-2 with test_shadow (mp_282, 0 errors, 60 fps): every one compared through its `RegCtx` instantiation,
    0 differ:

    | native | calls compared |
    |---|---|
    | 0x11860 | 150.1 M |
    | 0xE3300 | 125.8 M |
    | 0x11891 | 122.2 M |
    | 0x11630 | 109.7 M |
    | 0x118C0 | 99.2 M |
    | 0x11770 | 74.0 M |
    | 0x117E0 | 64.6 M |
    | 0x11990 | 60.5 M |
    | 0x11A80 | 26.0 M |
    | 0x12190 | 24.0 M |

  - The five levels with poison: 0 reports, 0 errors, 0 crashes.
- **The release ABBA of BR_natc** (c823e33e, 28,755,874 bytes, against 0.1.40 7f1f5005; Docks B-2, order R Q Q R, 0
  errors in every log):

  | run | build | ms a frame |
  |---|---|---|
  | Y63 | BR | 17.335 |
  | Y64 | 0.1.40 | 17.544 |
  | Y65 | 0.1.40 | 17.524 |
  | Y66 | BR | 17.370 |

  **BR 17.353 against 17.534 ms: 0.18 ms less (1.0 %).**
- **Checks of BR_natc** (the user: ship if Docks B-1 reads above 59 fps):
  - **Docks B-1 (X18, mp_332): 60 fps.** 16.67 in 7 of 8 halves (one 16.72); 53 of 54 frame windows at 60.0-60.1.
    The one window at 58.8 held a single 128 ms frame: the card took 111 ms to read 9 KB of `docks_loading_area.wav`
    (the file of Y58's 1.3 s stall). 0 errors.
  - Subway Station B-3 (X19, mp_333): 16.67 in every half, 53 of 53 windows at 60.0, 0 errors.
  - Resume Game without developer mode (V17, mp_334, the shipped settings): the Subway B-3 autosave in play, no line
    at the right edge, 0 errors.
- **Shipped as 0.1.41** (the user's condition met, my decision): the package from build/mp-rc-lto (the measured NRO).
- **Where 60 stands, handheld at stock, on 0.1.41:** every level tried holds it in steady play but Docks B-2
  (17.35 ms, about 57.6 fps) and Rooftops-1's opening stretch. The other thing a player sees is the card stalls on
  sound files read on the game thread.

## The card stalls: the streamed files read whole into memory (series a38; 2026-11-30 from 20:55, the user's request)

- **What the logs show** (45 console runs on 2026-11-30, about 5 minutes of play each; `files: slow read` lines, the
  runtime's log of any transfer over 8 ms):
  - Reads during play of 50 ms or more: 18. Of those, 4 took 0.8-1.3 s (in 3 runs), 7 took 100-160 ms, 7 took 50-100 ms.
  - 14 of the 18 were `D:\data\database\music\noise\Docks_loading_area.wav`, the Docks' 3 MB ambience, read 9,216
    bytes at a time while it plays. The other 4 were sounds the game copied to Z: and streams back (Tenements A-1's
    fire and electric hum, Manor-1's dripping water).
  - In steady play (after 200 s) the reads of 20 ms or more were 11 on D: (music) and 4 on Z:; the writes, one
    autosave on U:. The game's copies to Z: happen at the level's load (up to 180 ms each, while it loads).
  - Each such read stops the title's thread, so the picture stops with it. The 32 KB stream buffer (series a29) cut
    the number of card reads but not the card's own pauses.
- **What the game opens:** all 30 music tracks (154 MB) at boot, about 52 s in, kept open all session; then, at each
  level's load, about 290 sounds copied from the disc to Z: and opened from there (5-6 MB, none over 210 KB).
- **The change** (my decision; `files_in_memory = true` in the settings, false reads from the card as before):
  - The runtime (`kernel/files.cpp`, `SetInMemoryFilter`) reads a file whole into memory when the title opens it
    with no write access (by the access it asks for, so the PC takes the same path as the Switch), if the game's
    filter takes its path and it is at most 32 MB. Reads on that handle are served from memory.
  - The filter (`src/game/mp.cpp`, `FilesInMemory`): `D:\data\database\music\` and `Z:\data\database\sounds\`.
  - Handles open on the same file share one copy (`std::weak_ptr` by host path). Opening the file to write, cutting,
    renaming or deleting it drops the kept copy, so a later open reads it again.
  - The file's handle stays open for its size and the rest. Nothing is read on another thread: the work moves to
    the open (boot and the level loads), where the title already waits on the card.
  - The cost: about 154 MB of the console's 2.5 GB headroom (the heap reaches about 680 MB of 3,189), and a longer
    boot by the time the card takes to read 154 MB.
  - `XBE_MEM_VERIFY=1` (a test aid) reads every served block from the file again and compares it with what the
    title got.
- **PC checks:**
  - The five levels with poison and `XBE_MEM_VERIFY=1`: 0 reports, 0 errors, 0 crashes, no read over 8 ms during
    play, no block that differed.
  - With `MP_FILE_TRACE` on the Aesir level (`p3_l5-3`): every one of the 198 sound and music reads after the level
    loaded came from memory (music on D:, copied sounds on Z:). The 503 reads from the file were all at boot and in
    the load: the menu sounds, and the disc's sounds being copied to Z:. 485 served blocks compared, 0 differ.
  - A first diagnostic showed which Z: opens are refused: the game's copies, which create the file write-only (access
    40100000, overwrite-if). Their read-back opens are kept.
- **Console (BS_mem e2ed5313, handheld, 0 errors in every run):**
  - **Docks B-2 (FM1, mp_335): no read over 8 ms during play and no frame over 40 ms**, over 1,000 reads served from
    memory. The Docks track stalled in nearly every Docks B-2 run of the day before this. 17.19 ms a frame in every
    half (0.1.41 measured 17.35 the same evening; one run, not an ABBA). The music read into memory at boot: 127 MB in
    3.1 s; the main menu at 88 s (82-85 before).
  - **Tenements A-1 (FM3, mp_336): the card-read freezes are gone** (0.1.41's run of the level, LM13, had 964 and
    900 ms). Two small reads of about 10 ms at the level start; over 3,000 reads served from memory. 16.67 ms a frame
    after the first half (17.04), 52 of 55 windows at 60. Two long frames remain, both in 0.1.41's run too, neither a
    card read:
    - a 315 ms frame on the render thread as the renderer's shader programs went from 28 to 35 (an effect seen for
      the first time; LM13: 360 and 200 ms);
    - a 265 ms frame on the title's thread at the checkpoint autosave (the save's signature and writes).
  - Resume Game without developer mode (V18, mp_337, the shipped settings): the Tenements A-1 autosave in play, no
    line at the right edge, 0 errors.
- **Shipped as 0.1.42** (my decision, at the user's request to fix the freezes): the package from build/mp-rc-lto.
- **Left, each a separate item:** the first-use shader builds (about 0.3 s, once per effect per session) and the
  autosave's 0.25 s.

## Handheld at 60 with 1224 MHz; Horizon-OC holds 1020 (series a39; 2026-11-30 from 22:30)

- **The user's decision** ("Yes, lift handheld to 60 and use 1224"): the shipped settings (`package/MPayne-nx.toml`
  and `_play.toml`) now cap handheld at 60 (was 30). Docks B-1, Docks B-2 and Rooftops and Alleys-1 run at 1224 MHz
  while loaded (`cpu_clock_levels`, `cpu_clock_level_mhz`). 1224 is the next official step above the system's 1020 in
  Nintendo's own table, which ends at 1785: not an overclock. Docked is unchanged (60, CPU 1785 as a floor), and
  `fps_adaptive` still drops a scene that cannot hold 60 to a steady 30.
- **CK1** (0.1.42 in Docks B-2, `clk1224.toml`, `mp_338`): the CPU was set to 1224 MHz at the level's load and
  measured there, then reset to 1020 every second. The keeper gave up after four resets in a minute (by design, so
  as not to fight a clock manager). The halves ran at 1017-1022 MHz, 17.22 ms a frame: no change. Horizon-OC on the
  developer console holds this title at 1020, as it held the docked 1785 on 2026-11-26. The user chose to leave it
  ("Leave it, keep optimizing"), so on this console both raises are void and the target stays 60 at 1020. On a
  console without such a profile the settings work as written.

## The return address not written (series a40; 2026-11-30 from 23:00)

- **Why:** P9 (Docks B-2 on 0.1.40) by x86 instruction: the stores under call lines were 2.8 % of the mapped samples.
  Most of that is the return address each direct call writes to the guest stack. A recompiled `ret` returns on the
  host and never reads it. Only a few functions read their own return address: the C runtime's EH prolog,
  `setjmp`, a `pop eax; jmp eax` return.
- **`[xbe] ret_skip`** (recompiler, my decision; `XBE_RET_SKIP=0/1`): EspRet's stack-height walk (series a19) now
  also notes any instruction that may reach the entry slot of the return address, offsets [0, 4). That means:
  - a visible memory operand on esp or ebp overlapping it;
  - one on esp or ebp whose base height is unknown, or that is indexed;
  - a lea or a copy of esp pointing into it;
  - a pop, popad or popfd reading at or above it.
  A regular function (EspRet proven: no tail transfer, no unknown esp at a ret) with none of these, no hook, and
  not bound by name by the host (HLE functions log their caller from that slot) is `ret_free_`. A direct call
  through its register entry then moves the local esp past the slot (`X86_LSKIP32`) without writing it. The PC
  test build with `XBE_LCS_POISON=1` writes 0xB0B0DEAD there instead. Indirect calls, tail transfers and calls
  through the context keep the store.
  - 5,964 of 6,515 regular functions qualify; 36,133 of 110,442 direct call sites skip the store.
  - An independent scan (`retslot_check.py`: each function's first 12 instructions, counting pushes, pops and
    sub/add esp) finds 161 functions that read their return address early; none is the target of a skipping call
    site.
  - The esp_known call-site markers (`/*ESP+n*/`) now need `esp_known` itself, as before; ret_skip only uses the
    heights.
- **PC checks (BT_rs):** the five levels with poison (0xB0B0DEAD in every skipped slot): 0 reports, 0 errors, 0
  crashes. Docks B-2 with test_shadow: every native's shadow 0 differ, 0 errors, 60 fps. The NRO is 28,239,778
  bytes, 520 KB less than 0.1.42 (a store fewer at 36,133 sites).
- **The release ABBA of BT_rs** (abfde094 against 0.1.42 e2ed5313, Docks B-2, order T S S T, 0 errors in every log):

  | run | build | ms a frame |
  |---|---|---|
  | Y67 | BT | 16.685 |
  | Y68 | 0.1.42 | 17.174 |
  | Y69 | 0.1.42 | 17.160 |
  | Y70 | BT | 16.674 |

  **BT 16.680 against 17.167 ms: 0.49 ms less (2.8 %),** about twice my estimate. Docks B-2 is at the 60 line: Y70
  had five of eight halves at 16.67 and 44 of 55 frame windows at 60.0, so there is no headroom yet.

## The csr saves not written; release 0.1.43 (series a41; 2026-12-01 from 00:00)

- **`[xbe] save_skip`** (recompiler, my decision; `XBE_SAVE_SKIP=0/1`, off in `game.toml` until the console shows a
  gain): in a function that keeps ebx/esi/edi/ebp in host locals (csr_locals), the prologue's push of such a register
  and the epilogue's pop of it touch only the guest stack. The host local already holds the value and the restore
  gives back the entry value. CodeGen::SaveSlots finds the pushes and matching pops by EspRet's heights. A save is
  skipped only if nothing else in the function can reach its slot (the same reach test ret_skip uses). The push
  becomes `X86_SAVE_SKIP` (esp moves, nothing stored) and the pop becomes `X86_RESTORE_SKIP` (the register gets its
  entry value). The PC test build stores the value (0xB0B05AFE with poison) and checks it at the restore
  (`x86_save_report`).
  - 1,792 functions, 2,801 saves, 3,528 restores. BU_ss is 28,178,338 bytes, 61 KB less than BT_rs.
  - PC checks: the five levels with poison gave 0 lcs reports, 0 save reports, 0 errors and 0 crashes. Docks B-2
    with test_shadow gave 0 differ.
- **ABBA a41** (BU_ss 388bb757 against BT_rs abfde094, Docks B-2, order U T T U): Y71 (BU, `none.toml`) ran
  16.678 ms, 42 of 56 windows at 60.0. Both builds now sit at the 60 cap, so ms a frame can no longer tell them apart.
  The ABBA was restarted with `work.toml` (5ebc3fcd: `fps_adaptive 1` at 33 ms, which never drops here but logs
  the title thread's own work a frame). The console runs were then refused by the session's permission check, so
  the ABBA is unfinished and save_skip stays off.
- **Release 0.1.43 = ret_skip** (BT_rs, measured 0.49 ms less in a40). `game.toml` now has `ret_skip = true`;
  regenerated from the config alone, it gives the same stats as BT (5,964 functions, 36,133 sites, no save_skip line).
- **Why save_skip could not be measured:** both builds run at 60 in Docks B-2 now, and the game paces itself at 60. Y72
  (`free.toml`: vsync false, fps_cap 0, swap interval 0, nothing in the port pacing) still ran 16.703 ms a frame. Its
  d3d Swap lines read game 16.7, present 0.0, gpu wait 0.0, pace 0.0. In Y71b the title thread's own CPU time was
  16.6-16.7 ms a frame, so the game waits for its next frame in a busy loop of its own. No setting therefore gives ms
  under 16.67, and the headroom work needs that limiter found first. save_skip waits for it.
- **Release checks with the shipped settings** (`ship.toml` 9cf9921e = `package/MPayne-nx.toml` plus the halves log;
  BV_rel e828bf6c is the release NRO, BT_rs but for the 20-byte build ID):
  - **X20, Docks B-1:** 16.670 (eight halves at 16.67), 0 errors. The adaptive cap dropped to 30 only in the main
    menu, where the game runs its own 30 (30.8 ms), and came back at the level list. Play stayed at 60. The 1224 MHz
    asked at the load was reset by Horizon-OC four times, then left at 1020.
  - **X22, Docks B-2:** 16.670, 0 errors, and the 1224 MHz held this time. But the cap dropped to 30 at the end of the
    loading screen: its sound reads gave frames of 20-170 ms, average 21.7. The level's first 5.4 s then ran at 30.
- **The adaptive cap's fix** (host-switch `Pace`, my decision; the user's intent was "a scene that clearly cannot hold
  60"):
  - Frames over 34 ms are left out of the average. They are hitches (a card read, a shader build, an autosave), or a
    scene that 30 cannot hold either; the 30 cap only helps frames between 16.7 and 33.3 ms. Before, one 50-199 ms
    frame kept the 0.9-decaying average over 18 for more than 30 frames, and that alone dropped play to 30 for 3 s
    or more.
  - The cap starts over at 60 with an empty average at each D3D Reset, which the game does as each level begins
    (`app::ResetAdaptive`, called by exemplos/mp `D3DDevice_Reset`).
  - Play at 60 is unchanged by this; the generated game code is the same. BW_rel is the release NRO with the fix.
- **LR1, Rooftops and Alleys-1 on 0.1.43** (`none.toml`, 1020 MHz, no fallback; 0 errors): better, but the opening
  still misses 60. After the opening sequence starts (151.8 s), the 5 s blocks ran 58.4, 53.2, 42.1, 57.8, 60.0,
  48.2, 58.5 and 59.7 fps, then a steady 60 from about 192 s. The worst block had the game thread at 23.7 ms a frame;
  48.2 includes one 165 ms frame. The opening's halves were 17.58 and 16.98 ms, then 16.67 (LM10 on 0.1.39: 19.04,
  17.24). The GPU took 4.6-7 ms a frame, every shader came from the cache, and the title thread was 82-99 % busy: it is
  the game thread's own CPU work during the opening, about 40 s of it. Next: a profile of that stretch (headroom work).
  With the shipped settings the fallback holds 30 through the worst of it instead of showing uneven frames.

## Docked tests of 0.1.43 (2026-12-01 from 07:00; the user: "Console is docked, Lets complete the docked tests")

The release NRO BW_rel ee76c256 with `ship.toml` (the shipped settings plus the halves log). Docked: frame cap 60,
CPU 1785 MHz asked as a floor and held (1779-1789) in every run.

| run | level | result |
|---|---|---|
| D1 | Docks B-2 | seven halves at 16.67, 0 errors, GPU 2.9 ms a frame |
| D2 | Docks B-1 | seven halves at 16.67, 0 errors, GPU 2.55 ms; one 289 ms frame = the level's checkpoint autosave |
| D3 | Hotel II-1 | eight halves at 16.67, 0 errors, GPU 2.1 ms; 202 ms in the level's first seconds (texture uploads) and 172 ms at the checkpoint autosave |
| D4b | Resume Game | developer mode off, the package's own settings: the save loads, play at 60.0, 0 errors, no right-edge line |

In every run the adaptive cap dropped to 30 only in the main menu (the game's own 30 there) and started over at 60
at the first Reset; no drop in play.

- **D4 (not a test):** docked, the boot is faster. The menu was up at 51 s, and at 102 s the idle menu started its
  attract film (`Attract00.bik`). The Resume script's A at about 105 s (timed for the handheld boot) only skipped
  the film. D4b pressed A at about 83 s. A docked Resume check must press A between about 72 s and 100 s.

## No limiter in the game: the title thread's own CPU time a frame (series a42; 2026-12-01 from 07:50)

- **A correction to a41:** there is no busy wait in the game. Docked at 1785 MHz, with the frame at 16.67 ms, the
  title thread's own CPU time a frame (the adaptive cap's work log) was 11.2 ms in Docks B-2 (D1), 10.4 in Docks B-1
  (D2) and 3.6 in Hotel II-1 (D3). The thread sleeps out the rest of the frame, and waits are not counted. So the
  16.6-16.7 ms that Y71b logged in handheld at 1020 MHz is Docks B-2's real work there, right at the line. Y72's
  free-running 16.70 ms is the same work with nothing pacing it.
- The PC agrees: Docks B-1 on the PC build (vsync off, fps_cap 60; mp_309) had the game at 3.0 ms a frame and the
  port's own pacing at 13 ms. Nothing in the game waits for the next frame.
- **What this gives:** the title thread's CPU time is a measure under the 60 line. It goes on falling when the frame
  time stops at 16.67. The in-run A/B's half lines now log it as `cpu X.XXX ms` a frame (`app::ThreadCpuMs`: the
  Switch's thread tick count; GetThreadTimes on the PC; d3d8.cpp `AbHalves`, sampled at the game's Swap, which runs
  on the title thread). `cg_halves.py` prints the cpu means beside the frame means.

## The autosave's card requests; the console asleep (series a43; 2026-12-01 from 10:35)

- **The console:** asleep from about 07:50. Its bot answered for about a minute at 10:35 and again at 10:50, then
  slept again (ping: host unreachable). A HOME press in the 10:50 window did not wake it. These are the console's own
  network wakes in sleep; nothing on the network can wake it fully, so the series waits for the user. A watcher
  (`w_wake2.sh`, scratchpad) asks the bot every 30 s, presses nothing, and notes each window in `times.txt`.
- **P9's `svcSendSyncRequest` on the game thread (1.07 %)** was the card's file system, not the clock: `fsFileRead`
  under `fread` 0.48 %, file opens and their probes 0.2 %, a few writes. 0.1.42's `files_in_memory` already took the
  streamed reads. (The 1 ms clock thread's `Now100ns` runs on its own thread.)
- **x87 precision:** each x87 operation carries `x87f ? r : (double)(float)r`. GCC tests the control word once per block
  (`tst w0, #0x300`) and keeps two copies of the block, so the double path has no conversions on its chain. Not a
  target.
- **Rooftops-1's opening on the PC** (mp_310, `MP_PC_PROF=1`, 0 errors): the game at 3.9-4.0 ms a frame from 62 to
  72 s, against 2.7-2.8 in steady play. The PC profiler's samples are too coarse to rank this (1 ms samples, about 60
  busy samples a second). The opening needs a console profile (`prof.toml`'s `profile_after 150` covers it, since the
  console's opening started at 151.8 s).
- **The checkpoint autosave's long frame** (170 ms in D3, 289 ms in D2, on the game thread):
  - D3's log shows the steps: `LastSave.txt`, `SaveMeta.xbx`, `SaveImage.xbx`, a SHA, then `SaveData.Mps` (273 KB
    written in 20.6 ms). Each open came 15-30 ms after the step before it, and a 4-byte write took 9.6 ms.
  - **The opens.** P9's chains under `fsdev_stat` show what one `stat()` of a file costs on the card: the entry type,
    an open, its size, a close, its time stamp, and a time-service call to convert the stamp. That is about six
    requests. An open of a save file asked three or four of those: MatchCase's `exists` for each part, then `exists`
    and `is_directory`.
  - **The writes.** The PC trace (`MP_FILE_TRACE=Save`, mp_311) shows `SaveImage.xbx` written in eight sequential
    writes (12, 4, 4, 4, 8, 4, 2,012 and 2,048 bytes). Each write seeked first, and a seek flushes the stream, so each
    write before the last went to the card as its own request. The 9.6 ms "slow write" was such a flush.
- **The change** (runtime `kernel/files.cpp`, my decision; the same bytes read and written):
  - `HostKindOf` asks whether a host path exists and whether it is a folder in one request on the Switch
    (`fsdevTranslatePath`, then `fsFsGetEntryType`). Error 0x202 means no such path. Any other error, or a path with
    a `.` part or a dot name, goes through `fs::status` as before. MatchCase, NtCreateFile (the file and its parent
    folder), NtOpenFile, NtQueryFullAttributesFile and the D: cache's probe use it. `FillNetworkInfo` takes its
    folder bit, time and size from one `stat()` instead of three.
  - `File::write_at`: a write that continues where the last write ended no longer seeks, as reads already did
    (`read_at`). A read and a write always seek between them, as C requires.
  - Writable files get the 32 KB stream buffer as well (newlib gives them 1 KB). Size queries, cuts, renames,
    `NtFlushBuffersFile` and the close all flush first, as before.
- **PC checks (the new PC build):** mp_312, Rooftops-1 with its autosave: 0 errors, and the same writes in the
  trace. `SaveData.Mps` is 253,474 bytes, as written. mp_313, Resume Game from that save: the game checked the save's
  signature and loaded Rooftops-1, 0 errors.
- **Emulator check of the Switch build** (BZ_files 5b1d3ff4, 28,243,874 bytes; emu_bz, Ryujinx, Rooftops-1 held 150
  s): the level loaded, and the autosave wrote `SaveData.Mps` at 254,681 bytes, as written. 0 errors. The 200
  "missing" lines are the same set as an earlier emulator run's (the new probe reports no false misses). The console
  check (the autosave's frame, and Resume Game) waits for the console.

## The a43 console series: docked Rooftops-1, two profiles, save_skip, the autosave (2026-12-01 from 17:35)

The user woke the console ("I'll be home in a bit and I'll make sure the console is awake. At that point we can finish
the docked tests and then everything else in handheld."). One docked run, then the rest in handheld. Every run had 0
errors.

- **D5, Rooftops-1 docked on 0.1.43** (BW_rel ee76c256, `ship.toml`, mp_357): the CPU held at 1785 MHz (1781-1788),
  and seven halves were at 16.67.
  - The opening holds 60 apart from single frames where textures are first used: 137 ms, then 242 ms (the
    renderer's long frame, 231 ms for 1,722 KB in 149 textures), then 156 ms (1,378 KB), and 255 ms 40 s later.
  - In handheld (LR1) the same opening fell to 42 fps.
  - The title thread worked 10-14.8 ms a frame in the opening at 1785 MHz.
  - The docked tests of 0.1.43 are done (D1-D5).
- **P10, Docks B-2 profiled in handheld** (BZ_files 5b1d3ff4, `prof.toml`, prof_358.bin): still flat.
  - `svcSendSyncRequest` has left the game thread's list (P9: 1.07 %).
  - Top: the skinning loop 2.60 %, 0x138CA0 2.09 % (a recursive walk under 0x13B580), the ray test native
    2.04 %, 0xCD040 2.00 %, 0xCD340 1.93 %, `SendState` 1.93 %, the bounds native 1.88 %, 0xCC280 1.72 %.
  - The hand-over to the render thread (`SendState`, `Header`, `Draw`, `Same`, `SyncDeferred`) is about 5.7 %
    together. `SendState` already compares only what was written since the last send (`State::dirty`, `vsc_gen`).
  - The guest functions at the top were studied in a36-a38 (spread thin, no target).
- **P11, Rooftops-1 profiled in handheld** (prof_359.bin):
  - The opening (145-205 s) ran at 50.0, 45.2, 48.0, 59.9, 51.1, 54.3, 59.6, 60.4, 54.9 and 56.8 fps, then 60.
  - The title thread worked 16.4 ms a frame over the opening's half, and 14.4 in steady play (profiler on).
  - What grows in the opening, against steady play (inclusive, % of the game thread):
    - the scene's draw traversal (0x23B9A0-0x23ED90): up 1.4 to 4.3 points;
    - 0x246A40 > 0x22C560 > 0x2226F0: 7.9 % against 2.5 %. 0x2226F0 decodes three 16-bit floats (0xE3390, already
      a native) and tests them as a plane (dot product, `fabs`, compare);
    - the hand-over's `Draw`: 4.3 % against 0.75 %;
    - the card's reads of the opening's sound streams (`svcSendSyncRequest`): 1.0 % against 0.04 %.
  - The opening shows more of the city. The extra work is the game's own, not a port cost.
- **The save_skip ABBA** (handheld, Docks B-2, `none.toml`; the title thread's CPU time a frame):

  | run | build | cpu ms a frame |
  |---|---|---|
  | Z1 | BX_cpu fe8c9ac9 (0.1.43 + the cpu figure) | 16.703 |
  | Z2 | BY_cpuss a47c04dc (+ save_skip) | 16.778 |
  | Z3 | BY_cpuss | 16.803 |
  | Z4 | BX_cpu | 16.646 |

  **save_skip is 0.116 ms (0.7 %) slower** (16.791 against 16.675). Both BY runs measured above both BX runs, which
  bracket them, so this is not drift. Rejected: `save_skip` stays off.
- **The autosave ABBA** (handheld, Docks B-1, `ship.toml`; time from the save's `LastSave.txt` open to the end of
  its `SaveData.Mps` write):

  | run | build | save steps | the SaveImage.xbx writes |
  |---|---|---|---|
  | W1 | 0.1.43 (BW_rel) | 294 ms | two slow writes: 4 bytes 8.1 ms, 4 bytes 40.3 ms |
  | W2 | BZ_files | 188 ms | none slow |
  | W3 | BZ_files | 126 ms | none slow |
  | W4 | 0.1.43 | 189 ms | two slow writes: 4 bytes 9.9 ms, 2,012 bytes 8.0 ms |

  **0.1.43 averaged 242 ms, the file changes 157 ms: 85 ms less (35 %).** With the file changes, the small writes
  no longer go to the card one by one. The 5 s frame windows also hold the level's first frames, so the save's own
  frame is read from its steps.
- **The clock:** every run asked for 1224 MHz at the level's load (`cpu_clock_levels`). W1 held 1221-1226. W2-W4
  ran at 1016-1021 (Horizon-OC's hold on this console, a39). Even at 1020, BZ_files held 16.67 in every half in
  Docks B-1 (the title thread at 16.18 ms).
- **V20, Resume Game on BZ_files** (developer mode off, the package's settings, mp_368): it read the save and loaded
  Docks B-1. Every 5 s window was at 60.0, and there was no right-edge line.
- The card is restored (`r_card.sh`): NRO ee76c256, toml fb0e7da3, developer file `.off`.
- **What follows:**
  - The file changes go into the next release.
  - Docks B-2 in handheld is at the line: the control's 16.65-16.70 ms of work a frame at 1020 MHz. Headroom there
    is still the target.

### Release 0.1.44 = BZ_files (2026-12-01 from 19:40)

- **The release NRO is BZ_files 5b1d3ff4** (`build/mp-rc-lto`, built from ec2086f; the commits after it touch only
  docs). It is 0.1.43 with the card request changes above and the A/B halves' cpu figure.
- **X24, handheld release check** (Docks B-2, `ship.toml`, mp_369): seven halves at 16.67, mean 16.679 ms. One half
  was at 16.75: it holds a single 163 ms frame that was not the game's (0 frames with the game over 30 ms). The title
  thread worked 16.645 ms a frame at 1017-1022 MHz (1224 asked, Horizon-OC's hold). The adaptive cap was at 30 only
  in the main menu.
- **D6, docked** (Docks B-1, `ship.toml`, mp_370): 1785 MHz held, halves 5-13 at 16.67 (half 4 holds the level's
  load), title thread 10.21 ms.
  - The autosave took 184 ms from `LastSave.txt`. 114 ms of it came before `SaveMeta.xbx` opened: that step is the
    game's own work and ranged from 21 to 122 ms across runs.
  - From the `SaveMeta.xbx` open to the end of the `SaveData.Mps` write it took 70 ms (D2, 0.1.43 docked: 159).
  - On that measure, 0.1.43: W1 172, W4 158, D2 159 ms; the file changes: W2 98, W3 102, D6 70 ms.
- **D7, Resume Game docked** (developer mode off, the package's settings, A at about 83 s, mp_371): it loaded Docks
  B-1, 60.0 in every 5 s window.
- Every run had 0 errors. The card is restored (NRO ee76c256, toml fb0e7da3, developer file `.off`) until the package
  changes.
- `docs/TESTING.md` has the 0.1.44 entry.
- **The package** (`out/package`, made 20:17 by `make_package.ps1 -Version 0.1.44 -Build mp-rc-lto -NroCommit
  ec2086f`): NRO 5b1d3ff4, settings fb0e7da3, source snapshot `MPayne-nx-src-588514e.zip`. 0.1.43's snapshot was
  moved to `out/old/package_src_zips_2026-12-01`.
- **Personal details scan** (`pii_scan.py`, everything but the ELF): none of the user's. The 7 hits are all
  third-party or generic: an upstream README's donation address, two build scripts' wildcard Python paths
  (`/c/Users/*`, `$USERNAME`), and the bundled Pyodide's own author addresses and a `C:/Users/Barney` doc string
  (twice each: in the installer and in the snapshot). The ELF keeps build paths, as its README says, and is not for
  publishing.

## The draw hand-over trimmed; 0x11890's register entry (series a44; 2026-12-01 from 20:20)

The user: "Go ahead with the Docks B-2 headroom work". Target: about 15.5 ms of the title thread's work a frame in
Docks B-2 at 1020 MHz (0.1.44 is at the 60 line).

- **Where it went (P10, prof_358):** about 204 draws a frame. Everything under `Threaded::Draw` was 6.9 % of the game
  thread, about 1.15 ms a frame (the log's "recording 1.18 ms"). With `SyncDeferred` (0.99 %), `MarkDirty`,
  `WaitResource` and `Clear`, the port's D3D path was about 8.6 %.
  - Under `Draw`: `SendState` 1.85 % (most of it comparing dirty ranges 64 bytes at a time), `Header` 1.25 %, `Draw`
    itself 1.15 % (the indices' min/max for the vertex copies, `Use`), hash maps 0.77 %, `memmove` 0.68 %, `Same`
    0.40 %, `memset` 0.26 % (vector resizes), the mutex in `Submit` 0.36 %, `clock_gettime` 0.11 %.
  - `SyncDeferred` read and remapped all the deferred render states and the texture-stage states before every draw.
    The texture-stage loop was most of its 0.9 %.
  - `sub_00011890` (v += w, 417 direct call sites) was 0.93 %: the port's native, reached through the context entry
    (the four stored, a call, read back) for three adds.
- **The changes** (pixel-identical; my decision):
  - `HeaderIn` and `UseIn`: each state slot (textures, palettes, streams, rt, zs) keeps the header copy it sent last
    and the header it last used with that batch's id. The same header with the same bytes, its copy under half a ring
    old, is sent again without the lookups. The renderer reads a copy's bytes; its caches key on what they hold (data
    addresses), not on where the copy is.
  - `Written` remembers the surface it inserted last until a read-back erases it.
  - `Put` and `Delta` append with `insert`, with no zero-fill first.
  - The vertex copies' index range is found eight indices at a time (NEON min and max).
  - `Draw`'s own timing reads the CPU counter directly (`cntpct_el0`, as libnx's `armGetSystemTick`).
  - `SyncDeferred` compares each guest block with its last read (the deferred render states, each stage's texture
    states) and remaps only those that changed. Every other writer of those entries also writes the guest block; the
    state's reset at `CreateDevice` clears the comparison.
  - `rs` and `tss` are two dirty groups (`kDirtyRs`, `kDirtyTss`; `kDirtyRsTss` is both) and two ranges in the send.
  - `0x11890` gets a register entry of its own (`N11890`, `NATIVE_REG`, shadow index 20), as `0x11891` had: in place at
    each direct call.
  - A lock that has to wait for any batch not yet drawn makes its vertex buffer hot (before: only the unsent batch).
    CC_hand3, without this, showed 0.5 resource waits a frame (0.11 ms) at 60 in one run of two, where every earlier
    build had none. Resource waits are counted and logged every 10 s without `XBE_PERF`.
- **One mistake on the way:** the first counter read was `cntvct_el0`. Horizon traps it in user mode, so CB_hand2
  closed at its first draw on the console (mp_373). Ryujinx allows both, so the emulator run had passed.
- **PC checks** (`test_shadow`):
  - six runs (Docks B-2 three times, Rooftops-1, Part I, Part III: mp_314-318, mp_320), 5.1 million sends checked
    against the whole state, 0 without their mark;
  - vertex copies checked (49,626 in mp_320), 0 different;
  - `0x11890`'s entry 108.6 million calls compared, 0 different; every other native 0 different; 0 errors.
- **Emulator:** emu_ca, Rooftops-1 with its autosave, 0 errors.
- **Measuring under the line:** at 60 the title thread's cpu figure in Docks B-2 stops near 16.65 ms whatever the build
  (BZ 16.645-16.648 in three runs; CC_hand3 16.647 in one). The frame wait spins up to 100 us before it sleeps, so work
  below about 16.55 ms reads as 16.65. `out/console/a5/none30.toml` (`none.toml` with `fps_cap = 30`) leaves half the
  frame free, and the figure is the work again.
- **The ABBA at 30** (handheld, 1020 MHz, Docks B-2, `none30.toml`):

  | run | build | cpu ms a frame |
  |---|---|---|
  | L1 | 0.1.44 (BZ_files 5b1d3ff4) | 16.783 |
  | L2 | CD_hot afd63e09 | 16.553 |
  | L3 | CD_hot | 16.470 |
  | L4 | 0.1.44 | 16.701 |

  **0.230 ms less (1.4 %):** 16.512 against 16.742. Both CD runs measured below both 0.1.44 runs. Each pair drifted
  down by the same 0.08 ms over the session. The recording time a frame fell from 1.11-1.21 ms to 1.04-1.07.
- The card is restored (0.1.44's package). CD_hot is not released: the target is about 0.9 ms further off.

### The next step, off the console: indirect calls and small leaves (2026-12-02 from 00:40; the user: "Yes, keep going")

- **The indirect calls the table misses** (PC, `XBE_ICALL_STATS`, Docks B-2, mp_321): 10.5 million in 30 s, about 5,900
  a frame, over 248 site and target pairs.
  - 23 % came from the D3D layer itself, through `GUEST_CALL`. These are the library's `D3D_InternalAddRef` (0x3492F0)
    and `D3D_InternalRelease` (0x3493F0), about 680 calls a frame each. Each call saved and restored seven registers,
    pushed its arguments and went through the dispatch.
  - Most of the rest were sites in `icall_levels.toml` whose Docks B-2 targets the six-level table had not kept (two
    targets at most a site). Examples: `0x1B18B0` and `0x142DE0` behind the 0x177xxx sites, three object types behind
    0xCD455.
- **The changes:**
  - `AddRef` and `Release` (d3d8.cpp) change the reference count in place, on the same words the library's code
    changes. `AddRefWords` raises the count; a surface's first internal reference also holds its parent, as the
    library does by calling itself.
  - `ReleaseWords` covers the cases that free nothing: not the last internal reference, or the last one of a resource
    the title still holds that is not a surface with a parent. The rest still call the library's function.
  - Under `test_shadow` the library's functions run, and a simulation of the in-place version (`RefSim`) is compared
    word for word with what they left.
  - `config/icall_docks_b2.toml`: for 22 sites, up to three Docks B-2 targets the table missed (20,000 calls or more in
    30 s), included after `icall_levels.toml` so each site keeps its earlier targets first.
  - `[xbe] reg_inline` (recompiler: `X86_BODY_INL`, `X86_REG_FWD_INL`): a register-call function whose body and
    direct-call entry are always_inline under LTO. The `[xbe] inline` list predates reg_calls and goes through the
    context instead.
  - `reg_inline` lists five small leaves of prof_358: 0x235A30, 0x1D1920, 0x2DA350, 0x11720 and 0xCE000 (0.15-0.29 %
    each, 124-400 bytes, 1-50 sites, no calls of their own). All five were inlined; their separate bodies are gone from
    the ELF.
- **Checks:**
  - PC `test_shadow`, mp_322-324 (Docks B-2, Rooftops-1, Part III): 14.6 million reference-count changes compared with
    the library's, 0 different; 2.2 million sends, 0 without their mark; natives 0 different; 0 errors.
  - Emulator (emu_ce, mp_159, Rooftops-1 with its autosave): 0 errors.
- **CE_icall a6183812** (28,338,082 bytes; ELF kept) is staged in `out/console/cg1`.
- **The ABBA at 30** (2026-12-02 from 01:33, the console on in handheld; the user: "Yes, when it's on"; Docks B-2,
  `none30.toml`):

  | run | build | cpu ms a frame |
  |---|---|---|
  | M1 | CD_hot afd63e09 | 16.666 |
  | M2 | CE_icall a6183812 | 16.174 |
  | M3 | CE_icall | 16.260 |
  | M4 | CD_hot | 16.565 |

  **0.399 ms less (2.4 %):** 16.217 against 16.616. Both CE runs measured below both CD runs. Added to a44's 0.230,
  CE_icall is about 0.63 ms under 0.1.44 in Docks B-2. Every run had 0 errors; the card is restored (0.1.44).
- **Where that leaves the target:** about 16.1 ms of the title thread's work a frame in Docks B-2 at 1020 MHz (the 30
  cap's figure, which includes up to 0.1 ms of the frame wait's spin), against the 15.5 ms aim: about 0.6 ms to go.

### A third step that measured slower (2026-12-02 from 02:20; the user: "More headroom first")

- **P12, the profile of CE_icall** (Docks B-2, handheld, prof_384, steady play from 200 s):
  - The port's D3D path was still 8.6 % of the game thread, 6.7 % of it under `Threaded::Draw`.
  - Under Draw: `SendState` 1.95 %, `Draw` 1.18 %, the maps behind the recent tables 0.97 %, `memmove` 0.76 %,
    `HeaderIn` 0.57 %, `Same` 0.41 %.
- **What the PC counters showed** (`XBE_PERF`, Docks B-2):
  - The material/lights range (920 bytes) was marked in 83 % of sends. It compared 12.5 pieces a send for 0.3
    changed, out of 19.6 pieces compared a send in all. It was the material, set on 80 % of draws, not the viewport's
    zscale.
  - The recent tables missed 1.01 times a send each.
- **The changes:**
  - Material, lights and the screen fields became three dirty groups and three ranges (pieces compared a send
    19.6 -> 10.4 on the PC).
  - The recent tables got 2,048 slots and a multiplicative hash (misses 1.01 -> 0.15 on the PC).
  - `XBE_PERF` counters were added.
  - PC `test_shadow` (mp_329-332, four levels): 2.9 million sends, 0 without their mark; reference counts and natives 0
    different; 0 errors. Emulator (emu_cf, mp_160): 0 errors.
- **On the console** (Docks B-2, handheld, `none30.toml`):
  - CF_dirty 079bc274 against CE_icall, ABBA: CE 16.145 + 16.180 = 16.163; CF 16.280 + 16.289 = 16.285. **0.12 ms
    slower**, both CF runs above both CE runs.
  - CG_split 8b44a46b (the tables back to 512 slots and `(header >> 3) & mask`; the split and the counters kept): CE
    16.150, CG 16.378 in the first pair. Slower again, so the loss is not the tables.
  - **P13** (CG_split's profile, prof_391) against P12: the hand-over's share is the same (6.61 against 6.67 %), and
    `SendState` is 0.35 points lower, as intended. GCC inlined the header code differently, with the same total. No
    port function grew; the rest is spread over game functions the change did not touch.
- **Reading:** most likely code layout. A change in the port's code moves where the hot game code lands, and that alone
  can cost or win 0.1-0.2 ms. The save_skip result (a40-a43: fewer stores, measured slower) fits this too. Gains under
  about 0.15 ms cannot be told from a layout shift with one build each way.
- **Decision:** only console-measured gains are kept. The code of this step is in `git stash@{0}`; the tree is CE_icall's
  (f293abf). The card is restored (0.1.44).
- **Next:** make the layout steadier before chasing small gains (for example aligning the hot game functions, so a
  change elsewhere does not move them), and look for larger single items in the game's own hot code.

## Series a45: the hot vertex buffers (2026-12-02 from 06:50; the user: "Layout work next")

- **What moved between CE and CF/CG** (`nm -S` of the three ELFs, scratchpad `layout_cmp.py`):
  - The `.text.hot` region (the [hot] game functions, below 0x27C000, 2.6 MB) did not move at all: every function at
    the same address in CE, CF and CG.
  - Everything after it moved: the port's hot code (the natives `Loop`, `N220230`, `Full2FC3C0`, `PartStep`,
    `NF281C90`, `NCCE40`; `Threaded::Draw`), the game's cold code and libc (`memcpy`, `memcmp`, `mutexLock`) by
    +0x460 to +0x480 in CF. That is not a multiple of 64, so every cache line in them changed.
  - So the a44 reading needs a correction: it was the port's own hot code that moved, not the game's. The port's code
    above the hot region is 23.3 % of the title thread's samples in P12 (`prof_regions.py`).
- **`decode_utf8` at 1.91 % of P12 is not decoding.** Its samples' pc is just after a system call, which `nm` puts
  in the nearest symbol before it. The call chains (`prof_chain.py`) are the title thread blocked in
  `condvarWaitTimeout` under `Threaded::WaitResource` (1.46 %), and in `Submit`'s mutex (0.25 %).
- **The resource waits** (the 10 s reports, which a44 made unconditional):
  - At 60 in Docks B-2 (P12): about 100 waits every 10 s, 160 ms in all, 0.24-0.29 ms a frame of the title's thread.
  - At 30: 490 waits every 10 s, 17.4 ms a frame. The title blocks in them instead of in the frame cap.
  - The same 10-11 vertex buffers every time (00598A90, 00554C90, 00592780, 00599960, ...). Each waited 1-5 times a
    second.
- **Why:** `hot_`, the buffers a lock once waited on, held 8, the newest replacing the oldest.
  - A hot buffer's draws read a copy of their vertices (series a26, `SnapStreams`), so its next lock waits for nothing.
  - Docks B-2 has 11 such buffers. Each one pushed out was read in place again and waited at its next lock, which made
    it hot and pushed out another.
  - The log shows it: 01A603C0 made hot at 76.3 s and again at 83.7 s. The hot log stops at 16 lines, so the steady
    churn never showed.
- **The change (`render_thread.cpp`):**
  - 64 slots, and a 1,024-bit filter (`(header >> 4) & 1023`), so a buffer that is not hot is turned away with one
    test.
  - The 10 s report adds how many buffers were made hot and how many pushed out an older one. It is printed from
    `Present` too, so a run without waits says so.
  - The same copies the a26 path makes: the picture is the same by construction.
- **Checks:**
  - PC `test_shadow`, Docks B-2 (mp_333): 58,622 vertex copies compared with the buffers, 0 differ; natives, reference
    counts and marks 0 different; 0 errors.
  - Emulator (emu_ch, mp_161, Rooftops-1 with its autosave): 0 errors.
- **CH_hot64 2700b1dd** (28,342,178 bytes; ELF kept) in `out/console/cg1`. Its hot region is at CE's addresses; the
  code after it moved by +0x160.
- **Console, Docks B-2, handheld at 1020 MHz** (ABBA at 60 with `none.toml`, then ABBA at 30 with `none30.toml`;
  every run 0 errors):

  | run | build | cap | game ms a frame | cpu ms a frame | resource waits a frame | longest frame per 5 s |
  |---|---|---|---|---|---|---|
  | Q1 | CE_icall | 60 | 16.651 | (spin) | 0.443 ms | 26-29 ms |
  | Q2 | CH_hot64 | 60 | 16.331 | (spin) | 0 | 18-19 ms |
  | Q3 | CH_hot64 | 60 | 16.307 | (spin) | 0 | 18-22 ms |
  | Q4 | CE_icall | 60 | 16.651 | (spin) | 0.554 ms | 26-30 ms |
  | Q5 | CH_hot64 | 30 | | 15.814 | 0 | 35-36 ms |
  | Q6 | CE_icall | 30 | | 16.281 | 17.2 ms | 46-70 ms |
  | Q7 | CE_icall | 30 | | 16.058 | 17.4 ms | |
  | Q8 | CH_hot64 | 30 | | 15.949 | 0 | |

  - **At 60:** 0.33 ms less of the title's frame (16.319 against 16.651). The waits are gone. The frame over budget
    in every 5 s window went from 26-30 ms to 18-22 ms.
  - **At 30:** 0.29 ms less of the title thread's own CPU work (15.882 against 16.170). The waits cost CPU as well as
    idle time: system calls, the wake-ups, and the caches they disturb.
  - Both CH runs measured below both CE runs at each cap.
  - Vertex copies went from 13.9 to 24.0 a frame (74 to 99 KB), already inside those figures.
- **Where that leaves the target:** about 15.9 ms of the title thread's work a frame in Docks B-2 at 1020 MHz, against
  the 15.5 ms aim: about 0.4 ms to go. CH is about 0.9 ms under 0.1.44's work there, and at 60 its frames no longer
  wait on the render thread.
- **Decision:** kept (a console-measured gain, the picture the same). The card is restored (0.1.44, developer file
  .off).
- **Next:** the layout. Place the port's hot code (natives, then the D3D layer) in a fixed order right after the game's
  hot region, so a change in the D3D layer no longer moves the natives. Then the remaining 0.4 ms.

### The port's hot code in a fixed place (series a45, from 08:40)

- **The tool:** the GNU ld of devkitA64 (2.46) takes `--section-ordering-file`, input sections it maps to the start of
  an output section, ahead of the main script's own. `tools/section_order.py` writes
  `exemplos/mp/config/section_order.ld` from a console profile. The order at the start of `.text`:
  1. crt0 (0x130 bytes);
  2. a pad (`host-switch/text_pad.c`, 0xB570 bytes, the file's "pad" line), so the game's hot region starts at
     0xB6A0, where it was;
  3. the game's hot region (`.text.hot.*`, as switch.ld had it);
  4. the port's hot functions, every function above the hot region with 0.01 % or more of the title or render
     thread's self samples (P12, 144 functions), in five groups, each by share:
     - the game's other functions that ran (13);
     - the port's game routines, the natives (15);
     - library functions (40): libc's memcpy, memset and memcmp (plain `.text` in their members; the link takes them
       from `libg.a`, devkitA64's copy of libc.a, since the build links with -g), libnx's mutexes, libm, deko3d;
     - the runtime and the renderer (62);
     - the D3D layer last (14), since it changes most often;
  5. then everything else, as switch.ld places it (the startup and cold-split code that sat before the hot region now
     comes after the hot functions).
- **The build:** `PORT_SECTION_ORDER` (CMake, on by default when the file exists) adds `-ffunction-sections` at
  compile and link time, so each function is its own `.text.<name>` section the file can name; `--gc-sections`
  then also drops unused functions one by one. Placement only: the code is the same.
- **A first try was wrong twice:**
  - The hot region really ends at 0x228950, not at 0x27C000. Between them sat 1.5 % of the title thread's samples
    and 2.4 % of the render thread's (`x86_icall_reg`, `x86_icall`, `gpu::Describe`, `gpu::Hash`), which the file
    missed.
  - memcpy did not move: `-g` makes gcc's specs link `-lg` ahead of `-lc`. The file names both archives now.
- **CI3_order 62d299cc** (28,387,234 bytes, 45 KB more than CH: the pad less what the linker dropped; ELF kept):
  - The game's hot region is at CH's addresses (2,909 functions, 2.2 MB).
  - Right after it come the game's other running functions (from 0x2288B0), the natives (`Loop` at 0x22BB00),
    memcpy (0x237040) and the runtime; the D3D layer from 0x253560.
- **The stability check:** a throwaway build with one more log line in `render_thread.cpp`. All 3,118 functions ahead
  of the D3D group stayed at the same address: the hot region, the natives, libc, the runtime and the renderer. Only
  the D3D group and the cold code after it moved. The line was taken out again.
- **Emulator** (emu_ci, mp_162, Rooftops-1 with its autosave): 0 errors, the save written.
- **Console, Docks B-2, handheld at 1020 MHz** (series a45b, 09:04-09:50): an ABBA at 30 with `none30.toml`. Every run
  had 0 errors and 0 resource waits.

  | Run | Build | cpu ms (the title thread's own work a frame) |
  |---|---|---|
  | R1 | CH_hot64 2700b1dd | 15.982 |
  | R2 | CI3_order 62d299cc | 15.923 |
  | R3 | CI3_order | 15.770 |
  | R4 | CH_hot64 | 15.847 |

  - **CI3 is 0.068 ms less a frame** (15.847 against 15.915), and both pairs agree (R1-R2 0.059, R4-R3 0.077).
  - The session drifted down 0.14-0.15 ms from each build's first run to its last. The ABBA order cancels that.
  - **Kept.** The file is made again from a fresh profile when the hot set changes, as when a hot function is renamed
    or added.
- **What it does not hold still:** a change that takes a function out of an earlier group still moves the rest of
  that group. Series a46's header tables took the std::unordered_map instantiations out of the runtime group, and
  59 functions after them moved by 64-1,520 bytes, `x86_icall` among them. Such a change is measured in-run instead,
  with one NRO both ways.

## Series a46: the header tables (2026-12-02 from 09:15)

- **What the profile showed:** in the console profile P13 (CG_split, `prof_391`, Docks B-2) two lookups by resource
  header took 1.1 % of the title thread, with a 512-entry cache of recent lookups in front of each (series a30):
  - `HeaderCopyOf`'s copy of a header (std::unordered_map, 0.5 % in the hash table's find);
  - `Use`'s batch id of the last draw that read a resource (`last_use_`, 0.6 % in its `operator[]`, from `Draw`).

  The caches' index `(header >> 3) & 511` aliased with the headers' spacing, so many lookups still went to the map:
  the bucket's udiv, the bucket, then the node.
- **The change (`render_thread.cpp`):** `HeaderTable<T>`, an open-addressed table keyed by header (never 0). It has
  a multiplicative hash, a power-of-two size, the entries in place, at most half full, and is never erased. Both maps
  and both caches are gone, with the old in-run switch `hcache`. Same values, same order: the picture is the same by
  construction.
- **Checks:**
  - A host test against std::unordered_map: 2 million mixed inserts and finds over 100,000 keys, 0 differences.
  - PC `test_shadow`, Docks B-2 (mp_334): 1.1 million sends, 0 without their mark; 50,314 vertex copies, 0 differ;
    natives and reference counts 0 differ; 0 errors.
  - Emulator (emu_ck, mp_163, Rooftops-1 with the in-run switch on, 8 switches): 0 errors, 0 warnings, the
    autosave written.
- **The A/B:** taking the maps out moved hot functions after them (see above), so the console A/B ran in-run.
  CK_htab_ab 46e7cfd6 carried both paths, and with `ab_target "htab"` (`htab30.toml`, `none30.toml` with that one
  line) its B halves took the maps and caches. At each switch the data was copied from one side to the other.
- **Console, Docks B-2, handheld at 1020 MHz, cap 30.** Every run had 0 errors and 0 resource waits.

  | Run | Settings | A (tables), cpu ms | B (maps), cpu ms | A less |
  |---|---|---|---|---|
  | H1 (mp_404) | htab30 | 15.716 / 15.810 / 15.802 / 15.816 | 15.898 / 15.966 / 15.970 / 15.966 | **0.164** |
  | C1 (mp_405), the control | none30 | 15.811 / 15.812 / 15.818 / 15.811 | 15.799 / 15.827 / 15.809 | 0.000 |
  | H2 (mp_406) | htab30 | 15.694 / 15.706 / 15.692 / 15.711 | 15.861 / 15.862 / 15.844 | **0.155** |

  - **0.16 ms less work a frame (1.0 %)**, every pair the same way. The control's halves agree within 0.015 ms.
  - This is about all the profile gave the two maps: their lookups are gone, not moved.
- **Kept.** The A/B path was taken out again. CJ_htab 2ee82b56 (28,387,234 bytes; ELF kept) is the committed code;
  only a comment differs.
- **Where Docks B-2 stands at 1020 MHz:** about 15.70-15.79 ms of title-thread work a frame. The aim is 15.5, so about
  0.2-0.3 ms is still to find.

## Series a47: the last state range as three (2026-12-02 from 10:35)

- **What it is:** the part of a44's CF_dirty that was shelved with it. The last of `SendState`'s ranges ran from the
  material to the end of the state (920 bytes: material, the eight lights and their enable bits, the screen-space
  offset, zscale) under one group, `kDirtyLights`. On the PC (mp_325) the viewport's zscale marked it in 83 % of
  Docks B-2's sends, for 0.3 changed 16-byte pieces of 12.5 compared.
- **The change:**
  - `gpu/state.h`: two more groups, `kDirtyMaterial` (material) and `kDirtyScreen` (ss_offset_x, ss_offset_y, zscale);
    `kDirtyLights` keeps the lights and their enable bits.
  - `d3d8.cpp`: `SetMaterial` marks `kDirtyMaterial`; `SetScreenSpaceOffset` and `UpdateViewportConstants` (zscale)
    mark `kDirtyScreen`; `SetLight` and `LightEnable` as before.
  - `render_thread.cpp`: the range split in three, each with its group. Same bytes sent when they differ: the picture is
    the same by construction.
- **Checks:**
  - PC `test_shadow`, Docks B-2 (mp_335): 1.1 million sends, 0 with a range changed without its mark; natives,
    reference counts and vertex copies 0 differ; 0 errors.
  - Emulator (mp_164, Rooftops-1, the in-run switch on, 9 halves): 0 errors, 0 warnings, the autosave written.
- **The A/B:** in-run on one NRO, CL_dsplit 33e95518 (0444abb plus the split). With `ab_target "dsplit"`
  (`dsplit30.toml` 97b2f7ef) its B halves compared the three ranges as one, on any of their groups, as before.
- **Console, Docks B-2, handheld at 1020 MHz, cap 30.** Every run had 0 errors and 0 resource waits.

  | Run | Settings | A (split), cpu ms | B (one range), cpu ms | A less |
  |---|---|---|---|---|
  | S1 (mp_408) | dsplit30 | 15.679 / 15.658 // 15.806 / 15.819 | 15.752 / 15.743 / 15.763 // 15.884 / 15.875 | **0.084 / 0.067** |
  | S2 (mp_409), the control | none30 | 15.799-15.824, all halves | | 0.000 |
  | S3 (mp_410) | dsplit30 | 15.810 / 15.802 / 15.804 | 15.875 / 15.883 / 15.857 / 15.851 | **0.061** |

  - S1 had one 749 ms frame in half 10 (about 314-323 s) with 17 ms of game work in it: a stall outside the title's
    work, after which the render thread ran on another core and both sides read about 0.12 ms higher. So S1 is given
    as two parts (before // after), each compared within itself.
  - **0.06-0.08 ms less work a frame**, every adjacent pair the same way. The control's halves agree within 0.025 ms.
- **Kept.** The A/B path (`dsplit_ab_`, the merged branch in `SendState`) was taken out again; the committed code is
  CL_dsplit's A halves.
- **Where Docks B-2 stands at 1020 MHz:** about 15.65-15.8 ms of title-thread work a frame (the same build reads
  0.1-0.15 ms apart between runs). About 0.15-0.25 ms is still to find.

## Series a48: the subtree mark 0xCC280 as a native (2026-12-02 from 11:20)

- **What it is:** 0xCC280 was 1.67 % of the title thread in the console profile P14 (`prof_407`, CJ_htab, Docks B-2),
  a 180-byte function. Its callers 0xCC760, 0xCC7B0 and 0xCC800 set a node's local transform (+0x5C..+0x64), mark the
  node, and call it on the node's children: every world matrix under the node goes stale. For each node along the next
  links (+0xF8) it sets bit 0x40 and clears bit 0x20 of the flags word at +0xEC, then does the same for the child list
  (+8, read through the getter 0x21950) before it reads the node's next. The original recurses for every child: a
  push of esi, the return address and a register call each time. The notes on P7 had its flags load as the thread's
  hottest single x86 instruction (a cache miss per node); a31 planned a prefetch hook once the tree's shape was known.
- **The `decode_utf8` entry in the profile (1.90 %) is not work:** its samples are the title thread blocked in
  `condvarWaitTimeout` under `Threaded::Wait` from `Present` (1.68 %), the frame pacing at the 30 cap.
- **The change (`src/game/native_math.cpp`, `TreeMark`):** the same walk with the nodes whose next is still to be
  read on a host stack (128 deep; deeper goes through a call of its own). The same nodes in the same order with the
  same reads and writes; at a node with a child it also starts the loads of the node's next (its flags' line and its
  child link's), which comes only after the whole subtree. The registers as the original leaves them: eax 0 (the last
  node marked has no child), ecx the last node marked, edx as handed, esp past the return address; its pushes are below
  that esp, dead. Its own register entry `__reg__sub_000CC280`, in place at the three callers' direct calls;
  everything else out of line (`TreeSlow`). `ab_target "tree"` runs the recompiled original in B halves.
- **Checks:**
  - PC `test_shadow`, Docks B-2 (mp_336): the shadow check lists the nodes and their flags, runs the native, puts the
    flags back and runs the original (its own recursion through the original too). 2,813,224 calls compared, 0 differ;
    every other check 0 differences; 0 errors.
  - The tree's shape there: 27.9 million nodes, 17.8 million with a child (64 %), at most 6 deep, at most 33 nodes in
    a call (about 10 on average).
  - Emulator (mp_165, Rooftops-1, the in-run switch on, 9 halves): 0 errors, 0 warnings, the autosave written.
- **The A/B:** in-run on one NRO, CM_tree 5819c2c5 (c667365 plus the native), `tree30.toml` e9a43359 (`none30.toml`
  with `ab_target "tree"`). The B halves' original runs through the native's register entry, a flag test and an
  out-of-line call per recursion: a few instructions more than the plain original, at the nodes with a child.
- **Console, Docks B-2, handheld at 1020 MHz, cap 30.** Every run had 0 errors and 0 resource waits.

  | Run | Settings | A (native), cpu ms | B (original), cpu ms | A less |
  |---|---|---|---|---|
  | T1 (mp_411) | tree30 | 15.693 / 15.684 / 15.700 / 15.689 | 15.824 / 15.834 / 15.823 | **0.135** |
  | T2 (mp_412), the control | none30 | 15.671-15.691, all halves | | 0.000 |
  | T3 (mp_413) | tree30 | 15.812 / 15.817 / 15.817 / 15.811 | 15.949 / 15.958 / 15.950 | **0.138** |

  - **0.135-0.138 ms less work a frame (0.9 %)**, every adjacent pair the same way. The control's halves agree within
    0.02 ms. T3 as a whole read about 0.12 ms above T1 (the drift between runs of one build), the difference did not.
  - About half of what the profile gave the function (1.67 %, 0.26 ms): the rest is the walk's own loads.
- **Kept**, with its in-run switch (`ab_target "tree"`) as for the other natives. CM_tree 5819c2c5 (28,395,426 bytes;
  ELF kept) is the committed code.
- **Where Docks B-2 stands at 1020 MHz:** the control T2 read 15.68 ms of title-thread work a frame, T1's native
  halves 15.69 and T3's 15.81. About 15.55-15.7 ms on the runs' usual spread; the aim is 15.5.

## Series a49: the batch bytes and the layer's lock (2026-12-02 from 12:05)

- **What they were:** two pieces of the D3D layer's per-call cost in the console profile P14 (`prof_407`, Docks B-2).
  - A batch's bytes were a `std::vector<uint8_t>`. `Delta` appends an 8-byte head and an 8- or 16-byte value for each
    state change, `Put` a 4-aligned block: each `insert` went through `_M_range_insert` and a call of `memcpy` per
    piece, 0.6 % of the title thread.
  - The layer's lock was a `std::recursive_mutex`. On the Switch every call into the layer went through
    `pthread_mutex_lock`, `rmutexLock` and `mutexIsLockedByCurrentThread` before libnx's `Mutex`: 0.4 % of the title
    thread, besides the `Mutex`'s own lock and unlock.
- **The changes:**
  - `src/d3d/render_thread.cpp`, `ByteBuf`: an append is a room test and a copy the compiler makes in place when the size
    is known. It grows by doubling (from 4 KB, `realloc`) and keeps its room across `clear()`, as the vector did. The
    bytes written are the same: `Put` pads to 4 with zeros, `Delta` writes the head then the value.
  - `src/d3d/d3d8.cpp`, `LayerLock`: recursive, the owner test in place (the thread's handle against the owner field);
    only the outermost lock and unlock reach the `Mutex`. The owner field holds a thread's handle only while that thread
    holds the `Mutex`, so only the owner can find its own handle there. Elsewhere it is `std::recursive_mutex`. The
    unused `Lock()` accessor went (declared in the SDK's `xdk/d3d8.h`, no callers). libnx's single headers need an
    `extern "C"` wrap; only `<switch.h>` makes it itself (the first link failed on C++ names).
- **The layout fix (`tools/section_order.py`, `config/section_order.ld`):** the ordering file had the D3D layer's 13 HLE
  entry points (SetTransform, DrawIndexedVertices, SetStreamSource, ...) in the "game" group, before the natives, since
  the tool's addr2line names them by the guest address. A change to the layer's lock then moved every native and
  library function. The tool now reads `game.toml`'s [symbols] and finds the `HLE_x(NAME` or `GUEST(NAME` line that
  defines each; all 13 resolve to `d3d8.cpp` and go in the "d3d" group. Both sides of the A/B were built with the new
  order: CQ_base dc63d19e (the committed code, 28,395,426 bytes) and CP_buf a62b2426 (the same with the two changes,
  28,399,522 bytes). Their symbol maps still differ at 45 runtime-group functions after the render thread's
  `std::thread` lambda, which the tool places in "runtime" (it belongs in "d3d"; a later fix).
- **Checks:** PC Docks B-2 (mp_337): 0 errors, 0 warnings, the in-place reference-count check 7.4 million, 0 differ.
  Emulator (mp_166 CO_buf, mp_167 CP_buf, Rooftops-1): 0 errors, 0 resource waits; the one warning is the absent
  settings file of a run without one.
- **The A/B:** ABBA on two NROs (the changes have no in-run switch), `none30.toml` b6a61f18, Docks B-2, handheld at
  1020 MHz, cap 30.
- **Results (12:05-13:37), the title thread's work a frame over the seven in-level halves:**

  | Run | NRO | ms |
  | --- | --- | --- |
  | U1 | CQ_base | 15.832 |
  | U2 | CP_buf | 15.763 |
  | U3b | CP_buf | 15.754 |
  | U4 | CQ_base | 15.887 |

  **0.101 ms less with the changes** (15.759 against 15.860), both CP_buf runs below both CQ_base runs; every run 0
  errors, 0 resource waits. U3 did not count: its A on Docks B-2 came 27 s after the list was reached, the menu's
  attract film started instead and the log loaded no level; U3b repeated it at once. U2's close waited about 40
  minutes at the close dialog for the user's leave (the session's permission check had refused the step); its halves
  were already logged.
- **Kept.** CP_buf a62b2426 is the committed code. Docks B-2 at 1020 MHz now about 15.75 ms; the aim is 15.5.

## Series a50: a node's box against the camera's planes, 0xCD040, as a native (2026-12-02 from 12:30)

- **What it is:** 0xCD040 was 1.95 % of the title thread in the console profile P14 (`prof_407`, CJ_htab, Docks B-2),
  the second-largest recompiled function after 0x138CA0. Its one caller 0xCDAE0 (a node's visibility test) calls it
  after the sphere test 0xCD240 when the node asks for the box test (flag 0x04 of +0xEC). It makes the box's eight
  corners from its two ends (the node's virtuals +0x28 and +0x2C, 0xCC160 and 0xCC180, node+0xD0 and +0xDC) in eight
  12-byte temporaries at 0x4E7DF8, puts each corner into world space (0xCCE40 first when the world matrix is stale,
  then 0x117E0 in place), and tests it against each plane the caller's mask selects (the camera's count at +0x3D4, the
  planes from +0x218, 0x1C bytes each: normal, then a point). A corner is outside when n.c - n.p > 0. The mask gets
  every plane any corner is outside of; al is 1 unless all eight corners are outside one plane.
- **Where its time went (P14, by line):** the x87 work's bookkeeping. For every plane tested the recompiled code stores
  three x87 stack registers in the context (12 % of the function) and calls `x87_compare` for the condition bits (12 %),
  besides the compare itself (10 %); the products and sums are the rest, with 0x117E0's native (7 %).
- **The change (`src/game/native_math.cpp`, `BoxPlanes`):** the same work in the same order with the same reads and
  writes of guest memory and the same arithmetic (`R(dbl, ...)` as the other natives: the precision control as the
  context holds it). The x87 values stay in host registers: only the last plane's three registers and condition bits
  reach the context, before a call of 0xCCE40 (which could see them) and at the end. The registers as the original
  leaves them (eax the all-outside mask with al set when it is 0, ecx past the last corner's planes, edx the mask, esp
  past the arguments); its frame lies below that esp, dead, not made. Taken when the virtuals are 0xCC160 and 0xCC180,
  the box needs no update (flag 0x1000) and the mask's word lies clear of the frame; anything else runs the original.
  Its own register entry `__reg__sub_000CD040`, in place at 0xCDAE0's call; `ab_target "box"` runs the original in B
  halves.

- **The shadow check (`BoxShadow`):** the native, then the original from the same state; the registers handed back, the
  temporaries, the mask's word and the context compared. When the node's world matrix is stale both call 0xCCE40, so
  the node's and its parents' matrices and flags (+0x68 to +0xF0) are kept, put back and compared too. The context is
  compared as `Shadow` compares it: everything before the x87 registers (the condition bits among it), the two slots
  from the top a caller can hold (as for 0x117E0, which uses the other six), mm / xmm. The first runs compared every
  slot and found st[2] differing in 9 calls of 10: under the check the original's call of 0x117E0 runs the recompiled
  one, which leaves its own values in the slots below the top (dead once it returns; the console runs 0x117E0's native
  there, which leaves them as they were).
- **0xCD040 finds the world matrix stale in 4 calls of 5** in Docks B-2 (446,067 of 545,193): 0xCCE40 is mostly
  reached from here.
- **Checks:** PC `test_shadow`, Docks B-2 (mp_341): 545,193 calls compared, 0 differ (446,067 through the stale
  path); every other check 0 differences; 0 errors.
- **The emulator stopped at startup (CR_boxvis, emu_cr), and why:** Ryujinx ended within a second of the game's start
  with "Stack overflow." (its fault report reading guest memory, faulting, reporting again), the game's log empty; the
  build before (CP_buf, a49 only) ran the same check clean when run again (emu_cp2, mp_169: 1,434 lines, 0 errors, the
  autosave written). The cause was not in the game's code but in where its thread-local storage lies: Ryujinx's
  scheduler names a thread by reading an nn::os thread type through the TLS page's word +0x1F8, which in a libnx
  program is libnx's own pointer to the thread's TLS block (less 0x10); for "version 0" it then takes the u64 at the
  block's +0x198 for the name's address. The block ends with libnx's 1025-byte path buffer (the last path opened).
  BoxShadow's three `static thread_local` vectors (with their guards, 0x70 bytes) moved the buffer from +0xE8 to
  +0x158, so +0x198 fell 64 bytes into the path: the first path longer than that was read as an address. The console
  never reads it. **Decision:** the shadow checks' buffers (BoxShadow's and a48's TreeShadow's) are locals, not
  thread_local (only the PC's shadow mode runs them): the buffer moves back up, further from +0x198 than before; and
  `tools/check_tls.py` (run by `ferramentas/build_switch.sh` after every Switch link) prints what covers the two places
  Ryujinx reads and warns when the name's place lies less than 160 bytes into the path buffer (CP_buf's 176 bytes
  passed every emulator check so far).
- **Checks after the fix:** PC `test_shadow`, Docks B-2 (mp_343, with a51 and a52): 485,496 calls compared (397,224
  through the stale path), 0 differ; every other check 0 differences, 0 errors. Emulator (CS_boxvis e5a7b9d9, emu_cs,
  mp_170): 1,434 lines, 0 errors, the autosave written. `check_tls.py`: the path buffer at +0x68, +0x198 304 bytes in.
- **The console A/B** (Docks B-2, handheld at 1020 MHz, cap 30, `box30.toml` 8c8d266f: B halves run the original):

  | Run | NRO | native (A) | original (B) | less |
  | --- | --- | --- | --- | --- |
  | V1 | CS_boxvis e5a7b9d9 | 15.461 | 15.552 | 0.091 |
  | V5 | CT_node 464698ae | 15.574 | 15.659 | 0.085 |

  Every adjacent pair of halves the same way in both; 0 errors, 0 resource waits. The control V3 (CT_node,
  `none30.toml`) was flat (A 15.481, B 15.479).
- **Kept**, with its in-run switch (`ab_target "box"`).

## Series a51: a prefetch at the head of 0x138CA0's object walk (2026-12-02 from 12:45)

- **What it is:** 0x138CA0 was 2.33 % of the title thread in the console profile P14 (`prof_407`, Docks B-2), the
  largest recompiled function there. Inside it a walk over a list of objects (ebx the node: next at +0, object at +8;
  the head from 0x2EFDD0, as the walks of 0x23BFC6 and 0x13E150) tests each object's byte at +0x11D, and where it is
  set 0x235A30 reads the object's word at +0x110; most objects go no further. The byte's load was 18 % of the
  function's samples (the line after it 5 %), 0x235A30's load another 4 %: a chain of misses, one object a pass.
- **The change:** a `[[hook]]` at 0x138ED4, the walk's head (`src/game/mp.cpp` `MpPrefetchVisList`), as series a32's
  `MpPrefetchCastList`: the next node's line prefetched, and from it (prefetched one pass before) the node after that
  and the next object's line holding +0x110 and +0x11D. Prefetches and reads of nodes the walk reads anyway: nothing
  the game computes changes. The code regenerated from the config (two sites: 0x138CA0 and its continuation 0x138E1A,
  both with the node in ebx). `ab_target "pfvis"`: the B halves do nothing there.

- **Checks:** PC `test_shadow`, Docks B-2, with a50's native in (mp_342): 0 errors, every check 0 differences.
  Emulator: with a50 (CS_boxvis, mp_170) and with a52 (CT_node, mp_171), 0 errors.
- **The console A/B** (Docks B-2, handheld at 1020 MHz, cap 30, `pfvis30.toml` 385fd709: B halves skip the hook):

  | Run | NRO | prefetch (A) | none (B) | less |
  | --- | --- | --- | --- | --- |
  | V2 | CS_boxvis e5a7b9d9 | 15.558 | 15.580 | 0.022 |
  | V6 | CT_node 464698ae | 15.626 | 15.650 | 0.024 |

  Small, but all 12 adjacent pairs of halves the same way; 0 errors, 0 resource waits. Less than the profile's share
  suggested (the byte's load was 18 % of 0x138CA0's 2.3 %, about 0.06 ms): the walk's misses are only partly hidden
  one node ahead.
- **Kept**, with its in-run switch (`ab_target "pfvis"`).

## Series a52: prefetches at the head of 0xCD340's walk over a node's siblings (2026-12-02 from 13:00)

- **What it is:** 0xCD340 (1.97 % of the title thread in P14, `prof_407`, Docks B-2) walks the scene tree: for a node
  (esi) it tests the flags at +0xEC, brings a stale world matrix up to date (0x11990 copies the local one from +0x38 to
  +0x68, the parent's at +0x100 multiplied in, +0x98 the inverse), runs the node's virtuals, recurses into the first
  child ([esi + 8], 0x21950) when the node is visible, then moves to the next sibling ([esi + 0xF8]) and loops back to
  0xCD347. By line in P14: the flag byte's load 8.5 %, 0x11990's copy 14.2 %, the vtable's load 3.7 %: each node's
  lines are first touched there.
- **The change:** a `[[hook]]` at 0xCD347 (the loop head, reached at entry and from each sibling; esi the node;
  `src/game/mp.cpp` `MpPrefetchNodeWalk`), as series a51's: the next sibling's and the first child's lines prefetched
  (a node spans 0x104 bytes: +0x00, +0x40, +0x80, +0xC0, +0x100), their addresses read from the node's own +0x08 and
  +0xF8 (words the walk reads anyway). The sibling is reached after the whole subtree below this node, the child after
  this node's own work. Prefetches only: nothing the game computes changes. `ab_target "pfnode"`: the B halves do
  nothing here. The code regenerated from the config: one site (x86_recomp.12.cpp), the registers synced into the
  context before the call as for the other hooks.
- **Checks:** PC `test_shadow`, Docks B-2, with a50, a51 and the shadow buffers as locals (mp_343): 0 errors; every check
  0 differences (0xCD040's native 485,496 calls, 397,224 through the stale path; the subtree mark 2.8 million).
  Emulator (CT_node 464698ae, emu_ct, mp_171): 1,436 lines, 0 errors, the autosave written; `check_tls.py` clean.
- **The console A/B** (Docks B-2, handheld at 1020 MHz, cap 30, `pfnode30.toml` d732bbb8: B halves skip the hook):

  | Run | NRO | prefetch (A) | none (B) | less |
  | --- | --- | --- | --- | --- |
  | V4 | CT_node 464698ae | 15.616 | 15.669 | 0.053 |
  | V7 | CT_node 464698ae | 15.452 | 15.502 | 0.050 |

  All 12 adjacent pairs of halves the same way; 0 errors, 0 resource waits. Both runs had one long frame (299 ms) in
  half 5, the level's load (the control V3 had a 3 s one there): outside the halves compared.
- **Kept**, with its in-run switch (`ab_target "pfnode"`). CT_node 464698ae is the committed code (a50, a51, a52).
- **Where Docks B-2 stands at 1020 MHz:** the control V3 (all on) 15.480 ms, V7's all-on halves 15.452: at or under
  the 15.5 aim (the runs drift by up to 0.16 ms between them: V4's all-on halves were 15.616).

## Release 0.1.45: Docks B-1 and B-2 off the 1224 list (2026-12-02 from 14:50)

- **What it holds:** d0dd8ac (series a49 to a52: the batch bytes as ByteBuf and the layer's lock inline; the box
  against the planes 0xCD040 as a native; the prefetches at the heads of 0x138CA0's object walk and 0xCD340's node
  walk; the shadow checks' buffers as locals, and `tools/check_tls.py` in the Switch build). The release NRO is
  CT_node 464698ae (`build/mp-rc-lto`), the code the a52 A/Bs ran.
- **Where the headroom stands:** Docks B-2, handheld at 1020 MHz, cap 30: about 15.45-15.5 ms of title-thread work a
  frame with everything on (V3's control 15.480, V7's all-on halves 15.452), the aim of about 15.5 reached. The four
  changes together came to about 0.27 ms (a49 0.10 by ABBA, a50 0.09, a51 0.02, a52 0.05 in-run).
- **Release checks with the shipped settings** (handheld at 1020 MHz, cap 60; `ship145.toml` 34ba9a8b = `ship.toml`
  with `cpu_clock_levels = 'p1_l4-1'`: the Docks B levels at the system's clock):
  - **R1, Docks B-2** (mp_426): every half at 16.67, title thread 16.052 ms a frame, every in-level 5 s window 60.00
    fps, longest frames 18-19 ms. One 258 ms frame in the load half. 0 errors.
  - **R2, Docks B-1** (mp_427): every half at 16.67, title thread 15.616, every in-level window 60.00, longest 18-20 ms.
    The windows under 60 were all before the level. 0 errors.
  - **R3, Resume Game without developer mode** (mp_428; the package's own settings file ee6c40e2): the latest
    autosave, in Docks B-1, loads; 0 errors; every in-level 5 s window 60.0 fps, longest 18-22 ms, the game's part of
    a frame 13.9 ms. No line at the right edge; the menu and play screenshots are as before.
  - **D1, Docks B-1 docked** (mp_430; `ship145.toml`, the user docked the console): the CPU held at 1785 MHz
    (1780-1790), every half at 16.67, title thread 10.021 ms a frame, every in-level 5 s window 60.00 fps, longest
    frames 18-19 ms, 0 errors. The level's first frame took the renderer 51 ms (its shaders read from their own
    files: series a53).
- **Decision (mine, within the user's 60 fps aim and "stock CPU and RAM clocks"):** 0.1.45's shipped settings drop the
  1224 MHz raise for Docks B-1 and B-2: `cpu_clock_levels = 'p1_l4-1'` in `package/MPayne-nx.toml` and
  `MPayne-nx_play.toml`. Both levels now hold 60 at the system's 1020 MHz in handheld with about 0.6-1.0 ms of
  title-thread time to spare. Rooftops and Alleys-1 keeps it: its opening ran 45-55 fps at 1020 (P11), and that
  stretch is the next piece of headroom work. `configs/MPayne-nx_stock.toml` stays as it was (an empty list).

## Series a53: the shader cache in one file (2026-12-02 from 15:25)

- **What it is:** the level-start pauses. In the docked Rooftops-1 run D5 (mp_357) the renderer's long frames of 129 and
  231 ms spent 0.1-0.3 ms on textures, 0.0-0.1 on assembly and 0.1-0.3 on commands: the rest went to shaders. The
  5 s reports around them counted 16 and 20 shaders "from the cache" (and one compiled, 64 ms), and the programs went
  from 20 to 41. A cached shader is its own file in `shadercache/` (`<hash>_dk3.bin`), opened and read on the render
  thread at the first draw that needs it. On this console's card that folder holds 1,010 files (505 DKSH, 1.9 MB, and
  505 SPIR-V): about 10 ms a file (231 ms = 64 + 16 x 10.4). The release checks show the same at the Docks levels'
  first frame: 62 ms (R1, Docks B-2) and 78 and 70 ms (R2, R3, Docks B-1) handheld, 51 ms docked (D1), with 22-24
  cache files read in each run.
- **The change (`host-switch/dk_backend.cpp`):** `shadercache/pack_dk3.bin` holds every cached shader: "MPPK", the
  cache version, then for each shader its hash, size and a check of its bytes (`gpu::Hash`'s low half) and the bytes
  of its own file. `Init` reads it whole (`LoadPack`; a missing pack, an older version's or a tail cut short is
  marked to be written again, whole, with the entries that were whole). `LoadCached` takes a shader from the pack
  when it is there; else from its own file as before, and that shader joins the pack in memory (`AddToPack`). A
  compiled shader goes to both its own file (as before) and the pack. The own files stay: they are the fallback, and
  what an older build reads. The shaders are the same bytes either way: the picture cannot change. The 5 s report
  counts shaders compiled, from the pack and from their own files (with the time).
- **When the card is written, and why** (PK1: PK2_pack c6485821, `ship145.toml`, Docks B-1 handheld, mp_429; 0
  errors): the card's writes are far slower than its reads. Making the new pack at `Init` took 924 ms; each append at
  a frame's end took 24-220 ms; the level's first frame was 272 ms (12 shaders from their own files, 62 ms, then a
  202 ms append) against 78 in R2. **Decision:** the pack is written only while a level loads, never in a frame of
  play. The game presents no frame during a load (R3: the load was one 1.5 s frame), so the write cannot wait for the
  next present either: `app::LevelLoading()` (new in `app.h`; called by `MpStartReplay`, at each level's load and at
  boot for sharedDB.max) runs the renderer's hook (`host::g_level_loading`, a function pointer set by the deko3d
  backend's `Init` and cleared by its destructor, so the other renderers link without it) on the title's thread,
  inside the load. The pack's members are under a lock: the bytes to write are copied under it and written outside
  it (`FlushPack`: the new tail appended, or the whole pack to a temporary file and renamed over the old one). The
  PC's and the SDK's `LevelLoading` do nothing.
- **The catch-up:** a shader read from its own file reaches the pack's file only at the session's next level load, so
  a session of one level (Resume Game, play, close) would read that level's shaders from their files every time.
  Writing when HOME is pressed is not possible here (the host has no focus handling, and the system suspends the game
  while the Home menu shows). Instead `CatchUpPack`, once a session at its first level load (sharedDB.max at boot):
  the folder is listed (`opendir`), every `<hash>_dk3.bin` the pack lacks is read, checked (`ParseCached`) and joins
  it, and that load's write puts them on the card. The first time it reads a card's whole cache (483 files here,
  about 2.8 ms each in one pass) under the boot's loading; after that only the folder's listing and the few files
  new since.
- **Bugs found on the way:** (1) the first build (PK_pack 2e3c1377, emulator mp_172) never made a pack: with no file
  to read, the entries kept and read were both 0 and the "write it again" test passed. Fixed with `good < 8 ||
  good != read`. (2) The catch-up first found nothing (emulator mp_175 with `directory_iterator`, mp_176 with
  `opendir`, which listed 1,113 entries and matched 0): the name test checked `strtoull`'s end pointer against a
  `substr()` temporary destroyed at the end of its statement. Fixed with a named local string.
- **Checks:** the PC build links. The emulator: PK2 made the pack from its own files (mp_173: 134 shaders, 427 KB,
  every entry whole) and the next run took every shader from it (mp_174, 0 from their own files); PK6_hex
  (9c661652, mp_177): the catch-up listed 1,113 entries, found 556 cached shaders and added 422 in 1.7 s, the pack
  556 entries and 2.2 MB, then 131 shaders from the pack and 0 from their own files. `check_tls` clean (+0x68). 0
  errors in every run.
- **The console** (`ship145.toml`, 1020 MHz handheld or 1785 docked, cap 60):

  | Run | Build | Level | Result |
  |---|---|---|---|
  | D1 (mp_430) | CT_node 464698ae | Docks B-1, docked | the base: 22 shaders from their own files, the level's first frame 51 ms |
  | PK1 (mp_429) | PK2_pack c6485821 | Docks B-1, handheld | writes at a frame's end: 924 ms create, 24-220 ms appends, first frame 272 ms |
  | PK3a (mp_431) | PK3_load fccf5221 | Docks B-1, docked | 22 from the pack (read 17.6 ms), 0 from files, no renderer frame over 20 ms |
  | PK6a (mp_432) | PK6_hex 9c661652 | Docks B-1, docked | catch-up 505 found, 483 added in 1.37 s; the write 1,847 KB in 99 ms; 22 from the pack; longest renderer frame 20.0 ms |
  | PK6b (mp_433) | PK6_hex 9c661652 | Docks B-2, docked | pack read 65 ms (505 shaders); catch-up 21.7 ms, 0 added; 24 from the pack; longest 20.2 ms |

  0 errors in each; every in-level 5 s window 60.00 fps in PK6a and PK6b. One big write is fast (1.8 MB in 99 ms):
  PK1's slowness was the open and close of each small append. PK3a had two frames not from this change: a 1.1 s game
  frame before the level-start autosave (D1 had 205 ms there; the game's own load, the pack's hook returning at once)
  and one 149 ms frame at 312 s on the present's side (no game, renderer or file activity around it).
- **Kept** (for 0.1.46): a level's first frame goes from 51-78 ms to about 20 ms once the pack holds the level's
  shaders. A new player's first meeting with a shader still compiles it (about 64 ms); from the next level load on it
  comes from the pack.

## Series a54: no shader files made in a frame of play; the folder looked at once (2026-12-02 from 17:20)

- **R4 and R5, Resume Game docked with the pack build** (PK6_hex 9c661652, the package's settings ee6c40e2, no
  developer mode): R4 (mp_434) is not a check. This build reached the main menu about 4 s sooner than 0.1.45 (the
  boot's load frame 7.8 s against R3's 10.9 s), and the script's A at 100 s came after the menu's 30 s idle timer had
  started the attract cinematic, so no save loaded. R5 (mp_435) pressed A at 86 s: Docks B-1 loaded, 0 errors,
  every in-level 5 s window 60.00 fps, longest frames 17-18 ms, the game's part 10.0 ms; at the load 14 shaders from
  the pack, 0 from their own files, 0 compiled; no line at the right edge. In both, the boot's catch-up added nothing
  but took 604 and 711 ms (PK6b: 21.7 ms). C2 below shows that time is not the listing's.
- **What else the pack build still wrote in play:** a shader the pack lacks (a new player's every shader, or one first
  seen mid-level) was translated (glslang), its SPIR-V written to its own file (`vkshader::Store`: a new file and a
  rename), compiled (uam, the "compiled (64 ms)" of the reports, which timed only this part), and its DKSH written to
  its own file (a second new file and rename), all on the render thread inside a frame. Before the translation,
  `vkshader::Load` also tried to open the SPIR-V file (a miss on the card). PK1 showed what a small write costs on
  this card (24-220 ms an append).
- **The change:** a compiled shader goes to the pack only (in memory, on the card at the next level load); the
  deko3d renderer neither reads nor writes SPIR-V files (`vkshader::Init(..., Files::None)`; the GL and Vulkan
  renderers keep theirs). Older builds' own files are still read when the pack lacks a shader. If the pack's file
  cannot be written (a failed write), new shaders get their own files again for the rest of the session. The pack's
  magic becomes "MPPC" once the catch-up has taken in the folder's own files (written in the same load's write: in
  the whole file, or as one byte in place after the append); a pack marked so skips the catch-up, so later sessions
  do not list the folder (about 20 ms: see C2). A cut pack is written again unmarked (the folder looked at once more).
  Test switches in
  `dk_flags.txt`: "ownfiles" (the old way: own files and SPIR-V files), "recompile" (nothing taken from the pack or
  the files). The 5 s report now times a new shader whole and the own files' writes.
- **The first build's checks** (N54_pack 5b97fe14, the emulator, Rooftops-1 through the developer menu): E1 (mp_178)
  read the PK6_hex pack (556 shaders), caught up (0 added, 9.1 ms) and marked it ("MPPC", one byte in place); E2
  (mp_179) read it marked and listed nothing; 0 errors in both, every shader from the pack. **E3** (mp_180, the cache
  folder moved aside: a new player's first run): 128 shaders compiled, 0 own files written, but only the 18 compiled
  before a level load reached the pack's file (8 at boot, 10 at Rooftops-1's load). The level's shaders come at its
  first draws, after the load's write, and the session ended with no later level load: about 110 compiled shaders
  were lost, to be compiled again the next time. A player who closes the game mid-level would compile them every
  session. Before a54 their own files kept them.
- **Decision: a second write point, the game's saves.** A save is a long frame already (205 ms at Docks B-1's
  level-start autosave in D1, 1.1 s in PK3a), and the game saves at each level's start (its checkpoint autosave) and
  whenever the player quick-saves. `app::SaveWritten()` (new in `app.h`) is called when a file the title wrote on
  its save drive (U:) is closed (`files.cpp`, the file's destructor); the Switch host runs the same hook as at a
  level load (`host::g_write_point`, renamed from `g_level_loading`; one caller at a time). The PC's and the SDK's
  `SaveWritten` do nothing. `CloseHandle` (`objects.cpp`) now lets the object go after its lock: a file's last close
  (fclose with the writes its stream gathered, and now the pack's append after a save) ran under `g_handles_lock`,
  which every other thread's handle lookup takes.
- **The save point's check** (N54b_save 2e7aafc6, the emulator, the cache folder moved aside again; E4, mp_181; 0
  errors): 130 shaders compiled; the pack's file got 8 at boot, 10 at Rooftops-1's load and, after the level's
  checkpoint autosave at 147 s, 116 (346 KB in 1.3 ms). The 14 compiled after the autosave wait for the next save or
  level load. The log line now says which of the two wrote (the hook's argument: N54c_fix e58f7a33).
- **The console** (N54c_fix e58f7a33, docked at 1785 MHz; 0 errors in each):

  | Run | How | Result |
  |---|---|---|
  | C1 (mp_436) | Resume Game, the package's settings, the real cache | catch-up 0 added in 717 ms, the pack marked (one byte, 8.6 ms); every in-level window 60.00, longest 18 ms |
  | C2 (mp_437) | the same again | the pack read marked (64 ms), no catch-up; every in-level window 60.00, longest 17-18 ms |
  | F1 (mp_438) | "ownfiles", an empty cache folder, Docks B-1 through the developer menu | new shaders' own files: 138 ms for 2, 159 for 2 and 442 for 6 at boot and the menu; at the level's start 658 ms of the 1,085 ms the 12 new shaders took |
  | F2 (mp_439) | no flag, an empty cache folder, the same | the same shaders: 98, 55 and 154 ms at boot and the menu, 443 ms for the 12 at the level's start, 0 ms of files; the pack after the level-start autosave (22 shaders, 29 ms); the late windows 60.00 |

  A new shader's two files cost 55-79 ms on this card, on the render thread inside a frame (F1); a54 takes that out
  (F2). The level's first window had a 1.0-1.1 s frame in both F1 and F2: the game's own (the title thread's
  "longest game"), not the shaders'. The boot's 0.6-0.7 s is not the listing: from the boot load's start to the
  menu music's open, C1 (with the listing) and C2 (without) took the same time, and in C2 the next file open waited
  instead (0.64 s): a stall of the card at that point. The listing itself is about 20 ms (PK6b). The test folders
  `shadercache.t54a` (F1's own files, 45 entries) and `shadercache.t54b` (F2's pack, 39 KB) stay on the console's
  card beside the real one, and `dk_flags.txt.off`: nothing is deleted there.
- **What it costs now:** a shader first compiled after a session's last save or level load, in a session that ends
  then, is compiled again the next session (before, it was read from its own file, about 10 ms).

## Release 0.1.46: the shader pack (2026-12-02 from 18:50)

- **What it holds:** 06ba99c (series a53 and a54: the shader pack, written at level loads and after saves; no own
  files for new shaders; `CloseHandle` letting objects go after its lock). The release NRO is N54c_fix e58f7a33
  (`build/mp-a54c-lto`), the build the a54 console runs used. The settings are 0.1.45's (`package/MPayne-nx.toml`
  ee6c40e2).
- **Release checks** (docked at 1785 MHz): R6, Docks B-2 with `ship145.toml` (mp_440):
  every half at 16.67, title thread 10.461 ms a frame, all 45 in-level 5 s windows 60.00 fps, longest 17-18 ms, 0
  errors. Docks B-1: C1 and C2 (Resume Game without developer mode, the package's settings: every in-level window
  60.00, longest 17-18 ms) and F2's late windows (60.00). 0 errors in each.
- **Handheld checks** (2026-12-02 from 21:50, the console undocked; N54c_fix e58f7a33, `ship145.toml`, developer
  mode on for the level menu, 1016-1021 MHz; the pack read marked, 505 shaders, 65-73 ms; 0 compiled; 0 errors in
  each):

  | Run | Level | Halves | Title thread a frame | 5 s windows in the level |
  |---|---|---|---|---|
  | R7 (mp_441) | Docks B-2 | 7-13 all 16.67 | 16.095 ms (0.1.45's R1: 16.052) | 47 at 60.00 after the load's, longest 18-19 ms; one 249 ms frame at the level's first frame (GPU 234 ms; R1 258) |
  | R8 (mp_442) | Docks B-1 | 6-13 all 16.67 | 15.811 ms (0.1.45's R2: 15.616) | one at 55.7 with a 274 ms game frame at the level-start autosave (R2: the same window, 55.7 and 275 ms), then 45 at 60.00, longest 18-21 ms |

  The title thread's 0.04-0.20 ms against 0.1.45 is between sessions on different days' builds, not an A/B; both
  levels keep 0.5-0.9 ms under the 16.67 line. Nothing was written after R8's autosave (no new shaders). In R7 the
  levels screenshot lagged the cursor: one DDOWN overshot to Punchinello's Restaurant-1 and one DUP brought it back,
  read on a screenshot before the A.

## Played fights: the user's sessions U1 and U2 (2026-12-02 from 22:20)

- **Why:** every console check so far stood still at a level's start (no input). The user played Docks B-1's fights
  on the shipped 0.1.46 card, handheld at the console's own clock (1017-1022 MHz; Horizon-OC's hold, a39), from
  Resume Game.
- **U1** (mp_443, the shipped settings, 0 errors): calm play 60.00 fps per 5 s window (the game 13.6-16.5 ms a frame);
  fights 30-47 fps per window (the game 16.9-21.3 ms), a steady 30 in two windows (the adaptive cap). No card reads
  and no long renderer frames in the fights. Five shaders were new at the first gunfire (the standing runs never
  fired: 55-140 ms each, a 206 ms renderer frame); none reached the pack's file, since the session had no save and
  no level load after them: the reload after Max's death (266-271 s, a D3D Reset) does not pass `MpStartReplay`.
  To do: a write point at that reset too.
- **U2** (mp_444 with `prof_444.bin`: `prof_fight.toml` 0eb15ecc, the shipped settings plus the profiler from 60 s and
  the 30 s halves' log; 0 errors): 21 fight windows (198 s, 30-48 fps, the game 22.5 ms a frame with its waits) and
  18 calm ones (90 s, 60 fps, 14.85 ms). What the adaptive cap weighed (the title thread's own CPU time, the kernel's
  tick count) was 16.6-17.4 ms a frame over 300-frame spans in the fights against 14.2-16.0 in calm play; the halves'
  cpu figure 16.8-17.9 ms in the fight-heavy halves against 14.4 in the calmest. The GPU took 5.4 ms a frame and the
  render thread 2.5 in the fights, as in calm play. The rest of a fight frame is waiting: in `Threaded::Present` for
  the frame before (the swap at 30 with the cap down, or a missed vblank) and some `WaitResource` (0.8-2 ms a frame in
  some windows).
- **The profile** (the title thread, slot 0; fight and calm windows split by the log's 5 s windows; the profile's
  `when` counts from the profiler's start at boot, not from `profile_after`): with the waits left out, the work's
  make-up is nearly the same in fights as in calm play. Scaled to 17.0 and 15.0 ms, no function adds more than
  0.12 ms in a fight (N220230 +0.12, sub_001A9A20 +0.11, sub_0010CCE0 +0.07, Full2FC3C0 +0.06, sub_00236550 +0.05
  and a long tail). A fight is more of everything (more characters animated, thinking and shooting), about 2 ms a
  frame over calm play, which itself is at 14-16 ms.
- **What it means:** Docks B-1's fights need the title thread about 12-15 % faster at 1020 MHz to hold 60 with a
  margin (17.4 ms to 15), the size of the gains of 0.1.29-0.1.45 put together, and spread the same way: broad
  improvements to the recompiled code and natives, not one hot spot. Most of them can be measured standing still
  (the same code takes the same share), with a played fight to confirm. 1224 MHz would cover it (17.4 ms at 1020 is
  about 14.5 at 1224) on a console without Horizon-OC's hold; on this console the raise is void (a39). Docked (1785
  MHz) the same work comes to about 10-11 ms: not measured in a fight. Other levels' fights: not measured (Docks B-1
  and B-2 are the heaviest standing).

## Series a55 and release 0.1.47: the reset write point, Docks B back on 1224 (2026-12-02 from 23:40)

- **The user's decision** (after U1 and U2): "for step one, lets just run with that. the margins are so small, we can
  take a look at it on the next revision if its a problem. I'm fine with those readings for now. Lets complete step2,
  step 3 should be okay, no need for that. we'll wait on the reviews from others." So: no trimming series for the
  fights now, no played confirmation pass; the two small fixes (step 2) and a release.
- **The change** (b8ed4c6): `app::ResetAdaptive`, the game's D3D Reset, is the renderer's third write point
  (`host::g_write_point` 2; the log says "at the game's device reset"), called before the D3D layer's lock is taken
  (`d3d8.cpp`). The game resets at each level start (a loading-screen reset, format 11, then the level's, format 12),
  at each reload after a death (the same pair, with no `MpStartReplay`: U1's reload at 271 s wrote nothing) and around
  comic pages; each is a long frame already. The pause menu is no reset (T1). A reset does nothing while the folder's
  catch-up is still to come: that stays with the boot's first level load (sharedDB.max), and the boot's earlier resets
  fall under the intro. `FlushPack` takes the reason as an int.
- **The settings:** `cpu_clock_levels = 'p2_l2b-1, p2_l2b-2, p1_l4-1'` again in `package/MPayne-nx.toml` and
  `_play.toml` (0.1.45 had left only Rooftops-1): Docks B-1's fights take the title thread 16.6-17.4 ms a frame at
  1020 (U2), about 14.5 at 1224. The header comment says why.
- **Checks** (N55_reset c9923bc8, `build/mp-a55-lto`; handheld; 0 errors in each; the PC build compiled):

  | Run | How | Result |
  |---|---|---|
  | T1 (mp_445) | Resume Game, the package's settings (7613e749), no developer mode; ZR eight times, then PLUS | 1 shader compiled at the shots (78 ms, a 205 ms frame); the pause menu opened with no D3D Reset: nothing written; 1224 asked at Docks B-1's load, Horizon-OC back to 1020 four times in a minute (the keeper left it) |
  | T1b (mp_446) | the same, then the pause menu's Load Last Game (the game asks A to confirm) | the shot's shader compiled again (77 ms; T1 had not kept it); at the reload's loading-screen reset "shader pack written at the game's device reset: 506 shaders, 2 KB, 43.8 ms"; `pack_dk3.bin` 1,931,448 -> 1,934,288 bytes; in-level windows 60.00 apart from the compile and the pause menu's own 264 ms frame |
  | T2 (mp_447) | Docks B-2 through the developer menu, `ship147.toml` (88f8b0a5: the package's settings and the halves' log) | the pack read with 506 shaders; 1224 asked, reset to 1020 once, then held 1221-1225 MHz all run; halves 6-12 all 16.67, title thread 13.939 ms a frame (R7 at 1020: 16.095); 45 in-level windows 60.00, longest 18-20 ms |

  On this console Horizon-OC's hold (a39) is not steady: T1 ended at 1020, T2 at 1224.
- **Release 0.1.47:** the NRO is N55_reset c9923bc8 (`build/mp-a55-lto`, from b8ed4c6), the settings 7613e749. Not run:
  docked (nothing in it changes there: the level list's 1224 is under the docked floor of 1785) and a played fight
  (the user's decision).

## Series a56: shader_async, a tester's first-play pauses (2026-12-04)

- **The report:** the first outside review of 0.1.47: "quick pauses on occasions, more on fight scenes", with two phone
  clips (a Switch Lite in handheld, 30 fps video). Taken frame by frame with the phone's shake removed, the clips hold
  six freezes of 50-170 ms in some 20 s of play, most in the frame before an effect appears for the first time (a
  muzzle flash, a shotgun blast), and one of about 250 ms under "Auto saving" (the known save frame). The tester's
  card has no shader pack yet: every effect seen for the first time builds its shaders at the draw that needs it, the
  frame waiting (translation and uam, 55-85 ms a shader at 1020 MHz in earlier logs). This console's pack holds 506
  shaders, so no run here showed it.
- **The user's decision** (offered: building shaders on the spare core, a separate setting, effects a few frames late
  on first sight; or shipping a pre-built pack): "Option 1 please. Continue working."
- **The change:** `shader_async` (app::Settings, read at the renderer's Init; 0 by default, so every frame keeps the
  same picture unless a settings file asks). With 1, a shader that is neither in the pack nor in its own file goes to
  the uam thread's queue: that thread translates it (HLSL to SPIR-V to GLSL) and compiles it, and the render thread
  stores it in the pack and loads it at its next draw or present (`TakeBuiltShaders`). Until then the draws that need
  it are skipped, as a failed compile's always were. Three limits keep a skipped draw from leaving a lasting mark:
  - only a draw into one of the last three presented surfaces (the game's back buffers) may go without its shader;
    one into any other target (a shadow buffer, a copy the game keeps) waits for it as before, its job moved to the
    queue's front;
  - for 90 frames after a level load or the game's device reset (`OnWritePoint` 0 and 2), no draw goes without its
    shader: a level's first frames on a first run ask for a hundred, and the frame right after the loading screen
    waits for them (as without the setting) rather than showing the level with parts missing for seconds;
  - the queue holds at most 64 (a bound only).
  The waited compiles (full screen passes, the cases above) still go through the same thread, ahead of the queue.
  libnx starts every thread at priority 0x3B, the lowest an application's thread may take, so the uam thread shares
  the game threads' priority; its core mask (any of the three) lets the kernel run it on the core they leave free. The
  5 s report adds a `shader_async:` line (built on the thread and its time there, draws that went without their
  shader, waits, compiles held at the draw).
- **Emulator** (`dk_flags.txt` "recompile": every shader built as on a first run; Resume Game and eight shots):
  emu_a56_async2, with a first rule (at most four on the queue, no level-start window): the shots asked for 15
  shaders in 5 s, and the four over the bound waited (a 368 ms frame). emu_a56_async3, the rule above: 17 built on the
  thread while firing, 307 draws skipped, longest frame 27 ms; the level start held 9 at the draw as designed; 0
  errors; the frames after the shots complete. Ryujinx stops at startup on the package's docked clock floor (its
  clkrst has no command 10): emulator runs use `cpu_clock_docked = 0`.
- **Console series s6** (NRO N56c_async 277d1ec8, `build/mp-a55-lto` rebuilt; "recompile"; developer mode off; the
  console was docked, the CPU held at 1785 MHz by the console's own docked hold although the series' settings asked
  for none; Resume Game into Docks B-1's warehouse, then ZR eight times, twice; the same NRO in every run, the order
  off, on, on, off; 0 errors in each). W1 is void (the menu's film had started before the Resume press; the script
  then found the menu by its picture before pressing).

  | Run | shader_async | Level start (held at the draw in both) | The shots' 9 shaders | Longest frame while firing |
  |---|---|---|---|---|
  | W2 (mp_449) | 0 | 14 compiled, 553 ms | built at the draw (7 + 2) | 248 ms, then 63, 56, 53 |
  | W3 (mp_450) | 1 | 14 compiled, 553 ms | on the thread (494 ms there), 58 draws skipped, 0 waits | 23 ms |
  | W4 (mp_451) | 1 | 14 compiled, 558 ms | on the thread (8 + 1, 500 ms there), 62 draws skipped, 0 waits | 24 ms |
  | W5 (mp_452) | 0 | 14 compiled, 537 ms | built at the draw (9, 420 ms) | 320 ms, then 60, 51 |

  The screenshots after the shots are the same in all four. At the tester's 1020 MHz each compile takes about twice
  as long, so the off runs' freezes would be longer and the on runs' skipped draws last longer (the effect appears
  some 5-10 frames late on first sight). The card was put back after the series (r_card.sh: the release's NRO and
  settings, developer file .off; the flags file renamed `dk_flags.txt.s6off`); the pack still 506 shaders, 1,934,288
  bytes.
- **Shipped:** `shader_async = 1` in `package/MPayne-nx.toml` (the header says why). Not run: handheld (the console
  was docked), a whole level on a first run, and the PC (the setting is the deko3d renderer's; the PC build compiled).
- **Released as 0.1.48** (2026-12-04, the user: "push the update"): the NRO of series s6 (277d1ec8, built from
  9f3fa67's sources), the shipped settings with `shader_async = 1` (SHA-256 82088551) in the installer's
  `release/` and its manifest, no NRO on the release.

## Series s8: render_wide in handheld (2026-12-10)

- **The question:** the user asked whether the game is stretched to fit the Switch. It is drawn at 1.5x the Xbox's
  640x480 (960x720, render scale 1.5 x 1.5) and, with the shipped `stretch_wide = 1`, widened to the 1280x720 screen.
  `render_wide = 1` draws the game's targets at the full width instead (render scale 2.0 x 1.5, 1280x720), so the
  widened picture is not stretched from 960 columns. A picture change, so off unless the user chooses it. The user:
  "Yes, try it".
- **Emulator** (emu_s8_rw0 / emu_s8_rw1, the release NRO, Resume Game and eight shots): 0 errors in both; render
  scale 2.000 x 1.500 with it on; the three in-play screens differ by a mean of 0.23-0.35 of 255, 149-251 pixels
  of 921,600 over 48 (finer detail, nothing displaced).
- **Console series s8** (the release NRO 0.1.48 277d1ec8 in every run, only the settings file swapped: the shipped
  one, 82088551, and the same with `render_wide = 1`, edbe16aa; developer mode off; **handheld**, the console's
  first handheld series in a while; Resume Game into Docks B-2, standing about 70 s, then ZR eight times; order off,
  on, on, off; 0 errors in each). The CPU: the level's 1224 MHz was pulled back to 1020 by the console's clock
  manager in X1-X3 and held in X4 (the game's thread 13.3 ms a frame there against 15.4); the GPU figures do not
  move with it.

  | Run | render_wide | GPU a frame, standing | Standing windows | Firing windows (fps, longest frame) |
  |---|---|---|---|---|
  | X1 (mp_454) | 0 | 5.93-5.98 ms | 60.0 fps, longest 18-20 ms | 60.0 / 60.0 / 60.0, longest 24 ms; GPU 6.07-6.13 |
  | X2 (mp_455) | 1 | 7.16-7.23 ms | 60.0 fps, longest 18 ms | 60.0 / 59.9 / 60.1 / 59.1 / 60.0, longest 28 ms; GPU 7.29-8.57 |
  | X3 (mp_456) | 1 | 7.15-7.23 ms | 60.0 fps (the first window 59.4: one 118 ms frame at the level's start) | 60.0 throughout, longest 25 ms; GPU 7.30-7.41 |
  | X4 (mp_457) | 0 | 5.93-5.99 ms | 60.0 fps, longest 18 ms | 60.0 throughout, longest 24 ms; GPU 6.07-6.14 |

  render_wide costs the GPU 1.23 ms a frame here (+21 %, for a third more pixels), with gpu wait 0.0 in every
  window: the GPU at 7-8.6 ms is far from the 16.67 ms a frame allows. X2's two firing windows under 60 had the
  game's thread at 16.1-16.2 ms a frame (the CPU at 1020), the known fight margin (series a55), not the GPU; X3's
  firing windows with the same thread time held 60.0. The 118 ms frame in X3 came at the level's first window, as
  level starts do.
- **The picture** (X4_play1 against X3_play1, the same view, `rw_compare.png`): vertical detail is a little crisper
  (the container's ribs and stencilled text); the HUD's numbers look the same. A small difference at the screen's
  own size.
- Card restored after the series (r_card.sh: NRO 277d1ec8, toml 82088551, developer file .off). Not shipped: the
  shipped settings keep `render_wide = 0` until the user decides.

## The picture's shape: stretch off from 0.1.49 (2026-12-10)

- **The user's choice:** after series s8 (the render_wide question) the user asked whether WIDE RENDERING keeps the
  picture unstretched. It does not: the game draws only a 4:3 picture, and `stretch_wide = 1` (shipped since the
  user's choice of 2026-11-25) widens it to the 16:9 screen, everything a third wider than drawn; render_wide changes
  only the pixel count. The user: "Lets take stretch off then so the correct resolution is displayed." So the shipped
  settings now have `stretch_wide = 0` (package/MPayne-nx.toml, its play, A/B and stock variants, the installer's
  copy; 45dd5c39). The options panel has no entry for it; the settings file is where a player turns it back on.
- **Console check Y1** (handheld, the release NRO 0.1.48 277d1ec8, the new settings 45dd5c39, developer mode off;
  Resume Game into Docks B-2, standing about 75 s, ZR eight times; mp_458): `stretch_wide = 0` read, render scale
  1.500 x 1.500, 0 errors. The menu and play are 4:3 between black bars of 160 columns each side, the HUD inside the
  picture (Y1_menu2, Y1_play1). Standing: 60.0 fps every window, longest 18-19 ms, the game's thread 15.4 ms (the CPU
  at 1020 after the clock manager's pull-back). Firing: 60.0 fps, longest 32 ms once (the game's thread 16.0). The GPU
  5.60-5.63 ms a frame standing, 5.72-5.76 firing: 0.3 ms under the stretched picture (s8 X1/X4 5.93-5.99), the
  last pass drawing 960 columns instead of 1280.
- **Released as 0.1.49** (2026-12-10, the user: "Yes, release 0.1.49"): settings only, 0.1.48's NRO (277d1ec8); the
  shipped settings with `stretch_wide = 0` (SHA-256 45dd5c39) in the installer's `release/` and its manifest, no NRO on
  the release. The card has the new settings since Y1.

## Series s9: shader_async on a first play in handheld (2026-12-10 from 03:45)

- **Why:** 0.1.48's console check (series s6) was docked, where shaders build in about half the time; the tester who
  reported the pauses plays handheld. The user, going to bed: "continue working using all resources available, make
  best decisions"; the console shared in turns with the MPayne3 session (blocks of up to 30 min, a message at each
  hand-over).
- **Setup:** the release NRO 277d1ec8 in every run; `dk_flags.txt` "recompile" on the card for the series (no shader
  taken from the pack: every one built as on a first play); the shipped settings 45dd5c39 (`shader_async = 1`, the
  4:3 picture) or the same with `shader_async = 0` (17f0ce01); developer mode off; handheld; Resume Game into Docks
  B-2, standing about 70 s, ZR eight times, 15 s, ZR eight times. Order off, on, on, off; 0 errors in each.

  | Run | shader_async | CPU in play | Level start (held at the draw in both) | The first shots | That window |
  |---|---|---|---|---|---|
  | Z1 (mp_459) | 0 | 1020 (pulled back) | 14 held, one 901 ms frame | built at the draw: frames of 525, 97, 83 ms | 53.4 fps |
  | Z2 (mp_460) | 1 | 1224 (held) | 14 held, 787 ms | 9 on the thread (703 ms there), 67 draws skipped, 0 waits | 60.0 fps, longest 23 ms |
  | Z3 (mp_461) | 1 | 1020 (pulled back) | 14 held, 923 ms | 7 + 2 on the thread (613 + 195 ms), 71 skipped, 0 waits | 59.9 / 60.1 fps, longest 24 ms |
  | Z4 (mp_462) | 0 | 1020 (pulled back) | 14 held, 900 ms | built at the draw: 397, 48, 96, 82, 88 ms | 55.0 / 59.3 fps |

  The second volley built nothing new in any run. The screenshots after the shots match (mean difference 0.2-0.4
  of 255 against Z1's, the animation). So in handheld, as docked, the setting turns the first shots' freezes (a
  third to half a second at 1020 MHz) into effects that appear some 20-40 frames late on first sight (the 9 builds
  took 0.6-0.8 s on the thread at 1020-1224 against 0.5 s docked). The level's first frame on a first play waits
  for its 14 shaders in both (0.8-0.9 s, by design: no level starts with parts missing).
- After the series: `dk_flags.txt` renamed `dk_flags.txt.s9off`, the card put back (r_card.sh, now taking the
  shipped settings from `package/`: NRO 277d1ec8, toml 45dd5c39, developer file .off).

## Series s10: 0.1.49 docked (2026-12-10, 21:18)

- **Why:** 0.1.49's checks were all handheld; its notes said docked was not run. The user: "Docked check first", and
  docked the console. The console shared as before: the MPayne3 and SSX sessions told first, handed back after.
- **Setup:** the release NRO 277d1ec8, the shipped settings 45dd5c39 (`stretch_wide = 0`, `shader_async = 1`) read back
  by hash, no `dk_flags.txt` (the card's warm shader pack, as a player who has played has it), developer mode off. The
  Max Payne tile was fourth on Home (the other ports' tiles first, Home sorts by last played): selected by DRIGHT x3 and
  its name read on a screenshot before A; title 05F335E311153000 checked. Resume Game into Docks B-2, standing about
  70 s, ZR eight times, 30 s, ZR eight times (s10_run.sh, s9's parts).
- **Run D1 (mp_463), 0 errors:** `Display: 1920x1080 (docked)`, `app: docked: frame cap 60, CPU 1785 MHz`; the level's
  1224 request found the CPU at 1785 already (Horizon-OC's docked hold for this title, the user's setting from
  2026-11-26; read back the same day with `hoc-read`, unchanged). Render scale 1.5 x 1.5 into 1280x720, the picture
  4:3 between bars with the HUD inside it (D1_play1.jpg).
  - Standing: 60.0 fps in every 5 s window, the longest frame 17-18 ms, the game thread 9.9-10.4 ms a frame.
  - The first volley: one shader built on the thread (138 ms there), 10 draws skipped, 0 waits; that window 60.0 fps,
    the longest frame 29 ms. The second volley: nothing new, the longest 23 ms.
  - GPU 2.66-2.73 ms a frame in play, against 2.80-2.86 stretched docked (series s6 W3 mp_450 and the 0.1.48 boot
    check mp_453, same scene): about 0.13 ms less, the last pass covering 960 columns instead of 1280.
- So 0.1.49 holds 60 docked as 0.1.48 did, with a little more GPU margin. The console handed back docked (MPayne3
  asked to keep it so for its own docked run).
