#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include "http.h"
#include "http_internal.h"
#include "test.h"

/* ------------------------------------------------------------------------ */
/* http_parsed_request                                                             */
/* ------------------------------------------------------------------------ */

static void test_http_request_CreateAndFree(void)
{
	http_parsed_request *req = http_request_new();
	CHECK(req != NULL);

	http_request_free(req);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== HTTP Tests ==\n");

	SECTION("http_parsed_request");
	RUN(test_http_request_CreateAndFree);

	printf("\n%d/%d passed\n", tests_run - tests_failed, tests_run);
	return tests_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
