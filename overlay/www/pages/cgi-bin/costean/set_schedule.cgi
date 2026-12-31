#!/bin/sh
# Costean OS: save standby schedule and safe-shutdown settings to /config.
printf "Status: 200\nContent-Type: text/plain\nCache-Control: no-store\n\n"
len=${CONTENT_LENGTH:-0}
case $len in ''|*[!0-9]*) len=0 ;; esac
[ "$len" -gt 4096 ] && len=4096
body=$(dd bs=1 count="$len" 2>/dev/null)

urldec() {
	printf '%s' "$1" | sed 's/+/ /g' | awk '
	BEGIN{for(i=0;i<256;i++) hx[sprintf("%02X",i)]=sprintf("%c",i); for(i=0;i<256;i++) hx[sprintf("%02x",i)]=sprintf("%c",i)}
	{s=$0;out=""; while(match(s,/%[0-9A-Fa-f][0-9A-Fa-f]/)){out=out substr(s,1,RSTART-1) hx[substr(s,RSTART+1,2)]; s=substr(s,RSTART+RLENGTH)} print out s}
	'
}
is_int() { case $1 in ''|*[!0-9]*) return 1 ;; esac; return 0; }
clean_time() {
	case "$1" in
		[0-2][0-9]:[0-5][0-9])
			_h=${1%%:*}
			[ "$_h" -le 23 ] && printf '%s' "$1" || printf '00:00'
			;;
		*) printf '00:00' ;;
	esac
}
clean_days() {
	printf '%s' "$1" | tr -cd '0-6,' | sed 's/,,*/,/g; s/^,//; s/,$//'
}
clean_tz() {
	printf '%s' "$1" | tr -cd 'A-Za-z0-9_+:,./-'
}

# Defaults
ENABLED=0
TZ_NAME="America/Toronto"
TZ_POSIX="EST5EDT,M3.2.0,M11.1.0"
W1_EN=0; W1_DAYS=""; W1_START="07:00"; W1_END="19:00"
W2_EN=0; W2_DAYS=""; W2_START="00:00"; W2_END="00:00"
W3_EN=0; W3_DAYS=""; W3_START="00:00"; W3_END="00:00"
W4_EN=0; W4_DAYS=""; W4_START="00:00"; W4_END="00:00"

RAIL_OFF_METHOD=loadfpga
COOL_TARGET_C=40
COOL_FALLBACK_SECS=180
COOL_FAN_PWM=100
[ -f /etc/costean/power_ctrl.conf ] && . /etc/costean/power_ctrl.conf 2>/dev/null
[ -f /config/costean-power-ctrl.conf ] && . /config/costean-power-ctrl.conf 2>/dev/null

oldIFS=$IFS
IFS='&'
set -- $body
IFS=$oldIFS
for pair in "$@"; do
	key=${pair%%=*}; val=${pair#*=}
	val=$(urldec "$val")
	case "$key" in
		ENABLED) [ "$val" = "1" ] && ENABLED=1 || ENABLED=0 ;;
		TZ_NAME) _v=$(clean_tz "$val"); [ -n "$_v" ] && TZ_NAME="$_v" ;;
		TZ_POSIX) _v=$(clean_tz "$val"); [ -n "$_v" ] && TZ_POSIX="$_v" ;;
		W1_EN) [ "$val" = "1" ] && W1_EN=1 || W1_EN=0 ;;
		W1_DAYS) W1_DAYS=$(clean_days "$val") ;;
		W1_START) W1_START=$(clean_time "$val") ;;
		W1_END) W1_END=$(clean_time "$val") ;;
		W2_EN) [ "$val" = "1" ] && W2_EN=1 || W2_EN=0 ;;
		W2_DAYS) W2_DAYS=$(clean_days "$val") ;;
		W2_START) W2_START=$(clean_time "$val") ;;
		W2_END) W2_END=$(clean_time "$val") ;;
		W3_EN) [ "$val" = "1" ] && W3_EN=1 || W3_EN=0 ;;
		W3_DAYS) W3_DAYS=$(clean_days "$val") ;;
		W3_START) W3_START=$(clean_time "$val") ;;
		W3_END) W3_END=$(clean_time "$val") ;;
		W4_EN) [ "$val" = "1" ] && W4_EN=1 || W4_EN=0 ;;
		W4_DAYS) W4_DAYS=$(clean_days "$val") ;;
		W4_START) W4_START=$(clean_time "$val") ;;
		W4_END) W4_END=$(clean_time "$val") ;;
		RAIL_OFF_METHOD)
			case "$val" in loadfpga|cgminer_only) RAIL_OFF_METHOD="$val" ;; esac ;;
		COOL_TARGET_C)
			if is_int "$val"; then
				[ "$val" -lt 25 ] && val=25
				[ "$val" -gt 65 ] && val=65
				COOL_TARGET_C="$val"
			fi ;;
		COOL_FALLBACK_SECS)
			if is_int "$val"; then
				[ "$val" -lt 30 ] && val=30
				[ "$val" -gt 600 ] && val=600
				COOL_FALLBACK_SECS="$val"
			fi ;;
		COOL_FAN_PWM)
			if is_int "$val"; then
				[ "$val" -lt 50 ] && val=50
				[ "$val" -gt 100 ] && val=100
				COOL_FAN_PWM="$val"
			fi ;;
	esac
done

mkdir -p /config
write_failed=0
{ cat > /config/costean-sched.conf.tmp <<CONF
ENABLED=$ENABLED
TZ_NAME="$TZ_NAME"
TZ_POSIX="$TZ_POSIX"
W1="${W1_EN}|${W1_DAYS}|${W1_START}|${W1_END}"
W2="${W2_EN}|${W2_DAYS}|${W2_START}|${W2_END}"
W3="${W3_EN}|${W3_DAYS}|${W3_START}|${W3_END}"
W4="${W4_EN}|${W4_DAYS}|${W4_START}|${W4_END}"
CONF
} || write_failed=1
mv /config/costean-sched.conf.tmp /config/costean-sched.conf || write_failed=1

{ cat > /config/costean-power-ctrl.conf.tmp <<CONF
RAIL_OFF_METHOD=$RAIL_OFF_METHOD
COOL_TARGET_C=$COOL_TARGET_C
COOL_FALLBACK_SECS=$COOL_FALLBACK_SECS
COOL_FAN_PWM=$COOL_FAN_PWM
CONF
} || write_failed=1
mv /config/costean-power-ctrl.conf.tmp /config/costean-power-ctrl.conf || write_failed=1

if [ "$write_failed" != 0 ]; then
	echo "Could not write settings to the miner's storage."
	exit 0
fi

# Mirror to SD card if mounted
if grep -q ' /sdcard ' /proc/mounts 2>/dev/null; then
	mkdir -p /sdcard/costean 2>/dev/null || true
	cp /config/costean-sched.conf /sdcard/costean/costean-sched.conf 2>/dev/null || true
	cp /config/costean-power-ctrl.conf /sdcard/costean/costean-power-ctrl.conf 2>/dev/null || true
fi
sync

# Clear any old manual override when schedule is edited, then re-evaluate immediately
rm -f /tmp/costean-sched.override
/usr/sbin/costean-power log "[sched] Schedule saved (enabled=$ENABLED tz=$TZ_NAME rail_off=$RAIL_OFF_METHOD cool_target=${COOL_TARGET_C}C)" >/dev/null 2>&1 || true
/usr/sbin/costean-sched tick >/dev/null 2>&1 &

_next=$(/usr/sbin/costean-sched next-change 2>/dev/null || echo "")
echo "ok enabled=$ENABLED next=$_next"
