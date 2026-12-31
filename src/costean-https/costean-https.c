/* costean-https: tiny HTTPS client for Costean OS (alerts, profit APIs).
 * Statically linked Mbed TLS 3.6, same config as costean-stratum: TLS 1.2,
 * SNI, X25519 / P-256, AES-GCM / ChaCha20-Poly1305, certificate checked
 * against a PEM CA bundle. Author: Costean OS.
 *
 * Never prints the URL path (Discord webhook tokens live there). Errors
 * name only the host, the failure class (dns, tcp, tls, http) and the
 * HTTP status when one was received.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

#define DEFAULT_CA "/etc/costean/cacert.pem"
#define DEFAULT_TIMEOUT 20
#define MAX_HDR 8192
#define MAX_BODY (256 * 1024)
#define MAX_REDIRECTS 3

#define EX_OK 0
#define EX_USAGE 1
#define EX_DNS 2
#define EX_TCP 3
#define EX_TLS 4
#define EX_HTTP 5

static const char *g_cafile = DEFAULT_CA;
static int g_timeout = DEFAULT_TIMEOUT;
static int g_insecure = 0;
static const char *g_outfile = NULL;
static const char *g_writeout = NULL;
static const char *g_method = NULL;
static char *g_data = NULL;
static size_t g_datalen = 0;
static char *g_headers[16];
static int g_nheaders = 0;

static void die_usage(void)
{
	fprintf(stderr,
		"usage: costean-https [options] URL\n"
		"       costean-https resolve HOST\n"
		"  --cacert PATH   CA bundle (default %s)\n"
		"  --max-time SEC  overall timeout (default %d)\n"
		"  -k, --insecure  skip certificate check\n"
		"  -o FILE         write response body to FILE\n"
		"  -w FMT          write FMT to stdout (%%{http_code})\n"
		"  -H HEADER       extra request header (repeatable)\n"
		"  --data-binary D POST body, or @FILE\n"
		"  -X METHOD       GET (default) or POST\n"
		"errors never include the URL path\n",
		DEFAULT_CA, DEFAULT_TIMEOUT);
	exit(EX_USAGE);
}

static int clock_unset(void)
{
	return time(NULL) < 1704067200; /* 2024-01-01, before NTP */
}

static int remaining_ms(time_t start)
{
	int used = (int)(time(NULL) - start);
	int left = g_timeout - used;
	if (left < 1)
		return 0;
	return left * 1000;
}

static void set_nonblock(int fd, int on)
{
	int flags = fcntl(fd, F_GETFL, 0);
	if (flags < 0)
		return;
	if (on)
		fcntl(fd, F_SETFL, flags | O_NONBLOCK);
	else
		fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
}

static void tls_strerror(const char *what, int rc, char *out, size_t outlen)
{
	char eb[160];
	mbedtls_strerror(rc, eb, sizeof eb);
	snprintf(out, outlen, "%s: %s (-0x%04x)", what, eb, (unsigned)-rc);
}

static int load_data(const char *arg)
{
	if (arg[0] == '@') {
		const char *path = arg + 1;
		FILE *f = fopen(path, "rb");
		long n;
		if (!f) {
			fprintf(stderr, "cannot read data file\n");
			return -1;
		}
		if (fseek(f, 0, SEEK_END) != 0) {
			fclose(f);
			return -1;
		}
		n = ftell(f);
		if (n < 0 || n > (long)MAX_BODY) {
			fclose(f);
			fprintf(stderr, "data file too large\n");
			return -1;
		}
		rewind(f);
		g_data = malloc((size_t)n + 1);
		if (!g_data) {
			fclose(f);
			return -1;
		}
		if (fread(g_data, 1, (size_t)n, f) != (size_t)n) {
			fclose(f);
			return -1;
		}
		fclose(f);
		g_data[n] = 0;
		g_datalen = (size_t)n;
		return 0;
	}
	g_datalen = strlen(arg);
	g_data = malloc(g_datalen + 1);
	if (!g_data)
		return -1;
	memcpy(g_data, arg, g_datalen + 1);
	return 0;
}

