/*
 * Tests for the layered parser (src/http_internal.h, "Parser" section).
 *
 *   Layer 1: one grammar rule each, on a single line without its CRLF
 *   Layer 2: body framing from headers
 *   Layer 3: entry points over a raw buffer
 *
 * The previous parser's tests are kept in tests/test_parser.old.c.
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "http_internal.h"
#include "test.h"

/* Slice over a string literal, without its terminating NUL. */
#define SL(s) ((http_slice){ (const uint8_t *)(s), sizeof(s) - 1 })

/* Cursor over a string literal. */
#define CURSOR(s) ((http_cursor){ (const uint8_t *)(s), (const uint8_t *)(s) + sizeof(s) - 1 })

/* Parse a whole literal buffer as a request / response. */
#define PARSE_REQ(req, s, consumed) \
	http_request_parse((req), (const uint8_t *)(s), LITLEN(s), (consumed))
#define PARSE_RES(res, s, eof, head, consumed) \
	http_response_parse((res), (const uint8_t *)(s), LITLEN(s), (eof), (head), (consumed))

/* ------------------------------------------------------------------------ */
/* parse_size_t                                                             */
/* ------------------------------------------------------------------------ */

static void test_parse_size_t_ParsesDigits(void)
{
	size_t n = 99;

	CHECK(parse_size_t(SL("0"), &n));
	CHECK_SIZE(n, 0);
	CHECK(parse_size_t(SL("42"), &n));
	CHECK_SIZE(n, 42);
	CHECK(parse_size_t(SL("007"), &n));   /* leading zeros are still decimal */
	CHECK_SIZE(n, 7);
}

static void test_parse_size_t_RejectsNonDigits(void)
{
	static const char *bad[] = { "", "-1", "+1", " 1", "1 ", "0x10", "1.0", "abc", "6x" };
	size_t n;

	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		http_slice s = { (const uint8_t *)bad[i], strlen(bad[i]) };
		if (parse_size_t(s, &n))
			FAIL_HERE("parse_size_t accepted \"%s\"", bad[i]);
	}
}

static void test_parse_size_t_RejectsOverflow(void)
{
	size_t n;

	/* 2^64 = 18446744073709551616, one more than SIZE_MAX on 64-bit. */
	CHECK(!parse_size_t(SL("18446744073709551616"), &n));
	CHECK(!parse_size_t(SL("99999999999999999999999"), &n));
}

/* ------------------------------------------------------------------------ */
/* http_parse_request_line                                                  */
/* ------------------------------------------------------------------------ */

static void test_http_parse_request_line_SplitsParts(void)
{
	http_slice line = SL("GET /index.html?x=1 HTTP/1.1");
	http_slice m, t, v;

	CHECK(http_parse_request_line(line, &m, &t, &v) == HTTP_PARSE_OK);
	CHECK_SLICE(m, "GET");
	CHECK_SLICE(t, "/index.html?x=1");
	CHECK_SLICE(v, "HTTP/1.1");
	CHECK(m.p == line.p);   /* zero-copy: slices point into the line */
}

static void test_http_parse_request_line_AcceptsAnyTokenMethod(void)
{
	http_slice m, t, v;

	/* Unknown methods are valid syntax; the router decides (405/501). */
	CHECK(http_parse_request_line(SL("BREW /pot HTTP/1.1"), &m, &t, &v) == HTTP_PARSE_OK);
	CHECK_SLICE(m, "BREW");

	CHECK(http_parse_request_line(SL("OPTIONS * HTTP/1.0"), &m, &t, &v) == HTTP_PARSE_OK);
	CHECK_SLICE(t, "*");
	CHECK_SLICE(v, "HTTP/1.0");
}

static void test_http_parse_request_line_RequiresSingleSpaces(void)
{
	static const char *bad[] = {
		" GET / HTTP/1.1",      /* leading space */
		"GET  / HTTP/1.1",      /* double space: empty target */
		"GET / HTTP/1.1 ",      /* trailing space */
		"GET\t/ HTTP/1.1",      /* tab is not a separator here */
		"GET\v/ HTTP/1.1",      /* neither is any other isspace() char */
	};
	http_slice m, t, v;

	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		http_slice line = { (const uint8_t *)bad[i], strlen(bad[i]) };
		if (http_parse_request_line(line, &m, &t, &v) != HTTP_PARSE_ERROR)
			FAIL_HERE("accepted request line #%zu", i);
	}
}

