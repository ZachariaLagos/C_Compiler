#include "symbol_table.c"

typedef enum SM_Op
{
	SM_PUSH,
	SM_PUSH_STR,      // push address of string literal (operand = string table index)
	SM_ADD,
	SM_SUB,
	SM_MUL,
	SM_DIV,
	SM_MOD,
	SM_RETURN,
	SM_FN,
	SM_END_FN,
	SM_LOAD,          // push local variable[slot] onto stack
	SM_STORE,         // pop stack into local variable[slot]
	SM_INDEX_LOAD,    // pop index, pop base ptr, push *(base + index*8)
	SM_INDEX_STORE,   // pop value, pop index, pop base ptr, *(base+index*8) = value
	SM_CALL,          // call fn, push return value
	SM_CALL_DISCARD,  // call fn, discard return value
	SM_CMP_EQ,        // pop two, push 1 if equal else 0
	SM_CMP_NEQ,
	SM_CMP_LT,
	SM_CMP_LTE,
	SM_CMP_GT,
	SM_CMP_GTE,
	SM_LABEL,         // emit a label (operand = label id)
	SM_JUMP,          // unconditional jump to label id
	SM_JUMP_IF_FALSE, // pop top; jump if zero
} SM_Op;

typedef struct SM_Instr
{
	SM_Op  op;
	long   operand;     // PUSH: value; LOAD/STORE: slot; CALL*: arg count; JUMP*/LABEL: label id
	String fn_name;     // FN, CALL*
	long   local_count; // FN: total slots (params + locals)
} SM_Instr;

// String literal table (collected during IR gen, emitted in .data section)
typedef struct String_Table
{
	String *items;
	long    count;
	long    capacity;
} String_Table;

typedef struct SM_Program
{
	SM_Instr    *items;
	long         count;
	long         capacity;
	String_Table strings; // string literals; operand of SM_PUSH_STR = index here
} SM_Program;

// ---- IR emit helpers ----

static void sm_push_instr(SM_Program *prog, SM_Instr instr)
{
	if (prog->count >= prog->capacity)
	{
		prog->capacity = prog->capacity ? prog->capacity * 2 : 64;
		prog->items = realloc(prog->items, prog->capacity * sizeof(SM_Instr));
	}
	prog->items[prog->count++] = instr;
}

static void sm_emit(SM_Program *prog, SM_Op op)
{
	sm_push_instr(prog, (SM_Instr){ .op = op });
}

static void sm_emit_push(SM_Program *prog, long val)
{
	sm_push_instr(prog, (SM_Instr){ .op = SM_PUSH, .operand = val });
}

static void sm_emit_fn(SM_Program *prog, String name, long local_count, long param_count)
{
	// operand stores param_count so the asm emitter can spill registers
	sm_push_instr(prog, (SM_Instr){ .op = SM_FN, .fn_name = name,
	                                .local_count = local_count, .operand = param_count });
}

static void sm_emit_load(SM_Program *prog, long slot)
{
	sm_push_instr(prog, (SM_Instr){ .op = SM_LOAD, .operand = slot });
}

static void sm_emit_store(SM_Program *prog, long slot)
{
	sm_push_instr(prog, (SM_Instr){ .op = SM_STORE, .operand = slot });
}

// Intern a string literal; returns its index in prog->strings
static long sm_intern_string(SM_Program *prog, String s)
{
	// Check for existing entry (dedup)
	for (long i = 0; i < prog->strings.count; i++)
	{
		String *e = &prog->strings.items[i];
		if (e->count == s.count && memcmp(e->data, s.data, s.count) == 0)
			return i;
	}
	if (prog->strings.count >= prog->strings.capacity)
	{
		prog->strings.capacity = prog->strings.capacity ? prog->strings.capacity * 2 : 16;
		prog->strings.items = realloc(prog->strings.items,
		                              prog->strings.capacity * sizeof(String));
	}
	prog->strings.items[prog->strings.count++] = s;
	return prog->strings.count - 1;
}

static void sm_emit_push_str(SM_Program *prog, String s)
{
	long idx = sm_intern_string(prog, s);
	sm_push_instr(prog, (SM_Instr){ .op = SM_PUSH_STR, .operand = idx });
}

