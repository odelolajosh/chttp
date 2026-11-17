#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include "http.h"
#include "http_internal.h"
#include "test.h"

/* Write res into a pipe and read back everything that came out.
 * The pipe buffer (16 KiB+) is larger than any response used here, so
 * http_response_write can finish before we start reading. */
static http_slice write_to_buf(http_response *res, uint8_t *out, size_t cap, int *rc)
{
	int p[2];
	size_t n = 0;
	ssize_t r;

	if (pipe(p) != 0) {
		*rc = -2;
		return (http_slice){0};
	}

	*rc = http_response_write(res, p[1]);
	close(p[1]);

	while (n < cap && (r = read(p[0], out + n, cap - n)) > 0)
		n += (size_t)r;
	close(p[0]);

	return (http_slice){ out, n };
}

/* ------------------------------------------------------------------------ */
/* http_response_set_header                                                 */
/* ------------------------------------------------------------------------ */

static void http_response_set_header_SetsHeaders(void)
{
	http_slice *s;
	http_response *res = http_response_new();
	http_response_set_header(res, "A", "Apple");

	s = (http_slice *) http_headers_get(&res->headers, "A");
	CHECK(s != NULL);
	CHECK_SLICE(*s, "Apple");

	http_response_free(res);
}

/* ------------------------------------------------------------------------ */
/* http_response_write                                                      */
/* ------------------------------------------------------------------------ */

static void test_http_response_write_WritesStatusHeadersAndBody(void)
{
	uint8_t buf[512];
	int rc;
	http_response *res = http_response_new();

	CHECK_NOT_NULL(res);
	http_response_set_status(res, HTTP_STATUS_NOT_FOUND);
	CHECK(http_response_set_header(res, "Content-Type", "text/plain"));
	CHECK(http_response_set_header(res, "X-Request-Id", "42"));
	CHECK(http_response_set_body(res, (const uint8_t *)"not here", 8));

	http_slice out = write_to_buf(res, buf, sizeof buf, &rc);

	CHECK_INT(rc, 0);
	CHECK_SLICE(out,
		"HTTP/1.1 404 Not Found\r\n"
		"Content-Type: text/plain\r\n"
		"X-Request-Id: 42\r\n"
		"Content-Length: 8\r\n"
		"\r\n"
		"not here");

	http_response_free(res);
}

static void test_http_response_write_ReplacesUserContentLength(void)
{
	uint8_t buf[512];
	int rc;
	http_response *res = http_response_new();

	CHECK_NOT_NULL(res);
	/* Defaults to 200, any casing of Content-Length is dropped. */
	CHECK(http_response_set_header(res, "content-length", "999"));
	CHECK(http_response_set_body(res, (const uint8_t *)"hi", 2));

	http_slice out = write_to_buf(res, buf, sizeof buf, &rc);

	CHECK_INT(rc, 0);
	CHECK_SLICE(out,
		"HTTP/1.1 200 OK\r\n"
		"Content-Length: 2\r\n"
		"\r\n"
		"hi");

	http_response_free(res);
}

static void test_http_response_write_BodyLargerThanWriteBuffer(void)
{
	/* The writer buffers 1 KiB at a time; 3000 bytes forces several
	 * flushes, including one that splits the body mid-buffer. */
	static uint8_t body[3000];
	static uint8_t buf[4096];
	static const char head[] =
		"HTTP/1.1 200 OK\r\n"
		"Content-Length: 3000\r\n"
		"\r\n";
	int rc;
	http_response *res = http_response_new();

	CHECK_NOT_NULL(res);
	for (size_t i = 0; i < sizeof body; i++)
		body[i] = (uint8_t)(i % 251);   /* non-repeating every 1 KiB */
	CHECK(http_response_set_body(res, body, sizeof body));

	http_slice out = write_to_buf(res, buf, sizeof buf, &rc);

	CHECK_INT(rc, 0);
	CHECK_SIZE(out.len, LITLEN(head) + sizeof body);
	CHECK_MEM(out.p, head, LITLEN(head));
	CHECK_MEM(out.p + LITLEN(head), body, sizeof body);

	http_response_free(res);
}

static void test_http_response_write_ReturnsErrorOnBadFd(void)
{
	http_response *res = http_response_new();

	CHECK_NOT_NULL(res);
	CHECK(http_response_set_body(res, (const uint8_t *)"x", 1));
	CHECK_INT(http_response_write(res, -1), -1);

	http_response_free(res);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== Test response.c ==\n");

	SECTION("http_response_set_header");
	RUN(http_response_set_header_SetsHeaders);

	SECTION("http_response_write");
	RUN(test_http_response_write_WritesStatusHeadersAndBody);
	RUN(test_http_response_write_ReplacesUserContentLength);
	RUN(test_http_response_write_BodyLargerThanWriteBuffer);
	RUN(test_http_response_write_ReturnsErrorOnBadFd);

	return TEST_SUMMARY();
}