/* Parse https://host[:port]/path — the path is used only in the request. */
static int parse_url(const char *url, char *host, size_t hostlen, int *port,
		     char *path, size_t pathlen)
{
	const char *p;
	if (strncmp(url, "https://", 8) != 0)
		return -1;
	p = url + 8;
	if (*p == '[') {
		const char *end = strchr(p, ']');
		if (!end || (size_t)(end - (p + 1)) >= hostlen)
			return -1;
		memcpy(host, p + 1, (size_t)(end - (p + 1)));
		host[end - (p + 1)] = 0;
		p = end + 1;
	} else {
		size_t n = strcspn(p, ":/");
		if (n == 0 || n >= hostlen)
			return -1;
		memcpy(host, p, n);
		host[n] = 0;
		p += n;
	}
	*port = 443;
	if (*p == ':') {
		char *e = NULL;
		long v;
		p++;
		v = strtol(p, &e, 10);
		if (e == p || v < 1 || v > 65535)
			return -1;
		*port = (int)v;
		p = e;
	}
	if (*p == 0) {
		snprintf(path, pathlen, "/");
		return 0;
	}
	if (*p != '/' || strlen(p) >= pathlen)
		return -1;
	memcpy(path, p, strlen(p) + 1);
	return 0;
}

static void dns_alarm(int sig)
{
	(void)sig;
	fprintf(stderr, "dns failed: timeout\n");
	_exit(EX_DNS);
}

static int do_resolve(const char *host)
{
	struct addrinfo hints, *res = NULL, *ai;
	char ip[INET6_ADDRSTRLEN];
	int n = 0;
	int sec = g_timeout > 0 ? g_timeout : 5;
	if (sec > 15)
		sec = 15;
	signal(SIGALRM, dns_alarm);
	alarm(sec);
	memset(&hints, 0, sizeof hints);
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_family = AF_UNSPEC;
	int rc = getaddrinfo(host, "443", &hints, &res);
	if (rc != 0) {
		fprintf(stderr, "dns failed: %s: %s\n", host, gai_strerror(rc));
		return EX_DNS;
	}
	for (ai = res; ai; ai = ai->ai_next) {
		const void *addr = NULL;
		if (ai->ai_family == AF_INET)
			addr = &((struct sockaddr_in *)ai->ai_addr)->sin_addr;
		else if (ai->ai_family == AF_INET6)
			addr = &((struct sockaddr_in6 *)ai->ai_addr)->sin6_addr;
		else
			continue;
		if (!inet_ntop(ai->ai_family, addr, ip, sizeof ip))
			continue;
		printf("%s -> %s\n", host, ip);
		n++;
	}
	freeaddrinfo(res);
	alarm(0);
	if (n == 0) {
		fprintf(stderr, "dns failed: %s: no addresses\n", host);
		return EX_DNS;
	}
	return EX_OK;
}

static int tcp_connect(const char *host, int port, time_t start, char *err, size_t errlen)
{
	char ps[16];
	struct addrinfo hints, *res = NULL, *ai;
	int fd = -1;
	int rc;

	memset(&hints, 0, sizeof hints);
	hints.ai_socktype = SOCK_STREAM;
	/* Prefer IPv4: the miner LAN is IPv4-only; an IPv6 attempt just delays. */
	hints.ai_family = AF_INET;
	snprintf(ps, sizeof ps, "%d", port);
	rc = getaddrinfo(host, ps, &hints, &res);
	if (rc != 0) {
		/* Fall back to any family if IPv4 lookup is empty. */
		memset(&hints, 0, sizeof hints);
		hints.ai_socktype = SOCK_STREAM;
		hints.ai_family = AF_UNSPEC;
		rc = getaddrinfo(host, ps, &hints, &res);
	}
	if (rc != 0) {
		snprintf(err, errlen, "dns failed: %s: %s", host, gai_strerror(rc));
		return -EX_DNS;
	}
	snprintf(err, errlen, "tcp failed: %s: connect failed", host);
	for (ai = res; ai; ai = ai->ai_next) {
		int soerr = 0;
		socklen_t sl = sizeof soerr;
		int wait;
		fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (fd < 0)
			continue;
		set_nonblock(fd, 1);
		rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
		if (rc < 0 && errno != EINPROGRESS) {
			snprintf(err, errlen, "tcp failed: %s: %s", host, strerror(errno));
			close(fd);
			fd = -1;
			continue;
		}
		wait = remaining_ms(start);
		if (wait <= 0) {
			snprintf(err, errlen, "tcp failed: %s: timeout", host);
			close(fd);
			fd = -1;
			break;
		}
		if (rc < 0) {
			struct pollfd p = { .fd = fd, .events = POLLOUT };
			rc = poll(&p, 1, wait);
			if (rc == 0) {
				snprintf(err, errlen, "tcp failed: %s: timeout", host);
				close(fd);
				fd = -1;
				break;
			}
			if (rc < 0) {
				snprintf(err, errlen, "tcp failed: %s: %s", host, strerror(errno));
				close(fd);
				fd = -1;
				continue;
			}
			getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl);
			if (soerr != 0) {
				snprintf(err, errlen, "tcp failed: %s: %s", host, strerror(soerr));
				close(fd);
				fd = -1;
				continue;
			}
		}
		{
			int one = 1;
			setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
		}
		break;
	}
	freeaddrinfo(res);
	if (fd < 0)
		return -EX_TCP;
	return fd;
}

