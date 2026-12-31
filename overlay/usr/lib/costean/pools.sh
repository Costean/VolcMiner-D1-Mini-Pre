#!/bin/sh
# Costean OS: read pool URLs from cgminer.conf.
# A pool line may be "url" : "stratum+tcp://host:port" or
# "quota" : "N;stratum+tcp://host:port". The leading N; is stripped.
# Source this file; do not execute it.
# COSTEAN_CGMINER_CONF may override the config path (for tests).

COSTEAN_CGMINER_CONF=${COSTEAN_CGMINER_CONF:-/config/cgminer.conf}

# awk: print the URL of a url or quota line (quota drops the leading N;).
# Used by the functions below. Keep this body in sync if it is copied.
_costean_pool_val_awk='
function costean_pool_val(line,    key, v) {
	# Value of the url or quota key on this line, not the first colon
	# (a compact JSON object can have several keys on one line).
	if (line ~ /"quota"[ \t]*:/) key = "quota"
	else if (line ~ /"url"[ \t]*:/) key = "url"
	else return ""
	if (match(line, "\"" key "\"[ \t]*:") == 0) return ""
	v = substr(line, RSTART + RLENGTH)
	sub(/^[^"]*"/, "", v)
	sub(/".*$/, "", v)
	if (key == "quota") sub(/^[0-9]+;/, "", v)
	return v
}
function costean_pool_is_line(line) {
	return (line ~ /"url"[ \t]*:/ || line ~ /"quota"[ \t]*:/)
}
'

# Print the URL of 0-based pool index N. Empty if missing or no URL.
# Usage: costean_pool_url N [conf]
costean_pool_url() {
	n=$1
	conf=${2:-$COSTEAN_CGMINER_CONF}
	[ -f "$conf" ] || { echo ""; return 0; }
	case $n in ''|*[!0-9]*) echo ""; return 0 ;; esac
	awk -v want="$n" "$_costean_pool_val_awk"'
		BEGIN { i = -1 }
		costean_pool_is_line($0) {
			i++
			if (i == want) { print costean_pool_val($0); exit }
		}
	' "$conf"
}

# Count pools that have a non-empty URL (url or quota form).
# Usage: costean_npools [conf]
costean_npools() {
	conf=${1:-$COSTEAN_CGMINER_CONF}
	[ -f "$conf" ] || { echo 0; return 0; }
	awk "$_costean_pool_val_awk"'
		BEGIN { n = 0 }
		costean_pool_is_line($0) { if (costean_pool_val($0) != "") n++ }
		END { print n+0 }
	' "$conf"
}

# True if the file has at least one non-empty pool URL (url or quota).
# Usage: costean_has_pool FILE
costean_has_pool() {
	conf=$1
	[ -f "$conf" ] || return 1
	n=$(costean_npools "$conf")
	case $n in ''|*[!0-9]*) return 1 ;; esac
	[ "$n" -gt 0 ]
}

# Print "poolN: URL" for each slot 0..2 that has a URL. Never prints user/pass.
# Usage: costean_list_pool_urls [conf]
costean_list_pool_urls() {
	conf=${1:-$COSTEAN_CGMINER_CONF}
	i=0
	while [ $i -le 2 ]; do
		url=$(costean_pool_url $i "$conf")
		if [ -n "$url" ]; then
			printf 'pool%s: %s\n' "$i" "$url"
		fi
		i=$((i + 1))
	done
}

# Run one latency probe in the background (does not restart the daemon).
costean_kick_ping() {
	if [ -x /usr/sbin/costean-ping ]; then
		/usr/sbin/costean-ping once >/dev/null 2>&1 &
	fi
}

# --- costean.15: per-pool protocol (V1, V1+TLS, V2 experimental) ---
# /config/costean-proxy.conf exists only when at least one pool is not V1.
# Lines are KEY=VALUE (read with sed, never sourced):
#   P<n>_PROTO=tls|sv2  P<n>_UPSTREAM=<real pool URL>  P<n>_INSECURE=0|1
#   P<n>_SV2KEY=<base58 authority key>  P<n>_USER=<worker, for SV2 channel>
# n is 1..3. A proxied pool is written to cgminer.conf as
# stratum+tcp://127.0.0.1:340<n>; everything else reads the real URL here.
COSTEAN_PROXY_CONF=${COSTEAN_PROXY_CONF:-/config/costean-proxy.conf}

# Usage: costean_proxy_get KEY  -> value or empty
costean_proxy_get() {
	[ -f "$COSTEAN_PROXY_CONF" ] || return 0
	sed -n "s/^$1=//p" "$COSTEAN_PROXY_CONF" | tail -n 1
}

# Protocol of 0-based pool N: v1, tls or sv2.
costean_pool_proto() {
	_n=$(( $1 + 1 ))
	_u=$(costean_pool_url "$1")
	_p=$(costean_proxy_get "P${_n}_PROTO")
	case "$_p" in
		tls|sv2) [ "$_u" = "stratum+tcp://127.0.0.1:340$_n" ] && { echo "$_p"; return 0; } ;;
	esac
	echo v1
}

# Real (upstream) URL of 0-based pool N: the proxy's upstream for proxied pools.
costean_pool_real_url() {
	_n=$(( $1 + 1 ))
	_u=$(costean_pool_url "$1" "$2")
	if [ "$_u" = "stratum+tcp://127.0.0.1:340$_n" ]; then
		_r=$(costean_proxy_get "P${_n}_UPSTREAM")
		[ -n "$_r" ] && { echo "$_r"; return 0; }
	fi
	echo "$_u"
}

# sed script mapping local proxy URLs to real URLs (+ protocol) in JSON.
# Values are restricted to [A-Za-z0-9+.:/_-] by set_pools.cgi.
costean_proxy_sed() {
	[ -f "$COSTEAN_PROXY_CONF" ] || return 0
	for _n in 1 2 3; do
		_p=$(costean_proxy_get "P${_n}_PROTO")
		_r=$(costean_proxy_get "P${_n}_UPSTREAM")
		case "$_p" in tls|sv2) ;; *) continue ;; esac
		case "$_r" in ''|*[!A-Za-z0-9+.:/_-]*) continue ;; esac
		printf 's|"url":"stratum+tcp://127.0.0.1:340%s"|"url":"%s","proto":"%s"|g\n' "$_n" "$_r" "$_p"
	done
}
