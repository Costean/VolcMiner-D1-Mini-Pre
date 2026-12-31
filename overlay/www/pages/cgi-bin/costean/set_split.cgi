#!/bin/sh
# Costean OS: save pool split (load-balance quotas). Last-wins on each key so
# a duplicate PCT field cannot be summed (a 50/50/0 post must not become 200).
printf "Status: 200\nContent-Type: text/plain\n\n"
# stock busybox head has no -c: read exactly CONTENT_LENGTH bytes with dd
len=${CONTENT_LENGTH:-0}
case $len in ''|*[!0-9]*) len=0 ;; esac
[ "$len" -gt 2048 ] && len=2048
body=$(dd bs=1 count="$len" 2>/dev/null)
ENABLED=0
PCT0=50; PCT1=50; PCT2=0

num() { case $1 in ''|*[!0-9]*) return 1 ;; esac; [ ${#1} -le 6 ]; }

oldIFS=$IFS
IFS='&'
set -- $body
IFS=$oldIFS
for pair in "$@"; do
	key=${pair%%=*}; val=${pair#*=}
	# Only these keys are accepted. Ignore sliders (no name), PCT0_r leftovers,
	# CYCLE_SECS, MODE, TIMER_* from older UIs. Last assignment wins.
	case $key in
		ENABLED|PCT0|PCT1|PCT2)
			num "$val" || { echo "error: $key must be a number"; exit 0; }
			eval "$key=\$val" ;;
	esac
done
[ "$ENABLED" = "1" ] || ENABLED=0
case $PCT0 in ''|*[!0-9]*) PCT0=0 ;; esac
case $PCT1 in ''|*[!0-9]*) PCT1=0 ;; esac
case $PCT2 in ''|*[!0-9]*) PCT2=0 ;; esac
if [ "$ENABLED" = "1" ]; then
	sum=$(( PCT0 + PCT1 + PCT2 ))
	if [ "$sum" -ne 100 ]; then
		echo "error: percentages must sum to 100 (got $sum)"
		exit 0
	fi
fi

# Persist only ENABLED/PCT. Old CYCLE_SECS/MODE/TIMER_* in this file are dropped.
mkdir -p /config
cat > /config/costean-split.conf << CONF
ENABLED=$ENABLED
PCT0=$PCT0
PCT1=$PCT1
PCT2=$PCT2
CONF
sync

# Stop any leftover time-slice daemon from an older image, then write quotas.
/etc/init.d/costean-split stop >/dev/null 2>&1
applied=$(/usr/sbin/costean-split apply-conf 2>/dev/null) || applied=error

# Restart cgminer so load-balance (or failover) is picked up. There is no
# API command in this fork to change strategy to load-balance at runtime.
restarted=0
_pstate=""
[ -f /tmp/costean-power.state ] && _pstate=$(sed -n 's/^STATE="\([^"]*\)"/\1/p' /tmp/costean-power.state 2>/dev/null)
case "$_pstate" in
	standby|cooling|safe_unplug) ;;
	*)
		if ps | grep '[c]gminer' | grep -vq 'cgminer\.sh'; then
			/etc/init.d/cgminer.sh restart >/dev/null 2>&1 &
			restarted=1
		fi
		;;
esac

# Refresh latency now so the dashboard is not stuck on dashes until INTERVAL_SECS.
if [ -x /usr/sbin/costean-ping ]; then
	/usr/sbin/costean-ping once >/dev/null 2>&1 &
fi

if [ "$ENABLED" = "1" ]; then
	echo "ok enabled=1 strategy=load-balance quotas=$PCT0/$PCT1/$PCT2 applied=$applied restarted=$restarted"
else
	echo "ok enabled=0 strategy=failover applied=$applied restarted=$restarted"
fi
