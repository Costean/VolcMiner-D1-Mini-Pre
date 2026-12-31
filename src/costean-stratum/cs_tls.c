/* costean-stratum TLS mode: plain Stratum V1 from cgminer on 127.0.0.1,
 * Stratum V1 over TLS 1.2 to the pool. Certificates are verified against
 * the CA bundle unless --insecure is given. Author: Costean OS. */
#include "cs.h"
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

static int verify_cb(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
	(void)ctx;
	(void)crt;
	(void)depth;
	/* Only before NTP has set the clock: tolerate validity-date errors.
	 * Chain and host name are still verified. */
	if (cs_clock_unset())
		*flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
	return 0;
}

static void tls_err(const char *what, int rc, char *out, size_t outlen)
{
	char eb[160];
	mbedtls_strerror(rc, eb, sizeof eb);
	snprintf(out, outlen, "%s: %s (-0x%04x)", what, eb, (unsigned)-rc);
}

int cs_tls_session(int dfd)
{
	char err[320];
	int ret = 1;
	const char *vname = g_opt.sni ? g_opt.sni : g_opt.up_host;
	mbedtls_net_context server;
	mbedtls_ssl_context ssl;
	mbedtls_ssl_config conf;
	mbedtls_x509_crt ca;
	mbedtls_entropy_context ent;
	mbedtls_ctr_drbg_context drbg;

	mbedtls_net_init(&server);
	mbedtls_ssl_init(&ssl);
	mbedtls_ssl_config_init(&conf);
	mbedtls_x509_crt_init(&ca);
	mbedtls_entropy_init(&ent);
	mbedtls_ctr_drbg_init(&drbg);

	int fd = cs_connect(g_opt.up_host, g_opt.up_port, 10000, err, sizeof err);
	if (fd < 0) {
		cs_log("upstream %s:%d %s", g_opt.up_host, g_opt.up_port, err);
		cs_status("upstream_down", err);
		goto out;
	}
	server.fd = fd;

	int rc = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent,
				       (const unsigned char *)"costean-stratum", 15);
	if (rc) {
		tls_err("rng", rc, err, sizeof err);
		goto fail;
	}
	if (!g_opt.insecure) {
		rc = mbedtls_x509_crt_parse_file(&ca, g_opt.cafile);
		if (rc < 0) {
			tls_err("ca bundle", rc, err, sizeof err);
			goto fail;
		}
	}
	rc = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
					 MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
	if (rc) {
		tls_err("ssl config", rc, err, sizeof err);
		goto fail;
	}
	mbedtls_ssl_conf_min_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_2);
	mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
	if (g_opt.insecure) {
		mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_NONE);
	} else {
		mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
		mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
		mbedtls_ssl_conf_verify(&conf, verify_cb, NULL);
	}
	rc = mbedtls_ssl_setup(&ssl, &conf);
	if (rc) {
		tls_err("ssl setup", rc, err, sizeof err);
		goto fail;
	}
	rc = mbedtls_ssl_set_hostname(&ssl, vname);
	if (rc) {
		tls_err("hostname", rc, err, sizeof err);
		goto fail;
	}
	mbedtls_ssl_set_bio(&ssl, &server, mbedtls_net_send, mbedtls_net_recv, NULL);

	/* handshake with a 15 s budget */
	mbedtls_net_set_nonblock(&server);
	int waited = 0;
	while ((rc = mbedtls_ssl_handshake(&ssl)) != 0) {
		if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
			uint32_t vf = mbedtls_ssl_get_verify_result(&ssl);
			if (rc == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && vf) {
				char vi[256];
				mbedtls_x509_crt_verify_info(vi, sizeof vi, "", vf);
				for (char *c = vi; *c; c++)
					if (*c == '\n')
						*c = ';';
				snprintf(err, sizeof err, "certificate rejected: %s", vi);
			} else {
				tls_err("tls handshake", rc, err, sizeof err);
			}
			goto fail;
		}
		struct pollfd p = { .fd = fd, .events = (rc == MBEDTLS_ERR_SSL_WANT_READ) ? POLLIN : POLLOUT };
		if (poll(&p, 1, 1000) == 0 && (waited += 1000) >= 15000) {
			snprintf(err, sizeof err, "tls handshake: timeout");
			goto fail;
		}
	}
	{
		char info[200];
		snprintf(info, sizeof info, "%s %s verify=%s", mbedtls_ssl_get_version(&ssl),
			 mbedtls_ssl_get_ciphersuite(&ssl), g_opt.insecure ? "off" : "ok");
		cs_log("upstream %s:%d connected (%s)", g_opt.up_host, g_opt.up_port, info);
		cs_status("connected", info);
	}

	/* relay */
	cs_set_nonblock(dfd, 1);
	uint8_t buf[8192];
	for (;;) {
		/* drain anything mbedtls already has buffered */
		if (mbedtls_ssl_get_bytes_avail(&ssl) == 0) {
			struct pollfd p[2] = { { .fd = dfd, .events = POLLIN }, { .fd = fd, .events = POLLIN } };
			int pr = poll(p, 2, 60000);
			if (pr < 0 && errno == EINTR)
				continue;
			if (pr < 0)
				break;
			if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
				ssize_t n = read(dfd, buf, sizeof buf);
				if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
					cs_log("cgminer closed the connection");
					ret = 0;
					break;
				}
				if (n > 0) {
					size_t off = 0;
					while (off < (size_t)n) {
						int w = mbedtls_ssl_write(&ssl, buf + off, (size_t)n - off);
						if (w > 0) {
							off += (size_t)w;
							continue;
						}
						if (w == MBEDTLS_ERR_SSL_WANT_READ || w == MBEDTLS_ERR_SSL_WANT_WRITE) {
							struct pollfd q = { .fd = fd, .events = POLLOUT | POLLIN };
							poll(&q, 1, 1000);
							continue;
						}
						tls_err("tls write", w, err, sizeof err);
						goto fail;
					}
				}
			}
			if (!(p[1].revents & (POLLIN | POLLHUP | POLLERR)))
				continue;
		}
		int r = mbedtls_ssl_read(&ssl, buf, sizeof buf);
		if (r > 0) {
			if (cs_write_all(dfd, buf, (size_t)r, 10000) < 0) {
				cs_log("write to cgminer failed");
				break;
			}
			continue;
		}
		if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
			continue;
		if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_NET_CONN_RESET) {
			snprintf(err, sizeof err, "pool closed the connection");
			cs_log("%s", err);
			cs_status("upstream_closed", err);
			break;
		}
		tls_err("tls read", r, err, sizeof err);
		goto fail;
	}
	goto out;
fail:
	cs_log("upstream %s:%d %s", g_opt.up_host, g_opt.up_port, err);
	cs_status("upstream_error", err);
out:
	mbedtls_ssl_close_notify(&ssl);
	mbedtls_net_free(&server);
	mbedtls_ssl_free(&ssl);
	mbedtls_ssl_config_free(&conf);
	mbedtls_x509_crt_free(&ca);
	mbedtls_ctr_drbg_free(&drbg);
	mbedtls_entropy_free(&ent);
	close(dfd);
	return ret;
}
