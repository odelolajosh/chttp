#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include "http.h"
#include "http_internal.h"
#include "test.h"

#define UA_VALUE "curl/7.16.3 libcurl/7.16.3 OpenSSL/0.9.7l zlib/1.2.3"

#define START_LINE "GET /hello.txt HTTP/1.1\r\n"

#define HEADER_BLOCK \
	"User-Agent: " UA_VALUE "\r\n" \
	"Host: www.example.com\r\n" \
	"Accept-Language: en, mi\r\n"

/* Test-local helper: wrap a C string in a slice (no copy). */
static http_slice S(const char *s)
{
	return (http_slice){ (const uint8_t *)s, strlen(s) };
}

/* ------------------------------------------------------------------------ */
/* parse_size_t                                                             */
/* ------------------------------------------------------------------------ */

static void test_parse_size_t_ParsesDigits(void)
{
	size_t n;
	http_slice s;
	s.p = (uint8_t *) "333";
	s.len = 3;

	CHECK(parse_size_t(s, &n));
	CHECK_SIZE(n, 333);
}

/* ------------------------------------------------------------------------ */
/* gettoken                                                                 */
/* ------------------------------------------------------------------------ */

static void test_gettoken_SplitsStartLine(void)
{
	uint8_t message[] = START_LINE;
	size_t n, pos = 0;
	int eol;

	n = gettoken(message, LITLEN(message), &pos, &eol);
	CHECK_SIZE(pos, 0);
	CHECK_SIZE(n, 3);
	CHECK(!eol);

	pos += n + eol;
	n = gettoken(message, LITLEN(message), &pos, &eol);
	CHECK_SIZE(pos, 4);
	CHECK_SIZE(n, 10);
	CHECK(!eol);

	pos += n + eol;
	n = gettoken(message, LITLEN(message), &pos, &eol);
	CHECK_SIZE(pos, 15);
	CHECK_SIZE(n, 8);
	CHECK(eol);
}

static void test_gettoken_SkipsLeadingWhitespace(void)
{
	uint8_t message[] = "   GET /";
	size_t n, pos = 0;
	int eol;

	n = gettoken(message, LITLEN(message), &pos, &eol);
	CHECK_SIZE(pos, 3);
	CHECK_SIZE(n, 3);
	CHECK(!eol);
}

static void test_gettoken_ReturnsZeroOnEmptyInput(void)
{
	uint8_t empty[] = "";
	uint8_t blank[] = "   ";
	size_t n, pos = 0;
	int eol = 1;

	n = gettoken(empty, LITLEN(empty), &pos, &eol);
	CHECK_SIZE(n, 0);
	CHECK_SIZE(pos, 0);
	CHECK(!eol);

	pos = 0;
	n = gettoken(blank, LITLEN(blank), &pos, &eol);
	CHECK_SIZE(n, 0);
	CHECK_SIZE(pos, 3);
	CHECK(!eol);
}

/* ------------------------------------------------------------------------ */
/* http_request_startline                                                   */
/* ------------------------------------------------------------------------ */

