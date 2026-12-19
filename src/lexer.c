typedef enum Token_Kind
{
	TOKEN_EOF = 0,
	TOKEN_IDENT,
	TOKEN_INTEGER,
	TOKEN_KEYWORD,
	TOKEN_TYPE,
	TOKEN_ARROW,    // ->
	TOKEN_STRING,   // "hello"

	// Single character tokens — just use their ASCII value
	TOKEN_PLUS     = '+',
	TOKEN_MINUS    = '-',
	TOKEN_STAR     = '*',
	TOKEN_SLASH    = '/',
	TOKEN_PERCENT  = '%',
	TOKEN_LPAREN   = '(',
	TOKEN_RPAREN   = ')',
	TOKEN_LBRACE   = '{',
	TOKEN_RBRACE   = '}',
	TOKEN_COLON    = ':',
	TOKEN_EQUALS   = '=',
	TOKEN_COMMA    = ',',
	TOKEN_LT       = '<',
	TOKEN_GT       = '>',
	TOKEN_LBRACKET = '[',
	TOKEN_RBRACKET = ']',

	// Multi-character tokens (values above 256 to avoid clashing with ASCII)
	TOKEN_EQ_EQ    = 256,  // ==
	TOKEN_NEQ,             // !=
	TOKEN_LTE,             // <=
	TOKEN_GTE,             // >=
	TOKEN_AND,             // &&
	TOKEN_OR,              // ||
} Token_Kind;

typedef enum Keyword
{
	KEYWORD_fn,
	KEYWORD_return,
	KEYWORD_let,
	KEYWORD_set,
	KEYWORD_call,
	KEYWORD_if,
	KEYWORD_while,
	KEYWORD_COUNT,
} Keyword;

String keyword_names[KEYWORD_COUNT] = {
	[KEYWORD_fn]     = str_lit("fn"),
	[KEYWORD_return] = str_lit("return"),
	[KEYWORD_let]    = str_lit("let"),
	[KEYWORD_set]    = str_lit("set"),
	[KEYWORD_call]   = str_lit("call"),
	[KEYWORD_if]     = str_lit("if"),
	[KEYWORD_while]  = str_lit("while"),
};

typedef enum Type
{
	TYPE_NONE,
	TYPE_INT,
	TYPE_STR,
	TYPE_BOOL,
	TYPE_COUNT,
} Type;

String type_names[TYPE_COUNT] = {
	[TYPE_NONE] = str_lit("none"),
	[TYPE_INT]  = str_lit("int"),
	[TYPE_STR]  = str_lit("str"),
	[TYPE_BOOL] = str_lit("bool"),
};

typedef struct Source_Loc
{
	const char *file;
	int line;
	int col;
} Source_Loc;

void print_loc(Source_Loc loc)
{
	printf("%s:%d:%d", loc.file, loc.line, loc.col);
}

typedef struct Token
{
	Token_Kind kind;
	Source_Loc loc;
	union {
		String  ident;
		long    integer;
		Keyword keyword;
		Type    type;
		String  str_val;   // TOKEN_STRING: the string contents (no quotes, escapes resolved)
	};
} Token;

typedef struct Token_Array
{
	Token *items;
	long   count;
	long   capacity;
} Token_Array;

void token_array_push(Token_Array *arr, Token tok)
{
	if (arr->count >= arr->capacity)
	{
		arr->capacity = arr->capacity ? arr->capacity * 2 : 64;
		arr->items = realloc(arr->items, arr->capacity * sizeof(Token));
	}
	arr->items[arr->count++] = tok;
}

