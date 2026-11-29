"""csr_join.py PROF ELF CSV [--top N]: the console profile's samples on context loads and stores of ebx, esi, edi and
ebp (ctx+12, 24, 28, 20) in the N recompiled functions with the most self samples, split by whether the survey
(XBE_CSR_SURVEY's CSV) finds the function eligible to keep that register in a host local: it saves the register in a
prologue and preserves it, reads no caller value, has no saved tail and no exception frame, and none of its direct
callees breaks or reads the register. Reads only."""
import bisect
import collections
import csv
import os
import re
import struct
import subprocess
import sys

BIN = r'C:\devkitPro\devkitA64\bin'
prof, elf, csvp = sys.argv[1:4]
top = int(sys.argv[sys.argv.index('--top') + 1]) if '--top' in sys.argv else 60
REG_OFF = {12: 0, 24: 1, 28: 2, 20: 3}  # ctx offset -> bit (ebx, esi, edi, ebp)
NAMES = ['ebx', 'esi', 'edi', 'ebp']

surv = {}
for row in csv.DictReader(open(csvp)):
    surv[int(row['va'], 16)] = row


def eligible(row):
    m = 0
    for k in range(4):
        b = 1 << k
        ok = (int(row['preserves']) & b and int(row['saves']) & b and not int(row['reads']) & b and
              not int(row['tail_saved']) & b and row['eh'] == '0' and not int(row['callee_breaks']) & b and
              not int(row['callee_reads']) & b)
        if ok:
            m |= b
    return m


syms = []
for line in subprocess.run([os.path.join(BIN, 'aarch64-none-elf-nm.exe'), '-S', '--defined-only', elf],
                           capture_output=True, text=True, errors='replace').stdout.splitlines():
    p = line.split()
    if len(p) == 4 and p[2] in 'tTwW':
        syms.append((int(p[0], 16), int(p[1], 16), p[3]))
syms.sort()
starts = [s[0] for s in syms]
pcs = collections.Counter()
total = 0
data = open(prof, 'rb').read()
for i in range(0, len(data) - 31, 32):
    s, w, pc = struct.unpack_from('<HHI', data, i)
    if s:
        continue
    total += 1
    pcs[pc] += 1
fn = collections.Counter()
for pc, n in pcs.items():
    k = bisect.bisect_right(starts, pc) - 1
    if k >= 0 and pc < syms[k][0] + syms[k][1]:
        fn[k] += n
rec = [(n, k) for k, n in fn.items() if re.match(r'(__imp__)?sub_[0-9A-F]{8}$', syms[k][2])]
rec.sort(reverse=True)
MEM = re.compile(r'\[(x\d+)(?:, #(\d+))?\]')
tot_csr = [0, 0, 0, 0]
elig_csr = [0, 0, 0, 0]
self_sum = 0
print('%6s  %-22s %-5s  %s' % ('self%', 'function', 'elig', 'samples on ctx ebx/esi/edi/ebp loads+stores'))
for n, k in rec[:top]:
    a, size, name = syms[k]
    va = int(name[-8:], 16)
    row = surv.get(va)
    em = eligible(row) if row else 0
    out = subprocess.run([os.path.join(BIN, 'aarch64-none-elf-objdump.exe'), '-d', '--no-show-raw-insn',
                          '--start-address=0x%x' % a, '--stop-address=0x%x' % (a + size), elf],
                         capture_output=True, text=True, errors='replace').stdout
    lines = []
    for line in out.splitlines():
        m = re.match(r'\s*([0-9a-f]+):\s+(\S+)\s*(.*)', line)
        if m:
            lines.append((int(m.group(1), 16), m.group(2), m.group(3)))
    ctxr = set()
    for pc, op, args in lines[:40]:
        m = re.match(r'(x\d+), x0$', args)
        if op == 'mov' and m:
            ctxr.add(m.group(1))
    per = [0, 0, 0, 0]
    for pc, op, args in lines:
        if pc not in pcs or not op.startswith(('ld', 'st')):
            continue
        mm = MEM.search(args)
        if not mm or mm.group(1) not in ctxr:
            continue
        off = int(mm.group(2) or 0)
        if off in REG_OFF:
            per[REG_OFF[off]] += pcs[pc]
    self_sum += n
    for r in range(4):
        tot_csr[r] += per[r]
        if em >> r & 1:
            elig_csr[r] += per[r]
    flags = ''.join(NAMES[r][1] if em >> r & 1 else '.' for r in range(4))
    print('%5.2f%%  %-22s %-5s  %s' % (100.0 * n / total, name, flags, ' '.join('%d' % x for x in per)))
print('top %d: %.1f%% of the thread' % (top, 100.0 * self_sum / total))
for r in range(4):
    print('%s: %.2f%% of the thread on its context loads/stores in these functions, %.2f%% in eligible ones' %
          (NAMES[r], 100.0 * tot_csr[r] / total, 100.0 * elig_csr[r] / total))
print('all four: %.2f%% of the thread, %.2f%% eligible' % (100.0 * sum(tot_csr) / total, 100.0 * sum(elig_csr) / total))
