#include "chttp.h"

static void hello(http_response *w, const http_request *r, void *ctx)
{
	(void)ctx;
	http_response_set_header(w, "Content-Type", "text/plain");
	http_response_printf(w, "hello, %.*s", (int)r->path.len, (const char *)r->path.p);
}

int main(void)
{
	http_mux *mux = http_mux_new();
	http_mux_handle(mux, "GET /hello", hello, NULL);
	http_mux_handle(mux, "/hello/", hello, NULL);
	return http_listen_and_serve("localhost:8080", mux);
}
