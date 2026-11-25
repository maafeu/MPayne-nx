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
- **Texture stage states** keep 5849's numbering (deferred 0x00-0x15 through the fastcall store 0x349950 into
  0x356548, 32 per stage; BumpEnv 0x16-0x1B, TexCoordIndex 0x1C, BorderColor 0x1D, ColorKeyColor 0x1E: each writes the
  matching hardware method).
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

## Open problems

- First PC build in progress (01:01).