static void test_http_parse_request_line_RejectsWrongPartCount(void)
{
	http_slice m, t, v;

	CHECK(http_parse_request_line(SL(""), &m, &t, &v) == HTTP_PARSE_ERROR);
	CHECK(http_parse_request_line(SL("GET"), &m, &t, &v) == HTTP_PARSE_ERROR);
	CHECK(http_parse_request_line(SL("GET /"), &m, &t, &v) == HTTP_PARSE_ERROR);
	CHECK(http_parse_request_line(SL("GET / HTTP/1.1 extra"), &m, &t, &v) == HTTP_PARSE_ERROR);
}

static void test_http_parse_request_line_ValidatesMethodAndVersion(void)
{
	static const char *bad[] = {
		"G(T / HTTP/1.1",       /* '(' is not a token char */
		"GET / HTTP/1",         /* missing minor version */
		"GET / HTTP/11",
		"GET / HTTP/1.1.1",
		"GET / http/1.1",       /* the version name is case-sensitive */
		"GET / HTTPS/1.1",
		"GET / HTTP/a.b",
	};
	http_slice m, t, v;

	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		http_slice line = { (const uint8_t *)bad[i], strlen(bad[i]) };
		if (http_parse_request_line(line, &m, &t, &v) != HTTP_PARSE_ERROR)
			FAIL_HERE("accepted \"%s\"", bad[i]);
	}
}

/* ------------------------------------------------------------------------ */
/* http_parse_status_line                                                   */
/* ------------------------------------------------------------------------ */

static void test_http_parse_status_line_SplitsParts(void)
{
	http_slice v, reason;
	int status = 0;

	CHECK(http_parse_status_line(SL("HTTP/1.1 404 Not Found"), &v, &status, &reason) == HTTP_PARSE_OK);
	CHECK_SLICE(v, "HTTP/1.1");
	CHECK_INT(status, 404);
	CHECK_SLICE(reason, "Not Found");   /* spaces inside the reason are kept */
}

static void test_http_parse_status_line_AllowsEmptyReason(void)
{
	http_slice v, reason;
	int status = 0;

	CHECK(http_parse_status_line(SL("HTTP/1.1 200 "), &v, &status, &reason) == HTTP_PARSE_OK);
	CHECK_INT(status, 200);
	CHECK_SIZE(reason.len, 0);

	/* Be lenient with servers that omit the SP before an empty reason. */
	CHECK(http_parse_status_line(SL("HTTP/1.0 204"), &v, &status, &reason) == HTTP_PARSE_OK);
	CHECK_INT(status, 204);
	CHECK_SIZE(reason.len, 0);
}

static void test_http_parse_status_line_RejectsBadStatus(void)
{
	static const char *bad[] = {
		"HTTP/1.1 20 OK",       /* not 3 digits */
		"HTTP/1.1 2000 OK",
		"HTTP/1.1 20x OK",
		"HTTP/1.1 099 OK",      /* below 100 */
		"HTTP/1.1 600 OK",      /* above 599 */
		"HTTP/1.1  200 OK",     /* double space */
		"HTTP/1.1",             /* no status */
		"HTTP/1 200 OK",        /* bad version */
		"200 OK",
	};
	http_slice v, reason;
	int status;

	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		http_slice line = { (const uint8_t *)bad[i], strlen(bad[i]) };
		if (http_parse_status_line(line, &v, &status, &reason) != HTTP_PARSE_ERROR)
			FAIL_HERE("accepted \"%s\"", bad[i]);
	}
}

/* ------------------------------------------------------------------------ */
/* http_parse_field_line                                                    */
/* ------------------------------------------------------------------------ */