static void sm_emit_index_load(SM_Program *prog)
{
	sm_push_instr(prog, (SM_Instr){ .op = SM_INDEX_LOAD });
}

static void sm_emit_index_store(SM_Program *prog)
{
	sm_push_instr(prog, (SM_Instr){ .op = SM_INDEX_STORE });
}

static void sm_emit_call(SM_Program *prog, String fn_name, long arg_count, bool discard)
{
	SM_Op op = discard ? SM_CALL_DISCARD : SM_CALL;
	sm_push_instr(prog, (SM_Instr){ .op = op, .fn_name = fn_name, .operand = arg_count });
}

static void sm_emit_label(SM_Program *prog, long id)
{
	sm_push_instr(prog, (SM_Instr){ .op = SM_LABEL, .operand = id });
}

static void sm_emit_jump(SM_Program *prog, long id)
{
	sm_push_instr(prog, (SM_Instr){ .op = SM_JUMP, .operand = id });
}

static void sm_emit_jump_if_false(SM_Program *prog, long id)
{
	sm_push_instr(prog, (SM_Instr){ .op = SM_JUMP_IF_FALSE, .operand = id });
}

// ---- IR printer ----

void print_sm_program(SM_Program *prog)
{
	for (long i = 0; i < prog->count; i++)
	{
		SM_Instr *ins = &prog->items[i];
		switch (ins->op)
		{
		case SM_FN:           printf("FN %.*s (slots=%ld, params=%ld)\n",
		                             PRINT_STRING(ins->fn_name), ins->local_count, ins->operand); break;
		case SM_END_FN:       printf("END_FN\n");                               break;
		case SM_PUSH:         printf("PUSH %ld\n", ins->operand);               break;
		case SM_PUSH_STR:     printf("PUSH_STR idx=%ld\n", ins->operand);       break;
		case SM_ADD:          printf("ADD\n");                                   break;
		case SM_SUB:          printf("SUB\n");                                   break;
		case SM_MUL:          printf("MUL\n");                                   break;
		case SM_DIV:          printf("DIV\n");                                   break;
		case SM_MOD:          printf("MOD\n");                                   break;
		case SM_RETURN:       printf("RETURN\n");                                break;
		case SM_LOAD:         printf("LOAD  slot=%ld\n", ins->operand);         break;
		case SM_STORE:        printf("STORE slot=%ld\n", ins->operand);         break;
		case SM_INDEX_LOAD:   printf("INDEX_LOAD\n");                           break;
		case SM_INDEX_STORE:  printf("INDEX_STORE\n");                          break;
		case SM_CALL:         printf("CALL  %.*s args=%ld\n",
		                             PRINT_STRING(ins->fn_name), ins->operand); break;
		case SM_CALL_DISCARD: printf("CALL_DISCARD %.*s args=%ld\n",
		                             PRINT_STRING(ins->fn_name), ins->operand); break;
		case SM_CMP_EQ:       printf("CMP_EQ\n");                               break;
		case SM_CMP_NEQ:      printf("CMP_NEQ\n");                              break;
		case SM_CMP_LT:       printf("CMP_LT\n");                               break;
		case SM_CMP_LTE:      printf("CMP_LTE\n");                              break;
		case SM_CMP_GT:       printf("CMP_GT\n");                               break;
		case SM_CMP_GTE:      printf("CMP_GTE\n");                              break;
		case SM_LABEL:        printf("LABEL .L%ld\n", ins->operand);            break;
		case SM_JUMP:         printf("JUMP  .L%ld\n", ins->operand);            break;
		case SM_JUMP_IF_FALSE:printf("JUMP_IF_FALSE .L%ld\n", ins->operand);   break;
		}
	}
}

// ---- Codegen context (per-function) ----

typedef struct Codegen_Ctx
{
	Symbol_Table symbols;
	int          next_slot;
	long         next_label; // unique label counter, shared across the whole function
} Codegen_Ctx;

// ---- Expression code generation ----

