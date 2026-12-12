/**
 * mux.c
 * The router: pattern registration and request matching
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "http.h"
#include "http_internal.h"

struct http_mux {
	http_mux_route *routes;
	size_t count, cap;
};

#define ROUTE_INIT_CAPACITY 8

http_mux *http_mux_new(void)
{
	http_mux *m = malloc(sizeof(http_mux));
	if (!m) return NULL;

	m->routes = malloc(sizeof(http_mux_route) * ROUTE_INIT_CAPACITY);
	if (!m->routes)
	{
		free(m);
		return NULL;
	}

	m->cap = ROUTE_INIT_CAPACITY;
	m->count = 0;

	return m;
}

static void clear_route(http_mux_route r)
{
	free(r.path);
	free(r.method);

	r.path = NULL;
	r.method = NULL;
}

static int parse_pattern(const char *pattern, char **method, char **path, int *subtree)
{
	if (!pattern)
		return 0;

	http_slice before, after;
	http_slice s = {
		.p = (const uint8_t *)pattern,
		.len = strlen(pattern)
	};

	int has_method = split_at(s, ' ', &before, &after);

	if (!has_method)
	{
		before = (http_slice){ s.p, 0 };
		after = s;
	}
	else
	{
		if (before.len == 0 || !is_token(before))
			return 0;

		after = trim_ows(after);
	}

	if (!is_target(after) || after.p[0] != '/')
		return 0;

	if (http_slice_find_index(after, '?') != -1)
		return 0;

	*method = http_slice_to_str(before);
	*path = http_slice_to_str(after);
	*subtree = after.p[after.len - 1] == '/';

	return 1;
}

static int same_method(const char *a, const char *b)
{
	if (a == NULL && b == NULL)
		return 1;

	if (a == NULL || b == NULL)
		return 0;

	return strcmp(a, b) == 0;
}

static int add_route(http_mux *m, const http_mux_route *r)
{
	for (size_t i = 0; i < m->count; i++)
	{
		http_mux_route *s = &m->routes[i];
		if (same_method(r->method, s->method) && strcmp(r->path, s->path) == 0)
		{
			return HTTP_ERR_EXISTS;
		}
	}

	if (m->count == m->cap)
	{
		size_t new_cap = m->cap * 2;
		http_mux_route *temp = realloc(m->routes, sizeof(http_mux_route) * new_cap);
		if (!temp) return HTTP_ERR_NOMEM;

		m->routes = temp;
		m->cap = new_cap;
	}

	m->routes[m->count] = *r;
	m->count++;

	return HTTP_OK;
}

int http_mux_handle(http_mux *m, const char *pattern, http_handler_fn fn, void *ctx)
{
	http_mux_route r = {0};
	int st = HTTP_OK;

	if (!m || !fn)
		return HTTP_ERR_INVALID;

	if (!parse_pattern(pattern, &r.method, &r.path, &r.subtree))
	{
		clear_route(r);
		return HTTP_ERR_INVALID;
	}

	r.fn = fn;
	r.ctx = ctx;

	if ((st = add_route(m, &r)) != HTTP_OK)
	{
		clear_route(r);
		return st;
	}

	return HTTP_OK;
}

void http_mux_free(http_mux *m)
{
	if (!m) return;

	for (size_t i = 0; i < m->count; i++)
		clear_route(m->routes[i]);

	free(m->routes);
	free(m);
}

/* ---------- allow list ---------- */

#define ALLOW_LIST_SEPARATOR ", "
#define ALLOW_LIST_SEPARATOR_LEN (sizeof(ALLOW_LIST_SEPARATOR) - 1)

static void allow_list_init(char *allow, size_t allow_size)
{
	if (allow_size == 0)
		return;

	*allow = '\0';
}

static int allow_list_append(char *allow, size_t allow_size, const char *method)
{
	if (method == NULL)
		return 0;

	size_t n = strlen(allow);
	size_t m = strlen(method);
	size_t sep = (n > 0) ? ALLOW_LIST_SEPARATOR_LEN : 0;

	if (sep + m >= allow_size - n)
		return 0;

	memcpy(allow + n, ALLOW_LIST_SEPARATOR, sep);
	n += sep;

	memcpy(allow + n, method, m);
	n += m;

	allow[n] = '\0';
	return 1;
}

