#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "http_internal.h"
#include "test.h"

/* ------------------------------------------------------------------------ */

int main(void)
{
	printf("== Test request.c ==\n");

	printf("\n%d/%d passed\n", tests_run - tests_failed, tests_run);
	return tests_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
