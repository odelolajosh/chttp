# chttp: a minimal net/http-style API

Status: draft, v1

chttp should expose a small public API modeled on Go's `net/http`: a router,
`ListenAndServe`, a handler signature, and `Get`/`Post` for clients. The
parser, the buffered writer and the connection loop stay private.

## 1. Goals and non-goals

### Goals

- Write a working server in about 10 lines: register handlers on a router,
  then call `http_listen_and_serve`.
- Write a working client in about 5 lines: call `http_get` or `http_post`,
  then read the status, headers and body.
- Ship one public header, `chttp.h`. Everything else lives in
  `http_internal.h`.
- Keep the current design: zero-copy slices, responses buffered and sent
  in one write, one forked process per connection.

### Non-goals for v1

- TLS (`https://`)
- HTTP/2
- `Transfer-Encoding: chunked`
- Streaming request or response bodies
- Following redirects
- Cookies
- Configurable timeouts and limits
- Graceful shutdown

## 2. Usage

### Server

```c
#include "chttp.h"

static void hello(http_response *w, const http_request *r, void *ctx)
{
	(void)ctx;
	http_response_set_header(w, "Content-Type", "text/plain");
	http_response_printf(w, "hello, %.*s\n", (int)r->path.len, (const char *)r->path.p);
}

static void create_item(http_response *w, const http_request *r, void *ctx)
{
	(void)ctx;
	if (r->body.len == 0) {
		http_error(w, 400, "empty body");
		return;
	}
	http_response_set_status(w, 201);
	http_response_write(w, r->body.p, r->body.len);   /* echo */
}

int main(void)
{
	http_mux *mux = http_mux_new();
	http_mux_handle(mux, "/hello/", hello, NULL);
	http_mux_handle(mux, "POST /items", create_item, NULL);
	return http_listen_and_serve(":8080", mux);   /* returns only on setup error */
}
```

### Client

```c
#include <stdio.h>
#include "chttp.h"

int main(void)
{
	http_client_response *res;
	int err = http_get("http://localhost:8080/hello/world", &res);

	if (err) {
		fprintf(stderr, "get: %s\n", http_strerror(err));
		return 1;
	}
	printf("%d %.*s", res->status, (int)res->body.len, (const char *)res->body.p);
	http_client_response_free(res);
	return 0;
}
```

## 3. Mapping from Go

| Go | chttp |
|---|---|
| `http.NewServeMux()` | `http_mux_new()` |
| `mux.HandleFunc(pattern, fn)` | `http_mux_handle(mux, pattern, fn, ctx)` |
| `http.ListenAndServe(addr, mux)` | `http_listen_and_serve(addr, mux)` |
| `func(w ResponseWriter, r *Request)` | `void fn(http_response *w, const http_request *r, void *ctx)` |
| `w.Header().Set(k, v)` | `http_response_set_header(w, k, v)` |
| `w.Header().Add(k, v)` | `http_response_add_header(w, k, v)` |
| `w.WriteHeader(code)` | `http_response_set_status(w, code)` |
| `w.Write(b)` | `http_response_write(w, data, len)` |
| `fmt.Fprintf(w, ...)` | `http_response_printf(w, fmt, ...)` |
| `http.Error(w, msg, code)` | `http_error(w, code, msg)` |
| `r.Method` | `r->method` |
| `r.URL.Path` | `r->path` |
| `r.URL.RawQuery` | `r->query` |
| `r.Header.Get(k)` | `http_header_get(r->headers, k)` |
| `io.ReadAll(r.Body)` | `r->body` (the body is already fully read) |
| `http.Get(url)` | `http_get(url, &res)` |
| `http.Post(url, ct, body)` | `http_post(url, ct, data, len, &res)` |
| `resp.StatusCode` | `res->status` |
| `resp.Header` | `res->headers` |
| `resp.Body` | `res->body` |
| `resp.Body.Close()` | `http_client_response_free(res)` |

C has no closures, so handlers take a `void *ctx` argument instead. Pass
app state through it. It's the pointer given to `http_mux_handle`.

## 4. Public header

