/* costean-stratum SV2 mode (EXPERIMENTAL).
 * Downstream: plain Stratum V1 from cgminer on 127.0.0.1.
 * Upstream: Stratum V2 mining protocol, extended channel, Noise NX
 * (secp256k1 ElligatorSwift, ChaCha20-Poly1305, SHA-256) with the
 * pool authority key checked by BIP340 Schnorr signature.
 * This translator never hashes shares itself, so it is algorithm
 * neutral and works for Scrypt: the pool validates shares.
 * Written from the public Stratum V2 specification. Author: Costean OS. */
#define _GNU_SOURCE
#include "cs.h"
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "mbedtls/chachapoly.h"
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"
#include "secp256k1.h"
#include "secp256k1_ellswift.h"
#include "secp256k1_extrakeys.h"
#include "secp256k1_schnorrsig.h"

#define PROTOCOL_NAME "Noise_NX_Secp256k1+EllSwift_ChaChaPoly_SHA256"
#define MAX_CT 65535
#define MAC_LEN 16
#define MAX_PT (MAX_CT - MAC_LEN)

/* message types */
#define MT_SETUP_CONNECTION 0x00
#define MT_SETUP_CONNECTION_SUCCESS 0x01
#define MT_SETUP_CONNECTION_ERROR 0x02
#define MT_RECONNECT 0x04
#define MT_OPEN_MINING_CHANNEL_ERROR 0x12
#define MT_OPEN_EXTENDED_MINING_CHANNEL 0x13
#define MT_OPEN_EXTENDED_MINING_CHANNEL_SUCCESS 0x14
#define MT_CLOSE_CHANNEL 0x18
#define MT_SET_EXTRANONCE_PREFIX 0x19
#define MT_SUBMIT_SHARES_EXTENDED 0x1b
#define MT_SUBMIT_SHARES_SUCCESS 0x1c
#define MT_SUBMIT_SHARES_ERROR 0x1d
#define MT_NEW_EXTENDED_MINING_JOB 0x1f
#define MT_SET_NEW_PREV_HASH 0x20
#define MT_SET_TARGET 0x21
#define CHANNEL_BIT 0x8000

/* ---------- crypto helpers ---------- */
static void sha256(const uint8_t *a, size_t al, const uint8_t *b, size_t bl, uint8_t out[32])
{
	mbedtls_sha256_context c;
	mbedtls_sha256_init(&c);
	mbedtls_sha256_starts(&c, 0);
	if (al)
		mbedtls_sha256_update(&c, a, al);
	if (bl)
		mbedtls_sha256_update(&c, b, bl);
	mbedtls_sha256_finish(&c, out);
	mbedtls_sha256_free(&c);
}

static void hmac(const uint8_t key[32], const uint8_t *d, size_t dl, uint8_t out[32])
{
	mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, 32, d, dl, out);
}

static void hkdf2(const uint8_t ck[32], const uint8_t *ikm, size_t il, uint8_t o1[32], uint8_t o2[32])
{
	uint8_t tk[32], t[33];
	hmac(ck, ikm, il, tk);
	uint8_t one = 1;
	hmac(tk, &one, 1, o1);
	memcpy(t, o1, 32);
	t[32] = 2;
	hmac(tk, t, 33, o2);
}

struct cipher {
	uint8_t k[32];
	int has_k;
	uint64_t n;
};

static void nonce12(uint64_t n, uint8_t out[12])
{
	memset(out, 0, 4);
	for (int i = 0; i < 8; i++)
		out[4 + i] = (uint8_t)(n >> (8 * i));
}

static int c_encrypt(struct cipher *c, const uint8_t *ad, size_t adl, const uint8_t *pt, size_t len, uint8_t *out)
{
	if (!c->has_k) {
		memmove(out, pt, len);
		return (int)len;
	}
	uint8_t nn[12];
	nonce12(c->n, nn);
	mbedtls_chachapoly_context cc;
	mbedtls_chachapoly_init(&cc);
	mbedtls_chachapoly_setkey(&cc, c->k);
	int rc = mbedtls_chachapoly_encrypt_and_tag(&cc, len, nn, ad, adl, pt, out, out + len);
	mbedtls_chachapoly_free(&cc);
	if (rc)
		return -1;
	c->n++;
	return (int)len + MAC_LEN;
}

static int c_decrypt(struct cipher *c, const uint8_t *ad, size_t adl, const uint8_t *ct, size_t len, uint8_t *out)
{
	if (!c->has_k) {
		memmove(out, ct, len);
		return (int)len;
	}
	if (len < MAC_LEN)
		return -1;
	uint8_t nn[12];
	nonce12(c->n, nn);
	mbedtls_chachapoly_context cc;
	mbedtls_chachapoly_init(&cc);
	mbedtls_chachapoly_setkey(&cc, c->k);
	int rc = mbedtls_chachapoly_auth_decrypt(&cc, len - MAC_LEN, nn, ad, adl, ct + len - MAC_LEN, ct, out);
	mbedtls_chachapoly_free(&cc);
	if (rc)
		return -1;
	c->n++;
	return (int)(len - MAC_LEN);
}

