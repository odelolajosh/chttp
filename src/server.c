/**
 * server.c
 * http_listen_and_serve: accept loop and per-connection handling
 * (SPEC.md 5.1, 5.5, 5.6).
 *
 * The root-level server.c already has a working accept loop and
 * handle_connection. SPEC.md 7 step 5 moves that code here; after that
 * the root server.c can be deleted in favor of examples/server.c.
 */

#include "http.h"
#include "http_internal.h"

int http_listen_and_serve(const char *addr, http_mux *mux)
{
	/* TODO(SPEC 5.1): parse "host:port" / ":port" / "[::1]:port".
	 * TODO(SPEC 5.5, 5.6): bind, listen, fork per connection, and for each
	 * request: match a route in mux, call the handler, send the response. */
	(void)addr;
	(void)mux;
	return HTTP_ERR_UNSUPPORTED;
}
