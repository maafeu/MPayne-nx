# MPayne-nx on the console: what to test, and how

This package's NRO has run on this console (2026-11-26: six runs through its forwarder at stock clocks, no errors).
The console decides frame rate; please read the numbers from the port's own log (`logs/mp_NNN.log`).

**Renamed (2026-11-26): MP-nx is now MPayne-nx**, its files and its card folder too: `MPayne-nx.nro` and
`MPayne-nx.toml` in `sdmc:/switch/MPayne-nx/`. A card set up for MP-nx moves over by renaming the folder
`sdmc:/switch/MP-nx` to `sdmc:/switch/MPayne-nx` and `MP-nx.toml` in it to `MPayne-nx.toml` (the game files, the
saves in `hdd/` and your settings stay), then putting this package's `MPayne-nx.nro` there. The old `MP-nx.nro` looks
for the old folder, and **the MP-nx forwarder starts `sdmc:/switch/MP-nx/MP-nx.nro`, so it needs making again** for the
new NRO (step 3; the new one is a different title, `05F335E311153000`).

## Setting up

1. Copy `sd/switch/MPayne-nx/` to the card's `sdmc:/switch/MPayne-nx/` (the NRO and the shipped settings `MPayne-nx.toml`).
2. Put the disc's files in `sdmc:/switch/MPayne-nx/game/` (`default.xbe`, the `x_*.ras` archives, the `.bik` films,
   `sound.bin`, and the `data/` folder), or the disc image as one `.iso` there.
3. Start it from its **forwarder**: in Sphaira, MPayne-nx in the list, X, Options, Install Forwarder, Address Space
   39-bit, Create Forwarder; then the Max Payne tile on the Home menu. The forwarder is a title of its own
   (`05F335E311153000` for `sdmc:/switch/MPayne-nx/MPayne-nx.nro`; the MP-nx one was `051CF0FC0E6CD000`), so no other
   game's clock profile applies to it, and it starts the NRO on the card: a new NRO at the same path needs no new
   forwarder. Starting from **hbmenu while holding R on an
   installed game** works too (title mode: the game needs all the memory), with that game's title ID.

