#!/usr/bin/env python3
"""Print functions from an llvm-objdump listing, compactly (no nop padding, no blank lines).

usage: showfn.py ASM ADDR[,ADDR...] [--max N]
"""
import re
import sys

FUNC = re.compile(r'^([0-9a-f]{8}) <([^>]+)>:')


def main():
    asm = sys.argv[1]
    want = {int(a, 16) for a in sys.argv[2].split(',')}
    mx = 400
    if '--max' in sys.argv:
        mx = int(sys.argv[sys.argv.index('--max') + 1])
    on = False
    n = 0
    for line in open(asm, encoding='utf-8', errors='replace'):
        m = FUNC.match(line)
        if m:
            on = int(m.group(1), 16) in want
            n = 0
            if on:
                print('== %s %s' % (m.group(1), m.group(2)))
            continue
        if not on or not line.strip():
            continue
        s = line.rstrip()
        if s.endswith('\tnop') or s.endswith('int3'):
            continue
        n += 1
        if n <= mx:
            # drop the leading spaces and the tab llvm-objdump puts after the address
            print(re.sub(r'^\s+([0-9a-f]+):\s+', r'\1 ', s))


if __name__ == '__main__':
    main()
