#!/bin/sh
# Costean OS: read-only diagnostics (passwords in cgminer.conf are masked).
printf "Status: 200\nContent-Type: text/plain\n\n"
/usr/sbin/costean-diag snap