static void test_http_parse_field_line_SplitsNameAndValue(void)
{
	http_slice line = SL("Content-Type: text/html");
	http_header h;

	CHECK(http_parse_field_line(line, &h) == HTTP_PARSE_OK);
	CHECK_SLICE(h.name, "Content-Type");
	CHECK_SLICE(h.value, "text/html");
	CHECK(h.name.p == line.p);   /* zero-copy */
}

static void test_http_parse_field_line_TrimsValueWhitespace(void)
{
	http_header h;

	CHECK(http_parse_field_line(SL("Host:example.com"), &h) == HTTP_PARSE_OK);
	CHECK_SLICE(h.value, "example.com");

	CHECK(http_parse_field_line(SL("Host: \t example.com \t "), &h) == HTTP_PARSE_OK);
	CHECK_SLICE(h.value, "example.com");

	/* Whitespace inside the value is kept. */
	CHECK(http_parse_field_line(SL("X-Note:  a  b  "), &h) == HTTP_PARSE_OK);
	CHECK_SLICE(h.value, "a  b");
}

static void test_http_parse_field_line_AllowsEmptyValue(void)
{
	http_header h;

	CHECK(http_parse_field_line(SL("X-Empty:"), &h) == HTTP_PARSE_OK);
	CHECK_SLICE(h.name, "X-Empty");
	CHECK_SIZE(h.value.len, 0);

	CHECK(http_parse_field_line(SL("X-Empty:   "), &h) == HTTP_PARSE_OK);
	CHECK_SIZE(h.value.len, 0);
}

static void test_http_parse_field_line_RejectsBadName(void)
{
	static const char *bad[] = {
		"Host : x",             /* whitespace before the colon (RFC 9112 5.1) */
		"Host\t: x",
		" Host: x",             /* leading whitespace */
		": x",                  /* empty name */
		"Ho(st: x",             /* non-token char */
		"Ho st: x",
		"Host x",               /* no colon */
		"",
	};
	http_header h;

	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		http_slice line = { (const uint8_t *)bad[i], strlen(bad[i]) };
		if (http_parse_field_line(line, &h) != HTTP_PARSE_ERROR)
			FAIL_HERE("accepted field line #%zu", i);
	}
}

static void test_http_parse_field_line_RejectsControlCharsInValue(void)
{
	http_header h;

	CHECK(http_parse_field_line(SL("X: a\rb"), &h) == HTTP_PARSE_ERROR);
	CHECK(http_parse_field_line(SL("X: a\nb"), &h) == HTTP_PARSE_ERROR);
	CHECK(http_parse_field_line(SL("X: a\0b"), &h) == HTTP_PARSE_ERROR);
	CHECK(http_parse_field_line(SL("X: a\x7f" "b"), &h) == HTTP_PARSE_ERROR);

	/* HTAB and non-ASCII bytes (obs-text) are allowed. */
	CHECK(http_parse_field_line(SL("X: a\tb"), &h) == HTTP_PARSE_OK);
	CHECK(http_parse_field_line(SL("X: caf\xC3\xA9"), &h) == HTTP_PARSE_OK);
	CHECK_SLICE(h.value, "caf\xC3\xA9");
}

/* ------------------------------------------------------------------------ */
/* http_parse_fields                                                        */
/* ------------------------------------------------------------------------ */

static void test_http_parse_fields_ParsesUntilEmptyLine(void)
{
	static const char head[] = "Host: x\r\nAccept: */*\r\n\r\nBODY";
	http_cursor c = CURSOR(head);
	http_headers h = {0};

	CHECK(http_parse_fields(&c, &h) == HTTP_PARSE_OK);
	CHECK_SIZE(h.count, 2);
	CHECK_SLICE(h.items[0].name, "Host");
	CHECK_SLICE(h.items[0].value, "x");
	CHECK_SLICE(h.items[1].name, "Accept");
	CHECK_SLICE(h.items[1].value, "*/*");

	/* The cursor is left just after the empty line. */
	CHECK(c.p == (const uint8_t *)head + LITLEN(head) - 4);
}