/* ---------- base58check authority key ---------- */
int cs_b58check_authority(const char *s, uint8_t out32[32])
{
	static const char *alpha = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
	uint8_t num[64];
	size_t nlen = 0; /* big-endian bytes in num[64-nlen..] */
	memset(num, 0, sizeof num);
	size_t zeros = 0;
	const char *p = s;
	while (*p == '1') {
		zeros++;
		p++;
	}
	for (; *p; p++) {
		const char *f = strchr(alpha, *p);
		if (!f || !*p)
			return -1;
		int carry = (int)(f - alpha);
		for (int i = 63; i >= 0; i--) {
			carry += 58 * num[i];
			num[i] = (uint8_t)(carry & 0xff);
			carry >>= 8;
		}
		if (carry)
			return -1;
	}
	size_t first = 0;
	while (first < 64 && num[first] == 0)
		first++;
	nlen = 64 - first + zeros;
	if (nlen != 38)
		return -1;
	uint8_t raw[38];
	memset(raw, 0, zeros);
	memcpy(raw + zeros, num + first, 64 - first);
	uint8_t h1[32], h2[32];
	sha256(raw, 34, NULL, 0, h1);
	sha256(h1, 32, NULL, 0, h2);
	if (memcmp(h2, raw + 34, 4) != 0)
		return -2;
	if (raw[0] != 1 || raw[1] != 0)
		return -3;
	memcpy(out32, raw + 2, 32);
	return 0;
}

/* ---------- Noise NX initiator ---------- */
struct noise {
	uint8_t h[32], ck[32];
	struct cipher hs;           /* handshake cipher */
	struct cipher tx, rx;       /* transport */
};

static void mix_hash(struct noise *ns, const uint8_t *d, size_t l)
{
	uint8_t nh[32];
	sha256(ns->h, 32, d, l, nh);
	memcpy(ns->h, nh, 32);
}

static void mix_key(struct noise *ns, const uint8_t ikm[32])
{
	uint8_t tk[32];
	hkdf2(ns->ck, ikm, 32, ns->ck, tk);
	memcpy(ns->hs.k, tk, 32);
	ns->hs.has_k = 1;
	ns->hs.n = 0;
}

static int decrypt_and_hash(struct noise *ns, const uint8_t *ct, size_t l, uint8_t *pt)
{
	int r = c_decrypt(&ns->hs, ns->h, 32, ct, l, pt);
	if (r < 0)
		return -1;
	mix_hash(ns, ct, l);
	return r;
}

static secp256k1_context *g_ctx;

static int noise_handshake(int fd, struct noise *ns, const uint8_t authority[32], char *err, size_t errlen)
{
	uint8_t e_sk[32], e_ell[64], aux[32], ecdh[32];
	memset(ns, 0, sizeof *ns);
	sha256((const uint8_t *)PROTOCOL_NAME, strlen(PROTOCOL_NAME), NULL, 0, ns->h);
	memcpy(ns->ck, ns->h, 32);
	sha256(ns->h, 32, NULL, 0, ns->h);

	do {
		if (cs_random(e_sk, 32) < 0) {
			snprintf(err, errlen, "no randomness");
			return -1;
		}
	} while (!secp256k1_ec_seckey_verify(g_ctx, e_sk));
	cs_random(aux, 32);
	if (!secp256k1_ellswift_create(g_ctx, e_ell, e_sk, aux)) {
		snprintf(err, errlen, "ellswift create failed");
		return -1;
	}
	mix_hash(ns, e_ell, 64);
	mix_hash(ns, NULL, 0); /* EncryptAndHash(empty) with no key */
	if (cs_write_all(fd, e_ell, 64, 10000) < 0) {
		snprintf(err, errlen, "handshake send failed");
		return -1;
	}
	uint8_t m2[234];
	if (cs_read_exact(fd, m2, sizeof m2, 15000) < 0) {
		snprintf(err, errlen, "handshake: no reply from pool (is this a Stratum V2 port?)");
		return -1;
	}
	const uint8_t *re = m2;
	mix_hash(ns, re, 64);
	if (!secp256k1_ellswift_xdh(g_ctx, ecdh, e_ell, re, e_sk, 0, secp256k1_ellswift_xdh_hash_function_bip324, NULL)) {
		snprintf(err, errlen, "ecdh(e,re) failed");
		return -1;
	}
	mix_key(ns, ecdh);
	uint8_t rs[64];
	if (decrypt_and_hash(ns, m2 + 64, 80, rs) != 64) {
		snprintf(err, errlen, "handshake: cannot decrypt server static key");
		return -1;
	}
	if (!secp256k1_ellswift_xdh(g_ctx, ecdh, e_ell, rs, e_sk, 0, secp256k1_ellswift_xdh_hash_function_bip324, NULL)) {
		snprintf(err, errlen, "ecdh(e,rs) failed");
		return -1;
	}
	mix_key(ns, ecdh);
	uint8_t sigmsg[74];
	if (decrypt_and_hash(ns, m2 + 144, 90, sigmsg) != 74) {
		snprintf(err, errlen, "handshake: cannot decrypt certificate");
		return -1;
	}
	uint8_t k1[32], k2[32];
	hkdf2(ns->ck, NULL, 0, k1, k2);
	memcpy(ns->tx.k, k1, 32);
	ns->tx.has_k = 1;
	memcpy(ns->rx.k, k2, 32);
	ns->rx.has_k = 1;

	/* certificate: version u16, valid_from u32, not_valid_after u32, sig[64] */
	unsigned version = (unsigned)sigmsg[0] | (unsigned)sigmsg[1] << 8;
	uint32_t vfrom = (uint32_t)sigmsg[2] | (uint32_t)sigmsg[3] << 8 | (uint32_t)sigmsg[4] << 16 | (uint32_t)sigmsg[5] << 24;
	uint32_t vto = (uint32_t)sigmsg[6] | (uint32_t)sigmsg[7] << 8 | (uint32_t)sigmsg[8] << 16 | (uint32_t)sigmsg[9] << 24;
	if (version != 0) {
		snprintf(err, errlen, "pool certificate version %u not supported", version);
		return -1;
	}
	secp256k1_pubkey spk;
	secp256k1_xonly_pubkey sx, ax;
	uint8_t sx32[32];
	if (!secp256k1_ellswift_decode(g_ctx, &spk, rs) ||
	    !secp256k1_xonly_pubkey_from_pubkey(g_ctx, &sx, NULL, &spk) ||
	    !secp256k1_xonly_pubkey_serialize(g_ctx, sx32, &sx)) {
		snprintf(err, errlen, "bad server static key");
		return -1;
	}
	uint8_t signed_part[42], m[32];
	memcpy(signed_part, sigmsg, 10);
	memcpy(signed_part + 10, sx32, 32);
	sha256(signed_part, sizeof signed_part, NULL, 0, m);
	if (!secp256k1_xonly_pubkey_parse(g_ctx, &ax, authority) ||
	    !secp256k1_schnorrsig_verify(g_ctx, sigmsg + 10, m, 32, &ax)) {
		snprintf(err, errlen, "pool certificate signature does not match the authority key");
		return -1;
	}
	time_t now = time(NULL);
	if (!cs_clock_unset() && ((uint32_t)now < vfrom || (uint32_t)now > vto)) {
		snprintf(err, errlen, "pool certificate not valid now (valid %u..%u)", vfrom, vto);
		return -1;
	}
	return 0;
}

