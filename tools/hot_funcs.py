"""MPayne-nx: the [hot] funcs list from console profiles (host-switch/prof.cpp, logs/prof_NNN.bin).

    python tools/hot_funcs.py OUT.toml PROF.bin ELF [PROF2.bin ELF2 ...] [--min N]

Every recompiled function (sub_XXXXXXXX, its __imp__ body or weak entry) with at least N self samples (default 1) in
any thread of the given profiles, each profile read against the ELF of the NRO that wrote it. The recompiler emits the
listed functions into .text.hot.<name> sections, which libnx's switch.ld places together ahead of the rest of .text
(docs/MP-notes.md, "Hot code together"). Placement only: the code is the same. Reads the profiles, writes OUT.toml.
"""
import bisect
import collections
import re
import struct
import subprocess
import sys

NM = r'C:\devkitPro\devkitA64\bin\aarch64-none-elf-nm.exe'


def symbols(elf):
    out = subprocess.run([NM, '-n', '--defined-only', elf], capture_output=True, text=True, errors='replace').stdout
    addrs, names = [], []
    for line in out.splitlines():
        p = line.split()
        if len(p) == 3 and p[1] in 'tTwW':
            addrs.append(int(p[0], 16))
            names.append(p[2])
    return addrs, names


def main():
    args = sys.argv[1:]
    min_samples = 1
    if '--min' in args:
        i = args.index('--min')
        min_samples = int(args[i + 1])
        del args[i:i + 2]
    out_path, pairs = args[0], args[1:]
    if not pairs or len(pairs) % 2:
        sys.exit(__doc__)
    counts = collections.Counter()
    sources = []
    for prof, elf in zip(pairs[0::2], pairs[1::2]):
        addrs, names = symbols(elf)
        data = open(prof, 'rb').read()
        n = len(data) // 32
        for k in range(n):
            pc = struct.unpack_from('<I', data, k * 32 + 4)[0]
            i = bisect.bisect_right(addrs, pc) - 1
            if i < 0:
                continue
            # (2026-11-30, [xbe] reg_calls) the register entries' bodies and forwarders too, and GCC's clones of
            # them (.isra.0, .part.0, .constprop.0, .lto_priv.0)
            m = re.fullmatch(r'(?:__imp__|__body__|__reg__)?sub_([0-9A-Fa-f]{8})(?:_ool)?(?:\.[a-z_]+\.\d+)*', names[i])
            if m:
                counts[int(m.group(1), 16)] += 1
        sources.append('%s (%d samples)' % (prof.replace('\\', '/').split('/')[-1], n))
    hot = sorted((va for va, c in counts.items() if c >= min_samples), key=lambda va: -counts[va])
    with open(out_path, 'w', newline='\n') as f:
        f.write('# [hot] funcs: the recompiled functions with %d or more self samples in %s, hottest first. Made by\n'
                '# tools/hot_funcs.py; the recompiler places them together in .text.hot (docs/MP-notes.md, "Hot code\n'
                '# together"). Included by game.toml.\n[hot]\nfuncs = [\n' % (min_samples, ', '.join(sources)))
        for k in range(0, len(hot), 8):
            f.write('    ' + ', '.join('0x%X' % va for va in hot[k:k + 8]) + ',\n')
        f.write(']\n')
    print('%d functions listed in %s' % (len(hot), out_path))


if __name__ == '__main__':
    main()
