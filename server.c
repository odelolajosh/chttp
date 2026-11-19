/**
 * server.c
 * A stream socket server
 *
 * usage: ./server [hostname] <port>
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

static void handle_connection(int fd);
static int handle_request(int fd, const http_parsed_request *req, int close_after);
static void send_error(int fd, http_status status);

int main(int argc, char **argv)
{
  char *port, *hostname;
  struct addrinfo hints, *ai, *p;
  struct sockaddr_storage my_addr, their_addr;
  socklen_t sin_size;
  int status;
  int sockfd, newfd;
  int yes = 1;
  char s[INET6_ADDRSTRLEN];
  struct sigaction sa;
  struct sigaction ign;

  /* Line-buffer stdout so log lines appear immediately, even when it
   * is redirected to a file or pipe (which is fully buffered by default). */
  setvbuf(stdout, NULL, _IOLBF, 0);

  if (argc == 2)
  {
    hostname = "localhost";
    port = argv[1];
  }
  else if (argc == 3)
    hostname = argv[1], port = argv[2];
  else
  {
    fprintf(stderr, "usage: ./server [hostname] <port>\n");
    exit(1);
  }

  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_flags = AI_PASSIVE;
  hints.ai_socktype = SOCK_STREAM;

  if ((status = getaddrinfo(hostname, port, &hints, &ai)) != 0)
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

      handle_connection(newfd);

      /* _exit, not exit: exit() would flush the copy of the parent's
       * stdio buffer this child inherited, duplicating its log lines. */
      _exit(0);
    }

    close(newfd);
  }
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

	if (v && http_slice_eq_ci(*v, "close"))
		return 1;

	return http_slice_eq_ci(req->version, "HTTP/1.0");
}

static void handle_connection(int fd)
{
	struct timeval tv = { .tv_sec = IDLE_TIMEOUT_SEC };
	conn c = {
		.fd = fd,
		.buf = malloc(CONN_BUF_SIZE)
	};
	http_parsed_request *req  = http_request_new();

	if (!c.buf || !req)
		goto out;

	/* recv/write fail with EAGAIN instead of blocking forever. */
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

	for (int served = 0; served < MAX_REQUEST_PER_CONN; served++)
	{
		http_parse_status st;
		size_t consumed;

		// Read until the buffer holds a complete request
		while ((st = http_request_parse(req, c.buf, c.used, &consumed)) == HTTP_PARSE_INCOMPLETE)
		{
			if (!conn_fill(&c))
				goto out;
		}

		if (st == HTTP_PARSE_ERROR)
		{
			send_error(fd, HTTP_STATUS_BAD_REQUEST);
			goto out;
		}

		if (st == HTTP_PARSE_TOO_LARGE)
		{
			send_error(fd, HTTP_STATUS_PAYLOAD_TOO_LARGE);
			goto out;
		}

		// Handle it, then drop its bytes.
		/* Also close after the last request this connection may serve,
		 * so the client is told before the loop ends. */
		int close_after = wants_close(req) || served == MAX_REQUEST_PER_CONN - 1;
		if (!handle_request(fd, req, close_after))
			goto out;

		conn_consume(&c, consumed);

		if (close_after)
			break;
	}

out:
	http_request_free(req);
	free(c.buf);
	close(fd);
}

static int handle_request(int fd, const http_parsed_request *req, int close_after)
{
	(void)req;

	http_response *res = http_response_new();
	if (!res)
		return 0;

	http_response_set_status(res, HTTP_STATUS_OK);
	http_response_set_header(res, "Content-Type", "text/plain");
	if (close_after)
		http_response_set_header(res, "Connection", "close");
	http_response_set_body(res, (const uint8_t *)"hello\n", 6);

	int ok = http_response_send(res, fd) >= 0;
	http_response_free(res);
	return ok;
}

static void send_error(int fd, http_status status)
{
	http_response *res = http_response_new();
	if (!res) return;

	http_response_set_status(res, status);
	/* Every caller closes the connection after an error. */
	http_response_set_header(res, "Connection", "close");

	http_response_send(res, fd);
	http_response_free(res);
}
