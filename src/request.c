#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "http.h"

http_parsed_request *http_request_new(void)
{
	return calloc(1, sizeof(http_parsed_request));
}

void http_request_reset(http_parsed_request *req)
{
	req->pub.method = (http_slice){0};
	req->pub.target = (http_slice){0};
	req->pub.path = (http_slice){0};
	req->pub.query = (http_slice){0};
	req->pub.version = (http_slice){0};
	req->pub.body = (http_slice){0};
	req->headers.count = 0;
	req->pub.headers = &req->headers;
}

void http_request_free(http_parsed_request *req)
{
	if (!req) return;
	free(req);
}
