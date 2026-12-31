#!/bin/sh
# Author: Costean OS
# Dumps /config/cgminer.conf. When split is on, a pool may use
# "quota" : "N;URL" instead of "url"; the Pools page reads either form.
# costean.15: a V1+TLS / V2 pool is stored as stratum+tcp://127.0.0.1:340N
# (local proxy); the real pool URL from /config/costean-proxy.conf is shown.
# Protocol, insecure flag and V2 key come from get_proxy.cgi.
printf "Status: 200\nContent-Type: application/json\n\n"
if [ -f /config/cgminer.conf ]; then
  if [ -f /config/costean-proxy.conf ]; then
    . /usr/lib/costean/pools.sh
    s=""
    for n in 1 2 3; do
      p=$(costean_proxy_get "P${n}_PROTO"); r=$(costean_proxy_get "P${n}_UPSTREAM")
      case "$p" in tls|sv2) ;; *) continue ;; esac
      case "$r" in ''|*[!A-Za-z0-9+.:/_-]*) continue ;; esac
      s="${s}s|stratum+tcp://127\\.0\\.0\\.1:340$n\"|$r\"|g;"
    done
    if [ -n "$s" ]; then sed "$s" /config/cgminer.conf; else cat /config/cgminer.conf; fi
  else
    cat /config/cgminer.conf
  fi
else
  echo '{"pools":[{"url":"","user":"","pass":""},{"url":"","user":"","pass":""},{"url":"","user":"","pass":""}]}'
fi
