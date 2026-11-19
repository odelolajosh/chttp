#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "http_internal.h"
#include "test.h"

/* Slice over a string literal, without its terminating NUL. Works for
 * literals with embedded NULs too, since it uses sizeof, not strlen. */
#define SL(s) ((http_slice){ (const uint8_t *)(s), sizeof(s) - 1 })

/* ------------------------------------------------------------------------ */
/* ascii_tolower                                                            */
/* ------------------------------------------------------------------------ */

static void test_ascii_tolower_LowersOnlyAsciiUppercase(void)
{
	CHECK_INT(ascii_tolower('A'), 'a');
	CHECK_INT(ascii_tolower('Z'), 'z');
	CHECK_INT(ascii_tolower('a'), 'a');
	CHECK_INT(ascii_tolower('0'), '0');

	/* The characters just outside 'A'..'Z' are unchanged. */
	CHECK_INT(ascii_tolower('@'), '@');
	CHECK_INT(ascii_tolower('['), '[');

	/* No locale behavior: Latin-1 'À' (0xC0) is not lowered to 'à' (0xE0). */
	CHECK_INT(ascii_tolower(0xC0), 0xC0);
	CHECK_INT(ascii_tolower(EOF), EOF);
}

/* ------------------------------------------------------------------------ */
/* http_slice_make                                                          */
/* ------------------------------------------------------------------------ */

static void test_http_slice_make_PointsIntoBuffer(void)
{
	const uint8_t buf[] = "abcdefgh";
	http_slice s;

	CHECK(http_slice_make(&s, buf, LITLEN(buf), 2, 3));
	CHECK(s.p == buf + 2);            /* zero-copy */
	CHECK_SIZE(s.len, 3);
	CHECK_SLICE(s, "cde");

	CHECK(http_slice_make(&s, buf, LITLEN(buf), 0, LITLEN(buf)));
	CHECK_SLICE(s, "abcdefgh");       /* the whole buffer */
}

static void test_http_slice_make_AllowsEmptySliceAtEnd(void)
{
	const uint8_t buf[] = "abc";
	http_slice s;

	CHECK(http_slice_make(&s, buf, LITLEN(buf), LITLEN(buf), 0));
	CHECK(s.p == buf + LITLEN(buf));
	CHECK_SIZE(s.len, 0);
}

static void test_http_slice_make_RejectsOutOfBounds(void)
{
	const uint8_t buf[] = "abc";
	http_slice s = SL("untouched");

	CHECK(!http_slice_make(&s, buf, LITLEN(buf), 4, 0));   /* off past end */
	CHECK(!http_slice_make(&s, buf, LITLEN(buf), 1, 3));   /* len past end */
	CHECK(!http_slice_make(&s, buf, LITLEN(buf), 0, 4));

	/* off + len would wrap around to a small number. */
	CHECK(!http_slice_make(&s, buf, LITLEN(buf), 2, SIZE_MAX));

	CHECK_SLICE(s, "untouched");   /* *out is not written on failure */
}

/* ------------------------------------------------------------------------ */
/* http_slice_eq_str                                                        */
/* ------------------------------------------------------------------------ */

static void test_http_slice_eq_str_MatchesExactBytes(void)
{
	CHECK(http_slice_eq_str(SL("Host"), "Host"));
	CHECK(!http_slice_eq_str(SL("Host"), "host"));   /* case-sensitive */
	CHECK(!http_slice_eq_str(SL("Host"), "Hosx"));   /* 't' < 'x' */
	CHECK(!http_slice_eq_str(SL("Hosx"), "Host"));   /* 'x' > 't' */
}

static void test_http_slice_eq_str_RequiresSameLength(void)
{
	CHECK(!http_slice_eq_str(SL("Host"), "Hos"));    /* slice longer */
	CHECK(!http_slice_eq_str(SL("Hos"), "Host"));    /* literal longer */

	/* An embedded NUL doesn't end the slice. */
	CHECK(!http_slice_eq_str(SL("a\0b"), "a"));
}

static void test_http_slice_eq_str_HandlesEmpty(void)
{
	http_slice empty = {0};   /* NULL pointer, zero length */

	CHECK(http_slice_eq_str(empty, ""));
	CHECK(http_slice_eq_str(SL(""), ""));
	CHECK(!http_slice_eq_str(empty, "a"));
	CHECK(!http_slice_eq_str(SL("a"), ""));
}

/* ------------------------------------------------------------------------ */
/* http_slice_eq_str_ci                                                     */
/* ------------------------------------------------------------------------ */

