/**
 * chttp.h
 * Public API: a minimal net/http-style HTTP/1.1 server and client.
 *
 * This is the only header programs using the library should include.
 * Semantics are specified in SPEC.md; section numbers below refer to it.
 */

#ifndef CHTTP_H
#define CHTTP_H

#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__) || defined(__clang__)
#define CHTTP_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))
#else
#define CHTTP_PRINTF(fmt, args)
#endif

/* ------------------------------------------------------------------------ */
/* Common                                                                   */
/* ------------------------------------------------------------------------ */

/* A view into a buffer. NOT NUL-terminated: print with "%.*s". */
typedef struct {
	const uint8_t *p;
	size_t len;
} http_slice;

int   http_slice_eq_str(http_slice s, const char *lit);
int   http_slice_eq_str_ci(http_slice s, const char *lit);
int		http_slice_eq(http_slice s, http_slice t);
int		http_slice_eq_ci(http_slice s, http_slice t);
char *http_slice_dup(http_slice s);                      /* malloc'd NUL-terminated copy */

typedef struct http_headers http_headers;   /* opaque */

/* Case-insensitive lookup. Returns NULL if the header is absent. */
const http_slice *http_header_get(const http_headers *h, const char *name);

/* Iterate repeated headers. Start with *iter = 0. Returns NULL when done. */
const http_slice *http_header_next(const http_headers *h, const char *name, size_t *iter);

/* Error codes. 0 is success; errors are negative. */
enum {
	HTTP_OK              =  0,
	HTTP_ERR_ADDR        = -1,   /* bad address or URL */
	HTTP_ERR_DNS         = -2,   /* name resolution failed */
	HTTP_ERR_CONNECT     = -3,   /* connect, bind or listen failed */
	HTTP_ERR_IO          = -4,   /* read/write failed or timed out */
	HTTP_ERR_PROTOCOL    = -5,   /* malformed message from the peer */
	HTTP_ERR_TOO_LARGE   = -6,   /* message over a size limit */
	HTTP_ERR_UNSUPPORTED = -7,   /* https://, chunked encoding, ... */
	HTTP_ERR_NOMEM       = -8,
	HTTP_ERR_EXISTS      = -9,   /* duplicate route pattern */
	HTTP_ERR_INVALID		 = -10
};

const char *http_strerror(int err);

/* "Not Found" for 404. Unknown codes get their class's text, e.g.
 * "Client Error" for 4xx. */
const char *http_status_text(int status);

/* ------------------------------------------------------------------------ */
/* Server (SPEC.md section 5)                                               */
/* ------------------------------------------------------------------------ */

/* Valid only during the handler call (5.4). */
typedef struct {
	http_slice method;    /* "GET" */
	http_slice target;    /* "/a/b?x=1" exactly as sent */
	http_slice path;      /* "/a/b" */
	http_slice query;     /* "x=1"; empty if there is no '?' */
	http_slice version;   /* "HTTP/1.1" */
	const http_headers *headers;
	http_slice body;      /* empty if there is no body */
} http_request;

typedef struct http_response http_response;   /* opaque: the response writer */

typedef void (*http_handler_fn)(http_response *w, const http_request *r, void *ctx);

void http_response_set_status(http_response *w, int status);

/* Return 1 on success, 0 if the name or value is invalid or storage is full. */
int  http_response_set_header(http_response *w, const char *name, const char *value);
int  http_response_add_header(http_response *w, const char *name, const char *value);

/* Append to the body. Return 1 on success, 0 if the body cap is exceeded. */
int  http_response_write(http_response *w, const void *data, size_t len);
int  http_response_printf(http_response *w, const char *fmt, ...) CHTTP_PRINTF(2, 3);

/* Replace the response with a plain-text error. */
void http_error(http_response *w, int status, const char *msg);

typedef struct http_mux http_mux;   /* opaque: the router (5.2) */

http_mux *http_mux_new(void);
int       http_mux_handle(http_mux *m, const char *pattern, http_handler_fn fn, void *ctx);
void      http_mux_free(http_mux *m);

/* Serve forever. Returns a negative HTTP_ERR_* only if setup fails. */
int http_listen_and_serve(const char *addr, http_mux *mux);

/* ------------------------------------------------------------------------ */
/* Client (SPEC.md section 6)                                               */
/* ------------------------------------------------------------------------ */

typedef struct {
	int status;                    /* 200, 404, ... */
	http_slice status_text;        /* "OK", as sent by the server */
	const http_headers *headers;
	http_slice body;
	/* private storage follows */
} http_client_response;

/* A 404 or 500 is not an error: HTTP_OK means a complete response arrived.
 * On error, *out is set to NULL. */
int  http_get(const char *url, http_client_response **out);
int  http_post(const char *url, const char *content_type,
               const void *body, size_t len, http_client_response **out);
int  http_do(const char *method, const char *url, const char *content_type,
             const void *body, size_t len, http_client_response **out);
void http_client_response_free(http_client_response *res);

#endif /* CHTTP_H */
