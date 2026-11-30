"""prof_x86.py PROF ELF GENDIR [--slot S] [--out FILE]: each sample of the slot in recompiled code mapped through the
ELF's line table (addr2line -i, the innermost location in a generated x86_recomp file) to the x86 instruction whose
comment heads that line's stretch, then the samples summed by instruction class. A mapping counts only when the x86
address lies in a function whose body holds that line (the sources may have moved since the build). Reads only."""
import bisect
import collections
import glob
import os
import re
import struct
import subprocess
import sys

BIN = 'C:/devkitPro/devkitA64/bin/'
prof, elf, gendir = sys.argv[1:4]
slot = int(sys.argv[sys.argv.index('--slot') + 1]) if '--slot' in sys.argv else 0
out = sys.argv[sys.argv.index('--out') + 1] if '--out' in sys.argv else None

# recompiled functions' ranges
nm = subprocess.run([BIN + 'aarch64-none-elf-nm.exe', '-S', '--defined-only', elf], capture_output=True, text=True).stdout
rng = []
for line in nm.splitlines():
    p = line.split()
    if len(p) == 4 and re.match(r'(__imp__)?sub_[0-9A-F]{8}$', p[3]):
        rng.append((int(p[0], 16), int(p[1], 16), p[3]))
rng.sort()
starts = [r[0] for r in rng]

data = open(prof, 'rb').read()
pcs = collections.Counter()
total = 0
for i in range(0, len(data) - 31, 32):
    s, when, pc = struct.unpack_from('<HHI', data, i)
    if s != slot:
        continue
    total += 1
    k = bisect.bisect_right(starts, pc) - 1
    if k >= 0 and pc < rng[k][0] + rng[k][1]:
        pcs[pc] += 1
rec = sum(pcs.values())
print(f'slot {slot}: {total} samples, {rec} in recompiled code ({100 * rec / total:.1f} %), {len(pcs)} distinct pcs')

# generated sources: per file, line -> (x86 address, text) of the comment heading it, and line -> function address
heads = {}
funcs = {}
cre = re.compile(r'^\t// ([0-9A-F]{8}) (.*)$')
fre = re.compile(r'^X86_(?:WEAK_)?FUNC(?:_HOT)?\((?:__imp__)?sub_([0-9A-F]{8})')
for path in glob.glob(os.path.join(gendir, 'x86_recomp*.cpp')):
    h = [None]
    f = [None]
    cur = None
    fn = None
    with open(path, encoding='utf-8', errors='replace') as fh:
        for ln in fh:
            m = cre.match(ln)
            if m:
                cur = (int(m.group(1), 16), m.group(2))
            m = fre.match(ln)
            if m:
                fn = int(m.group(1), 16)
                cur = None
            h.append(cur)
            f.append(fn)
    heads[os.path.basename(path)] = h
    funcs[os.path.basename(path)] = f

# addr2line over the distinct pcs
addrs = sorted(pcs)
inp = '\n'.join(f'0x{a:x}' for a in addrs) + '\n'
r = subprocess.run([BIN + 'aarch64-none-elf-addr2line.exe', '-a', '-i', '-e', elf], input=inp, capture_output=True,
                   text=True)
loc = {}
cura = None
for ln in r.stdout.splitlines():
    if ln.startswith('0x'):
        cura = int(ln, 16)
        loc[cura] = []
    elif cura is not None:
        loc[cura].append(ln.strip())

lre = re.compile(r'(x86_recomp[^/\\:]*\.cpp):(\d+)')
klass = collections.Counter()
mnem = collections.Counter()
insn = collections.Counter()
callv = collections.Counter()
inlv = collections.Counter()
unmapped = 0
bad = 0
for a, n in pcs.items():
    hit = None
    for l in loc.get(a, []):
        m = lre.search(l)
        if m and m.group(1) in heads:
            hit = (m.group(1), int(m.group(2)))
            break
    if not hit:
        unmapped += n
        continue
    fname, line = hit
    inner = loc.get(a, ['?'])[0]
    inner_file = re.split(r'[/\\]', re.sub(r':(\d+|\?).*$', '', inner))[-1] if inner else '?'
    via_inl = not inner_file.startswith('x86_recomp')
    h = heads[fname]
    if line >= len(h) or h[line] is None:
        unmapped += n
        continue
    xa, text = h[line]
    fa = funcs[fname][line]
    if fa is None or xa < fa or xa > fa + 0x4000:
        bad += n
        continue
    t = text.lower()
    op = t.split()[0] if t.split() else '?'
    if op in ('rep', 'lock', 'repne', 'repe') and len(t.split()) > 1:
        op = op + ' ' + t.split()[1]
    mem = '[' in t
    stack = bool(re.search(r'\[(esp|ebp)[\]+\-]', t))
    if op.startswith('f'):
        c = 'x87'
    elif op in ('call',):
        c = 'call'
    elif op in ('ret', 'retn'):
        c = 'ret'
    elif op in ('push', 'pop'):
        c = 'push/pop'
    elif op.startswith('j') or op in ('loop',):
        c = 'jump'
    elif op.startswith('rep') or op.startswith('movs') or op.startswith('stos'):
        c = 'string'
    elif stack and op in ('mov', 'movzx', 'movsx', 'lea'):
        dst = t.split(None, 1)[1].split(',')[0] if ',' in t else ''
        c = 'stack store' if '[' in dst else ('lea stack' if op == 'lea' else 'stack load')
    elif stack:
        c = 'stack alu'
    elif mem and op in ('mov', 'movzx', 'movsx'):
        dst = t.split(None, 1)[1].split(',')[0] if ',' in t else ''
        c = 'mem store' if '[' in dst else 'mem load'
    elif mem and op == 'lea':
        c = 'lea'
    elif mem:
        c = 'mem alu/cmp'
    elif op in ('cmp', 'test'):
        c = 'cmp/test reg'
    else:
        c = 'alu reg'
    if c == 'call' and via_inl:
        c = 'call (inlined ' + inner_file + ')'
        tgt = t.split(None, 1)[1] if ' ' in t else '?'
        inlv[tgt] += n
    elif c == 'call':
        callv[(xa, text)] += n
    klass[c] += n
    mnem[op] += n
    insn[(xa, text)] += n

mapped = sum(klass.values())
print(f'mapped {mapped} ({100 * mapped / rec:.1f} % of recompiled), unmapped {unmapped}, outside their function {bad}')
print('\n-- by class (% of mapped samples)')
for c, n in klass.most_common():
    print(f'{100 * n / mapped:6.2f}%  {c}')
print('\n-- by mnemonic')
for c, n in mnem.most_common(30):
    print(f'{100 * n / mapped:6.2f}%  {c}')
print('\n-- calls with code from other sources inlined under them, by target (top 25)')
for tgt, n in inlv.most_common(25):
    print(f'{100 * n / mapped:6.2f}%  {tgt}')
print('\n-- call lines with no inlined code under them (top 25)')
for (xa, text), n in callv.most_common(25):
    print(f'{100 * n / mapped:6.2f}%  {xa:08X} {text}')
if out:
    with open(out, 'w') as fo:
        for (xa, text), n in insn.most_common(400):
            fo.write(f'{n:6d} {100 * n / mapped:5.2f}%  {xa:08X} {text}\n')
