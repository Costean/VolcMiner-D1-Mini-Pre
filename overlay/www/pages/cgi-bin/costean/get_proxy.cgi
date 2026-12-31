#!/bin/sh
# Author: Costean OS
# Per-pool protocol settings and live proxy status for the Pools page
# (costean.15). No passwords: the proxy config holds none.
printf "Status: 200\nContent-Type: application/json\n\n"
. /usr/lib/costean/pools.sh
D=/tmp/costean-stratum
jesc() { printf '%s' "$1" | tr -d '\n\r\t' | sed 's/\\/\\\\/g; s/"/\\"/g'; }
kv() { sed -n "s/^$1=//p" "$2" 2>/dev/null | tail -n 1; }
out=""
for n in 1 2 3; do
  p=$(costean_pool_proto $((n - 1)))
  if [ "$p" = v1 ]; then
    item="{\"proto\":\"v1\"}"
  else
    ins=$(costean_proxy_get "P${n}_INSECURE"); [ "$ins" = 1 ] || ins=0
    k=$(costean_proxy_get "P${n}_SV2KEY")
    st=$(kv state $D/p$n.status); det=$(kv detail $D/p$n.status); ts=$(kv state_ts $D/p$n.status)
    case $ts in ''|*[!0-9]*) ts=0 ;; esac
    rs=$(cat $D/p$n.restarts 2>/dev/null); case $rs in ''|*[!0-9]*) rs=0 ;; esac
    run=false
    pid=$(cat $D/p$n.pid 2>/dev/null)
    case $pid in ''|*[!0-9]*) ;; *) kill -0 "$pid" 2>/dev/null && run=true ;; esac
    item="{\"proto\":\"$p\",\"upstream\":\"$(jesc "$(costean_proxy_get "P${n}_UPSTREAM")")\",\"insecure\":$ins,\"sv2key\":\"$(jesc "$k")\",\"running\":$run,\"state\":\"$(jesc "$st")\",\"detail\":\"$(jesc "$det")\",\"state_ts\":$ts,\"restarts\":$rs}"
  fi
  [ -n "$out" ] && out="$out,"
  out="$out$item"
done
echo "{\"pools\":[$out]}"
