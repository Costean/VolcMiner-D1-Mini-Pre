#!/bin/sh
# Costean OS: save power and profit settings.
printf "Status: 200\nContent-Type: text/plain\n\n"
len=${CONTENT_LENGTH:-0}
case $len in ''|*[!0-9]*) len=0 ;; esac
[ "$len" -gt 2048 ] && len=2048
body=$(dd bs=1 count="$len" 2>/dev/null)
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

urldec() {
	printf '%s' "$1" | sed 's/+/ /g' | awk '
	BEGIN{for(i=0;i<256;i++) hx[sprintf("%02X",i)]=sprintf("%c",i); for(i=0;i<256;i++) hx[sprintf("%02x",i)]=sprintf("%c",i)}
	{s=$0;out=""; while(match(s,/%[0-9A-Fa-f][0-9A-Fa-f]/)){out=out substr(s,1,RSTART-1) hx[substr(s,RSTART+1,2)]; s=substr(s,RSTART+RLENGTH)} print out s}
	'
}
numok() { case $1 in ''|*[!0-9.]*) return 1 ;; esac; return 0; }

oldIFS=$IFS
IFS='&'
set -- $body
IFS=$oldIFS
for pair in "$@"; do
	key=${pair%%=*}; val=${pair#*=}
	val=$(urldec "$val")
	case $key in
		REF_WATTS) numok "$val" && REF_WATTS=$val ;;
		REF_GHS) numok "$val" && REF_GHS=$val ;;
		WATTS_OVERRIDE) if [ -z "$val" ]; then WATTS_OVERRIDE=""; elif numok "$val"; then WATTS_OVERRIDE=$val; fi ;;
		KWH_RATE) numok "$val" && KWH_RATE=$val ;;
		CURRENCY)
			CURRENCY=$(printf '%s' "$val" | tr -d '\r\n\t ' | tr 'a-z' 'A-Z')
			[ ${#CURRENCY} -le 8 ] || CURRENCY=CAD
			[ -n "$CURRENCY" ] || CURRENCY=CAD
			;;
		PROFIT_ENABLED) [ "$val" = "1" ] && PROFIT_ENABLED=1 || PROFIT_ENABLED=0 ;;
		REV_PER_GH_DAY) if [ -z "$val" ]; then REV_PER_GH_DAY=""; elif numok "$val"; then REV_PER_GH_DAY=$val; fi ;;
		LTC_REWARD) numok "$val" && LTC_REWARD=$val ;;
	esac
done
[ "$PROFIT_ENABLED" = "1" ] || PROFIT_ENABLED=0
mkdir -p /config
cat > /config/costean-power.conf << CONF
REF_WATTS=$REF_WATTS
REF_GHS=$REF_GHS
WATTS_OVERRIDE=$WATTS_OVERRIDE
KWH_RATE=$KWH_RATE
CURRENCY=$CURRENCY
PROFIT_ENABLED=$PROFIT_ENABLED
REV_PER_GH_DAY=$REV_PER_GH_DAY
LTC_REWARD=$LTC_REWARD
CONF
sync
# Kick a price fetch in the background when profit is opted in.
if [ "$PROFIT_ENABLED" = "1" ] && [ -x /usr/sbin/costean-sample ]; then
	/usr/sbin/costean-sample fetch-profit >/dev/null 2>&1 &
fi
echo "ok saved profit=$PROFIT_ENABLED currency=$CURRENCY"
