#!/bin/sh
# Build costean-https. TARGET=arm (static musl, Cortex-A9) or TARGET=host.
# Reproducible: fixed flags, no timestamps, sorted inputs, -ffile-prefix-map.
# Uses the same Mbed TLS 3.6.5 tree and mbedtls_config_costean.h as costean-stratum.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
TC=${TC:-$HERE/../../toolchain}   # override with TC=/path/to/toolchain
MBED=$TC/mbedtls-3.6.5
CFGDIR=$HERE/../costean-stratum
TARGET=${TARGET:-arm}
OUT=${OUT:-$HERE/out-$TARGET}
mkdir -p "$OUT/obj"
if [ "$TARGET" = arm ]; then
	CC="$TC/zigvenv/bin/python -m ziglang cc -target arm-linux-musleabi -mcpu=cortex_a9"
	EXTRA="-static"
else
	CC="gcc"
	EXTRA=""
fi
COMMON="-Os -g0 -ffunction-sections -fdata-sections -fno-ident -ffile-prefix-map=$HERE=. -ffile-prefix-map=$CFGDIR=cfg -ffile-prefix-map=$TC=tc -DMBEDTLS_CONFIG_FILE=\"mbedtls_config_costean.h\" -I$CFGDIR -I$MBED/include"
objs=""
for f in $(ls "$MBED"/library/*.c | LC_ALL=C sort); do
	o="$OUT/obj/mbed_$(basename "$f" .c).o"
	$CC $COMMON -I"$MBED/library" -c "$f" -o "$o"
	objs="$objs $o"
done
$CC $COMMON -Wall -Wextra -c "$HERE/costean-https.c" -o "$OUT/obj/costean-https.o"
objs="$objs $OUT/obj/costean-https.o"
$CC $EXTRA -Os -Wl,--gc-sections -Wl,--build-id=none -s -o "$OUT/costean-https" $objs
ls -l "$OUT/costean-https"
