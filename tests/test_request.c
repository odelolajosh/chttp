#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "http.h"
#include "http_internal.h"
#include "test.h"

#define GET_LINE "GET /posts HTTP/1.1\r\n"

#define POST_LINE "POST /posts HTTP/1.1\r\n"

#define UA_VALUE "curl/7.16.3 libcurl/7.16.3 OpenSSL/0.9.7l zlib/1.2.3"

#define HEADER_BLOCK \
	"User-Agent: " UA_VALUE "\r\n" \
	"Host: www.example.com\r\n" \
	"Accept-Language: en, mi\r\n"

#define BODY_BLOCK \
	"{\"status\": \"ok\"}"

/* ------------------------------------------------------------------------ */
/* http_request_parse                                                             */
/* ------------------------------------------------------------------------ */

static void test_http_request_parse_ParsesFullRequest(void)
{
	const uint8_t message[] = GET_LINE HEADER_BLOCK "\r\n";
	http_request *req = http_request_new();
	size_t consumed = 0;
	const http_slice *v;

	CHECK_NOT_NULL(req);
	CHECK_INT(http_request_parse(req, message, LITLEN(message), &consumed), HTTP_PARSE_OK);
	CHECK_SIZE(consumed, LITLEN(message));

	CHECK(req->method == HTTP_METHOD_GET);
	CHECK_SLICE(req->target, "/posts");
	CHECK_SLICE(req->version, "HTTP/1.1");

	CHECK_SIZE(req->headers.count, 3);
	v = http_headers_get(&req->headers, "host");
	CHECK_NOT_NULL(v);
	CHECK_SLICE(*v, "www.example.com");

	CHECK_SLICE(req->body, "");

	http_request_free(req);
}

static void test_http_request_parse_ParsesPostWithBody(void)
{
	const uint8_t message[] =
		POST_LINE
		HEADER_BLOCK
		"Content-Type: application/json\r\n"
		"Content-Length: 16\r\n"
		"\r\n"
		BODY_BLOCK;
	http_request *req = http_request_new();
	size_t consumed = 0;

	/* Guard: if BODY_BLOCK changes, update the Content-Length above. */
	CHECK_SIZE(LITLEN(BODY_BLOCK), 16);

	CHECK_NOT_NULL(req);
	CHECK_INT(http_request_parse(req, message, LITLEN(message), &consumed), HTTP_PARSE_OK);
	CHECK_SIZE(consumed, LITLEN(message));

	CHECK(req->method == HTTP_METHOD_POST);
	CHECK_SLICE(req->target, "/posts");
	CHECK_SIZE(req->headers.count, 5);

	CHECK_SLICE(req->body, BODY_BLOCK);

	http_request_free(req);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== Test request.c ==\n");

	SECTION("http_request_parse");
	RUN(test_http_request_parse_ParsesFullRequest);
	RUN(test_http_request_parse_ParsesPostWithBody);

	printf("\n%d/%d passed\n", tests_run - tests_failed, tests_run);
	return tests_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