/* ---------- SV2 framing over Noise ---------- */
struct conn {
	int fd;
	struct noise ns;
	uint8_t *in;
	size_t inlen, incap;
};

static int send_msg(struct conn *c, uint16_t ext, uint8_t type, const uint8_t *pl, size_t len)
{
	uint8_t hdr[6] = { (uint8_t)ext, (uint8_t)(ext >> 8), type, (uint8_t)len, (uint8_t)(len >> 8), (uint8_t)(len >> 16) };
	size_t chunks = (len + MAX_PT - 1) / MAX_PT;
	size_t total = 22 + len + chunks * MAC_LEN;
	uint8_t *out = malloc(total);
	if (!out)
		return -1;
	size_t o = 0;
	int r = c_encrypt(&c->ns.tx, NULL, 0, hdr, 6, out);
	if (r < 0)
		goto bad;
	o += (size_t)r;
	for (size_t off = 0; off < len; off += MAX_PT) {
		size_t n = len - off > MAX_PT ? MAX_PT : len - off;
		r = c_encrypt(&c->ns.tx, NULL, 0, pl + off, n, out + o);
		if (r < 0)
			goto bad;
		o += (size_t)r;
	}
	r = cs_write_all(c->fd, out, o, 10000);
	free(out);
	return r;
bad:
	free(out);
	return -1;
}

static size_t ct_len(size_t pt)
{
	size_t rem = pt % MAX_PT;
	if (rem)
		rem += MAC_LEN;
	return pt / MAX_PT * MAX_CT + rem;
}

/* Try to take one complete frame from the input buffer.
 * Returns 1 and fills ext/type/payload(malloc)/len, 0 if incomplete, -1 on error. */
static int take_msg(struct conn *c, uint16_t *ext, uint8_t *type, uint8_t **pl, size_t *len)
{
	if (c->inlen < 22)
		return 0;
	/* decrypt header on a copy so a partial frame does not burn a nonce */
	uint8_t hdr[6];
	struct cipher save = c->ns.rx;
	if (c_decrypt(&c->ns.rx, NULL, 0, c->in, 22, hdr) != 6)
		return -1;
	size_t plen = (size_t)hdr[3] | (size_t)hdr[4] << 8 | (size_t)hdr[5] << 16;
	size_t need = 22 + ct_len(plen);
	if (c->inlen < need) {
		c->ns.rx = save;
		return 0;
	}
	uint8_t *p = malloc(plen ? plen : 1);
	if (!p)
		return -1;
	size_t off = 22, po = 0;
	while (po < plen) {
		size_t n = plen - po > MAX_PT ? MAX_PT : plen - po;
		if (c_decrypt(&c->ns.rx, NULL, 0, c->in + off, n + MAC_LEN, p + po) != (int)n) {
			free(p);
			return -1;
		}
		off += n + MAC_LEN;
		po += n;
	}
	memmove(c->in, c->in + need, c->inlen - need);
	c->inlen -= need;
	*ext = (uint16_t)(hdr[0] | hdr[1] << 8);
	*type = hdr[2];
	*pl = p;
	*len = plen;
	return 1;
}