```c
/* chttp.h */

#include <stddef.h>
#include <stdint.h>

/* ---- Common ---- */

/* A view into a buffer. NOT NUL-terminated: print with "%.*s". */
typedef struct {
	const uint8_t *p;
	size_t len;
} http_slice;

int   http_slice_eq(http_slice s, const char *lit);
int   http_slice_eq_ci(http_slice s, const char *lit);   /* ASCII case-insensitive */
char *http_slice_dup(http_slice s);                      /* malloc'd NUL-terminated copy */

typedef struct http_headers http_headers;   /* opaque */

/* Case-insensitive lookup. Returns NULL if the header is absent. */
const http_slice *http_header_get(const http_headers *h, const char *name);

/* Iterate repeated headers. Start with *iter = 0. Returns NULL when done. */
const http_slice *http_header_next(const http_headers *h, const char *name, size_t *iter);

/* Error codes. 0 is success; errors are negative. */
enum {
	HTTP_OK              =  0,
	HTTP_ERR_ADDR        = -1,   /* bad address or URL */
	HTTP_ERR_DNS         = -2,   /* name resolution failed */
	HTTP_ERR_CONNECT     = -3,   /* connect, bind or listen failed */
	HTTP_ERR_IO          = -4,   /* read/write failed or timed out */
	HTTP_ERR_PROTOCOL    = -5,   /* malformed message from the peer */
	HTTP_ERR_TOO_LARGE   = -6,   /* message over a size limit */
	HTTP_ERR_UNSUPPORTED = -7,   /* https://, chunked encoding, ... */
	HTTP_ERR_NOMEM       = -8,
	HTTP_ERR_EXISTS      = -9,   /* duplicate route pattern */
};

const char *http_strerror(int err);

/* "Not Found" for 404. Unknown codes get their class's text, e.g.
 * "Client Error" for 4xx. */
const char *http_status_text(int status);

/* ---- Server ---- */

typedef struct {
	http_slice method;    /* "GET" */
	http_slice target;    /* "/a/b?x=1" exactly as sent */
	http_slice path;      /* "/a/b" */
	http_slice query;     /* "x=1"; empty if there is no '?' */
	http_slice version;   /* "HTTP/1.1" */
	const http_headers *headers;
	http_slice body;      /* empty if there is no body */
} http_request;

typedef struct http_response http_response;   /* opaque: the response writer */

typedef void (*http_handler_fn)(http_response *w, const http_request *r, void *ctx);

void http_response_set_status(http_response *w, int status);

/* Return 1 on success, 0 if the name or value is invalid or storage is full. */
int  http_response_set_header(http_response *w, const char *name, const char *value);
int  http_response_add_header(http_response *w, const char *name, const char *value);

/* Append to the body. Return 1 on success, 0 if the body cap is exceeded. */
int  http_response_write(http_response *w, const void *data, size_t len);
int  http_response_printf(http_response *w, const char *fmt, ...);

/* Replace the response with a plain-text error. */
void http_error(http_response *w, int status, const char *msg);

typedef struct http_mux http_mux;

http_mux *http_mux_new(void);
int       http_mux_handle(http_mux *m, const char *pattern, http_handler_fn fn, void *ctx);
void      http_mux_free(http_mux *m);

/* Serve forever. Returns a negative HTTP_ERR_* only if setup fails. */
int http_listen_and_serve(const char *addr, http_mux *mux);

/* ---- Client ---- */

typedef struct {
	int status;                    /* 200, 404, ... */
	http_slice status_text;        /* "OK", as sent by the server */
	const http_headers *headers;
	http_slice body;
	/* private storage follows */
} http_client_response;

int  http_get(const char *url, http_client_response **out);
int  http_post(const char *url, const char *content_type,
               const void *body, size_t len, http_client_response **out);
int  http_do(const char *method, const char *url, const char *content_type,
             const void *body, size_t len, http_client_response **out);
void http_client_response_free(http_client_response *res);
```

## 5. Server semantics

### 5.1 Addresses

`http_listen_and_serve` accepts these address forms:

- `"host:port"`
- `":port"`, which listens on all interfaces
- `"[::1]:port"` for IPv6 literals

If setup fails (bad address, DNS, `bind`, `listen`), it returns a negative
`HTTP_ERR_*`. Otherwise it never returns.

### 5.2 Routing

Routing is modeled on Go 1.22's `ServeMux`:

- **Exact paths:** `"/path"` matches only `/path`.
- **Subtrees:** `"/dir/"`, with a trailing slash, matches `/dir/` and
  everything under it, such as `/dir/x/y`. `"/"` matches every path.
- **Methods:** `"GET /path"` restricts a route to one method. A `GET`
  route also matches `HEAD`, and the server drops the body for `HEAD`.
- **Precedence:** the longest matching path wins. When both a
  method-specific and a method-less pattern match the same path, the
  method-specific one wins.
