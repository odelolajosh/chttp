#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include "http_internal.h"
#include "test.h"

#define HTTP_SLICE_LIT(s) { (const uint8_t *)(s), sizeof(s) - 1 }

/* ------------------------------------------------------------------------ */
/* http_header_add                                                             */
/* ------------------------------------------------------------------------ */

static void test_http_header_add_CorrectlyAddsHeaders(void)
{
	static const http_header headers[] = {
		{ .name = HTTP_SLICE_LIT("User-Agent"), .value = HTTP_SLICE_LIT("mozilla") },
		{ .name = HTTP_SLICE_LIT("X-Token"),    .value = HTTP_SLICE_LIT("something-you-should-not-know") },
	};

	http_headers h = {0};

	for (size_t i = 0; i < sizeof headers / sizeof headers[0]; i++)
		http_header_add(&h, headers[i].name, headers[i].value);

	CHECK(h.count == 2);
}

/* ------------------------------------------------------------------------ */
/* http_header_remove                                                       */
/* ------------------------------------------------------------------------ */

static void test_http_header_remove_RemovesAHeader(void)
{
	static const http_header headers[] = {
		{ .name = HTTP_SLICE_LIT("User-Agent"), .value = HTTP_SLICE_LIT("mozilla") },
		{ .name = HTTP_SLICE_LIT("X-Token"),    .value = HTTP_SLICE_LIT("something-you-should-not-know") },
	};

	http_headers h = {0};

	for (size_t i = 0; i < sizeof headers / sizeof headers[0]; i++)
		http_header_add(&h, headers[i].name, headers[i].value);

	http_header_remove(&h, "X-Token");
	CHECK(h.count == 1);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== Test headers.c ==\n");

	SECTION("test_http_header_add");
	RUN(test_http_header_add_CorrectlyAddsHeaders);

	SECTION("test_http_header_remove");
	RUN(test_http_header_remove_RemovesAHeader);

	printf("\n%d/%d passed\n", tests_run - tests_failed, tests_run);
	return tests_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
