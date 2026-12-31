#!/bin/sh
# Costean OS: power / electricity / optional profit settings plus cached prices.
printf "Status: 200\nContent-Type: application/json\n\n"
jesc() { printf '%s' "$1" | sed 's/\\/\\\\/g; s/"/\\"/g; s/\r//g; s/\n//g'; }
REF_WATTS=500
REF_GHS=2.2
WATTS_OVERRIDE=""
KWH_RATE=0.15
CURRENCY=CAD
PROFIT_ENABLED=0
REV_PER_GH_DAY=""
LTC_REWARD=6.25
[ -f /etc/costean/power.conf ] && . /etc/costean/power.conf 2>/dev/null
[ -f /config/costean-power.conf ] && . /config/costean-power.conf 2>/dev/null
[ "$PROFIT_ENABLED" = "1" ] || PROFIT_ENABLED=0
CURRENCY=$(jesc "$CURRENCY")
# numeric or null
nornull() { case $1 in ''|*[!0-9.]*) echo null ;; *) echo "$1" ;; esac; }
wo=$(nornull "$WATTS_OVERRIDE")
rev=$(nornull "$REV_PER_GH_DAY")
cache="{}"
if [ -s /tmp/costean-profit.cache ]; then
	cache=$(cat /tmp/costean-profit.cache)
fi
# cache must be a JSON object; if broken, drop it
case $cache in
	"{"*) ;;
	*) cache="{}" ;;
esac
printf '{"ref_watts":%s,"ref_ghs":%s,"watts_override":%s,"kwh_rate":%s,"currency":"%s","profit_enabled":%s,"rev_per_gh_day":%s,"ltc_reward":%s,"profit":%s}\n' \
	"$(nornull "$REF_WATTS")" "$(nornull "$REF_GHS")" "$wo" \
	"$(nornull "$KWH_RATE")" "$CURRENCY" "$PROFIT_ENABLED" "$rev" \
	"$(nornull "$LTC_REWARD")" "$cache"
