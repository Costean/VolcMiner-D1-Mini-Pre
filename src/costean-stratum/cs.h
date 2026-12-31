/* costean-stratum: Costean OS on-miner Stratum proxy.
 * cgminer speaks plain Stratum V1 to 127.0.0.1; this proxy speaks
 * Stratum V1 over TLS, or (experimental) Stratum V2 with Noise, upstream.
 * Author: Costean OS. */
#ifndef CS_H
#define CS_H
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define CS_VERSION "1.0.0-costean.15"

struct cs_opts {
	const char *mode;          /* "tls" or "sv2" */
	const char *listen_host;   /* 127.0.0.1 */
	int listen_port;
	const char *up_host;
	int up_port;
	const char *sni;           /* verify / SNI name override (tests) */
	const char *cafile;
	int insecure;              /* TLS: skip certificate verification */
	const char *authority;     /* SV2: base58check authority key */
	const char *user;          /* SV2: user identity for the channel */
	double hashrate;           /* SV2: nominal hash rate (H/s) */
	const char *status_path;   /* key=value status file */
	const char *label;         /* "pool0" etc, for logs */
	int max_children;
};

extern struct cs_opts g_opt;

/* util */
void cs_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void cs_status(const char *state, const char *detail);
void cs_status_kv(const char *key, const char *val);
int cs_listen(const char *host, int port);
int cs_connect(const char *host, int port, int timeout_ms, char *err, size_t errlen);
int cs_set_nonblock(int fd, int on);
int cs_write_all(int fd, const void *buf, size_t len, int timeout_ms);
int cs_read_exact(int fd, void *buf, size_t len, int timeout_ms);
int cs_clock_unset(void);
int cs_random(void *buf, size_t len);
void cs_hex(const uint8_t *in, size_t len, char *out); /* out: 2*len+1 */
int cs_unhex(const char *in, uint8_t *out, size_t maxlen); /* returns len or -1 */

/* line buffer for V1 JSON lines */
struct cs_linebuf {
	char *buf;
	size_t len, cap;
};
int cs_lb_fill(struct cs_linebuf *lb, int fd); /* >0 read, 0 eof, -1 err, -2 would block */
char *cs_lb_line(struct cs_linebuf *lb);       /* malloc'd line without \n, or NULL */
void cs_lb_free(struct cs_linebuf *lb);

/* minimal V1 JSON request parse */
#define CS_MAXPARAMS 8
struct cs_v1req {
	char id[64];               /* raw JSON token, e.g. 3 or "abc" or null */
	char method[64];
	int nparams;
	char *params[CS_MAXPARAMS]; /* string values (unquoted) or raw tokens */
	int is_response;           /* has "result" (reply to us) */
};
int cs_v1_parse(const char *line, struct cs_v1req *r);
void cs_v1_free(struct cs_v1req *r);

/* modes */
int cs_tls_session(int dfd);
int cs_sv2_session(int dfd);
int cs_sv2_selftest(void);
int cs_b58check_authority(const char *s, uint8_t out32[32]);

#endif
