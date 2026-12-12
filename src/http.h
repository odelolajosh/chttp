#ifndef HTTP_H
#define HTTP_H

/*
 * Internal engine types. NOT part of the public API (see include/chttp.h).
 * Shared types (http_slice, opaque http_headers / http_response) come from
 * chttp.h; their full definitions live here.
 */

#include <stdint.h>
#include <ctype.h>
#include <sys/types.h>
#include "chttp.h"

#define HTTP_MAX_HEADER_BYTES 8192
#define HTTP_MAX_REQUEST_BODY (1u << 20)

typedef enum {
	HTTP_METHOD_GET,
	HTTP_METHOD_HEAD,
	HTTP_METHOD_POST,
	HTTP_METHOD_PUT,
	HTTP_METHOD_PATCH,
	HTTP_METHOD_DELETE,
	HTTP_METHOD_UNKNOWN
} http_method;

typedef enum {
	HTTP_STATUS_OK                    = 200,
	HTTP_STATUS_CREATED               = 201,
	HTTP_STATUS_BAD_REQUEST           = 400,
	HTTP_STATUS_NOT_FOUND             = 404,
	HTTP_STATUS_METHOD_NOT_ALLOWED		= 405,
	HTTP_STATUS_PAYLOAD_TOO_LARGE     = 413,
	HTTP_STATUS_HEADERS_TOO_LARGE     = 431,
	HTTP_STATUS_INTERNAL_ERROR        = 500,
	HTTP_STATUS_NOT_IMPLEMENTED       = 501,
	HTTP_STATUS_VERSION_NOT_SUPPORTED = 505,
} http_status;

typedef enum {
	HTTP_PARSE_OK                =  0,  /* full message parsed */
	HTTP_PARSE_INCOMPLETE        =  1,  /* need more bytes from the socket */
	HTTP_PARSE_ERROR             = -1,  /* malformed -> 400 */
	HTTP_PARSE_HEADERS_TOO_LARGE = -2,  /* head or header count over limit -> 431 */
	HTTP_PARSE_BODY_TOO_LARGE    = -3,  /* Content-Length over limit -> 413 */
	HTTP_PARSE_UNSUPPORTED       = -4,  /* e.g. Transfer-Encoding -> 501 */
} http_parse_status;

typedef struct {
	http_slice name;
	http_slice value;
} http_header;

#define HTTP_MAX_HEADERS 64

struct http_headers {
	http_header items[HTTP_MAX_HEADERS];
	size_t count;
};

/* A parsed request: the public view plus the storage it points into.
 * After a successful parse, pub.headers == &headers. Handlers get &pub. */
typedef struct {
	http_request pub;
	http_headers headers;
} http_parsed_request;

http_parsed_request *http_request_new(void);
void http_request_free(http_parsed_request *request);
void http_request_reset(http_parsed_request *req);

/*
 * Parse one request from the start of buf (SPEC.md 5.4).
 *
 * Returns OK when a complete request (head + body) is in buf; *consumed
 * is then its length, and any bytes after it belong to the next request.
 * On any other status, *consumed is 0. Resets req before parsing, so a
 * req can be reused. All slices point into buf (zero-copy).
 */
http_parse_status http_request_parse(
	http_parsed_request *req, const uint8_t *buf, size_t len, size_t *consumed);

/* A parsed response, for the client: the public view plus storage.
 * After a successful parse, pub.headers == &headers. */
typedef struct {
	http_client_response pub;
	http_slice version;
	http_headers headers;
} http_parsed_response;

/*
 * Parse one response from the start of buf (SPEC.md 6.3).
 *
 * at_eof:       the server has closed the connection; no more bytes will
 *               come. Needed for bodies framed by connection close, and
 *               turns a truncated message into ERROR instead of INCOMPLETE.
 * head_request: the request was HEAD, so the response has no body even if
 *               it has Content-Length.
 *
 * *consumed and slice lifetimes are as for http_request_parse.
 */
http_parse_status http_response_parse(
	http_parsed_response *res, const uint8_t *buf, size_t len,
	int at_eof, int head_request, size_t *consumed);

#define HTTP_RESPONSE_HDR_BYTES 4096
#define HTTP_MAX_RESPONSE_BODY (8u << 20)  /* 8 MiB */

struct http_response {
	int status;
	http_headers headers;
	http_slice body;

	int write_err;
	uint8_t header_store[HTTP_RESPONSE_HDR_BYTES];
	size_t header_used;
	uint8_t *body_buf;
	size_t body_cap;
	int omit_body;
};

/* set_status and set_header are declared in chttp.h. */
http_response *http_response_new(void);
void http_response_free(http_response *w);
void http_response_reset(http_response *w);
int http_response_set_body(http_response *res, const uint8_t *message, size_t len);
int http_response_send(http_response *res, int fd);

#endif