static void test_http_request_startline_ParsesRequestLine(void)
{
	uint8_t message[] = "POST /where?q=now HTTP/1.1\r\n";
	http_request req = {0};
	size_t pos = 0;

	CHECK(http_request_startline(&req, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK(req.method == HTTP_METHOD_POST);
	CHECK_SLICE(req.target, "/where?q=now");
	CHECK_SLICE(req.version, "HTTP/1.1");
	CHECK_SIZE(pos, LITLEN(message));
}

static void test_http_request_startline_StopsAtEndOfLine(void)
{
	uint8_t message[] = START_LINE HEADER_BLOCK "\r\n";
	http_request req = {0};
	size_t pos = 0;

	CHECK(http_request_startline(&req, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SIZE(pos, LITLEN(START_LINE));
}

static void test_http_request_startline_StartsAtGivenOffset(void)
{
	uint8_t message[] = "xxxx" START_LINE;
	http_request req = {0};
	size_t pos = 4;

	CHECK(http_request_startline(&req, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK(req.method == HTTP_METHOD_GET);
	CHECK_SLICE(req.target, "/hello.txt");
	CHECK_SIZE(pos, LITLEN(message));
}

/* The reject tests also check the failure contract: http_request_reset must
 * be safe to call on a request that failed to parse. */

static void test_http_request_startline_RejectsMissingVersion(void)
{
	uint8_t message[] = "GET /\r\n";
	http_request req = {0};
	size_t pos = 0;

	CHECK(http_request_startline(&req, message, LITLEN(message), &pos) == HTTP_PARSE_ERROR);
	http_request_reset(&req);
}

static void test_http_request_startline_RejectsMissingLineEnding(void)
{
	uint8_t message[] = "GET / HTTP/1.1";
	http_request req = {0};
	size_t pos = 0;

	CHECK(http_request_startline(&req, message, LITLEN(message), &pos) == HTTP_PARSE_ERROR);
	http_request_reset(&req);
}

static void test_http_request_startline_RejectsExtraToken(void)
{
	uint8_t message[] = "GET / HTTP/1.1 extra\r\n";
	http_request req = {0};
	size_t pos = 0;

	CHECK(http_request_startline(&req, message, LITLEN(message), &pos) == HTTP_PARSE_ERROR);
	http_request_reset(&req);
}

/* ------------------------------------------------------------------------ */
/* http_headerline                                                          */
/* ------------------------------------------------------------------------ */

static void test_http_headerline_ParsesNameAndValue(void)
{
	uint8_t message[] = "User-Agent: " UA_VALUE "\r\n";
	http_header hdr = {0};
	size_t pos = 0;

	CHECK(http_headerline(&hdr, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SLICE_CI(hdr.name, "User-Agent");
	CHECK_SLICE(hdr.value, UA_VALUE);
	CHECK_SIZE(pos, LITLEN(message));
}

static void test_http_headerline_ParsesConsecutiveLines(void)
{
	uint8_t message[] = HEADER_BLOCK;
	http_header hdr = {0};
	size_t pos = 0;

	CHECK(http_headerline(&hdr, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SLICE_CI(hdr.name, "User-Agent");
	CHECK_SLICE(hdr.value, UA_VALUE);

	CHECK(http_headerline(&hdr, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SLICE_CI(hdr.name, "Host");
	CHECK_SLICE(hdr.value, "www.example.com");

	CHECK(http_headerline(&hdr, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SLICE_CI(hdr.name, "Accept-Language");
	CHECK_SLICE(hdr.value, "en, mi");

	CHECK_SIZE(pos, LITLEN(HEADER_BLOCK));
}

static void test_http_headerline_AcceptsEmptyValue(void)
{
	uint8_t message[] = "X-Empty:\r\n";
	http_header hdr = {0};
	size_t pos = 0;

	CHECK(http_headerline(&hdr, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SLICE_CI(hdr.name, "X-Empty");
	CHECK_SLICE(hdr.value, "");
	CHECK_SIZE(pos, LITLEN(message));
}

static void test_http_headerline_TrimsOptionalWhitespace(void)
{
	uint8_t message[] = "Host: \t www.example.com \t\r\n";
	http_header hdr = {0};
	size_t pos = 0;

	CHECK(http_headerline(&hdr, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SLICE(hdr.value, "www.example.com");
}

static void test_http_headerline_RejectsSpaceBeforeColon(void)
{
	uint8_t message[] = "User-Agent : " UA_VALUE "\r\n";
	http_header hdr = {0};
	size_t pos = 0;

	CHECK(http_headerline(&hdr, message, LITLEN(message), &pos) == HTTP_PARSE_ERROR);
	CHECK_NULL(hdr.name.p);
	CHECK_SIZE(hdr.name.len, 0);
	CHECK_NULL(hdr.value.p);
	CHECK_SIZE(hdr.value.len, 0);
}

static void test_http_headerline_RejectsMissingColon(void)
{
	uint8_t message[] = "NoColonHere\r\n";
	http_header hdr = {0};
	size_t pos = 0;

	CHECK(http_headerline(&hdr, message, LITLEN(message), &pos) == HTTP_PARSE_ERROR);
	CHECK_NULL(hdr.name.p);
	CHECK_SIZE(hdr.name.len, 0);
	CHECK_NULL(hdr.value.p);
	CHECK_SIZE(hdr.value.len, 0);
}

/* ------------------------------------------------------------------------ */
/* http_header_parse                                                        */
/* ------------------------------------------------------------------------ */

static void test_http_header_parse_ParsesAllFieldsInOrder(void)
{
	uint8_t message[] = START_LINE HEADER_BLOCK "\r\n";
	const char *kv[][2] = {
		{ "User-Agent",      UA_VALUE          },
		{ "Host",            "www.example.com" },
		{ "Accept-Language", "en, mi"          },
	};
	const size_t n = sizeof kv / sizeof kv[0];
	http_headers headers = {0};
	size_t pos = LITLEN(START_LINE);

	CHECK(http_header_parse(&headers, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SIZE(pos, LITLEN(message));
	CHECK_SIZE(headers.count, n);

	for (size_t i = 0; i < n; i++) {
		CHECK_SLICE_CI(headers.items[i].name, kv[i][0]);
		CHECK_SLICE(headers.items[i].value, kv[i][1]);
	}
}

static void test_http_header_parse_StopsAtBlankLine(void)
{
	uint8_t message[] = "Host: a\r\n\r\nbody";
	http_headers headers = {0};
	size_t pos = 0;

	CHECK(http_header_parse(&headers, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SIZE(pos, LITLEN("Host: a\r\n\r\n"));
	CHECK_MEM(message + pos, "body", 4);
}

static void test_http_header_parse_AcceptsNoHeaders(void)
{
	uint8_t message[] = "\r\n";
	http_headers headers = {0};
	size_t pos = 0;

	CHECK(http_header_parse(&headers, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SIZE(headers.count, 0);
	CHECK_SIZE(pos, 2);
}

static void test_http_header_parse_RejectsMissingBlankLine(void)
{
	uint8_t message[] = HEADER_BLOCK;      /* no terminating "\r\n" */
	http_headers headers = {0};
	size_t pos = 0;

	CHECK(http_header_parse(&headers, message, LITLEN(message), &pos) == HTTP_PARSE_ERROR);
}

static void test_http_header_parse_RejectsMalformedLine(void)
{
	uint8_t message[] = "Host: a\r\nBad Line\r\n\r\n";
	http_headers headers = {0};
	size_t pos = 0;

	CHECK(http_header_parse(&headers, message, LITLEN(message), &pos) == HTTP_PARSE_ERROR);
}

/* ------------------------------------------------------------------------ */
/* http_headers_get                                                         */
/* ------------------------------------------------------------------------ */

static void test_http_headers_get_ReturnsHeaderValue(void)
{
	uint8_t message[] = "A: B\r\n" "\r\n";
	http_headers headers = {0};
	const http_slice *v;
	size_t pos = 0;

	CHECK(http_header_parse(&headers, message, LITLEN(message), &pos) == HTTP_PARSE_OK);

	v = http_headers_get(&headers, "A");
	CHECK_NOT_NULL(v);
	CHECK_SLICE(*v, "B");

	CHECK_NULL(http_headers_get(&headers, "B"));
}

static void test_http_headers_get_CaseInsensitive(void)
{
	uint8_t message[] = "A: B\r\n" "\r\n";
	http_headers headers = {0};
	const http_slice *v;
	size_t pos = 0;

	CHECK(http_header_parse(&headers, message, LITLEN(message), &pos) == HTTP_PARSE_OK);

	v = http_headers_get(&headers, "a");
	CHECK_NOT_NULL(v);
	CHECK_SLICE(*v, "B");
}

/* ------------------------------------------------------------------------ */
/* http_body_parse                                                          */
/* ------------------------------------------------------------------------ */

static void test_http_body_parse_ReadsContentLengthBytes(void)
{
	uint8_t message[] = "abcdefEXTRA";
	http_request *req = http_request_new();
	size_t pos = 0;

	CHECK_NOT_NULL(req);
	CHECK(http_headers_add(&req->headers, S("Content-Length"), S("6")) == HTTP_PARSE_OK);

	CHECK(http_body_parse(req, message, LITLEN(message), &pos) == HTTP_PARSE_OK);
	CHECK_SIZE(req->body.len, 6);
	CHECK_SLICE(req->body, "abcdef");
	CHECK_SIZE(pos, 6); // stops exactly at the body end

	http_request_free(req);
}

static void test_http_body_parse_NoContentLengthMeansNoBody(void)
{
	uint8_t message[] = "";
	http_request *req = http_request_new();
	size_t pos = 0;

	CHECK_NOT_NULL(req);
	CHECK(http_body_parse(req, message, 0, &pos) == HTTP_PARSE_OK);
	CHECK_SLICE(req->body, "");
	CHECK_SIZE(req->body.len, 0);

	http_request_free(req);
}

static void test_http_body_parse_RejectsIncompleteBody(void)
{
	uint8_t message[] = "abc";
	http_request *req = http_request_new();
	size_t pos = 0;

	CHECK_NOT_NULL(req);
	CHECK(http_headers_add(&req->headers, S("Content-Length"), S("6")) == HTTP_PARSE_OK);

	CHECK(http_body_parse(req, message, LITLEN(message), &pos) == HTTP_PARSE_INCOMPLETE);
	CHECK_NULL(req->body.p);
	CHECK_SIZE(req->body.len, 0);

	http_request_free(req);
}

static void test_http_body_parse_RejectsInvalidContentLength(void)
{
	const char *bad[] = { "", "-1", "abc", "6x", " 6" };
	uint8_t message[] = "abcdef";

	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		http_request *req = http_request_new();
		size_t pos = 0;

		CHECK_NOT_NULL(req);
		CHECK(http_headers_add(&req->headers, S("Content-Length"), S(bad[i])) == HTTP_PARSE_OK);
		CHECK(http_body_parse(req, message, LITLEN(message), &pos) == HTTP_PARSE_ERROR);

		http_request_free(req);
	}
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== HTTP Tests ==\n");

	SECTION("parse_size_t");
	RUN(test_parse_size_t_ParsesDigits);

	SECTION("gettoken");
	RUN(test_gettoken_SplitsStartLine);
	RUN(test_gettoken_SkipsLeadingWhitespace);
	RUN(test_gettoken_ReturnsZeroOnEmptyInput);

	SECTION("http_request_startline");
	RUN(test_http_request_startline_ParsesRequestLine);
	RUN(test_http_request_startline_StopsAtEndOfLine);
	RUN(test_http_request_startline_StartsAtGivenOffset);
	RUN(test_http_request_startline_RejectsMissingVersion);
	RUN(test_http_request_startline_RejectsMissingLineEnding);
	RUN(test_http_request_startline_RejectsExtraToken);

	SECTION("http_headerline");
	RUN(test_http_headerline_ParsesNameAndValue);
	RUN(test_http_headerline_ParsesConsecutiveLines);
	RUN(test_http_headerline_AcceptsEmptyValue);
	RUN(test_http_headerline_TrimsOptionalWhitespace);
	RUN(test_http_headerline_RejectsSpaceBeforeColon);
	RUN(test_http_headerline_RejectsMissingColon);

	SECTION("http_header_parse");
	RUN(test_http_header_parse_ParsesAllFieldsInOrder);
	RUN(test_http_header_parse_StopsAtBlankLine);
	RUN(test_http_header_parse_AcceptsNoHeaders);
	RUN(test_http_header_parse_RejectsMissingBlankLine);
	RUN(test_http_header_parse_RejectsMalformedLine);

	SECTION("http_headers_get");
	RUN(test_http_headers_get_ReturnsHeaderValue);
	RUN(test_http_headers_get_CaseInsensitive);

	SECTION("http_body_parse");
	RUN(test_http_body_parse_ReadsContentLengthBytes);
	RUN(test_http_body_parse_NoContentLengthMeansNoBody);
	RUN(test_http_body_parse_RejectsIncompleteBody);
	RUN(test_http_body_parse_RejectsInvalidContentLength);

	return TEST_SUMMARY();
}