- **Duplicates:** registering an identical pattern twice returns
  `HTTP_ERR_EXISTS`.
- **No match:**
  - If no pattern matches the path, the response is 404.
  - If the path matches but no route allows the method, the response is
    405, with an `Allow` header listing the methods that are allowed.

Matching uses the raw `path` with no percent-decoding and no `.`/`..`
cleanup in v1.

### 5.3 Responses

The response is buffered. Unlike Go, nothing reaches the network while the
handler runs. When the handler returns, the server sends the status line,
the headers and the body in one buffered write.

- **Status:** 200 unless set. Calling `set_status` more than once is
  allowed, and the last call wins. Go only honors the first call.
- **Content-Length:** always added by the server. A `Content-Length` set
  by the handler is ignored.
- **Content-Type:** if the handler wrote a body and didn't set this
  header, it defaults to `text/plain; charset=utf-8`. There is no content
  sniffing.
- **Connection:** `Connection: close` is added when the server will close
  after this response (see 5.5).
- **Body cap:** the body is limited to `HTTP_MAX_RESPONSE_BODY` (8 MiB). A
  `write` or `printf` that would exceed it returns 0 and appends nothing.
  If the handler returns with a write having failed, the client gets a
  500 instead of a partial body.
- **Header validation:** names must be HTTP tokens. Values must not
  contain CR, LF or NUL. Invalid input makes `set_header` and
  `add_header` return a corresponding `HTTP_ERR_*`, which prevents header injection.
- **`http_error`:** discards anything already written to the body, sets
  the status, sets `Content-Type: text/plain; charset=utf-8`, and writes
  `msg` followed by `\n`.

### 5.4 Requests

- **Lifetime:** `r` and every slice inside it are valid only during the
  handler call. Use `http_slice_dup` to copy anything you need to keep.
- **Body:** the server reads the whole body before calling the handler.
  It is capped at `HTTP_MAX_REQUEST_BODY` (1 MiB). Larger bodies get a 413
  without calling a handler.
- **Parse errors:** the server responds 400 (malformed), 413 (body too
  large) or 431 (headers too large) without calling a handler.
- **Transfer-Encoding:** a request with `Transfer-Encoding` gets a 501.

### 5.5 Connections

This is the current `handle_connection` behavior, kept as-is:

- HTTP/1.1 keep-alive and pipelined requests
- A 10 s idle timeout for reads and writes (`SO_RCVTIMEO`/`SO_SNDTIMEO`)
- At most 100 requests per connection
- The server closes after the response when the request has
  `Connection: close`, when it is HTTP/1.0, at the request limit, or after
  any error response
- `SIGPIPE` is ignored, so writing to a closed socket fails cleanly
  instead of killing the process

### 5.6 Process model

Each connection is handled in a forked child process. This is the biggest
difference from Go: **handlers do not share memory.** A global counter
incremented in a handler only changes in that child's copy. Shared state
must live outside the process, in a file, a database or a pipe.

Other consequences:

- `ctx` pointers are valid in the child, because the child is a copy of
  the parent at the time it accepted the connection. Changes a handler
  makes through `ctx` are not seen by other connections.
- A crash in a handler kills only that connection's child.

## 6. Client semantics

### 6.1 URLs

- Only `http://host[:port][/path][?query]` is supported. The default port
  is 80, and a missing path means `/`.
- `https://` returns `HTTP_ERR_UNSUPPORTED`. Any other scheme, or a
  malformed URL, returns `HTTP_ERR_ADDR`.
- IPv6 literals use brackets: `http://[::1]:8080/`.

### 6.2 Requests

- One request per connection, with no connection pooling.
- The client always sends `Host`, `User-Agent: chttp` and
  `Connection: close`.
- When there is a body, it also sends `Content-Length`, and
  `Content-Type` if one was given.

### 6.3 Responses

- **Body framing:**
  - With `Content-Length`, the client reads exactly that many bytes.
  - Without `Content-Length`, it reads until the server closes the
    connection.
  - `Transfer-Encoding: chunked` returns `HTTP_ERR_UNSUPPORTED`. Many real
    servers send chunked responses, so supporting it is the first item
    for v2.
- **HEAD and bodiless statuses:** responses to `HEAD`, and 1xx, 204 and
  304 responses, have no body regardless of headers.