static void test_http_parse_fields_AcceptsNoFields(void)
{
	static const char head[] = "\r\n";
	http_cursor c = CURSOR(head);
	http_headers h = {0};

	CHECK(http_parse_fields(&c, &h) == HTTP_PARSE_OK);
	CHECK_SIZE(h.count, 0);
	CHECK(c.p == c.end);
}

static void test_http_parse_fields_KeepsRepeatedFields(void)
{
	http_cursor c = CURSOR("Accept: a\r\nAccept: b\r\n\r\n");
	http_headers h = {0};
	const http_slice *v;
	size_t it = 0;

	/* CHECK_SLICE evaluates its argument twice, so iterate into v first. */
	CHECK(http_parse_fields(&c, &h) == HTTP_PARSE_OK);
	v = http_header_next(&h, "accept", &it);
	CHECK_NOT_NULL(v);
	CHECK_SLICE(*v, "a");
	v = http_header_next(&h, "accept", &it);
	CHECK_NOT_NULL(v);
	CHECK_SLICE(*v, "b");
	CHECK_NULL(http_header_next(&h, "accept", &it));
}

static void test_http_parse_fields_RejectsBadLineEndings(void)
{
	http_headers h = {0};
	http_cursor c;

	c = CURSOR("Host: x\nAccept: y\r\n\r\n");      /* bare LF */
	CHECK(http_parse_fields(&c, &h) == HTTP_PARSE_ERROR);

	h.count = 0;
	c = CURSOR("Host: x\rAccept: y\r\n\r\n");      /* bare CR */
	CHECK(http_parse_fields(&c, &h) == HTTP_PARSE_ERROR);

	h.count = 0;
	c = CURSOR("Host: x\r\n");                     /* no empty line */
	CHECK(http_parse_fields(&c, &h) == HTTP_PARSE_ERROR);
}

static void test_http_parse_fields_RejectsObsFold(void)
{
	/* A line starting with SP/HTAB continues the previous one (obs-fold).
	 * RFC 9112 5.2 lets a server reject it with 400. */
	http_cursor c = CURSOR("X-Long: a\r\n  b\r\n\r\n");
	http_headers h = {0};

	CHECK(http_parse_fields(&c, &h) == HTTP_PARSE_ERROR);
}

static void test_http_parse_fields_RejectsTooManyFields(void)
{
	char head[HTTP_MAX_HEADERS * 16 + 16];
	size_t n = 0;
	http_headers h = {0};

	for (int i = 0; i <= HTTP_MAX_HEADERS; i++)   /* one more than fits */
		n += (size_t)snprintf(head + n, sizeof head - n, "X-%d: v\r\n", i);
	n += (size_t)snprintf(head + n, sizeof head - n, "\r\n");

	http_cursor c = { (const uint8_t *)head, (const uint8_t *)head + n };
	CHECK(http_parse_fields(&c, &h) == HTTP_PARSE_HEADERS_TOO_LARGE);
}

/* ------------------------------------------------------------------------ */
/* http_split_target                                                        */
/* ------------------------------------------------------------------------ */

static void test_http_split_target_SplitsAtFirstQuestionMark(void)
{
	http_slice path, query;

	http_split_target(SL("/search?q=c&lang=en"), &path, &query);
	CHECK_SLICE(path, "/search");
	CHECK_SLICE(query, "q=c&lang=en");

	http_split_target(SL("/a?x=1?y"), &path, &query);
	CHECK_SLICE(path, "/a");
	CHECK_SLICE(query, "x=1?y");
}

static void test_http_split_target_HandlesNoOrEmptyQuery(void)
{
	http_slice path, query;

	http_split_target(SL("/a/b"), &path, &query);
	CHECK_SLICE(path, "/a/b");
	CHECK_SIZE(query.len, 0);

	http_split_target(SL("/a?"), &path, &query);
	CHECK_SLICE(path, "/a");
	CHECK_SIZE(query.len, 0);
}

/* ------------------------------------------------------------------------ */
/* http_body_length                                                         */
/* ------------------------------------------------------------------------ */

