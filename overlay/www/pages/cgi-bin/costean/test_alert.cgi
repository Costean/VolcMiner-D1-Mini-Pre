#!/bin/sh
# Costean OS: send one test Discord (or HTTP) alert using the saved webhook.
printf "Status: 200\nContent-Type: text/plain\n\n"
if [ ! -x /usr/sbin/costean-alerts ]; then
	echo "error: alerts helper missing"
	exit 0
fi
/usr/sbin/costean-alerts test 2>/tmp/costean-alert-test.err
# Do not include the webhook in any fallback text.
