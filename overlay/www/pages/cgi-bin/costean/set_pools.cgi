#!/bin/sh
# Costean OS: update pool url/user/pass in /config/cgminer.conf in place.
# Every other key in the file is left exactly as it was, including
# load-balance and quota numbers. Quota lines keep their N; prefix and
# only the URL after the semicolon is replaced.
printf "Status: 200\nContent-Type: text/plain\n\n"

CONF=/config/cgminer.conf

urldecode() {
	printf '%b' "$(printf '%s' "$1" | sed 's/+/ /g; s/%/\\x/g')"
}
# JSON-escape and drop control characters
jesc() {
	printf '%s' "$1" | tr -d '\n\r\t' | sed 's/\\/\\\\/g; s/"/\\"/g'
}

# NOTE: the stock busybox (1.20.2) head has no -c; read exactly CONTENT_LENGTH bytes with dd.
len=${CONTENT_LENGTH:-0}
case $len in ''|*[!0-9]*) len=0 ;; esac
[ "$len" -gt 4096 ] && len=4096
body=$(dd bs=1 count="$len" 2>/dev/null)
url1=""; user1=""; pass1=""; url2=""; user2=""; pass2=""; url3=""; user3=""; pass3=""
proto1=""; proto2=""; proto3=""; insecure1=0; insecure2=0; insecure3=0; sv2key1=""; sv2key2=""; sv2key3=""
oldIFS=$IFS
IFS='&'
set -- $body
IFS=$oldIFS
for pair in "$@"; do
	key=${pair%%=*}
	val=$(urldecode "${pair#*=}")
	case $key in
		url1) url1=$val ;; user1) user1=$val ;; pass1) pass1=$val ;;
		url2) url2=$val ;; user2) user2=$val ;; pass2) pass2=$val ;;
		url3) url3=$val ;; user3) user3=$val ;; pass3) pass3=$val ;;
		proto1) proto1=$val ;; proto2) proto2=$val ;; proto3) proto3=$val ;;
		insecure1) insecure1=$val ;; insecure2) insecure2=$val ;; insecure3) insecure3=$val ;;
		sv2key1) sv2key1=$val ;; sv2key2) sv2key2=$val ;; sv2key3) sv2key3=$val ;;
	esac
done

# Never touch the config if the request body did not arrive or is not our form.
case $body in
	*url1=*) ;;
	*) echo "error: empty or invalid request; settings unchanged"; exit 0 ;;
esac

# costean.15: per-pool protocol. V1 (default, also when the field is
# missing) writes the URL exactly as before. V1+TLS and V2 write a local
# proxy URL stratum+tcp://127.0.0.1:340N and keep the real URL in
# /config/costean-proxy.conf. A stratum+ssl:// or stratum+tls:// URL means V1+TLS.
PROXY=/config/costean-proxy.conf
pxtmp=""
for n in 1 2 3; do
	eval "u=\$url$n; p=\$proto$n; k=\$sv2key$n; ins=\$insecure$n; w=\$user$n"
	case "$p" in v1|tls|sv2) ;; *) p=v1 ;; esac
	case "$u" in stratum+ssl://*|stratum+tls://*) [ "$p" = v1 ] && p=tls ;; esac
	[ -n "$u" ] || p=v1
	[ "$p" = v1 ] && continue
	case "$u" in
		*[!A-Za-z0-9+.:/_-]*) echo "error: pool $n URL has characters not allowed for TLS/V2; settings unchanged"; exit 0 ;;
	esac
	case "$u" in
		127.0.0.1:*|localhost:*|*://127.0.0.1:*|*://localhost:*) echo "error: pool $n: TLS/V2 needs the pool's real address; settings unchanged"; exit 0 ;;
	esac
	if [ "$p" = sv2 ]; then
		case "$k" in
			''|*[!1-9A-HJ-NP-Za-km-z]*) echo "error: pool $n: V2 needs the pool's authority key (base58); settings unchanged"; exit 0 ;;
		esac
	else
		k=""
	fi
	case "$w" in *[!A-Za-z0-9._@+=-]*) [ "$p" = sv2 ] && { echo "error: pool $n: V2 worker name has unsupported characters; settings unchanged"; exit 0; } ; w="" ;; esac
	[ "$ins" = 1 ] || ins=0
	pxtmp="${pxtmp}P${n}_PROTO=$p
P${n}_UPSTREAM=$u
P${n}_INSECURE=$ins
P${n}_SV2KEY=$k
P${n}_USER=$w
"
	eval "url$n=stratum+tcp://127.0.0.1:340$n"
done

