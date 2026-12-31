#!/bin/sh
# Costean OS status JSON — Author: Costean OS
# Parses cgminer-api text into always-valid JSON. Keys are matched exactly
# (Accepted vs Difficulty Accepted; URL vs Stratum URL). Numeric fields are
# never left empty. Chain rates and MHS values are already MH/s (no *1000).
printf "Status: 200\nContent-Type: application/json\n\n"

ver=$(sed -n 1p /etc/costean/version 2>/dev/null)
ctime=$(sed -n 1p /usr/bin/compile_time 2>/dev/null)
[ -z "$ver" ] && ver="Costean OS"
# JSON-escape
jesc() { printf '%s' "$1" | sed 's/\\/\\\\/g; s/"/\\"/g'; }
ver=$(jesc "$ver")
ctime=$(jesc "$ctime")

sum=$(cgminer-api -o 2>/dev/null)
stats=$(cgminer-api -o stats 2>/dev/null)
pools=$(cgminer-api -o pools 2>/dev/null)
cfg=$(cgminer-api -o config 2>/dev/null)

# If the API is down, emit a valid empty document (dashboard stays usable).
echo "$sum" | grep -q 'Connection refused' && sum=""
echo "$stats" | grep -q 'Connection refused' && stats=""
echo "$pools" | grep -q 'Connection refused' && pools=""
echo "$cfg" | grep -q 'Connection refused' && cfg=""

