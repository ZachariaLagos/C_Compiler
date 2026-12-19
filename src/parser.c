typedef enum AST_Kind
{
	AST_NONE,
	AST_PROGRAM,
	AST_FN,
	AST_TYPE,
	AST_RETURN,
	AST_INTEGER,
	AST_STRING,  // string literal
	AST_BINOP,
	AST_IDENT,   // variable reference in an expression
	AST_INDEX,   // array indexing: expr[expr]
	AST_LET,     // let identifier: type [= expr]
	AST_SET,     // set identifier = expr  OR  set identifier[expr] = expr
	AST_CALL,    // function call (expression or statement)
	AST_IF,      // if condition body
	AST_WHILE,   // while condition body
} AST_Kind;

const char *ast_kind_as_cstr(AST_Kind kind)
{
	switch (kind)
	{
	case AST_NONE:    return "NONE (ERROR!)";
	case AST_PROGRAM: return "PROGRAM";
	case AST_FN:      return "FN";
	case AST_TYPE:    return "TYPE";
	case AST_RETURN:  return "RETURN";
	case AST_INTEGER: return "INTEGER";
	case AST_STRING:  return "STRING";
	case AST_BINOP:   return "BINOP";
	case AST_IDENT:   return "IDENT";
	case AST_INDEX:   return "INDEX";
	case AST_LET:     return "LET";
	case AST_SET:     return "SET";
	case AST_CALL:    return "CALL";
	case AST_IF:      return "IF";
	case AST_WHILE:   return "WHILE";
	default:          return "UNKNOWN (ERROR!)";
	}
}

typedef struct AST_Node AST_Node;

typedef struct AST_List
{
	long count;
	AST_Node *first;
	AST_Node *last;
} AST_List;

typedef struct AST_Fn_Data
{
	String    name;
	AST_List  parameters;
	Type      return_type;
	AST_List  body;
} AST_Fn_Data;

typedef struct AST_Binop_Data
{
	Token_Kind op;
	AST_Node  *left;
	AST_Node  *right;
} AST_Binop_Data;

typedef struct AST_Let_Data
{
	String    name;
	Type      type;          // kept for compat
	Full_Type full_type;     // full type including indirection
	AST_Node *init_expr; // NULL if no initializer
} AST_Let_Data;

typedef struct AST_Set_Data
{
	String    name;
	AST_Node *index_expr; // NULL for plain set, non-NULL for set arr[i] = ...
	AST_Node *expr;
} AST_Set_Data;

typedef struct AST_Index_Data
{
	AST_Node *array_expr;
	AST_Node *index_expr;
} AST_Index_Data;

typedef struct AST_Call_Data
{
	String   fn_name;
	AST_List args;    // list of expression nodes
} AST_Call_Data;

typedef struct AST_If_Data
{
	AST_Node *condition;
	AST_List  body;       // statements (may be single statement without braces)
} AST_If_Data;

typedef struct AST_While_Data
{
	AST_Node *condition;
	AST_List  body;
} AST_While_Data;

struct AST_Node
{
	AST_Kind  kind;
	AST_Node *prev;
	AST_Node *next;

	union
	{
		AST_List        program;
		AST_Fn_Data     fn;
		Type            type;
		AST_Node       *ret_expr;
		long            int_value;
		String          str_value;   // AST_STRING
		AST_Binop_Data  binop;
		String          ident_name;  // AST_IDENT
		AST_Index_Data  index;       // AST_INDEX
		AST_Let_Data    let;         // AST_LET
		AST_Set_Data    set;         // AST_SET
		AST_Call_Data   call;        // AST_CALL
		AST_If_Data     if_;         // AST_IF
		AST_While_Data  while_;      // AST_WHILE
	};
};

typedef struct Parser
{
	Token_Array tokens;
	long        tok_index;
	bool        has_error;
} Parser;

AST_Node *make_ast_node(AST_Kind kind)
{
	AST_Node *n = calloc(1, sizeof(AST_Node));
	n->kind = kind;
	return n;
}

void report_error(Parser *p, Token *tok, const char *msg)
{
	print_loc(tok->loc);
	printf(": %s", msg);
	p->has_error = true;
}

Token *peek_token(Parser *p, int offset)
{
	long idx = p->tok_index + offset;
	if (idx >= p->tokens.count)
		return &p->tokens.items[p->tokens.count - 1]; // EOF
	return &p->tokens.items[idx];
}

