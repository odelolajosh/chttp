/**
 * server.c
 * http_listen_and_serve: accept loop and per-connection handling
 *
 * The root-level server.c already has a working accept loop and
 * handle_connection. SPEC.md 7 step 5 moves that code here; after that
 * the root server.c can be deleted in favor of examples/server.c.
 */

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stddef.h>
#include <stdlib.h>
#include <netdb.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include "http.h"
#include "http_internal.h"

#define DEFAULT_HOST "localhost"
#define BACKLOG 10

void sigchld_handler(int num)
{
	(void) num;
  int status;

  // waitpid() might override errono, so we save and restore it
  int saved_errno = errno;

  // Loop to reap ALL terminated children currently waiting
  // WNOHANG ensures the call returns immediately if no other children are dead
  while (waitpid(-1, &status, WNOHANG) > 0);

  errno = saved_errno;
}

void *get_in_addr(struct sockaddr *sa)
{
  if (sa->sa_family == AF_INET)
    return &((struct sockaddr_in *) sa)->sin_addr;
  else
    return &((struct sockaddr_in6 *) sa)->sin6_addr;
}

in_port_t get_in_port(struct sockaddr *sa)
{
  if (sa->sa_family == AF_INET)
    return ntohs(((struct sockaddr_in *) sa)->sin_port);
  else
    return ntohs(((struct sockaddr_in6 *) sa)->sin6_port);
}

typedef struct {
	char *port, *hostname;
} addrinput;

static int parse_addrinput(const char *addr, addrinput *ain)
{
	char *delimiter;
	size_t i, hostlen, addrlen;

	if ((delimiter = strrchr(addr, ':')) == NULL)
		return 0;

	i = delimiter - addr;
	addrlen = strlen(addr);

	if (i > 0)
	{
		ain->hostname = malloc(i + 1);
		if (!ain->hostname)
			return 0;

		memcpy(ain->hostname, addr, i);
		ain->hostname[i] = '\0';
	}
	else
	{
		hostlen = strlen(DEFAULT_HOST);
		ain->hostname = malloc(hostlen + 1);
		if (!ain->hostname)
			return 0;

		memcpy(ain->hostname, DEFAULT_HOST, hostlen);
		ain->hostname[hostlen] = '\0';
	}

	ain->port = malloc(addrlen - i);
	if (!ain->port)
		return 0;

	memcpy(ain->hostname, addr, i);
	ain->hostname[i] = '\0';
	memcpy(ain->port, delimiter + 1, addrlen - i - 1);
	ain->port[addrlen - i - 1] = '\0';
	return 1;
}

static void handle_connection(int fd, http_mux *m);

int http_listen_and_serve(const char *addr, http_mux *mux)
{
	addrinput ain;
	struct addrinfo hints, *ai, *p;
  struct sockaddr_storage my_addr, their_addr;
  socklen_t sin_size;
  int status;
  int sockfd, newfd;
  int yes = 1;
  char s[INET6_ADDRSTRLEN];
  struct sigaction sa;
  struct sigaction ign;

	if (!parse_addrinput(addr, &ain))
		return HTTP_ERR_ADDR;

	printf("host: %s; port: %s\n", ain.hostname, ain.port);

	memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_flags = AI_PASSIVE;
  hints.ai_socktype = SOCK_STREAM;

  if ((status = getaddrinfo(ain.hostname, ain.port, &hints, &ai)) != 0)
  {
    fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(status));
    return 2;
  }

  for (p = ai; p != NULL; p = p->ai_next)
  {
    if ((sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol)) == -1)
    {
      perror("server: socket");
      continue;
    }

    if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int)) == -1)
    {
      perror("setsockopt");
      exit(1);
    }

    if (bind(sockfd, p->ai_addr, p->ai_addrlen) == -1)
    {
      close(sockfd);
      perror("server: bind");
      continue;
    }

    break;
  }

  freeaddrinfo(ai);

  if (p == NULL)
  {
    fprintf(stderr, "server: failed to bind\n");
    exit(1);
  }

  if ((listen(sockfd, BACKLOG)) == -1)
  {
    perror("server: listen");
    exit(1);
  }

  sa.sa_handler = sigchld_handler;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART | SA_NOCLDSTOP; // SA_RESTART prevents system call interruptions
  if (sigaction(SIGCHLD, &sa, NULL) == -1)
  {
  	perror("sigaction: SIGCHLD");
   exit(1);
  }

  memset(&ign, 0, sizeof ign);
  ign.sa_handler = SIG_IGN;
  sigemptyset(&ign.sa_mask);
  if (sigaction(SIGPIPE, &ign, NULL) == -1)
  {
    perror("sigaction: SIGPIPE");
    exit(1);
  }

  sin_size = sizeof my_addr;
  if (getsockname(sockfd, (struct sockaddr *)&my_addr, &sin_size) == -1)
  	perror("server: getsockname");
  else
  {
  	inet_ntop(my_addr.ss_family, get_in_addr((struct sockaddr *)&my_addr), s, sizeof s);
	  printf("server: listening on %s:%d\n", s, get_in_port((struct sockaddr *)&my_addr));
  }

  while (1)
  {
    sin_size = sizeof their_addr;
    if ((newfd = accept(sockfd, (struct sockaddr *)&their_addr, &sin_size)) == -1)
    {
      perror("server: accept");
      continue;
    }

    inet_ntop(their_addr.ss_family, get_in_addr((struct sockaddr *)&their_addr), s, sizeof s);
    printf("server: got connection from %s\n", s);

    if (!fork())
    {
      close(sockfd);

      handle_connection(newfd, mux);

      /* _exit, not exit: exit() would flush the copy of the parent's
       * stdio buffer this child inherited, duplicating its log lines. */
      _exit(0);
    }

    close(newfd);

    // TEST
    // break;
  }

	return HTTP_ERR_UNSUPPORTED;
}

