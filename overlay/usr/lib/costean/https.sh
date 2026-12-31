# Costean OS: HTTPS helper.
# Discord and other modern sites need TLS 1.2 with X25519; the stock curl
# 7.29 / GnuTLS 2.12 stack fails the handshake (even with -k). HTTPS URLs
# go through /usr/sbin/costean-https (static Mbed TLS 3.6). Plain HTTP
# still uses stock curl, so local webhook stubs keep working.
# Always pass a CA bundle (the rootfs ships none). Never log the URL path.
CACERT=/etc/costean/cacert.pem
costean_curl() {
	if [ ! -s "$CACERT" ]; then
		echo "costean_curl: missing CA bundle $CACERT" >&2
		return 1
	fi
	_url=""
	for _a in "$@"; do
		case $_a in
			https://*|http://*) _url=$_a ;;
		esac
	done
	case $_url in
		https://*)
			if [ -x /usr/sbin/costean-https ]; then
				/usr/sbin/costean-https --cacert "$CACERT" "$@"
				return $?
			fi
			echo "costean_curl: HTTPS helper missing" >&2
			LC_ALL=C curl --cacert "$CACERT" "$@"
			return $?
			;;
		*)
			LC_ALL=C curl --cacert "$CACERT" "$@"
			return $?
			;;
	esac
}
