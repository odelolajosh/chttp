#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "http.h"
#include "http_internal.h"
#include "test.h"

/*
 * These tests check behavior only through what http_response_send writes,
 * so they don't depend on how the response stores headers or the body.
 *
 * Return values follow the HTTP_OK / HTTP_ERR_* convention:
 *   HTTP_OK             success
 *   HTTP_ERR_INVALID    bad header name or value (nothing changes)
 *   HTTP_ERR_TOO_LARGE  header storage full, or body over the cap
 */

/* ------------------------------------------------------------------------ */
/* Fixture: a response whose output goes to a temporary file                */
/* ------------------------------------------------------------------------ */

typedef struct {
	FILE *f;
	int fd;
	http_response *res;
} fixture;

/* Large enough for every response here. A response that should have been
 * replaced by a 500 but wasn't gets truncated to this, which still fails
 * its status check instead of hanging. */
static uint8_t out_buf[1 << 18];

static int setup(fixture *fx)
{
	fx->f = tmpfile();
	if (!fx->f)
		return 0;
	fx->fd = fileno(fx->f);
	fx->res = http_response_new();
	return fx->res != NULL;
}

static void teardown(fixture *fx)
{
	http_response_free(fx->res);
	fclose(fx->f);
}

/* Send the response and return everything written. *rc gets send's result. */
static http_slice sent(fixture *fx, int *rc)
{
	size_t n = 0;
	ssize_t r;

	*rc = http_response_send(fx->res, fx->fd);
	lseek(fx->fd, 0, SEEK_SET);
	while (n < sizeof out_buf &&
	       (r = read(fx->fd, out_buf + n, sizeof out_buf - n)) > 0)
		n += (size_t)r;

	return (http_slice){ out_buf, n };
}

/* ------------------------------------------------------------------------ */
/* Helpers to pick a sent response apart                                    */
/* ------------------------------------------------------------------------ */

/* Offset of the first "\r\n\r\n" in s, or s.len if there is none. */
static size_t head_len(http_slice s)
{
	for (size_t i = 0; i + 3 < s.len; i++)
		if (memcmp(s.p + i, "\r\n\r\n", 4) == 0)
			return i;
	return s.len;
}

static http_slice body_of(http_slice s)
{
	size_t h = head_len(s);

	if (h + 4 > s.len)
		return (http_slice){0};
	return (http_slice){ s.p + h + 4, s.len - h - 4 };
}

static int status_of(http_slice s)
{
	/* "HTTP/1.1 NNN" */
	if (s.len < 12 || memcmp(s.p, "HTTP/1.1 ", 9) != 0)
		return -1;
	return (s.p[9] - '0') * 100 + (s.p[10] - '0') * 10 + (s.p[11] - '0');
}

/* The idx-th (0-based) header field line in the head, as name and value.
 * Values are taken after ": " exactly as sent. Returns 0 past the end. */
static int nth_field(http_slice s, size_t idx, http_slice *name, http_slice *value)
{
	size_t h = head_len(s);
	size_t i = 0, k = 0;

	/* Skip the status line. */
	while (i + 1 < h && !(s.p[i] == '\r' && s.p[i + 1] == '\n'))
		i++;
	i += 2;

	while (i < h) {
		size_t start = i, colon = 0;

		while (i + 1 < h + 2 && !(s.p[i] == '\r' && s.p[i + 1] == '\n')) {
			if (!colon && s.p[i] == ':')
				colon = i;
			i++;
		}
		if (k++ == idx) {
			if (!colon || colon + 2 > i)
				return 0;
			*name = (http_slice){ s.p + start, colon - start };
			*value = (http_slice){ s.p + colon + 2, i - colon - 2 };
			return 1;
		}
		i += 2;
	}
	return 0;
}

/* How many times the header `name` (any case) appears. */
static size_t count_field(http_slice s, const char *name)
{
	http_slice n, v;
	size_t count = 0;

	for (size_t i = 0; nth_field(s, i, &n, &v); i++)
		if (http_slice_eq_str_ci(n, name))
			count++;
	return count;
}