# One awk pass builds summary, chains, pools and fans JSON fragments.
# BusyBox awk (1.20). First exact key wins, so "Accepted" is not
# overwritten by "Difficulty Accepted", and "URL" is not overwritten
# by "Stratum URL".
api_json=$(SUM="$sum" STATS="$stats" POOLS="$pools" CONFIG="$cfg" awk '
function trim(s) { gsub(/^[ \t]+|[ \t]+$/, "", s); return s }
function isnum(s) { return (s ~ /^[+-]?[0-9]+([.][0-9]*)?([eE][+-]?[0-9]+)?$/) }
function jesc(s) { gsub(/\\/, "\\\\", s); gsub(/"/, "\\\"", s); gsub(/[\001-\037]/, "", s); return s }
function jnum(s, def,    t) { t = trim(s); if (isnum(t)) return t; return def }
function jint(s,    t, n) {
	t = trim(s)
	if (!isnum(t)) return 0
	n = int(t + 0)
	if (n < 0) n = 0
	return n
}
# Fill dest[] from a cgminer-api line. First exact key wins.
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
	parse(ENVIRON["SUM"], S)
	parse(ENVIRON["STATS"], T)
	parse(ENVIRON["CONFIG"], C)
	# hashrate: MHS is already MH/s. GHS (if present and MHS is not) is converted.
	mhs5s = 0; mhsav = 0
	if ("MHS 5s" in S) mhs5s = jnum(S["MHS 5s"], 0)
	else if ("GHS 5s" in S) mhs5s = jnum(S["GHS 5s"], 0) * 1000
	if ("MHS av" in S) mhsav = jnum(S["MHS av"], 0)
	else if ("GHS av" in S) mhsav = jnum(S["GHS av"], 0) * 1000
	accepted = jint(S["Accepted"])
	rejected = jint(S["Rejected"])
	hw       = jint(S["Hardware Errors"])
	elapsed  = jnum(S["Elapsed"], 0)
	diffa    = jnum(S["Difficulty Accepted"], 0)
	found_blocks = jint(S["Found Blocks"])
	network_blocks = jint(S["Network Blocks"])
	# Best Share is session best share difficulty (standard cgminer).
	# A small value (e.g. 35) is normal on a low-diff pool.
	best_share = "null"
	if (("Best Share" in S) && isnum(trim(S["Best Share"])) && (S["Best Share"] + 0) > 0)
		best_share = trim(S["Best Share"])
	# Strategy is Failover, Load Balance, Balance, Round Robin, or Rotate.
	# Prefer the config command when it reports one; never invent a value.
	strategy = "unknown"
	if (("Strategy" in C) && C["Strategy"] != "")
		strategy = C["Strategy"]
	else if (("Strategy" in S) && S["Strategy"] != "")
		strategy = S["Strategy"]

	# chains: only those with a numeric rate (empty chain_rateN= is skipped).
	# Rates are already MH/s; do not multiply. tempN is PCB temp in this firmware.
	# chain_hw is found shares on this fork, not hardware errors.
	chains = ""; chain_found_sum = 0
	for (id = 1; id <= 16; id++) {
		rk = "chain_rate" id
		if (!(rk in T)) continue
		rate = T[rk]
		if (!isnum(trim(rate))) continue
		chw = ("chain_hw" id in T) ? jint(T["chain_hw" id]) : 0
		chain_found_sum += chw
		temp = "null"
		if (("temp" id in T) && isnum(trim(T["temp" id]))) temp = T["temp" id]
		else if (("temp_chip" id in T) && isnum(trim(T["temp_chip" id]))) temp = T["temp_chip" id]
		else if (("temp_pcb" id in T) && isnum(trim(T["temp_pcb" id]))) temp = T["temp_pcb" id]
		if (chains != "") chains = chains ","
		chains = chains sprintf("{\"id\":%d,\"rate\":%s,\"found\":%d,\"hw\":%d,\"temp\":%s}", id, trim(rate), chw, chw, temp)
	}
	if (chains == "") chains = "[]"
	else chains = "[" chains "]"

	# fans: structured; only non-zero RPM slots
	fnum = jint(T["fan_num"])
	flist = ""; shown = 0
	for (id = 1; id <= 16; id++) {
		fk = "fan" id
		if (!(fk in T)) continue
		rpm = jint(T[fk])
		if (rpm <= 0) continue
		if (flist != "") flist = flist ","
		flist = flist sprintf("{\"id\":%d,\"rpm\":%d}", id, rpm)
		shown++
	}
	fans = sprintf("{\"num\":%d,\"list\":[%s]}", fnum, flist)

	# pools: split on POOL= (first field of each block). Exact URL, not Stratum URL.
	pn = split(ENVIRON["POOLS"], pb, /POOL=/)
	pj = ""; pacc_sum = 0; prej_sum = 0; npools = 0
	for (i = 2; i <= pn; i++) {
		delete P
		parse("POOL=" pb[i], P)
		url = P["URL"]
		# If the URL has no port but a stratum port was reported, append it.
		if (url != "" && url !~ /:[0-9]+$/ && ("Stratum Port" in P) && isnum(P["Stratum Port"]))
			url = url ":" P["Stratum Port"]
		if (url == "") continue
		user = ("User" in P) ? P["User"] : ""
		st   = ("Status" in P) ? P["Status"] : ""
		pacc = jint(P["Accepted"])
		prej = jint(P["Rejected"])
		pdiff = jnum(P["Difficulty Accepted"], 0)
		pquota = ("Quota" in P) ? jint(P["Quota"]) : 0
		sa = "false"
		if ("Stratum Active" in P) {
			sv = tolower(trim(P["Stratum Active"]))
			if (sv == "true" || sv == "1" || sv == "yes") sa = "true"
		}
		pgw = ("Getworks" in P) ? jint(P["Getworks"]) : 0
		pworks = ("Works" in P) ? jint(P["Works"]) : 0
		plst = ("Last Share Time" in P) ? jesc(P["Last Share Time"]) : ""
		plsd = jnum(P["Last Share Difficulty"], 0)
		pacc_sum += pacc; prej_sum += prej; npools++
		if (pj != "") pj = pj ","
		pj = pj sprintf("{\"url\":\"%s\",\"user\":\"%s\",\"status\":\"%s\",\"accepted\":%d,\"rejected\":%d,\"diff_accepted\":%s,\"quota\":%d,\"stratum_active\":%s,\"getworks\":%d,\"works\":%d,\"last_share_time\":\"%s\",\"last_share_diff\":%s}",
			jesc(url), jesc(user), jesc(st), pacc, prej, pdiff, pquota, sa, pgw, pworks, plst, plsd)
	}
	if (pj == "") pj = "[]"
	else pj = "[" pj "]"

	# This firmware summary Accepted/Rejected stay 0.0000; real share counts
	# are on the pool records. Use the per-pool sums when any pool was parsed.
	if (npools > 0) {
		accepted = pacc_sum
		rejected = prej_sum
	}

	# On this VolcMiner fork, "Hardware Errors" and chain_hw track found
	# shares (stock UI still labels the column HW). Expose them as "found".
	# There is no separate genuine hardware-error count in the stock UI.
	found = hw
	if (found == 0 && chain_found_sum > 0) found = chain_found_sum

	printf "{\"mhs_5s\":%s,\"mhs_av\":%s,\"accepted\":%d,\"rejected\":%d,\"found\":%d,\"hw\":%d,\"elapsed\":%s,\"diff_accepted\":%s,\"found_blocks\":%d,\"best_share\":%s,\"network_blocks\":%d,\"strategy\":\"%s\"}|%s|%s|%s\n",
		mhs5s, mhsav, accepted, rejected, found, found, elapsed, diffa, found_blocks, best_share, network_blocks, jesc(strategy), chains, pj, fans
}
')

