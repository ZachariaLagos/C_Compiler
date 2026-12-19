typedef struct String
{
	char *data;
	long count;
} String;

#define PRINT_STRING(s) (int)(s).count, (s).data

#define str_lit(s) (String){(char *)(s), sizeof(s) - 1}

String str_from_cstr(const char *cstr)
{
	String result = {(char *)cstr, strlen(cstr)};
	return result;
}

// Full type descriptor: base type + indirection level (0=scalar, 1=[T], 2=[[T]], ...)
// Defined here so it is available to both parser.c and codegen.c
typedef struct Full_Type
{
	int base;        // Type enum value (int/str/bool/none)
	int indirection; // 0 = scalar, 1 = [T], etc.
} Full_Type;