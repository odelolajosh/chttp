#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "http_internal.h"

typedef int (*http_slice_cmp_fn)(uint8_t a, uint8_t b);

static int eq(uint8_t a, uint8_t b) { return a == b; }

static int eq_ci(uint8_t a, uint8_t b)
{
	return eq(ascii_tolower(a), ascii_tolower(b));
}

static int slice_eq_str(http_slice s, const char *lit, http_slice_cmp_fn fn)
{
	size_t n = strlen(lit);

	if (s.len != n)
		return 0;

	for (size_t i = 0; i < n; i++)
		if (!fn(s.p[i], (unsigned char) lit[i]))
			return 0;

	return 1;
}

static int slice_eq(http_slice s, http_slice t, http_slice_cmp_fn fn)
{
	size_t n = s.len;

	if (s.len != t.len)
		return 0;

	for (size_t i = 0; i < n; i++)
		if (!fn(s.p[i], t.p[i]))
			return 0;

	return 1;
}

int http_slice_make(http_slice *out, const uint8_t *buf, size_t buflen, size_t off, size_t len)
{
	if (off > buflen || len > buflen - off)
		return 0;

	*out = (http_slice){ buf + off, len };
	return 1;
}

/* ---- Public API (chttp.h) ---------------------------------------------- */

int http_slice_eq_str(http_slice s, const char *lit)
{
	return slice_eq_str(s, lit, eq);
}

int http_slice_eq_str_ci(http_slice s, const char *lit)
{
	return slice_eq_str(s, lit, eq_ci);
}

int http_slice_eq(http_slice s, http_slice t)
{
	return slice_eq(s, t, eq);
}

int http_slice_eq_ci(http_slice s, http_slice t)
{
	return slice_eq(s, t, eq_ci);
}

char *http_slice_dup(http_slice s)
{
	char *str = malloc(s.len + 1);
	if (!str) return NULL;

	if (s.len > 0)
		memcpy(str, s.p, s.len);

	str[s.len] = '\0';
	return str;
}
