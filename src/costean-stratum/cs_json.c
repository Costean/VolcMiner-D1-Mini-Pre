/* Minimal JSON reader for Stratum V1 requests from cgminer.
 * Only the top-level "id", "method", "params" (and presence of
 * "result") are extracted. Author: Costean OS. */
#include "cs.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char *ws(const char *p)
{
	while (*p && isspace((unsigned char)*p))
		p++;
	return p;
}

/* Skip one JSON value; returns pointer after it or NULL. */
static const char *skip_value(const char *p)
{
	p = ws(p);
	if (*p == '"') {
		p++;
		while (*p && *p != '"') {
			if (*p == '\\' && p[1])
				p++;
			p++;
		}
		return *p == '"' ? p + 1 : NULL;
	}
	if (*p == '{' || *p == '[') {
		char open = *p, close = (*p == '{') ? '}' : ']';
		int depth = 0;
		(void)open;
		while (*p) {
			if (*p == '"') {
				p = skip_value(p);
				if (!p)
					return NULL;
				continue;
			}
			if (*p == '{' || *p == '[')
				depth++;
			else if (*p == '}' || *p == ']') {
				depth--;
				if (depth == 0)
					return (*p == close) ? p + 1 : NULL;
			}
			p++;
		}
		return NULL;
	}
	const char *s = p;
	while (*p && *p != ',' && *p != '}' && *p != ']' && !isspace((unsigned char)*p))
		p++;
	return p > s ? p : NULL;
}

/* Copy a value: strings are unescaped (simple escapes only), others raw. */
static char *dup_value(const char *s, const char *e)
{
	if (*s == '"') {
		s++;
		e--; /* drop quotes */
		char *out = malloc((size_t)(e - s) + 1), *o = out;
		if (!out)
			return NULL;
		while (s < e) {
			if (*s == '\\' && s + 1 < e) {
				s++;
				switch (*s) {
				case 'n': *o++ = '\n'; break;
				case 't': *o++ = '\t'; break;
				case 'r': *o++ = '\r'; break;
				default: *o++ = *s; break;
				}
				s++;
				continue;
			}
			*o++ = *s++;
		}
		*o = 0;
		return out;
	}
	char *out = malloc((size_t)(e - s) + 1);
	if (!out)
		return NULL;
	memcpy(out, s, (size_t)(e - s));
	out[e - s] = 0;
	return out;
}

int cs_v1_parse(const char *line, struct cs_v1req *r)
{
	memset(r, 0, sizeof *r);
	strcpy(r->id, "null");
	const char *p = ws(line);
	if (*p != '{')
		return -1;
	p++;
	for (;;) {
		p = ws(p);
		if (*p == '}')
			return 0;
		if (*p != '"')
			return -1;
		const char *ke = skip_value(p);
		if (!ke)
			return -1;
		char key[32] = { 0 };
		size_t kl = (size_t)(ke - p - 2);
		if (kl < sizeof key)
			memcpy(key, p + 1, kl);
		p = ws(ke);
		if (*p != ':')
			return -1;
		p = ws(p + 1);
		const char *ve = skip_value(p);
		if (!ve)
			return -1;
		if (!strcmp(key, "id")) {
			size_t l = (size_t)(ve - p);
			if (l >= sizeof r->id)
				return -1;
			memcpy(r->id, p, l);
			r->id[l] = 0;
		} else if (!strcmp(key, "method")) {
			char *m = dup_value(p, ve);
			if (m) {
				strncpy(r->method, m, sizeof r->method - 1);
				free(m);
			}
		} else if (!strcmp(key, "result")) {
			r->is_response = 1;
		} else if (!strcmp(key, "params") && *p == '[') {
			const char *q = ws(p + 1);
			while (*q && *q != ']') {
				const char *qe = skip_value(q);
				if (!qe)
					return -1;
				if (r->nparams < CS_MAXPARAMS)
					r->params[r->nparams++] = dup_value(q, qe);
				q = ws(qe);
				if (*q == ',')
					q = ws(q + 1);
			}
		}
		p = ws(ve);
		if (*p == ',') {
			p++;
			continue;
		}
		if (*p == '}')
			return 0;
		return -1;
	}
}

void cs_v1_free(struct cs_v1req *r)
{
	for (int i = 0; i < r->nparams; i++)
		free(r->params[i]);
	r->nparams = 0;
}
