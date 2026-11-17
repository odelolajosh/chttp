CC := cc
CFLAGS := -O2 -g -Wall -Wextra -Wpedantic -std=c11
CPPFLAGS = -Iinclude

SRC := $(wildcard src/*.c)
HDRS := $(wildcard include/*.h)

all: client server

client: client.c $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) client.c

server: server.c $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) server.c

test_http: tests/test_http.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_http.c

test_parser: tests/test_parser.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_parser.c

test_mem: tests/test_mem.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ src/mem.c tests/test_mem.c

test_headers: tests/test_headers.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ src/mem.c src/headers.c tests/test_headers.c

test_request: tests/test_request.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_request.c

test_response: tests/test_response.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_response.c

clean:
	rm -rf server client test_* *.dSYM