Token *expect_token(Parser *p, Token_Kind expected)
{
	Token *tok = peek_token(p, 0);
	if (tok->kind != expected)
	{
		report_error(p, tok, "ERROR: Unexpected token\n");
		printf("  Expected ");
		print_token_kind(expected);
		printf(", got ");
		print_token(tok);
		printf("\n");
		return tok;
	}
	p->tok_index++;
	return tok;
}

Token *expect_keyword(Parser *p, Keyword kw)
{
	Token *tok = expect_token(p, TOKEN_KEYWORD);
	if (p->has_error) return tok;
	if (tok->keyword != kw)
	{
		report_error(p, tok, "ERROR: Unexpected keyword\n");
		printf("  Expected %.*s\n", PRINT_STRING(keyword_names[kw]));
	}
	return tok;
}

// Parse a type annotation: optional leading '[' brackets, then base TYPE token, then matching ']'s.
// E.g.  int   -> {TYPE_INT, 0}
//       [int] -> {TYPE_INT, 1}
//       [[str]] -> {TYPE_STR, 2}
static Full_Type parse_full_type(Parser *p)
{
	Full_Type ft = {0};
	int depth = 0;
	while (peek_token(p, 0)->kind == TOKEN_LBRACKET) {
		p->tok_index++;
		depth++;
	}
	Token *t = expect_token(p, TOKEN_TYPE);
	if (!p->has_error) ft.base = (int)t->type;
	for (int d = 0; d < depth; d++) {
		expect_token(p, TOKEN_RBRACKET);
		if (p->has_error) break;
	}
	ft.indirection = depth;
	return ft;
}

void ast_list_append(AST_List *list, AST_Node *node)
{
	node->prev = list->last;
	node->next = NULL;
	if (list->last) list->last->next = node;
	else            list->first      = node;
	list->last = node;
	list->count++;
}

// Forward declarations for recursive expression parsing
AST_Node *parse_expr(Parser *p);
AST_Node *parse_expr_or(Parser *p);      // ||   (lowest)
AST_Node *parse_expr_and(Parser *p);     // &&
AST_Node *parse_expr_cmp(Parser *p);     // == != < <= > >=
AST_Node *parse_expr_low(Parser *p);     // + -
AST_Node *parse_expr_high(Parser *p);    // * / %
AST_Node *parse_expr_primary(Parser *p); // literals, idents, calls, (expr)

// Parse (expr, expr, ...) argument list into an AST_CALL node
static AST_Node *parse_call(Parser *p, String fn_name)
{
	expect_token(p, TOKEN_LPAREN);
	if (p->has_error) return make_ast_node(AST_NONE);

	AST_Node *call = make_ast_node(AST_CALL);
	call->call.fn_name = fn_name;

	// Parse comma-separated argument expressions
	if (peek_token(p, 0)->kind != TOKEN_RPAREN)
	{
		for (;;)
		{
			AST_Node *arg = parse_expr(p);
			if (p->has_error) return call;
			ast_list_append(&call->call.args, arg);

			Token *sep = peek_token(p, 0);
			if (sep->kind == TOKEN_COMMA)
				p->tok_index++;
			else
				break;
		}
	}

	expect_token(p, TOKEN_RPAREN);
	return call;
}

