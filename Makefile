CC := cc
CFLAGS := -O2 -g -Wall -Wextra -Wpedantic -std=c11

# Library code and tests see the internal headers in src/.
# Examples only see the public header (include/chttp.h).
CPPFLAGS := -Iinclude -Isrc
EXAMPLE_CPPFLAGS := -Iinclude

SRC := $(wildcard src/*.c)
HDRS := $(wildcard include/*.h src/*.h)

BUILD := build
OBJ := $(SRC:src/%.c=$(BUILD)/obj/%.o)
LIB := $(BUILD)/libchttp.a

TESTS := test_http test_parser test_slice test_headers test_request test_response test_mux

.PHONY: all lib examples test clean

all: lib examples

# ---- Library ----------------------------------------------------------------

lib: $(LIB)

$(LIB): $(OBJ)
	ar rcs $@ $^

$(BUILD)/obj/%.o: src/%.c $(HDRS) | $(BUILD)/obj
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD)/obj:
	mkdir -p $@

# ---- Examples (programs using the public API) --------------------------------

examples: $(BUILD)/example_server $(BUILD)/example_client

$(BUILD)/example_%: examples/%.c include/chttp.h $(LIB)
	$(CC) $(EXAMPLE_CPPFLAGS) $(CFLAGS) -o $@ $< $(LIB)

# ---- Legacy programs (to be folded into the library, SPEC.md 7 step 5/8) -----

client: client.c $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) client.c

server: server.c $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) server.c

# ---- Tests -------------------------------------------------------------------

# Run every suite; print each summary, plus failure details. Fails if any fail.
test: $(TESTS)
	@fail=0; for t in $(TESTS); do \
	  out=$$(./$$t) || { fail=1; echo "$$out" | grep -E 'FAIL|:[0-9]+:'; }; \
	  printf "%-14s %s\n" $$t "$$(echo "$$out" | tail -1)"; \
	done; exit $$fail

test_http: tests/test_http.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_http.c

test_parser: tests/test_parser.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_parser.c

test_slice: tests/test_slice.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_slice.c

test_headers: tests/test_headers.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_headers.c

test_request: tests/test_request.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_request.c

test_response: tests/test_response.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_response.c

test_mux: tests/test_mux.c tests/test.h $(SRC) $(HDRS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC) tests/test_mux.c

clean:
	rm -rf $(BUILD) server client test_* *.dSYM
