#!/bin/sh
# Author: Costean OS
printf "Status: 200\nContent-Type: text/plain\n\n"
echo "=== compile_time ==="
cat /usr/bin/compile_time 2>/dev/null
echo
echo "=== network.conf ==="
cat /config/network.conf 2>/dev/null || echo "(none)"
echo
echo "=== ifconfig eth0 ==="
ifconfig eth0 2>/dev/null || true
echo
echo "=== route ==="
route -n 2>/dev/null || true