static void test_http_body_length_ReadsContentLength(void)
{
	http_headers h = {0};
	size_t len = 99;

	CHECK(http_header_add(&h, SL("content-length"), SL("6")) == HTTP_PARSE_OK);
	CHECK(http_body_length(&h, 1, &len) == HTTP_PARSE_OK);
	CHECK_SIZE(len, 6);
}

static void test_http_body_length_DefaultsByMessageKind(void)
{
	http_headers h = {0};
	size_t len = 99;

	CHECK(http_body_length(&h, 1, &len) == HTTP_PARSE_OK);   /* request */
	CHECK_SIZE(len, 0);

	CHECK(http_body_length(&h, 0, &len) == HTTP_PARSE_OK);   /* response */
	CHECK_SIZE(len, HTTP_BODY_UNTIL_CLOSE);
}

static void test_http_body_length_RejectsInvalidContentLength(void)
{
	static const char *bad[] = { "", "-1", "abc", "6x", "0x10", "1 2" };
	size_t len;

	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		http_headers h = {0};
		http_slice v = { (const uint8_t *)bad[i], strlen(bad[i]) };

		http_header_add(&h, SL("Content-Length"), v);
		if (http_body_length(&h, 1, &len) != HTTP_PARSE_ERROR)
			FAIL_HERE("accepted Content-Length \"%s\"", bad[i]);
	}
}

static void test_http_body_length_HandlesRepeatedContentLength(void)
{
	http_headers same = {0}, differ = {0};
	size_t len = 0;

	/* Identical values are allowed (RFC 9112 6.3); different ones are not. */
	http_header_add(&same, SL("Content-Length"), SL("6"));
	http_header_add(&same, SL("Content-Length"), SL("6"));
	CHECK(http_body_length(&same, 1, &len) == HTTP_PARSE_OK);
	CHECK_SIZE(len, 6);

	http_header_add(&differ, SL("Content-Length"), SL("6"));
	http_header_add(&differ, SL("Content-Length"), SL("7"));
	CHECK(http_body_length(&differ, 1, &len) == HTTP_PARSE_ERROR);
}

static void test_http_body_length_EnforcesLimitPerKind(void)
{
	http_headers h = {0};
	size_t len;

	/* HTTP_MAX_REQUEST_BODY + 1: too large for a request, fine for a response. */
	http_header_add(&h, SL("Content-Length"), SL("1048577"));
	CHECK(http_body_length(&h, 1, &len) == HTTP_PARSE_BODY_TOO_LARGE);
	CHECK(http_body_length(&h, 0, &len) == HTTP_PARSE_OK);
	CHECK_SIZE(len, 1048577);

	/* HTTP_MAX_RESPONSE_BODY + 1 */
	h.count = 0;
	http_header_add(&h, SL("Content-Length"), SL("8388609"));
	CHECK(http_body_length(&h, 0, &len) == HTTP_PARSE_BODY_TOO_LARGE);
}

static void test_http_body_length_HandlesTransferEncoding(void)
{
	http_headers te = {0}, both = {0};
	size_t len;

	http_header_add(&te, SL("Transfer-Encoding"), SL("chunked"));
	CHECK(http_body_length(&te, 1, &len) == HTTP_PARSE_UNSUPPORTED);
	CHECK(http_body_length(&te, 0, &len) == HTTP_PARSE_UNSUPPORTED);

	/* Both framing headers in a request is the classic smuggling vector:
	 * it's an error, which takes priority over "unsupported". */
	http_header_add(&both, SL("Transfer-Encoding"), SL("chunked"));
	http_header_add(&both, SL("Content-Length"), SL("6"));
	CHECK(http_body_length(&both, 1, &len) == HTTP_PARSE_ERROR);
}

/* ------------------------------------------------------------------------ */
/* http_request_parse                                                       */
/* ------------------------------------------------------------------------ */