static bool generate_expr(AST_Node *expr, SM_Program *prog, Codegen_Ctx *ctx)
{
	if (!expr) return false;

	switch (expr->kind)
	{
	case AST_INTEGER:
		sm_emit_push(prog, expr->int_value);
		return true;

	case AST_STRING:
		sm_emit_push_str(prog, expr->str_value);
		return true;

	case AST_IDENT:
	{
		Symbol_Data *sym = lookup_symbol(&ctx->symbols, expr->ident_name);
		if (!sym)
		{
			report_undeclared(&ctx->symbols, expr->ident_name, "Undeclared variable");
			return false;
		}
		sm_emit_load(prog, sym->variable_slot);
		return true;
	}

	case AST_INDEX:
	{
		// Push array base, then index, then INDEX_LOAD
		if (!generate_expr(expr->index.array_expr, prog, ctx)) return false;
		if (!generate_expr(expr->index.index_expr, prog, ctx)) return false;
		sm_emit_index_load(prog);
		return true;
	}

	case AST_BINOP:
	{
		// Short-circuit ||
		if (expr->binop.op == TOKEN_OR)
		{
			long true_lbl = ctx->next_label++;
			long end_lbl  = ctx->next_label++;
			// Eval left; if nonzero jump to true
			if (!generate_expr(expr->binop.left, prog, ctx)) return false;
			// Invert and jump_if_false = jump_if_original_true
			// Use a negate trick: push 0, cmp -> gives 1 if left==0
			// Simpler: jump_if_false skips to right eval; if left nonzero we jump to true
			// We need jump_if_true. We don't have one, so:
			// emit left; push 0; CMP_EQ -> 1 if left was 0; JUMP_IF_FALSE true_lbl (jumps if left != 0)
			sm_emit_push(prog, 0);
			sm_emit(prog, SM_CMP_EQ);            // 1 if left==0, 0 if left!=0
			sm_emit_jump_if_false(prog, true_lbl); // left was nonzero -> jump to true
			// Left was zero, check right
			if (!generate_expr(expr->binop.right, prog, ctx)) return false;
			sm_emit_push(prog, 0);
			sm_emit(prog, SM_CMP_EQ);
			sm_emit_jump_if_false(prog, true_lbl); // right was nonzero -> jump to true
			// Both zero -> result is 0
			sm_emit_push(prog, 0);
			sm_emit_jump(prog, end_lbl);
			sm_emit_label(prog, true_lbl);
			sm_emit_push(prog, 1);
			sm_emit_label(prog, end_lbl);
			return true;
		}

		// Short-circuit &&
		if (expr->binop.op == TOKEN_AND)
		{
			long false_lbl = ctx->next_label++;
			long end_lbl   = ctx->next_label++;
			if (!generate_expr(expr->binop.left, prog, ctx)) return false;
			sm_emit_jump_if_false(prog, false_lbl); // left zero -> false
			if (!generate_expr(expr->binop.right, prog, ctx)) return false;
			sm_emit_jump_if_false(prog, false_lbl); // right zero -> false
			sm_emit_push(prog, 1);
			sm_emit_jump(prog, end_lbl);
			sm_emit_label(prog, false_lbl);
			sm_emit_push(prog, 0);
			sm_emit_label(prog, end_lbl);
			return true;
		}

		// All other binary ops: eval both sides first
		if (!generate_expr(expr->binop.left,  prog, ctx)) return false;
		if (!generate_expr(expr->binop.right, prog, ctx)) return false;

		switch (expr->binop.op)
		{
		case TOKEN_PLUS:    sm_emit(prog, SM_ADD);     break;
		case TOKEN_MINUS:   sm_emit(prog, SM_SUB);     break;
		case TOKEN_STAR:    sm_emit(prog, SM_MUL);     break;
		case TOKEN_SLASH:   sm_emit(prog, SM_DIV);     break;
		case TOKEN_PERCENT: sm_emit(prog, SM_MOD);     break;
		case TOKEN_EQ_EQ:   sm_emit(prog, SM_CMP_EQ);  break;
		case TOKEN_NEQ:     sm_emit(prog, SM_CMP_NEQ); break;
		case TOKEN_LT:      sm_emit(prog, SM_CMP_LT);  break;
		case TOKEN_LTE:     sm_emit(prog, SM_CMP_LTE); break;
		case TOKEN_GT:      sm_emit(prog, SM_CMP_GT);  break;
		case TOKEN_GTE:     sm_emit(prog, SM_CMP_GTE); break;
		default:
			printf("ERROR: Unknown binary operator in codegen\n");
			return false;
		}
		return true;
	}

	case AST_CALL:
	{
		long arg_count = 0;
		for (AST_Node *arg = expr->call.args.first; arg; arg = arg->next)
		{
			if (!generate_expr(arg, prog, ctx)) return false;
			arg_count++;
		}
		sm_emit_call(prog, expr->call.fn_name, arg_count, false);
		return true;
	}

	default:
		printf("ERROR: Unsupported expression kind %s in codegen\n",
		       ast_kind_as_cstr(expr->kind));
		return false;
	}
}

