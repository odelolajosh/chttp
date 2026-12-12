# chttp

A small HTTP/1.1 library in C, with an API modeled on Go's `net/http`.

chttp is a hobby project for learning C and HTTP by building both by hand:
the parser, the router, the response writer and the connection loop are all
written from scratch, with no dependencies beyond the C standard library and
POSIX sockets.

```c
#include "chttp.h"

static void hello(http_response *w, const http_request *r, void *ctx)
{
	(void)ctx;
	http_response_printf(w, "hello, %.*s\n", (int)r->path.len, (const char *)r->path.p);
}

int main(void)
{
	http_mux *mux = http_mux_new();
	http_mux_handle(mux, "GET /hello/", hello, NULL);
	return http_listen_and_serve(":8080", mux);
}
```

## Status

| Part | State |
|---|---|
| Request parser | Done |
| Router (`http_mux`) | Done |
| Response writer | Done |
| Server (`http_listen_and_serve`) | Working |
| Client (`http_get`, `http_post`) | Not started |

[SPEC.md](SPEC.md) is the full design, and its section 7 tracks the
implementation plan.

## Building

You need a C11 compiler and `make`. chttp is developed on macOS and should
build on any POSIX system.

```sh
make          # build/libchttp.a and the example programs
make test     # build and run every test suite
make clean    # remove all build output
```

Code is compiled with `-Wall -Wextra -Wpedantic`, and new warnings are
treated as bugs.

## Running the examples

```sh
make
./build/example_server              # listens on :8080
```

In another terminal:

```sh
curl http://localhost:8080/hello/world      # 200: hello, /hello/world
curl -d 'some data' http://localhost:8080/items   # 201: echoes the body
curl http://localhost:8080/items            # 405, with Allow: POST
curl http://localhost:8080/nope             # 404
```

| Program | Source | What it shows |
|---|---|---|
| `build/example_server` | [examples/server.c](examples/server.c) | Routes, status codes, `http_error`, echoing a body |
| `build/example_hello` | [examples/hello.c](examples/hello.c) | The smallest possible server |
| `build/example_client` | [examples/client.c](examples/client.c) | The client API (waiting on the client library) |

## Using the library

Include `chttp.h` and link against `build/libchttp.a`:

```sh
cc -Iinclude -o myserver myserver.c build/libchttp.a
```

### Handlers

A handler gets the response to fill in, the request, and the `ctx` pointer
given when the route was registered:

```c
void handler(http_response *w, const http_request *r, void *ctx);
```

| Call | Effect |
|---|---|
| `http_response_set_status(w, 201)` | Set the status (default 200) |
| `http_response_set_header(w, name, value)` | Set a header, replacing earlier values |
| `http_response_add_header(w, name, value)` | Add a header, keeping earlier values |
| `http_response_write(w, data, len)` | Append bytes to the body |
| `http_response_printf(w, fmt, ...)` | Append formatted text to the body |
| `http_error(w, status, msg)` | Replace the response with a plain-text error |

Responses are buffered and sent in one write after the handler returns.
`Content-Length` is always set by the library, and `Content-Type` defaults to
`text/plain; charset=utf-8` when the handler writes a body without setting
one. If a write fails (for example, the body goes over the 8 MiB limit), the
client gets a `500` instead of a truncated body.

The request's `method`, `path`, `query` and `body` are `http_slice` values:
a pointer and a length into the receive buffer, not NUL-terminated strings.
They are valid only during the handler call; use `http_slice_dup` to keep a
copy.

### Routing

Patterns follow Go 1.22's `ServeMux`:

| Pattern | Matches |
|---|---|
| `"/about"` | exactly `/about`, any method |
| `"/static/"` | `/static/` and everything under it |
| `"/"` | every path |
| `"POST /items"` | `POST /items` only |
| `"GET /items"` | `GET` and `HEAD` for `/items` |

The longest matching path wins, and a pattern with a method beats one
without. A path that matches only under other methods gets `405` with an
`Allow` header; no match at all gets `404`. Registering the same pattern
twice returns `HTTP_ERR_EXISTS`.

## How it works

- **Zero-copy parsing.** The parser re-parses the connection buffer from the
  start until a full request has arrived, and hands out slices into that
  buffer instead of copying.
- **One process per connection.** Each connection is handled in a forked
  child, so a crash in a handler only drops that connection. The flip side is
  that handlers don't share memory: a global changed in one request isn't
  seen by the next connection.
- **Connections** support keep-alive and pipelining, time out after 10 s of
  inactivity, and serve at most 100 requests each.

### Limits

| Limit | Value |
|---|---|
| Request head (request line + headers) | 8 KiB |
| Request body | 1 MiB |
| Headers per message | 64 |
| Response headers | 4 KiB |
| Response body | 8 MiB |

### Not supported

TLS, HTTP/2, `Transfer-Encoding: chunked`, streaming bodies, redirects,
cookies, configurable limits and graceful shutdown. See SPEC.md section 1
for the reasoning.

## Project layout

| Path | Contents |
|---|---|
| `include/chttp.h` | The public API, and the only header programs should use |
| `src/` | The library and its internal headers (`http.h`, `http_internal.h`) |
| `examples/` | Programs that use only the public API |
| `tests/` | Unit tests, using the small harness in `tests/test.h` |
| `SPEC.md` | The design and implementation plan |
| `AGENTS.md` | Ground rules for AI coding assistants working in this repo |
