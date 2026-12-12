#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "http.h"
#include "http_internal.h"
#include "test.h"

/*
 * Tests for the router (SPEC 5.2 and the mux spec agreed in chat).
 *
 * What these tests expect from the implementation:
 *
 *   http_internal.h declares
 *
 *       int http_mux_match(const http_mux *m, http_slice method,
 *                          http_slice path, const http_mux_route **out,
 *                          char *allow, size_t allow_size);
 *
 *   It returns 200, 404 or 405.
 *     200: *out is the winning route.
 *     404: *out is NULL.
 *     405: *out is NULL, and allow holds a NUL-terminated list such as
 *          "GET, HEAD, POST".
 *
 *   struct http_mux_route is defined in http_internal.h with at least
 *   the fields fn and ctx, so tests can tell which route won.
 *
 * Every route is registered with a string literal as its ctx, which
 * serves as a label: the tests check which label won.
 *
 * http_mux_handle returns HTTP_OK or a negative HTTP_ERR_*:
 *   HTTP_ERR_INVALID  NULL argument or malformed pattern
 *   HTTP_ERR_EXISTS   identical pattern already registered
 */

/* ------------------------------------------------------------------------ */
/* Helpers                                                                  */
/* ------------------------------------------------------------------------ */

static void handler_a(http_response *w, const http_request *r, void *ctx)
{
	(void)w; (void)r; (void)ctx;
}

static void handler_b(http_response *w, const http_request *r, void *ctx)
{
	(void)w; (void)r; (void)ctx;
}

static http_slice sl(const char *s)
{
	return (http_slice){ (const uint8_t *)s, strlen(s) };
}

/* Register pattern with its own text as the label. */
static int add(http_mux *m, const char *pattern)
{
	return http_mux_handle(m, pattern, handler_a, (void *)pattern);
}

/* Register pattern with an explicit label. */
static int add_as(http_mux *m, const char *pattern, const char *label)
{
	return http_mux_handle(m, pattern, handler_a, (void *)label);
}

static char allow_buf[256];

/* *out starts pointing here, so a match that forgets to set *out shows
 * up as a wrong label instead of a crash. */
static const http_mux_route unset_route = { .ctx = (void *)"(*out not set)" };

/* Match method + path. *label gets the winner's ctx, or NULL.
 * The Allow list is left in allow_buf. Returns the status. */
static int match(const http_mux *m, const char *method, const char *path, const char **label)
{
	const http_mux_route *out = &unset_route;

	memset(allow_buf, 0, sizeof allow_buf);
	int st = http_mux_match(m, sl(method), sl(path), &out, allow_buf, sizeof allow_buf);

	*label = out ? (const char *)out->ctx : NULL;
	return st;
}

/* Expect a 200 served by the route labelled `want`. */
#define CHECK_ROUTE(m, method, path, want)                                \
	do {                                                              \
		const char *got_;                                         \
		int st_ = match((m), (method), (path), &got_);            \
		if (st_ != 200)                                           \
			FAIL_HERE("%s %s: expected 200 via \"%s\", got %d", \
				  (method), (path), (want), st_);         \
		if (got_ == NULL || strcmp(got_, (want)) != 0)            \
			FAIL_HERE("%s %s: expected route \"%s\", got \"%s\"", \
				  (method), (path), (want),               \
				  got_ ? got_ : "(null)");                \
	} while (0)

#define CHECK_404(m, method, path)                                        \
	do {                                                              \
		const char *got_;                                         \
		int st_ = match((m), (method), (path), &got_);            \
		if (st_ != 404)                                           \
			FAIL_HERE("%s %s: expected 404, got %d (route \"%s\")", \
				  (method), (path), st_,                  \
				  got_ ? got_ : "(null)");                \
		if (got_ != NULL)                                         \
			FAIL_HERE("%s %s: 404 but *out is not NULL",      \
				  (method), (path));                      \
	} while (0)