if [ ! -s "$CONF" ]; then
	if [ -f /config/cgminer.conf.factory ]; then
		cp /config/cgminer.conf.factory "$CONF"
	else
		cp /etc/cgminer.conf.factory "$CONF"
	fi
fi

CU1=$(jesc "$url1"); CW1=$(jesc "$user1"); CP1=$(jesc "$pass1")
CU2=$(jesc "$url2"); CW2=$(jesc "$user2"); CP2=$(jesc "$pass2")
CU3=$(jesc "$url3"); CW3=$(jesc "$user3"); CP3=$(jesc "$pass3")
export CU1 CW1 CP1 CU2 CW2 CP2 CU3 CW3 CP3

awk '
function trailcomma(line) {
	return (line ~ /,[ \t\r]*$/) ? "," : ""
}
function lead(line,    p) {
	p = line
	sub(/["].*$/, "", p)
	return p
}
function quotan(line,    i, v, n) {
	i = index(line, ":")
	v = substr(line, i + 1)
	sub(/^[^"]*"/, "", v)
	sub(/".*$/, "", v)
	n = v
	sub(/;.*$/, "", n)
	if (n ~ /^[0-9]+$/) return n
	return "1"
}
/"url"[ \t]*:/  {
	nu++
	if (nu <= 3) { print lead($0) "\"url\" : \"" ENVIRON["CU" nu] "\"" trailcomma($0); next }
}
/"quota"[ \t]*:/ {
	nu++
	if (nu <= 3) {
		v = ENVIRON["CU" nu]
		if (v == "") {
			print lead($0) "\"url\" : \"\"" trailcomma($0)
		} else {
			print lead($0) "\"quota\" : \"" quotan($0) ";" v "\"" trailcomma($0)
		}
		next
	}
}
/"user"[ \t]*:/ { nw++; if (nw <= 3) { print lead($0) "\"user\" : \"" ENVIRON["CW" nw] "\"" trailcomma($0); next } }
/"pass"[ \t]*:/ { np++; if (np <= 3) { print lead($0) "\"pass\" : \"" ENVIRON["CP" np] "\"" trailcomma($0); next } }
{ print }
' "$CONF" > "$CONF.costean.tmp" && [ -s "$CONF.costean.tmp" ] && mv "$CONF.costean.tmp" "$CONF"
rm -f "$CONF.costean.tmp"
sync

# Write or remove the proxy config, then (re)start the proxy monitor
# before cgminer restarts. All pools V1: no file, no proxy process.
if [ -n "$pxtmp" ]; then
	printf '# Costean OS stratum proxy (written by the Pools page)\n%s' "$pxtmp" > "$PROXY.tmp" && mv "$PROXY.tmp" "$PROXY"
	[ -d /sdcard/costean ] && cp "$PROXY" /sdcard/costean/costean-proxy.conf 2>/dev/null
else
	rm -f "$PROXY" "$PROXY.tmp" /sdcard/costean/costean-proxy.conf 2>/dev/null
fi
sync
if [ -x /etc/init.d/costean-stratum ]; then
	/etc/init.d/costean-stratum restart >/dev/null 2>&1
fi

# Re-apply load-balance/quotas if split is enabled, so url-only lines
# become quota lines again and strategy is preserved.
if [ -x /usr/sbin/costean-split ]; then
	/usr/sbin/costean-split apply-conf >/dev/null 2>&1 || true
fi

# Keep the stock backup copy (the stock setup script restores from it if the config is ever empty)
mkdir -p /config/user_confs 2>/dev/null
cp "$CONF" /config/user_confs/cgminer_ltc.conf 2>/dev/null

# Mirror to the SD card (fallback if /config is not persistent; restored at boot by costean-config)
if grep -q ' /sdcard ' /proc/mounts; then
	mkdir -p /sdcard/costean 2>/dev/null && cp "$CONF" /sdcard/costean/cgminer.conf 2>/dev/null
fi
sync

# Apply: restart cgminer only if it is running (no reboot). If it is not running,
# the stock monitor (monitorcg) starts it with the new settings within ~15 s.
restarted=0
if ps | grep '[c]gminer' | grep -vq 'cgminer\.sh'; then
	/etc/init.d/cgminer.sh restart >/dev/null 2>&1 &
	restarted=1
fi
# Refresh latency now so the Pools page is not stuck on dashes until INTERVAL_SECS.
if [ -x /usr/sbin/costean-ping ]; then
	/usr/sbin/costean-ping once >/dev/null 2>&1 &
fi

if [ "$restarted" = 1 ]; then
	echo "ok restarted"
else
	echo ok
fi
