#ifndef HTTP_H
#define HTTP_H

#include <stdint.h>
#include <ctype.h>
#include <sys/types.h>

#define HTTP_MAX_HEADER_BYTES 8192
#define HTTP_MAX_BODY_BYTES (1u << 20)

typedef enum {
	HTTP_METHOD_GET,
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
	HTTP_STATUS_PAYLOAD_TOO_LARGE     = 413,
	HTTP_STATUS_HEADERS_TOO_LARGE     = 431,
	HTTP_STATUS_INTERNAL_ERROR        = 500,
	HTTP_STATUS_NOT_IMPLEMENTED       = 501,
	HTTP_STATUS_VERSION_NOT_SUPPORTED = 505,
} http_status;

typedef enum {
  HTTP_PARSE_OK         =  0,  /* full request parsed */
  HTTP_PARSE_INCOMPLETE =  1,  /* need more bytes from the socket */
  HTTP_PARSE_ERROR      = -1,  /* malformed -> respond 400 */
  HTTP_PARSE_TOO_LARGE  = -2,  /* headers/body over limit -> 413/431 */
} http_parse_status;

typedef struct {
	const uint8_t *p;
	size_t len;
} http_slice;

typedef struct {
	http_slice name;
	http_slice value;
} http_header;

#define HTTP_MAX_HEADERS 64

typedef struct {
	http_header items[HTTP_MAX_HEADERS];
	size_t count;
} http_headers;

typedef struct {
	http_method method;
	http_slice method_raw;
	http_slice target;
	http_slice version;
	http_headers headers;
	http_slice body;
} http_request;


http_request *http_request_new(void);
void http_request_free(http_request *request);
void http_request_reset(http_request *req);

http_parse_status http_request_parse(
	http_request *req, const uint8_t *buf, size_t len, size_t *consumed);

#define HTTP_RESPONSE_HDR_BYTES 4096
#define HTTP_MAX_RESPONSE_BODY (8u << 20)  /* 8 MiB */

typedef struct {
	http_status status;
	http_headers headers;
	uint8_t hdr_store[HTTP_RESPONSE_HDR_BYTES];
	size_t hdr_used;

	http_slice body;
	uint8_t *body_buf;
	size_t body_cap;
} http_response;

http_response *http_response_new(void);
void http_response_free(http_response *res);
void http_response_set_status(http_response *res, http_status s);
int http_response_set_header(http_response *res, const char *name, const char *value);
int http_response_set_body(http_response *res, const uint8_t *message, size_t len);
int http_response_write(http_response *res, int fd);

#endif
