# icall_merge.py OUT LOG...: the [icall] table from PC logs run with XBE_ICALL_STATS: in each log the counts of
# its second and third 30 s windows (the level), each call site with 2,000 calls or more there, each target that took
# a quarter of that site's calls or more in that log; over all logs the qualifying targets ordered by their calls
# summed over the logs where they qualified, two at most. Site FFFFFFF0 (calls from host code) is left out.
import re
import sys
from collections import defaultdict

HEAD = re.compile(r'icall: (\d+) calls in 30 s')
PAIR = re.compile(r'icall: site ([0-9A-F]{8}) target ([0-9A-F]{8}) (\d+)')
LEVEL = re.compile(r'file-access replay of ([a-z0-9_-]+)')


def read(path):
    win = 0
    level = '?'
    counts = defaultdict(lambda: defaultdict(int))
    listed = 0
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = LEVEL.search(line)
            if m:
                level = m.group(1)
            if HEAD.search(line):
                win += 1
                continue
            m = PAIR.search(line)
            if m and win in (2, 3):
                site, tgt, n = int(m.group(1), 16), int(m.group(2), 16), int(m.group(3))
                if site == 0xFFFFFFF0:
                    continue
                counts[site][tgt] += n
                listed += 1
    return level, counts, listed


def main():
    out = sys.argv[1]
    score = defaultdict(lambda: defaultdict(int))
    origin = defaultdict(set)
    for path in sys.argv[2:]:
        level, counts, listed = read(path)
        n = 0
        for site, tg in counts.items():
            tot = sum(tg.values())
            if tot < 2000:
                continue
            for t, c in tg.items():
                if c * 4 >= tot:
                    score[site][t] += c
                    origin[site].add(level)
                    n += 1
        print(f'{path}: {level}, {listed} pairs listed, {n} qualifying site and target pairs')
    rows = []
    for site, tg in score.items():
        best = sorted(tg.items(), key=lambda kv: -kv[1])[:2]
        rows.append((site, best, sum(c for _, c in best), sorted(origin[site])))
    rows.sort(key=lambda r: r[0])
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        for site, best, tot, lv in rows:
            if len(best) == 1:
                v = f'0x{best[0][0]:X}'
            else:
                v = '[' + ', '.join(f'0x{t:X}' for t, _ in best) + ']'
            f.write(f'"0x{site:X}" = {v}\n')
    two = sum(1 for r in rows if len(r[1]) == 2)
    print(f'{len(rows)} sites, {two} with two targets -> {out}')


main()