**The shipped settings are your profile (0.1.8): 30 fps locked in handheld, 60 docked.** In handheld a steady 30
(`fps_cap_handheld = 30`) at the system's CPU (1020 MHz) everywhere: from 0.1.25 no level gets a higher rate (your
decision, 2026-11-28). Part II's Docks B-1 and B-2, the heaviest levels, had 1785 MHz while loaded since 0.1.8; at
1020 MHz with 0.1.25 they missed no frame in four minutes each. `cpu_clock_levels` (empty now) still lists levels
that get `cpu_clock_level_mhz` while loaded, e.g. `'p2_l2b-1, p2_l2b-2'` (1785 is the highest rate Nintendo's
firmware uses). Docked: 60 (`fps_cap_docked = 60`) with the CPU at 1785 MHz
(`cpu_clock_docked`); a scene that still cannot hold 60 drops to a steady 30 at once (`fps_adaptive_ms = 16`) and
comes back to 60 when it can. Docking or undocking switches both while the game runs (the log's `app: docked: frame
cap 60, CPU 1785 MHz` line). `configs/MPayne-nx_stock.toml` is the earlier shipped settings: no clock asked in either mode,
60 with the adaptive cap. An emulator stops at the clock requests: there, set `cpu_clock_docked = 0` and
`cpu_clock_levels = ''`. **With Horizon-OC on the console** (found 2026-11-26): it puts the CPU of a title that has
no Horizon-OC profile back to the stock 1020 MHz within a second of the port's request (the log's `clock: CPU was
reset to 1020 MHz` lines, and the 10 s `threads:` lines measuring about 1020), so give the forwarder's title a
profile: start the game from its tile, open the Horizon OC overlay, Edit App Profile, Docked, CPU 1785 (it writes
`[05F335E311153000]` `docked_cpu=1785` into `/config/horizon-oc/config.ini`). Handheld holds a steady 30 without one.
From 0.1.25 the port's clock requests are a floor, not an exact rate: a clock at or above the request is left as it is
(a Horizon-OC profile above 1785, an overclock included), and the port only raises a clock that fell under it (dock,
undock, sleep). When something pulls the CPU back more than three times in a minute, the port stops asking until the
next level or mode change and leaves the clock to it (the log's `clock: CPU pulled under 1785 MHz 4 times in a minute
... left to whatever holds it` line).
Measured on this console (2026-11-26, 150 s standing at each level's start): handheld, Docks B-1 and Rooftops and
Alleys-3 a steady 30.0 fps; docked with that profile (1785 held all run), Tenements A-1 60 fps (two short dips) and
Docks B-1 an even 30.0 (longest frame 34 ms). Vsync on, the deko3d renderer on its own thread. Two choices of yours are on in them (0.1.3): the game's 4:3 picture
stretched over the whole screen (`stretch_wide = 1`; `0` shows it at 4:3 between black bars, the game's own
proportions) and a limiter on the sound (`audio_limiter = 1`; `0` lets stacked gunshots clip as before).
The NRO of 0.1.6 is the link-time-optimised build (LTO with inlining) with native versions of the game's six hottest
math routines and its 16-bit float conversions: on this console, in Part II's Docks B-2, 20.9 ms of the game's thread a frame against 23.5 for the plain
build of the morning (47.7 fps free against 42.6). It has an icon in hbmenu (your picture).
**0.1.37 (2026-11-30)** is aimed at The Docks B-2, now the heaviest level on this console (every other level tried holds 60 fps at the console's own clock in handheld, except Docks B-1 and B-2). It does three things. A search the game makes over its objects for each frame (whether each entry appears again further on) is now done in one pass by the port, with the same result; it was compared with the original over 2.4 million searches on the PC and 1 million on this console with no difference. Two small lookup caches in the hand-over to the render thread are larger. And the functions that run in Docks B-2 now sit with the rest of the busy code. Docks B-2, handheld at the console's own clock: 19.29 ms a frame against 19.51 for 0.1.36 in the same session (1.1 % less; each build two runs in mirrored order). Subway Station B-3 held 60 fps at the console's own clock in handheld, and Resume Game loads. The picture is unchanged. **0.1.36 (2026-11-30)** stops the game waiting for the port's render thread when it refills one of its dynamic vertex buffers. Until now, when the game drew from such a buffer and then refilled it, it had to wait until the render thread had taken that draw's vertices (about 7 times a frame in Docks B-1). Now the vertices a draw needs from those few buffers are copied when the draw is made, and the render thread reads the copy, so the game can refill the buffer straight away. The draw uses exactly the vertices that were there when it was made, as before; a check run compared every copy with what the render thread would otherwise have read (57,696 on the PC in five levels, 14,439 on this console) with no difference. Docks B-1, handheld at the console's own clock: 18.31 ms a frame against 18.73 for 0.1.35 in the same session (2.2 % less; each build two runs in mirrored order, and 0.41 ms in a test within one run). Hotel II-1 held 60 fps at the console's own clock in handheld, and Resume Game loads. The picture is unchanged. **0.1.35 (2026-11-30)** makes the skinning loop (the port's own version of the game's routine that moves each character's vertices with its bones, the single largest item in a frame) work on two vertices at a time. Each vertex is still computed with exactly the same operations in the same order; the CPU just no longer waits for one vertex's bone matrices before starting the next. It was compared with the original on this console in Docks B-1 (26,034 batches of vertices) with no difference. Docks B-1, handheld at the console's own clock: 18.70 ms a frame against 18.84 for 0.1.34 in the same session (0.8 % less; each build two runs in mirrored order, and 0.17 ms in a test within one run). Subway Station B-3 held 60 fps at the console's own clock in handheld, and Resume Game loads. The picture is unchanged. **0.1.34 (2026-11-30)** adds a native version of the C++ library's map lookup (std::map's find), which the game calls from about 20 places. One of the game's busiest functions looked the same entry up in the same map five times in a row; the native now walks the map's tree once and hands the result to the next four, which nothing between them can change. It was compared with the original on the PC (25.6 million lookups in five levels) and on this console (3.2 million in Docks B-1) with no difference. Docks B-1, handheld at the console's own clock: 18.86 ms a frame against 18.99 for 0.1.33 in the same session (0.7 % less; each build two runs in mirrored order, and 0.14 ms in a test within one run). Hotel II-1 held 60 fps at the console's own clock in handheld, and Resume Game loads. The picture is unchanged. **0.1.33 (2026-11-29)** makes one of the port's prefetch hints look one step further ahead. The game walks a list of its objects every frame. The port already asked the CPU to load the next object's first test early; it now also asks for the list entry after that, and for the part of the object holding its position. These are hints only: nothing the game computes changes. Docks B-1, handheld at the console's own clock: 0.05 ms a frame less, measured within one run, with the two versions taking turns every 30 seconds. Subway Station B-3 held 60 fps at the console's own clock in handheld, and Resume Game loads. The picture is unchanged. **0.1.32 (2026-11-29)** keeps four more x86 registers (eax, ecx, edx and the stack pointer) in the Switch CPU's own registers inside every recompiled function. The game's copy of them is updated only where another function or the port's runtime can look at it: before each call, each return and each jump to another function, and it is read back after each call. Until now every change to one of them was also written to memory at once. The PC test build ran five levels at 60 fps with no error. Docks B-1, handheld at the console's own clock: 19.26 ms a frame against 19.44 for 0.1.31 in the same session (0.9 % less; each build two runs in mirrored order). Hotel II-1 held 60 fps at the console's own clock in handheld, and Resume Game loads. The picture is unchanged. **0.1.31 (2026-11-29)** changes only where the game's code sits in the NRO, not the code itself. The 1,237 recompiled functions that a console profile of Docks B-1 found running (1.9 MB) now sit together at the start of the code, instead of spread over 17.5 MB among functions that hardly ever run, so the CPU's instruction caches and address translation hold more of what the game actually runs. Docks B-1, handheld at the console's own clock: 19.46 ms a frame against 19.63 for 0.1.30 in the same session (0.9 % less; each build two runs in mirrored order). Subway Station B-3 held 60 fps at the console's own clock in handheld, and Resume Game loads. The picture is unchanged (the code is the same). **0.1.30 (2026-11-29)** keeps those four registers in the Switch CPU's own registers in 14,913 functions instead of 9,168. The study now tells a function the generator split off from a larger one from a function that another reaches by a tail call, so the second kind is no longer left out. It also takes functions with an exception frame, after checking that the code where a caught exception resumes never reads those registers, and no longer takes zeroing an x86 register (`xor ebx, ebx`) for a read of it. The PC test build again checked every call in five levels: none failed to give the registers back. Docks B-1, handheld at the console's own clock: 19.64 ms a frame against 19.89 for 0.1.29 in the same session (1.3 % less; each build two runs in mirrored order). Subway Station B-3 and Hotel II-1 held 60 fps at the console's own clock in handheld (one 132 ms frame in Hotel II-1 was the card taking 125 ms to read a music file), and a save written by 0.1.30 loads with Resume Game. The picture is unchanged. As in 0.1.29, the game's copy of these registers does not always match the original while one of those functions runs. If you see anything odd that 0.1.29 did not do, note the place, above all after the game shows an error message. **0.1.29 (2026-11-29)** changes how the recompiled game code handles four of the x86 CPU's registers (ebx, esi, edi, ebp) in the 9,168 functions where that is safe. The x86 rules say a called function must hand those four back unchanged. In those functions the port now keeps them in the Switch CPU's own fast registers instead of storing and reloading them around every call. A study of every function in the game picked those where it is safe, and a test build on the PC checked every call in five levels for a function that did not give them back (none did). Docks B-1, handheld at the console's own clock: 19.90 ms a frame against 20.40 for 0.1.28 in the same session (2.5 % less; each build two runs in mirrored order). Subway Station B-3 and Hotel II-1 held 60 fps at the console's own clock in handheld where Max stood, and a save written by 0.1.29 loads with Resume Game. The picture is unchanged. Unlike the earlier natives, the game's copy of these four registers does not always match the original while one of those functions runs; nothing else in the game reads it then. If you see anything odd that 0.1.28 did not do, note the place. **0.1.28 (2026-11-29)** adds a native version of the C++ runtime's dynamic_cast, which the game calls from 1,030 places. For each object type it remembers the cast's result after the first call and returns it from then on. It was compared with the original on this console over 2.26 million calls with no difference. It also turns off the game's own built-in profiler ("Remedy Library"), which timed and counted the game's code as it ran. Its records are read by nothing but the profiler, so the picture is the same. **This is the first change that does not keep exactly what the game computes**: if you want the profiler back, put `game_profiler = true` in `MPayne-nx.toml`. The table of predicted calls now covers one level from each part of the game (516 call sites, 445 before). Docks B-1, handheld at the console's own clock: 20.42 ms a frame against 20.92 for 0.1.27 in the same session (2.4 % less; each build two runs in mirrored order). The picture is unchanged. **0.1.27 (2026-11-29)** makes 445 of the game's busiest calls through a function pointer jump straight to the function they nearly always reach, after checking that it is that function (any other target still goes the general way). The table of those calls was measured on the PC in Docks B-1 and the Hotel firefight. It also reads the game's own files through 32 KB buffers, with no seek between consecutive reads. The skinning loop now works on a vertex's three components at once in the CPU's vector unit, multiplying and adding in the same order as before; it was compared with the original in Ryujinx over 44,000 calls with no difference. Docks B-1, handheld at the console's own clock: 20.95 ms a frame against 21.18 for 0.1.26 in the same session (1.1 % less; each build two runs in mirrored order). The picture is unchanged. **0.1.26 (2026-11-29)** fixes saves on the console: a save written over a longer one kept the old file's tail, so Resume Game and Load said "Unable to load saved game" (the game checks a signature at the end of the file). The file is now cut to the save's length; a save written with 0.1.26 loads, and a save that 0.1.25 or earlier broke this way stays unloadable (make a new one). It also sends the renderer its commands sooner after a draw from a vertex buffer the game is about to refill, and reads ahead in one of the game's object lists; Docks B-1 at the console's own clock runs about as 0.1.25 (21.3 ms a frame against 21.3-21.4 in the same session). The picture is unchanged. The thin light line at the right edge of the picture appears only with the game's developer mode (`EnableDeveloperMode.txt` in the save folder), which the test runs use; the shipped card has it off. **0.1.25 (2026-11-28)** adds native versions of the bounding-sphere routine as a whole and of the routine that builds each model's world and inverse matrices, and converts the particles' 16-bit floats with the CPU's own instruction in one more place (each compared with the original in Ryujinx, 2.3 million calls of the matrix routine and 1.7 million of the bounds routine, no difference): in Docks B-1, handheld at the console's own clock, about 21.3 ms a frame against 22.5 for 0.1.24 measured in the same session (5.2 % less). The clock requests are now a floor (your decision): a higher rate set by an overclocking tool is no longer pulled down to 1785 MHz (not yet run on the console). Handheld no longer raises the CPU anywhere (your decision): Docks B-1 and B-2 at the console's own 1020 MHz with the 30 cap, four minutes each, missed no frame (every 300 frames took exactly 600 refreshes). The picture is unchanged. **0.1.24 (2026-11-28)** hands the render state to the render thread by what changed instead of comparing all of it on every draw (a flag that should have spared the 3 KB of vertex constants that comparison was being reset since the first version; checked against the whole state in Ryujinx, 700,000 hand-offs, nothing missed), keeps the attributes of the game's own read-only files instead of asking the card again, and adds a native version of the particles' draw set-up (compared with the original in Ryujinx, 560,000 calls, no difference): in Docks B-1, handheld at the console's own clock, 22.5 ms a frame against 22.85 for 0.1.23 measured in the same session (1.4 % less). The picture is unchanged. **0.1.23 (2026-11-28)** adds a native version of the game's ray-against-sphere test (compared with the original in Ryujinx, 4.3 million calls, no difference): in Docks B-1, handheld at the console's own clock, about 0.1-0.35 ms a frame less than 0.1.22 (23.2 ms; the in-run A/B 0.12 ms). The picture is unchanged. **0.1.22 (2026-11-28)** adds a native version of the particles' physics step (compared with the original on this console in 736,000 calls with no difference): in Docks B-1, handheld at the console's own clock, 23.5 ms a frame against 23.95 for 0.1.21 (1.7 % less). The picture is unchanged. **0.1.21 (2026-11-28)** lets each of the recompiled code's float compare-and-branch sites use one compare instead of two (the same results for every pair of values) and converts the game's 16-bit floats with the CPU's own half-precision instruction (the same float for every finite value; compared with the original in Ryujinx, 45 million calls, no difference): in Docks B-1, handheld at the console's own clock, 24.05 ms a frame against 24.30 for 0.1.20 (1.0 % less). The picture is unchanged. **0.1.20 (2026-11-27)** makes the recompiled code's float compares branch-free (the same results for every pair of values) and adds native versions of the particles' colour and size curves and of two float-to-int routines (each compared with the original in Ryujinx, millions of calls, no difference): in Docks B-1, handheld at the console's own clock, 24.3 ms a frame against 25.1 for 0.1.19 (3.0 % less). The picture is unchanged. **0.1.19 (2026-11-27)** compiles the game's recompiled code without fused multiply-adds (your decision), so the Switch build's game arithmetic now matches the original x87's and the PC build's to the last bit, as the native routines already did (every native compared with the code it replaces in Ryujinx with no difference): in Docks B-1, handheld at the console's own clock, 25.0 ms a frame against 25.1 for 0.1.18 (0.4 % less). The picture can differ from 0.1.18's in last bits of computed positions, towards the original's; nothing visible is expected, and if you see a difference against 0.1.18, note the place. **0.1.18 (2026-11-27)** adds a native version of the particles' 16-bit vector add (compared with the original on the PC in 140,000 calls with no difference): in Docks B-1, handheld at the console's own clock, 25.1 ms a frame against 25.6 for 0.1.17 (1.9 % less). The picture is unchanged. **0.1.17 (2026-11-27)** adds a native version of the depth sort the game runs every frame (compared with the original on the PC in 14,000 calls with no difference): in Docks B-1, handheld at the console's own clock, 25.6 ms a frame against 26.3 for 0.1.16 (2.5 % less). The picture is unchanged. **0.1.16 (2026-11-27)** computes the skinning and bounding-sphere loops in single precision, as the game's own settings ask, giving the same results bit for bit (compared with the originals on the PC): in Docks B-1, handheld at the console's own clock, 26.2 ms a frame against 26.4 for 0.1.15 (0.9 % less). The picture is unchanged. **0.1.15 (2026-11-27)** adds native fast paths for the C++ runtime's type_info::name and a set-up routine the game calls about a thousand places (each compared with the original on the PC in 33 million calls with no difference) and six more functions placed in their callers: in Docks B-1, handheld at the console's own clock, 26.4 ms a frame against 26.8 for 0.1.14 (1.4 % less). The picture is unchanged. **0.1.14 (2026-11-27)** adds a native version of the C runtime's floor (compared with the original on the PC in 8 million calls with no difference): in Docks B-1, handheld at the console's own clock, 26.8 ms a frame against 27.0 for 0.1.13 (0.7 % less). The picture is unchanged. **0.1.13 (2026-11-27)** also places 24 small, frequently called game functions inside their callers (the recompiler reads them from the game's config): in Docks B-1, handheld at the console's own clock, 27.0 ms a frame against 27.5 for 0.1.12 (1.9 % less; one NRO measured both ways in one run, and a control run). The picture is unchanged. **0.1.12 (2026-11-27)** runs the native math routines in place inside the code that calls them, instead of calling them (the routines themselves are unchanged): in Docks B-1, handheld at the console's own clock, 27.5 ms a frame against 29.5 for 0.1.11 (6.6 % less; one NRO measured both ways in one run, and a control run of the same session). The picture is unchanged. **0.1.11 (2026-11-27)** changes how the recompiled code runs, not what it computes: float compares jump on their two values directly, loops no longer save and reload the game's registers on every pass, small address offsets go into the loads, the 16-bit float routine avoids the vector unit, and the game's memory is placed on 2 MB boundaries so the console can map it in large blocks (`guest_align = 1`, the default; `0` is the earlier placement, read at start only). On this console in handheld at its own CPU clock (1020 MHz), Docks B-1: 29.5 ms a frame against 31.9 for 0.1.10 (7.8 % less; each build two runs in mirrored order, the memory placement measured on one NRO both ways). The picture is unchanged. **0.1.10 (2026-11-27)** adds native versions of the 3x3 matrix product and a sort comparison (compared on the PC in over 100 million calls with no difference): 0.46 ms less a frame in Docks B-1, docked (2.5 %, an in-run A/B on this console). **0.1.9 (2026-11-27)** adds native versions of the 4x3 matrix copy and its two constructors (the next ones down
the console profile; compared with the originals on the PC in over 250 million calls with no difference): in Docks
B-1, docked, 1.18 ms less of the game's thread a frame (5.8 %, an in-run A/B on this console, the control's halves
within 0.05 ms). The picture is unchanged. **0.1.8** was the 30/60 profile and the rename to MPayne-nx.
**0.1.7 (2026-11-26)** adds: the memory fix (the port no longer tells the game it has no free memory: the snow and the
cars' wheel spray are drawn again, as on the Xbox, and the slowdown that grew the longer a level was left standing is
gone); native versions of the skinning loop (7.9 % of the game's thread in Docks B-2) and of the bounding-sphere loops
(2.3 %), each compared with the original on the PC with no difference; and the setting `cpu_clock_levels` /
`cpu_clock_level_mhz` (empty: nothing changes) for a higher CPU rate in listed levels only.
**Measured on this console at stock clocks** (handheld, started from the forwarder: the CPU measured at 1020 MHz, no
Horizon-OC profile for the forwarder's title), standing at each level's start, the game's thread a frame:

| Level | ms a frame | fps free |
| --- | --- | --- |
| Part II's Docks B-1 (`p2_l2b-1`) | 34.7 | 28.8 |
| Part II's Docks B-2 (`p2_l2b-2`) | 33.2 | 30.1 |
| Part Ib's Rooftops and Alleys-3 (`p1_l4-3`) | 26.8 | 37.4 |
| Part Ia's Tenements A-1 (`p1_l3-1`), flat over five minutes | 20.3 | 49.4 |

The two new natives take 5.0 % off Docks B-2 (34.9 ms without them, in-run A/B; the control's halves within 0.05 ms).
With the shipped adaptive cap all four show a steady 30: 60 locked there at stock needs the game's thread 1.2
(Tenements A-1) to 2.1 times (Docks B-1) faster. With `cpu_clock_levels = "p2_l2b-1"` and `cpu_clock_level_mhz = 1785`
(the highest rate Nintendo's firmware uses) the CPU was measured at 1784 MHz in Docks B-1: 21.2 ms (47.2 fps free).
Started from the Arkanoid tile instead, Horizon-OC's profile for that tile's title ID holds 1581 MHz CPU and 1600
memory whatever the port asks. The log's first `clock:` line shows the CPU rate a run started at.

## What to try, in order

1. **Boot**: the intro film (Rockstar, Remedy, 3D Realms logos, the title) with sound, the legal screen, the main menu.
2. **Tutorial** (the menu's entry, or the first live one without a save): the snowy alley, walk to the phone, the
   prompts, shoot, dodge, bullet time.
3. **New Game**: the graphic novel's pages (A turns them; the narration plays), then Part 1's prologue (Max's house,
   "New Jersey, three years ago"). Walk through it to the next scene.
4. **Saving**: the game saves by itself at checkpoints ("Auto saving"); the menu's Resume Game / Load then.
5. **Sound**: music in the menu and the graphic novel, voices, gunshots, footsteps. Positional sounds should move
   between the speakers as Max turns (fixed in 0.1.2: before it, every 3D sound played centred). Worth a listen:
   heavy gunfire (Part II's hotel: up to eight shots at full level at once). Without the limiter about 0.5 % of such
   a stretch's samples clipped; with it (0.1.3) none do, and the volume dips by up to about 4.5 dB for a moment
   instead. Does gunfire sound clean, and does the background (music, voices) duck audibly when shooting starts?
6. **Vertex colours**: let an enemy hit Max in play and watch the screen. It should flash **red** for a moment, as
   on the PC, and the bullet-time hourglass beside the health figure should be pale blue. In Ryujinx this NRO shows
   both with red and blue exchanged (a blue flash, a pinkish hourglass): the emulator build in use ignores the GPU's
   BGRA bit for vertex colours, which the console honours. Please note what you see. Red and pale blue as expected
   means nothing to do; the emulator's colours would mean a fault in the port. A photo helps, or captures: a file
   named `capture` beside the NRO, holding a number of seconds (for example `2`), saves the frame to `shots/` that
   often; rename it afterwards.
7. Close with HOME, then X. Send `logs/` (the newest `mp_NNN.log` and `stderr.log`).

## Reaching the later parts quickly (optional)

The game has a developer menu of its own: put an empty file named `EnableDeveloperMode.txt` in
`sdmc:/switch/MPayne-nx/hdd/E/TDATA/54540003/` (the port's save folder) and the main menu gains a `[developer]` entry
first: God Mode, Get Bullet Time, Get All Weapons, Display FPS, and **Preview Levels** (every level of Intro, Parts
Ia, Ib, II, IIIa, IIIb). Rename the file (for example to `EnableDeveloperMode.txt.off`) to hide the entry again.
Checked through it: every level of every part loads and plays, on the PC and on this NRO in Ryujinx (67 entries; Intro's
two are the same level, so 66 levels).

## Where to look first for frame rate

On the PC the game's own code takes 1-4 ms a frame in play in most levels and at most 6.1 ms (Part Ib's snowy street,
`p1_l4-1`). MP2-nx on this console at 1020 MHz took about five times its PC time, so Max Payne should need roughly
5-20 ms of its 16.7 depending on the level: an estimate only. Three things to watch:
- **The start of each chapter**: within its first seconds, just before the game's "Auto saving", every level has one
  long frame of the game's own work: on the PC 151 ms typically and up to 626 ms (Part IIIa's `p3_l3-1`, the
  developer menu's ninth IIIa entry). On the console expect a freeze of roughly half a second to three seconds there.
  The `longest` figure of the first `d3d: Swap` lines after a load shows it; a console profile of that moment
  (below) shows where it goes.
- **The heaviest levels in play**: Part Ib's `p1_l4-1` and `p1_l4-3`, Part II's `p2_l2b-1` (4.3-6.1 ms a frame on
  the PC): the `d3d: Swap` lines' fps and `game` there. On the PC a quarter to a third of `p1_l4-1`'s game time is
  its falling snow (the particle system); the port's adaptive cap (`fps_adaptive`) holds 30 while frames average over
  20 ms, so a level that cannot keep 60 shows a steady 30 in the log rather than a ragged rate.
- **The renderer's heaviest level**: Part II's `p2_l2b-2` (the developer menu's ninth Part II entry), about 200 draws
  and 2 MB of uploads a frame by the renderer's own count, a third more than MP2-nx's chapter 1 (about 150), which held
  60 on this console with the same renderer. The `dk:` lines' renderer times there.
- **The firefights** (Part II's Hotel: up to eight shots sounding at once; the prologue's alley).

## Frame rate

Every 300 frames the log has a line like
`d3d: Swap 3600: 60.0 fps, longest 17 ms, 0 over 40 ms (...); game 0.9 present 0.0 gpu wait 0.0 pace 15.7 ms`
(the frame rate over that stretch, the longest frame, and where a frame's time went), and the renderer's own lines
(`dk: present ... renderer X ms`). `tools/log_summary.py` in the source summarises a log.

## A/B and the control (MPayne-nx_ab.toml)

`configs/MPayne-nx_ab.toml` switches an in-run A/B on: the run alternates 30 s halves of the setting named by
`ab_target` (A, B, A, B, ...), and at the end of each half the log has an `ab:` line with that half's frame rate,
average game and frame time and longest frame. The shipped A/B file names `ab_target = "none"`, a **control**: both
halves are the same, so the spread between its A and B halves is the console's own noise for the same scene. To use it,
copy it over `MPayne-nx.toml` (keep the shipped one), run one scene for a few minutes, and send the log.

## A console profile

The port has a sampling profiler for the console (from MP2-nx, `host-switch/prof.cpp`): add

```
profile = 1
profile_after = 60
```

to `MPayne-nx.toml` (start sampling 60 s after boot; `profile_after = 0` samples from the start). Every 10 s the samples
go to `logs/prof_NNN.bin` beside the run's `logs/mp_NNN.log`; send both. `python tools/prof_report.py prof_NNN.bin
analysis/MPayne-nx.elf` (in the source) turns them into a table of functions (the ELF in `analysis/` must be this NRO's:
its SHA-256 is in `analysis/README.md`). Remove the two lines afterwards. The profiler costs a little CPU while it runs.

## Diagnostics off

`configs/MPayne-nx_play.toml` is the shipped settings with every diagnostic off (no FPS counter, no captures, no
profile, no A/B): copy it over `MPayne-nx.toml` for ordinary play.