#define CHECK_405(m, method, path, want_allow)                            \
	do {                                                              \
		const char *got_;                                         \
		int st_ = match((m), (method), (path), &got_);            \
		if (st_ != 405)                                           \
			FAIL_HERE("%s %s: expected 405, got %d (route \"%s\")", \
				  (method), (path), st_,                  \
				  got_ ? got_ : "(null)");                \
		if (got_ != NULL)                                         \
			FAIL_HERE("%s %s: 405 but *out is not NULL",      \
				  (method), (path));                      \
		CHECK_STR(allow_buf, (want_allow));                       \
	} while (0)

#define SETUP(m)                                                          \
	http_mux *m = http_mux_new();                                     \
	CHECK_NOT_NULL(m)

/* ------------------------------------------------------------------------ */
/* http_mux_new / http_mux_free                                             */
/* ------------------------------------------------------------------------ */

static void test_http_mux_new_ReturnsEmptyMux(void)
{
	SETUP(m);

	CHECK_404(m, "GET", "/");
	CHECK_404(m, "GET", "/anything");

	http_mux_free(m);
}

static void test_http_mux_free_AcceptsNull(void)
{
	http_mux_free(NULL);
}

static void test_http_mux_free_FreesManyRoutes(void)
{
	/* Run under ASan or leaks(1) to catch double frees and leaks. */
	SETUP(m);
	char pat[32];

	for (int i = 0; i < 50; i++)
	{
		snprintf(pat, sizeof pat, "GET /r%d", i);
		CHECK_INT(http_mux_handle(m, pat, handler_a, NULL), HTTP_OK);
		snprintf(pat, sizeof pat, "/s%d/", i);
		CHECK_INT(http_mux_handle(m, pat, handler_a, NULL), HTTP_OK);
	}

	http_mux_free(m);
}

/* ------------------------------------------------------------------------ */
/* http_mux_handle: valid patterns                                          */
/* ------------------------------------------------------------------------ */

static void test_http_mux_handle_AcceptsPathOnly(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);
	CHECK_ROUTE(m, "GET", "/a", "/a");

	http_mux_free(m);
}

static void test_http_mux_handle_AcceptsMethodAndPath(void)
{
	SETUP(m);

	CHECK_INT(add(m, "POST /items"), HTTP_OK);
	CHECK_ROUTE(m, "POST", "/items", "POST /items");

	http_mux_free(m);
}

static void test_http_mux_handle_AcceptsRoot(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/"), HTTP_OK);
	CHECK_ROUTE(m, "GET", "/", "/");

	http_mux_free(m);
}

static void test_http_mux_handle_AcceptsExtraSpacesAfterMethod(void)
{
	/* Go skips the whitespace between method and path. */
	SETUP(m);

	CHECK_INT(add(m, "GET   /a"), HTTP_OK);
	CHECK_ROUTE(m, "GET", "/a", "GET   /a");

	http_mux_free(m);
}

static void test_http_mux_handle_AcceptsAnyTokenMethod(void)
{
	SETUP(m);

	CHECK_INT(add(m, "PURGE /cache"), HTTP_OK);
	CHECK_ROUTE(m, "PURGE", "/cache", "PURGE /cache");

	http_mux_free(m);
}

static void test_http_mux_handle_CopiesPattern(void)
{
	/* The caller's string may be reused right after the call. */
	SETUP(m);
	char pat[32];

	strcpy(pat, "GET /first");
	CHECK_INT(add_as(m, pat, "first"), HTTP_OK);
	strcpy(pat, "XXXXXXXXXXXXXXXXXXX");

	CHECK_ROUTE(m, "GET", "/first", "first");

	http_mux_free(m);
}

static void test_http_mux_handle_StoresFnAndCtx(void)
{
	SETUP(m);
	int state = 42;
	const http_mux_route *out = NULL;

	CHECK_INT(http_mux_handle(m, "/a", handler_b, &state), HTTP_OK);

	CHECK_INT(http_mux_match(m, sl("GET"), sl("/a"), &out, allow_buf, sizeof allow_buf), 200);
	CHECK_NOT_NULL(out);
	CHECK(out->fn == handler_b);
	CHECK(out->ctx == &state);

	http_mux_free(m);
}