void print_token_kind(Token_Kind kind)
{
	switch (kind)
	{
	case TOKEN_EOF:     printf("EOF");     break;
	case TOKEN_IDENT:   printf("IDENT");   break;
	case TOKEN_INTEGER: printf("INTEGER"); break;
	case TOKEN_KEYWORD: printf("KEYWORD"); break;
	case TOKEN_TYPE:    printf("TYPE");    break;
	case TOKEN_ARROW:   printf("->");      break;
	case TOKEN_PLUS:    printf("+");       break;
	case TOKEN_MINUS:   printf("-");       break;
	case TOKEN_STAR:    printf("*");       break;
	case TOKEN_SLASH:   printf("/");       break;
	case TOKEN_PERCENT: printf("%%");      break;
	case TOKEN_LPAREN:  printf("(");       break;
	case TOKEN_RPAREN:  printf(")");       break;
	case TOKEN_LBRACE:  printf("{");       break;
	case TOKEN_RBRACE:  printf("}");       break;
	case TOKEN_COLON:   printf(":");       break;
	case TOKEN_EQUALS:  printf("=");       break;
	case TOKEN_COMMA:   printf(",");       break;
	case TOKEN_LT:      printf("<");       break;
	case TOKEN_GT:      printf(">");       break;
	case TOKEN_LBRACKET:printf("[");       break;
	case TOKEN_RBRACKET:printf("]");       break;
	case TOKEN_EQ_EQ:   printf("==");      break;
	case TOKEN_NEQ:     printf("!=");      break;
	case TOKEN_LTE:     printf("<=");      break;
	case TOKEN_GTE:     printf(">=");      break;
	case TOKEN_AND:     printf("&&");      break;
	case TOKEN_OR:      printf("||");      break;
	default:            printf("UNKNOWN"); break;
	}
}

void print_token(Token *tok)
{
	switch (tok->kind)
	{
	case TOKEN_IDENT:   printf("IDENT(%.*s)", PRINT_STRING(tok->ident));    break;
	case TOKEN_INTEGER: printf("INTEGER(%ld)", tok->integer);               break;
	case TOKEN_STRING:  printf("STRING(\"%.*s\")", PRINT_STRING(tok->str_val)); break;
	case TOKEN_KEYWORD: printf("KEYWORD(%.*s)", PRINT_STRING(keyword_names[tok->keyword])); break;
	case TOKEN_TYPE:    printf("TYPE(%.*s)", PRINT_STRING(type_names[tok->type]));           break;
	default:            print_token_kind(tok->kind); break;
	}
}

void print_token_array(Token_Array arr)
{
	for (long i = 0; i < arr.count; i++)
	{
		print_loc(arr.items[i].loc);
		printf(": ");
		print_token(&arr.items[i]);
		printf("\n");
	}
}