// Primary: integer literal or parenthesised expression
AST_Node *parse_expr_primary(Parser *p)
{
	Token *tok = peek_token(p, 0);

	if (tok->kind == TOKEN_INTEGER)
	{
		p->tok_index++;
		AST_Node *n = make_ast_node(AST_INTEGER);
		n->int_value = tok->integer;
		return n;
	}

	if (tok->kind == TOKEN_STRING)
	{
		p->tok_index++;
		AST_Node *n = make_ast_node(AST_STRING);
		n->str_value = tok->str_val;
		return n;
	}

	if (tok->kind == TOKEN_IDENT)
	{
		p->tok_index++;
		AST_Node *base;
		// If followed by '(' it's a function call expression
		if (peek_token(p, 0)->kind == TOKEN_LPAREN)
			base = parse_call(p, tok->ident);
		else {
			base = make_ast_node(AST_IDENT);
			base->ident_name = tok->ident;
		}
		if (p->has_error) return base;
		// Postfix indexing: base[expr][expr]...
		while (peek_token(p, 0)->kind == TOKEN_LBRACKET) {
			p->tok_index++; // consume '['
			AST_Node *idx = parse_expr(p);
			if (p->has_error) return base;
			expect_token(p, TOKEN_RBRACKET);
			if (p->has_error) return base;
			AST_Node *n = make_ast_node(AST_INDEX);
			n->index.array_expr = base;
			n->index.index_expr = idx;
			base = n;
		}
		return base;
	}

	if (tok->kind == TOKEN_LPAREN)
	{
		p->tok_index++; // consume '('
		AST_Node *inner = parse_expr_low(p);
		if (p->has_error) return inner;
		expect_token(p, TOKEN_RPAREN);
		return inner;
	}

	// Anything else is an error
	report_error(p, tok, "ERROR: Expected an expression (integer or '(')\n");
	printf("  Got ");
	print_token(tok);
	printf("\n");
	// Return a dummy node so the caller doesn't crash on NULL
	return make_ast_node(AST_NONE);
}

// High-precedence: * / %  (left-associative)
AST_Node *parse_expr_high(Parser *p)
{
	AST_Node *left = parse_expr_primary(p);
	if (p->has_error) return left;

	for (;;)
	{
		Token *tok = peek_token(p, 0);
		if (tok->kind != TOKEN_STAR &&
		    tok->kind != TOKEN_SLASH &&
		    tok->kind != TOKEN_PERCENT)
			break;

		p->tok_index++; // consume operator
		Token_Kind op = tok->kind;

		AST_Node *right = parse_expr_primary(p);
		if (p->has_error) return left;

		AST_Node *binop = make_ast_node(AST_BINOP);
		binop->binop.op    = op;
		binop->binop.left  = left;
		binop->binop.right = right;
		left = binop;
	}
	return left;
}

// Low-precedence: + -  (left-associative)
AST_Node *parse_expr_low(Parser *p)
{
	AST_Node *left = parse_expr_high(p);
	if (p->has_error) return left;

	for (;;)
	{
		Token *tok = peek_token(p, 0);
		if (tok->kind != TOKEN_PLUS && tok->kind != TOKEN_MINUS)
			break;

		p->tok_index++;
		Token_Kind op = tok->kind;

		AST_Node *right = parse_expr_high(p);
		if (p->has_error) return left;

		AST_Node *binop = make_ast_node(AST_BINOP);
		binop->binop.op    = op;
		binop->binop.left  = left;
		binop->binop.right = right;
		left = binop;
	}
	return left;
}

AST_Node *parse_expr(Parser *p) { return parse_expr_or(p); }

// Lowest precedence: ||
AST_Node *parse_expr_or(Parser *p)
{
	AST_Node *left = parse_expr_and(p);
	if (p->has_error) return left;
	for (;;)
	{
		Token *tok = peek_token(p, 0);
		if (tok->kind != TOKEN_OR) break;
		p->tok_index++;
		AST_Node *right = parse_expr_and(p);
		if (p->has_error) return left;
		AST_Node *binop = make_ast_node(AST_BINOP);
		binop->binop.op    = TOKEN_OR;
		binop->binop.left  = left;
		binop->binop.right = right;
		left = binop;
	}
	return left;
}

// &&
AST_Node *parse_expr_and(Parser *p)
{
	AST_Node *left = parse_expr_cmp(p);
	if (p->has_error) return left;
	for (;;)
	{
		Token *tok = peek_token(p, 0);
		if (tok->kind != TOKEN_AND) break;
		p->tok_index++;
		AST_Node *right = parse_expr_cmp(p);
		if (p->has_error) return left;
		AST_Node *binop = make_ast_node(AST_BINOP);
		binop->binop.op    = TOKEN_AND;
		binop->binop.left  = left;
		binop->binop.right = right;
		left = binop;
	}
	return left;
}

