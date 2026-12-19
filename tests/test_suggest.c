// Unit tests for the "did you mean" machinery in src/symbol_table.c.
//
//   cc -Wall -Wextra -std=c11 tests/test_suggest.c -o build/test_suggest && ./build/test_suggest
//
// The end-to-end tests only see the suggestion through a compiler error
// message, which cannot show that the distance function is right in the cases
// that never come up in the examples. These do.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>

#include "../src/string.c"
#include "../src/lexer.c"
#include "../src/symbol_table.c"

static int failures = 0;

#define CHECK(cond, ...)                                        \
	do {                                                        \
		if (!(cond)) {                                          \
			failures++;                                         \
			printf("  FAIL %s:%d: ", __FILE__, __LINE__);       \
			printf(__VA_ARGS__);                                \
			printf("\n");                                       \
		}                                                       \
	} while (0)

static String S(const char *s) { return str_from_cstr(s); }

static void test_distance_basics(void)
{
	CHECK(edit_distance(S(""), S("")) == 0, "empty vs empty");
	CHECK(edit_distance(S("abc"), S("abc")) == 0, "identical strings");
	CHECK(edit_distance(S(""), S("abc")) == 3, "empty vs 3 chars");
	CHECK(edit_distance(S("abc"), S("")) == 3, "3 chars vs empty");
}

static void test_distance_single_edits(void)
{
	CHECK(edit_distance(S("counter"), S("couner")) == 1, "one deletion");
	CHECK(edit_distance(S("counter"), S("countter")) == 1, "one insertion");
	CHECK(edit_distance(S("counter"), S("counler")) == 1, "one substitution");
	// A transposition is two edits under plain Levenshtein, not one.
	CHECK(edit_distance(S("result"), S("resutl")) == 2, "transposition costs 2");
}

static void test_distance_is_symmetric(void)
{
	const char *pairs[][2] = {
		{"kitten", "sitting"}, {"flaw", "lawn"}, {"a", "abcdef"}, {"total", "sum"},
	};
	for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
	{
		int forward = edit_distance(S(pairs[i][0]), S(pairs[i][1]));
		int reverse = edit_distance(S(pairs[i][1]), S(pairs[i][0]));
		CHECK(forward == reverse, "%s/%s: %d vs %d", pairs[i][0], pairs[i][1], forward, reverse);
	}
	// The textbook value, as a check that the recurrence itself is right.
	CHECK(edit_distance(S("kitten"), S("sitting")) == 3, "kitten/sitting should be 3");
}

static void test_long_names_are_skipped(void)
{
	char buf[SUGGEST_MAX_LEN + 10];
	memset(buf, 'a', sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = '\0';
	CHECK(edit_distance(S(buf), S("x")) == -1, "over-long name should score -1");
}

static Symbol_Table table_with(const char **names, int count)
{
	Symbol_Table t = make_symbol_table(16);
	for (int i = 0; i < count; i++)
		insert_symbol(&t, S(names[i]), (Symbol_Data){ .variable_slot = i });
	return t;
}

static void test_suggests_the_closest_name(void)
{
	const char *names[] = { "counter", "total", "index" };
	Symbol_Table t = table_with(names, 3);

	String got = suggest_similar_symbol(&t, S("couner"));
	CHECK(got.count > 0 && strncmp(got.data, "counter", got.count) == 0,
	      "want 'counter', got '%.*s'", PRINT_STRING(got));

	got = suggest_similar_symbol(&t, S("totl"));
	CHECK(got.count > 0 && strncmp(got.data, "total", got.count) == 0,
	      "want 'total', got '%.*s'", PRINT_STRING(got));
}

static void test_no_suggestion_when_nothing_is_close(void)
{
	const char *names[] = { "counter", "total" };
	Symbol_Table t = table_with(names, 2);

	String got = suggest_similar_symbol(&t, S("zzz"));
	CHECK(got.count == 0, "unrelated name should get no suggestion, got '%.*s'", PRINT_STRING(got));
}

static void test_short_names_get_no_suggestion(void)
{
	// With a 2-character name every other short name is one or two edits away,
	// so suggesting anything would be noise rather than help.
	const char *names[] = { "ab", "xy" };
	Symbol_Table t = table_with(names, 2);

	String got = suggest_similar_symbol(&t, S("ac"));
	CHECK(got.count == 0, "2-char name should get no suggestion, got '%.*s'", PRINT_STRING(got));
}

static void test_empty_table(void)
{
	Symbol_Table t = make_symbol_table(16);
	String got = suggest_similar_symbol(&t, S("anything"));
	CHECK(got.count == 0, "empty table should yield no suggestion");
}

static void test_exact_match_is_returned(void)
{
	// Not how the compiler calls it, but a distance of 0 must still win.
	const char *names[] = { "counter" };
	Symbol_Table t = table_with(names, 1);
	String got = suggest_similar_symbol(&t, S("counter"));
	CHECK(got.count == 7, "exact match should score 0 and be returned");
}

int main(void)
{
	printf("suggestion tests:\n");
	test_distance_basics();
	test_distance_single_edits();
	test_distance_is_symmetric();
	test_long_names_are_skipped();
	test_suggests_the_closest_name();
	test_no_suggestion_when_nothing_is_close();
	test_short_names_get_no_suggestion();
	test_empty_table();
	test_exact_match_is_returned();

	if (failures)
	{
		printf("  %d check(s) failed\n", failures);
		return 1;
	}
	printf("  all checks passed\n");
	return 0;
}