- **Errors work like Go's:** a 404 or 500 response is not an error.
  `HTTP_OK` means a complete response was received, and `res->status`
  holds the code. An `HTTP_ERR_*` means there is no response, and `*out`
  is set to `NULL`.
- **Limits:** the response body is capped at `HTTP_MAX_RESPONSE_BODY`.
  Larger bodies return `HTTP_ERR_TOO_LARGE`.
- **Timeouts:** connect, read and write each use a fixed 10 s timeout.
  Expiry returns `HTTP_ERR_IO`.
- **Redirects:** not followed. 3xx responses are returned as-is.
- **Lifetime:** the response owns one buffer, and every slice points into
  it. They stay valid until `http_client_response_free`.

## 7. Implementation plan

Steps 1–4 are an internal refactor that the rest builds on.

### Current layout

| Path | Contents |
|---|---|
| `include/chttp.h` | The public API (section 4). The only header examples can see. |
| `src/http.h`, `src/http_internal.h` | Engine types and internals. `http.h` includes `chttp.h` and completes its opaque types. |
| `src/*.c` | The library, built into `build/libchttp.a`. New API functions are stubs marked `TODO(SPEC ...)`. |
| `examples/` | `server.c` and `client.c` from section 2, built into `build/`. |
| `server.c`, `client.c` | The original programs, kept until steps 5 and 8 replace them. |
| `tests/` | Engine tests. `make test` runs them all. |

`make` builds the library and examples. `make test` builds and runs the tests.

1. **Split the headers.** *Done.* The public `chttp.h` is in `include/`.
   The engine headers moved to `src/`. The engine's request type is
   temporarily named `http_parsed_request` so it doesn't clash with the
   public `http_request`. The fd-based write is now `http_response_send`.
2. **Request.**
   - The parser fills `path` and `query` by splitting `target` at the
     first `?`.
   - `method` becomes a slice. The `http_method` enum stays internal for
     routing.
   - `headers` becomes a pointer to the opaque type.
3. **Response.**
   - *Done:* the fd-based write is now the internal
     `http_response_send(res, fd)`, which frees `http_response_write` for
     Go-style append semantics. Status is now an `int`.
   - Make `set_header` replace existing values, and add `add_header`,
     `printf` and `http_error`.
   - Replace `set_body` with an appending `write`, using geometric buffer
     growth.
   - Extend `http_status_text` to all common codes with a fallback per
     class.
   - Implement header validation (the existing TODO in `set_header`).
4. **Writer.** Move the buffered writer (`writer`, `write_all`, `w_put`,
   `w_flush`) from `response.c` into `src/io.c`, so the server and client
   can share it.
5. **Server library.**
   - Move `main`'s setup and `handle_connection` from `server.c` into
     `src/server.c`, behind `http_listen_and_serve`. The `SIGPIPE`,
     `_exit` and line-buffering fixes go with it.
   - `handle_request` becomes: match a route, call the handler, send the
     response.
   - Add `src/mux.c` for pattern parsing and matching.
6. **Client library.** Add `src/client.c` with:
   - URL parsing
   - connecting via `getaddrinfo`
   - request writing through the shared writer
   - a response read loop modeled on `conn_fill`
7. **Response parser.** Add `http_response_parse`. It parses the status
   line, reuses `http_header_parse`, and supports read-until-close body
   framing.
8. **Examples.** Replace the root `server.c` and `client.c` with the short
   programs from section 2.
9. **Tests.**
   - `test_mux`: exact vs subtree matching, precedence, 404, 405 with
     `Allow`, `HEAD`
   - `test_url`: valid forms, defaults, rejected schemes
   - `test_client_parse`: status line, `Content-Length` vs
     read-until-close, bodiless statuses
   - An end-to-end test that runs the server in a child process and calls
     it with the client
   - Update `test_response` for append semantics and `http_response_send`

## 8. Open questions

Each question has a recommended default that this spec assumes.

1. **Buffered or streaming responses?** Buffering keeps the code simple
   and makes `Content-Length` free. Streaming would require chunked
   encoding. *Default: buffered.*
2. **Fork or threads?** Fork isolates connections. Threads would allow
   Go-like shared state but would require locking in user code. *Default:
   fork, with the limitation documented in 5.6.* The name
   `http_listen_and_serve` leaves room for a threaded variant later.
3. **Slices or C strings in the public API?** Slices avoid copies but are
   awkward to use: `%.*s` everywhere and no `strcmp`. *Default: slices,
   plus `http_slice_eq` and `http_slice_dup` to cover the common cases.*