// Comparisons: == != < <= > >=  (non-associative — one level)
AST_Node *parse_expr_cmp(Parser *p)
{
	AST_Node *left = parse_expr_low(p);
	if (p->has_error) return left;
	Token *tok = peek_token(p, 0);
	if (tok->kind == TOKEN_EQ_EQ || tok->kind == TOKEN_NEQ  ||
	    tok->kind == TOKEN_LT    || tok->kind == TOKEN_LTE  ||
	    tok->kind == TOKEN_GT    || tok->kind == TOKEN_GTE)
	{
		p->tok_index++;
		Token_Kind op = tok->kind;
		AST_Node *right = parse_expr_low(p);
		if (p->has_error) return left;
		AST_Node *binop = make_ast_node(AST_BINOP);
		binop->binop.op    = op;
		binop->binop.left  = left;
		binop->binop.right = right;
		return binop;
	}
	return left;
}

static bool expr_follower_ok(Token_Kind k)
{
	return k == TOKEN_RBRACE  ||
	       k == TOKEN_EOF     ||
	       k == TOKEN_KEYWORD;
}

AST_List parse_block(Parser *p)
{
	AST_List result = {0};

	expect_token(p, TOKEN_LBRACE);
	if (p->has_error) return result;

	Token *tok = peek_token(p, 0);
	while (tok->kind != TOKEN_RBRACE && tok->kind != TOKEN_EOF)
	{
		if (tok->kind == TOKEN_KEYWORD && tok->keyword == KEYWORD_return)
		{
			p->tok_index++; // consume 'return'

			AST_Node *ret = make_ast_node(AST_RETURN);

			// If next token could start an expression, parse it
			Token *next = peek_token(p, 0);
			if (next->kind != TOKEN_RBRACE && next->kind != TOKEN_EOF)
			{
				ret->ret_expr = parse_expr(p);
				if (p->has_error) return result;

				// Make sure nothing unexpected trails the expression
				Token *after = peek_token(p, 0);
				if (!expr_follower_ok(after->kind))
				{
					report_error(p, after, "ERROR: Unexpected token after expression\n");
					printf("  Got ");
					print_token(after);
					printf("\n");
					return result;
				}
			}

			ast_list_append(&result, ret);
		}
		else if (tok->kind == TOKEN_KEYWORD && tok->keyword == KEYWORD_let)
		{
			p->tok_index++; // consume 'let'

			Token *name_tok = expect_token(p, TOKEN_IDENT);
			if (p->has_error) return result;

			expect_token(p, TOKEN_COLON);
			if (p->has_error) return result;

			Full_Type ft = parse_full_type(p);
			if (p->has_error) return result;

			AST_Node *let = make_ast_node(AST_LET);
			let->let.name      = name_tok->ident;
			let->let.type      = ft.base;
			let->let.full_type = ft;
			let->let.init_expr = NULL;

			// Optional initializer: = expression
			Token *maybe_eq = peek_token(p, 0);
			if (maybe_eq->kind == TOKEN_EQUALS)
			{
				p->tok_index++; // consume '='
				let->let.init_expr = parse_expr(p);
				if (p->has_error) return result;

				Token *after = peek_token(p, 0);
				if (!expr_follower_ok(after->kind))
				{
					report_error(p, after, "ERROR: Unexpected token after let initializer\n");
					printf("  Got "); print_token(after); printf("\n");
					return result;
				}
			}

			ast_list_append(&result, let);
		}
		else if (tok->kind == TOKEN_KEYWORD && tok->keyword == KEYWORD_set)
		{
			p->tok_index++; // consume 'set'

			Token *name_tok = expect_token(p, TOKEN_IDENT);
			if (p->has_error) return result;

			// Parse zero or more index levels: set arr[i][j][k] = expr
			// We build a chain: first index goes in set.index_expr,
			// additional ones wrap the base into AST_INDEX nodes so that
			// the assignment target is the innermost element.
			// We represent multi-level by building an AST_INDEX tree for all
			// but the last level, storing the last index in set.index_expr.
			// Strategy: collect all indices, build lvalue.
			// For n indices [i0][i1]...[in-1]:
			//   base = ident
			//   for k in 0..n-2: base = INDEX(base, i_k)
			//   set.expr_base = base (an AST_IDENT or AST_INDEX)
			//   set.index_expr = i_{n-1}
			// We reuse set.name for the root variable name and build the
			// intermediate index nodes into set.index_expr using a linked
			// representation stored as an AST_INDEX chain in a helper field.
			// Simpler: store the whole lvalue as an AST_INDEX node chain
			// and handle it in codegen.

			// Collect index expressions
			AST_Node *indices[32];
			int idx_count = 0;
			while (peek_token(p, 0)->kind == TOKEN_LBRACKET && idx_count < 32)
			{
				p->tok_index++; // consume '['
				indices[idx_count++] = parse_expr(p);
				if (p->has_error) return result;
				expect_token(p, TOKEN_RBRACKET);
				if (p->has_error) return result;
			}

			expect_token(p, TOKEN_EQUALS);
			if (p->has_error) return result;

			AST_Node *expr = parse_expr(p);
			if (p->has_error) return result;

			Token *after = peek_token(p, 0);
			if (!expr_follower_ok(after->kind))
			{
				report_error(p, after, "ERROR: Unexpected token after set expression\n");
				printf("  Got "); print_token(after); printf("\n");
				return result;
			}

			AST_Node *set = make_ast_node(AST_SET);
			set->set.name       = name_tok->ident;
			set->set.expr       = expr;
			if (idx_count == 0)
			{
				set->set.index_expr = NULL;
			}
			else if (idx_count == 1)
			{
				set->set.index_expr = indices[0];
			}
			else
			{
				// Build an INDEX chain for the intermediate levels.
				// We store extra indices by chaining through the index_expr
				// field using a left-leaning AST_INDEX tree, then the last
				// index is the outermost.  We actually store the whole
				// multi-index lvalue as index_expr being the full chain
				// MINUS the last level.  codegen reconstructs it.
				// Actually, let's just build a full AST_INDEX tree and
				// store it as a special sentinel.
				// Easiest: build the chain into set->set.index_expr as a
				// linked list using AST_INDEX nodes with index_expr->next.
				// Even simpler: just build an AST_INDEX tree where
				// the leaf is the ident.  We store the root-minus-last
				// index tree in an extra field... but we don't have one.
				//
				// Clean solution: store ALL index nodes as a singly-linked
				// list via node->next on the index expressions, and set
				// index_expr to the first one.  Codegen traverses them.
				for (int k = 0; k < idx_count - 1; k++)
					indices[k]->next = indices[k+1];
				indices[idx_count-1]->next = NULL;
				set->set.index_expr = indices[0]; // linked list of all indices
				// Mark as multi-index by using a sentinel: store count
				// We'll detect multi-index in codegen by checking ->next on index_expr
			}

			ast_list_append(&result, set);
		}
		else if (tok->kind == TOKEN_KEYWORD && tok->keyword == KEYWORD_if)
		{
			p->tok_index++; // consume 'if'

			AST_Node *condition = parse_expr(p);
			if (p->has_error) return result;

			AST_Node *if_node = make_ast_node(AST_IF);
			if_node->if_.condition = condition;

			// Body: braced block OR single statement
			if (peek_token(p, 0)->kind == TOKEN_LBRACE)
			{
				if_node->if_.body = parse_block(p);
				if (p->has_error) return result;
			}
			else
			{
				// Single-statement body: wrap it in a fake one-item list
				// We handle every statement kind that can appear here
				Token *st = peek_token(p, 0);
				AST_Node *single = NULL;

				if (st->kind == TOKEN_KEYWORD && st->keyword == KEYWORD_return)
				{
					p->tok_index++;
					single = make_ast_node(AST_RETURN);
					Token *next = peek_token(p, 0);
					if (next->kind != TOKEN_RBRACE && next->kind != TOKEN_EOF &&
					    next->kind != TOKEN_KEYWORD)
					{
						single->ret_expr = parse_expr(p);
						if (p->has_error) return result;
					}
				}
				else if (st->kind == TOKEN_KEYWORD && st->keyword == KEYWORD_set)
				{
					p->tok_index++;
					Token *name_tok = expect_token(p, TOKEN_IDENT);
					if (p->has_error) return result;
					expect_token(p, TOKEN_EQUALS);
					if (p->has_error) return result;
					AST_Node *expr = parse_expr(p);
					if (p->has_error) return result;
					single = make_ast_node(AST_SET);
					single->set.name = name_tok->ident;
					single->set.expr = expr;
				}
				else if (st->kind == TOKEN_KEYWORD && st->keyword == KEYWORD_call)
				{
					p->tok_index++;
					Token *name_tok = expect_token(p, TOKEN_IDENT);
					if (p->has_error) return result;
					single = parse_call(p, name_tok->ident);
					if (p->has_error) return result;
				}
				else
				{
					report_error(p, st, "ERROR: Expected statement after if condition\n");
					return result;
				}

				if (single) ast_list_append(&if_node->if_.body, single);
			}

			ast_list_append(&result, if_node);
		}
		else if (tok->kind == TOKEN_KEYWORD && tok->keyword == KEYWORD_while)
		{
			p->tok_index++; // consume 'while'

			AST_Node *condition = parse_expr(p);
			if (p->has_error) return result;

			AST_Node *while_node = make_ast_node(AST_WHILE);
			while_node->while_.condition = condition;
			while_node->while_.body = parse_block(p);
			if (p->has_error) return result;

			ast_list_append(&result, while_node);
		}
		else if (tok->kind == TOKEN_KEYWORD && tok->keyword == KEYWORD_call)
		{
			p->tok_index++; // consume 'call'

			Token *name_tok = expect_token(p, TOKEN_IDENT);
			if (p->has_error) return result;

			AST_Node *call = parse_call(p, name_tok->ident);
			if (p->has_error) return result;

			Token *after = peek_token(p, 0);
			if (!expr_follower_ok(after->kind))
			{
				report_error(p, after, "ERROR: Unexpected token after call statement\n");
				printf("  Got "); print_token(after); printf("\n");
				return result;
			}

			ast_list_append(&result, call);
		}
		else
		{
			report_error(p, tok, "ERROR: Unexpected token in block\n");
			printf("  Got ");
			print_token(tok);
			printf("\n");
			return result;
		}

		tok = peek_token(p, 0);
	}

	expect_token(p, TOKEN_RBRACE);
	return result;
}

