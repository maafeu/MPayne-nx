#!/usr/bin/env python3
"""Count direct calls from one disassembly into an address range (which library functions a title calls).

usage: callers.py ASM LO HI [--sites]
ASM: llvm-objdump -d --x86-asm-syntax=intel output with sub_XXXXXXXX labels. Prints target, call count and the
first callers. MPayne-nx: used to find the XDK 3911 entry points Max Payne calls.
"""
import re
import sys
from collections import defaultdict

FUNC = re.compile(r'^([0-9a-f]{8}) <([^>]+)>:')
CALL = re.compile(r'^\s+([0-9a-f]+):\s+(call|jmp)\s+0x([0-9a-f]+)')


def main():
    asm, lo, hi = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3], 16)
    sites = '--sites' in sys.argv
    calls = defaultdict(list)
    cur = 0
    for line in open(asm, encoding='utf-8', errors='replace'):
        m = FUNC.match(line)
        if m:
            cur = int(m.group(1), 16)
            continue
        m = CALL.match(line)
        if m:
            t = int(m.group(3), 16)
            if lo <= t < hi:
                calls[t].append((int(m.group(1), 16), cur, m.group(2)))
    for t in sorted(calls):
        c = calls[t]
        funcs = sorted({f for _, f, _ in c})
        extra = ''
        if sites:
            extra = ' sites ' + ' '.join('%X' % s for s, _, _ in c[:8])
        print('%08X %4d calls from %3d funcs: %s%s' % (t, len(c), len(funcs), ' '.join('%X' % f for f in funcs[:6]), extra))


if __name__ == '__main__':
    main()