static void test_http_mux_handle_AcceptsNullCtx(void)
{
	SETUP(m);
	const http_mux_route *out = NULL;

	CHECK_INT(http_mux_handle(m, "/a", handler_a, NULL), HTTP_OK);
	CHECK_INT(http_mux_match(m, sl("GET"), sl("/a"), &out, allow_buf, sizeof allow_buf), 200);
	CHECK_NOT_NULL(out);
	CHECK_NULL(out->ctx);

	http_mux_free(m);
}

static void test_http_mux_handle_GrowsPastInitialCapacity(void)
{
	SETUP(m);
	static char pats[100][16];

	for (int i = 0; i < 100; i++)
	{
		snprintf(pats[i], sizeof pats[i], "/r%d", i);
		CHECK_INT(add(m, pats[i]), HTTP_OK);
	}

	for (int i = 0; i < 100; i++)
		CHECK_ROUTE(m, "GET", pats[i], pats[i]);

	http_mux_free(m);
}

/* ------------------------------------------------------------------------ */
/* http_mux_handle: invalid input                                           */
/* ------------------------------------------------------------------------ */

static void test_http_mux_handle_RejectsNullMux(void)
{
	CHECK_INT(http_mux_handle(NULL, "/a", handler_a, NULL), HTTP_ERR_INVALID);
}

static void test_http_mux_handle_RejectsNullPattern(void)
{
	SETUP(m);

	CHECK_INT(http_mux_handle(m, NULL, handler_a, NULL), HTTP_ERR_INVALID);

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsNullHandler(void)
{
	SETUP(m);

	CHECK_INT(http_mux_handle(m, "/a", NULL, NULL), HTTP_ERR_INVALID);
	CHECK_404(m, "GET", "/a");

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsEmptyPattern(void)
{
	SETUP(m);

	CHECK_INT(add(m, ""), HTTP_ERR_INVALID);
	CHECK_INT(add(m, " "), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "   "), HTTP_ERR_INVALID);

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsLeadingSpace(void)
{
	/* A space with nothing before it is an empty method, not "no method". */
	SETUP(m);

	CHECK_INT(add(m, " /a"), HTTP_ERR_INVALID);
	CHECK_404(m, "GET", "/a");

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsMethodWithoutPath(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "GET "), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "GET   "), HTTP_ERR_INVALID);

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsPathWithoutLeadingSlash(void)
{
	SETUP(m);

	CHECK_INT(add(m, "a"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "a/b"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "GET a"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "GET a/"), HTTP_ERR_INVALID);

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsInvalidMethod(void)
{
	SETUP(m);

	CHECK_INT(add(m, "G@T /a"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "GE\"T /a"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "GET\t /a"), HTTP_ERR_INVALID);

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsInvalidPathBytes(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a b"), HTTP_ERR_INVALID);   /* space inside the path */
	CHECK_INT(add(m, "/a\x01"), HTTP_ERR_INVALID); /* control character */
	CHECK_INT(add(m, "/a\x7f"), HTTP_ERR_INVALID); /* DEL */
	CHECK_INT(add(m, "GET /a b"), HTTP_ERR_INVALID);

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsQueryInPath(void)
{
	/* (rec) Patterns match r->path, which never contains a query. */
	SETUP(m);

	CHECK_INT(add(m, "/a?b=1"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "GET /a?"), HTTP_ERR_INVALID);

	http_mux_free(m);
}

static void test_http_mux_handle_InvalidLeavesMuxUnchanged(void)
{
	SETUP(m);

	CHECK_INT(add_as(m, "/a", "a"), HTTP_OK);
	CHECK_INT(add(m, " /b"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "GET b"), HTTP_ERR_INVALID);

	CHECK_ROUTE(m, "GET", "/a", "a");
	CHECK_404(m, "GET", "/b");

	http_mux_free(m);
}

/* ------------------------------------------------------------------------ */
/* http_mux_handle: duplicates                                              */
/* ------------------------------------------------------------------------ */

static void test_http_mux_handle_RejectsDuplicatePath(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);
	CHECK_INT(add(m, "/a"), HTTP_ERR_EXISTS);

	http_mux_free(m);
}

static void test_http_mux_handle_RejectsDuplicateMethodAndPath(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "GET /a"), HTTP_ERR_EXISTS);

	http_mux_free(m);
}

static void test_http_mux_handle_DuplicateIgnoresExtraSpaces(void)
{
	/* "GET  /a" parses to the same method and path as "GET /a". */
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "GET  /a"), HTTP_ERR_EXISTS);

	http_mux_free(m);
}

