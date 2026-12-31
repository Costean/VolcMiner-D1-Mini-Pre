#!/bin/sh
# Costean OS: save Discord alert settings. An empty or masked webhook field
# leaves the stored URL unchanged.
printf "Status: 200\nContent-Type: text/plain\n\n"
len=${CONTENT_LENGTH:-0}
case $len in ''|*[!0-9]*) len=0 ;; esac
[ "$len" -gt 4096 ] && len=4096
body=$(dd bs=1 count="$len" 2>/dev/null)

# Defaults from current config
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
	sed '/^WEBHOOK=/d' /config/costean-alerts.conf > /tmp/costean-alerts.set 2>/dev/null
	[ -f /tmp/costean-alerts.set ] && . /tmp/costean-alerts.set 2>/dev/null
	WEBHOOK=$(sed -n 's/^WEBHOOK=//p' /config/costean-alerts.conf | tr -d '\r' | sed -n '1p')
	rm -f /tmp/costean-alerts.set
fi
OLDHOOK=$WEBHOOK
NEWHOOK=""

urldec() {
	# Minimal x-www-form-urlencoded decode (%XX and +).
	printf '%s' "$1" | sed 's/+/ /g' | awk '
	BEGIN{for(i=0;i<256;i++) hx[sprintf("%02X",i)]=sprintf("%c",i); for(i=0;i<256;i++) hx[sprintf("%02x",i)]=sprintf("%c",i)}
	{
		s=$0; out=""
		while(match(s,/%[0-9A-Fa-f][0-9A-Fa-f]/)){
			out=out substr(s,1,RSTART-1) hx[substr(s,RSTART+1,2)]
			s=substr(s,RSTART+RLENGTH)
		}
		print out s
	}'
}

numok() { case $1 in ''|*[!0-9.]*) return 1 ;; esac; return 0; }
intok() { case $1 in ''|*[!0-9]*) return 1 ;; esac; return 0; }

oldIFS=$IFS
IFS='&'
set -- $body
IFS=$oldIFS
for pair in "$@"; do
	key=${pair%%=*}; val=${pair#*=}
	val=$(urldec "$val")
	case $key in
		ENABLED) [ "$val" = "1" ] && ENABLED=1 || ENABLED=0 ;;
		NAME)
			NAME=$(printf '%s' "$val" | tr -d '\r\n\t' | sed 's/"//g')
			[ ${#NAME} -le 60 ] || NAME=$(printf '%s' "$NAME" | dd bs=1 count=60 2>/dev/null)
			;;
		WEBHOOK) NEWHOOK=$(printf '%s' "$val" | tr -d '\r\n\t ') ;;
		ALERT_HASHRATE) [ "$val" = "1" ] && ALERT_HASHRATE=1 || ALERT_HASHRATE=0 ;;
		HASHRATE_GH) numok "$val" && HASHRATE_GH=$val ;;
		HASHRATE_MINUTES) intok "$val" && HASHRATE_MINUTES=$val ;;
		ALERT_POOL) [ "$val" = "1" ] && ALERT_POOL=1 || ALERT_POOL=0 ;;
		ALERT_TEMP) [ "$val" = "1" ] && ALERT_TEMP=1 || ALERT_TEMP=0 ;;
		TEMP_C) numok "$val" && TEMP_C=$val ;;
		ALERT_FAN) [ "$val" = "1" ] && ALERT_FAN=1 || ALERT_FAN=0 ;;
		ALERT_REBOOT) [ "$val" = "1" ] && ALERT_REBOOT=1 || ALERT_REBOOT=0 ;;
		ALERT_BLOCK) [ "$val" = "1" ] && ALERT_BLOCK=1 || ALERT_BLOCK=0 ;;
		ALERT_SPLIT) [ "$val" = "1" ] && ALERT_SPLIT=1 || ALERT_SPLIT=0 ;;
		COOLDOWN_SECS) intok "$val" && COOLDOWN_SECS=$val ;;
	esac
done
[ "$ENABLED" = "1" ] || ENABLED=0
[ -n "$NAME" ] || NAME="VolcMiner D1 Mini Pre"
# Keep the stored webhook when the field is empty or is the masked placeholder.
case $NEWHOOK in
	""|"***"|*"/***"|*"webhooks/***") WEBHOOK=$OLDHOOK ;;
	https://*|http://*) WEBHOOK=$NEWHOOK ;;
	*) echo "error: webhook must be an http or https URL"; exit 0 ;;
esac
[ "$HASHRATE_MINUTES" -ge 1 ] 2>/dev/null || HASHRATE_MINUTES=10
[ "$COOLDOWN_SECS" -ge 60 ] 2>/dev/null || COOLDOWN_SECS=1800

mkdir -p /config
# Write webhook last so a partial file is less likely to leak mid-write? All in one cat.
cat > /config/costean-alerts.conf << CONF
ENABLED=$ENABLED
NAME="$NAME"
ALERT_HASHRATE=$ALERT_HASHRATE
HASHRATE_GH=$HASHRATE_GH
HASHRATE_MINUTES=$HASHRATE_MINUTES
ALERT_POOL=$ALERT_POOL
ALERT_TEMP=$ALERT_TEMP
TEMP_C=$TEMP_C
ALERT_FAN=$ALERT_FAN
ALERT_REBOOT=$ALERT_REBOOT
ALERT_BLOCK=$ALERT_BLOCK
ALERT_SPLIT=$ALERT_SPLIT
COOLDOWN_SECS=$COOLDOWN_SECS
WEBHOOK=$WEBHOOK
CONF
chmod 600 /config/costean-alerts.conf 2>/dev/null || true
sync
# Restart or start the daemon so a newly enabled webhook is picked up.
if [ -x /etc/init.d/costean-alerts ]; then
	/etc/init.d/costean-alerts restart >/dev/null 2>&1 || true
fi
if [ -n "$WEBHOOK" ]; then
	echo "ok saved webhook=hidden enabled=$ENABLED"
else
	echo "ok saved webhook=none enabled=$ENABLED"
fi
