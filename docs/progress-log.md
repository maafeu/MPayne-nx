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