static int allow_list_contains(const char *allow, const char *method)
{
	size_t method_len = strlen(method);
	const char *entry = allow;

	while (*entry != '\0')
	{
		const char *sep = strstr(entry, ALLOW_LIST_SEPARATOR);
		size_t entry_len = sep ? (size_t)(sep - entry) : strlen(entry);

		if (entry_len == method_len && memcmp(entry, method, method_len) == 0)
			return 1;

		if (sep == NULL)
			break;

		entry = sep + ALLOW_LIST_SEPARATOR_LEN;
	}

	return 0;
}

static int allow_list_append_unique(char *allow, size_t allow_size, const char *method)
{
	if (allow_list_contains(allow, method))
		return 0;

	return allow_list_append(allow, allow_size, method);
}

static int allow_list_append_route(char *allow, size_t allow_size, const http_mux_route *route)
{
	if (!allow_list_append_unique(allow, allow_size, route->method))
		return 0;

	if (strcmp(route->method, "GET") == 0)
		return allow_list_append_unique(allow, allow_size, "HEAD");

	return 1;
}

/* ---------- matching ---------- */

enum
{
	HTTP_MUX_METHOD_NONE     = -1,  /* does not match */
	HTTP_MUX_METHOD_ANY      =  0,  /* route has no method */
	HTTP_MUX_METHOD_HEAD_GET =  1,  /* GET route serving HEAD */
	HTTP_MUX_METHOD_EXACT    =  2   /* same method, case-sensitive */
};

static int http_mux_route_method_rank(const http_mux_route *route, http_slice method)
{
	if (route->method == NULL)
		return HTTP_MUX_METHOD_ANY;

	/* HTTP methods are case-sensitive (RFC 9110 §9.1) */
	if (http_slice_eq_str(method, route->method))
		return HTTP_MUX_METHOD_EXACT;

	if (strcmp(route->method, "GET") == 0 && http_slice_eq_str(method, "HEAD"))
		return HTTP_MUX_METHOD_HEAD_GET;

	return HTTP_MUX_METHOD_NONE;
}

/* Returns 1 if `candidate` should replace `best`. Both already match the request. */
static int http_mux_route_is_better_match(const http_mux_route *best, int best_rank,
                                          const http_mux_route *candidate, int candidate_rank)
{
	if (best == NULL)
		return 1;

	size_t candidate_path_len = strlen(candidate->path);
	size_t best_path_len = strlen(best->path);

	// longer (more specific) path wins
	if (candidate_path_len != best_path_len)
		return candidate_path_len > best_path_len;

	// same path: exact method > GET-for-HEAD > any method
	// ties keep the earlier route
	return candidate_rank > best_rank;
}

static int http_mux_route_match_path(const http_mux_route *route, http_slice path)
{
	size_t i;

	for (i = 0; route->path[i] != '\0'; i++)
	{
		if (i == path.len || route->path[i] != path.p[i])
			return 0;
	}

	// exact match, or prefix match for subtree routes
	return i == path.len || route->subtree;
}

int http_mux_match(const http_mux *mux, http_slice method, http_slice path,
                   const http_mux_route **out, char *allow, size_t allow_size)
{
	const http_mux_route *best = NULL;
	int best_rank = HTTP_MUX_METHOD_NONE;
	int path_found = 0;

	*out = NULL;
	allow_list_init(allow, allow_size);

	for (size_t i = 0; i < mux->count; i++)
	{
		const http_mux_route *route = &mux->routes[i];

		if (!http_mux_route_match_path(route, path))
			continue;

		path_found = 1;

		int rank = http_mux_route_method_rank(route, method);
		if (rank == HTTP_MUX_METHOD_NONE)
		{
			(void)allow_list_append_route(allow, allow_size, route);
			continue;
		}

		if (http_mux_route_is_better_match(best, best_rank, route, rank))
		{
			best = route;
			best_rank = rank;
		}
	}

	if (best != NULL)
	{
		*out = best;
		return HTTP_STATUS_OK;
	}

	return path_found ? HTTP_STATUS_METHOD_NOT_ALLOWED : HTTP_STATUS_NOT_FOUND;
}
