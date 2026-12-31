#!/usr/bin/env python3
"""Costean OS: build the SD-card BOOT.BIN for the D1 Mini.
= official D1 Mini NAND boot image (FSBL + FPGA bitstream, 2025-11-10)
  with ONLY the u-boot partition replaced by the official SD-maintenance u-boot
  (same u-boot 2019.01 source; its bootcmd loads uImage/devicetree.dtb/uramdisk.image.gz from the SD card).
Usage: make_bootbin.py BOOT-NAND.bin SD-BOOT.BIN OUT"""
import struct, sys, hashlib
nand, sd, out = sys.argv[1:4]
N = bytearray(open(nand,'rb').read()); S = open(sd,'rb').read()
def hdr(d):
    iht = struct.unpack('<I', d[0x98:0x9c])[0]
    return struct.unpack('<I', d[iht+8:iht+12])[0]*4
def ph(d,i,base):
    return list(struct.unpack('<16I', d[base+i*64:base+i*64+64]))
def csum(w): return (~sum(w[:15])) & 0xffffffff
# sanity: checksum formula reproduces both originals
for d in (N, S):
    b = hdr(d)
    for i in range(3):
        w = ph(d,i,b); assert csum(w) == w[15], "partition-header checksum formula mismatch"
bn, bs = hdr(N), hdr(S)
wn, ws = ph(N,2,bn), ph(S,2,bs)
off = wn[5]*4
assert off + wn[1]*4 == len(N), "u-boot must be the last partition"
sd_uboot = S[ws[5]*4: ws[5]*4 + ws[1]*4]
assert wn[3]==ws[3] and wn[4]==ws[4] and wn[6]==ws[6]
neww = list(wn); neww[0]=neww[1]=neww[2]=ws[1]; neww[15]=csum(neww)
R = bytearray(N[:off]) + bytearray(sd_uboot)
R[bn+2*64:bn+3*64] = struct.pack('<16I', *neww)
open(out,'wb').write(R)
print('wrote', out, len(R), hashlib.sha256(R).hexdigest())
