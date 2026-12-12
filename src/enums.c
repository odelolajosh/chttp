#include <stdint.h>
#include <string.h>
#include "http.h"
#include "http_internal.h"


http_method http_method_from_slice(http_slice s)
{
	static const struct { const char *name; http_method m; } table[] = {
		{ "GET",    HTTP_METHOD_GET    },
		{ "POST",   HTTP_METHOD_POST   },
		{ "PUT",    HTTP_METHOD_PUT    },
		{ "PATCH",  HTTP_METHOD_PATCH  },
		{ "DELETE", HTTP_METHOD_DELETE },
	};

	for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
		size_t n = strlen(table[i].name);
		if (s.len == n && memcmp(s.p, table[i].name, n) == 0)
			return table[i].m;
	}
	return HTTP_METHOD_UNKNOWN;
}


http_method http_method_make(const uint8_t *buf, size_t buflen, size_t off, size_t len)
{
	http_slice s = {0};

	if (http_slice_make(&s, buf, buflen, off, len))
	{
		return http_method_from_slice(s);
	}

	return HTTP_METHOD_UNKNOWN;
}

const char *http_status_reason(http_status s)
{
	switch (s) {
	case HTTP_STATUS_OK:                    return "OK";
	case HTTP_STATUS_CREATED:               return "Created";
	case HTTP_STATUS_BAD_REQUEST:           return "Bad Request";
	case HTTP_STATUS_NOT_FOUND:             return "Not Found";
	case HTTP_STATUS_PAYLOAD_TOO_LARGE:     return "Payload Too Large";
	case HTTP_STATUS_HEADERS_TOO_LARGE:     return "Request Header Fields Too Large";
	case HTTP_STATUS_INTERNAL_ERROR:        return "Internal Server Error";
	case HTTP_STATUS_NOT_IMPLEMENTED:       return "Not Implemented";
	case HTTP_STATUS_METHOD_NOT_ALLOWED:		return "Method Not Allowed";
	case HTTP_STATUS_VERSION_NOT_SUPPORTED: return "HTTP Version Not Supported";
	}
	return "Unknown";
}

/* ---- Public API (chttp.h) ---------------------------------------------- */

const char *http_strerror(int err)
{
	/* TODO(SPEC 4): one message per HTTP_ERR_* code. */
	(void)err;
	return "unknown error (http_strerror not implemented)";
}

const char *http_status_text(int status)
{
	/* TODO(SPEC 4, 7 step 3): cover all common codes, then fall back to
	 * the class text ("Client Error" for 4xx, ...). */
	return http_status_reason(status);
}
