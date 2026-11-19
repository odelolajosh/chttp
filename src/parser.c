#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include "http.h"
#include "http_internal.h"

static int next_line(http_cursor *c, http_slice *line)
{
	const uint8_t *p = c->p;

	for (; p < c->end - 1; p++)
	{
		if (p[0] == '\r' && p[1] == '\n')
		{
			*line = (http_slice){ c->p, p - c->p };
			c->p = p + 2;
			return 1;
		}
	}

	return 0;
}

static int split_at(http_slice s, uint8_t ch, http_slice *before, http_slice *after)
{
	for (size_t i = 0; i < s.len; i++)
	{
		if (s.p[i] == ch)
		{
			*before = (http_slice) { s.p, i };
			*after = (http_slice) { s.p + i + 1, s.len - i - 1 };
			return 1;
		}
	}

	return 0;
}

// OWS from RFC 5234: OWS is either whitespace or a horizontal tab
static int is_ows(uint8_t c)
{
	return c == ' ' || c == '\t';
}

static http_slice trim_ows(http_slice s)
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
static int is_token(http_slice s)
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
static int is_field_value(http_slice s)
{
	size_t i;

	for (i = 0; i < s.len; i++) {
		uint8_t c = s.p[i];

		if (!is_field_vchar(c) && c != ' ' && c != '\t')
			return 0;
	}
	return 1;
}

#define HTTP_VERSION_PATTERN "HTTP/?.?"

static int is_http_version(http_slice s)
{
	if (s.len != strlen(HTTP_VERSION_PATTERN))
		return 0;

	for (size_t i = 0; i < s.len; i++)
	{
		uint8_t ch = s.p[i];
		if (HTTP_VERSION_PATTERN[i] == '?')
		{
			if (ch < '0' || ch > '9')
				return 0;
		}
		else if (HTTP_VERSION_PATTERN[i] != ch)
			return 0;
	}

	return 1;
}

/* request-target: non-empty, visible ASCII only (RFC 9112 3.2). Rejects
 * control characters, DEL, and non-ASCII, which must be percent-encoded.
 * SP can't appear here: the caller split on it. */
static int is_target(http_slice s)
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

int parse_size_t(const http_slice s, size_t *ul)
{
	size_t n = 0;

	if (s.len == 0)
		return 0;

	for (size_t i = 0; i < s.len; i++)
	{
		uint8_t ch = s.p[i];

		if (ch < '0' || ch > '9')
			return 0;

		size_t d = (size_t) (ch - '0');
		if (n > (SIZE_MAX - d) / 10)
			return 0;

		n = n * 10 + d;
	}

	*ul = n;
	return 1;
}

http_parse_status http_parse_request_line(http_slice line, http_slice *method, http_slice *target, http_slice *version)
{
	if (!split_at(line, ' ', method, &line) || !is_token(*method))
		return HTTP_PARSE_ERROR;

	if (!split_at(line, ' ', target, version))
		return HTTP_PARSE_ERROR;

	if (!is_target(*target))
		return HTTP_PARSE_ERROR;

	if (!is_http_version(*version))
		return HTTP_PARSE_ERROR;

	return HTTP_PARSE_OK;
}

http_parse_status http_parse_status_line(http_slice line, http_slice *version, int *status, http_slice *reason)
{
	if (!split_at(line, ' ', version, &line) || !is_http_version(*version))
		return HTTP_PARSE_ERROR;

	http_slice s;
	size_t st;

	/* No second SP ("HTTP/1.0 204"): the rest is the status, and the
	 * reason is empty. split_at doesn't write its outputs on failure. */
	if (!split_at(line, ' ', &s, reason))
	{
		s = line;
		*reason = (http_slice){0};
	}

	if (s.len != 3 || !parse_size_t(s, &st) || (st < 100 || st > 599))
		return HTTP_PARSE_ERROR;

	/* reason-phrase = *( HTAB / SP / VCHAR / obs-text ): the same bytes
	 * as a field value. Rejects control characters such as a bare CR. */
	if (!is_field_value(*reason))
		return HTTP_PARSE_ERROR;

	*status = (int)st;
	return HTTP_PARSE_OK;
}