// ---- Statement code generation (forward declared for if/while recursion) ----

static bool generate_stmts(AST_List *stmts, SM_Program *prog, Codegen_Ctx *ctx);

static bool generate_stmt(AST_Node *stmt, SM_Program *prog, Codegen_Ctx *ctx)
{
	if (stmt->kind == AST_LET)
	{
		if (lookup_symbol(&ctx->symbols, stmt->let.name))
		{
			printf("ERROR: Variable '%.*s' has already been declared in this scope\n",
			       PRINT_STRING(stmt->let.name));
			return false;
		}
		int slot = ctx->next_slot++;
		maybe_grow(&ctx->symbols);
		insert_symbol(&ctx->symbols, stmt->let.name,
		              (Symbol_Data){ .variable_slot = slot, .type = stmt->let.type });
		if (stmt->let.init_expr)
		{
			if (!generate_expr(stmt->let.init_expr, prog, ctx)) return false;
			sm_emit_store(prog, slot);
		}
	}
	else if (stmt->kind == AST_SET)
	{
		Symbol_Data *sym = lookup_symbol(&ctx->symbols, stmt->set.name);
		if (!sym)
		{
			report_undeclared(&ctx->symbols, stmt->set.name, "Assignment to undeclared variable");
			return false;
		}
		if (stmt->set.index_expr)
		{
			// Walk the linked list of index expressions.
			// For set arr[i] = v:        LOAD arr, PUSH i, PUSH v, INDEX_STORE
			// For set arr[i][j] = v:     LOAD arr, PUSH i, INDEX_LOAD, PUSH j, PUSH v, INDEX_STORE
			// Generally: load base, then for all but last index: push idx, INDEX_LOAD (dereference),
			// then push last idx, push value, INDEX_STORE.
			sm_emit_load(prog, sym->variable_slot);
			AST_Node *idx = stmt->set.index_expr;
			while (idx->next != NULL)
			{
				if (!generate_expr(idx, prog, ctx)) return false;
				sm_emit_index_load(prog);   // dereference one level
				idx = idx->next;
			}
			// idx is now the final (innermost) index
			if (!generate_expr(idx, prog, ctx)) return false;
			if (!generate_expr(stmt->set.expr, prog, ctx)) return false;
			sm_emit_index_store(prog);
		}
		else
		{
			if (!generate_expr(stmt->set.expr, prog, ctx)) return false;
			sm_emit_store(prog, sym->variable_slot);
		}
	}
	else if (stmt->kind == AST_RETURN)
	{
		if (stmt->ret_expr)
		{
			if (!generate_expr(stmt->ret_expr, prog, ctx)) return false;
		}
		sm_emit(prog, SM_RETURN);
	}
	else if (stmt->kind == AST_CALL)
	{
		long arg_count = 0;
		for (AST_Node *arg = stmt->call.args.first; arg; arg = arg->next)
		{
			if (!generate_expr(arg, prog, ctx)) return false;
			arg_count++;
		}
		sm_emit_call(prog, stmt->call.fn_name, arg_count, true);
	}
	else if (stmt->kind == AST_IF)
	{
		long end_lbl = ctx->next_label++;
		if (!generate_expr(stmt->if_.condition, prog, ctx)) return false;
		sm_emit_jump_if_false(prog, end_lbl);
		if (!generate_stmts(&stmt->if_.body, prog, ctx)) return false;
		sm_emit_label(prog, end_lbl);
	}
	else if (stmt->kind == AST_WHILE)
	{
		long loop_lbl = ctx->next_label++;
		long end_lbl  = ctx->next_label++;
		sm_emit_label(prog, loop_lbl);
		if (!generate_expr(stmt->while_.condition, prog, ctx)) return false;
		sm_emit_jump_if_false(prog, end_lbl);
		if (!generate_stmts(&stmt->while_.body, prog, ctx)) return false;
		sm_emit_jump(prog, loop_lbl);
		sm_emit_label(prog, end_lbl);
	}
	else
	{
		printf("ERROR: Unsupported statement kind %s in codegen\n",
		       ast_kind_as_cstr(stmt->kind));
		return false;
	}
	return true;
}