#define CONN_BUF_SIZE (HTTP_MAX_HEADER_BYTES + HTTP_MAX_REQUEST_BODY)
#define MAX_REQUEST_PER_CONN 100
#define IDLE_TIMEOUT_SEC 10

typedef struct {
	int fd;
	uint8_t *buf;
	size_t used;
} conn;

/* Read more bytes. Returns 0 on EOF, timeout, error or full buffer */
static int conn_fill(conn *c)
{
	if (c->used == CONN_BUF_SIZE)
		return 0;

	for (;;)
	{
		ssize_t n = recv(c->fd, c->buf + c->used, CONN_BUF_SIZE - c->used, 0);
		if (n > 0)
		{
			c->used += (size_t) n;
			return 1;
		}

		if (n < 0 && errno == EINTR)
			continue;

		return 0; // peer closed. -1: error, or SO_RCVTIMEO expired
	}
}

/* Drop the first n bytes (one handled request) from the buffer. */
static void conn_consume(conn *c, size_t n)
{
	memmove(c->buf, c->buf + n, c->used - n);
	c->used -= n;
}

static int wants_close(const http_parsed_request *req)
{
	const http_slice *v = http_header_get(&req->headers, "Connection");

	if (v && http_slice_eq_str_ci(*v, "close"))
		return 1;

	return http_slice_eq_str_ci(req->pub.version, "HTTP/1.0");
}

static void handle_connection(int fd, http_mux *m)
{
	struct timeval tv = { .tv_sec = IDLE_TIMEOUT_SEC };
	conn c = {
		.fd = fd,
		.buf = malloc(CONN_BUF_SIZE)
	};

	http_parsed_request *r  = http_request_new();
	http_response *w = http_response_new();

	if (!c.buf || !r || !w)
		goto out;

	/* recv/write fail with EAGAIN instead of blocking forever. */
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

	for (int served = 0; served < MAX_REQUEST_PER_CONN; served++)
	{
		http_parse_status st;
		size_t consumed;
		const http_mux_route *route;
		char allow[128];

		http_response_reset(w);
		http_request_reset(r);

		// Read until the buffer holds a complete request
		while ((st = http_request_parse(r, c.buf, c.used, &consumed)) == HTTP_PARSE_INCOMPLETE)
		{
			if (!conn_fill(&c))
				goto out;
		}

		if (st != HTTP_PARSE_OK)
		{
			if (st == HTTP_PARSE_HEADERS_TOO_LARGE || st == HTTP_PARSE_BODY_TOO_LARGE)
				http_error(w, HTTP_STATUS_PAYLOAD_TOO_LARGE, "Payload too large");
			else
				http_error(w, HTTP_STATUS_BAD_REQUEST, "Bad request");

			http_response_set_header(w, "Connection", "close");
			http_response_send(w, fd);
			goto out;
		}

		/* HEAD: headers only (RFC 9110 §9.3.2) */
		w->omit_body = http_slice_eq_str(r->pub.method, "HEAD");

		printf("Request:");
		printf(" %.*s", (int)r->pub.method.len, r->pub.method.p);
		printf(" %.*s\n", (int)r->pub.path.len, r->pub.path.p);

		switch (http_mux_match(m, r->pub.method, r->pub.path, &route, allow, sizeof allow))
		{
			case 200:
				route->fn(w, &r->pub, route->ctx);
				break;
			case 405:
				http_error(w, HTTP_STATUS_METHOD_NOT_ALLOWED, "Method Not Allowed");
				http_response_set_header(w, "Allow", allow);
				break;
			default:
				http_error(w, HTTP_STATUS_NOT_FOUND, "Not Found");
		}

		printf("Response: %d", w->status);
		printf(" body: %.*s\n", (int)w->body.len, w->body.p);

		// Handle it, then drop its bytes.
		/* Also close after the last request this connection may serve,
		 * so the client is told before the loop ends. */
		int close_after = wants_close(r) || served == MAX_REQUEST_PER_CONN - 1;
		if (close_after)
			http_response_set_header(w, "Connection", "close");

		if (http_response_send(w, fd) != HTTP_OK)
			goto out; // Partial write, connection is unusable

		conn_consume(&c, consumed);

		if (close_after)
			break;
	}

out:
	http_request_free(r);
	http_response_free(w);
	free(c.buf);
	close(fd);
}