static int fill_in(struct conn *c)
{
	if (c->incap - c->inlen < 65536) {
		size_t nc = c->incap ? c->incap * 2 : 131072;
		if (nc > (4u << 20))
			return -1;
		uint8_t *nb = realloc(c->in, nc);
		if (!nb)
			return -1;
		c->in = nb;
		c->incap = nc;
	}
	ssize_t n = read(c->fd, c->in + c->inlen, c->incap - c->inlen);
	if (n > 0) {
		c->inlen += (size_t)n;
		return 1;
	}
	if (n == 0)
		return 0;
	return (errno == EAGAIN || errno == EINTR) ? 2 : -1;
}

/* blocking read of one message with timeout */
static int recv_msg(struct conn *c, uint16_t *ext, uint8_t *type, uint8_t **pl, size_t *len, int timeout_ms)
{
	for (;;) {
		int r = take_msg(c, ext, type, pl, len);
		if (r)
			return r;
		struct pollfd p = { .fd = c->fd, .events = POLLIN };
		if (poll(&p, 1, timeout_ms) <= 0)
			return -1;
		r = fill_in(c);
		if (r <= 0)
			return -1;
	}
}

/* ---------- binary_sv2 writer / reader ---------- */
struct wbuf {
	uint8_t b[512];
	size_t n;
};
static void w_u8(struct wbuf *w, uint8_t v) { w->b[w->n++] = v; }
static void w_u16(struct wbuf *w, uint16_t v) { w_u8(w, (uint8_t)v); w_u8(w, (uint8_t)(v >> 8)); }
static void w_u32(struct wbuf *w, uint32_t v) { for (int i = 0; i < 4; i++) w_u8(w, (uint8_t)(v >> (8 * i))); }
static void w_bytes(struct wbuf *w, const void *d, size_t l) { memcpy(w->b + w->n, d, l); w->n += l; }
static void w_str(struct wbuf *w, const char *s)
{
	size_t l = strlen(s);
	if (l > 255)
		l = 255;
	w_u8(w, (uint8_t)l);
	w_bytes(w, s, l);
}

struct rbuf {
	const uint8_t *p;
	size_t n, o;
	int bad;
};
static int r_need(struct rbuf *r, size_t l)
{
	if (r->bad || r->o + l > r->n) {
		r->bad = 1;
		return 0;
	}
	return 1;
}
static uint8_t r_u8(struct rbuf *r) { return r_need(r, 1) ? r->p[r->o++] : 0; }
static uint16_t r_u16(struct rbuf *r) { uint16_t a = r_u8(r); return (uint16_t)(a | r_u8(r) << 8); }
static uint32_t r_u32(struct rbuf *r)
{
	uint32_t v = 0;
	for (int i = 0; i < 4; i++)
		v |= (uint32_t)r_u8(r) << (8 * i);
	return v;
}
static const uint8_t *r_take(struct rbuf *r, size_t l)
{
	if (!r_need(r, l))
		return NULL;
	const uint8_t *p = r->p + r->o;
	r->o += l;
	return p;
}

/* ---------- translator state ---------- */
#define NJOBS 16
struct job {
	int used;
	uint32_t id;
	int future;
	uint32_t ntime;
	uint32_t version;
	int vr_allowed;
	int nmerkle;
	uint8_t merkle[255][32];
	uint8_t *prefix, *suffix;
	size_t prefix_len, suffix_len;
};

struct pending {
	uint32_t seq;
	char id[64];
	time_t t;
};

struct sv2 {
	struct conn up;
	int dfd;
	struct cs_linebuf lb;
	uint32_t channel;
	uint8_t target[32];
	uint8_t en_prefix[32];
	size_t en_prefix_len;
	unsigned en_size;   /* downstream extranonce bytes */
	unsigned en2_v1;    /* what cgminer rolls */
	unsigned en_pad;    /* zero bytes we add */
	struct job jobs[NJOBS];
	int have_prev;
	uint8_t prev[32];
	uint32_t prev_ntime, nbits, prev_job;
	uint32_t seq;
	struct pending pend[64];
	int npend;
	int subscribed, authorized;
	uint64_t acc, rej;
};

static void job_free(struct job *j)
{
	free(j->prefix);
	free(j->suffix);
	memset(j, 0, sizeof *j);
}

static struct job *job_find(struct sv2 *s, uint32_t id)
{
	for (int i = 0; i < NJOBS; i++)
		if (s->jobs[i].used && s->jobs[i].id == id)
			return &s->jobs[i];
	return NULL;
}

static int dsend(struct sv2 *s, const char *line)
{
	size_t l = strlen(line);
	if (cs_write_all(s->dfd, line, l, 10000) < 0 || cs_write_all(s->dfd, "\n", 1, 10000) < 0)
		return -1;
	return 0;
}