/* Value of the which-th occurrence of `name` (any case); empty if missing. */
static http_slice field(http_slice s, const char *name, size_t which)
{
	http_slice n, v;

	for (size_t i = 0; nth_field(s, i, &n, &v); i++)
		if (http_slice_eq_str_ci(n, name) && which-- == 0)
			return v;
	return (http_slice){0};
}

/* Position of `name` among all header lines, or -1 if missing. */
static long position_of(http_slice s, const char *name)
{
	http_slice n, v;

	for (size_t i = 0; nth_field(s, i, &n, &v); i++)
		if (http_slice_eq_str_ci(n, name))
			return (long)i;
	return -1;
}

/* A NUL-terminated string of `len` copies of c. Caller frees. */
static char *repeat(char c, size_t len)
{
	char *s = malloc(len + 1);

	if (s) {
		memset(s, c, len);
		s[len] = '\0';
	}
	return s;
}

#define SETUP(fx) do { if (!setup(&(fx))) FAIL_HERE("setup failed"); } while (0)

/* ------------------------------------------------------------------------ */
/* http_response_set_header                                                 */
/* ------------------------------------------------------------------------ */

static void test_http_response_set_header_SendsHeader(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "X-Request-Id", "42"), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_INT(rc, HTTP_OK);
	CHECK_SIZE(count_field(out, "X-Request-Id"), 1);
	v = field(out, "X-Request-Id", 0);
	CHECK_SLICE(v, "42");

	teardown(&fx);
}

static void test_http_response_set_header_KeepsNameCase(void)
{
	fixture fx;
	int rc;
	http_slice out, n, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "x-CuStOm", "v"), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK(nth_field(out, (size_t)position_of(out, "x-custom"), &n, &v));
	CHECK_SLICE(n, "x-CuStOm");

	teardown(&fx);
}

static void test_http_response_set_header_ReplacesExisting(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "first"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "second"), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-A"), 1);
	v = field(out, "X-A", 0);
	CHECK_SLICE(v, "second");

	teardown(&fx);
}

static void test_http_response_set_header_ReplacesCaseInsensitively(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "Content-Type", "text/html"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "content-type", "text/plain"), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "Content-Type"), 1);
	v = field(out, "Content-Type", 0);
	CHECK_SLICE(v, "text/plain");

	teardown(&fx);
}

static void test_http_response_set_header_ReplacesEveryRepeat(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_add_header(fx.res, "X-A", "1"), HTTP_OK);
	CHECK_INT(http_response_add_header(fx.res, "X-A", "2"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "3"), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-A"), 1);
	v = field(out, "X-A", 0);
	CHECK_SLICE(v, "3");

	teardown(&fx);
}

static void test_http_response_set_header_LeavesOtherHeadersAlone(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "a"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-B", "b"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-C", "c"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-B", "bb"), HTTP_OK);

	out = sent(&fx, &rc);
	v = field(out, "X-A", 0);
	CHECK_SLICE(v, "a");
	v = field(out, "X-B", 0);
	CHECK_SLICE(v, "bb");
	v = field(out, "X-C", 0);
	CHECK_SLICE(v, "c");

	teardown(&fx);
}

/* Recommended behavior: a replaced header moves to the end. Delete this
 * test if you decide replaced headers keep their position instead. */
static void test_http_response_set_header_MovesReplacedHeaderToEnd(void)
{
	fixture fx;
	int rc;
	http_slice out;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "1"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-B", "2"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "3"), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK(position_of(out, "X-B") >= 0);
	CHECK(position_of(out, "X-B") < position_of(out, "X-A"));

	teardown(&fx);
}

static void test_http_response_set_header_TrimsValue(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "X-A", " \t padded \t "), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-B", "in  side"), HTTP_OK);

	out = sent(&fx, &rc);
	v = field(out, "X-A", 0);
	CHECK_SLICE(v, "padded");
	v = field(out, "X-B", 0);
	CHECK_SLICE(v, "in  side");     /* inner whitespace is kept */

	teardown(&fx);
}

