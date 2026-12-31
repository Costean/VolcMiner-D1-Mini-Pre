#!/bin/sh
# Author: Costean OS
printf "Status: 200\nContent-Type: text/plain\n\n"
echo rebooting
sync
(sleep 1; reboot) >/dev/null 2>&1 &