http_parse_status http_parse_field_line(http_slice line, http_header *out)
{
	http_slice name, value;

	if (split_at(line, ':', &name, &value))
	{
		// RFC 9112: No whitespace is allowed before colon
		// This is enforced by is_token
		if (!is_token(name))
			return HTTP_PARSE_ERROR;

		value = trim_ows(value);

		if (!is_field_value(value))
			return HTTP_PARSE_ERROR;

		out->name = name;
		out->value = value;
		return HTTP_PARSE_OK;
	}

	return HTTP_PARSE_ERROR;
}

http_parse_status http_parse_fields(http_cursor *c, http_headers *h)
{
	http_slice line;

	while (next_line(c, &line))
	{
		http_header header;
		http_parse_status st;

		if (line.len == 0)
			return HTTP_PARSE_OK;

		if ((st = http_parse_field_line(line, &header)) != HTTP_PARSE_OK)
			return st;

		if ((st = http_header_add(h, header.name, header.value)) != HTTP_PARSE_OK)
			return st;
	}

	return HTTP_PARSE_ERROR;
}

void http_split_target(http_slice target, http_slice *path, http_slice *query)
{
	if (!split_at(target, '?', path, query))
	{
		*path = target;
		*query = (http_slice){0};
	}
}

http_parse_status http_body_length(const http_headers *h, int is_request, size_t *len)
{
	size_t clen = 0;
	const http_slice *cl, *s;
	size_t i = 0;
	int has_te = http_header_get(h, "Transfer-Encoding") != NULL;

	cl = http_header_next(h, "Content-Length", &i);

	/* Both framing headers in a request is the request-smuggling case
	 * (RFC 9112 6.1): reject it before reporting TE as unsupported. */
	if (has_te && cl && is_request)
		return HTTP_PARSE_ERROR;

	if (has_te)
		return HTTP_PARSE_UNSUPPORTED;

	/* No Content-Length: a request has no body; a response's body runs
	 * until the server closes. That is a length, not a status. */
	if (!cl)
	{
		*len = is_request ? 0 : HTTP_BODY_UNTIL_CLOSE;
		return HTTP_PARSE_OK;
	}

	/* Repeated Content-Length is fine only if every value is identical. */
	while ((s = http_header_next(h, "Content-Length", &i)))
	{
		if (!http_slice_eq(*cl, *s))
			return HTTP_PARSE_ERROR;
	}

	if (!parse_size_t(*cl, &clen))
		return HTTP_PARSE_ERROR;

	if (clen > (is_request ? HTTP_MAX_REQUEST_BODY : HTTP_MAX_RESPONSE_BODY))
		return HTTP_PARSE_BODY_TOO_LARGE;

	*len = clen;
	return HTTP_PARSE_OK;
}

http_parse_status http_request_parse(http_parsed_request *req, const uint8_t *buf, size_t len, size_t *consumed)
{
	http_slice line;
	size_t n, head_len;
	http_parse_status st;

	*consumed = 0;
	http_request_reset(req);

	const uint8_t *end = memmem(buf, len, "\r\n\r\n", 4);
	if (!end)
		return len > HTTP_MAX_HEADER_BYTES ? HTTP_PARSE_HEADERS_TOO_LARGE : HTTP_PARSE_INCOMPLETE;

	head_len = end - buf + 4;
	if (head_len > HTTP_MAX_HEADER_BYTES)
		return HTTP_PARSE_HEADERS_TOO_LARGE;

	http_cursor c = { buf, buf + head_len };

	if (!next_line(&c, &line))
		return HTTP_PARSE_ERROR;

	st = http_parse_request_line(line, &req->pub.method, &req->pub.target, &req->pub.version);
	if (st != HTTP_PARSE_OK)
		return st;

	http_split_target(req->pub.target, &req->pub.path, &req->pub.query);

	st = http_parse_fields(&c, &req->headers);
	if (st != HTTP_PARSE_OK)
		return st;

	st = http_body_length(&req->headers, 1, &n);
	if (st != HTTP_PARSE_OK)
		return st;

	if (len - head_len < n)
		return HTTP_PARSE_INCOMPLETE;

	req->pub.body = (http_slice){ c.p, n };
	*consumed = head_len + n;
	return HTTP_PARSE_OK;
}

http_parse_status http_response_parse(
	http_parsed_response *res, const uint8_t *buf, size_t len,
	int at_eof, int head_request, size_t *consumed)
{
	(void) res;
	(void) buf;
	(void) len;
	(void) at_eof;
	(void) head_request;
	(void) consumed;
	return HTTP_PARSE_OK;
}
