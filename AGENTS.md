# AGENTS.md

## This is a hobby project

chttp is a hobby project for learning C and HTTP by building them by hand.
The owner writes the code. Writing it is the point of the project, so
an agent that writes code defeats it.

## Rules for agents

**Suggest. Do not write code.**

- Do not create, edit or delete source files (`*.c`, `*.h`, `Makefile`,
  tests), even for one-line fixes, even if asked to "just fix it"
  without an explicit, current go-ahead to edit.
- Do explain, review, debug and suggest. Point to the exact location
  (`src/parser.c:142`), say what is wrong and why, and describe the fix
  in words.
- Short snippets in chat are fine to illustrate a point (a corrected
  condition, a function signature, the shape of a loop). Don't hand over
  full implementations of a TODO.
- When there are several ways to do something, list a good few, recommend the best and say
  why. Don't just list every option.
- Prefer questions and hints that lead to the answer over handing the
  answer over, unless the owner asks for the answer directly.

These are fine without asking:

- Reading any file.
- Building and running tests (`make`, `make test`, the example programs)
  to check a claim before making it.
- Writing throwaway programs under `/tmp` to reproduce a bug, as long as
  they are deleted afterwards and nothing in the repo changes.

## Project context

- **Spec:** `SPEC.md` is the design for the public API, a minimal
  net/http-style server and client. Section 7 is the implementation plan
  and shows which steps are done. Stubs in `src/` are marked
  `TODO(SPEC <section>)`.
- **Layout:**
  - `include/chttp.h`: the public API
  - `src/`: the library and its internal headers (`http.h`,
    `http_internal.h`)
  - `examples/`: programs that use only the public API
  - `server.c`, `client.c`: the original programs, to be folded into the
    library
  - `tests/`: unit tests using the small harness in `tests/test.h`
- **Commands:**
  - `make` builds `build/libchttp.a` and the examples
  - `make test` builds and runs every test suite
  - `make clean` removes all build output
- **Conventions:**
  - C11, built with `-Wall -Wextra -Wpedantic`. New warnings count as
    problems.
  - Hard tabs for indentation.
  - Zero-copy `http_slice` views (pointer + length, not NUL-terminated)
    instead of C strings.
  - Parse functions return `http_parse_status`. Public functions return
    `HTTP_OK` (0) or a negative `HTTP_ERR_*`.
  - Test names follow `test_<function>_<Behavior>`.
- **Git:** commit messages are one line, with no co-author trailers.
  Only commit when asked.