# Split the awk record: summary_fields | chains | pools | fans
sumf=$(printf '%s' "$api_json" | cut -d'|' -f1)
chains=$(printf '%s' "$api_json" | cut -d'|' -f2)
pj=$(printf '%s' "$api_json" | cut -d'|' -f3)
fans=$(printf '%s' "$api_json" | cut -d'|' -f4-)
[ -z "$sumf" ] && sumf='{"mhs_5s":0,"mhs_av":0,"accepted":0,"rejected":0,"found":0,"hw":0,"elapsed":0,"diff_accepted":0,"found_blocks":0,"best_share":null,"network_blocks":0,"strategy":"unknown"}'
[ -z "$chains" ] && chains='[]'
[ -z "$pj" ] && pj='[]'
# costean.15: show the real pool URL and protocol for TLS/V2 proxied pools
if [ -f /config/costean-proxy.conf ]; then
	. /usr/lib/costean/pools.sh
	_pxs=$(costean_proxy_sed)
	[ -n "$_pxs" ] && pj=$(printf '%s' "$pj" | sed "$_pxs")
fi
[ -z "$fans" ] && fans='{"num":0,"list":[]}'

# --- Costean split + latency state ---
# Saved ENABLED/PCT from conf (CYCLE_SECS/MODE/TIMER_* in old files are ignored).
# Live strategy and per-pool quota come from the cgminer API when available.
en=0
p0=50; p1=50; p2=0
ENABLED=0
PCT0=50; PCT1=50; PCT2=0
[ -f /etc/costean/split.conf ] && . /etc/costean/split.conf 2>/dev/null
[ -f /config/costean-split.conf ] && . /config/costean-split.conf 2>/dev/null
en=${ENABLED:-0}
p0=${PCT0:-0}; p1=${PCT1:-0}; p2=${PCT2:-0}
case $en  in ''|*[!0-9]*) en=0 ;; esac
[ "$en" = "1" ] || en=0
case $p0  in ''|*[!0-9]*) p0=0 ;; esac
case $p1  in ''|*[!0-9]*) p1=0 ;; esac
case $p2  in ''|*[!0-9]*) p2=0 ;; esac
# Live strategy only — do not invent Load Balance from the saved toggle.
strat=$(printf '%s' "$sumf" | sed -n 's/.*"strategy":"\([^"]*\)".*/\1/p')
[ -n "$strat" ] || strat=unknown
mismatch=0
if [ "$en" = 1 ]; then
	case $strat in
		*[Ll]oad*[Bb]alance*|Balance|balance) mismatch=0 ;;
		unknown|"") mismatch=0 ;;
		*) mismatch=1 ;;
	esac
fi
strat=$(jesc "$strat")
split_json=$(printf '"enabled":%s,"pct0":%s,"pct1":%s,"pct2":%s,"strategy":"%s","mismatch":%s' \
	"$en" "$p0" "$p1" "$p2" "$strat" "$mismatch")

