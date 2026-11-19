/**
 * mux.c
 * The router: pattern registration and request matching (SPEC.md 5.2).
 */

#include <stdlib.h>
#include "http.h"
#include "http_internal.h"

/* TODO(SPEC 5.2): define struct http_mux. A route needs at least:
 *   - an optional method ("GET", or none)
 *   - the path pattern, and whether it is a subtree ("/dir/")
 *   - the handler and its ctx
 */
struct http_mux
{
	http_slice method;
	const char *pattern;
	http_handler_fn fn;
	void *ctx;
};

http_mux *http_mux_new(void)
{
	/* TODO(SPEC 5.2): allocate an empty router. */
	return NULL;
}

int http_mux_handle(http_mux *m, const char *pattern, http_handler_fn fn, void *ctx)
{
	/* TODO(SPEC 5.2): parse "[METHOD ]/path", reject duplicates with
	 * HTTP_ERR_EXISTS, store the route. */
	(void)m;
	(void)pattern;
	(void)fn;
	(void)ctx;
	return HTTP_ERR_UNSUPPORTED;
}

void http_mux_free(http_mux *m)
{
	/* TODO(SPEC 5.2): free the routes and the router. */
	(void)m;
}
