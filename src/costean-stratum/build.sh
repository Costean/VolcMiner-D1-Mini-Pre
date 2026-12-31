#!/bin/sh
# Build costean-stratum. TARGET=arm (static musl, Cortex-A9) or TARGET=host.
# Reproducible: fixed flags, no timestamps, sorted inputs, -ffile-prefix-map.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
TC=${TC:-$HERE/../../toolchain}   # override with TC=/path/to/toolchain
MBED=$TC/mbedtls-3.6.5
SECP=$TC/secp256k1-0.7.0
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
COMMON="-Os -g0 -ffunction-sections -fdata-sections -fno-ident -ffile-prefix-map=$HERE=. -ffile-prefix-map=$TC=tc -DMBEDTLS_CONFIG_FILE=\"mbedtls_config_costean.h\" -I$HERE -I$MBED/include -I$SECP/include"
SECPDEF="-DENABLE_MODULE_ELLSWIFT=1 -DENABLE_MODULE_SCHNORRSIG=1 -DENABLE_MODULE_EXTRAKEYS=1 -DECMULT_WINDOW_SIZE=4 -DCOMB_BLOCKS=2 -DCOMB_TEETH=5"
objs=""
for f in $(ls "$MBED"/library/*.c | LC_ALL=C sort); do
	o="$OUT/obj/mbed_$(basename "$f" .c).o"
	$CC $COMMON -I"$MBED/library" -c "$f" -o "$o"
	objs="$objs $o"
done
for f in secp256k1.c precomputed_ecmult.c precomputed_ecmult_gen.c; do
	o="$OUT/obj/secp_$(basename "$f" .c).o"
	$CC $COMMON $SECPDEF -I"$SECP/src" -w -c "$SECP/src/$f" -o "$o"
	objs="$objs $o"
done
for f in cs_main.c cs_util.c cs_json.c cs_tls.c cs_sv2.c; do
	o="$OUT/obj/$(basename "$f" .c).o"
	$CC $COMMON $SECPDEF -Wall -Wextra -c "$HERE/$f" -o "$o"
	objs="$objs $o"
done
$CC $EXTRA -Os -Wl,--gc-sections -Wl,--build-id=none -s -o "$OUT/costean-stratum" $objs -lm
ls -l "$OUT/costean-stratum"
