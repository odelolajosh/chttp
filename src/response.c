#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "http.h"
#include "http_internal.h"

http_response *http_response_new(void)
{
	http_response *w = calloc(1, sizeof(http_response));
	if (!w) return NULL;

	http_response_reset(w);
	return w;
}

void http_response_reset(http_response *w)
{
	if (!w) return;

	w->omit_body = 0;
	w->status = HTTP_STATUS_OK;
	w->write_err = HTTP_OK;
	w->headers.count = 0;
	w->header_used = 0;
	w->body = (http_slice){0};
}

void http_response_free(http_response *w)
{
	if (!w) return;
	free(w->body_buf);
	free(w);
}

static int send_status_line_and_headers(const http_response *w, http_writer *wr)
{
	char line[64];
	int k;
	int has_content_type = 0;

	k = snprintf(line, sizeof line, "HTTP/1.1 %d %s\r\n", (int) w->status, http_status_reason(w->status));
	http_writer_put(wr, line, (size_t) k);

	for (size_t i = 0; i < w->headers.count; i++)
	{
		http_header h = w->headers.items[i];

		// skip content length
		if (http_slice_eq_str_ci(h.name, "Content-Length"))
			continue;

		if (!has_content_type)
			has_content_type = http_slice_eq_str_ci(h.name, "Content-Type");

		http_writer_put(wr, h.name.p, h.name.len);
		http_writer_puts(wr, ": ");
		http_writer_put(wr, h.value.p, h.value.len);
		http_writer_puts(wr, "\r\n");
	}

	k = snprintf(line, sizeof line, "Content-Length: %zu\r\n", w->body.len);
	http_writer_put(wr, line, (size_t)k);

	if (!has_content_type && w->body.len > 0)
		http_writer_puts(wr, "Content-Type: text/plain; charset=utf-8\r\n");

	http_writer_puts(wr, "\r\n");

	return wr->failed ? HTTP_ERR_IO : HTTP_OK;
}

static int send_all(http_writer *wr, const uint8_t *data, size_t len)
{
	http_writer_put(wr, data, len);

	return wr->failed ? HTTP_ERR_IO : HTTP_OK;
}

int http_response_send(http_response *w, int fd)
{
	http_writer wr;
	int st;

	// A handler write failed: replace the half-built response with a 500.
	if (w->write_err != HTTP_OK)
		http_error(w, HTTP_STATUS_INTERNAL_ERROR, "Internal Server Error");

	http_writer_init(&wr, fd);

	st = send_status_line_and_headers(w, &wr);

	if (st == HTTP_OK && !w->omit_body)
		st = send_all(&wr, w->body.p, w->body.len);

	if (st == HTTP_OK)
		st = http_writer_flush(&wr);

	return st;
}

void http_response_set_status(http_response *w, int s)
{
	w->status = s;
}

int http_response_remove_header(http_response *w, const char *name)
{
	return http_header_remove(&w->headers, name);
}

static int header_input_sanitize(http_slice *name, http_slice *value)
{
	http_slice v = *value;

	if (!is_token(*name))
		return HTTP_ERR_INVALID;

	v = trim_ows(v);
	if (!is_field_value(v))
		return HTTP_ERR_INVALID;

	*value = v;

	return HTTP_OK;
}

static int header_append(http_response *w, http_slice n, http_slice v)
{
	if (n.len + v.len > sizeof w->header_store - w->header_used)
		return HTTP_ERR_TOO_LARGE;

	if (http_slice_eq_str_ci(n, "Content-Length"))
		return HTTP_OK;

	memcpy(w->header_store + w->header_used, n.p, n.len);
	memcpy(w->header_store + w->header_used + n.len, v.p, v.len);

	n = (http_slice) { w->header_store + w->header_used, n.len };
	v = (http_slice) { w->header_store + w->header_used + n.len, v.len };

	if (http_header_add(&w->headers, n, v) != HTTP_PARSE_OK)
		return HTTP_ERR_TOO_LARGE;

	w->header_used += n.len + v.len;
	return HTTP_OK;
}

int http_response_set_header(http_response *w, const char *name, const char *value)
{
	http_status st;
	http_slice n = { (uint8_t *)name, strlen(name) };
	http_slice v = { (uint8_t *)value, strlen(value) };

	if ((st = header_input_sanitize(&n, &v)) != HTTP_OK)
		return st;

	http_header_remove(&w->headers, name);
	return header_append(w, n, v);
}

int http_response_add_header(http_response *w, const char *name, const char *value)
{
	http_status st;
	http_slice n = { (uint8_t *)name, strlen(name) };
	http_slice v = { (uint8_t *)value, strlen(value) };

	if ((st = header_input_sanitize(&n, &v)) != HTTP_OK)
		return st;

	return header_append(w, n, v);
}

int http_response_write(http_response *w, const void *data, size_t len)
{
	if (len == 0) return HTTP_OK;

	int st = HTTP_OK;

	if (len > HTTP_MAX_RESPONSE_BODY - w->body.len)
	{
		st = HTTP_ERR_TOO_LARGE;
		goto fail;
	}

	size_t need = w->body.len + len;

	if (need > w->body_cap)
	{
		size_t new_cap = w->body_cap ? w->body_cap : 4;
		while (new_cap < need)
			new_cap *= 2;

		if (new_cap > HTTP_MAX_RESPONSE_BODY)
			new_cap = HTTP_MAX_RESPONSE_BODY;

		uint8_t *new_buf = realloc(w->body_buf, sizeof(uint8_t) * new_cap);
		if (!new_buf)
		{
			st = HTTP_ERR_NOMEM;
			goto fail;
		}

		w->body_buf = new_buf;
		w->body_cap = new_cap;
	}

	memcpy(w->body_buf + w->body.len, data, len);
	w->body.p = w->body_buf;
	w->body.len += len;
	return HTTP_OK;

fail:
	if (w->write_err == HTTP_OK)
		w->write_err = st;
	return st;
}

#define PRINTF_STACK_BUF 256

int http_response_printf(http_response *w, const char *fmt, ...)
{
	char small[PRINTF_STACK_BUF];
	char *buf = small;
	va_list args, again;
	int n, st;

	// First pass: format into the stack buffer.
	va_start(args, fmt);
	va_copy(again, args);
	n = vsnprintf(small, sizeof small, fmt, args);
	va_end(args);

	if (n < 0)
	{
		st = HTTP_ERR_INVALID;
		goto fail;
	}

	// Check the cap before allocating, so an oversized call
	// doesn't malloc up to 8 MiB only for write to reject it.
	if ((size_t)n > HTTP_MAX_RESPONSE_BODY - w->body.len)
	{
		st = HTTP_ERR_TOO_LARGE;
		goto fail;
	}

	// Second pass, only for long output
	if ((size_t)n >= sizeof small)
	{
		buf = malloc((size_t)n + 1);
		if (!buf)
		{
			st = HTTP_ERR_NOMEM;
			goto fail;
		}
		vsnprintf(buf, (size_t)n + 1, fmt, again);
	}
	va_end(again);

	// The NUL is not part of the body
	st = http_response_write(w, buf, (size_t)n);

	if (buf != small)
		free(buf);
	return st;

fail:
	va_end(again);
	if (w->write_err == HTTP_OK)
		w->write_err = st;
	return st;
}

void http_error(http_response *w, int status, const char *msg)
{
	w->status = status;
	w->write_err = HTTP_OK;
	w->body.len = 0;
	http_response_write(w, msg, strlen(msg));
	http_response_write(w, "\n", 1);
	http_response_set_header(w, "Content-Type", "text/plain; charset=utf-8");
}
