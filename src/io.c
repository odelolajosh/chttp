#include <unistd.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include "http_internal.h"

void http_writer_init(http_writer *w, int fd)
{
	w->fd = fd;
	w->failed = 0;
	w->used = 0;
}

int http_write_all(int fd, const uint8_t *p, size_t len)
{
	while (len > 0)
	{
		ssize_t w = write(fd, p, len);
		if (w < 0)
		{
			if (errno == EINTR)
				continue;
			return -1;
		}

		p += w;
		len -= (size_t) w;
	}

	return 0;
}

int http_writer_flush(http_writer *w)
{
	if (!w->failed && w->used > 0 && http_write_all(w->fd, w->buf, w->used) < 0)
	{
		w->failed = 1;
		return HTTP_ERR_IO;
	}

	w->used = 0;
	return HTTP_OK;
}

void http_writer_put(http_writer *w, const void *src, size_t n)
{
	const uint8_t *s = src;

	while (n > 0 && !w->failed)
	{
		size_t k = sizeof w->buf - w->used;
		if (k > n)
			k = n;

		memcpy(w->buf + w->used, s, k);
		w->used += k;
		s += k;
		n -= k;

		if (w->used == sizeof w->buf)
			http_writer_flush(w);
	}
}

void http_writer_puts(http_writer *w, const char *src)
{
	http_writer_put(w, src, strlen(src));
}
