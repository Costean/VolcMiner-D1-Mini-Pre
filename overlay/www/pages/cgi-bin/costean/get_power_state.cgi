#!/bin/sh
# Costean OS: return current power state (mining/standby/cooling/safe_unplug), cooldown progress, next change, and event log.
printf "Status: 200\nContent-Type: application/json\nCache-Control: no-store\n\n"
/usr/sbin/costean-power status
