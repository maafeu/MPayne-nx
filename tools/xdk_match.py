#!/usr/bin/env python3
"""Rank candidate functions of an XBE for the XDK names of an existing signature set.

Used to bring up a new XDK build (MPayne-nx: XDK 3911/3925), where the signature hashes find almost nothing because
the library code changed. For each named function of the signature files the candidates in the same section are
scored by their constants (the `k` lists: NV2A methods, error codes and masks survive between XDK builds; structure
offsets do not), the bytes their `ret` pops and their size, and the best few are printed for checking by hand.

usage: xdk_match.py ASM SIGNATURES.toml [SIGNATURES2.toml ...] [--only NAME,...] [--top N]

ASM is llvm-objdump -d --x86-asm-syntax=intel output of the section(s), with sub_XXXXXXXX labels (xbe2pe.py).
"""
import re
import sys
import tomllib
from collections import Counter

FUNC = re.compile(r'^([0-9a-f]{8}) <([^>]+)>:')
INSN = re.compile(r'^\s+([0-9a-f]+):\s+(.*)$')
HEX = re.compile(r'0x[0-9a-f]+')


def parse_asm(path, lo, hi):
    funcs = {}
    cur = None
    for line in open(path, encoding='utf-8', errors='replace'):
        m = FUNC.match(line)
        if m:
            cur = int(m.group(1), 16)
            funcs[cur] = {'name': m.group(2), 'insns': []}
            continue
        m = INSN.match(line)
        if m and cur is not None:
            funcs[cur]['insns'].append((int(m.group(1), 16), m.group(2).strip()))
    out = {}
    for a, f in funcs.items():
        k = []
        ret = None
        for addr, text in f['insns']:
            if text.startswith('ret'):
                mm = HEX.search(text)
                ret = int(mm.group(0), 16) if mm else 0
            if 'esp' in text or 'ebp' in text:
                continue
            if text.startswith(('call', 'j', 'loop')):
                continue
            for h in HEX.findall(text):
                v = int(h, 16)
                if v < 0x40:
                    continue
                if lo <= v < hi:  # an image address
                    continue
                k.append(v)
        size = (f['insns'][-1][0] - a + 1) if f['insns'] else 0
        out[a] = {'name': f['name'], 'k': Counter(k), 'ret': ret, 'size': size, 'n': len(f['insns'])}
    return out


def load_sigs(paths):
    sigs = {}
    for p in paths:
        t = tomllib.loads(open(p, encoding='utf-8').read())
        for name, s in t.get('symbols', {}).items():
            if not s:
                continue
            sigs.setdefault(name, []).append(s)
    return sigs


def score(sig, f):
    sk = Counter(sig.get('k', []))
    fk = f['k']
    if sk or fk:
        inter = sum((sk & fk).values())
        union = sum((sk | fk).values())
        jac = inter / union if union else 0.0
    else:
        jac = 0.0
    s = jac * 10
    if 'ret' in sig and f['ret'] is not None and sig['ret'] == f['ret']:
        s += 2
    ln = sig.get('len', 0)
    if ln and f['size']:
        r = min(ln, f['size']) / max(ln, f['size'])
        s += r * 2
    return s


def main():
    args = sys.argv[1:]
    only = None
    top = 5
    if '--only' in args:
        i = args.index('--only')
        only = set(args[i + 1].split(','))
        del args[i:i + 2]
    if '--top' in args:
        i = args.index('--top')
        top = int(args[i + 1])
        del args[i:i + 2]
    asm, sigpaths = args[0], args[1:]
    funcs = parse_asm(asm, 0x10000, 0x10000 + 0x53EFC0)
    sigs = load_sigs(sigpaths)
    for name in sorted(sigs):
        if only and name not in only:
            continue
        best = []
        for s in sigs[name]:
            for a, f in funcs.items():
                best.append((score(s, f), a))
        best.sort(reverse=True)
        seen = set()
        line = []
        for sc, a in best:
            if a in seen:
                continue
            seen.add(a)
            f = funcs[a]
            line.append('%08X(%.1f,r%s,%d)' % (a, sc, f['ret'], f['size']))
            if len(line) >= top:
                break
        s0 = sigs[name][0]
        print('%-48s len %-5s ret %-3s | %s' % (name, hex(s0.get('len', 0)), s0.get('ret'), ' '.join(line)))


if __name__ == '__main__':
    main()
