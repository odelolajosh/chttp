#ifndef HTTP_INTERNALS_H
#define HTTP_INTERNALS_H

#include <ctype.h>
#include <stdint.h>
#include "http.h"

// Headers
http_parse_status http_headers_add(http_headers *h, http_slice name, http_slice value);
const http_slice *http_headers_next(const http_headers *h, const char *name, size_t *iter);
const http_slice *http_headers_get(const http_headers *h, const char *name);

// Enums
http_method http_method_from_slice(http_slice s);
http_method http_method_make(const uint8_t *buf, size_t buflen, size_t off, size_t len);
const char *http_status_reason(http_status s);

// Parser
int parse_size_t(const http_slice s, size_t *ul);
size_t gettoken(const uint8_t *message, size_t msglen, size_t *pos, int *eol);
http_parse_status http_headerline(http_header *h, const uint8_t *message, size_t msglen, size_t *pos);
http_parse_status http_header_parse(http_headers *headers, const uint8_t *message, size_t msglen, size_t *pos);
http_parse_status http_request_startline(http_request *req, const uint8_t *message, size_t msglen, size_t *pos);
http_parse_status http_body_parse(http_request *req, const uint8_t *message, size_t msglen, size_t *pos);

// Utilities
uint8_t *uint8_tdup(const uint8_t *src, size_t len);
int ascii_tolower(int c);

// Slices
int http_slice_eq_ci(http_slice s, const char *lit);
int http_slice_make(http_slice *out, const uint8_t *buf, size_t buflen, size_t off, size_t len);

#endif
