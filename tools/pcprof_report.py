"""MPayne-nx: tables from the PC test build's sampling profiler (host-pc/prof.cpp, MP_PC_PROF=1).

    python tools/pcprof_report.py build/mp-pc/logs/mp_123.log [--from 60 --to 70] [--thread TID] [--top 30]

--from / --to are the log's seconds (the "pcprof: on" line sets the profiler's 0 on the log's clock). Functions are
named from the run's PDB (its public symbols, through llvm-pdbutil): sub_XXXXXXXX is the recompiled guest function
at that Xbox address, other names are the runtime's and the layers' (demangled with llvm-undname). Self counts the
innermost frame (a sample in a DLL counts as [module] and, separately, under its first exe frame); inclusive counts a
function once per sample when it is anywhere in the seven frames kept. A PC profile shows what a stretch is made of,
never how long it takes on the console."""
import argparse, bisect, collections, os, re, struct, subprocess, sys

LLVM = r'C:\Program Files\LLVM\bin'


def publics(pdb):
    cache = pdb + '.publics.txt'
    if os.path.exists(cache) and os.path.getmtime(cache) >= os.path.getmtime(pdb):
        rows = [l.rstrip('\n').split(' ', 1) for l in open(cache, encoding='utf-8')]
        return [(int(a, 16), n) for a, n in rows]
    tool = os.path.join(LLVM, 'llvm-pdbutil.exe')
    sec = subprocess.run([tool, 'dump', '-section-headers', pdb], capture_output=True, text=True).stdout
    vas = [int(m.group(1), 16) for m in re.finditer(r'^\s*([0-9A-F]+) virtual address', sec, re.M)]
    out = subprocess.run([tool, 'dump', '-publics', pdb], capture_output=True, text=True).stdout
    syms, name = [], None
    for l in out.splitlines():
        m = re.search(r'S_PUB32 \[size = \d+\] `(.*)`', l)
        if m:
            name = m.group(1)
            continue
        m = re.search(r'flags = ([\w|, ]+), addr = (\d+):(\d+)', l)
        if m and name is not None:
            s, off = int(m.group(2)), int(m.group(3))
            if 'function' in m.group(1) and 1 <= s <= len(vas):
                syms.append((vas[s - 1] + off, name))
            name = None
    syms.sort()
    with open(cache, 'w', encoding='utf-8') as f:
        for a, n in syms:
            f.write('%X %s\n' % (a, n))
    return syms