static void test_http_slice_eq_str_ci_IgnoresAsciiCase(void)
{
	CHECK(http_slice_eq_str_ci(SL("Content-Length"), "content-length"));
	CHECK(http_slice_eq_str_ci(SL("content-length"), "CONTENT-LENGTH"));
	CHECK(http_slice_eq_str_ci(SL("cOnTeNt-LeNgTh"), "Content-Length"));
	CHECK(!http_slice_eq_str_ci(SL("Content-Length"), "Content-Lengths"));
	CHECK(!http_slice_eq_str_ci(SL("Content-Type"), "Content-Length"));
	CHECK(!http_slice_eq_str_ci(SL("a"), "B"));
	CHECK(!http_slice_eq_str_ci(SL("B"), "a"));
}

static void test_http_slice_eq_str_ci_OnlyFoldsLetters(void)
{
	/* '@' and '`' differ by 0x20 like 'A' and 'a', but aren't letters. */
	CHECK(!http_slice_eq_str_ci(SL("@"), "`"));
	CHECK(!http_slice_eq_str_ci(SL("["), "{"));

	/* Non-ASCII bytes are compared exactly: 0xC0 'À' vs 0xE0 'à'. */
	CHECK(!http_slice_eq_str_ci(SL("\xC0"), "\xE0"));
	CHECK(http_slice_eq_str_ci(SL("\xC0"), "\xC0"));
}

static void test_http_slice_eq_str_ci_HandlesEmpty(void)
{
	http_slice empty = {0};

	CHECK(http_slice_eq_str_ci(empty, ""));
	CHECK(!http_slice_eq_str_ci(empty, "a"));
}

/* ------------------------------------------------------------------------ */
/* http_slice_eq                                                            */
/* ------------------------------------------------------------------------ */

static void test_http_slice_eq_ComparesBytesNotPointers(void)
{
	const uint8_t a[] = "Host: x";
	const uint8_t b[] = "Host";

	/* Same bytes at different addresses. */
	CHECK(http_slice_eq((http_slice){ a, 4 }, (http_slice){ b, 4 }));
	CHECK(http_slice_eq(SL("Host"), SL("Host")));

	CHECK(!http_slice_eq(SL("Host"), SL("host")));   /* case-sensitive */
}

static void test_http_slice_eq_RejectsAnyByteDifference(void)
{
	/* Check both orders: the differing byte is smaller in one, larger
	 * in the other. A comparator that only catches one direction fails. */
	CHECK(!http_slice_eq(SL("a"), SL("b")));
	CHECK(!http_slice_eq(SL("b"), SL("a")));
	CHECK(!http_slice_eq(SL("HTTP/1.0"), SL("HTTP/1.1")));
	CHECK(!http_slice_eq(SL("HTTP/1.1"), SL("HTTP/1.0")));

	/* Difference in the first byte, and in the last. */
	CHECK(!http_slice_eq(SL("xbc"), SL("abc")));
	CHECK(!http_slice_eq(SL("abc"), SL("abx")));
}

static void test_http_slice_eq_RequiresSameLength(void)
{
	/* Repeated Content-Length values must be compared like this. */
	CHECK(!http_slice_eq(SL("5"), SL("10")));
	CHECK(!http_slice_eq(SL("10"), SL("5")));

	/* One is a prefix of the other. */
	CHECK(!http_slice_eq(SL("Host"), SL("Hos")));
	CHECK(!http_slice_eq(SL("Hos"), SL("Host")));

	/* An embedded NUL is just another byte. */
	CHECK(http_slice_eq(SL("a\0b"), SL("a\0b")));
	CHECK(!http_slice_eq(SL("a\0b"), SL("a\0c")));
	CHECK(!http_slice_eq(SL("a\0b"), SL("a")));
}

static void test_http_slice_eq_HandlesEmpty(void)
{
	http_slice empty = {0};   /* NULL pointer, zero length */

	CHECK(http_slice_eq(empty, empty));
	CHECK(http_slice_eq(empty, SL("")));     /* p differs, both empty */
	CHECK(http_slice_eq(SL(""), empty));
	CHECK(!http_slice_eq(empty, SL("a")));
	CHECK(!http_slice_eq(SL("a"), empty));
}

/* ------------------------------------------------------------------------ */
/* http_slice_eq_ci                                                         */
/* ------------------------------------------------------------------------ */

static void test_http_slice_eq_ci_IgnoresAsciiCase(void)
{
	CHECK(http_slice_eq_ci(SL("Content-Length"), SL("content-length")));
	CHECK(http_slice_eq_ci(SL("content-length"), SL("CONTENT-LENGTH")));
	CHECK(http_slice_eq_ci(SL("cOnTeNt-LeNgTh"), SL("Content-Length")));
	CHECK(!http_slice_eq_ci(SL("Content-Type"), SL("Content-Length")));
}