AST_Node *parse_fn_def(Parser *p)
{
	AST_Node *result = make_ast_node(AST_FN);

	expect_keyword(p, KEYWORD_fn);
	if (p->has_error) return result;

	Token *name = expect_token(p, TOKEN_IDENT);
	if (p->has_error) return result;

	expect_token(p, TOKEN_LPAREN);
	if (p->has_error) return result;

	// Parameters: zero or more  name: type  separated by commas
	if (peek_token(p, 0)->kind != TOKEN_RPAREN)
	{
		for (;;)
		{
			Token *param_name = expect_token(p, TOKEN_IDENT);
			if (p->has_error) return result;
			expect_token(p, TOKEN_COLON);
			if (p->has_error) return result;
			Full_Type ft = parse_full_type(p);
			if (p->has_error) return result;

			// Store each parameter as a minimal AST_LET node (name + type, no init)
			AST_Node *param = make_ast_node(AST_LET);
			param->let.name      = param_name->ident;
			param->let.type      = ft.base;
			param->let.full_type = ft;
			ast_list_append(&result->fn.parameters, param);

			if (peek_token(p, 0)->kind == TOKEN_COMMA)
				p->tok_index++;
			else
				break;
		}
	}

	expect_token(p, TOKEN_RPAREN);
	if (p->has_error) return result;

	Full_Type return_ft = {0};
	Token *maybe_arrow = peek_token(p, 0);
	if (maybe_arrow->kind == TOKEN_ARROW)
	{
		p->tok_index++;
		return_ft = parse_full_type(p);
		if (p->has_error) return result;
	}

	AST_List body = parse_block(p);
	if (p->has_error) return result;

	result->fn.name        = name->ident;
	result->fn.return_type = return_ft.base;
	result->fn.body        = body;

	return result;
}

