#!/usr/bin/env python3
"""List the XDK 3911 DirectSound C wrappers: each adjusts the interface pointer and calls a vtable slot.

usage: ds_thunks.py DSOUND_ASM LO HI
Prints address, the this-adjustment, the vtable slot (byte offset / 4), the bytes the wrapper's ret pops (so its
argument count) and how many direct calls the game makes to it (from text.asm next to the listing, when present).
"""
import os
import re
import sys

FUNC = re.compile(r'^([0-9a-f]{8}) <([^>]+)>:')
INSN = re.compile(r'^\s+([0-9a-f]+):\s+(.*)$')


def main():
    asm, lo, hi = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3], 16)
    calls = {}
    text = os.path.join(os.path.dirname(asm), 'text.asm')
    if os.path.exists(text):
        for line in open(text, encoding='utf-8', errors='replace'):
            m = re.search(r'call\s+0x([0-9a-f]+)', line)
            if m:
                t = int(m.group(1), 16)
                calls[t] = calls.get(t, 0) + 1
    funcs = {}
    cur = None
    for line in open(asm, encoding='utf-8', errors='replace'):
        m = FUNC.match(line)
        if m:
            cur = int(m.group(1), 16)
            funcs[cur] = []
            continue
        m = INSN.match(line)
        if m and cur is not None:
            funcs[cur].append(m.group(2).strip())
    for a in sorted(funcs):
        if not lo <= a < hi:
            continue
        ins = funcs[a]
        adj = ''
        slot = ''
        ret = ''
        target = ''
        for t in ins:
            m = re.search(r'lea\s+ecx, \[eax - (0x[0-9a-f]+)\]', t) or re.search(r'add\s+eax, -(0x[0-9a-f]+)', t)
            if m and not adj:
                adj = '-' + m.group(1)
            m = re.search(r'call\s+dword ptr \[e[a-z]{2} \+ (0x[0-9a-f]+)\]', t)
            if m and not slot:
                slot = int(m.group(1), 16) // 4
            m = re.search(r'call\s+dword ptr \[e[a-z]{2}\]$', t)
            if m and slot == '':
                slot = 0
            m = re.match(r'(call|jmp)\s+0x([0-9a-f]+)', t)
            if m and not target:
                target = m.group(2)
            m = re.match(r'ret\s*(0x[0-9a-f]+)?', t)
            if m and not ret:
                ret = int(m.group(1), 16) if m.group(1) else 0
        print('%08X adj %-6s slot %-4s ret %-4s calls %-3d target %-8s n %d | %s' % (
            a, adj, slot, ret, calls.get(a, 0), target, len(ins), ' ; '.join(ins[:3])[:110]))


if __name__ == '__main__':
    main()