static int verify_cb(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
	(void)ctx;
	(void)crt;
	(void)depth;
	if (clock_unset())
		*flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
	return 0;
}

static int header_has_content_type(void)
{
	int i;
	for (i = 0; i < g_nheaders; i++) {
		if (strncasecmp(g_headers[i], "Content-Type:", 13) == 0)
			return 1;
	}
	return 0;
}

static int build_request(char *req, size_t reqmax, const char *method,
			 const char *host, int port, const char *path)
{
	size_t n;
	int i;
	if (port == 443)
		n = (size_t)snprintf(req, reqmax,
				     "%s %s HTTP/1.1\r\n"
				     "Host: %s\r\n"
				     "User-Agent: Costean-OS-https/1.0\r\n"
				     "Accept: */*\r\n"
				     "Connection: close\r\n",
				     method, path, host);
	else
		n = (size_t)snprintf(req, reqmax,
				     "%s %s HTTP/1.1\r\n"
				     "Host: %s:%d\r\n"
				     "User-Agent: Costean-OS-https/1.0\r\n"
				     "Accept: */*\r\n"
				     "Connection: close\r\n",
				     method, path, host, port);
	if (n >= reqmax)
		return -1;
	for (i = 0; i < g_nheaders; i++) {
		n += (size_t)snprintf(req + n, reqmax - n, "%s\r\n", g_headers[i]);
		if (n >= reqmax)
			return -1;
	}
	if (g_datalen > 0) {
		if (!header_has_content_type()) {
			n += (size_t)snprintf(req + n, reqmax - n, "Content-Type: application/json\r\n");
			if (n >= reqmax)
				return -1;
		}
		n += (size_t)snprintf(req + n, reqmax - n, "Content-Length: %zu\r\n", g_datalen);
		if (n >= reqmax)
			return -1;
	}
	n += (size_t)snprintf(req + n, reqmax - n, "\r\n");
	if (n >= reqmax)
		return -1;
	return (int)n;
}

static int ssl_write_all(mbedtls_ssl_context *ssl, mbedtls_net_context *net,
			 const unsigned char *buf, size_t len, time_t start, char *err, size_t errlen)
{
	size_t off = 0;
	while (off < len) {
		int w = mbedtls_ssl_write(ssl, buf + off, len - off);
		if (w > 0) {
			off += (size_t)w;
			continue;
		}
		if (w == MBEDTLS_ERR_SSL_WANT_READ || w == MBEDTLS_ERR_SSL_WANT_WRITE) {
			int wait = remaining_ms(start);
			struct pollfd p = { .fd = net->fd,
				.events = (w == MBEDTLS_ERR_SSL_WANT_READ) ? POLLIN : POLLOUT };
			if (wait <= 0) {
				snprintf(err, errlen, "http failed: write timeout");
				return -1;
			}
			if (poll(&p, 1, wait) == 0) {
				snprintf(err, errlen, "http failed: write timeout");
				return -1;
			}
			continue;
		}
		tls_strerror("http write", w, err, errlen);
		return -1;
	}
	return 0;
}