def demangle(names):
    todo = [n for n in names if n.startswith('?')]
    if not todo:
        return {}
    tool = os.path.join(LLVM, 'llvm-undname.exe')
    if not os.path.exists(tool):  # the scope and name alone: ?Name@Class@ns@@... -> ns::Class::Name
        return {n: '::'.join(reversed(n[1:].split('@@')[0].split('@'))) for n in todo}
    r = subprocess.run([tool] + todo, capture_output=True, text=True).stdout
    out, cur = {}, None
    for l in r.splitlines():
        if l in todo:
            cur = l
        elif cur and l.strip():
            out[cur] = l.strip()
            cur = None
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--pdb')
    ap.add_argument('--from', dest='t_from', type=float, default=-1e9)
    ap.add_argument('--to', dest='t_to', type=float, default=1e9)
    ap.add_argument('--thread', type=int, default=0)
    ap.add_argument('--top', type=int, default=30)
    ap.add_argument('--guest', action='store_true', help='the thread with the most samples in recompiled code')
    ap.add_argument('--timeline', action='store_true', help='runs of samples with the same frames, in time order')
    a = ap.parse_args()
    base = a.log[:-4] if a.log.endswith('.log') else a.log
    exe_dir = os.path.dirname(os.path.dirname(os.path.abspath(a.log)))  # logs/ is beside the exe
    pdbs = [os.path.join(exe_dir, f) for f in os.listdir(exe_dir) if f.endswith('_pc.pdb')]
    pdb = a.pdb or (pdbs[0] if len(pdbs) == 1 else sys.exit('name the PDB with --pdb (found %d *_pc.pdb)' % len(pdbs)))
    t_on = None
    for l in open(a.log, errors='replace'):
        m = re.match(r'\[\s*([0-9.]+)\].*pcprof: on', l)
        if m:
            t_on = float(m.group(1))
    if t_on is None:
        sys.exit('no "pcprof: on" line in the log')
    mods = {}
    for l in open(base + '.modules.txt', errors='replace'):
        p = l.split()
        if p[0] != 'exe':
            mods[int(p[0])] = p[1]
    raw = open(base + '.prof', 'rb').read()
    syms = publics(pdb)
    addrs = [s[0] for s in syms]

    def fn(rva):
        i = bisect.bisect_right(addrs, rva) - 1
        return syms[i][1] if i >= 0 else '?%X' % rva

    if a.guest:
        g = collections.Counter()
        for off in range(0, len(raw) - 39, 40):
            t, tid, flags = struct.unpack_from('<fII', raw, off)
            if a.t_from <= t + t_on <= a.t_to and any(
                    fn(p).startswith(('sub_', '__imp__sub_')) for p in struct.unpack_from('<7I', raw, off + 12) if p):
                g[tid] += 1
        a.thread = g.most_common(1)[0][0] if g else 0
        print('the guest thread: %d (%d samples in recompiled code)' % (a.thread, g[a.thread]))
    if a.timeline:
        runs, cur = [], None
        for off in range(0, len(raw) - 39, 40):
            t, tid, flags = struct.unpack_from('<fII', raw, off)
            t += t_on
            if t < a.t_from or t > a.t_to or (a.thread and tid != a.thread):
                continue
            pcs = [p for p in struct.unpack_from('<7I', raw, off + 12) if p]
            key = ('[%s] ' % mods.get(flags >> 8 & 0xFF, '?') if flags & 1 else '') + ' < '.join(fn(p) for p in pcs[:4])
            if cur and cur[2] == key:
                cur[1] = t
                cur[3] += 1
            else:
                cur = [t, t, key, 1]
                runs.append(cur)
        for t0, t1, key, c in runs:
            print('%8.3f-%8.3f %4d  %s' % (t0, t1, c, key[:200]))
        return
    threads = collections.Counter()
    self_c, incl, dll, dll_under = (collections.Counter() for _ in range(4))
    n = 0
    for off in range(0, len(raw) - 39, 40):
        t, tid, flags = struct.unpack_from('<fII', raw, off)
        t += t_on
        if t < a.t_from or t > a.t_to:
            continue
        threads[tid] += 1
        if a.thread and tid != a.thread:
            continue
        pcs = [p for p in struct.unpack_from('<7I', raw, off + 12) if p]
        names = [fn(p) for p in pcs]
        n += 1
        if flags & 1:
            m = '[%s]' % mods.get(flags >> 8 & 0xFF, '?')
            self_c[m] += 1
            dll[m] += 1
            if names:
                dll_under[(m, names[0])] += 1
        elif names:
            self_c[names[0]] += 1
        for x in set(names):
            incl[x] += 1
    shown = [k for k, _ in self_c.most_common(a.top)] + [k for k, _ in incl.most_common(a.top)] + \
            [k[1] for k, _ in dll_under.most_common(a.top)]
    dm = demangle(sorted(set(shown)))
    name = lambda k: dm.get(k, k)[:110]
    print('samples by thread (all threads in the window):')
    for tid, c in threads.most_common():
        print('  %6d  thread %d' % (c, tid))
    print('\n%d samples%s, %.1f-%.1f s' % (n, ' of thread %d' % a.thread if a.thread else '',
                                           max(a.t_from, t_on), a.t_to))
    print('\nself (innermost frame):')
    for k, c in self_c.most_common(a.top):
        print('  %5.1f%%  %6d  %s' % (100.0 * c / n, c, name(k)))
    print('\ninclusive (anywhere in the kept frames):')
    for k, c in incl.most_common(a.top):
        print('  %5.1f%%  %6d  %s' % (100.0 * c / n, c, name(k)))
    if dll_under:
        print('\nDLL samples by their first exe frame:')
        for (m, k), c in dll_under.most_common(a.top):
            print('  %5.1f%%  %6d  %s under %s' % (100.0 * c / n, c, m, name(k)))


if __name__ == '__main__':
    main()