static bool generate_stmts(AST_List *stmts, SM_Program *prog, Codegen_Ctx *ctx)
{
	for (AST_Node *stmt = stmts->first; stmt; stmt = stmt->next)
		if (!generate_stmt(stmt, prog, ctx)) return false;
	return true;
}

// ---- Count all local `let` declarations recursively (including inside if/while) ----

static int count_locals(AST_List *stmts)
{
	int count = 0;
	for (AST_Node *stmt = stmts->first; stmt; stmt = stmt->next)
	{
		if (stmt->kind == AST_LET)   count++;
		if (stmt->kind == AST_IF)    count += count_locals(&stmt->if_.body);
		if (stmt->kind == AST_WHILE) count += count_locals(&stmt->while_.body);
	}
	return count;
}

// ---- Per-function IR generation ----

static bool generate_sm_for_fn(AST_Node *fn, SM_Program *prog, long *next_label)
{
	int param_count = (int)fn->fn.parameters.count;
	int local_count = count_locals(&fn->fn.body);
	int total_slots = param_count + local_count;

	sm_emit_fn(prog, fn->fn.name, total_slots, param_count);

	Codegen_Ctx ctx = {
		.symbols    = make_symbol_table(16),
		.next_slot  = 0,
		.next_label = *next_label,
	};

	// Register parameters as slots 0..param_count-1
	for (AST_Node *param = fn->fn.parameters.first; param; param = param->next)
	{
		int slot = ctx.next_slot++;
		maybe_grow(&ctx.symbols);
		insert_symbol(&ctx.symbols, param->let.name,
		              (Symbol_Data){ .variable_slot = slot, .type = param->let.type });
	}

	bool ok = generate_stmts(&fn->fn.body, prog, &ctx);
	*next_label = ctx.next_label; // propagate label counter back
	free(ctx.symbols.symbols);

	if (!ok) return false;

	// Emit an implicit return so void functions (no explicit return) still ret.
	// For int-returning functions, explicit returns have already been emitted;
	// this acts as a fallthrough safety net that returns 0.
	sm_emit_push(prog, 0);
	sm_emit(prog, SM_RETURN);

	sm_emit(prog, SM_END_FN);
	return true;
}

SM_Program generate_sm(AST_Node *ast)
{
	SM_Program prog = {0};
	if (!ast || ast->kind != AST_PROGRAM)
	{
		printf("ERROR: Root AST node is not PROGRAM\n");
		return prog;
	}
	long next_label = 0;
	for (AST_Node *fn = ast->program.first; fn; fn = fn->next)
	{
		if (!generate_sm_for_fn(fn, &prog, &next_label))
		{
			printf("ERROR: Failed to generate IR for function '%.*s'\n",
			       PRINT_STRING(fn->fn.name));
			free(prog.items);
			SM_Program empty = {0};
			return empty;
		}
	}
	return prog;
}

// ---- Assembly emission ----

// Emit the .data section with all string literals
static void emit_data_section(FILE *out, String_Table *strings)
{
	if (strings->count == 0) return;
	fprintf(out, "section .data\n");
	for (long i = 0; i < strings->count; i++)
	{
		String *s = &strings->items[i];
		fprintf(out, "str_%ld: db ", i);
		for (long j = 0; j < s->count; j++)
			fprintf(out, "%d,", (unsigned char)s->data[j]);
		fprintf(out, "0\n");   // null terminator
		fprintf(out, "str_%ld_len: dq %ld\n", i, s->count);
	}
	fprintf(out, "\n");
}

// Emit the BSS section (heap pointer)
static void emit_bss_section(FILE *out)
{
	fprintf(out, "section .bss\n");
	fprintf(out, "heap_ptr: resq 1\n\n");
}

