#!/usr/bin/env python3
"""Costean OS: write a legacy U-Boot image header (the subset of mkimage used by the D1 build).

Equivalent to:
  mkimage -A arm -O linux -T ramdisk -C gzip -a 0 -e 0 -n NAME -d DATA OUT
with a fixed timestamp, so the build does not need u-boot-tools.
"""
import struct, sys, zlib

MAGIC = 0x27051956


def main():
    if len(sys.argv) != 5:
        sys.exit("usage: mkimage_ramdisk.py TIME NAME DATA OUT")
    when = int(sys.argv[1], 0)
    name = sys.argv[2].encode()
    if len(name) > 32:
        sys.exit("image name longer than 32 bytes")
    data = open(sys.argv[3], "rb").read()
    dcrc = zlib.crc32(data) & 0xFFFFFFFF

    def fields(hcrc):
        return struct.pack(">IIIIIII4B32s", MAGIC, hcrc, when, len(data), 0, 0, dcrc,
                           5, 2, 3, 1, name.ljust(32, b"\0"))

    hcrc = zlib.crc32(fields(0)) & 0xFFFFFFFF
    open(sys.argv[4], "wb").write(fields(hcrc) + data)


if __name__ == "__main__":
    main()
