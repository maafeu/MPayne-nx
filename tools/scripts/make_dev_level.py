#!/usr/bin/env python3
"""Write a PC cmd script that opens the developer menu (T:\\EnableDeveloperMode.txt present), Preview Levels, a part
and one of its levels, then walks and shoots a little, with shots along the way.

usage: make_dev_level.py PART_INDEX LEVEL_INDEX OUT.txt [--switch]
PART_INDEX: 0 Intro, 1 Part Ia, 2 Part Ib, 3 Part II, 4 Part IIIa, 5 Part IIIb (the order of the list)
--switch: Ryujinx timing (the emulated menu takes input later; presses further apart)
--boot "S1,S2,..." | none: MPayne-nx (2026-11-25), the console: the seconds of the presses through the films and the
           legal screen instead of the PC's or Ryujinx's; none: no presses (the console's films and legal screen end by
           themselves, the main menu up by about 95 s in its first run)
--start S: the second of the [developer] press on the main menu (with --boot)
--hold S: seconds to stay in the level after the walk (a comment line marks the end; default 0)
"""
import sys


def arg(name, default=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def main():
    part, level, out = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
    sw = '--switch' in sys.argv or '--boot' in sys.argv
    t = 38.0 if sw else 18.0
    gap = 3.0 if sw else 1.5
    hold = float(arg('--hold', 0))
    lines = ['# developer mode: Preview Levels, part %d, level %d' % (part, level)]
    if '--boot' in sys.argv:
        # "none": the console reaches the main menu by itself (films, legal screen and loading: about 95 s)
        if arg('--boot') != 'none':
            lines += ['%g A' % float(b) for b in arg('--boot').split(',')]
        t = float(arg('--start'))
    else:
        lines += ['6 A', '9 A']
        if sw:
            lines += ['12 A', '16 A']
    lines.append('%g A' % t)               # [developer]
    t += gap + 1
    for _ in range(7):                      # down to Preview Levels
        lines.append('%g DOWN' % t)
        t += gap
    lines.append('%g A' % t)                # Preview Levels
    t += gap + 1
    for _ in range(part):
        lines.append('%g DOWN' % t)
        t += gap
    lines.append('%g A' % t)                # the part
    t += gap + 1
    lines.append('%g SHOT' % t)
    for _ in range(level):
        lines.append('%g DOWN' % t)
        t += gap
    lines.append('%g A' % t)                # the level
    for k in range(8):                      # through a graphic novel, if the level starts with one
        lines.append('%g A' % (t + 6 + k * 2.5))
    t += 30 if sw else 26
    lines.append('%g SHOT' % t)
    lines += ['%g LS 120' % (t + 2), '%g ZR' % (t + 5), '%g ZR' % (t + 6), '%g LSR 40' % (t + 7), '%g LS 120' % (t + 9),
              '%g SHOT' % (t + 12)]
    if hold:
        lines.append('# in the level until %g' % (t + 12 + hold))
    open(out, 'w', newline='\n').write('\n'.join(lines) + '\n')
    print(out, 'ends at', t + 12 + hold)


if __name__ == '__main__':
    main()
