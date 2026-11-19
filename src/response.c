#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "http.h"
#include "http_internal.h"
#include <errno.h>

//// BUFFER WRITER

#define WRITE_BUF_CAP (1 << 10)

typedef struct {
	int fd;
	int err;
	size_t len;
	uint8_t buf[WRITE_BUF_CAP];
} writer;

static int write_all(int fd, const uint8_t *p, size_t len)
{
	while (len > 0)
	{
		ssize_t w = write(fd, p, len);
		if (w < 0)
		{
			if (errno == EINTR)
				continue;
			return -1;
		}

		p += w;
		len -= (size_t) w;
	}

	return 0;
}

static void w_flush(writer *w)
{
	if (!w->err && w->len > 0 && write_all(w->fd, w->buf, w->len) < 0)
		w->err = 1;
	w->len = 0;
}

static void w_put(writer *w, const void *src, size_t n)
{
	const uint8_t *s = src;

	while (n > 0 && !w->err)
	{
		size_t k = sizeof w->buf - w->len;
		if (k > n)
			k = n;

		memcpy(w->buf + w->len, s, k);
		w->len += k;
		s += k;
		n -= k;

		if (w->len == sizeof w->buf)
			w_flush(w);
	}
}

// RESPONSE LIFECYCLE


http_response *http_response_new(void)
{
	http_response *res = calloc(1, sizeof(http_response));
	if (res)
		res->status = HTTP_STATUS_OK;
	return res;
}

void http_response_free(http_response *res)
{
	free(res->body_buf);
	free(res);
}

// RESPONSE SETTERS

void http_response_set_status(http_response *res, int s)
{
	res->status = s;
}

int http_response_set_header(http_response *res, const char *name, const char *value)
{
	http_slice n, v;
	size_t n_len = strlen(name);
	size_t v_len = strlen(value);
	if (n_len + v_len > sizeof res->hdr_store - res->hdr_used)
		return 0;

	// TODO: validate header name and value

	memcpy(res->hdr_store + res->hdr_used, name, n_len);
	memcpy(res->hdr_store + res->hdr_used + n_len, value, v_len);

	n = (http_slice) { res->hdr_store + res->hdr_used, n_len };
	v = (http_slice) { res->hdr_store + res->hdr_used + n_len, v_len };
	if (http_header_add(&res->headers, n, v) != HTTP_PARSE_OK)
		return 0;

	res->hdr_used += n_len + v_len;
	return 1;
}

int http_response_set_body(http_response *res, const uint8_t *message, size_t len)
{
	if (len > HTTP_MAX_RESPONSE_BODY)
		return 0;

	if (len > res->body_cap)
	{
		uint8_t *p = realloc(res->body_buf, len);
		if (!p) return 0;

		res->body_buf = p;
		res->body_cap = len;
	}

	if (len > 0)
		memcpy(res->body_buf, message, len);

	res->body = (http_slice) { len > 0 ? res->body_buf : NULL, len };
	return 1;
}

void http_response_reset(http_response *res)
{
	res->status = HTTP_STATUS_OK;
	res->headers.count = 0;
	res->hdr_used = 0;
	res->body = (http_slice){0};
}

int http_response_send(http_response *res, int fd)
{
	writer w = { .fd = fd };
	char line[64];
	int k;

	k = snprintf(line, sizeof line, "HTTP/1.1 %d %s\r\n", (int) res->status, http_status_reason(res->status));
	w_put(&w, line, (size_t) k);

	for (size_t i = 0; i < res->headers.count; i++)
	{
		http_header h = res->headers.items[i];

		// skip content length
		if (http_slice_eq_str_ci(h.name, "Content-Length"))
			continue;

		w_put(&w, h.name.p, h.name.len);
		w_put(&w, ": ", 2);
		w_put(&w, h.value.p, h.value.len);
		w_put(&w, "\r\n", 2);
	}

	k = snprintf(line, sizeof line, "Content-Length: %zu\r\n\r\n", res->body.len);
	w_put(&w, line, (size_t)k);
	w_put(&w, res->body.p, res->body.len);
	w_flush(&w);

	return w.err ? -1 : 0;
}

/* ---- Public API (chttp.h): not implemented yet ------------------------- */
/* TODO(SPEC 7 step 3): set_header should replace existing values,
 * and set_body goes away in favor of the appending http_response_write.
 * TODO(SPEC 7 step 4): move the buffered writer above into src/io.c. */

int http_response_add_header(http_response *w, const char *name, const char *value)
{
	/* TODO(SPEC 5.3): validate, then append without replacing. */
	(void)w;
	(void)name;
	(void)value;
	return 0;
}

int http_response_write(http_response *w, const void *data, size_t len)
{
	/* TODO(SPEC 5.3): append to the body, growing body_buf geometrically,
	 * capped at HTTP_MAX_RESPONSE_BODY. */
	(void)w;
	(void)data;
	(void)len;
	return 0;
}

int http_response_printf(http_response *w, const char *fmt, ...)
{
	/* TODO(SPEC 5.3): format with vsnprintf, then http_response_write. */
	(void)w;
	(void)fmt;
	return 0;
}

void http_error(http_response *w, int status, const char *msg)
{
	/* TODO(SPEC 5.3): discard the body, set status and
	 * Content-Type: text/plain; charset=utf-8, write msg + "\n". */
	(void)w;
	(void)status;
	(void)msg;
}
