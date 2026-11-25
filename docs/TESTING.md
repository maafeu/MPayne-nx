# MP-nx on the console: what to test, and how

Nothing in this package has run on a console yet: everything was checked on the PC test build and in Ryujinx.
The console decides frame rate; please read the numbers from the port's own log (`logs/mp_NNN.log`).

## Setting up

1. Copy `sd/switch/MP-nx/` to the card's `sdmc:/switch/MP-nx/` (the NRO and the shipped settings `MP-nx.toml`).
2. Put the disc's files in `sdmc:/switch/MP-nx/game/` (`default.xbe`, the `x_*.ras` archives, the `.bik` films,
   `sound.bin`, and the `data/` folder), or the disc image as one `.iso` there.
3. Start it from **hbmenu while holding R on an installed game** (title mode: the game needs all the memory).

The shipped settings ask for no clock (the stock 1020 MHz CPU and the stock memory rate: the target is 60 fps at stock
clocks), cap at 60 fps with the adaptive cap (30 while frames average over 20 ms, back to 60 when they are quick again),
vsync on, the deko3d renderer on its own thread.

## What to try, in order

1. **Boot**: the intro film (Rockstar, Remedy, 3D Realms logos, the title) with sound, the legal screen, the main menu.
2. **Tutorial** (the menu's entry, or the first live one without a save): the snowy alley, walk to the phone, the
   prompts, shoot, dodge, bullet time.
3. **New Game**: the graphic novel's pages (A turns them; the narration plays), then Part 1's prologue (Max's house,
   "New Jersey, three years ago"). Walk through it to the next scene.
4. **Saving**: the game saves by itself at checkpoints ("Auto saving"); the menu's Resume Game / Load then.
5. **Sound**: music in the menu and the graphic novel, voices, gunshots, footsteps. Positional sounds should move
   between the speakers as Max turns (fixed in 0.1.2: before it, every 3D sound played centred). Worth a listen:
   heavy gunfire (several shots at once reach full scale; the emulator's output clamps about 0.5 % of the samples of
   such a stretch); whether it crackles on the console's speakers or TV.
6. Close with HOME, then X. Send `logs/` (the newest `mp_NNN.log` and `stderr.log`).

## Reaching the later parts quickly (optional)

The game has a developer menu of its own: put an empty file named `EnableDeveloperMode.txt` in
`sdmc:/switch/MP-nx/hdd/E/TDATA/54540003/` (the port's save folder) and the main menu gains a `[developer]` entry
first: God Mode, Get Bullet Time, Get All Weapons, Display FPS, and **Preview Levels** (every level of Intro, Parts
Ia, Ib, II, IIIa, IIIb). Rename the file (for example to `EnableDeveloperMode.txt.off`) to hide the entry again.
Checked through it on the PC and in Ryujinx: Parts Ib, II, IIIa and IIIb load and play (Part I through New Game).

## Where to look first for frame rate

On the PC the game's own code takes 1.6-2.3 ms a frame in play in every part tried (the prologue, Ib, II, IIIb). MP2-nx
on this console at 1020 MHz took about five times its PC time, so Max Payne should need roughly 8-12 ms of its 16.7:
an estimate only. Two things to watch:
- **The firefights** (Part II's Hotel: up to eight shots sounding at once; the prologue's alley): the `d3d: Swap`
  lines' fps and `game` there.
- **The first seconds of a level**: on the PC a frame of 17-28 ms just after a level starts (sounds and textures met
  for the first time). Five times that would be a visible hitch on the console; the `longest` figures of the first
  `d3d: Swap` lines after a load show it.

## Frame rate

Every 300 frames the log has a line like
`d3d: Swap 3600: 60.0 fps, longest 17 ms, 0 over 40 ms (...); game 0.9 present 0.0 gpu wait 0.0 pace 15.7 ms`
(the frame rate over that stretch, the longest frame, and where a frame's time went), and the renderer's own lines
(`dk: present ... renderer X ms`). `tools/log_summary.py` in the source summarises a log.

## A/B and the control (MP-nx_ab.toml)

`configs/MP-nx_ab.toml` switches an in-run A/B on: the run alternates 30 s halves of the setting named by
`ab_target` (A, B, A, B, ...), and at the end of each half the log has an `ab:` line with that half's frame rate,
average game and frame time and longest frame. The shipped A/B file names `ab_target = "none"`, a **control**: both
halves are the same, so the spread between its A and B halves is the console's own noise for the same scene. To use it,
copy it over `MP-nx.toml` (keep the shipped one), run one scene for a few minutes, and send the log.

## A console profile

The port has a sampling profiler for the console (from MP2-nx, `host-switch/prof.cpp`): add

```
profile = 1
profile_after = 60
```

to `MP-nx.toml` (start sampling 60 s after boot; `profile_after = 0` samples from the start). Every 10 s the samples
go to `logs/prof_NNN.bin` beside the run's `logs/mp_NNN.log`; send both. `python tools/prof_report.py prof_NNN.bin
analysis/MP-nx.elf` (in the source) turns them into a table of functions (the ELF in `analysis/` must be this NRO's:
its SHA-256 is in `analysis/README.md`). Remove the two lines afterwards. The profiler costs a little CPU while it runs.

## Diagnostics off

`configs/MP-nx_play.toml` is the shipped settings with every diagnostic off (no FPS counter, no captures, no
profile, no A/B): copy it over `MP-nx.toml` for ordinary play.