static int ssl_read_some(mbedtls_ssl_context *ssl, mbedtls_net_context *net,
			 unsigned char *buf, size_t len, time_t start, char *err, size_t errlen)
{
	for (;;) {
		int r = mbedtls_ssl_read(ssl, buf, len);
		if (r > 0)
			return r;
		if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_NET_CONN_RESET)
			return 0;
		if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
			int wait = remaining_ms(start);
			struct pollfd p = { .fd = net->fd,
				.events = (r == MBEDTLS_ERR_SSL_WANT_READ) ? POLLIN : POLLOUT };
			if (wait <= 0) {
				snprintf(err, errlen, "http failed: read timeout");
				return -1;
			}
			if (poll(&p, 1, wait) == 0) {
				snprintf(err, errlen, "http failed: read timeout");
				return -1;
			}
			continue;
		}
		tls_strerror("http read", r, err, errlen);
		return -1;
	}
}

static char *find_header(const char *headers, const char *name)
{
	size_t nlen = strlen(name);
	const char *p = headers;
	while (*p) {
		const char *nl = strstr(p, "\r\n");
		size_t llen = nl ? (size_t)(nl - p) : strlen(p);
		if (llen >= nlen + 1 && strncasecmp(p, name, nlen) == 0 && p[nlen] == ':') {
			const char *v = p + nlen + 1;
			while (*v == ' ' || *v == '\t')
				v++;
			return (char *)v;
		}
		if (!nl)
			break;
		p = nl + 2;
	}
	return NULL;
}

static int decode_chunked(const unsigned char *in, size_t inlen, unsigned char *out, size_t *outlen)
{
	size_t i = 0, o = 0;
	while (i < inlen) {
		char *end = NULL;
		unsigned long sz;
		char tmp[32];
		size_t hexlen = 0;
		while (i + hexlen < inlen && in[i + hexlen] != '\r')
			hexlen++;
		if (i + hexlen + 2 > inlen || hexlen >= sizeof tmp)
			return -1;
		memcpy(tmp, in + i, hexlen);
		tmp[hexlen] = 0;
		sz = strtoul(tmp, &end, 16);
		if (end == tmp)
			return -1;
		i += hexlen;
		if (i + 2 > inlen || in[i] != '\r' || in[i + 1] != '\n')
			return -1;
		i += 2;
		if (sz == 0)
			break;
		if (i + sz + 2 > inlen || o + sz > MAX_BODY)
			return -1;
		memcpy(out + o, in + i, sz);
		o += sz;
		i += sz;
		if (in[i] != '\r' || in[i + 1] != '\n')
			return -1;
		i += 2;
	}
	*outlen = o;
	return 0;
}

static void emit_writeout(int status)
{
	const char *w = g_writeout;
	if (!w)
		return;
	while (*w) {
		if (strncmp(w, "%{http_code}", 12) == 0) {
			printf("%d", status);
			w += 12;
		} else {
			putchar(*w++);
		}
	}
}

static int write_body(const unsigned char *body, size_t len)
{
	if (g_outfile) {
		FILE *f = fopen(g_outfile, "wb");
		if (!f) {
			fprintf(stderr, "http failed: cannot write body file\n");
			return -1;
		}
		if (len && fwrite(body, 1, len, f) != len) {
			fclose(f);
			return -1;
		}
		fclose(f);
		return 0;
	}
	if (!g_writeout && len)
		fwrite(body, 1, len, stdout);
	return 0;
}

