#!/bin/sh
# Costean OS: trigger standby, resume, or safe shutdown, or save power-control settings.
printf "Status: 200\nContent-Type: application/json\nCache-Control: no-store\n\n"
len=${CONTENT_LENGTH:-0}
case $len in ''|*[!0-9]*) len=0 ;; esac
[ "$len" -gt 2048 ] && len=2048
body=$(dd bs=1 count="$len" 2>/dev/null)

urldec() {
	printf '%s' "$1" | sed 's/+/ /g' | awk '
	BEGIN{for(i=0;i<256;i++) hx[sprintf("%02X",i)]=sprintf("%c",i); for(i=0;i<256;i++) hx[sprintf("%02x",i)]=sprintf("%c",i)}
	{s=$0;out=""; while(match(s,/%[0-9A-Fa-f][0-9A-Fa-f]/)){out=out substr(s,1,RSTART-1) hx[substr(s,RSTART+1,2)]; s=substr(s,RSTART+RLENGTH)} print out s}
	'
}

ACTION=""
oldIFS=$IFS
IFS='&'
set -- $body
IFS=$oldIFS
for pair in "$@"; do
	key=${pair%%=*}; val=${pair#*=}
	val=$(urldec "$val")
	case "$key" in
		action|ACTION) ACTION="$val" ;;
	esac
done

case "$ACTION" in
	standby)
		/usr/sbin/costean-power standby manual >/dev/null 2>&1
		;;
	resume)
		/usr/sbin/costean-power resume manual >/dev/null 2>&1
		;;
	shutdown)
		/usr/sbin/costean-power shutdown >/dev/null 2>&1
		;;
	*)
		printf '{"ok":false,"error":"unknown action"}\n'
		exit 0
		;;
esac

/usr/sbin/costean-power status
