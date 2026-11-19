/**
 * client.c
 * http_get / http_post / http_do (SPEC.md 6).
 */

#include <stddef.h>
#include "http.h"
#include "http_internal.h"

int http_get(const char *url, http_client_response **out)
{
	return http_do("GET", url, NULL, NULL, 0, out);
}

int http_post(const char *url, const char *content_type,
              const void *body, size_t len, http_client_response **out)
{
	return http_do("POST", url, content_type, body, len, out);
}

int http_do(const char *method, const char *url, const char *content_type,
            const void *body, size_t len, http_client_response **out)
{
	/* TODO(SPEC 6.1): parse the URL.
	 * TODO(SPEC 6.2): connect and send the request.
	 * TODO(SPEC 6.3): read and parse the response (SPEC 7 step 7). */
	(void)method;
	(void)url;
	(void)content_type;
	(void)body;
	(void)len;
	*out = NULL;
	return HTTP_ERR_UNSUPPORTED;
}

void http_client_response_free(http_client_response *res)
{
	/* TODO(SPEC 6.3): free the response and its buffer. */
	(void)res;
}
