"""MPayne-nx: the level sweep's frame times, split the way the game's level start goes (tools/sweep_levels.ps1 writes the
runs; this reads their logs).

    python tools/sweep_play.py [build/sweep/sweep.csv] [build/mp-pc/logs]

A level's load line ("file-access replay of <level>.max not started") comes first; its 3D scene can open, go back to
2D for the graphic novel's panels, and start for good at the last device Reset with a depth buffer: the play's start.
The Swap lines are 300-frame windows (d3d8.cpp). For each level: the start window (the one holding that Reset: the
level's first frames), the save window (the one holding, or ending within a second before, the time zone query that
opens the chapter's autosave: the game computes for a long frame just before it, tools/pcprof_report.py), and every
other window after the start (steady play): the highest game average, the longest game frame and frame, the lowest
fps. Writes sweep_play.csv beside sweep.csv and prints the table and the totals."""
import csv, os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
sweep_csv = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, '..', 'build', 'sweep', 'sweep.csv')
logs = sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, '..', 'build', 'mp-pc', 'logs')
swap = re.compile(r'\[\s*([0-9.]+)\].*Swap \d+: ([0-9.]+) fps, longest (\d+) ms.*longest game (\d+)\); game ([0-9.]+) ')
load = re.compile(r'\[\s*([0-9.]+)\].*file-access replay of ([\w\-]+)\.max not started')
reset = re.compile(r'\[\s*([0-9.]+)\].*d3d: Reset .* depth 1 ')
tz = re.compile(r'\[\s*([0-9.]+)\].*ExQueryNonVolatileSetting FF')

out = []
for r in csv.DictReader(open(sweep_csv)):
    if not r['level']:
        continue
    lines = open(os.path.join(logs, r['log']), errors='replace').read().splitlines()
    t_load = max(float(m.group(1)) for m in map(load.search, lines) if m and m.group(2) != 'sharedDB')
    starts = [float(m.group(1)) for m in map(reset.search, lines) if m and float(m.group(1)) > t_load]
    if not starts:
        continue
    t_start = starts[-1]
    saves = [float(m.group(1)) for m in map(tz.search, lines) if m and float(m.group(1)) > t_start]
    wins, prev = [], 0.0
    for m in map(swap.search, lines):
        if m:
            t = float(m.group(1))
            wins.append((prev, t, float(m.group(2)), int(m.group(3)), int(m.group(4)), float(m.group(5))))
            prev = t
    after = [w for w in wins if w[1] > t_start]
    if not after:
        continue
    # the level's start: from the play's start through the window holding the chapter save (its long frame comes
    # just before the save's time zone query, so a window ending up to a second before it counts too)
    t_save = saves[0] if saves and saves[0] - t_start < 15 else None
    start_ws = [w for i, w in enumerate(after) if i == 0 or (t_save is not None and w[0] < t_save + 0.0 and
                                                              (w[1] + 1.0 >= t_save or w[1] < t_save))]
    play = [w for w in after if w not in start_ws]
    row = dict(part=r['part'], index=r['index'], level=r['level'], load_s=round(t_start - t_load, 1),
               start_frame=max(w[3] for w in start_ws), start_game=max(w[4] for w in start_ws),
               save_at=round(t_save - t_start, 1) if t_save is not None else '',
               play_windows=len(play),
               game_avg_max=max((w[5] for w in play), default=''),
               game_longest=max((w[4] for w in play), default=''),
               frame_longest=max((w[3] for w in play), default=''),
               fps_min=min((w[2] for w in play), default=''))
    out.append(row)
dst = os.path.join(os.path.dirname(sweep_csv), 'sweep_play.csv')
with open(dst, 'w', newline='') as f:
    w = csv.DictWriter(f, fieldnames=list(out[0]))
    w.writeheader()
    w.writerows(out)
for o in out:
    print('%-5s %2s %-12s to play %4.1f s | start (save at +%-4s s): longest frame %4s ms | play x%d: game avg max %4s, '
          'longest game %3s, frame %3s, fps min %s' % (o['part'], o['index'], o['level'], o['load_s'], o['save_at'],
                                                       o['start_frame'], o['play_windows'], o['game_avg_max'],
                                                       o['game_longest'], o['frame_longest'], o['fps_min']))
pl = [o for o in out if o['play_windows']]
num = lambda k, f, rows=out: f(o[k] for o in rows if o[k] != '')
st = sorted(o['start_frame'] for o in out)
print('\n%d levels; steady play (%d with windows): game average at most %.1f ms, longest game frame %d ms, longest '
      'frame %d ms, lowest window %.1f fps' % (len(out), len(pl), num('game_avg_max', max, pl),
                                               num('game_longest', max, pl), num('frame_longest', max, pl),
                                               num('fps_min', min, pl)))
print('level starts (first frames and the chapter save): longest frame %d ms, median %d ms, %d over 100 ms; '
      '%d levels saved within 15 s' % (st[-1], st[len(st) // 2], sum(1 for x in st if x > 100),
                                       sum(1 for o in out if o['save_at'] != '')))
print('wrote', dst)
