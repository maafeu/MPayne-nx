"""MPayne-nx (2026-12-02, series a45): the linker's section ordering file (ld --section-ordering-file) from console
profiles (host-switch/prof.cpp, logs/prof_NNN.bin).

    python tools/section_order.py OUT.ld --hot-end HEX --pad HEX PROF.bin ELF [PROF2.bin ELF2 ...] [--min PCT]

Why: the [hot] game functions sit together in .text.hot (hot_funcs.toml), but everything after them, the port's own hot
code among it, moved whenever the port's code changed size (series a44/a45: a D3D-layer change moved the natives,
libc's memcpy and the rest by +0x460, not a multiple of a cache line, and the A/B measured the move). With this file the
link places, at the start of .text:

    crt0, a pad up to the address the hot region had (so it keeps its addresses), the game's hot region, then the
    port's hot functions in a fixed order: the game's other functions that ran, the port's game routines (natives),
    library functions, the runtime and the renderer, and the D3D layer last (it changes most often)

and everything else after them, as libnx's switch.ld has it. A change in the D3D layer then moves only what follows
it. Placement only: the code is the same.

The functions taken are those above HEX (the hot region's end) with at least PCT % (default 0.01) of the self
samples of the title thread (slot 0) or the render thread (slot 1) after 200 s, each profile read against the ELF of
the NRO that wrote it. The build compiles with -ffunction-sections at link time, so each function is its own
.text.<name> section; library functions are named by their archive's own sections (libc's memcpy family are plain
.text in their members). Reads the profiles and the libraries, writes OUT.ld.
"""
import bisect
import collections
import os
import re
import struct
import subprocess
import sys

BIN = r'C:\devkitPro\devkitA64\bin'
NM = os.path.join(BIN, 'aarch64-none-elf-nm.exe')
OBJDUMP = os.path.join(BIN, 'aarch64-none-elf-objdump.exe')
A2L = os.path.join(BIN, 'aarch64-none-elf-addr2line.exe')
LIBS = [r'C:\devkitPro\devkitA64\aarch64-none-elf\lib\libc.a', r'C:\devkitPro\devkitA64\aarch64-none-elf\lib\libm.a',
        r'C:\devkitPro\devkitA64\aarch64-none-elf\lib\libstdc++.a',
        r'C:\devkitPro\devkitA64\aarch64-none-elf\lib\libpthread.a',
        r'C:\devkitPro\devkitA64\aarch64-none-elf\lib\libsysbase.a', r'C:\devkitPro\libnx\lib\libnx.a',
        r'C:\devkitPro\libnx\lib\libdeko3d.a']
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GROUPS = ['game', 'natives', 'libraries', 'runtime', 'd3d']


def symbols(elf):
    out = subprocess.run([NM, '-n', '-S', '--defined-only', elf], capture_output=True, text=True, errors='replace').stdout
    syms = []
    for line in out.splitlines():
        p = line.split()
        if len(p) == 4 and p[2] in 'tTwW':
            syms.append((int(p[0], 16), int(p[1], 16), p[3]))
    syms.sort()
    return syms


def lib_sections():
    """function name -> (archive, member, section) for the libraries' global functions"""
    found = {}
    for lib in LIBS:
        out = subprocess.run([OBJDUMP, '-t', lib], capture_output=True, text=True, errors='replace').stdout
        member = None
        for line in out.splitlines():
            m = re.match(r'^(\S+\.o):\s+file format', line)
            if m:
                member = m.group(1)
                continue
            m = re.match(r'^[0-9a-f]{16} g\s+F (\S+)\s+[0-9a-f]+ (\S+)$', line)
            if m and member and m.group(2) not in found:
                found[m.group(2)] = (os.path.basename(lib), member, m.group(1))
    return found


def symbol_names():
    """config/game.toml's [symbols]: address (8 hex digits) -> the name the port's HLE code defines it by"""
    out, section = {}, ''
    for line in open(os.path.join(ROOT, 'exemplos', 'mp', 'config', 'game.toml'), encoding='utf-8'):
        s = re.match(r'\s*\[+([^\]]+)\]', line)
        if s:
            section = s.group(1).strip()
            continue
        m = re.match(r'\s*([A-Za-z_]\w*)\s*=\s*0x([0-9A-Fa-f]+)', line)
        if section == 'symbols' and m and int(m.group(2), 16):
            out['%08X' % int(m.group(2), 16)] = m.group(1)
    return out


def source_of(names):
    """sub_XXXXXXXX defined by the port: the source file under exemplos/mp/src naming the address, else None.
    (series a49) An HLE entry point is named in its source by its [symbols] name (HLE_STDCALL(D3DDevice_SetLight, ...)),
    not by its address: those were taken for the game's own code and placed ahead of the natives, so a change to the D3D
    layer moved every native"""
    want = {n: re.search(r'sub_([0-9A-F]{8})', n).group(1) for n in names if re.search(r'sub_([0-9A-F]{8})', n)}
    sym = symbol_names()
    files = {}
    src = os.path.join(ROOT, 'exemplos', 'mp', 'src')
    for d, _, fs in os.walk(src):
        for f in fs:
            if f.endswith('.cpp'):
                p = os.path.join(d, f)
                files[p] = open(p, encoding='utf-8', errors='replace').read()
    out = {}
    for n, hexa in want.items():
        short = hexa.lstrip('0') or '0'
        pats = [re.compile(r'sub_' + hexa + r'\b'), re.compile(r'\b' + hexa + r'\b'), re.compile(r'0x0*' + short + r'\b', re.I)]
        if hexa in sym:
            pats.insert(0, re.compile(r'(HLE_\w+|GUEST)\(\s*' + sym[hexa] + r'\b'))  # HLE_STDCALL(x, ..), X86_FUNC(GUEST(x))
        for p, text in files.items():
            if any(x.search(text) for x in pats[:3 if hexa in sym else 2]):
                out[n] = os.path.relpath(p, ROOT).replace('\\', '/')
                break
    return out


