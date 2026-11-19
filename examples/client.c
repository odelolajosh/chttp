/**
 * examples/client.c
 * A minimal client built on chttp.
 *
 * usage: ./build/example_client [url]
 *        (default "http://localhost:8080/hello/world")
 */

#include <stdio.h>
#include "chttp.h"

int main(int argc, char **argv)
{
	const char *url = argc > 1 ? argv[1] : "http://localhost:8080/hello/world";
	http_client_response *res;
	const http_slice *ct;
	int err;

	err = http_get(url, &res);
	if (err) {
		fprintf(stderr, "client: GET %s: %s\n", url, http_strerror(err));
		return 1;
	}

	/* A 404 or 500 still counts as a response, not an error (SPEC 6.3). */
	printf("%d %.*s\n", res->status,
	       (int)res->status_text.len, (const char *)res->status_text.p);

	ct = http_header_get(res->headers, "Content-Type");
	if (ct)
		printf("Content-Type: %.*s\n", (int)ct->len, (const char *)ct->p);

	printf("\n%.*s", (int)res->body.len, (const char *)res->body.p);

	int failed = res->status >= 400;
	http_client_response_free(res);   /* res and its slices are invalid after this */
	return failed;
}
