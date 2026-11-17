#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "http.h"
#include "http_internal.h"
#include "test.h"

/* ------------------------------------------------------------------------ */
/* http_slice_make                                                             */
/* ------------------------------------------------------------------------ */

static void test_http_slice_make_MakesAProperSlice(void)
{
	http_slice s;
	const uint8_t message[] = "abcdefghijklmno";

	CHECK(http_slice_make(&s, message, LITLEN(message), 2, 4));
	CHECK(s.len == 4);
	CHECK(memcmp(s.p, message + 2, 4) == 0);

	size_t start = 3, end = 10;
	s = (http_slice){0};
	CHECK(http_slice_make(&s, message, LITLEN(message), start, end - start));
	CHECK(s.len == end - start);
	CHECK(s.p == message + start);  /* zero-copy: points into the buffer */
	CHECK(memcmp(s.p, message + start, end - start) == 0);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== Test mem.c ==\n");

	SECTION("http_slice_make");
	RUN(test_http_slice_make_MakesAProperSlice);

	printf("\n%d/%d passed\n", tests_run - tests_failed, tests_run);
	return tests_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