// Emit the _start entry point
static void emit_preamble(FILE *out)
{
	fprintf(out, "section .text\n");
	fprintf(out, "global _start\n\n");
	fprintf(out, "_start:\n");
	// Initialise heap_ptr via brk(0)
	fprintf(out, "    mov rax, 12\n");   // sys_brk
	fprintf(out, "    xor rdi, rdi\n");
	fprintf(out, "    syscall\n");
	fprintf(out, "    mov [heap_ptr], rax\n");
	fprintf(out, "    call main\n");
	fprintf(out, "    mov rdi, rax\n");
	fprintf(out, "    mov rax, 60\n");
	fprintf(out, "    syscall\n\n");
}

// Emit built-in runtime functions
static void emit_builtins(FILE *out)
{
	// ---- print(s: str) ----
	// rdi = null-terminated string pointer; we compute length then sys_write
	fprintf(out,
		"__builtin_print:\n"
		"    push rbp\n"
		"    mov rbp, rsp\n"
		"    ; compute strlen(rdi)\n"
		"    mov rsi, rdi\n"       // save ptr in rsi
		"    xor rcx, rcx\n"
		".print_len:\n"
		"    cmp byte [rdi], 0\n"
		"    je .print_write\n"
		"    inc rdi\n"
		"    inc rcx\n"
		"    jmp .print_len\n"
		".print_write:\n"
		"    mov rdx, rcx\n"       // length
		"    mov rdi, 1\n"         // stdout
		"    mov rax, 1\n"         // sys_write
		"    syscall\n"
		"    pop rbp\n"
		"    ret\n\n"
	);

	// ---- print_int(n: int) ----
	// Converts integer in rdi to decimal string and writes to stdout
	fprintf(out,
		"__builtin_print_int:\n"
		"    push rbp\n"
		"    mov rbp, rsp\n"
		"    sub rsp, 48\n"          // 32 bytes digit buffer + sign + padding
		"    mov rax, rdi\n"
		"    test rax, rax\n"
		"    jns .pi_pos\n"
		"    neg rax\n"
		"    mov byte [rbp-33], '-'\n"
		"    jmp .pi_convert\n"
		".pi_pos:\n"
		"    mov byte [rbp-33], 0\n"
		".pi_convert:\n"
		"    lea rdi, [rbp-1]\n"    // rdi = one past end of 32-byte digit area [rbp-32..rbp-1]
		"    mov byte [rdi], 0\n"   // null (not used but tidy)
		"    dec rdi\n"
		"    test rax, rax\n"
		"    jnz .pi_loop\n"
		"    mov byte [rdi], '0'\n"
		"    dec rdi\n"
		"    jmp .pi_done\n"
		".pi_loop:\n"
		"    test rax, rax\n"
		"    jz .pi_done\n"
		"    xor rdx, rdx\n"
		"    mov rcx, 10\n"
		"    div rcx\n"
		"    add dl, '0'\n"
		"    mov [rdi], dl\n"
		"    dec rdi\n"
		"    jmp .pi_loop\n"
		".pi_done:\n"
		"    inc rdi\n"             // rdi = first digit
		"    cmp byte [rbp-33], '-'\n"
		"    jne .pi_write\n"
		"    dec rdi\n"
		"    mov byte [rdi], '-'\n"
		".pi_write:\n"
		"    lea rsi, [rbp-1]\n"   // rsi = one past last digit (null position)
		"    mov rdx, rsi\n"
		"    sub rdx, rdi\n"       // length = (rbp-1) - first_digit_ptr
		"    mov rsi, rdi\n"       // buf start
		"    mov rdi, 1\n"         // stdout
		"    mov rax, 1\n"         // sys_write
		"    syscall\n"
		"    mov rsp, rbp\n"
		"    pop rbp\n"
		"    ret\n\n"
	);

	// ---- print_nl() ----
	fprintf(out,
		"__builtin_print_nl:\n"
		"    push rbp\n"
		"    mov rbp, rsp\n"
		"    sub rsp, 8\n"
		"    mov byte [rbp-1], 10\n"  // '\n'
		"    mov rax, 1\n"            // sys_write
		"    mov rdi, 1\n"
		"    lea rsi, [rbp-1]\n"
		"    mov rdx, 1\n"
		"    syscall\n"
		"    mov rsp, rbp\n"
		"    pop rbp\n"
		"    ret\n\n"
	);

	// ---- alloc(n: int) -> [any] ----
	// Allocates n*8 bytes using brk, returns pointer
	fprintf(out,
		"__builtin_alloc:\n"
		"    ; rdi = item count\n"
		"    push rbp\n"
		"    mov rbp, rsp\n"
		"    imul rdi, rdi, 8\n"
		"    mov rax, [heap_ptr]\n"   // ptr = current heap top
		"    mov rcx, rax\n"
		"    add rcx, rdi\n"          // new top
		"    push rax\n"              // save original ptr (return value)
		"    mov [heap_ptr], rcx\n"
		"    mov rdi, rcx\n"
		"    mov rax, 12\n"
		"    syscall\n"
		"    pop rax\n"               // return original ptr
		"    mov rsp, rbp\n"
		"    pop rbp\n"
		"    ret\n\n"
	);
}