static double target_to_diff(const uint8_t t[32])
{
	double v = 0;
	for (int i = 31; i >= 0; i--)
		v = v * 256.0 + t[i];
	if (v <= 0)
		return 1e12;
	/* Scrypt pool convention: diff 1 = 0x0000ffff << 224 */
	return 65535.0 * ldexp(1.0, 224) / v;
}

static int send_difficulty(struct sv2 *s)
{
	char line[160];
	snprintf(line, sizeof line, "{\"id\":null,\"method\":\"mining.set_difficulty\",\"params\":[%.10g]}", target_to_diff(s->target));
	return dsend(s, line);
}

static int send_notify(struct sv2 *s, struct job *j, int clean)
{
	if (!s->have_prev || !s->subscribed)
		return 0;
	size_t cap = 512 + 2 * (j->prefix_len + j->suffix_len) + (size_t)j->nmerkle * 70;
	char *line = malloc(cap), *p = line;
	if (!line)
		return -1;
	char prev[65];
	uint8_t sw[32];
	for (int i = 0; i < 8; i++)
		for (int k = 0; k < 4; k++)
			sw[4 * i + k] = s->prev[4 * i + 3 - k];
	cs_hex(sw, 32, prev);
	p += sprintf(p, "{\"id\":null,\"method\":\"mining.notify\",\"params\":[\"%08x\",\"%s\",\"", j->id, prev);
	cs_hex(j->prefix, j->prefix_len, p);
	p += 2 * j->prefix_len;
	p += sprintf(p, "\",\"");
	cs_hex(j->suffix, j->suffix_len, p);
	p += 2 * j->suffix_len;
	p += sprintf(p, "\",[");
	for (int i = 0; i < j->nmerkle; i++) {
		char mh[65];
		cs_hex(j->merkle[i], 32, mh);
		p += sprintf(p, "%s\"%s\"", i ? "," : "", mh);
	}
	uint32_t ntime = j->future ? s->prev_ntime : j->ntime;
	p += sprintf(p, "],\"%08x\",\"%08x\",\"%08x\",%s]}", j->version, s->nbits, ntime, clean ? "true" : "false");
	int r = dsend(s, line);
	free(line);
	return r;
}

static void ack_pending(struct sv2 *s, uint32_t upto_seq, int ok, const char *errtxt, int exact)
{
	int w = 0;
	for (int i = 0; i < s->npend; i++) {
		struct pending *pd = &s->pend[i];
		int match = exact ? (pd->seq == upto_seq) : ((int32_t)(pd->seq - upto_seq) <= 0);
		if (!match) {
			s->pend[w++] = *pd;
			continue;
		}
		char line[256];
		if (ok)
			snprintf(line, sizeof line, "{\"id\":%s,\"result\":true,\"error\":null}", pd->id);
		else
			snprintf(line, sizeof line, "{\"id\":%s,\"result\":false,\"error\":[23,\"%s\",null]}", pd->id, errtxt ? errtxt : "rejected");
		dsend(s, line);
	}
	s->npend = w;
}