Token_Array lex_file(const char *filename)
{
	Token_Array result = {0};

	FILE *f = fopen(filename, "rb");
	if (!f) {
		printf("ERROR: Could not open file %s\n", filename);
		return result;
	}
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	rewind(f);
	char *src = malloc(size + 1);
	long read_count = (long)fread(src, 1, size, f);
	if (read_count != size)
	{
		printf("ERROR: Short read on %s (%ld of %ld bytes)\n", filename, read_count, size);
		fclose(f);
		free(src);
		return result;
	}
	src[size] = '\0';
	fclose(f);

	int line = 1, col = 1;
	long i = 0;

	while (i < size)
	{
		// Skip whitespace
		if (isspace(src[i])) {
			if (src[i] == '\n') { line++; col = 1; } else { col++; }
			i++;
			continue;
		}

		Source_Loc loc = { filename, line, col };

		// Line comments
		if (src[i] == '/' && i+1 < size && src[i+1] == '/')
		{
			while (i < size && src[i] != '\n') i++;
			continue;
		}

		// Multi-character tokens
		if (src[i] == '=' && i+1 < size && src[i+1] == '=')
		{
			token_array_push(&result, (Token){ .kind = TOKEN_EQ_EQ, .loc = loc });
			i += 2; col += 2; continue;
		}
		if (src[i] == '!' && i+1 < size && src[i+1] == '=')
		{
			token_array_push(&result, (Token){ .kind = TOKEN_NEQ, .loc = loc });
			i += 2; col += 2; continue;
		}
		if (src[i] == '<' && i+1 < size && src[i+1] == '=')
		{
			token_array_push(&result, (Token){ .kind = TOKEN_LTE, .loc = loc });
			i += 2; col += 2; continue;
		}
		if (src[i] == '>' && i+1 < size && src[i+1] == '=')
		{
			token_array_push(&result, (Token){ .kind = TOKEN_GTE, .loc = loc });
			i += 2; col += 2; continue;
		}
		if (src[i] == '&' && i+1 < size && src[i+1] == '&')
		{
			token_array_push(&result, (Token){ .kind = TOKEN_AND, .loc = loc });
			i += 2; col += 2; continue;
		}
		if (src[i] == '|' && i+1 < size && src[i+1] == '|')
		{
			token_array_push(&result, (Token){ .kind = TOKEN_OR, .loc = loc });
			i += 2; col += 2; continue;
		}

		// Arrow ->
		if (src[i] == '-' && i+1 < size && src[i+1] == '>')
		{
			token_array_push(&result, (Token){ .kind = TOKEN_ARROW, .loc = loc });
			i += 2; col += 2;
			continue;
		}

		// Single-char tokens
		if (src[i] == '+' || src[i] == '-' || src[i] == '*' ||
		    src[i] == '/' || src[i] == '%' || src[i] == '(' ||
		    src[i] == ')' || src[i] == '{' || src[i] == '}' ||
		    src[i] == ':' || src[i] == '=' || src[i] == ',' ||
		    src[i] == '<' || src[i] == '>' ||
		    src[i] == '[' || src[i] == ']')
		{
			token_array_push(&result, (Token){ .kind = (Token_Kind)src[i], .loc = loc });
			i++; col++;
			continue;
		}

		// String literal
		if (src[i] == '"')
		{
			i++; col++; // skip opening quote
			long start = i;
			// First pass: measure length with escape processing
			long len = 0;
			long j = i;
			while (j < size && src[j] != '"') {
				if (src[j] == '\\' && j+1 < size) j++;
				j++; len++;
			}
			char *buf = malloc(len + 1);
			long k = 0;
			while (i < size && src[i] != '"') {
				if (src[i] == '\\' && i+1 < size) {
					i++;
					switch (src[i]) {
					case 'n':  buf[k++] = '\n'; break;
					case 't':  buf[k++] = '\t'; break;
					case '\\': buf[k++] = '\\'; break;
					case '"':  buf[k++] = '"';  break;
					default:   buf[k++] = src[i]; break;
					}
				} else {
					buf[k++] = src[i];
				}
				i++; col++;
			}
			buf[k] = '\0';
			if (i < size) { i++; col++; } // skip closing quote
			String sv = { buf, k };
			token_array_push(&result, (Token){ .kind = TOKEN_STRING, .loc = loc, .str_val = sv });
			(void)start;
			continue;
		}

		// Integer literal
		if (isdigit(src[i]))
		{
			long val = 0;
			// (column of the first digit, kept for future diagnostics)
			while (i < size && isdigit(src[i])) {
				val = val * 10 + (src[i] - '0');
				i++; col++;
			}
			token_array_push(&result, (Token){ .kind = TOKEN_INTEGER, .loc = loc, .integer = val });
			continue;
		}

		// Identifier or keyword or type
		if (isalpha(src[i]) || src[i] == '_')
		{
			long start = i;
			while (i < size && (isalnum(src[i]) || src[i] == '_')) { i++; col++; }
			String word = { src + start, i - start };

			// Check keywords
			bool matched = false;
			for (int k = 0; k < KEYWORD_COUNT; k++) {
				if (word.count == keyword_names[k].count &&
				    memcmp(word.data, keyword_names[k].data, word.count) == 0)
				{
					token_array_push(&result, (Token){ .kind = TOKEN_KEYWORD, .loc = loc, .keyword = (Keyword)k });
					matched = true;
					break;
				}
			}
			if (matched) continue;

			// Check types
			for (int t = 1; t < TYPE_COUNT; t++) {
				if (word.count == type_names[t].count &&
				    memcmp(word.data, type_names[t].data, word.count) == 0)
				{
					token_array_push(&result, (Token){ .kind = TOKEN_TYPE, .loc = loc, .type = (Type)t });
					matched = true;
					break;
				}
			}
			if (matched) continue;

			token_array_push(&result, (Token){ .kind = TOKEN_IDENT, .loc = loc, .ident = word });
			continue;
		}

		printf("%s:%d:%d: ERROR: Unexpected character '%c'\n", filename, line, col, src[i]);
		i++; col++;
	}

	// EOF token
	token_array_push(&result, (Token){ .kind = TOKEN_EOF, .loc = { filename, line, col } });
	return result;
}