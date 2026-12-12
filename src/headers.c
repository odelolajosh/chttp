#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include "http.h"
#include "http_internal.h"

/* ---- Public API (chttp.h) ---------------------------------------------- */

http_parse_status http_header_add(http_headers *h, http_slice name, http_slice value)
{
	if (h->count == HTTP_MAX_HEADERS)
		return HTTP_PARSE_HEADERS_TOO_LARGE;

	h->items[h->count++] = (http_header){ name, value };
	return HTTP_PARSE_OK;
}

const http_slice *http_header_next(const http_headers *h, const char *name, size_t *iter)
{
	for (; *iter < h->count; (*iter)++) {
		if (http_slice_eq_str_ci(h->items[*iter].name, name))
			return &h->items[(*iter)++].value;
	}
	return NULL;
}

const http_slice *http_header_get(const http_headers *h, const char *name)
{
	size_t it = 0;
	return http_header_next(h, name, &it);
}

int http_header_remove(http_headers *h, const char *name)
{
	size_t w, r;

	for (r = 0, w = 0; r < h->count; r++)
	{
		http_header item = h->items[r];
		if (!http_slice_eq_str_ci(item.name, name))
			h->items[w++] = item;
	}

	h->count = w;
	// return 1 if a removal happened
	return w != r;
}