static int handle_up(struct sv2 *s, uint16_t ext, uint8_t type, const uint8_t *pl, size_t len)
{
	struct rbuf r = { pl, len, 0, 0 };
	(void)ext;
	switch (type) {
	case MT_NEW_EXTENDED_MINING_JOB: {
		uint32_t ch = r_u32(&r);
		(void)ch;
		struct job nj;
		memset(&nj, 0, sizeof nj);
		nj.used = 1;
		nj.id = r_u32(&r);
		uint8_t has = r_u8(&r);
		if (has) {
			nj.ntime = r_u32(&r);
			nj.future = 0;
		} else {
			nj.future = 1;
		}
		nj.version = r_u32(&r);
		nj.vr_allowed = r_u8(&r);
		nj.nmerkle = r_u8(&r);
		for (int i = 0; i < nj.nmerkle; i++) {
			const uint8_t *m = r_take(&r, 32);
			if (m)
				memcpy(nj.merkle[i], m, 32);
		}
		nj.prefix_len = r_u16(&r);
		const uint8_t *pp = r_take(&r, nj.prefix_len);
		nj.suffix_len = r_u16(&r);
		const uint8_t *sp = r_take(&r, nj.suffix_len);
		if (r.bad) {
			cs_log("bad NewExtendedMiningJob");
			return -1;
		}
		nj.prefix = malloc(nj.prefix_len + 1);
		nj.suffix = malloc(nj.suffix_len + 1);
		memcpy(nj.prefix, pp, nj.prefix_len);
		memcpy(nj.suffix, sp, nj.suffix_len);
		/* replace oldest slot */
		int slot = -1;
		for (int i = 0; i < NJOBS; i++)
			if (!s->jobs[i].used) {
				slot = i;
				break;
			}
		if (slot < 0) {
			uint32_t lo = 0xffffffffu;
			for (int i = 0; i < NJOBS; i++)
				if (s->jobs[i].id < lo) {
					lo = s->jobs[i].id;
					slot = i;
				}
			job_free(&s->jobs[slot]);
		}
		s->jobs[slot] = nj;
		if (!nj.future)
			return send_notify(s, &s->jobs[slot], 0);
		return 0;
	}
	case MT_SET_NEW_PREV_HASH: {
		r_u32(&r);
		uint32_t jid = r_u32(&r);
		const uint8_t *ph = r_take(&r, 32);
		uint32_t nt = r_u32(&r);
		uint32_t nb = r_u32(&r);
		if (r.bad)
			return -1;
		memcpy(s->prev, ph, 32);
		s->prev_ntime = nt;
		s->nbits = nb;
		s->prev_job = jid;
		s->have_prev = 1;
		struct job *j = job_find(s, jid);
		/* drop jobs that cannot be mined on the new prev hash */
		for (int i = 0; i < NJOBS; i++)
			if (s->jobs[i].used && &s->jobs[i] != j && !s->jobs[i].future)
				job_free(&s->jobs[i]);
		if (j) {
			j->future = 0;
			j->ntime = nt;
			return send_notify(s, j, 1);
		}
		return 0;
	}
	case MT_SET_TARGET: {
		r_u32(&r);
		const uint8_t *t = r_take(&r, 32);
		if (r.bad)
			return -1;
		memcpy(s->target, t, 32);
		return s->subscribed ? send_difficulty(s) : 0;
	}
	case MT_SUBMIT_SHARES_SUCCESS: {
		r_u32(&r);
		uint32_t last = r_u32(&r);
		uint32_t cnt = r_u32(&r);
		s->acc += cnt;
		ack_pending(s, last, 1, NULL, 0);
		return 0;
	}
	case MT_SUBMIT_SHARES_ERROR: {
		r_u32(&r);
		uint32_t seq = r_u32(&r);
		uint8_t el = r_u8(&r);
		const uint8_t *e = r_take(&r, el);
		char et[96] = "rejected";
		if (e) {
			size_t k = el < sizeof et - 1 ? el : sizeof et - 1;
			memcpy(et, e, k);
			et[k] = 0;
			for (char *c = et; *c; c++)
				if (*c == '"' || *c == '\\' || (unsigned char)*c < 32)
					*c = ' ';
		}
		s->rej++;
		cs_log("share %u rejected by pool: %s", seq, et);
		ack_pending(s, seq, 0, et, 1);
		return 0;
	}
	case MT_SET_EXTRANONCE_PREFIX:
		cs_log("pool changed the extranonce prefix; reconnecting cgminer");
		return -1;
	case MT_CLOSE_CHANNEL:
		cs_log("pool closed the channel");
		return -1;
	case MT_RECONNECT:
		cs_log("pool asked to reconnect");
		return -1;
	default:
		return 0;
	}
}

static int handle_down(struct sv2 *s, const char *line)
{
	struct cs_v1req q;
	char out[512];
	if (cs_v1_parse(line, &q) < 0) {
		cs_log("unparsable line from cgminer");
		return 0;
	}
	int rc = 0;
	if (q.is_response || !q.method[0]) {
		/* reply to something we sent (we send none that expect replies) */
	} else if (!strcmp(q.method, "mining.subscribe")) {
		char en1[2 * 64 + 1];
		uint8_t full[64];
		memcpy(full, s->en_prefix, s->en_prefix_len);
		memset(full + s->en_prefix_len, 0, s->en_pad);
		cs_hex(full, s->en_prefix_len + s->en_pad, en1);
		snprintf(out, sizeof out,
			 "{\"id\":%s,\"result\":[[[\"mining.set_difficulty\",\"cs1\"],[\"mining.notify\",\"cs1\"]],\"%s\",%u],\"error\":null}",
			 q.id, en1, s->en2_v1);
		rc = dsend(s, out);
		s->subscribed = 1;
	} else if (!strcmp(q.method, "mining.authorize")) {
		snprintf(out, sizeof out, "{\"id\":%s,\"result\":true,\"error\":null}", q.id);
		rc = dsend(s, out);
		s->authorized = 1;
		if (!rc)
			rc = send_difficulty(s);
		if (!rc && s->have_prev) {
			struct job *j = job_find(s, s->prev_job);
			if (j)
				rc = send_notify(s, j, 1);
		}
	} else if (!strcmp(q.method, "mining.submit")) {
		if (q.nparams < 5) {
			snprintf(out, sizeof out, "{\"id\":%s,\"result\":false,\"error\":[20,\"bad submit\",null]}", q.id);
			rc = dsend(s, out);
			goto done;
		}
		uint32_t jid = (uint32_t)strtoul(q.params[1], NULL, 16);
		struct job *j = job_find(s, jid);
		uint8_t en2[32];
		int en2l = cs_unhex(q.params[2], en2, sizeof en2);
		if (!j || en2l != (int)s->en2_v1) {
			snprintf(out, sizeof out, "{\"id\":%s,\"result\":false,\"error\":[21,\"%s\",null]}",
				 q.id, j ? "bad extranonce2" : "stale job");
			rc = dsend(s, out);
			goto done;
		}
		uint32_t ntime = (uint32_t)strtoul(q.params[3], NULL, 16);
		uint32_t nonce = (uint32_t)strtoul(q.params[4], NULL, 16);
		uint32_t version = j->version;
		if (q.nparams >= 6 && j->vr_allowed) {
			uint32_t vb = (uint32_t)strtoul(q.params[5], NULL, 16);
			version = (j->version & ~0x1fffe000u) | (vb & 0x1fffe000u);
		}
		struct wbuf w = { .n = 0 };
		w_u32(&w, s->channel);
		w_u32(&w, ++s->seq);
		w_u32(&w, j->id);
		w_u32(&w, nonce);
		w_u32(&w, ntime);
		w_u32(&w, version);
		w_u8(&w, (uint8_t)(s->en_pad + (unsigned)en2l));
		for (unsigned k = 0; k < s->en_pad; k++)
			w_u8(&w, 0);
		w_bytes(&w, en2, (size_t)en2l);
		if (send_msg(&s->up, CHANNEL_BIT, MT_SUBMIT_SHARES_EXTENDED, w.b, w.n) < 0)
			return -1;
		if (s->npend == 64)
			ack_pending(s, s->pend[0].seq, 1, NULL, 1);
		struct pending *pd = &s->pend[s->npend++];
		pd->seq = s->seq;
		strncpy(pd->id, q.id, sizeof pd->id - 1);
		pd->id[sizeof pd->id - 1] = 0;
		pd->t = time(NULL);
	} else if (!strcmp(q.method, "mining.extranonce.subscribe")) {
		snprintf(out, sizeof out, "{\"id\":%s,\"result\":false,\"error\":null}", q.id);
		rc = dsend(s, out);
	} else if (!strcmp(q.method, "mining.configure")) {
		snprintf(out, sizeof out, "{\"id\":%s,\"result\":{\"version-rolling\":false},\"error\":null}", q.id);
		rc = dsend(s, out);
	} else if (!strcmp(q.method, "mining.suggest_difficulty")) {
		snprintf(out, sizeof out, "{\"id\":%s,\"result\":true,\"error\":null}", q.id);
		rc = dsend(s, out);
	} else {
		snprintf(out, sizeof out, "{\"id\":%s,\"result\":null,\"error\":[20,\"unsupported\",null]}", q.id);
		rc = dsend(s, out);
	}
done:
	cs_v1_free(&q);
	return rc;
}

