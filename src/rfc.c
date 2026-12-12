#include "http_internal.h"

// OWS from RFC 5234: OWS is either whitespace or a horizontal tab
int is_ows(uint8_t c)
{
	return c == ' ' || c == '\t';
}

http_slice trim_ows(http_slice s)
{
	while (s.len > 0 && is_ows(s.p[0]))
	{
		s.p++;
		s.len--;
	}

	while (s.len > 0 && is_ows(s.p[s.len - 1]))
	{
		s.len--;
	}

	return s;
}

/* tchar from RFC 9110 Section 5.6.2: any VCHAR except delimiters. */
static int is_tchar(uint8_t c)
{
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	    (c >= '0' && c <= '9'))
		return 1;

	switch (c) {
	case '!': case '#': case '$': case '%': case '&': case '\'':
	case '*': case '+': case '-': case '.': case '^': case '_':
	case '`': case '|': case '~':
		return 1;
	default:
		return 0;
	}
}

/* token = 1*tchar */
int is_token(http_slice s)
{
	size_t i;

	if (s.len == 0)
		return 0;

	for (i = 0; i < s.len; i++) {
		if (!is_tchar(s.p[i]))
			return 0;
	}
	return 1;
}

static int is_field_vchar(uint8_t c)
{
	return (c >= 0x21 && c <= 0x7E) || c >= 0x80;
}

/* field-value after OWS trimming; empty is valid. */
int is_field_value(http_slice s)
{
	size_t i;

	for (i = 0; i < s.len; i++) {
		uint8_t c = s.p[i];

		if (!is_field_vchar(c) && c != ' ' && c != '\t')
			return 0;
	}
	return 1;
}

/* request-target: non-empty, visible ASCII only (RFC 9112 3.2). Rejects
 * control characters, DEL, and non-ASCII, which must be percent-encoded.
 * SP can't appear here: the caller split on it. */
int is_target(http_slice s)
{
	if (s.len == 0)
		return 0;

	for (size_t i = 0; i < s.len; i++)
	{
		if (s.p[i] <= 0x20 || s.p[i] >= 0x7F)
			return 0;
	}

	return 1;
}