typedef struct Parse_Result
{
	AST_Node *ast;
	bool      success;
} Parse_Result;

Parse_Result parse_program(Token_Array tokens)
{
	Parse_Result result = {
		.ast     = make_ast_node(AST_PROGRAM),
		.success = true,
	};

	Parser p = { .tokens = tokens };

	while (p.tok_index < tokens.count)
	{
		Token *tok = peek_token(&p, 0);
		if (tok->kind == TOKEN_EOF) break;

		AST_Node *fn = parse_fn_def(&p);
		ast_list_append(&result.ast->program, fn);
		if (p.has_error) break;
	}

	result.success = !p.has_error;
	return result;
}

// ---- Pretty printer ----

static const char *op_str(Token_Kind op)
{
	switch (op)
	{
	case TOKEN_PLUS:    return "+";
	case TOKEN_MINUS:   return "-";
	case TOKEN_STAR:    return "*";
	case TOKEN_SLASH:   return "/";
	case TOKEN_PERCENT: return "%";
	case TOKEN_EQ_EQ:   return "==";
	case TOKEN_NEQ:     return "!=";
	case TOKEN_LT:      return "<";
	case TOKEN_LTE:     return "<=";
	case TOKEN_GT:      return ">";
	case TOKEN_GTE:     return ">=";
	case TOKEN_AND:     return "&&";
	case TOKEN_OR:      return "||";
	default:            return "?";
	}
}

