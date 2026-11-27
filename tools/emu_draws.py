"""MPayne-nx: what each level asks of the Switch renderer, from emulator runs' logs (tools/sweep_ryujinx.ps1): the draws and
the bytes uploaded a frame in play, from the deko3d renderer's 300-frame lines (`dk: present N, D draws ...; a frame:
K KB uploaded`; D counts from the run's start). These are what the game submits, the same on the console: they rank
levels by renderer load. The emulator's times (fps, `renderer X ms`) are not used: emulator frame rates are not
compared.

    python tools/emu_draws.py [build/emu_runs] [emu_p*]"""
import glob, os, re, sys

runs = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build',
                                                           'emu_runs')
pat = sys.argv[2] if len(sys.argv) > 2 else 'emu_p*'
dk = re.compile(r'\[\s*([0-9.]+)\].*dk: present (\d+), (\d+) draws.*a frame: (\d+) KB uploaded')
load = re.compile(r'\[\s*([0-9.]+)\].*file-access replay of ([\w\-]+)\.max not started')
reset = re.compile(r'\[\s*([0-9.]+)\].*d3d: Reset .* depth 1 ')
for d in sorted(glob.glob(os.path.join(runs, pat))):
    logs = sorted(glob.glob(os.path.join(d, 'logs', 'mp_*.log')), key=os.path.getmtime)
    if not logs:
        continue
    lines = open(logs[-1], errors='replace').read().splitlines()
    lv = [(float(m.group(1)), m.group(2)) for m in map(load.search, lines) if m and m.group(2) != 'sharedDB']
    if not lv:
        print('%-14s no level loaded' % os.path.basename(d))
        continue
    t_load, level = lv[-1]
    rs = [float(m.group(1)) for m in map(reset.search, lines) if m and float(m.group(1)) > t_load]
    t_start = rs[-1] if rs else t_load
    prev_n = prev_d = None
    per = []
    for m in map(dk.search, lines):
        if not m:
            continue
        t, n, dr, kb = float(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))
        if prev_n is not None and t > t_start and n > prev_n:
            per.append(((dr - prev_d) / (n - prev_n), kb, t))
        prev_n, prev_d = n, dr
    # the first window after the start holds the load's own frames: skip it when there are more
    play = per[1:] if len(per) > 1 else per
    if play:
        print('%-14s %-10s draws a frame %4.0f-%4.0f, uploads %4d-%4d KB a frame (%d windows)' % (
            os.path.basename(d), level, min(p[0] for p in play), max(p[0] for p in play), min(p[1] for p in play),
            max(p[1] for p in play), len(play)))
    else:
        print('%-14s %-10s no renderer line after the start' % (os.path.basename(d), level))
