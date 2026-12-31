#!/bin/sh
# Costean OS: firmware version info for the System page.
printf "Status: 200\nContent-Type: application/json\n\n"
v1=$(sed -n 1p /etc/costean/version 2>/dev/null | sed 's/"/\\"/g')
v2=$(sed -n 1p /usr/bin/compile_time 2>/dev/null | sed 's/"/\\"/g')
printf '{"version_line1":"%s","version_line2":"base %s"}\n' "$v1" "$v2"
