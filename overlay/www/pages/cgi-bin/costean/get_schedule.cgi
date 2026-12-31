#!/bin/sh
# Costean OS: return standby schedule and safe-shutdown settings as JSON.
printf "Status: 200\nContent-Type: application/json\nCache-Control: no-store\n\n"

ENABLED=0
TZ_NAME="America/Toronto"
TZ_POSIX="EST5EDT,M3.2.0,M11.1.0"
W1="0|1,2,3,4,5|07:00|19:00"
W2="0|0,6|00:00|00:00"
W3="0||00:00|00:00"
W4="0||00:00|00:00"
[ -f /etc/costean/sched.conf ] && . /etc/costean/sched.conf 2>/dev/null
[ -f /config/costean-sched.conf ] && . /config/costean-sched.conf 2>/dev/null

RAIL_OFF_METHOD=loadfpga
COOL_TARGET_C=40
COOL_FALLBACK_SECS=180
COOL_FAN_PWM=100
[ -f /etc/costean/power_ctrl.conf ] && . /etc/costean/power_ctrl.conf 2>/dev/null
[ -f /config/costean-power-ctrl.conf ] && . /config/costean-power-ctrl.conf 2>/dev/null

jesc() {
	printf '%s' "$1" | tr -d '\n\r\t' | sed 's/\\/\\\\/g; s/"/\\"/g'
}

export TZ="$TZ_POSIX"
LOCAL_TIME=$(date '+%a %Y-%m-%d %H:%M:%S %Z')
NEXT_CHANGE=$(/usr/sbin/costean-sched next-change 2>/dev/null || echo "Schedule disabled")

fmt_win() {
	printf '%s' "$1" | awk -F'|' '
	{
		en = ($1 == "1") ? 1 : 0
		days = $2
		st = ($3 != "") ? $3 : "00:00"
		ed = ($4 != "") ? $4 : "00:00"
		gsub(/[^0-6,]/, "", days)
		gsub(/[^0-9:]/, "", st)
		gsub(/[^0-9:]/, "", ed)
		printf "{\"enabled\":%d,\"days\":\"%s\",\"start\":\"%s\",\"end\":\"%s\"}", en, days, st, ed
	}'
}

printf '{"enabled":%d,"tz_name":"%s","tz_posix":"%s","local_time":"%s","next_change":"%s","rail_off_method":"%s","cool_target_c":%s,"cool_fallback_secs":%s,"cool_fan_pwm":%s,"windows":[%s,%s,%s,%s]}\n' \
	"${ENABLED:-0}" "$(jesc "$TZ_NAME")" "$(jesc "$TZ_POSIX")" "$(jesc "$LOCAL_TIME")" "$(jesc "$NEXT_CHANGE")" \
	"$(jesc "$RAIL_OFF_METHOD")" "${COOL_TARGET_C:-40}" "${COOL_FALLBACK_SECS:-180}" "${COOL_FAN_PWM:-100}" \
	"$(fmt_win "$W1")" "$(fmt_win "$W2")" "$(fmt_win "$W3")" "$(fmt_win "$W4")"
