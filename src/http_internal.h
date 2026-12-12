#ifndef HTTP_INTERNALS_H
#define HTTP_INTERNALS_H

#include <ctype.h>
#include <stdint.h>
#include "http.h"

// io
#define HTTP_WRITER_BUF_SIZE (1 << 10)

typedef struct http_writer {
	int fd;
	int failed;
	size_t used;
	uint8_t buf[HTTP_WRITER_BUF_SIZE];
} http_writer;

void http_writer_init(http_writer *w, int fd);
int http_write_all(int fd, const uint8_t *p, size_t len);
int http_writer_flush(http_writer *w);
void http_writer_put(http_writer *w, const void *src, size_t n);
void http_writer_puts(http_writer *w, const char *src);

// Headers
http_parse_status http_header_add(http_headers *h, http_slice name, http_slice value);
int http_header_remove(http_headers *h, const char *name);

// Enums
http_method http_method_from_slice(http_slice s);
http_method http_method_make(const uint8_t *buf, size_t buflen, size_t off, size_t len);
const char *http_status_reason(http_status s);

/* Read position over a complete message head: [p, end). */
typedef struct {
	const uint8_t *p;
	const uint8_t *end;
} http_cursor;

/* Body framed by connection close (responses only). See http_body_length. */
#define HTTP_BODY_UNTIL_CLOSE SIZE_MAX

/* Strict decimal: digits only, non-empty, no overflow. 1 on success. */
int parse_size_t(const http_slice s, size_t *ul);

/* "method SP target SP version": single spaces, method a token,
 * target non-empty, version exactly "HTTP/" DIGIT "." DIGIT. */
http_parse_status http_parse_request_line(http_slice line, http_slice *method,
                                          http_slice *target, http_slice *version);

/* "version SP 3DIGIT [SP reason]": status 100-599, reason may be empty. */
http_parse_status http_parse_status_line(http_slice line, http_slice *version,
                                         int *status, http_slice *reason);

/* "name:value": name a token directly followed by ':', value trimmed of
 * SP/HTAB at both ends and free of control characters except HTAB. */
http_parse_status http_parse_field_line(http_slice line, http_header *out);

/* Parse CRLF-terminated field lines from c, appending to h, up to and
 * including the empty line that ends the head; c->p is left after it. */
http_parse_status http_parse_fields(http_cursor *c, http_headers *h);

/* Split at the first '?'. query is empty if there is none. */
void http_split_target(http_slice target, http_slice *path, http_slice *query);

/* Body length from the framing headers. Requests without Content-Length
 * have no body (0); responses without it get HTTP_BODY_UNTIL_CLOSE.
 * Status-code and HEAD rules are the caller's job (http_response_parse). */
http_parse_status http_body_length(const http_headers *h, int is_request, size_t *len);

// Utilities
int ascii_tolower(int c);

// Slices
int http_slice_make(http_slice *out, const uint8_t *buf, size_t buflen, size_t off, size_t len);
http_slice http_slice_from_str(const char *s);
char *http_slice_to_str(const http_slice s);
int split_at(http_slice s, uint8_t ch, http_slice *before, http_slice *after);
int split_at_last(http_slice s, uint8_t ch, http_slice *before, http_slice *after);
int http_slice_find_index(http_slice s, char ch);

// RFC helpers
int is_ows(uint8_t c);
http_slice trim_ows(http_slice s);
int is_token(http_slice s);
int is_field_value(http_slice s);
int is_target(http_slice s);

// mux definitions
typedef struct http_mux_route {
	char *method;
	char *path;
	int subtree;
	http_handler_fn fn;
	void *ctx;
} http_mux_route;

int http_mux_match(const http_mux *m, http_slice method, http_slice path, const http_mux_route **out, char *allow, size_t allow_size);

#endif