void print_ast_with_indent(AST_Node *node, int depth)
{
	if (!node) return;
	switch (node->kind)
	{
	case AST_NONE:
		printf("%*sAST_NONE (ERROR!)\n", 2*depth, "");
		break;
	case AST_PROGRAM:
		printf("%*sprogram\n", 2*depth, "");
		for (AST_Node *fn = node->program.first; fn; fn = fn->next)
			print_ast_with_indent(fn, depth+1);
		break;
	case AST_FN:
	{
		printf("%*sfn %.*s(", 2*depth, "", PRINT_STRING(node->fn.name));
		bool first = true;
		for (AST_Node *p = node->fn.parameters.first; p; p = p->next)
		{
			if (!first) printf(", ");
			printf("%.*s: %.*s", PRINT_STRING(p->let.name),
			       PRINT_STRING(type_names[p->let.type]));
			first = false;
		}
		printf(") -> %.*s\n", PRINT_STRING(type_names[node->fn.return_type]));
		for (AST_Node *s = node->fn.body.first; s; s = s->next)
			print_ast_with_indent(s, depth+1);
		break;
	}
	case AST_CALL:
	{
		printf("%*scall %.*s\n", 2*depth, "", PRINT_STRING(node->call.fn_name));
		for (AST_Node *arg = node->call.args.first; arg; arg = arg->next)
			print_ast_with_indent(arg, depth+1);
		break;
	}
	case AST_IF:
		printf("%*sif\n", 2*depth, "");
		print_ast_with_indent(node->if_.condition, depth+1);
		printf("%*sbody\n", 2*(depth+1), "");
		for (AST_Node *s = node->if_.body.first; s; s = s->next)
			print_ast_with_indent(s, depth+2);
		break;
	case AST_WHILE:
		printf("%*swhile\n", 2*depth, "");
		print_ast_with_indent(node->while_.condition, depth+1);
		printf("%*sbody\n", 2*(depth+1), "");
		for (AST_Node *s = node->while_.body.first; s; s = s->next)
			print_ast_with_indent(s, depth+2);
		break;
	case AST_RETURN:
		printf("%*sreturn\n", 2*depth, "");
		print_ast_with_indent(node->ret_expr, depth+1);
		break;
	case AST_INTEGER:
		printf("%*sinteger %ld\n", 2*depth, "", node->int_value);
		break;
	case AST_STRING:
		printf("%*sstring \"%.*s\"\n", 2*depth, "", PRINT_STRING(node->str_value));
		break;
	case AST_IDENT:
		printf("%*sident %.*s\n", 2*depth, "", PRINT_STRING(node->ident_name));
		break;
	case AST_INDEX:
		printf("%*sindex\n", 2*depth, "");
		print_ast_with_indent(node->index.array_expr, depth+1);
		print_ast_with_indent(node->index.index_expr, depth+1);
		break;
	case AST_LET:
		printf("%*slet %.*s: %.*s\n", 2*depth, "",
		       PRINT_STRING(node->let.name),
		       PRINT_STRING(type_names[node->let.type]));
		if (node->let.init_expr)
			print_ast_with_indent(node->let.init_expr, depth+1);
		break;
	case AST_SET:
		printf("%*sset %.*s\n", 2*depth, "", PRINT_STRING(node->set.name));
		if (node->set.index_expr)
			print_ast_with_indent(node->set.index_expr, depth+1);
		print_ast_with_indent(node->set.expr, depth+1);
		break;
	case AST_BINOP:
		printf("%*sbinop %s\n", 2*depth, "", op_str(node->binop.op));
		print_ast_with_indent(node->binop.left,  depth+1);
		print_ast_with_indent(node->binop.right, depth+1);
		break;
	default:
		printf("%*sUNHANDLED %d\n", 2*depth, "", node->kind);
		break;
	}
}

void print_ast(AST_Node *node) { print_ast_with_indent(node, 0); }