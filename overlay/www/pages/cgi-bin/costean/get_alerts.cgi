#!/bin/sh
# Costean OS: alert settings. The webhook is never returned in full.
printf "Status: 200\nContent-Type: application/json\n\n"
jesc() { printf '%s' "$1" | sed 's/\\/\\\\/g; s/"/\\"/g; s/\r//g; s/\n//g; s/\t//g'; }
ENABLED=0
NAME="VolcMiner D1 Mini Pre"
WEBHOOK=""
ALERT_HASHRATE=1
HASHRATE_GH=1.5
HASHRATE_MINUTES=10
ALERT_POOL=1
ALERT_TEMP=1
TEMP_C=80
ALERT_FAN=1
ALERT_REBOOT=1
ALERT_BLOCK=1
ALERT_SPLIT=1
COOLDOWN_SECS=1800
[ -f /etc/costean/alerts.conf ] && . /etc/costean/alerts.conf 2>/dev/null
if [ -f /config/costean-alerts.conf ]; then
	sed '/^WEBHOOK=/d' /config/costean-alerts.conf > /tmp/costean-alerts.get 2>/dev/null
	[ -f /tmp/costean-alerts.get ] && . /tmp/costean-alerts.get 2>/dev/null
	WEBHOOK=$(sed -n 's/^WEBHOOK=//p' /config/costean-alerts.conf | tr -d '\r' | sed -n '1p')
	rm -f /tmp/costean-alerts.get
fi
[ "$ENABLED" = "1" ] || ENABLED=0
webhook_set=0
webhook_mask=""
if [ -n "$WEBHOOK" ]; then
	webhook_set=1
	case $WEBHOOK in
		https://discord.com/*|https://discordapp.com/*)
			webhook_mask="https://discord.com/api/webhooks/***" ;;
		https://*|http://*)
			webhook_mask=$(printf '%s' "$WEBHOOK" | sed 's#^\(https\{0,1\}://[^/]*\).*#\1/***#')
			;;
		*) webhook_mask="***" ;;
	esac
fi
# Running?
running=0
if [ -f /var/run/costean-alerts.pid ]; then
	pid=$(cat /var/run/costean-alerts.pid 2>/dev/null)
	kill -0 "$pid" 2>/dev/null && running=1
fi
NAME=$(jesc "$NAME")
webhook_mask=$(jesc "$webhook_mask")
printf '{"enabled":%s,"name":"%s","webhook_set":%s,"webhook_mask":"%s","alert_hashrate":%s,"hashrate_gh":%s,"hashrate_minutes":%s,"alert_pool":%s,"alert_temp":%s,"temp_c":%s,"alert_fan":%s,"alert_reboot":%s,"alert_block":%s,"alert_split":%s,"cooldown_secs":%s,"running":%s}\n' \
	"${ENABLED:-0}" "$NAME" "$webhook_set" "$webhook_mask" \
	"${ALERT_HASHRATE:-0}" "${HASHRATE_GH:-1.5}" "${HASHRATE_MINUTES:-10}" \
	"${ALERT_POOL:-0}" "${ALERT_TEMP:-0}" "${TEMP_C:-80}" \
	"${ALERT_FAN:-0}" "${ALERT_REBOOT:-0}" "${ALERT_BLOCK:-0}" "${ALERT_SPLIT:-0}" \
	"${COOLDOWN_SECS:-1800}" "$running"