static void test_http_response_set_header_AllowsEmptyValue(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "X-Empty", ""), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-Blank", "   "), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-Empty"), 1);
	v = field(out, "X-Empty", 0);
	CHECK_SIZE(v.len, 0);
	v = field(out, "X-Blank", 0);
	CHECK_SIZE(v.len, 0);

	teardown(&fx);
}

static void test_http_response_set_header_RejectsInvalidName(void)
{
	static const char *bad[] = {
		"",                 /* empty */
		"Bad Name",         /* space */
		"Bad:Name",         /* colon */
		"Bad\tName",
		"X\r\nInjected",    /* CRLF */
		"(comment)",        /* delimiters aren't tchars */
		"caf\xC3\xA9",      /* non-ASCII */
	};
	fixture fx;
	int rc;
	http_slice out;

	SETUP(fx);
	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		if (http_response_set_header(fx.res, bad[i], "v") != HTTP_ERR_INVALID)
			FAIL_HERE("accepted name \"%s\"", bad[i]);
	}

	/* None of them made it into the response. */
	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "Injected"), 0);
	CHECK_SIZE(count_field(out, "Bad Name"), 0);

	teardown(&fx);
}

static void test_http_response_set_header_RejectsInvalidValue(void)
{
	static const char *bad[] = {
		"a\r\nSet-Cookie: admin=1",   /* header injection */
		"a\rb",                       /* bare CR */
		"a\nb",                       /* bare LF */
		"a\x01" "b",                  /* control character */
		"a\x7F" "b",                  /* DEL */
	};
	fixture fx;
	int rc;
	http_slice out;

	SETUP(fx);
	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		if (http_response_set_header(fx.res, "X-Bad", bad[i]) != HTTP_ERR_INVALID)
			FAIL_HERE("accepted value #%zu", i);
	}

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-Bad"), 0);
	CHECK_SIZE(count_field(out, "Set-Cookie"), 0);

	teardown(&fx);
}

static void test_http_response_set_header_InvalidKeepsExistingValue(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "good"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "bad\r\n"), HTTP_ERR_INVALID);

	/* Validation happens before the old value is removed. */
	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-A"), 1);
	v = field(out, "X-A", 0);
	CHECK_SLICE(v, "good");

	teardown(&fx);
}

static void test_http_response_set_header_IgnoresContentLength(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "content-length", "999"), HTTP_OK);
	CHECK_INT(http_response_write(fx.res, "hi", 2), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "Content-Length"), 1);
	v = field(out, "Content-Length", 0);
	CHECK_SLICE(v, "2");

	teardown(&fx);
}

static void test_http_response_set_header_ReportsFullStorage(void)
{
	/* Each value is a quarter of the store, so it fills within 4 calls. */
	size_t vlen = HTTP_RESPONSE_HDR_BYTES / 4;
	char *value = repeat('v', vlen);
	char name[16];
	fixture fx;
	int rc = HTTP_OK;
	int i;

	SETUP(fx);
	CHECK_NOT_NULL(value);

	for (i = 0; i < 8 && rc == HTTP_OK; i++) {
		snprintf(name, sizeof name, "X-%d", i);
		rc = http_response_set_header(fx.res, name, value);
	}
	CHECK_INT(rc, HTTP_ERR_TOO_LARGE);

	free(value);
	teardown(&fx);
}