static void test_http_request_parse_ParsesGet(void)
{
	static const char msg[] =
		"GET /search?q=c HTTP/1.1\r\n"
		"Host: example.com\r\n"
		"Accept: */*\r\n"
		"\r\n";
	http_parsed_request req;
	size_t consumed = 99;
	const http_slice *host;

	CHECK(PARSE_REQ(&req, msg, &consumed) == HTTP_PARSE_OK);
	CHECK_SIZE(consumed, LITLEN(msg));

	CHECK_SLICE(req.pub.method, "GET");
	CHECK_SLICE(req.pub.target, "/search?q=c");
	CHECK_SLICE(req.pub.path, "/search");
	CHECK_SLICE(req.pub.query, "q=c");
	CHECK_SLICE(req.pub.version, "HTTP/1.1");
	CHECK_SIZE(req.pub.body.len, 0);

	CHECK(req.pub.headers == &req.headers);
	CHECK_SIZE(req.headers.count, 2);
	host = http_header_get(req.pub.headers, "host");
	CHECK_NOT_NULL(host);
	CHECK_SLICE(*host, "example.com");
}

static void test_http_request_parse_ReadsContentLengthBody(void)
{
	static const char msg[] =
		"POST /items HTTP/1.1\r\n"
		"Content-Length: 5\r\n"
		"\r\n"
		"helloEXTRA";
	const size_t head_len = LITLEN(msg) - LITLEN("helloEXTRA");
	http_parsed_request req;
	size_t consumed;

	CHECK(PARSE_REQ(&req, msg, &consumed) == HTTP_PARSE_OK);
	CHECK_SLICE(req.pub.body, "hello");
	CHECK(req.pub.body.p == (const uint8_t *)msg + head_len);   /* zero-copy */
	CHECK_SIZE(consumed, head_len + 5);                         /* stops at the body end */
}

static void test_http_request_parse_ReportsIncomplete(void)
{
	http_parsed_request req;
	size_t consumed = 99;

	CHECK(http_request_parse(&req, (const uint8_t *)"", 0, &consumed) == HTTP_PARSE_INCOMPLETE);
	CHECK_SIZE(consumed, 0);

	CHECK(PARSE_REQ(&req, "GET / HTTP/1.1\r\nHost: x\r\n", &consumed) == HTTP_PARSE_INCOMPLETE);
	CHECK_SIZE(consumed, 0);

	/* Complete head, partial body. */
	CHECK(PARSE_REQ(&req, "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\nhel", &consumed)
	      == HTTP_PARSE_INCOMPLETE);
	CHECK_SIZE(consumed, 0);
}

static void test_http_request_parse_StopsAtFirstOfPipelined(void)
{
	static const char first[] = "GET /a HTTP/1.1\r\n\r\n";
	static const char both[] = "GET /a HTTP/1.1\r\n\r\nGET /b HTTP/1.1\r\n\r\n";
	http_parsed_request req;
	size_t consumed;

	CHECK(PARSE_REQ(&req, both, &consumed) == HTTP_PARSE_OK);
	CHECK_SLICE(req.pub.path, "/a");
	CHECK_SIZE(consumed, LITLEN(first));

	/* The rest parses as the second request. */
	CHECK(http_request_parse(&req, (const uint8_t *)both + consumed,
	                         LITLEN(both) - consumed, &consumed) == HTTP_PARSE_OK);
	CHECK_SLICE(req.pub.path, "/b");
}

static void test_http_request_parse_ResetsBetweenRequests(void)
{
	http_parsed_request req;
	size_t consumed;

	CHECK(PARSE_REQ(&req, "POST / HTTP/1.1\r\nA: 1\r\nContent-Length: 2\r\n\r\nhi", &consumed)
	      == HTTP_PARSE_OK);
	CHECK_SIZE(req.headers.count, 2);

	/* Reusing req must not keep the previous request's headers or body. */
	CHECK(PARSE_REQ(&req, "GET / HTTP/1.1\r\n\r\n", &consumed) == HTTP_PARSE_OK);
	CHECK_SIZE(req.headers.count, 0);
	CHECK_SIZE(req.pub.body.len, 0);
}

