#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>

#include "string.c"
#include "lexer.c"
#include "parser.c"
#include "codegen.c"

typedef struct Options
{
	const char *out_file_name;
	const char *in_file_name;
	bool        dump_tokens;
	bool        dump_ast;
	bool        dump_ir;
} Options;

void print_usage(const char *program_name)
{
	printf("Usage: %s input.jive [-o output.asm] [--dump-tokens] [--dump-ast]\n", program_name);
	printf("\n");
	printf("  -o FILE         write assembly to FILE (default: out.asm)\n");
	printf("  --dump-tokens   print the token stream produced by the lexer\n");
	printf("  --dump-ast      print the abstract syntax tree produced by the parser\n");
	printf("  --dump-ir       print the stack-machine IR before assembly is emitted\n");
	printf("  -h, --help      show this message\n");
}

int main(int arg_count, const char **args)
{
	Options options = {
		.out_file_name = "out.asm",
		.in_file_name  = NULL,
		.dump_tokens   = false,
		.dump_ast      = false,
		.dump_ir       = false,
	};

	int arg_index = 0;
	const char *program_name = args[arg_index++];

	while (arg_index < arg_count)
	{
		const char *arg = args[arg_index++];
		if (strcmp(arg, "-o") == 0)
		{
			if (arg_index < arg_count)
				options.out_file_name = args[arg_index++];
			else
			{
				printf("ERROR: Missing output file name after -o flag.\n");
				return 1;
			}
		}
		else if (strcmp(arg, "--dump-tokens") == 0)
			options.dump_tokens = true;
		else if (strcmp(arg, "--dump-ast") == 0)
			options.dump_ast = true;
		else if (strcmp(arg, "--dump-ir") == 0)
			options.dump_ir = true;
		else if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0)
		{
			print_usage(program_name);
			return 0;
		}
		else if (options.in_file_name == NULL)
			options.in_file_name = arg;
		else
			printf("WARNING: Unrecognized command line argument %s\n", arg);
	}

	if (options.in_file_name == NULL)
	{
		printf("ERROR: No input file supplied.\n");
		print_usage(program_name);
		return 1;
	}

	// Step 1: Lexical Analysis
	Token_Array tokens = lex_file(options.in_file_name);

	if (options.dump_tokens)
	{
		printf("Lexer output:\n");
		print_token_array(tokens);
	}

	// Step 2: Parsing
	Parse_Result parse_result = parse_program(tokens);
	if (!parse_result.success)
	{
		printf("ERROR: Failed to parse.\n");
		return 1;
	}

	if (options.dump_ast)
	{
		printf("Parser output:\n");
		print_ast(parse_result.ast);
	}

	// Step 3: Code Generation
	FILE *out_file = fopen(options.out_file_name, "w");
	if (!out_file)
	{
		printf("ERROR: Could not open %s for writing.\n", options.out_file_name);
		return 1;
	}

	dump_ir = options.dump_ir;
	bool ok = generate_asm(parse_result.ast, out_file);
	fclose(out_file);

	if (!ok)
	{
		printf("ERROR: Code generation failed.\n");
		return 1;
	}

	return 0;
}