static void test_http_response_set_header_ReusesSpaceOfReplacedValues(void)
{
	/* Two of these don't fit in the store at once, so the second set only
	 * succeeds if the first value's bytes are reclaimed. */
	size_t vlen = HTTP_RESPONSE_HDR_BYTES * 3 / 4;
	char *a = repeat('a', vlen);
	char *b = repeat('b', vlen);
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_NOT_NULL(a);
	CHECK_NOT_NULL(b);

	CHECK_INT(http_response_set_header(fx.res, "X-Big", a), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-Big", b), HTTP_OK);
	/* And again, so reclaiming works more than once. */
	CHECK_INT(http_response_set_header(fx.res, "X-Big", a), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-Big"), 1);
	v = field(out, "X-Big", 0);
	CHECK_SLICE(v, a);

	free(a);
	free(b);
	teardown(&fx);
}

static void test_http_response_set_header_KeepsOthersIntactWhenReclaiming(void)
{
	/* X-Mid sits between two small headers. Replacing it with another big
	 * value forces its old bytes to be reclaimed, which moves X-After's
	 * bytes. Both small headers must still read back correctly. */
	size_t vlen = HTTP_RESPONSE_HDR_BYTES * 2 / 3;
	char *big1 = repeat('1', vlen);
	char *big2 = repeat('2', vlen);
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_NOT_NULL(big1);
	CHECK_NOT_NULL(big2);

	CHECK_INT(http_response_set_header(fx.res, "X-Before", "before"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-Mid", big1), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-After", "after"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-Mid", big2), HTTP_OK);

	out = sent(&fx, &rc);
	v = field(out, "X-Before", 0);
	CHECK_SLICE(v, "before");
	v = field(out, "X-After", 0);
	CHECK_SLICE(v, "after");
	v = field(out, "X-Mid", 0);
	CHECK_SLICE(v, big2);

	free(big1);
	free(big2);
	teardown(&fx);
}

/* ------------------------------------------------------------------------ */
/* http_response_add_header                                                 */
/* ------------------------------------------------------------------------ */

static void test_http_response_add_header_AppendsRepeatsInOrder(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_add_header(fx.res, "Set-Cookie", "a=1"), HTTP_OK);
	CHECK_INT(http_response_add_header(fx.res, "Set-Cookie", "b=2"), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "Set-Cookie"), 2);
	v = field(out, "Set-Cookie", 0);
	CHECK_SLICE(v, "a=1");
	v = field(out, "Set-Cookie", 1);
	CHECK_SLICE(v, "b=2");

	teardown(&fx);
}

static void test_http_response_add_header_KeepsValueFromSetHeader(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_set_header(fx.res, "X-A", "set"), HTTP_OK);
	CHECK_INT(http_response_add_header(fx.res, "x-a", "added"), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-A"), 2);
	v = field(out, "X-A", 0);
	CHECK_SLICE(v, "set");
	v = field(out, "X-A", 1);
	CHECK_SLICE(v, "added");

	teardown(&fx);
}

static void test_http_response_add_header_TrimsValue(void)
{
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_INT(http_response_add_header(fx.res, "X-A", "  v  "), HTTP_OK);

	out = sent(&fx, &rc);
	v = field(out, "X-A", 0);
	CHECK_SLICE(v, "v");

	teardown(&fx);
}

static void test_http_response_add_header_RejectsInvalidInput(void)
{
	fixture fx;
	int rc;
	http_slice out;

	SETUP(fx);
	CHECK_INT(http_response_add_header(fx.res, "Bad Name", "v"), HTTP_ERR_INVALID);
	CHECK_INT(http_response_add_header(fx.res, "", "v"), HTTP_ERR_INVALID);
	CHECK_INT(http_response_add_header(fx.res, "X-A", "a\r\nX-Injected: 1"), HTTP_ERR_INVALID);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-A"), 0);
	CHECK_SIZE(count_field(out, "X-Injected"), 0);

	teardown(&fx);
}

static void test_http_response_add_header_ReportsTooManyHeaders(void)
{
	fixture fx;
	char name[16];
	int i;

	SETUP(fx);

	/* Short names and values, so only the header count can run out. */
	for (i = 0; i < HTTP_MAX_HEADERS; i++) {
		snprintf(name, sizeof name, "X-%d", i);
		if (http_response_add_header(fx.res, name, "v") != HTTP_OK)
			FAIL_HERE("header %d of %d rejected", i + 1, HTTP_MAX_HEADERS);
	}
	CHECK_INT(http_response_add_header(fx.res, "X-One-Too-Many", "v"), HTTP_ERR_TOO_LARGE);

	teardown(&fx);
}

static void test_http_response_add_header_FailureChangesNothing(void)
{
	size_t vlen = HTTP_RESPONSE_HDR_BYTES;   /* can never fit */
	char *huge = repeat('h', vlen);
	fixture fx;
	int rc;
	http_slice out, v;

	SETUP(fx);
	CHECK_NOT_NULL(huge);
	CHECK_INT(http_response_add_header(fx.res, "X-A", "kept"), HTTP_OK);
	CHECK_INT(http_response_add_header(fx.res, "X-Huge", huge), HTTP_ERR_TOO_LARGE);

	out = sent(&fx, &rc);
	CHECK_SIZE(count_field(out, "X-Huge"), 0);
	v = field(out, "X-A", 0);
	CHECK_SLICE(v, "kept");

	free(huge);
	teardown(&fx);
}

/* ------------------------------------------------------------------------ */
/* http_response_write                                                      */
/* ------------------------------------------------------------------------ */

static void test_http_response_write_AppendsInOrder(void)
{
	fixture fx;
	int rc;
	http_slice out, b, v;

	SETUP(fx);
	CHECK_INT(http_response_write(fx.res, "hello", 5), HTTP_OK);
	CHECK_INT(http_response_write(fx.res, ", ", 2), HTTP_OK);
	CHECK_INT(http_response_write(fx.res, "world", 5), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_INT(rc, HTTP_OK);
	CHECK_INT(status_of(out), 200);
	b = body_of(out);
	CHECK_SLICE(b, "hello, world");
	v = field(out, "Content-Length", 0);
	CHECK_SLICE(v, "12");

	teardown(&fx);
}

static void test_http_response_write_ZeroLengthIsNoop(void)
{
	fixture fx;
	int rc;
	http_slice out, b, v;

	SETUP(fx);
	CHECK_INT(http_response_write(fx.res, NULL, 0), HTTP_OK);
	CHECK_INT(http_response_write(fx.res, "x", 0), HTTP_OK);

	out = sent(&fx, &rc);
	b = body_of(out);
	CHECK_SIZE(b.len, 0);
	v = field(out, "Content-Length", 0);
	CHECK_SLICE(v, "0");

	teardown(&fx);
}

static void test_http_response_write_KeepsBinaryBytes(void)
{
	static const uint8_t data[] = { 'a', 0x00, 'b', 0xFF, '\r', '\n' };
	fixture fx;
	int rc;
	http_slice out, b;

	SETUP(fx);
	CHECK_INT(http_response_write(fx.res, data, sizeof data), HTTP_OK);

	out = sent(&fx, &rc);
	b = body_of(out);
	CHECK_SIZE(b.len, sizeof data);
	CHECK_MEM(b.p, data, sizeof data);

	teardown(&fx);
}

static void test_http_response_write_GrowsAcrossManyWrites(void)
{
	/* 100 KiB in uneven pieces: forces the body buffer to grow many times. */
	enum { TOTAL = 100 * 1024 };
	static uint8_t expect[TOTAL];
	fixture fx;
	int rc;
	size_t off = 0, piece = 1;
	http_slice out, b;

	SETUP(fx);
	for (size_t i = 0; i < TOTAL; i++)
		expect[i] = (uint8_t)(i * 7 % 251);

	while (off < TOTAL) {
		size_t n = piece < TOTAL - off ? piece : TOTAL - off;
		if (http_response_write(fx.res, expect + off, n) != HTTP_OK)
			FAIL_HERE("write failed at offset %zu", off);
		off += n;
		piece = piece * 3 + 1;      /* 1, 4, 13, 40, ... */
	}

	out = sent(&fx, &rc);
	b = body_of(out);
	CHECK_SIZE(b.len, TOTAL);
	CHECK_MEM(b.p, expect, TOTAL);

	teardown(&fx);
}

static void test_http_response_write_AcceptsExactlyTheCap(void)
{
	uint8_t *data = malloc(HTTP_MAX_RESPONSE_BODY);
	fixture fx;

	SETUP(fx);
	CHECK_NOT_NULL(data);
	memset(data, 'x', HTTP_MAX_RESPONSE_BODY);

	CHECK_INT(http_response_write(fx.res, data, HTTP_MAX_RESPONSE_BODY - 1), HTTP_OK);
	CHECK_INT(http_response_write(fx.res, data, 1), HTTP_OK);     /* exactly the cap */
	CHECK_INT(http_response_write(fx.res, data, 1), HTTP_ERR_TOO_LARGE);

	free(data);
	teardown(&fx);
}

static void test_http_response_write_RejectsOverCapInOneCall(void)
{
	uint8_t *data = malloc(HTTP_MAX_RESPONSE_BODY + 1);
	fixture fx;

	SETUP(fx);
	CHECK_NOT_NULL(data);
	memset(data, 'x', HTTP_MAX_RESPONSE_BODY + 1);

	CHECK_INT(http_response_write(fx.res, data, HTTP_MAX_RESPONSE_BODY + 1), HTTP_ERR_TOO_LARGE);

	free(data);
	teardown(&fx);
}

static void test_http_response_write_RejectsLengthThatWouldOverflow(void)
{
	/* body.len + len must be checked without wrapping around. The data is
	 * never read: the length alone has to be rejected. */
	fixture fx;

	SETUP(fx);
	CHECK_INT(http_response_write(fx.res, "abc", 3), HTTP_OK);
	CHECK_INT(http_response_write(fx.res, "x", SIZE_MAX), HTTP_ERR_TOO_LARGE);
	CHECK_INT(http_response_write(fx.res, "x", SIZE_MAX - 2), HTTP_ERR_TOO_LARGE);

	teardown(&fx);
}

static void test_http_response_write_FailedWriteSends500(void)
{
	/* SPEC 5.3: a handler that returns after a failed write gets a 500,
	 * not the partial body. */
	uint8_t *data = malloc(HTTP_MAX_RESPONSE_BODY);
	fixture fx;
	int rc;
	http_slice out, b;

	SETUP(fx);
	CHECK_NOT_NULL(data);
	memset(data, 'x', HTTP_MAX_RESPONSE_BODY);

	CHECK_INT(http_response_write(fx.res, "partial", 7), HTTP_OK);
	CHECK_INT(http_response_write(fx.res, data, HTTP_MAX_RESPONSE_BODY), HTTP_ERR_TOO_LARGE);

	out = sent(&fx, &rc);
	CHECK_INT(status_of(out), 500);
	b = body_of(out);
	CHECK(b.len < 7 || memcmp(b.p, "partial", 7) != 0);

	free(data);
	teardown(&fx);
}

/* ------------------------------------------------------------------------ */
/* http_response_printf                                                     */
/* ------------------------------------------------------------------------ */

static void test_http_response_printf_FormatsAndAppends(void)
{
	fixture fx;
	int rc;
	http_slice out, b;

	SETUP(fx);
	CHECK_INT(http_response_write(fx.res, "x=", 2), HTTP_OK);
	CHECK_INT(http_response_printf(fx.res, "%d, %s, %c", 42, "ok", '!'), HTTP_OK);
	CHECK_INT(http_response_printf(fx.res, " [%5.1f]", 3.14159), HTTP_OK);

	out = sent(&fx, &rc);
	b = body_of(out);
	CHECK_SLICE(b, "x=42, ok, ! [  3.1]");

	teardown(&fx);
}

static void test_http_response_printf_DoesNotAppendNul(void)
{
	fixture fx;
	int rc;
	http_slice out, b, v;

	SETUP(fx);
	CHECK_INT(http_response_printf(fx.res, "%s", "ab"), HTTP_OK);
	CHECK_INT(http_response_printf(fx.res, "%s", "cd"), HTTP_OK);

	out = sent(&fx, &rc);
	b = body_of(out);
	CHECK_SLICE(b, "abcd");             /* not "ab\0cd\0" */
	v = field(out, "Content-Length", 0);
	CHECK_SLICE(v, "4");

	teardown(&fx);
}

static void test_http_response_printf_EmptyResultIsOk(void)
{
	fixture fx;
	int rc;
	http_slice out, b;

	SETUP(fx);
	CHECK_INT(http_response_printf(fx.res, "%s", ""), HTTP_OK);

	out = sent(&fx, &rc);
	b = body_of(out);
	CHECK_SIZE(b.len, 0);

	teardown(&fx);
}

static void test_http_response_printf_HandlesLongOutput(void)
{
	/* Longer than any reasonable fixed-size stack buffer, which also
	 * checks that the va_list survives being used twice (va_copy). */
	size_t len = 10000;
	char *s = repeat('z', len);
	fixture fx;
	int rc;
	http_slice out, b;

	SETUP(fx);
	CHECK_NOT_NULL(s);
	CHECK_INT(http_response_printf(fx.res, "<%s|%d>", s, 7), HTTP_OK);

	out = sent(&fx, &rc);
	b = body_of(out);
	CHECK_SIZE(b.len, len + 4);
	CHECK(b.len == len + 4 && b.p[0] == '<' && b.p[len + 1] == '|' &&
	      memcmp(b.p + len + 2, "7>", 2) == 0);

	free(s);
	teardown(&fx);
}

static void test_http_response_printf_AccumulatesManyCalls(void)
{
	static char expect[8192];
	fixture fx;
	int rc;
	size_t n = 0;
	http_slice out, b;

	SETUP(fx);
	for (int i = 0; i < 1000; i++) {
		CHECK_INT(http_response_printf(fx.res, "%d,", i), HTTP_OK);
		n += (size_t)snprintf(expect + n, sizeof expect - n, "%d,", i);
	}

	out = sent(&fx, &rc);
	b = body_of(out);
	CHECK_SIZE(b.len, n);
	CHECK_MEM(b.p, expect, n);

	teardown(&fx);
}

static void test_http_response_printf_RespectsCap(void)
{
	uint8_t *data = malloc(HTTP_MAX_RESPONSE_BODY);
	fixture fx;

	SETUP(fx);
	CHECK_NOT_NULL(data);
	memset(data, 'x', HTTP_MAX_RESPONSE_BODY);

	/* 5 bytes of room left; 10 bytes of output doesn't fit. */
	CHECK_INT(http_response_write(fx.res, data, HTTP_MAX_RESPONSE_BODY - 5), HTTP_OK);
	CHECK_INT(http_response_printf(fx.res, "%s", "0123456789"), HTTP_ERR_TOO_LARGE);

	free(data);
	teardown(&fx);
}

static void test_http_response_printf_FillsExactlyToCap(void)
{
	uint8_t *data = malloc(HTTP_MAX_RESPONSE_BODY);
	fixture fx;

	SETUP(fx);
	CHECK_NOT_NULL(data);
	memset(data, 'x', HTTP_MAX_RESPONSE_BODY);

	/* The terminating NUL vsnprintf writes must not count against the cap. */
	CHECK_INT(http_response_write(fx.res, data, HTTP_MAX_RESPONSE_BODY - 5), HTTP_OK);
	CHECK_INT(http_response_printf(fx.res, "%s", "01234"), HTTP_OK);

	free(data);
	teardown(&fx);
}

/* ------------------------------------------------------------------------ */
/* http_response_send                                                       */
/* ------------------------------------------------------------------------ */

static void test_http_response_send_WritesStatusHeadersAndBody(void)
{
	fixture fx;
	int rc;
	http_slice out;

	SETUP(fx);
	http_response_set_status(fx.res, HTTP_STATUS_NOT_FOUND);
	CHECK_INT(http_response_set_header(fx.res, "Content-Type", "text/plain"), HTTP_OK);
	CHECK_INT(http_response_set_header(fx.res, "X-Request-Id", "42"), HTTP_OK);
	CHECK_INT(http_response_write(fx.res, "not here", 8), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_INT(rc, HTTP_OK);
	CHECK_SLICE(out,
		"HTTP/1.1 404 Not Found\r\n"
		"Content-Type: text/plain\r\n"
		"X-Request-Id: 42\r\n"
		"Content-Length: 8\r\n"
		"\r\n"
		"not here");

	teardown(&fx);
}

static void test_http_response_send_BodyLargerThanWriteBuffer(void)
{
	/* The writer buffers 1 KiB at a time; 3000 bytes forces several
	 * flushes, including one that splits the body mid-buffer. */
	static uint8_t body[3000];
	fixture fx;
	int rc;
	http_slice out, b;

	SETUP(fx);
	for (size_t i = 0; i < sizeof body; i++)
		body[i] = (uint8_t)(i % 251);
	CHECK_INT(http_response_write(fx.res, body, sizeof body), HTTP_OK);

	out = sent(&fx, &rc);
	CHECK_INT(rc, HTTP_OK);
	b = body_of(out);
	CHECK_SIZE(b.len, sizeof body);
	CHECK_MEM(b.p, body, sizeof body);

	teardown(&fx);
}

static void test_http_response_send_ReturnsErrorOnBadFd(void)
{
	http_response *res = http_response_new();

	CHECK_NOT_NULL(res);
	CHECK_INT(http_response_write(res, "x", 1), HTTP_OK);
	CHECK(http_response_send(res, -1) < 0);

	http_response_free(res);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== Test response.c ==\n");

	SECTION("http_response_set_header");
	RUN(test_http_response_set_header_SendsHeader);
	RUN(test_http_response_set_header_KeepsNameCase);
	RUN(test_http_response_set_header_ReplacesExisting);
	RUN(test_http_response_set_header_ReplacesCaseInsensitively);
	RUN(test_http_response_set_header_ReplacesEveryRepeat);
	RUN(test_http_response_set_header_LeavesOtherHeadersAlone);
	RUN(test_http_response_set_header_MovesReplacedHeaderToEnd);
	RUN(test_http_response_set_header_TrimsValue);
	RUN(test_http_response_set_header_AllowsEmptyValue);
	RUN(test_http_response_set_header_RejectsInvalidName);
	RUN(test_http_response_set_header_RejectsInvalidValue);
	RUN(test_http_response_set_header_InvalidKeepsExistingValue);
	RUN(test_http_response_set_header_IgnoresContentLength);
	RUN(test_http_response_set_header_ReportsFullStorage);
	RUN(test_http_response_set_header_ReusesSpaceOfReplacedValues);
	RUN(test_http_response_set_header_KeepsOthersIntactWhenReclaiming);

	SECTION("http_response_add_header");
	RUN(test_http_response_add_header_AppendsRepeatsInOrder);
	RUN(test_http_response_add_header_KeepsValueFromSetHeader);
	RUN(test_http_response_add_header_TrimsValue);
	RUN(test_http_response_add_header_RejectsInvalidInput);
	RUN(test_http_response_add_header_ReportsTooManyHeaders);
	RUN(test_http_response_add_header_FailureChangesNothing);

	SECTION("http_response_write");
	RUN(test_http_response_write_AppendsInOrder);
	RUN(test_http_response_write_ZeroLengthIsNoop);
	RUN(test_http_response_write_KeepsBinaryBytes);
	RUN(test_http_response_write_GrowsAcrossManyWrites);
	RUN(test_http_response_write_AcceptsExactlyTheCap);
	RUN(test_http_response_write_RejectsOverCapInOneCall);
	RUN(test_http_response_write_RejectsLengthThatWouldOverflow);
	RUN(test_http_response_write_FailedWriteSends500);

	SECTION("http_response_printf");
	RUN(test_http_response_printf_FormatsAndAppends);
	RUN(test_http_response_printf_DoesNotAppendNul);
	RUN(test_http_response_printf_EmptyResultIsOk);
	RUN(test_http_response_printf_HandlesLongOutput);
	RUN(test_http_response_printf_AccumulatesManyCalls);
	RUN(test_http_response_printf_RespectsCap);
	RUN(test_http_response_printf_FillsExactlyToCap);

	SECTION("http_response_send");
	RUN(test_http_response_send_WritesStatusHeadersAndBody);
	RUN(test_http_response_send_BodyLargerThanWriteBuffer);
	RUN(test_http_response_send_ReturnsErrorOnBadFd);

	return TEST_SUMMARY();
}
