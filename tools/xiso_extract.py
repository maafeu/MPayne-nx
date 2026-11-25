#!/usr/bin/env python3
"""List or extract an XDVDFS (Xbox / xiso) image.

usage:
  xiso_extract.py IMAGE            list the files
  xiso_extract.py IMAGE OUTDIR     extract everything into OUTDIR

Handles plain xiso images (volume descriptor at sector 32) and full
redump images (game partition at 0x18300000 / 0xFD90000 / 0x2080000).
"""
import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
PARTITION_OFFSETS = (0, 0x18300000, 0xFD90000, 0x2080000)


def find_base(f):
    for base in PARTITION_OFFSETS:
        f.seek(base + 32 * SECTOR)
        if f.read(20) == MAGIC:
            return base
    raise SystemExit("no XDVDFS volume descriptor found")


def walk(f, base, sector, size, prefix, out):
    """Directory entries are a binary tree stored in one extent."""
    if size == 0:
        return
    f.seek(base + sector * SECTOR)
    data = f.read(size)
    seen = set()
    stack = [0]
    while stack:
        off = stack.pop()
        if off in seen or off + 14 > len(data):
            continue
        seen.add(off)
        left, right, start, length, attr, nlen = struct.unpack_from("<HHIIBB", data, off)
        if left == 0xFFFF:
            continue
        name = data[off + 14: off + 14 + nlen].decode("latin-1")
        path = prefix + "/" + name if prefix else name
        if attr & 0x10:
            out.append((path, None, None))
            walk(f, base, start, length, path, out)
        else:
            out.append((path, start, length))
        if left:
            stack.append(left * 4)
        if right:
            stack.append(right * 4)


def main():
    img = sys.argv[1]
    outdir = sys.argv[2] if len(sys.argv) > 2 else None
    with open(img, "rb") as f:
        base = find_base(f)
        f.seek(base + 32 * SECTOR + 20)
        root_sector, root_size = struct.unpack("<II", f.read(8))
        entries = []
        walk(f, base, root_sector, root_size, "", entries)
        entries.sort()
        total = 0
        for path, start, length in entries:
            if start is None:
                if outdir:
                    os.makedirs(os.path.join(outdir, path), exist_ok=True)
                else:
                    print("%12s  %s/" % ("<dir>", path))
                continue
            total += length
            if not outdir:
                print("%12d  %s" % (length, path))
                continue
            dst = os.path.join(outdir, path)
            os.makedirs(os.path.dirname(dst) or outdir, exist_ok=True)
            f.seek(base + start * SECTOR)
            left = length
            with open(dst, "wb") as o:
                while left:
                    chunk = f.read(min(left, 1 << 20))
                    if not chunk:
                        raise SystemExit("short read in " + path)
                    o.write(chunk)
                    left -= len(chunk)
        print("%d files, %d bytes" % (sum(1 for e in entries if e[1] is not None), total))


if __name__ == "__main__":
    main()