static void test_http_slice_eq_ci_RejectsAnyByteDifference(void)
{
	/* Both orders, as for http_slice_eq, and with case mixed in. */
	CHECK(!http_slice_eq_ci(SL("a"), SL("B")));
	CHECK(!http_slice_eq_ci(SL("B"), SL("a")));
	CHECK(!http_slice_eq_ci(SL("Host"), SL("HOSX")));
	CHECK(!http_slice_eq_ci(SL("HOSX"), SL("Host")));
}

static void test_http_slice_eq_ci_RequiresSameLength(void)
{
	CHECK(!http_slice_eq_ci(SL("Content-Length"), SL("content-lengths")));
	CHECK(!http_slice_eq_ci(SL("content-lengths"), SL("Content-Length")));
	CHECK(!http_slice_eq_ci(SL("5"), SL("10")));
}

static void test_http_slice_eq_ci_OnlyFoldsLetters(void)
{
	/* '@' and '`' differ by 0x20 like 'A' and 'a', but aren't letters. */
	CHECK(!http_slice_eq_ci(SL("@"), SL("`")));
	CHECK(!http_slice_eq_ci(SL("["), SL("{")));

	/* Non-ASCII bytes are compared exactly: 0xC0 'À' vs 0xE0 'à'. */
	CHECK(!http_slice_eq_ci(SL("\xC0"), SL("\xE0")));
	CHECK(http_slice_eq_ci(SL("\xC0"), SL("\xC0")));
}

static void test_http_slice_eq_ci_HandlesEmpty(void)
{
	http_slice empty = {0};

	CHECK(http_slice_eq_ci(empty, SL("")));
	CHECK(!http_slice_eq_ci(empty, SL("a")));
	CHECK(!http_slice_eq_ci(SL("A"), empty));
}

/* ------------------------------------------------------------------------ */
/* http_slice_dup                                                           */
/* ------------------------------------------------------------------------ */

static void test_http_slice_dup_ReturnsNulTerminatedCopy(void)
{
	const uint8_t buf[] = "GET /index.html HTTP/1.1";
	http_slice s;
	char *str;

	CHECK(http_slice_make(&s, buf, LITLEN(buf), 4, 11));   /* "/index.html" */

	str = http_slice_dup(s);
	CHECK_NOT_NULL(str);
	CHECK_STR(str, "/index.html");
	CHECK((const uint8_t *)str != s.p);   /* a copy, not a view */

	free(str);
}

static void test_http_slice_dup_CopiesEmbeddedNul(void)
{
	char *str = http_slice_dup(SL("a\0b"));

	CHECK_NOT_NULL(str);
	CHECK_MEM(str, "a\0b\0", 4);   /* all 3 bytes, plus the terminator */

	free(str);
}

static void test_http_slice_dup_HandlesEmpty(void)
{
	http_slice empty = {0};   /* like the body of a request without one */
	char *str = http_slice_dup(empty);

	CHECK_NOT_NULL(str);
	CHECK_STR(str, "");

	free(str);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== Test slice.c ==\n");

	SECTION("ascii_tolower");
	RUN(test_ascii_tolower_LowersOnlyAsciiUppercase);

	SECTION("http_slice_make");
	RUN(test_http_slice_make_PointsIntoBuffer);
	RUN(test_http_slice_make_AllowsEmptySliceAtEnd);
	RUN(test_http_slice_make_RejectsOutOfBounds);

	SECTION("http_slice_eq_str");
	RUN(test_http_slice_eq_str_MatchesExactBytes);
	RUN(test_http_slice_eq_str_RequiresSameLength);
	RUN(test_http_slice_eq_str_HandlesEmpty);

	SECTION("http_slice_eq_str_ci");
	RUN(test_http_slice_eq_str_ci_IgnoresAsciiCase);
	RUN(test_http_slice_eq_str_ci_OnlyFoldsLetters);
	RUN(test_http_slice_eq_str_ci_HandlesEmpty);

	SECTION("http_slice_eq");
	RUN(test_http_slice_eq_ComparesBytesNotPointers);
	RUN(test_http_slice_eq_RejectsAnyByteDifference);
	RUN(test_http_slice_eq_RequiresSameLength);
	RUN(test_http_slice_eq_HandlesEmpty);

	SECTION("http_slice_eq_ci");
	RUN(test_http_slice_eq_ci_IgnoresAsciiCase);
	RUN(test_http_slice_eq_ci_RejectsAnyByteDifference);
	RUN(test_http_slice_eq_ci_RequiresSameLength);
	RUN(test_http_slice_eq_ci_OnlyFoldsLetters);
	RUN(test_http_slice_eq_ci_HandlesEmpty);

	SECTION("http_slice_dup");
	RUN(test_http_slice_dup_ReturnsNulTerminatedCopy);
	RUN(test_http_slice_dup_CopiesEmbeddedNul);
	RUN(test_http_slice_dup_HandlesEmpty);

	return TEST_SUMMARY();
}
