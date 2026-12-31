/* costean-stratum utilities. Author: Costean OS. */
#define _GNU_SOURCE
#include "cs.h"
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

void cs_log(const char *fmt, ...)
{
	char ts[32];
	time_t t = time(NULL);
	struct tm tm;
	localtime_r(&t, &tm);
	strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tm);
	fprintf(stderr, "%s %s[%d] %s: ", ts, g_opt.label ? g_opt.label : "cs",
		(int)getpid(), g_opt.mode ? g_opt.mode : "-");
	va_list ap;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	fflush(stderr);
}

/* The status file is small key=value text that the UI, diag and the
 * alerts daemon read. Each write replaces one key atomically. */
void cs_status_kv(const char *key, const char *val)
{
	if (!g_opt.status_path)
		return;
	char tmp[512];
	snprintf(tmp, sizeof tmp, "%s.%d.tmp", g_opt.status_path, (int)getpid());
	FILE *in = fopen(g_opt.status_path, "r");
	FILE *out = fopen(tmp, "w");
	if (!out) {
		if (in)
			fclose(in);
		return;
	}
	size_t kl = strlen(key);
	char line[1024];
	if (in) {
		while (fgets(line, sizeof line, in)) {
			if (strncmp(line, key, kl) == 0 && line[kl] == '=')
				continue;
			fputs(line, out);
		}
		fclose(in);
	}
	/* never write newlines into a value */
	fprintf(out, "%s=", key);
	for (const char *p = val ? val : ""; *p; p++)
		fputc((*p == '\n' || *p == '\r') ? ' ' : *p, out);
	fputc('\n', out);
	fclose(out);
	rename(tmp, g_opt.status_path);
}

void cs_status(const char *state, const char *detail)
{
	char ts[24];
	snprintf(ts, sizeof ts, "%ld", (long)time(NULL));
	cs_status_kv("state", state);
	cs_status_kv("state_ts", ts);
	if (detail)
		cs_status_kv("detail", detail);
}

int cs_set_nonblock(int fd, int on)
{
	int fl = fcntl(fd, F_GETFL, 0);
	if (fl < 0)
		return -1;
	fl = on ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK);
	return fcntl(fd, F_SETFL, fl);
}

int cs_listen(const char *host, int port)
{
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	int one = 1;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof sa);
	sa.sin_family = AF_INET;
	sa.sin_port = htons((uint16_t)port);
	if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) {
		close(fd);
		errno = EINVAL;
		return -1;
	}
	if (bind(fd, (struct sockaddr *)&sa, sizeof sa) < 0 || listen(fd, 8) < 0) {
		int e = errno;
		close(fd);
		errno = e;
		return -1;
	}
	return fd;
}

int cs_connect(const char *host, int port, int timeout_ms, char *err, size_t errlen)
{
	char ps[16];
	struct addrinfo hints, *res = NULL, *ai;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	snprintf(ps, sizeof ps, "%d", port);
	int rc = getaddrinfo(host, ps, &hints, &res);
	if (rc != 0) {
		snprintf(err, errlen, "dns: %s", gai_strerror(rc));
		return -1;
	}
	int fd = -1;
	snprintf(err, errlen, "connect failed");
	for (ai = res; ai; ai = ai->ai_next) {
		fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (fd < 0)
			continue;
		cs_set_nonblock(fd, 1);
		rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
		if (rc < 0 && errno == EINPROGRESS) {
			struct pollfd p = { .fd = fd, .events = POLLOUT };
			rc = poll(&p, 1, timeout_ms);
			if (rc == 1) {
				int soerr = 0;
				socklen_t sl = sizeof soerr;
				getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl);
				if (soerr == 0)
					rc = 0;
				else {
					snprintf(err, errlen, "connect: %s", strerror(soerr));
					rc = -1;
				}
			} else {
				snprintf(err, errlen, "connect: timeout");
				rc = -1;
			}
		} else if (rc < 0) {
			snprintf(err, errlen, "connect: %s", strerror(errno));
		}
		if (rc == 0) {
			cs_set_nonblock(fd, 0);
			int one = 1;
			setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
			setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
			break;
		}
		close(fd);
		fd = -1;
	}
	freeaddrinfo(res);
	return fd;
}

