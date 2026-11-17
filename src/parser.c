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

/////////////
// Utility
//////////////

static size_t crlf_len(const uint8_t *message, size_t msglen, size_t pos)
{
	// not supporting bare LF
	// if (pos < msglen && message[pos] == '\n')
	// 	return 1;

	if (pos + 1 < msglen && message[pos] == '\r' && message[pos + 1] == '\n')
		return 2;

	return 0;
}

static int is_ows(uint8_t ch)
{
	return ch == ' ' || ch == '\t';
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

size_t gettoken(const uint8_t *message, size_t msglen, size_t *pos, int *eol)
{
	size_t p = *pos;
	*eol = 0;

	// skip whitespace characters
	while (p < msglen && isspace(message[p]))
		p++;

	// move pos to the start of the token
	*pos = p;

	while (p < msglen && message[p] != '\0' && !is_ows(message[p]))
	{
		if ((*eol = crlf_len(message, msglen, p)) > 0)
			break;

		if (message[p] == '\r')
			break; // bare CR ends the token

		p++;
	}

	return p - *pos;
}

/////////////
// Headers
//////////////

// Parse a single header field line
http_parse_status http_headerline(http_header *h, const uint8_t *message, size_t msglen, size_t *pos)
{
	size_t j = *pos;
	size_t name_start = j, name_end;
	size_t val_start, val_end;
	size_t eol;

	while (j < msglen && message[j] != ':')
	{
		if (message[j] == '\0' || isspace(message[j]))
			return HTTP_PARSE_ERROR;
		j++;
	}

	if (j >= msglen || j == name_start)
		return HTTP_PARSE_ERROR; // catch no colon or empty headers

	name_end = j++;

	while (j < msglen && is_ows(message[j]))
			j++;

	val_start = j;

	while (1)
	{
		if (j >= msglen)
			return HTTP_PARSE_ERROR;

		if ((eol = crlf_len(message, msglen, j)) > 0)
			break;

		if (message[j] == '\r' || message[j] == '\n' || message[j] == '\0')
			return HTTP_PARSE_ERROR; // bare CR, bare LF, or NULL

		j++;
	}

	val_end = j;
	while (val_end > val_start && is_ows(message[val_end - 1]))
		val_end--;

	*h = (http_header) {0};
	if (!http_slice_make(&h->name, message, msglen, name_start, name_end - name_start) ||
	    !http_slice_make(&h->value, message, msglen, val_start, val_end - val_start))
		return HTTP_PARSE_ERROR;

	*pos = j + eol;
	return HTTP_PARSE_OK;
}

http_parse_status http_header_parse(http_headers *h, const uint8_t *message, size_t msglen, size_t *pos)
{
	http_header hdr = {0};
	size_t eol;

	while (1)
	{
		if (*pos >= msglen || message[*pos] == '\0')
			return HTTP_PARSE_ERROR;

		if ((eol = crlf_len(message, msglen, *pos)) > 0)
		{
			*pos += eol;
			return HTTP_PARSE_OK;
		}

		if (http_headerline(&hdr, message, msglen, pos) != HTTP_PARSE_OK)
			return HTTP_PARSE_ERROR;

		if (http_headers_add(h, hdr.name, hdr.value) != HTTP_PARSE_OK)
			return HTTP_PARSE_ERROR;
	}

	return HTTP_PARSE_ERROR;
}

/////////////
// Start line
//////////////

http_parse_status http_request_startline(http_request *req, const uint8_t *message, size_t msglen, size_t *pos)
{
	size_t n, p = *pos;
	int eol;

	size_t m_start, m_end;
	size_t t_start, t_end;
	size_t v_start, v_end;

	req->method = 0;
	req->target = (http_slice) {0};
	req->version = (http_slice) {0};

	if ((n = gettoken(message, msglen, &p, &eol)) > 0)
	{
		m_start = p;
		m_end = p + n;
	}

	if (eol) return HTTP_PARSE_ERROR;
	p = m_end + eol;

	if ((n = gettoken(message, msglen, &p, &eol)) > 0)
	{
		t_start = p;
		t_end = p + n;
	}

	if (eol) return HTTP_PARSE_ERROR;
	p = t_end + eol;

	if ((n = gettoken(message, msglen, &p, &eol)) > 0)
	{
		v_start = p;
		v_end = p + n;
	}

	if (!eol) return HTTP_PARSE_ERROR;
	p = v_end + eol;

	req->method = http_method_make(message, msglen, m_start, m_end - m_start);
	http_slice_make(&req->target, message, msglen, t_start, t_end - t_start);
	http_slice_make(&req->version, message, msglen, v_start, v_end - v_start);

	if (!req->target.len || !req->version.len)
	{
		return HTTP_PARSE_ERROR;
	}

	*pos = p;
	return HTTP_PARSE_OK;
}

/////////////
// Body
//////////////

http_parse_status http_body_parse(http_request *req, const uint8_t *message, size_t msglen, size_t *pos)
{
	size_t clen = 0;

	/* Chunked encoding isn't handled yet; respond 501 for now. */
	if (http_headers_get(&req->headers, "Transfer-Encoding"))
		return HTTP_PARSE_ERROR;

	const http_slice *cl = http_headers_get(&req->headers, "Content-Length");
	if (cl && !parse_size_t(*cl, &clen))
		return HTTP_PARSE_ERROR;

	if (clen > HTTP_MAX_BODY_BYTES)
		return HTTP_PARSE_TOO_LARGE;

	if (msglen - *pos < clen)
		return HTTP_PARSE_INCOMPLETE;

	req->body.p = message + *pos;
	req->body.len = clen;
	*pos += clen;
	return HTTP_PARSE_OK;
}