static void test_http_mux_handle_DuplicateKeepsFirstRoute(void)
{
	SETUP(m);

	CHECK_INT(add_as(m, "GET /a", "first"), HTTP_OK);
	CHECK_INT(add_as(m, "GET /a", "second"), HTTP_ERR_EXISTS);

	CHECK_ROUTE(m, "GET", "/a", "first");

	http_mux_free(m);
}

static void test_http_mux_handle_AllowsSamePathDifferentMethod(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "POST /a"), HTTP_OK);

	http_mux_free(m);
}

static void test_http_mux_handle_AllowsSamePathWithAndWithoutMethod(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);
	CHECK_INT(add(m, "GET /a"), HTTP_OK);

	http_mux_free(m);
}

static void test_http_mux_handle_AllowsExactAndSubtreeOfSameName(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);
	CHECK_INT(add(m, "/a/"), HTTP_OK);

	http_mux_free(m);
}

static void test_http_mux_handle_MethodsAreCaseSensitive(void)
{
	/* RFC 9110 9.1: "get" and "GET" are different methods. */
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "get /a"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a", "GET /a");
	CHECK_ROUTE(m, "get", "/a", "get /a");

	http_mux_free(m);
}

static void test_http_mux_handle_PathsAreCaseSensitive(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);
	CHECK_INT(add(m, "/A"), HTTP_OK);

	http_mux_free(m);
}

/* ------------------------------------------------------------------------ */
/* http_mux_match: path matching                                            */
/* ------------------------------------------------------------------------ */

static void test_http_mux_match_ExactMatchesOnlyItself(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a", "/a");
	CHECK_404(m, "GET", "/a/");
	CHECK_404(m, "GET", "/a/b");
	CHECK_404(m, "GET", "/ab");
	CHECK_404(m, "GET", "/");
	CHECK_404(m, "GET", "");

	http_mux_free(m);
}

static void test_http_mux_match_SubtreeMatchesItselfAndBelow(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/dir/"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/dir/", "/dir/");
	CHECK_ROUTE(m, "GET", "/dir/x", "/dir/");
	CHECK_ROUTE(m, "GET", "/dir/x/y/z", "/dir/");

	http_mux_free(m);
}

static void test_http_mux_match_SubtreeDoesNotMatchWithoutSlash(void)
{
	/* No redirect from /dir to /dir/ in v1. */
	SETUP(m);

	CHECK_INT(add(m, "/dir/"), HTTP_OK);

	CHECK_404(m, "GET", "/dir");
	CHECK_404(m, "GET", "/directory");
	CHECK_404(m, "GET", "/di");

	http_mux_free(m);
}

static void test_http_mux_match_RootMatchesEverything(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/", "/");
	CHECK_ROUTE(m, "GET", "/x", "/");
	CHECK_ROUTE(m, "GET", "/x/y/", "/");

	http_mux_free(m);
}

static void test_http_mux_match_PathIsCaseSensitive(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/About"), HTTP_OK);

	CHECK_404(m, "GET", "/about");
	CHECK_ROUTE(m, "GET", "/About", "/About");

	http_mux_free(m);
}