/* Returns HTTP status (>=100) or -EX_* and fills err. May set *location. */
static int https_exchange(const char *host, int port, const char *path, const char *method,
			  time_t start, char *err, size_t errlen, char *location, size_t loclen)
{
	mbedtls_net_context server;
	mbedtls_ssl_context ssl;
	mbedtls_ssl_config conf;
	mbedtls_x509_crt ca;
	mbedtls_entropy_context ent;
	mbedtls_ctr_drbg_context drbg;
	char *req = NULL;
	unsigned char *buf = NULL;
	size_t buflen = 0, bufcap = 0;
	int fd, rc, ret = -EX_TLS;
	int reqlen;
	int status = 0;
	char *hdr_end;
	const char *hdr;
	unsigned char *body;
	size_t bodylen = 0;
	int wait;

	if (location && loclen)
		location[0] = 0;

	mbedtls_net_init(&server);
	mbedtls_ssl_init(&ssl);
	mbedtls_ssl_config_init(&conf);
	mbedtls_x509_crt_init(&ca);
	mbedtls_entropy_init(&ent);
	mbedtls_ctr_drbg_init(&drbg);

	fd = tcp_connect(host, port, start, err, errlen);
	if (fd < 0) {
		ret = fd; /* already -EX_DNS or -EX_TCP */
		goto out;
	}
	server.fd = fd;

	rc = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent,
				   (const unsigned char *)"costean-https", 13);
	if (rc) {
		tls_strerror("tls rng", rc, err, errlen);
		ret = -EX_TLS;
		goto out;
	}
	if (!g_insecure) {
		rc = mbedtls_x509_crt_parse_file(&ca, g_cafile);
		if (rc < 0) {
			tls_strerror("tls ca bundle", rc, err, errlen);
			ret = -EX_TLS;
			goto out;
		}
	}
	rc = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
					 MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
	if (rc) {
		tls_strerror("tls config", rc, err, errlen);
		ret = -EX_TLS;
		goto out;
	}
	mbedtls_ssl_conf_min_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_2);
	mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
	if (g_insecure) {
		mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_NONE);
	} else {
		mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
		mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
		mbedtls_ssl_conf_verify(&conf, verify_cb, NULL);
	}
	rc = mbedtls_ssl_setup(&ssl, &conf);
	if (rc) {
		tls_strerror("tls setup", rc, err, errlen);
		ret = -EX_TLS;
		goto out;
	}
	rc = mbedtls_ssl_set_hostname(&ssl, host);
	if (rc) {
		tls_strerror("tls hostname", rc, err, errlen);
		ret = -EX_TLS;
		goto out;
	}
	mbedtls_ssl_set_bio(&ssl, &server, mbedtls_net_send, mbedtls_net_recv, NULL);

	mbedtls_net_set_nonblock(&server);
	while ((rc = mbedtls_ssl_handshake(&ssl)) != 0) {
		if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
			uint32_t vf = mbedtls_ssl_get_verify_result(&ssl);
			if (rc == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && vf) {
				char vi[256];
				char *c;
				mbedtls_x509_crt_verify_info(vi, sizeof vi, "", vf);
				for (c = vi; *c; c++)
					if (*c == '\n')
						*c = ';';
				snprintf(err, errlen, "tls failed: %s: certificate rejected:%s", host, vi);
			} else {
				char tmp[200];
				tls_strerror("tls handshake", rc, tmp, sizeof tmp);
				snprintf(err, errlen, "tls failed: %s: %s", host, tmp);
			}
			ret = -EX_TLS;
			goto out;
		}
		wait = remaining_ms(start);
		if (wait <= 0) {
			snprintf(err, errlen, "tls failed: %s: handshake timeout", host);
			ret = -EX_TLS;
			goto out;
		}
		{
			struct pollfd p = { .fd = fd,
				.events = (rc == MBEDTLS_ERR_SSL_WANT_READ) ? POLLIN : POLLOUT };
			if (poll(&p, 1, wait) == 0) {
				snprintf(err, errlen, "tls failed: %s: handshake timeout", host);
				ret = -EX_TLS;
				goto out;
			}
		}
	}

	req = malloc(MAX_HDR + g_datalen + 64);
	if (!req) {
		snprintf(err, errlen, "http failed: out of memory");
		ret = -EX_HTTP;
		goto out;
	}
	reqlen = build_request(req, MAX_HDR, method, host, port, path);
	if (reqlen < 0) {
		snprintf(err, errlen, "http failed: request too large");
		ret = -EX_HTTP;
		goto out;
	}
	if (ssl_write_all(&ssl, &server, (unsigned char *)req, (size_t)reqlen, start, err, errlen) < 0) {
		ret = -EX_HTTP;
		goto out;
	}
	if (g_datalen > 0 &&
	    ssl_write_all(&ssl, &server, (unsigned char *)g_data, g_datalen, start, err, errlen) < 0) {
		ret = -EX_HTTP;
		goto out;
	}

	bufcap = 8192;
	buf = malloc(bufcap);
	if (!buf) {
		snprintf(err, errlen, "http failed: out of memory");
		ret = -EX_HTTP;
		goto out;
	}
	for (;;) {
		int n;
		if (buflen + 2048 > bufcap) {
			size_t ncap = bufcap * 2;
			unsigned char *nb;
			if (ncap > MAX_BODY + MAX_HDR)
				ncap = MAX_BODY + MAX_HDR;
			if (ncap <= bufcap) {
				snprintf(err, errlen, "http failed: response too large");
				ret = -EX_HTTP;
				goto out;
			}
			nb = realloc(buf, ncap);
			if (!nb) {
				snprintf(err, errlen, "http failed: out of memory");
				ret = -EX_HTTP;
				goto out;
			}
			buf = nb;
			bufcap = ncap;
		}
		n = ssl_read_some(&ssl, &server, buf + buflen, bufcap - buflen - 1, start, err, errlen);
		if (n < 0) {
			ret = -EX_HTTP;
			goto out;
		}
		if (n == 0)
			break;
		buflen += (size_t)n;
		buf[buflen] = 0;
		if (buflen >= MAX_BODY + MAX_HDR) {
			snprintf(err, errlen, "http failed: response too large");
			ret = -EX_HTTP;
			goto out;
		}
	}
	buf[buflen] = 0;
	hdr_end = strstr((char *)buf, "\r\n\r\n");
	if (!hdr_end || sscanf((char *)buf, "HTTP/%*s %d", &status) != 1 || status < 100) {
		snprintf(err, errlen, "http failed: %s: bad response", host);
		ret = -EX_HTTP;
		goto out;
	}
	hdr_end[0] = 0;
	hdr = (char *)buf;
	body = (unsigned char *)(hdr_end + 4);
	bodylen = buflen - (size_t)((hdr_end + 4) - (char *)buf);

	{
		char *te = find_header(hdr, "Transfer-Encoding");
		char *cl = find_header(hdr, "Content-Length");
		if (te && strncasecmp(te, "chunked", 7) == 0) {
			unsigned char *decoded = malloc(MAX_BODY);
			size_t dlen = 0;
			if (!decoded) {
				ret = -EX_HTTP;
				goto out;
			}
			if (decode_chunked(body, bodylen, decoded, &dlen) != 0) {
				free(decoded);
				snprintf(err, errlen, "http failed: %s: bad chunked body", host);
				ret = -EX_HTTP;
				goto out;
			}
			if (write_body(decoded, dlen) < 0) {
				free(decoded);
				ret = -EX_HTTP;
				goto out;
			}
			free(decoded);
		} else {
			if (cl) {
				unsigned long want = strtoul(cl, NULL, 10);
				if (want < bodylen)
					bodylen = (size_t)want;
			}
			if (write_body(body, bodylen) < 0) {
				ret = -EX_HTTP;
				goto out;
			}
		}
	}
	if (location && loclen && status >= 300 && status < 400) {
		char *loc = find_header(hdr, "Location");
		if (loc) {
			size_t n = strcspn(loc, "\r\n");
			if (n >= loclen)
				n = loclen - 1;
			memcpy(location, loc, n);
			location[n] = 0;
		}
	}
	snprintf(err, errlen, "http status %d", status);
	ret = status;
