#!/usr/bin/env python3
"""check_tls.py <file.elf>...: checks the two places of a libnx program's thread-local storage that Ryujinx reads.

Ryujinx names a guest thread (KThread.GetThreadName, called from its scheduler) the nn::os way: the pointer at TLS
page + 0x1F8 is taken for the thread's nn::os::ThreadType, its u16 at +0x46 for the type's version and, for version 0
(or 0xFFFF), the pointer at +0x1A8 for the thread's name. A libnx program has no ThreadType: that TLS word is libnx's
tls_tp, which points 0x10 bytes before the thread's own TLS block. So Ryujinx reads

    the u16 at TLS block + 0x36   (a version other than 0, 1 or 0xFFFF stops it: NotSupportedException)
    the u64 at TLS block + 0x198  (non-zero and not mapped: it faults, and its fault report names the thread again,
                                    until its own stack overflows)

The block ends with libnx's 1025-byte path buffer __nx_dev_path_buf, which holds the last path opened. When the name's
place falls in it, any path long enough reaches it and Ryujinx stops (MPayne-nx, 2026-12-02: the shadow check's three
thread_local vectors moved the buffer down 0x70 bytes, the place fell 64 bytes into the path, and the emulator stopped
at startup). The console never reads either place. Prints what covers each; warns when the name's place lies in the
path buffer less than SAFE bytes from its start or the version's place lies in a variable that is not a guard. Exits 0
either way (a console build is still good); the build log carries the warning.
"""
import struct
import sys

VERSION_AT, NAME_AT, SAFE = 0x36, 0x198, 160
STT_TLS = 6


def tls_symbols(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"\x7fELF" or data[4] != 2:
        raise ValueError("not an ELF64 file")
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    secs = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * shentsize) for i in range(shnum)]
    out = []
    for s in secs:
        if s[1] != 2:  # SHT_SYMTAB
            continue
        strtab = secs[s[6]]
        for o in range(s[4], s[4] + s[5], s[9]):
            name_off, info, _other, _shndx, value, size = struct.unpack_from("<IBBHQQ", data, o)
            if info & 0xF != STT_TLS or size == 0:
                continue
            n0 = strtab[4] + name_off
            name = data[n0:data.index(b"\0", n0)].decode("ascii", "replace")
            out.append((value, size, name))
    return sorted(set(out))


def covering(syms, at, n):
    return [(v, s, name) for v, s, name in syms if v < at + n and at < v + s]


def check(path):
    syms = tls_symbols(path)
    warn = []
    ver = covering(syms, VERSION_AT, 2)
    for v, s, name in ver:
        if not name.startswith("_ZGV"):  # a guard variable: only its first byte is ever set
            warn.append("the version's u16 at +0x%X lies in %s (+0x%X, %d bytes)" % (VERSION_AT, name, v, s))
    nm = covering(syms, NAME_AT, 8)
    for v, s, name in nm:
        if name == "__nx_dev_path_buf" and NAME_AT - v < SAFE:
            warn.append("the name's pointer at +0x%X lies %d bytes into the path buffer (+0x%X): a path that long "
                        "stops Ryujinx" % (NAME_AT, NAME_AT - v, v))
    desc = lambda lst: ", ".join("%s at +0x%X" % (name, v) for v, _s, name in lst) or "nothing"
    print("%s: TLS %d symbols; +0x%X (version) in %s; +0x%X (name) in %s" %
          (path, len(syms), VERSION_AT, desc(ver), NAME_AT, desc(nm)))
    for w in warn:
        print("check_tls: WARNING: %s: %s" % (path, w))


if __name__ == "__main__":
    for p in sys.argv[1:]:
        try:
            check(p)
        except (OSError, ValueError, struct.error) as e:
            print("check_tls: WARNING: %s: %s" % (p, e))