static void test_http_mux_match_PathIsRaw(void)
{
	/* No percent-decoding or dot cleanup in v1. */
	SETUP(m);

	CHECK_INT(add(m, "/a b/"), HTTP_ERR_INVALID);
	CHECK_INT(add(m, "/a%20b"), HTTP_OK);
	CHECK_INT(add(m, "/x/"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a%20b", "/a%20b");
	CHECK_404(m, "GET", "/a b");                  /* not decoded to match */
	CHECK_ROUTE(m, "GET", "/x/../a%20b", "/x/");  /* not cleaned to /a%20b */
	CHECK_404(m, "GET", "//x/");

	http_mux_free(m);
}

/* ------------------------------------------------------------------------ */
/* http_mux_match: method matching                                          */
/* ------------------------------------------------------------------------ */

static void test_http_mux_match_MethodlessRouteMatchesAnyMethod(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a", "/a");
	CHECK_ROUTE(m, "POST", "/a", "/a");
	CHECK_ROUTE(m, "DELETE", "/a", "/a");
	CHECK_ROUTE(m, "PURGE", "/a", "/a");

	http_mux_free(m);
}

static void test_http_mux_match_MethodRouteMatchesOnlyThatMethod(void)
{
	SETUP(m);

	CHECK_INT(add(m, "POST /a"), HTTP_OK);

	CHECK_ROUTE(m, "POST", "/a", "POST /a");
	CHECK_405(m, "GET", "/a", "POST");
	CHECK_405(m, "post", "/a", "POST");
	CHECK_405(m, "POSTX", "/a", "POST");
	CHECK_405(m, "POS", "/a", "POST");

	http_mux_free(m);
}

static void test_http_mux_match_GetRouteMatchesHead(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a", "GET /a");
	CHECK_ROUTE(m, "HEAD", "/a", "GET /a");

	http_mux_free(m);
}

static void test_http_mux_match_HeadRouteDoesNotMatchGet(void)
{
	SETUP(m);

	CHECK_INT(add(m, "HEAD /a"), HTTP_OK);

	CHECK_ROUTE(m, "HEAD", "/a", "HEAD /a");
	CHECK_405(m, "GET", "/a", "HEAD");

	http_mux_free(m);
}

static void test_http_mux_match_ExplicitHeadRouteBeatsGetForHead(void)
{
	/* (rec) Same path, both have a method: the exact method match wins. */
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "HEAD /a"), HTTP_OK);

	CHECK_ROUTE(m, "HEAD", "/a", "HEAD /a");
	CHECK_ROUTE(m, "GET", "/a", "GET /a");

	http_mux_free(m);
}

static void test_http_mux_match_PostRouteDoesNotMatchHead(void)
{
	SETUP(m);

	CHECK_INT(add(m, "POST /a"), HTTP_OK);

	CHECK_405(m, "HEAD", "/a", "POST");

	http_mux_free(m);
}

/* ------------------------------------------------------------------------ */
/* http_mux_match: precedence                                               */
/* ------------------------------------------------------------------------ */