out:
	mbedtls_ssl_close_notify(&ssl);
	mbedtls_net_free(&server);
	mbedtls_ssl_free(&ssl);
	mbedtls_ssl_config_free(&conf);
	mbedtls_x509_crt_free(&ca);
	mbedtls_ctr_drbg_free(&drbg);
	mbedtls_entropy_free(&ent);
	free(req);
	free(buf);
	return ret;
}

int main(int argc, char **argv)
{
	const char *url = NULL;
	const char *method;
	char host[256], path[2048], err[512], location[2048];
	int port, i, rc, redirects = 0;
	time_t start;
	char *cur_url = NULL;

	/* Allow "resolve HOST" or "--max-time N resolve HOST". */
	{
		int j = 1;
		while (j < argc && argv[j][0] == '-') {
			if (strcmp(argv[j], "--max-time") == 0 && j + 1 < argc) {
				g_timeout = atoi(argv[j + 1]);
				if (g_timeout < 1)
					g_timeout = 1;
				j += 2;
				continue;
			}
			if (strcmp(argv[j], "--help") == 0 || strcmp(argv[j], "-h") == 0)
				die_usage();
			break;
		}
		if (j < argc && strcmp(argv[j], "resolve") == 0) {
			if (j + 1 >= argc)
				die_usage();
			return do_resolve(argv[j + 1]);
		}
	}

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--cacert") == 0 && i + 1 < argc) {
			g_cafile = argv[++i];
		} else if (strcmp(argv[i], "--max-time") == 0 && i + 1 < argc) {
			g_timeout = atoi(argv[++i]);
			if (g_timeout < 1)
				g_timeout = 1;
		} else if (strcmp(argv[i], "-k") == 0 || strcmp(argv[i], "--insecure") == 0) {
			g_insecure = 1;
		} else if (strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "-S") == 0 ||
			   strcmp(argv[i], "-sS") == 0) {
			/* quiet: we never print progress */
		} else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
			g_outfile = argv[++i];
		} else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) {
			g_writeout = argv[++i];
		} else if (strcmp(argv[i], "-H") == 0 && i + 1 < argc) {
			if (g_nheaders >= 16)
				die_usage();
			g_headers[g_nheaders++] = argv[++i];
		} else if ((strcmp(argv[i], "--data-binary") == 0 || strcmp(argv[i], "-d") == 0) &&
			   i + 1 < argc) {
			if (load_data(argv[++i]) != 0)
				return EX_USAGE;
			if (!g_method)
				g_method = "POST";
		} else if (strcmp(argv[i], "-X") == 0 && i + 1 < argc) {
			g_method = argv[++i];
		} else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
			die_usage();
		} else if (argv[i][0] == '-') {
			die_usage();
		} else {
			url = argv[i];
		}
	}
	if (!url)
		die_usage();
	if (!g_insecure && access(g_cafile, R_OK) != 0) {
		fprintf(stderr, "tls failed: missing CA bundle\n");
		return EX_TLS;
	}
	method = g_method ? g_method : "GET";
	cur_url = strdup(url);
	if (!cur_url)
		return EX_USAGE;
	start = time(NULL);

	for (;;) {
		if (parse_url(cur_url, host, sizeof host, &port, path, sizeof path) != 0) {
			fprintf(stderr, "usage: only https:// URLs are supported\n");
			free(cur_url);
			return EX_USAGE;
		}
		rc = https_exchange(host, port, path, method, start, err, sizeof err,
				    location, sizeof location);
		if (rc >= 100 && rc < 400) {
			/* 3xx with no Location, or 2xx: done. Follow GET redirects only. */
			if (rc >= 300 && location[0] && redirects < MAX_REDIRECTS &&
			    strcmp(method, "GET") == 0 && strncmp(location, "https://", 8) == 0) {
				free(cur_url);
				cur_url = strdup(location);
				redirects++;
				continue;
			}
			emit_writeout(rc);
			free(cur_url);
			return EX_OK;
		}
		if (rc >= 400) {
			/* HTTP error response still proves TLS worked. */
			emit_writeout(rc);
			fprintf(stderr, "http status %d from %s\n", rc, host);
			free(cur_url);
			return EX_OK;
		}
		/* negative: classified failure */
		fprintf(stderr, "%s\n", err);
		free(cur_url);
		if (rc == -EX_DNS)
			return EX_DNS;
		if (rc == -EX_TCP)
			return EX_TCP;
		if (rc == -EX_TLS)
			return EX_TLS;
		return EX_HTTP;
	}
}
