#!/usr/bin/env python3
"""List code addresses pushed as SEH handlers (push imm; then a load of fs:[0]) that the recompiler has no function
for: an exception would reach them through an indirect call and trap ("indirect call to X has no recompiled function").

usage: seh_scan.py TEXT_ASM x86_func_mapping.cpp [lo hi]
MPayne-nx: found 0x2D29FC, the C runtime's _except_handler3, swallowed by a function decoded from its "VC20" marker.
"""
import re
import sys


def main():
    asm, mapping = sys.argv[1], sys.argv[2]
    lo = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0x11000
    hi = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0x346F30
    funcs = {int(a, 16) for a in re.findall(r'\{0x([0-9A-F]+)u, sub_', open(mapping).read())}
    lines = [l.strip() for l in open(asm, encoding='utf-8', errors='replace')]
    found = {}
    for i, l in enumerate(lines):
        m = re.match(r'([0-9a-f]+):\s+push\s+0x([0-9a-f]+)$', l)
        if not m:
            continue
        t = int(m.group(2), 16)
        if not lo <= t < hi:
            continue
        window = ' '.join(lines[i + 1:i + 4])
        if 'fs:[0x0]' in window or 'fs:[0]' in window:
            found.setdefault(t, []).append(m.group(1))
    for t in sorted(found):
        state = 'ok' if t in funcs else 'NOT A FUNCTION'
        print('%08X %-15s pushed at %s' % (t, state, ' '.join(found[t][:4])))


if __name__ == '__main__':
    main()