def main():
    args = sys.argv[1:]
    opt = {}
    for k in ('--hot-end', '--pad', '--min'):
        if k in args:
            i = args.index(k)
            opt[k] = args[i + 1]
            del args[i:i + 2]
    out_path, pairs = args[0], args[1:]
    hot_end = int(opt['--hot-end'], 16)
    pad = int(opt['--pad'], 16)
    min_pct = float(opt.get('--min', '0.01'))
    share = collections.defaultdict(float)  # function name -> largest share of a thread's samples
    starts = {}  # function name -> (elf, address) for addr2line
    for prof, elf in zip(pairs[0::2], pairs[1::2]):
        syms = symbols(elf)
        addrs = [s[0] for s in syms]
        data = open(prof, 'rb').read()
        cnt = [collections.Counter(), collections.Counter()]
        tot = [0, 0]
        for k in range(len(data) // 32):
            slot, when, pc = struct.unpack_from('<HHI', data, k * 32)
            if when < 20000 or slot > 1:
                continue
            tot[slot] += 1
            i = bisect.bisect_right(addrs, pc) - 1
            if i >= 0 and syms[i][0] >= hot_end and pc < syms[i][0] + max(syms[i][1], 4):
                cnt[slot][i] += 1
        for s in (0, 1):
            for i, c in cnt[s].items():
                name = syms[i][2]
                share[name] = max(share[name], 100.0 * c / max(tot[s], 1))
                starts.setdefault(name, (elf, syms[i][0]))
    names = [n for n, p in share.items() if p >= min_pct]
    libs = lib_sections()
    defined = source_of(names)
    # the rest by the source line of the function's first address (one line per address; with -i the outermost frame
    # of an LTO function came back as "??:?" where the plain form named its file)
    by_elf = collections.defaultdict(list)
    for n in names:
        if n not in libs and n not in defined:
            by_elf[starts[n][0]].append(n)
    path = {}
    for elf, ns in by_elf.items():
        res = subprocess.run([A2L, '-e', elf] + ['%x' % starts[n][1] for n in ns], capture_output=True,
                             text=True).stdout.splitlines()
        for n, l in zip(ns, res):
            path[n] = l.replace('\\', '/')
    groups = collections.defaultdict(list)
    for n in names:
        if n in libs:
            g = 'libraries'
        elif n in defined:
            g = 'd3d' if '/src/d3d/' in defined[n] else 'natives' if '/src/game/' in defined[n] else 'runtime'
        elif n.startswith(('sub_', '__body__sub_', '__imp__sub_')):
            g = 'game'
        else:
            p = path.get(n, '??')
            g = 'd3d' if '/src/d3d/' in p else 'natives' if '/src/game/' in p else 'runtime'
        groups[g].append(n)
    lines = ['/* MPayne-nx: made by tools/section_order.py (series a45; docs/MP-notes.md, "Series a45"). Placement only.',
             '   Profiles: ' + ', '.join(os.path.basename(p) for p in pairs[0::2]) +
             '; functions above %#x with %.2f %% or more of a thread\'s self samples. */' % (hot_end, min_pct),
             '/* pad %#x */' % pad,
             '.text : {', '  KEEP (*(.crt0))',
             '  /* the hot region keeps the address it had before this file (crt0 is 0x130 bytes) */',
             '  KEEP (*(.text.mp_pad))', '  *(.text.hot .text.hot.*)']
    seen = set()
    for g in GROUPS:
        lines.append('  /* %s */' % g)
        for n in sorted(groups[g], key=lambda x: -share[x]):
            if n in libs:
                lib, member, sec = libs[n]
                pat = '*%s:%s(%s)' % (lib, member, sec) if sec == '.text' else '*(%s)' % sec
                # a link with -g takes libc from libg.a (gcc's specs: -lg before -lc), devkitA64's copy of libc.a
                if sec == '.text' and lib == 'libc.a':
                    pat += ' *libg.a:%s(%s)' % (member, sec)
            else:
                base = n.split('.')[0]
                pat = '*(.text.%s .text.%s.*)' % (base, base)
            if pat in seen:
                continue
            seen.add(pat)
            lines.append('  %s  /* %.2f %% */' % (pat, share[n]))
    lines.append('}')
    with open(out_path, 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('%s: %d functions (%s), pad %#x' % (out_path, len(seen), ', '.join('%s %d' % (g, len(groups[g])) for g in GROUPS),
                                              pad))


if __name__ == '__main__':
    main()