static long slot_offset(long slot) { return -8 * (slot + 1); }

static const char *arg_regs[] = { "rdi", "rsi", "rdx", "rcx", "r8", "r9" };
#define MAX_REG_ARGS 6

// Helper: match a String against a C string literal
static bool str_eq_cstr(String s, const char *cstr)
{
	long n = (long)strlen(cstr);
	return s.count == n && memcmp(s.data, cstr, n) == 0;
}

bool generate_asm_from_sm(SM_Program *prog, FILE *out)
{
	// Emit sections before .text
	emit_data_section(out, &prog->strings);
	emit_bss_section(out);
	emit_preamble(out);
	emit_builtins(out);

	for (long i = 0; i < prog->count; i++)
	{
		SM_Instr *ins = &prog->items[i];
		switch (ins->op)
		{

		case SM_FN:
		{
			fprintf(out, "%.*s:\n", PRINT_STRING(ins->fn_name));
			fprintf(out, "    push rbp\n");
			fprintf(out, "    mov rbp, rsp\n");
			if (ins->local_count > 0)
			{
				long space = ((ins->local_count * 8) + 15) & ~15LL;
				fprintf(out, "    sub rsp, %ld\n", space);
			}
			// Spill argument registers into parameter slots
			long param_count = ins->operand;
			for (long p = 0; p < param_count && p < MAX_REG_ARGS; p++)
				fprintf(out, "    mov [rbp%+ld], %s\n", slot_offset(p), arg_regs[p]);
			break;
		}

		case SM_END_FN:
			break;

		case SM_PUSH:
			fprintf(out, "    push %ld\n", ins->operand);
			break;

		// Push string literal: push the null-terminated string pointer
		case SM_PUSH_STR:
		{
			long idx = ins->operand;
			fprintf(out, "    lea rax, [rel str_%ld]\n", idx);
			fprintf(out, "    push rax\n");
			break;
		}

		case SM_LOAD:
			fprintf(out, "    mov rax, [rbp%+ld]\n", slot_offset(ins->operand));
			fprintf(out, "    push rax\n");
			break;

		case SM_STORE:
			fprintf(out, "    pop rax\n");
			fprintf(out, "    mov [rbp%+ld], rax\n", slot_offset(ins->operand));
			break;

		// Index load: stack = [..., base_ptr, index] -> [..., *(base + index*8)]
		case SM_INDEX_LOAD:
			fprintf(out, "    pop rcx\n");           // index
			fprintf(out, "    pop rax\n");           // base ptr
			fprintf(out, "    mov rax, [rax + rcx*8]\n");
			fprintf(out, "    push rax\n");
			break;

		// Index store: stack = [..., base_ptr, index, value] -> stores, pops all
		case SM_INDEX_STORE:
			fprintf(out, "    pop rdx\n");           // value
			fprintf(out, "    pop rcx\n");           // index
			fprintf(out, "    pop rax\n");           // base ptr
			fprintf(out, "    mov [rax + rcx*8], rdx\n");
			break;

		case SM_ADD:
			fprintf(out, "    pop rcx\n    pop rax\n    add rax, rcx\n    push rax\n");
			break;
		case SM_SUB:
			fprintf(out, "    pop rcx\n    pop rax\n    sub rax, rcx\n    push rax\n");
			break;
		case SM_MUL:
			fprintf(out, "    pop rcx\n    pop rax\n    imul rcx\n    push rax\n");
			break;
		case SM_DIV:
			fprintf(out, "    pop rcx\n    pop rax\n    cqo\n    idiv rcx\n    push rax\n");
			break;
		case SM_MOD:
			fprintf(out, "    pop rcx\n    pop rax\n    cqo\n    idiv rcx\n    push rdx\n");
			break;

		// Comparisons: pop right then left, compare, push 0 or 1
		case SM_CMP_EQ:
		case SM_CMP_NEQ:
		case SM_CMP_LT:
		case SM_CMP_LTE:
		case SM_CMP_GT:
		case SM_CMP_GTE:
		{
			const char *setcc = NULL;
			if      (ins->op == SM_CMP_EQ)  setcc = "sete";
			else if (ins->op == SM_CMP_NEQ) setcc = "setne";
			else if (ins->op == SM_CMP_LT)  setcc = "setl";
			else if (ins->op == SM_CMP_LTE) setcc = "setle";
			else if (ins->op == SM_CMP_GT)  setcc = "setg";
			else                            setcc = "setge";
			fprintf(out, "    pop rcx\n");           // right
			fprintf(out, "    pop rax\n");           // left
			fprintf(out, "    cmp rax, rcx\n");
			fprintf(out, "    %s al\n", setcc);
			fprintf(out, "    movzx rax, al\n");
			fprintf(out, "    push rax\n");
			break;
		}

		case SM_RETURN:
			fprintf(out, "    pop rax\n");
			fprintf(out, "    mov rsp, rbp\n");
			fprintf(out, "    pop rbp\n");
			fprintf(out, "    ret\n");
			break;

		case SM_CALL:
		case SM_CALL_DISCARD:
		{
			// Map built-in names to their __builtin_* implementations
			// print(s) is called with 2 stack values (ptr, len) -> 2 args rdi=ptr rsi=len
			// print_int(n) -> 1 arg
			// print_nl()   -> 0 args
			// alloc(n)     -> 1 arg
			const char *target = NULL;
			long arg_count = ins->operand;

			if (str_eq_cstr(ins->fn_name, "print")) {
				target = "__builtin_print";
				arg_count = 1; // rdi = null-terminated ptr
			} else if (str_eq_cstr(ins->fn_name, "print_int")) {
				target = "__builtin_print_int";
			} else if (str_eq_cstr(ins->fn_name, "print_nl")) {
				target = "__builtin_print_nl";
			} else if (str_eq_cstr(ins->fn_name, "alloc")) {
				target = "__builtin_alloc";
			}

			// Args pushed left-to-right; pop into registers in reverse
			for (long a = arg_count - 1; a >= 0; a--)
				if (a < MAX_REG_ARGS)
					fprintf(out, "    pop %s\n", arg_regs[a]);

			if (target)
				fprintf(out, "    call %s\n", target);
			else
				fprintf(out, "    call %.*s\n", PRINT_STRING(ins->fn_name));

			if (ins->op == SM_CALL)
				fprintf(out, "    push rax\n");
			break;
		}

		case SM_LABEL:
			fprintf(out, ".L%ld:\n", ins->operand);
			break;

		case SM_JUMP:
			fprintf(out, "    jmp .L%ld\n", ins->operand);
			break;

		case SM_JUMP_IF_FALSE:
			fprintf(out, "    pop rax\n");
			fprintf(out, "    test rax, rax\n");
			fprintf(out, "    jz .L%ld\n", ins->operand);
			break;
		}
	}
	return true;
}

// Set from the command line (--dump-ir) to print the stack-machine IR that
// sits between the AST and the emitted assembly.
bool dump_ir = false;

bool generate_asm(AST_Node *ast, FILE *out)
{
	SM_Program prog = generate_sm(ast);
	if (!prog.items) return false;

	if (dump_ir)
	{
		printf("\nStack machine IR:\n");
		print_sm_program(&prog);
	}

	bool ok = generate_asm_from_sm(&prog, out);
	free(prog.items);
	return ok;
}
