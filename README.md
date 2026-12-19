# Jive

A compiler for a small statically-typed language, written from scratch in C.
It takes `.jive` source and emits x86-64 assembly — no LLVM, no parser
generator, no runtime library. The output assembles with `nasm`, links with
`ld`, and runs as a freestanding Linux binary that talks to the kernel through
raw syscalls.

```jive
fn fib(n: int) -> int
{
    if n <= 1 return n
    return fib(n - 1) + fib(n - 2)
}

fn main() -> int
{
    let result: int = 0
    let n: int = 0
    while n < 10 { set result = result + fib(n)  set n = n + 1 }
    return result
}
```

```console
$ make
$ ./build/jive examples/fib.jive -o fib.asm
$ nasm -felf64 fib.asm -o fib.o && ld fib.o -o fib
$ ./fib; echo $?
88
```

The largest program in `examples/` is Conway's Game of Life — nested arrays,
recursion-free iteration, string output, 13 generations of a glider:

```console
$ make run-gol
Iteration: 0
+----------------+
|                |
|    []          |
|      []        |
|  [][][]        |
|                |
...
```

## The language

| Feature | Syntax |
|---|---|
| Functions | `fn square(x: int) -> int { return x * x }` |
| Declaration | `let a: int = 1` |
| Assignment | `set a = b * 2` |
| Types | `int`, `str`, `bool`, and arrays `[int]`, `[[int]]` |
| Control flow | `if cond stmt`, `while cond { ... }` |
| Arithmetic | `+ - * / %` |
| Comparison | `== != < > <= >=` |
| Logic | `&& \|\|` |
| Heap | `let a: [int] = alloc(10)`, `set a[0] = 23` |
| Built-ins | `call print(s)`, `call print_int(n)`, `call print_nl()` |
| Comments | `// to end of line` |

Statements are newline-free: the grammar is unambiguous without semicolons, so
there are none.

## How it works

Four stages, each its own file, each a plain function over the previous stage's
output:

```
source ──lexer──> tokens ──parser──> AST ──codegen──> stack IR ──> x86-64 asm
```

**`src/lexer.c`** — hand-written scanner. Produces a flat token array, tracking
file, line and column on every token so later stages can point at the source.
Handles multi-character operators, string literals with escape sequences, and
line comments.

**`src/parser.c`** — recursive descent with **Pratt parsing** for expressions.
Each operator carries a binding power, which is what makes precedence and
associativity fall out of one loop instead of a separate grammar rule per
level. Produces an AST.

**`src/symbol_table.c`** — hash table with djb2 hashing and chaining, growing
at a 0.75 load factor. Maps names to stack slots and types, and is what lets
the compiler reject a program before emitting anything:

```console
$ ./build/jive examples/errors/err_duplicate_let.jive -o /dev/null
ERROR: Variable 'a' has already been declared in this scope
$ echo $?
1
```

It also answers a question a hash table cannot answer on its own. A
one-character typo hashes into an unrelated bucket, so a failed lookup knows
only that the name is absent — not what the programmer probably meant. On the
error path the compiler therefore walks every bucket and scores each declared
name by **Levenshtein edit distance**, and names the closest one:

```console
$ ./build/jive examples/errors/typo_in_expression.jive -o /dev/null
ERROR: Undeclared variable 'couner'. Did you mean 'counter'?
```

Two details keep this useful rather than noisy. The distance threshold scales
with name length — nothing is a convincing typo of a two-character name, while
a seven-character one can afford two edits — so an unrelated name gets no
suggestion at all:

```console
$ ./build/jive examples/errors/unrelated_name.jive -o /dev/null
ERROR: Undeclared variable 'zzz'
```

And the scan runs only when compilation is already failing, so a successful
build pays nothing for it. The distance itself uses the two-row form of the
dynamic programme, O(min(|a|,|b|)) memory instead of the full table.

**`src/codegen.c`** — lowers the AST to a **stack-machine IR** (`PUSH`, `ADD`,
`CALL`, `JUMP_IF_FALSE`, …), then emits x86-64 from that. The intermediate step
earns its keep: expression evaluation becomes a trivial post-order walk, and
the register allocation problem shrinks to "keep the top of the stack in
`rax`". Inspect it with `--dump-ir`.

The emitted assembly has no C runtime. `print` and `print_int` are emitted
helpers that build a buffer and call `write(2)`; `alloc` calls `mmap(2)`;
`main`'s return value goes to `exit(2)`.

### Inspecting each stage

```console
$ ./build/jive examples/simple.jive --dump-tokens --dump-ast --dump-ir -o /dev/null
Lexer output:
examples/simple.jive:1:1: KEYWORD(fn)
examples/simple.jive:1:4: IDENT(main)
...
Parser output:
program
  fn main() -> int
    return
      integer 42

Stack machine IR:
FN main (slots=0, params=0)
PUSH 42
RETURN
```

## Build and test

```bash
make          # build/jive
make unit     # unit tests for edit distance and suggestions
make test     # unit tests, then compile/assemble/link/run every example
make debug    # rebuild with ASan + UBSan
make run-gol  # Game of Life
```

Requires `gcc`, `nasm` and `ld`, on x86-64 Linux. The compiler itself is
dependency-free C11; `nasm` and `ld` are needed only to turn its output into a
binary.

`tests/test_suggest.c` unit-tests the edit-distance function and the
suggestion threshold directly, including the cases the examples never reach
(empty strings, symmetry, the textbook `kitten`/`sitting` distance of 3, and
over-long names). `tests/run_tests.sh` then runs 21 end-to-end checks: every example is compiled,
assembled, linked and executed, and its exit status or stdout is compared
against the expected value. The three programs in `examples/errors/` test the
opposite property — the compiler must reject them rather than emit assembly it
cannot justify.

```
=== Functions, locals and arithmetic ===
  PASS: simple (exit 42)
  PASS: calls (exit 25)
  PASS: fib (exit 88)
=== Static checks (programs that must be rejected) ===
  PASS: err_set_undeclared (correctly rejected)
=== Typo suggestions ===
  PASS: typo_in_expression (suggests 'counter')
  PASS: unrelated_name (correctly offers no suggestion)
...
Results: 21/21 passed
```

## Limits

Deliberately a teaching-sized compiler, not a production one:

- No optimization passes. The stack IR is emitted as written.
- Type checking covers declaration and use; it does not catch every mismatch.
- Suggestions cover variables, not function names or keywords.
- No `else`, no `for`, no structs, no closures.
- The compiler never frees its token array or AST. It is a one-shot process,
  so the kernel reclaims them at exit; `make test` therefore runs ASan with
  `detect_leaks=0` while leaving the checks for real memory errors on.
- In compiled programs, memory is `mmap`'d and never freed.
- x86-64 Linux only.

## License

MIT