static int setup_upstream(struct sv2 *s, char *err, size_t errlen)
{
	uint8_t auth[32];
	int br = cs_b58check_authority(g_opt.authority ? g_opt.authority : "", auth);
	if (br) {
		snprintf(err, errlen, "authority key is not a valid Stratum V2 key (base58check)");
		return -1;
	}
	int fd = cs_connect(g_opt.up_host, g_opt.up_port, 10000, err, errlen);
	if (fd < 0)
		return -2; /* pool unreachable */
	s->up.fd = fd;
	if (noise_handshake(fd, &s->up.ns, auth, err, errlen) < 0)
		return -1;

	struct wbuf w = { .n = 0 };
	w_u8(&w, 0);           /* mining protocol */
	w_u16(&w, 2);
	w_u16(&w, 2);
	w_u32(&w, 0);          /* flags: extended jobs ok, no version rolling required */
	w_str(&w, g_opt.up_host);
	w_u16(&w, (uint16_t)g_opt.up_port);
	w_str(&w, "Costean OS");
	w_str(&w, "VolcMiner D1 Mini Pre");
	w_str(&w, CS_VERSION);
	w_str(&w, "");
	if (send_msg(&s->up, 0, MT_SETUP_CONNECTION, w.b, w.n) < 0) {
		snprintf(err, errlen, "send SetupConnection failed");
		return -1;
	}
	uint16_t ext;
	uint8_t type;
	uint8_t *pl;
	size_t len;
	if (recv_msg(&s->up, &ext, &type, &pl, &len, 15000) != 1) {
		snprintf(err, errlen, "no SetupConnection reply");
		return -1;
	}
	if (type != MT_SETUP_CONNECTION_SUCCESS) {
		snprintf(err, errlen, "pool refused SetupConnection (type 0x%02x)", type);
		free(pl);
		return -1;
	}
	free(pl);

	w.n = 0;
	w_u32(&w, 1);
	w_str(&w, g_opt.user ? g_opt.user : "");
	float hr = (float)(g_opt.hashrate > 0 ? g_opt.hashrate : 2.2e9);
	uint8_t hb[4];
	memcpy(hb, &hr, 4); /* little-endian on ARM and x86 */
	w_bytes(&w, hb, 4);
	uint8_t maxt[32];
	memset(maxt, 0xff, 32);
	w_bytes(&w, maxt, 32);
	w_u16(&w, 4);
	if (send_msg(&s->up, 0, MT_OPEN_EXTENDED_MINING_CHANNEL, w.b, w.n) < 0) {
		snprintf(err, errlen, "send OpenExtendedMiningChannel failed");
		return -1;
	}
	for (;;) {
		if (recv_msg(&s->up, &ext, &type, &pl, &len, 15000) != 1) {
			snprintf(err, errlen, "no OpenExtendedMiningChannel reply");
			return -1;
		}
		if (type == MT_OPEN_EXTENDED_MINING_CHANNEL_SUCCESS)
			break;
		if (type == MT_OPEN_MINING_CHANNEL_ERROR) {
			struct rbuf r = { pl, len, 0, 0 };
			r_u32(&r);
			uint8_t el = r_u8(&r);
			const uint8_t *e = r_take(&r, el);
			snprintf(err, errlen, "pool refused the channel: %.*s", e ? (int)el : 0, e ? (const char *)e : "");
			free(pl);
			return -1;
		}
		free(pl); /* ignore anything else before the channel opens */
	}
	struct rbuf r = { pl, len, 0, 0 };
	r_u32(&r);
	s->channel = r_u32(&r);
	const uint8_t *t = r_take(&r, 32);
	if (t)
		memcpy(s->target, t, 32);
	s->en_size = r_u16(&r);
	s->en_prefix_len = r_u8(&r);
	const uint8_t *pfx = r_take(&r, s->en_prefix_len);
	if (r.bad || s->en_prefix_len > 32 || s->en_size > 32 || s->en_size < 2) {
		free(pl);
		snprintf(err, errlen, "bad OpenExtendedMiningChannel.Success");
		return -1;
	}
	memcpy(s->en_prefix, pfx, s->en_prefix_len);
	free(pl);
	/* cgminer rolls at most 8 bytes of extranonce2; pad the rest with zeros */
	s->en2_v1 = s->en_size > 8 ? 8 : s->en_size;
	s->en_pad = s->en_size - s->en2_v1;
	return 0;
}

