#!/bin/sh
# Author: Costean OS
# Saved ENABLED/PCT come from /config/costean-split.conf.
# CYCLE_SECS, MODE, and TIMER_* in an old conf are ignored.
# Live strategy and per-pool accepted/diff-accepted come from the cgminer API.
printf "Status: 200\nContent-Type: application/json\n\n"
ENABLED=0
PCT0=50; PCT1=50; PCT2=0
[ -f /etc/costean/split.conf ] && . /etc/costean/split.conf
[ -f /config/costean-split.conf ] && . /config/costean-split.conf
case $ENABLED in 1) ENABLED=1 ;; *) ENABLED=0 ;; esac
case $PCT0 in ''|*[!0-9]*) PCT0=0 ;; esac
case $PCT1 in ''|*[!0-9]*) PCT1=0 ;; esac
case $PCT2 in ''|*[!0-9]*) PCT2=0 ;; esac

jesc() { printf "%s" "$1" | sed 's/\\/\\\\/g; s/"/\\"/g; s/\r//g; s/\n//g; s/\t//g'; }

# Count configured pools from url or quota lines.
. /usr/lib/costean/pools.sh
npools=$(costean_npools)
case $npools in ''|*[!0-9]*) npools=0 ;; esac

strategy="unknown"
shares="[]"
sum=$(cgminer-api -o 2>/dev/null)
cfg=$(cgminer-api -o config 2>/dev/null)
pools=$(cgminer-api -o pools 2>/dev/null)
echo "$sum" | grep -q 'Connection refused' && sum=""
echo "$cfg" | grep -q 'Connection refused' && cfg=""
echo "$pools" | grep -q 'Connection refused' && pools=""
# Prefer config Strategy, then summary. Never invent Load Balance from the toggle.
for src in "$cfg" "$sum"; do
	[ -n "$src" ] || continue
	s=$(printf '%s' "$src" | awk '
		function trim(s) { gsub(/^[ \t]+|[ \t]+$/, "", s); return s }
		{
			n = split($0, p, /[,|]/)
			for (i = 1; i <= n; i++) {
				if (index(p[i], "=") == 0) continue
				k = p[i]; sub(/=.*/, "", k); k = trim(k)
				v = p[i]; sub(/^[^=]*=/, "", v); v = trim(v)
				if (k == "Strategy" && v != "") { print v; exit }
			}
		}
	')
	if [ -n "$s" ]; then
		strategy=$s
		break
	fi
done
if [ -n "$pools" ]; then
	shares=$(POOLS="$pools" awk '
		function trim(s) { gsub(/^[ \t]+|[ \t]+$/, "", s); return s }
		function isnum(s) { return (s ~ /^[+-]?[0-9]+([.][0-9]*)?([eE][+-]?[0-9]+)?$/) }
		function jint(s,    t, n) { t = trim(s); if (!isnum(t)) return 0; n = int(t + 0); if (n < 0) n = 0; return n }
		function jnum(s, def,    t) { t = trim(s); if (isnum(t)) return t; return def }
		function parse(line, dest,    n, i, p, k, v) {
			n = split(line, p, /[,|]/)
			for (i = 1; i <= n; i++) {
				if (index(p[i], "=") == 0) continue
				k = p[i]; sub(/=.*/, "", k)
				v = p[i]; sub(/^[^=]*=/, "", v)
				k = trim(k); v = trim(v)
				if (k == "") continue
				if (!(k in dest)) dest[k] = v
			}
		}
		BEGIN {
			pn = split(ENVIRON["POOLS"], pb, /POOL=/)
			out = ""
			for (i = 2; i <= pn; i++) {
				delete P
				parse("POOL=" pb[i], P)
				url = P["URL"]
				if (url == "") continue
				acc = jint(P["Accepted"])
				dacc = jnum(P["Difficulty Accepted"], 0)
				q = ("Quota" in P) ? jint(P["Quota"]) : 0
				sa = "false"
				if ("Stratum Active" in P) {
					sv = tolower(trim(P["Stratum Active"]))
					if (sv == "true" || sv == "1" || sv == "yes") sa = "true"
				}
				gw = ("Getworks" in P) ? jint(P["Getworks"]) : 0
				lst = ("Last Share Time" in P) ? P["Last Share Time"] : ""
				gsub(/\\/, "\\\\", lst); gsub(/"/, "\\"", lst); gsub(/[\001-\037]/, "", lst)
				if (out != "") out = out ","
				out = out sprintf("{\"accepted\":%d,\"diff_accepted\":%s,\"quota\":%d,\"stratum_active\":%s,\"getworks\":%d,\"last_share_time\":\"%s\"}", acc, dacc, q, sa, gw, lst)
			}
			if (out == "") print "[]"
			else print "[" out "]"
		}
	')
fi
[ -n "$shares" ] || shares='[]'
mismatch=0
if [ "$ENABLED" = 1 ]; then
	case $strategy in
		*[Ll]oad*[Bb]alance*|Balance|balance) mismatch=0 ;;
		unknown|"") mismatch=0 ;;
		*) mismatch=1 ;;
	esac
fi
strategy=$(jesc "$strategy")

printf '{"split":{"enabled":%s,"pct0":%s,"pct1":%s,"pct2":%s,"strategy":"%s","mismatch":%s,"npools":%s,"shares":%s}}\n' \
  "${ENABLED:-0}" "${PCT0:-0}" "${PCT1:-0}" "${PCT2:-0}" \
  "$strategy" "$mismatch" "$npools" "$shares"
