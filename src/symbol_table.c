// Hash table for our symbols

typedef struct Symbol_Data
{
	int       variable_slot; // For local variables, keep track of which slot it maps to
	Type      type;          // kept for backward compat
	Full_Type full_type;
	Source_Loc loc;          // Where the symbol was declared
} Symbol_Data;

typedef struct Symbol
{
	String       name;  // Key we look up the entry by
	Symbol_Data  data;
	struct Symbol *next; // For external chaining
} Symbol;

typedef struct Symbol_Table
{
	Symbol **symbols;      // Array of bucket head pointers
	long     number_of_slots;
	long     entry_count;
} Symbol_Table;

// djb2 hash
static unsigned long symbol_hash(String name)
{
	unsigned long h = 5381;
	for (long i = 0; i < name.count; i++)
		h = h * 33 + (unsigned char)name.data[i];
	return h;
}

static bool string_eq(String a, String b)
{
	return a.count == b.count && memcmp(a.data, b.data, a.count) == 0;
}

Symbol_Table make_symbol_table(long number_of_slots)
{
	Symbol_Table result = {
		.symbols        = calloc(number_of_slots, sizeof(Symbol *)),
		.number_of_slots = number_of_slots,
		.entry_count    = 0,
	};
	return result;
}

// Returns true on success, false if the name already exists.
bool insert_symbol(Symbol_Table *table, String name, Symbol_Data data)
{
	unsigned long slot = symbol_hash(name) % (unsigned long)table->number_of_slots;

	// Check for duplicate
	for (Symbol *s = table->symbols[slot]; s; s = s->next)
	{
		if (string_eq(s->name, name))
			return false; // already declared
	}

	Symbol *entry   = calloc(1, sizeof(Symbol));
	entry->name     = name;
	entry->data     = data;
	entry->next     = table->symbols[slot];
	table->symbols[slot] = entry;
	table->entry_count++;
	return true;
}

// Returns pointer to data if found, NULL otherwise.
Symbol_Data *lookup_symbol(Symbol_Table *table, String name)
{
	unsigned long slot = symbol_hash(name) % (unsigned long)table->number_of_slots;
	for (Symbol *s = table->symbols[slot]; s; s = s->next)
	{
		if (string_eq(s->name, name))
			return &s->data;
	}
	return NULL;
}

void grow_table(Symbol_Table *table, long new_number_of_slots)
{
	Symbol **new_symbols = calloc(new_number_of_slots, sizeof(Symbol *));

	for (long i = 0; i < table->number_of_slots; i++)
	{
		Symbol *s = table->symbols[i];
		while (s)
		{
			Symbol *next = s->next;
			unsigned long slot = symbol_hash(s->name) % (unsigned long)new_number_of_slots;
			s->next         = new_symbols[slot];
			new_symbols[slot] = s;
			s = next;
		}
	}

	free(table->symbols);
	table->symbols         = new_symbols;
	table->number_of_slots = new_number_of_slots;
}

// Grow when load factor exceeds 0.75
static void maybe_grow(Symbol_Table *table)
{
	if (table->entry_count * 4 >= table->number_of_slots * 3)
		grow_table(table, table->number_of_slots * 2);
}

// ---------------------------------------------------------------------------
// "Did you mean" suggestions for undeclared names
//
// A hash table answers "is this name here?" and nothing else: a one-character
// typo lands in an unrelated bucket, so the lookup that failed cannot tell the
// user what they probably meant. When a lookup fails we therefore walk every
// bucket and score each declared name against the one the programmer wrote,
// using Levenshtein edit distance — the fewest single-character insertions,
// deletions or substitutions that turn one string into the other.
//
// The walk is O(entries) and happens only on the error path, immediately
// before the compiler gives up, so it costs nothing in a successful build.
// ---------------------------------------------------------------------------

#define SUGGEST_MAX_LEN 64

// Levenshtein distance, two-row dynamic programme.
//
// The full table is (|a|+1) x (|b|+1), but each row depends only on the one
// above it, so two rows suffice: O(min(|a|,|b|)) memory instead of O(|a|*|b|).
//
// Returns -1 for names longer than SUGGEST_MAX_LEN, which the caller treats as
// "no suggestion" — an identifier that long is not a typo of anything, and the
// bound keeps the rows on the stack.
static int edit_distance(String a, String b)
{
	if (a.count > SUGGEST_MAX_LEN || b.count > SUGGEST_MAX_LEN)
		return -1;

	int previous[SUGGEST_MAX_LEN + 1];
	int current[SUGGEST_MAX_LEN + 1];

	// Row 0: turning an empty prefix of a into b[0..j) costs j insertions.
	for (int j = 0; j <= (int)b.count; j++)
		previous[j] = j;

	for (int i = 1; i <= (int)a.count; i++)
	{
		current[0] = i; // b is empty: delete every character of a[0..i)

		for (int j = 1; j <= (int)b.count; j++)
		{
			int substitution = previous[j - 1] + (a.data[i - 1] == b.data[j - 1] ? 0 : 1);
			int deletion     = previous[j] + 1;
			int insertion    = current[j - 1] + 1;

			int best = substitution;
			if (deletion < best)  best = deletion;
			if (insertion < best) best = insertion;
			current[j] = best;
		}

		for (int j = 0; j <= (int)b.count; j++)
			previous[j] = current[j];
	}

	return previous[b.count];
}

// How far from `name` a declared name may be and still be worth suggesting.
//
// A fixed threshold is wrong at both ends: at distance 2, "ab" and "xy" share
// nothing, while "counter" and "cuonter" are obviously the same word. So the
// budget scales with length, and short names get a strict one.
static int suggestion_budget(long length)
{
	if (length <= 2) return 0; // nothing is a convincing typo of a 2-letter name
	if (length <= 4) return 1;
	if (length <= 8) return 2;
	return 3;
}

// Returns the closest declared name to `name`, or a zero-length String if
// nothing is close enough.
//
// Ties go to the first name found, which is arbitrary but stable for a given
// table; suggesting one plausible name beats listing several.
String suggest_similar_symbol(Symbol_Table *table, String name)
{
	String best = {0};
	int best_distance = suggestion_budget(name.count) + 1;

	for (long slot = 0; slot < table->number_of_slots; slot++)
	{
		for (Symbol *s = table->symbols[slot]; s; s = s->next)
		{
			// A name of a very different length cannot be within the budget,
			// and checking first skips the distance computation entirely.
			long length_gap = s->name.count - name.count;
			if (length_gap < 0) length_gap = -length_gap;
			if (length_gap >= best_distance) continue;

			int distance = edit_distance(name, s->name);
			if (distance < 0) continue; // too long to score

			if (distance < best_distance)
			{
				best_distance = distance;
				best = s->name;
			}
		}
	}

	return best;
}

// Prints "ERROR: <message> 'name'" followed by a suggestion when one exists.
static void report_undeclared(Symbol_Table *table, String name, const char *message)
{
	String suggestion = suggest_similar_symbol(table, name);
	if (suggestion.count > 0)
	{
		printf("ERROR: %s '%.*s'. Did you mean '%.*s'?\n",
		       message, PRINT_STRING(name), PRINT_STRING(suggestion));
	}
	else
	{
		printf("ERROR: %s '%.*s'\n", message, PRINT_STRING(name));
	}
}