static void test_http_mux_match_LongestPathWins(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/"), HTTP_OK);
	CHECK_INT(add(m, "/static/"), HTTP_OK);
	CHECK_INT(add(m, "/static/css/"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/", "/");
	CHECK_ROUTE(m, "GET", "/other", "/");
	CHECK_ROUTE(m, "GET", "/static/a.js", "/static/");
	CHECK_ROUTE(m, "GET", "/static/css/a.css", "/static/css/");

	http_mux_free(m);
}

static void test_http_mux_match_LongestPathWinsInAnyOrder(void)
{
	/* Same routes as above, registered most specific first. */
	SETUP(m);

	CHECK_INT(add(m, "/static/css/"), HTTP_OK);
	CHECK_INT(add(m, "/static/"), HTTP_OK);
	CHECK_INT(add(m, "/"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/other", "/");
	CHECK_ROUTE(m, "GET", "/static/a.js", "/static/");
	CHECK_ROUTE(m, "GET", "/static/css/a.css", "/static/css/");

	http_mux_free(m);
}

static void test_http_mux_match_ExactBeatsShorterSubtree(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a/"), HTTP_OK);
	CHECK_INT(add(m, "/a/b"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a/b", "/a/b");
	CHECK_ROUTE(m, "GET", "/a/c", "/a/");
	CHECK_ROUTE(m, "GET", "/a/b/c", "/a/");

	http_mux_free(m);
}

static void test_http_mux_match_ExactAndSubtreeOfSameName(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);
	CHECK_INT(add(m, "/a/"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a", "/a");
	CHECK_ROUTE(m, "GET", "/a/", "/a/");
	CHECK_ROUTE(m, "GET", "/a/x", "/a/");

	http_mux_free(m);
}

static void test_http_mux_match_MethodRouteBeatsMethodlessOnSamePath(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a"), HTTP_OK);
	CHECK_INT(add(m, "GET /a"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a", "GET /a");
	CHECK_ROUTE(m, "HEAD", "/a", "GET /a");
	CHECK_ROUTE(m, "POST", "/a", "/a");

	http_mux_free(m);
}

static void test_http_mux_match_MethodRouteBeatsMethodlessInAnyOrder(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "/a"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a", "GET /a");
	CHECK_ROUTE(m, "POST", "/a", "/a");

	http_mux_free(m);
}

static void test_http_mux_match_LongerPathBeatsMethod(void)
{
	/* Path length is compared first; the method only breaks ties. */
	SETUP(m);

	CHECK_INT(add(m, "GET /a/"), HTTP_OK);
	CHECK_INT(add(m, "/a/b/"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a/b/c", "/a/b/");
	CHECK_ROUTE(m, "GET", "/a/c", "GET /a/");

	http_mux_free(m);
}

static void test_http_mux_match_FiltersByMethodBeforeLength(void)
{
	/* Go 1.22: a longer route for another method doesn't hide a
	 * shorter route that allows the request's method. */
	SETUP(m);

	CHECK_INT(add(m, "GET /a/"), HTTP_OK);
	CHECK_INT(add(m, "POST /a/b"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a/b", "GET /a/");
	CHECK_ROUTE(m, "POST", "/a/b", "POST /a/b");
	CHECK_ROUTE(m, "HEAD", "/a/b", "GET /a/");

	http_mux_free(m);
}

static void test_http_mux_match_SpecExample(void)
{
	/* The example table from the mux spec. */
	SETUP(m);

	CHECK_INT(add_as(m, "/", "root"), HTTP_OK);
	CHECK_INT(add_as(m, "/static/", "files"), HTTP_OK);
	CHECK_INT(add_as(m, "GET /a/", "list"), HTTP_OK);
	CHECK_INT(add_as(m, "POST /a/b", "create"), HTTP_OK);
	CHECK_INT(add_as(m, "/a/b/c", "deep"), HTTP_OK);
	CHECK_INT(add_as(m, "GET /x", "getx"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/", "root");
	CHECK_ROUTE(m, "GET", "/nope", "root");
	CHECK_ROUTE(m, "GET", "/static/css/a.css", "files");
	CHECK_ROUTE(m, "GET", "/a/b", "list");
	CHECK_ROUTE(m, "POST", "/a/b", "create");
	CHECK_ROUTE(m, "DELETE", "/a/b", "root");
	CHECK_ROUTE(m, "PUT", "/a/b/c", "deep");
	CHECK_ROUTE(m, "HEAD", "/x", "getx");

	http_mux_free(m);
}

/* ------------------------------------------------------------------------ */
/* http_mux_match: 404 and 405                                              */
/* ------------------------------------------------------------------------ */

static void test_http_mux_match_NoPathMatchIs404(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "/b/"), HTTP_OK);

	CHECK_404(m, "GET", "/c");
	CHECK_404(m, "POST", "/c");
	CHECK_404(m, "GET", "/b");

	http_mux_free(m);
}

static void test_http_mux_match_WrongMethodIs405(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);

	CHECK_405(m, "POST", "/a", "GET, HEAD");

	http_mux_free(m);
}

static void test_http_mux_match_AllowListsMethodsInRegistrationOrder(void)
{
	SETUP(m);

	CHECK_INT(add(m, "POST /a"), HTTP_OK);
	CHECK_INT(add(m, "PUT /a"), HTTP_OK);
	CHECK_INT(add(m, "DELETE /a"), HTTP_OK);

	CHECK_405(m, "GET", "/a", "POST, PUT, DELETE");

	http_mux_free(m);
}

static void test_http_mux_match_AllowAddsHeadAfterGet(void)
{
	SETUP(m);

	CHECK_INT(add(m, "POST /a"), HTTP_OK);
	CHECK_INT(add(m, "GET /a"), HTTP_OK);

	CHECK_405(m, "PUT", "/a", "POST, GET, HEAD");

	http_mux_free(m);
}

static void test_http_mux_match_AllowDoesNotRepeatHead(void)
{
	/* GET implies HEAD; an explicit HEAD route must not add it twice. */
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "HEAD /a"), HTTP_OK);

	CHECK_405(m, "POST", "/a", "GET, HEAD");

	http_mux_free(m);
}

static void test_http_mux_match_AllowHeadBeforeGetIsNotRepeated(void)
{
	SETUP(m);

	CHECK_INT(add(m, "HEAD /a"), HTTP_OK);
	CHECK_INT(add(m, "GET /a"), HTTP_OK);

	CHECK_405(m, "POST", "/a", "HEAD, GET");

	http_mux_free(m);
}

static void test_http_mux_match_AllowDoesNotRepeatMethods(void)
{
	/* Both GET routes match /a/b; GET is listed once. */
	SETUP(m);

	CHECK_INT(add(m, "GET /a/"), HTTP_OK);
	CHECK_INT(add(m, "GET /a/b"), HTTP_OK);
	CHECK_INT(add(m, "POST /a/"), HTTP_OK);

	CHECK_405(m, "DELETE", "/a/b", "GET, HEAD, POST");

	http_mux_free(m);
}

static void test_http_mux_match_AllowOnlyListsRoutesMatchingPath(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "POST /b"), HTTP_OK);
	CHECK_INT(add(m, "PUT /a/"), HTTP_OK);

	CHECK_405(m, "DELETE", "/a", "GET, HEAD");
	CHECK_405(m, "DELETE", "/b", "POST");
	CHECK_405(m, "DELETE", "/a/x", "PUT");

	http_mux_free(m);
}

static void test_http_mux_match_AllowIncludesShorterSubtrees(void)
{
	SETUP(m);

	CHECK_INT(add(m, "POST /a/"), HTTP_OK);
	CHECK_INT(add(m, "PUT /a/b"), HTTP_OK);

	CHECK_405(m, "GET", "/a/b", "POST, PUT");

	http_mux_free(m);
}

static void test_http_mux_match_MethodlessRoutePrevents405(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);
	CHECK_INT(add(m, "/"), HTTP_OK);

	CHECK_ROUTE(m, "POST", "/a", "/");

	http_mux_free(m);
}

static void test_http_mux_match_MethodlessSubtreePrevents405Below(void)
{
	SETUP(m);

	CHECK_INT(add(m, "/a/"), HTTP_OK);
	CHECK_INT(add(m, "POST /a/b"), HTTP_OK);

	CHECK_ROUTE(m, "GET", "/a/b", "/a/");

	http_mux_free(m);
}

static void test_http_mux_match_DoesNotChangeMux(void)
{
	SETUP(m);

	CHECK_INT(add(m, "GET /a"), HTTP_OK);

	CHECK_405(m, "POST", "/a", "GET, HEAD");
	CHECK_404(m, "GET", "/b");
	CHECK_ROUTE(m, "GET", "/a", "GET /a");
	CHECK_405(m, "POST", "/a", "GET, HEAD");

	http_mux_free(m);
}

/* ------------------------------------------------------------------------ */

int main(void)
{
	SECTION("http_mux_new / http_mux_free");
	RUN(test_http_mux_new_ReturnsEmptyMux);
	RUN(test_http_mux_free_AcceptsNull);
	RUN(test_http_mux_free_FreesManyRoutes);

	SECTION("http_mux_handle: valid patterns");
	RUN(test_http_mux_handle_AcceptsPathOnly);
	RUN(test_http_mux_handle_AcceptsMethodAndPath);
	RUN(test_http_mux_handle_AcceptsRoot);
	RUN(test_http_mux_handle_AcceptsExtraSpacesAfterMethod);
	RUN(test_http_mux_handle_AcceptsAnyTokenMethod);
	RUN(test_http_mux_handle_CopiesPattern);
	RUN(test_http_mux_handle_StoresFnAndCtx);
	RUN(test_http_mux_handle_AcceptsNullCtx);
	RUN(test_http_mux_handle_GrowsPastInitialCapacity);

	SECTION("http_mux_handle: invalid input");
	RUN(test_http_mux_handle_RejectsNullMux);
	RUN(test_http_mux_handle_RejectsNullPattern);
	RUN(test_http_mux_handle_RejectsNullHandler);
	RUN(test_http_mux_handle_RejectsEmptyPattern);
	RUN(test_http_mux_handle_RejectsLeadingSpace);
	RUN(test_http_mux_handle_RejectsMethodWithoutPath);
	RUN(test_http_mux_handle_RejectsPathWithoutLeadingSlash);
	RUN(test_http_mux_handle_RejectsInvalidMethod);
	RUN(test_http_mux_handle_RejectsInvalidPathBytes);
	RUN(test_http_mux_handle_RejectsQueryInPath);
	RUN(test_http_mux_handle_InvalidLeavesMuxUnchanged);

	SECTION("http_mux_handle: duplicates");
	RUN(test_http_mux_handle_RejectsDuplicatePath);
	RUN(test_http_mux_handle_RejectsDuplicateMethodAndPath);
	RUN(test_http_mux_handle_DuplicateIgnoresExtraSpaces);
	RUN(test_http_mux_handle_DuplicateKeepsFirstRoute);
	RUN(test_http_mux_handle_AllowsSamePathDifferentMethod);
	RUN(test_http_mux_handle_AllowsSamePathWithAndWithoutMethod);
	RUN(test_http_mux_handle_AllowsExactAndSubtreeOfSameName);
	RUN(test_http_mux_handle_MethodsAreCaseSensitive);
	RUN(test_http_mux_handle_PathsAreCaseSensitive);

	SECTION("http_mux_match: paths");
	RUN(test_http_mux_match_ExactMatchesOnlyItself);
	RUN(test_http_mux_match_SubtreeMatchesItselfAndBelow);
	RUN(test_http_mux_match_SubtreeDoesNotMatchWithoutSlash);
	RUN(test_http_mux_match_RootMatchesEverything);
	RUN(test_http_mux_match_PathIsCaseSensitive);
	RUN(test_http_mux_match_PathIsRaw);

	SECTION("http_mux_match: methods");
	RUN(test_http_mux_match_MethodlessRouteMatchesAnyMethod);
	RUN(test_http_mux_match_MethodRouteMatchesOnlyThatMethod);
	RUN(test_http_mux_match_GetRouteMatchesHead);
	RUN(test_http_mux_match_HeadRouteDoesNotMatchGet);
	RUN(test_http_mux_match_ExplicitHeadRouteBeatsGetForHead);
	RUN(test_http_mux_match_PostRouteDoesNotMatchHead);

	SECTION("http_mux_match: precedence");
	RUN(test_http_mux_match_LongestPathWins);
	RUN(test_http_mux_match_LongestPathWinsInAnyOrder);
	RUN(test_http_mux_match_ExactBeatsShorterSubtree);
	RUN(test_http_mux_match_ExactAndSubtreeOfSameName);
	RUN(test_http_mux_match_MethodRouteBeatsMethodlessOnSamePath);
	RUN(test_http_mux_match_MethodRouteBeatsMethodlessInAnyOrder);
	RUN(test_http_mux_match_LongerPathBeatsMethod);
	RUN(test_http_mux_match_FiltersByMethodBeforeLength);
	RUN(test_http_mux_match_SpecExample);

	SECTION("http_mux_match: 404 and 405");
	RUN(test_http_mux_match_NoPathMatchIs404);
	RUN(test_http_mux_match_WrongMethodIs405);
	RUN(test_http_mux_match_AllowListsMethodsInRegistrationOrder);
	RUN(test_http_mux_match_AllowAddsHeadAfterGet);
	RUN(test_http_mux_match_AllowDoesNotRepeatHead);
	RUN(test_http_mux_match_AllowHeadBeforeGetIsNotRepeated);
	RUN(test_http_mux_match_AllowDoesNotRepeatMethods);
	RUN(test_http_mux_match_AllowOnlyListsRoutesMatchingPath);
	RUN(test_http_mux_match_AllowIncludesShorterSubtrees);
	RUN(test_http_mux_match_MethodlessRoutePrevents405);
	RUN(test_http_mux_match_MethodlessSubtreePrevents405Below);
	RUN(test_http_mux_match_DoesNotChangeMux);

	return TEST_SUMMARY();
}
