#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include "http_internal.h"

http_parse_status http_headers_add(http_headers *h, http_slice name, http_slice value)
{
	if (h->count == HTTP_MAX_HEADERS)
		return HTTP_PARSE_TOO_LARGE;

	h->items[h->count++] = (http_header){ name, value };
	return HTTP_PARSE_OK;
}

const http_slice *http_headers_next(const http_headers *h, const char *name, size_t *iter)
{
	for (; *iter < h->count; (*iter)++) {
		if (http_slice_eq_ci(h->items[*iter].name, name))
			return &h->items[(*iter)++].value;
	}
	return NULL;
}

const http_slice *http_headers_get(const http_headers *h, const char *name)
{
	size_t it = 0;
	return http_headers_next(h, name, &it);
}
