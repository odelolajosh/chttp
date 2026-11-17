#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "http.h"
#include "http_internal.h"

http_request *http_request_new(void)
{
	return calloc(1, sizeof(http_request));
}

void http_request_reset(http_request *req)
{
	req->method = HTTP_METHOD_UNKNOWN;
	req->method_raw = (http_slice){0};
	req->target = (http_slice){0};
	req->version = (http_slice){0};
	req->headers.count = 0;
	req->body = (http_slice){0};
}

void http_request_free(http_request *req)
{
	free(req);
}

http_parse_status http_request_parse(http_request *req, const uint8_t *buf, size_t buflen, size_t *consumed)
{
	size_t pos = 0;
	http_parse_status st;

	*consumed = 0;
	http_request_reset(req);

	const uint8_t *end = memmem(buf, buflen, "\r\n\r\n", 4);
	if (!end)
		return buflen > HTTP_MAX_HEADER_BYTES ? HTTP_PARSE_TOO_LARGE : HTTP_PARSE_INCOMPLETE;

	size_t hdr_len = (size_t)(end - buf) + 4;
	if (hdr_len > HTTP_MAX_HEADER_BYTES)
		return HTTP_PARSE_TOO_LARGE;

	/* These only see complete data, so they return OK or ERROR. */
	st = http_request_startline(req, buf, hdr_len, &pos);
	if (st != HTTP_PARSE_OK)
		return st;

	st = http_header_parse(&req->headers, buf, hdr_len, &pos);
	if (st != HTTP_PARSE_OK)
		return st;

	/* The body can still be partial, so this gets the full len. */
	st = http_body_parse(req, buf, buflen, &pos);
	if (st != HTTP_PARSE_OK)
		return st;

	*consumed = pos;
	return HTTP_PARSE_OK;
}
