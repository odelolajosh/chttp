/**
 * examples/server.c
 * A minimal server built on chttp.
 *
 * usage: ./build/example_server [addr]      (default ":8080")
 *
 *   curl http://localhost:8080/hello/world
 *   curl -d 'some data' http://localhost:8080/items
 */

#include <stdio.h>
#include "chttp.h"

static void hello(http_response *w, const http_request *r, void *ctx)
{
	(void)ctx;
	http_response_set_header(w, "Content-Type", "text/plain");
	http_response_printf(w, "hello, %.*s\n", (int)r->path.len, (const char *)r->path.p);
}

static void create_item(http_response *w, const http_request *r, void *ctx)
{
	(void)ctx;
	if (r->body.len == 0) {
		http_error(w, 400, "empty body");
		return;
	}
	http_response_set_status(w, 201);
	http_response_write(w, r->body.p, r->body.len);   /* echo */
}

int main(int argc, char **argv)
{
	const char *addr = argc > 1 ? argv[1] : ":8080";
	http_mux *mux = http_mux_new();
	int err;

	if (!mux) {
		fprintf(stderr, "server: http_mux_new failed\n");
		return 1;
	}

	if ((err = http_mux_handle(mux, "/hello/", hello, NULL)) != HTTP_OK ||
	    (err = http_mux_handle(mux, "POST /items", create_item, NULL)) != HTTP_OK) {
		fprintf(stderr, "server: route: %s\n", http_strerror(err));
		http_mux_free(mux);
		return 1;
	}

	printf("server: listening on %s\n", addr);
	err = http_listen_and_serve(addr, mux);   /* returns only on setup error */

	fprintf(stderr, "server: %s\n", http_strerror(err));
	http_mux_free(mux);
	return 1;
}
