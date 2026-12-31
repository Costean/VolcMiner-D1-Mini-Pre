#!/bin/sh
# Build the Costean OS D1 1.0.0-costean.18 SD-card files from your own stock
# VolcMiner firmware plus the official VolcMiner SD-maintenance BOOT.BIN.
# Nothing here writes to a miner. The result is five files for a FAT32 card.
#
# Usage:
#   tools/build.sh STOCK_FW SD_BOOT_BIN [OUT_DIR]
#
#   STOCK_FW     the stock VolcMiner D1 MINI firmware package dated 2025-11-10
#                (fw.gz / .tar.gz), or a directory that contains
#                BOOT-NAND.bin, devicetree.dtb, uImage and initramfs.bin.SD
#   SD_BOOT_BIN  BOOT.BIN from the official VolcMiner SD maintenance package
#                (SD_maintian), used only for its SD-boot U-Boot
#   OUT_DIR      default: ./build-out
#
# Environment:
#   TC           toolchain directory with zig, mbedtls-3.6.5 and secp256k1-0.7.0
#                (default: ./toolchain). See README "Build from source".
set -eu

HERE=$(cd "$(dirname "$0")/.." && pwd)
STOCK=${1:?stock firmware package or directory}
SDBOOT=${2:?official SD-maintenance BOOT.BIN}
OUT=${3:-$HERE/build-out}
EPOCH=1798581600   # 2026-12-29 17:00 ET, fixed so the build is reproducible
VERSION=1.0.0-costean.18

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

if [ -d "$STOCK" ]; then
  SRC=$STOCK
else
  mkdir -p "$WORK/stock"
  tar -xzf "$STOCK" -C "$WORK/stock"
  SRC=$(dirname "$(find "$WORK/stock" -name initramfs.bin.SD | head -n 1)")
fi
for f in BOOT-NAND.bin devicetree.dtb uImage initramfs.bin.SD; do
  [ -f "$SRC/$f" ] || { echo "missing $f in the stock firmware" >&2; exit 1; }
done

check() {
  got=$(sha256sum "$1" | cut -d' ' -f1)
  if [ "$got" != "$2" ]; then
    echo "warning: $3 sha256 $got differs from the stock 2025-11-10 file $2" >&2
  fi
}
check "$SRC/initramfs.bin.SD" aa84805c60708c03009951d38625498daee59970dc4f8f52b59dfb89b11a1d3a "initramfs.bin.SD"
check "$SRC/BOOT-NAND.bin" 83bd4f66361dfcae60d188e9868a8d080a0b02d218e921137b794fee83bb15be "BOOT-NAND.bin"
check "$SRC/uImage" be5a274c2819d7e82cceadb6cba43d261edddd0612714a869086559c6c94fb20 "uImage"
check "$SRC/devicetree.dtb" e2190c8c1cf270ec5d9d0e9185fe58d3e02e7fa58e3d50d85669524137e347cb "devicetree.dtb"
check "$SDBOOT" 21128de7121e619d4340facbf299f61317f1a3e892cc2db37c78a10e72031842 "SD BOOT.BIN"

echo "== building costean-stratum and costean-https (static ARM)"
TC=${TC:-$HERE/toolchain}
export TC
TARGET=arm sh "$HERE/src/costean-stratum/build.sh" >/dev/null
TARGET=arm sh "$HERE/src/costean-https/build.sh" >/dev/null

echo "== preparing overlay from the stock initramfs"
python3 "$HERE/tools/prepare_overlay.py" "$SRC/initramfs.bin.SD" "$WORK/overlay"
cp "$HERE/src/costean-stratum/out-arm/costean-stratum" "$WORK/overlay/usr/sbin/costean-stratum"
cp "$HERE/src/costean-https/out-arm/costean-https" "$WORK/overlay/usr/sbin/costean-https"
chmod 755 "$WORK/overlay/usr/sbin/costean-stratum" "$WORK/overlay/usr/sbin/costean-https"

echo "== building uramdisk.image.gz"
tail -c +65 "$SRC/initramfs.bin.SD" | gunzip > "$WORK/stock.cpio"
python3 "$HERE/tools/build_cpio.py" "$WORK/stock.cpio" "$WORK/overlay" "$WORK/costean.cpio" "$EPOCH"
gzip -9 -n -c "$WORK/costean.cpio" > "$WORK/costean.cpio.gz"
python3 "$HERE/tools/mkimage_ramdisk.py" "$EPOCH" "Angstrom-antminer_m-eglibc-ipk-v" "$WORK/costean.cpio.gz" "$WORK/uramdisk.image.gz"

mkdir -p "$WORK/verify"
python3 "$HERE/tools/verify.py" "$SRC/initramfs.bin.SD" "$WORK/uramdisk.image.gz" "$WORK/costean.cpio.manifest.json" "$WORK/verify/entry-diff.txt"

echo "== building SD BOOT.BIN"
python3 "$HERE/tools/make_bootbin.py" "$SRC/BOOT-NAND.bin" "$SDBOOT" "$WORK/BOOT.BIN"

mkdir -p "$OUT/card"
cp "$WORK/BOOT.BIN" "$OUT/card/BOOT.BIN"
cp "$SRC/devicetree.dtb" "$OUT/card/devicetree.dtb"
cp "$SRC/uImage" "$OUT/card/uImage"
cp "$WORK/uramdisk.image.gz" "$OUT/card/uramdisk.image.gz"
cp "$HERE/docs/README-COSTEAN-SD-TEST.txt" "$OUT/card/README-COSTEAN-SD-TEST.txt"
cp "$WORK/verify/entry-diff.txt" "$OUT/entry-diff.txt"
python3 - "$OUT" "$VERSION" <<'PY'
import sys, zipfile, os, datetime
out, version = sys.argv[1], sys.argv[2]
zpath = os.path.join(out, "Costean-OS-D1-%s-SD-TEST.zip" % version)
if os.path.exists(zpath):
    os.remove(zpath)
stamp = (2026, 12, 7, 15, 0, 0)  # same fixed time as the original package
with zipfile.ZipFile(zpath, "w", compression=zipfile.ZIP_DEFLATED) as z:
    for name in ["BOOT.BIN", "devicetree.dtb", "uImage", "uramdisk.image.gz", "README-COSTEAN-SD-TEST.txt"]:
        info = zipfile.ZipInfo(name, date_time=stamp)
        info.compress_type = zipfile.ZIP_DEFLATED
        info.external_attr = 0o644 << 16
        z.writestr(info, open(os.path.join(out, "card", name), "rb").read())
PY
( cd "$OUT" && sha256sum card/* "Costean-OS-D1-$VERSION-SD-TEST.zip" > SHA256SUMS )
echo "== done: $OUT/card"
cat "$OUT/SHA256SUMS"
