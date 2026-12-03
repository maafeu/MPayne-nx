# MPayne-nx web installer

Published on GitHub Pages at <https://maafeu.github.io/MPayne-nx/> (from 0.1.47, 2026-12-03:
`.github/workflows/installer-pages.yml` deploys this folder whenever it changes on `main`). The public page carries no
NRO: it takes the player's own build.

A copy of renut_nx_ultimate_installer (GPL-3.0: `README.md`, `LICENSE`, `NOTICES.md`) with MP2-nx's changes for
original Xbox ports, set up for MPayne-nx (Max Payne, NTSC-U).

## What differs from the template

| File | Change |
| --- | --- |
| `game.json` | Max Payne; `exe: default.xbe`, `game_dir: game` (the kit's ports read `switch/<package>/game/`), no shaders, no LZ4, no DLC; needs `default.xbe`, `x_data.ras`, `x_level1.ras`; own texts |
| `lib/install.js`, `app.js`, `index.html`, `worker.js` | MP2-nx's versions: the executable `game.json` names is checked (`exe_sha256` in the manifest), the game's files go under `game_dir`, and a release without an NRO asks the player for their own build (the NRO holds the game's recompiled code) |
| `index.html` | the title; the footer names both ports |
| `icon.png` | the picture the owner chose for the page (2026-12-03; a plain generated icon before) |
| `release/` | `manifest.json` with the disc's `default.xbe` SHA-256 and the settings file; the NRO only in a private release |

The disc reader (`lib/xiso.js`) reads xiso images and full redumps (XDVDFS at sector 32 of the image or of the game
partition). The shader and LZ4 code stays, unused.

## A release

Build the NRO, put it (private use only) and `MPayne-nx.toml` in `release/`, write their SHA-256 into
`release/manifest.json` with a new `version`. The template's `tools/make_release.py` is for Xbox 360 ports (XEX, shader
records) and does not apply; `tools/make_release_mp.py` in the MPayne-nx repo writes this manifest.
