#!/usr/bin/env python3
"""Print an XBE's header, certificate, sections and XDK library versions."""
import struct
import sys
import datetime


def main():
    data = open(sys.argv[1], "rb").read()
    if data[:4] != b"XBEH":
        raise SystemExit("not an XBE")
    base, = struct.unpack_from("<I", data, 0x104)
    (hdr_size, img_size, img_hdr_size, timestamp, cert_addr, n_sec, sec_addr,
     init_flags, entry, tls_addr) = struct.unpack_from("<IIIIIIIIII", data, 0x108)

    def off(va):
        return va - base

    print("base %08X image size %08X timestamp %s" % (
        base, img_size, datetime.datetime.utcfromtimestamp(timestamp)))
    # entry point is XOR-encoded (retail key / debug key)
    for name, key in (("retail", 0xA8FC57AB), ("debug", 0x94859D4B)):
        e = entry ^ key
        if base <= e < base + img_size:
            print("entry %08X (%s key)" % (e, name))
    c = off(cert_addr)
    title_id, = struct.unpack_from("<I", data, c + 8)
    title_name = data[c + 12:c + 12 + 80].decode("utf-16le").split("\0")[0]
    region, = struct.unpack_from("<I", data, c + 0xA0)
    version, = struct.unpack_from("<I", data, c + 0xAC)
    print("title id %08X '%s' region %X cert version %d" % (title_id, title_name, region, version))
    (kthunk,) = struct.unpack_from("<I", data, 0x158)
    for name, key in (("retail", 0x5B6D40B6), ("debug", 0xEFB1F152)):
        k = kthunk ^ key
        if base <= k < base + img_size:
            print("kernel thunk %08X (%s key)" % (k, name))
    n_lib, lib_addr = struct.unpack_from("<II", data, 0x160)
    print("library versions:")
    for i in range(n_lib):
        o = off(lib_addr) + i * 16
        name = data[o:o + 8].split(b"\0")[0].decode()
        major, minor, build, flags = struct.unpack_from("<HHHH", data, o + 8)
        print("  %-8s %d.%d.%d flags %04X" % (name, major, minor, build, flags))
    print("sections:")
    for i in range(n_sec):
        o = off(sec_addr) + i * 56
        flags, va, vsize, raw, rsize, name_addr = struct.unpack_from("<IIIIII", data, o)
        no = off(name_addr)
        name = data[no:data.index(b"\0", no)].decode()
        print("  %-10s va %08X vsize %08X raw %08X rsize %08X flags %X" % (name, va, vsize, raw, rsize, flags))


if __name__ == "__main__":
    main()