int cs_sv2_session(int dfd)
{
	char err[256];
	int rc = 0;
	struct sv2 *s = calloc(1, sizeof *s);
	if (!s) {
		close(dfd);
		return 1;
	}
	s->dfd = dfd;
	s->up.fd = -1;
	if (!g_ctx)
		g_ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
	{
		uint8_t seed[32];
		cs_random(seed, 32);
		if (!secp256k1_context_randomize(g_ctx, seed))
			cs_log("context randomize failed");
	}
	int su = setup_upstream(s, err, sizeof err);
	if (su < 0) {
		cs_log("upstream %s:%d %s", g_opt.up_host, g_opt.up_port, err);
		cs_status(su == -2 ? "upstream_down" : "upstream_error", err);
		rc = 1;
		goto out;
	}
	{
		char info[160];
		snprintf(info, sizeof info, "sv2 channel %u extranonce %u+%u", s->channel, (unsigned)s->en_prefix_len, s->en_size);
		cs_log("upstream %s:%d connected (%s)", g_opt.up_host, g_opt.up_port, info);
		cs_status("connected", info);
	}
	cs_set_nonblock(dfd, 1);
	cs_set_nonblock(s->up.fd, 1);
	for (;;) {
		/* process any complete upstream frames first */
		for (;;) {
			uint16_t ext;
			uint8_t type;
			uint8_t *pl;
			size_t len;
			int r = take_msg(&s->up, &ext, &type, &pl, &len);
			if (r == 0)
				break;
			if (r < 0) {
				cs_log("upstream decrypt/frame error");
				cs_status("upstream_error", "frame error");
				goto out;
			}
			int h = handle_up(s, ext, type, pl, len);
			free(pl);
			if (h < 0)
				goto out;
		}
		/* expire acks: SV2 pools may batch success replies */
		time_t now = time(NULL);
		while (s->npend && now - s->pend[0].t > 120)
			ack_pending(s, s->pend[0].seq, 1, NULL, 1);

		struct pollfd p[2] = { { .fd = dfd, .events = POLLIN }, { .fd = s->up.fd, .events = POLLIN } };
		int pr = poll(p, 2, 1000);
		if (pr < 0 && errno != EINTR)
			break;
		if (pr <= 0)
			continue;
		if (p[1].revents & (POLLIN | POLLHUP | POLLERR)) {
			int r = fill_in(&s->up);
			if (r == 0 || r < 0) {
				cs_log("pool closed the connection");
				cs_status("upstream_closed", "pool closed the connection");
				break;
			}
		}
		if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
			int r = cs_lb_fill(&s->lb, dfd);
			if (r == 0 || r == -1) {
				cs_log("cgminer closed the connection");
				break;
			}
			char *line;
			while ((line = cs_lb_line(&s->lb))) {
				int h = handle_down(s, line);
				free(line);
				if (h < 0)
					goto out;
			}
		}
	}
out:
	for (int i = 0; i < NJOBS; i++)
		job_free(&s->jobs[i]);
	if (s->up.fd >= 0)
		close(s->up.fd);
	free(s->up.in);
	cs_lb_free(&s->lb);
	close(dfd);
	free(s);
	return rc;
}

/* Spec test vector for the authority key encoding (section 4.7.1). */
int cs_sv2_selftest(void)
{
	static const uint8_t want[32] = { 118, 99, 112, 0, 151, 156, 28, 17, 175, 12, 48, 11, 205, 140, 127, 228,
					  134, 16, 252, 233, 185, 193, 30, 61, 174, 227, 90, 224, 176, 138, 116, 85 };
	uint8_t got[32];
	int r = cs_b58check_authority("9bXiEd8boQVhq7WddEcERUL5tyyJVFYdU8th3HfbNXK3Yw6GRXh", got);
	if (r || memcmp(got, want, 32)) {
		printf("b58 test vector: FAIL (%d)\n", r);
		return 1;
	}
	printf("b58 test vector: ok\n");
	return 0;
}