int cs_write_all(int fd, const void *buf, size_t len, int timeout_ms)
{
	const uint8_t *p = buf;
	while (len) {
		ssize_t n = write(fd, p, len);
		if (n > 0) {
			p += n;
			len -= (size_t)n;
			continue;
		}
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
			struct pollfd pf = { .fd = fd, .events = POLLOUT };
			if (poll(&pf, 1, timeout_ms) <= 0)
				return -1;
			continue;
		}
		return -1;
	}
	return 0;
}

int cs_read_exact(int fd, void *buf, size_t len, int timeout_ms)
{
	uint8_t *p = buf;
	while (len) {
		struct pollfd pf = { .fd = fd, .events = POLLIN };
		int r = poll(&pf, 1, timeout_ms);
		if (r <= 0)
			return -1;
		ssize_t n = read(fd, p, len);
		if (n <= 0) {
			if (n < 0 && (errno == EAGAIN || errno == EINTR))
				continue;
			return -1;
		}
		p += n;
		len -= (size_t)n;
	}
	return 0;
}

/* Before NTP sets the clock the miner may think it is 1970. */
int cs_clock_unset(void)
{
	return time(NULL) < 1704067200; /* 2024-01-01 */
}

int cs_random(void *buf, size_t len)
{
	int fd = open("/dev/urandom", O_RDONLY);
	if (fd < 0)
		return -1;
	int rc = cs_read_exact(fd, buf, len, 5000);
	close(fd);
	return rc;
}

void cs_hex(const uint8_t *in, size_t len, char *out)
{
	static const char h[] = "0123456789abcdef";
	for (size_t i = 0; i < len; i++) {
		out[2 * i] = h[in[i] >> 4];
		out[2 * i + 1] = h[in[i] & 15];
	}
	out[2 * len] = 0;
}

static int hv(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

int cs_unhex(const char *in, uint8_t *out, size_t maxlen)
{
	size_t n = strlen(in);
	if (n % 2 || n / 2 > maxlen)
		return -1;
	for (size_t i = 0; i < n / 2; i++) {
		int a = hv(in[2 * i]), b = hv(in[2 * i + 1]);
		if (a < 0 || b < 0)
			return -1;
		out[i] = (uint8_t)(a << 4 | b);
	}
	return (int)(n / 2);
}

int cs_lb_fill(struct cs_linebuf *lb, int fd)
{
	if (lb->cap - lb->len < 4096) {
		size_t nc = lb->cap ? lb->cap * 2 : 8192;
		if (nc > (1u << 20))
			return -1; /* a single V1 line should never be this long */
		char *nb = realloc(lb->buf, nc);
		if (!nb)
			return -1;
		lb->buf = nb;
		lb->cap = nc;
	}
	ssize_t n = read(fd, lb->buf + lb->len, lb->cap - lb->len - 1);
	if (n > 0) {
		lb->len += (size_t)n;
		return (int)n;
	}
	if (n == 0)
		return 0;
	if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
		return -2;
	return -1;
}

char *cs_lb_line(struct cs_linebuf *lb)
{
	if (!lb->len)
		return NULL;
	char *nl = memchr(lb->buf, '\n', lb->len);
	if (!nl)
		return NULL;
	size_t l = (size_t)(nl - lb->buf);
	char *s = malloc(l + 1);
	if (!s)
		return NULL;
	memcpy(s, lb->buf, l);
	s[l] = 0;
	if (l && s[l - 1] == '\r')
		s[l - 1] = 0;
	memmove(lb->buf, nl + 1, lb->len - l - 1);
	lb->len -= l + 1;
	return s;
}

void cs_lb_free(struct cs_linebuf *lb)
{
	free(lb->buf);
	lb->buf = NULL;
	lb->len = lb->cap = 0;
}
