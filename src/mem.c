#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "http_internal.h"

int ascii_tolower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

int http_slice_eq_ci(http_slice s, const char *lit)
{
	size_t n = strlen(lit);

	if (s.len != n)
		return 0;
	for (size_t i = 0; i < n; i++)
		if (ascii_tolower(s.p[i]) != ascii_tolower((unsigned char)lit[i]))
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