static void test_http_request_parse_MapsErrors(void)
{
	http_parsed_request req;
	size_t consumed;

	CHECK(PARSE_REQ(&req, "GET  / HTTP/1.1\r\n\r\n", &consumed) == HTTP_PARSE_ERROR);
	CHECK(PARSE_REQ(&req, "GET / HTTP/1.1\r\nHost : x\r\n\r\n", &consumed) == HTTP_PARSE_ERROR);
	CHECK(PARSE_REQ(&req, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", &consumed)
	      == HTTP_PARSE_UNSUPPORTED);
	CHECK(PARSE_REQ(&req, "POST / HTTP/1.1\r\nContent-Length: 1048577\r\n\r\n", &consumed)
	      == HTTP_PARSE_BODY_TOO_LARGE);
	CHECK_SIZE(consumed, 0);
}

static void test_http_request_parse_RejectsOversizedHead(void)
{
	static char buf[HTTP_MAX_HEADER_BYTES + 64];
	http_parsed_request req;
	size_t consumed;
	size_t n = (size_t)snprintf(buf, sizeof buf, "GET / HTTP/1.1\r\nX-Big: ");

	/* A head that's still unterminated past the limit can't become valid. */
	memset(buf + n, 'a', sizeof buf - n);
	CHECK(http_request_parse(&req, (const uint8_t *)buf, sizeof buf, &consumed)
	      == HTTP_PARSE_HEADERS_TOO_LARGE);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== Test parser.c ==\n");

	SECTION("parse_size_t");
	RUN(test_parse_size_t_ParsesDigits);
	RUN(test_parse_size_t_RejectsNonDigits);
	RUN(test_parse_size_t_RejectsOverflow);

	SECTION("http_parse_request_line");
	RUN(test_http_parse_request_line_SplitsParts);
	RUN(test_http_parse_request_line_AcceptsAnyTokenMethod);
	RUN(test_http_parse_request_line_RequiresSingleSpaces);
	RUN(test_http_parse_request_line_RejectsWrongPartCount);
	RUN(test_http_parse_request_line_ValidatesMethodAndVersion);

	SECTION("http_parse_status_line");
	RUN(test_http_parse_status_line_SplitsParts);
	RUN(test_http_parse_status_line_AllowsEmptyReason);
	RUN(test_http_parse_status_line_RejectsBadStatus);

	SECTION("http_parse_field_line");
	RUN(test_http_parse_field_line_SplitsNameAndValue);
	RUN(test_http_parse_field_line_TrimsValueWhitespace);
	RUN(test_http_parse_field_line_AllowsEmptyValue);
	RUN(test_http_parse_field_line_RejectsBadName);
	RUN(test_http_parse_field_line_RejectsControlCharsInValue);

	SECTION("http_parse_fields");
	RUN(test_http_parse_fields_ParsesUntilEmptyLine);
	RUN(test_http_parse_fields_AcceptsNoFields);
	RUN(test_http_parse_fields_KeepsRepeatedFields);
	RUN(test_http_parse_fields_RejectsBadLineEndings);
	RUN(test_http_parse_fields_RejectsObsFold);
	RUN(test_http_parse_fields_RejectsTooManyFields);

	SECTION("http_split_target");
	RUN(test_http_split_target_SplitsAtFirstQuestionMark);
	RUN(test_http_split_target_HandlesNoOrEmptyQuery);

	SECTION("http_body_length");
	RUN(test_http_body_length_ReadsContentLength);
	RUN(test_http_body_length_DefaultsByMessageKind);
	RUN(test_http_body_length_RejectsInvalidContentLength);
	RUN(test_http_body_length_HandlesRepeatedContentLength);
	RUN(test_http_body_length_EnforcesLimitPerKind);
	RUN(test_http_body_length_HandlesTransferEncoding);

	SECTION("http_request_parse");
	RUN(test_http_request_parse_ParsesGet);
	RUN(test_http_request_parse_ReadsContentLengthBody);
	RUN(test_http_request_parse_ReportsIncomplete);
	RUN(test_http_request_parse_StopsAtFirstOfPipelined);
	RUN(test_http_request_parse_ResetsBetweenRequests);
	RUN(test_http_request_parse_MapsErrors);
	RUN(test_http_request_parse_RejectsOversizedHead);

	// TODO (SPEC step 7)
	// SECTION("http_response_parse");

	return TEST_SUMMARY();
}