lat_json=''
if [ -f /tmp/costean-ping.state ]; then
	lat_json=$(awk -F= '
		function isnum(s) { return (s ~ /^[+-]?[0-9]+([.][0-9]*)?([eE][+-]?[0-9]+)?$/) }
		/^pool[0-9]_ms=/ { k=$1; v=$2; printf "%s\"%s\":%s", (n++?",":""), k, (isnum(v)?v:"null") }
		/^pool[0-9]_checked=/ { k=$1; v=$2; printf ",\"%s\":%s", k, (isnum(v)?v:"null") }
		/^pool[0-9]_status=/ { k=$1; v=$2; gsub(/["\\]/, "", v); printf ",\"%s\":\"%s\"", k, v }
	' /tmp/costean-ping.state)
fi

hist0=""; hist1=""; hist2=""
if [ -f /tmp/costean-ping.hist ]; then
	hist0=$(awk '$2==0 {print $3}' /tmp/costean-ping.hist | tail -n 60 | awk 'BEGIN{printf "["} {if($1 ~ /^[+-]?[0-9]+([.][0-9]*)?$/){printf sep $1; sep=","}} END{printf "]"}')
	hist1=$(awk '$2==1 {print $3}' /tmp/costean-ping.hist | tail -n 60 | awk 'BEGIN{printf "["} {if($1 ~ /^[+-]?[0-9]+([.][0-9]*)?$/){printf sep $1; sep=","}} END{printf "]"}')
	hist2=$(awk '$2==2 {print $3}' /tmp/costean-ping.hist | tail -n 60 | awk 'BEGIN{printf "["} {if($1 ~ /^[+-]?[0-9]+([.][0-9]*)?$/){printf sep $1; sep=","}} END{printf "]"}')
fi
[ -z "$hist0" ] && hist0='[]'
[ -z "$hist1" ] && hist1='[]'
[ -z "$hist2" ] && hist2='[]'

# Lifetime block counter (persisted by costean-blocks). Session fields also live in summary.
LIFETIME=0
LAST_EVENT_TS=0
LAST_EVENT_WHEN=
LAST_EVENT_POOL=
LAST_EVENT_USER=
LAST_EVENT_DELTA=0
LAST_EVENT_NETWORK=0
if [ -f /config/costean-blocks.state ]; then
	. /config/costean-blocks.state 2>/dev/null
fi
case $LIFETIME in ''|*[!0-9]*) LIFETIME=0 ;; esac
case $LAST_EVENT_TS in ''|*[!0-9]*) LAST_EVENT_TS=0 ;; esac
case $LAST_EVENT_DELTA in ''|*[!0-9]*) LAST_EVENT_DELTA=0 ;; esac
case $LAST_EVENT_NETWORK in ''|*[!0-9]*) LAST_EVENT_NETWORK=0 ;; esac
sess=$(printf '%s' "$sumf" | sed -n 's/.*"found_blocks":\([0-9][0-9]*\).*/\1/p')
[ -n "$sess" ] || sess=0
best=$(printf '%s' "$sumf" | sed -n 's/.*"best_share":\([^,}]*\).*/\1/p')
[ -n "$best" ] || best=null
netb=$(printf '%s' "$sumf" | sed -n 's/.*"network_blocks":\([0-9][0-9]*\).*/\1/p')
[ -n "$netb" ] || netb=0
if [ "$LAST_EVENT_TS" != 0 ]; then
	last_json=$(printf '{"ts":%s,"when":"%s","pool":"%s","user":"%s","delta":%s,"network_blocks":%s}' 		"$LAST_EVENT_TS" "$(jesc "$LAST_EVENT_WHEN")" "$(jesc "$LAST_EVENT_POOL")" "$(jesc "$LAST_EVENT_USER")" 		"$LAST_EVENT_DELTA" "$LAST_EVENT_NETWORK")
else
	last_json=null
fi
blocks_json=$(printf '{"session":%s,"lifetime":%s,"best_share":%s,"network_blocks":%s,"last":%s}' 	"$sess" "$LIFETIME" "$best" "$netb" "$last_json")

printf '{"version":"%s","compile_time":"%s","summary":%s,"chains":%s,"pools":%s,"fans":%s,"blocks":%s,"split":{%s},"latency":{%s},"latency_hist":{"pool0":%s,"pool1":%s,"pool2":%s}}\n' \
	"$ver" "$ctime" "$sumf" "$chains" "$pj" "$fans" "$blocks_json" "$split_json" "$lat_json" "$hist0" "$hist1" "$hist2"
