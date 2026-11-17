/**
 * client.c
 * A stream socket client application
 *
 * usage: ./client [hostname] <port>
 */

#include <arpa/inet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>
#include <string.h>

#define MAXDATASIZE 100

void *get_in_addr(struct sockaddr *sa)
{
  if (sa->sa_family == AF_INET)
    return &((struct sockaddr_in *) sa)->sin_addr;
  else
    return &((struct sockaddr_in6 *) sa)->sin6_addr;
}

int main(int argc, char **argv)
{
  const char *port, *hostname;
  struct addrinfo hints, *ai, *p;
  int status, numbytes;
  int sockfd;
  char s[INET6_ADDRSTRLEN];
  char buf[MAXDATASIZE];
  int rv;

  if (argc == 2)
  {
    hostname = "localhost";
    port = argv[1];
  }
  else if (argc == 3)
    hostname = argv[1], port = argv[2];
  else
  {
    fprintf(stderr, "usage: ./client [hostname] <port>\n");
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
      perror("client: socket");
      continue;
    }

    inet_ntop(p->ai_family, get_in_addr((struct sockaddr *)p->ai_addr), s, sizeof s);
    printf("client: attempting connection to %s\n", s);

    if (connect(sockfd, p->ai_addr, p->ai_addrlen) == -1) {
        perror("client: connect");
        close(sockfd);
        continue;
    }

    break;
  }

  if (p == NULL)
  {
    fprintf(stderr, "client: failed to connect\n");
    exit(1);
  }

  inet_ntop(p->ai_family, get_in_addr((struct sockaddr *)p->ai_addr), s, sizeof s);
  printf("client: connected to %s\n", s);

  freeaddrinfo(ai);

  if ((numbytes = recv(sockfd, buf, MAXDATASIZE-1, 0)) == -1) {
    perror("recv");
    exit(1);
  }

  buf[numbytes] = '\0';

  printf("%s\n",buf);

  close(sockfd);

  return 0;
}
