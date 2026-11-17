#ifndef TEST_H
#define TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Minimal test harness.
 * Include this in exactly one .c file per test binary.
 *
 * Usage:
 *     static void test_foo_Works(void) { CHECK(1 + 1 == 2); }
 *
 *     int main(void)
 *     {
 *         SECTION("foo");
 *         RUN(test_foo_Works);
 *         return TEST_SUMMARY();
 *     }
 */

static int tests_run;
static int tests_failed;
static int current_failed;

/* Length of a string literal, without the terminating NUL. */
#define LITLEN(s) (sizeof(s) - 1)

/* Report a failure, mark the current test failed, and stop it.
 * Cleanup after a failed check is skipped, which is fine in tests. */
#define FAIL_HERE(...)                                                    \
	do {                                                              \
		printf("    %s:%d: ", __FILE__, __LINE__);                    \
		printf(__VA_ARGS__);                                      \
		printf("\n");                                             \
		current_failed = 1;                                       \
		return;                                                   \
	} while (0)

#define CHECK(cond)                                                       \
	do {                                                              \
		if (!(cond))                                              \
			FAIL_HERE("CHECK(%s) failed", #cond);             \
	} while (0)

#define CHECK_SIZE(actual, expected)                                      \
	do {                                                              \
		unsigned long long a_ = (unsigned long long)(actual);     \
		unsigned long long e_ = (unsigned long long)(expected);   \
		if (a_ != e_)                                             \
			FAIL_HERE("%s: expected %llu, got %llu",          \
				  #actual, e_, a_);                       \
	} while (0)

#define CHECK_INT(actual, expected)                                       \
	do {                                                              \
		long long a_ = (long long)(actual);                       \
		long long e_ = (long long)(expected);                     \
		if (a_ != e_)                                             \
			FAIL_HERE("%s: expected %lld, got %lld",          \
				  #actual, e_, a_);                       \
	} while (0)

#define CHECK_STR(actual, expected)                                       \
	do {                                                              \
		const char *a_ = (const char *)(actual);                  \
		const char *e_ = (const char *)(expected);                \
		if (a_ == NULL)                                           \
			FAIL_HERE("%s: expected \"%s\", got NULL",        \
				  #actual, e_);                           \
		if (strcmp(a_, e_) != 0)                                  \
			FAIL_HERE("%s: expected \"%s\", got \"%s\"",      \
				  #actual, e_, a_);                       \
	} while (0)

	/* Escape len bytes into out so \r, \n and non-printables are visible.
 * Truncates with "..." if out is too small. Returns out. */
static inline const char *test_escape(char *out, size_t cap,
                                    const void *data, size_t len)
{
	const unsigned char *p = data;
	size_t o = 0;

	if (p == NULL && len > 0) {
		snprintf(out, cap, "<NULL>");
		return out;
	}
	for (size_t i = 0; i < len; i++) {
		char tmp[5];
		unsigned char c = p[i];

		switch (c) {
		case '\r': strcpy(tmp, "\\r");  break;
		case '\n': strcpy(tmp, "\\n");  break;
		case '\t': strcpy(tmp, "\\t");  break;
		case '"':  strcpy(tmp, "\\\""); break;
		case '\\': strcpy(tmp, "\\\\"); break;
		default:
			if (c < 0x20 || c >= 0x7f)
				snprintf(tmp, sizeof tmp, "\\x%02x", c);
			else {
				tmp[0] = (char)c;
				tmp[1] = '\0';
			}
		}

		size_t t = strlen(tmp);
		if (o + t + 4 > cap) {          /* room for "..." + NUL */
			strcpy(out + o, "...");
			return out;
		}
		memcpy(out + o, tmp, t);
		o += t;
	}
	out[o] = '\0';
	return out;
}

/* Compare len bytes at a against the C string b, optionally ignoring
* ASCII case. Lengths must match exactly. */
static inline int test_mem_eq_str(const void *a, size_t alen,
                                const char *b, int ci)
{
	const unsigned char *x = a;
	const unsigned char *y = (const unsigned char *)b;

	if (alen != strlen(b))
		return 0;
	if (alen == 0)
		return 1;
	if (x == NULL)
		return 0;
	for (size_t i = 0; i < alen; i++) {
		unsigned char cx = x[i], cy = y[i];
		if (ci) {
			if (cx >= 'A' && cx <= 'Z') cx += 'a' - 'A';
			if (cy >= 'A' && cy <= 'Z') cy += 'a' - 'A';
		}
		if (cx != cy)
			return 0;
	}
	return 1;
}

/* Works with any struct that has .p and .len fields (e.g. http_slice).
* Note: `actual` is evaluated twice, so pass a variable or field,
* not a call with side effects. */
#define CHECK_SLICE_IMPL_(actual, expected, ci, what)                     \
	do {                                                              \
		const void *ap_ = (const void *)(actual).p;               \
		size_t      al_ = (size_t)(actual).len;                   \
		const char *e_  = (expected);                             \
		if (!test_mem_eq_str(ap_, al_, e_, (ci))) {               \
			char ab_[256], eb_[256];                          \
			FAIL_HERE("%s: expected%s \"%s\" (len %zu), "     \
				  "got \"%s\" (len %zu)",                 \
				  #actual, (what),                        \
				  test_escape(eb_, sizeof eb_, e_,        \
					      strlen(e_)),                \
				  strlen(e_),                             \
				  test_escape(ab_, sizeof ab_, ap_, al_), \
				  al_);                                   \
		}                                                         \
	} while (0)

#define CHECK_SLICE(actual, expected) \
	CHECK_SLICE_IMPL_(actual, expected, 0, "")

#define CHECK_SLICE_CI(actual, expected) \
	CHECK_SLICE_IMPL_(actual, expected, 1, " (case-insensitive)")

/* Compare n bytes; works for binary data that may contain '\0'. */
#define CHECK_MEM(actual, expected, n)                                    \
	do {                                                              \
		const void *a_ = (const void *)(actual);                  \
		if (a_ == NULL)                                           \
			FAIL_HERE("%s: expected %zu bytes, got NULL",     \
				  #actual, (size_t)(n));                  \
		if (memcmp(a_, (expected), (n)) != 0)                     \
			FAIL_HERE("%s: first %zu bytes differ",           \
				  #actual, (size_t)(n));                  \
	} while (0)

#define CHECK_NULL(ptr)                                                   \
	do {                                                              \
		if ((ptr) != NULL)                                        \
			FAIL_HERE("%s: expected NULL", #ptr);             \
	} while (0)

#define CHECK_NOT_NULL(ptr)                                               \
	do {                                                              \
		if ((ptr) == NULL)                                        \
			FAIL_HERE("%s: unexpected NULL", #ptr);           \
	} while (0)

#define RUN(test)                                                         \
	do {                                                              \
		current_failed = 0;                                       \
		test();                                                   \
		tests_run++;                                              \
		if (current_failed)                                       \
			tests_failed++;                                   \
		printf("  %s  %s\n", current_failed ? "FAIL" : "ok  ",    \
		       #test);                                            \
	} while (0)

#define SECTION(name) printf("\n%s\n", (name))

/* Print the totals; evaluates to the process exit status. */
#define TEST_SUMMARY()                                                    \
	(printf("\n%d/%d passed\n", tests_run - tests_failed, tests_run), \
	 tests_failed ? EXIT_FAILURE : EXIT_SUCCESS)

#endif /* TEST_H */
