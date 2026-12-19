#!/usr/bin/env bash
# End-to-end tests: compile each example with jive, assemble with nasm, link
# with ld, run the binary, and compare its exit status or stdout.
#
#   ./tests/run_tests.sh          from the repository root
#   JIVE=./build/jive ./tests/run_tests.sh

set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
JIVE="${JIVE:-$ROOT/build/jive}"
EXAMPLES="$ROOT/examples"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

PASS=0
FAIL=0

# The compiler is a one-shot process: it never frees the token array or the
# AST, on purpose, and lets the kernel reclaim them at exit. AddressSanitizer
# is still worth running for real memory errors, so keep it on and turn off
# leak reporting only. Set ASAN_OPTIONS yourself to override.
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}"

if [ -t 1 ]; then
    RED=$'\033[0;31m'; GREEN=$'\033[0;32m'; YELLOW=$'\033[1;33m'; BOLD=$'\033[1m'; NC=$'\033[0m'
else
    RED=''; GREEN=''; YELLOW=''; BOLD=''; NC=''
fi

pass()   { echo "  ${GREEN}PASS${NC}: $1"; PASS=$((PASS+1)); }
fail()   { echo "  ${RED}FAIL${NC}: $1"; FAIL=$((FAIL+1)); }
header() { echo; echo "${BOLD}=== $1 ===${NC}"; }

if [ ! -x "$JIVE" ]; then
    echo "compiler not found at $JIVE — run 'make' first, or set JIVE=/path/to/jive" >&2
    exit 1
fi

for tool in nasm ld; do
    command -v "$tool" > /dev/null || { echo "$tool is required but not installed" >&2; exit 1; }
done

# build NAME [SUBDIR] -> prints the binary path, or returns non-zero with a reason
build() {
    local name="$1" subdir="${2:-}"
    local src="$EXAMPLES/${subdir:+$subdir/}$name.jive"
    local asm="$WORK/$name.asm" obj="$WORK/$name.o" bin="$WORK/$name"

    "$JIVE" "$src" -o "$asm" > "$WORK/$name.compile.log" 2>&1 || { echo "compiler error"; return 1; }
    nasm -felf64 "$asm" -o "$obj" > "$WORK/$name.nasm.log" 2>&1  || { echo "assembler error"; return 1; }
    ld "$obj" -o "$bin" > "$WORK/$name.ld.log" 2>&1              || { echo "linker error"; return 1; }
    echo "$bin"
}

expect_exit() {
    local name="$1" want="$2"
    local bin
    if ! bin="$(build "$name")"; then fail "$name — $bin"; return; fi
    "$bin" > /dev/null 2>&1
    local got=$?
    if [ "$got" -eq "$want" ]; then
        pass "$name (exit $got)"
    else
        fail "$name (expected exit $want, got $got)"
    fi
}

expect_stdout() {
    local name="$1" want="$2"
    local bin
    if ! bin="$(build "$name")"; then fail "$name — $bin"; return; fi
    local got
    got="$("$bin" 2>/dev/null)"
    if [ "$got" = "$want" ]; then
        pass "$name"
    else
        fail "$name — output mismatch"
        echo "    ${YELLOW}expected:${NC}"; printf '%s\n' "$want" | sed 's/^/      /'
        echo "    ${YELLOW}got:${NC}";      printf '%s\n' "$got"  | sed 's/^/      /'
    fi
}

# A program that must be rejected: the compiler has to exit non-zero rather
# than emit assembly for a program it cannot check.
expect_rejected() {
    local name="$1"
    if "$JIVE" "$EXAMPLES/errors/$name.jive" -o /dev/null > /dev/null 2>&1; then
        fail "$name (should have been rejected)"
    else
        pass "$name (correctly rejected)"
    fi
}

header "Functions, locals and arithmetic"
expect_exit simple    42   # return a literal
expect_exit simple2   42   # several functions, main picked correctly
expect_exit let_set   42   # let / set, operator precedence
expect_exit calls     25   # nested calls: len_sq(3,4) = 3*3 + 4*4
expect_exit fib       88   # recursion + while: sum of fib(0..9)

header "Static checks (programs that must be rejected)"
expect_rejected err_set_undeclared     # set a = 5, where a was never declared
expect_rejected err_return_undeclared  # return a + 2, where a was never declared
expect_rejected err_duplicate_let      # let a declared twice in one scope

# A rejected program must also say something useful: when an undeclared name
# is close to one that exists, the error has to name it.
expect_suggestion() {
    local name="$1" want="$2"
    local out
    out="$("$JIVE" "$EXAMPLES/errors/$name.jive" -o /dev/null 2>&1)"
    if printf '%s' "$out" | grep -q "Did you mean '$want'?"; then
        pass "$name (suggests '$want')"
    else
        fail "$name (no suggestion of '$want')"
        printf '%s\n' "$out" | sed 's/^/      /'
    fi
}

expect_no_suggestion() {
    local name="$1"
    local out
    out="$("$JIVE" "$EXAMPLES/errors/$name.jive" -o /dev/null 2>&1)"
    if printf '%s' "$out" | grep -q "Did you mean"; then
        fail "$name (suggested something for an unrelated name)"
        printf '%s\n' "$out" | sed 's/^/      /'
    else
        pass "$name (correctly offers no suggestion)"
    fi
}

header "Typo suggestions"
expect_suggestion    typo_in_expression counter
expect_suggestion    typo_in_assignment result
expect_no_suggestion unrelated_name

header "Strings and built-in output"
expect_stdout str_var        "Hello, World!"
expect_stdout print_test     "$(printf 'The answer is 42\nWhat is the question?')"
expect_stdout print_int_edge "$(printf '0\n1\n100\n1000')"
expect_stdout str_print      "$(printf 'Hello, Alice\nHello, Bob')"

header "Heap allocation and indexing"
expect_exit   array_basic 42    # 23 + 19
expect_stdout array_loop  "285" # sum of squares 0..9
expect_exit   array_2d    6     # 1 + 2 + 3 across a jagged [[int]]

header "Game of Life (the full program)"
if ! GOL="$(build game_of_life)"; then
    fail "game_of_life — $GOL"
else
    OUT="$("$GOL" 2>/dev/null)"

    ITER0="$(printf '%s\n' "$OUT" | sed -n '/^Iteration: 0$/,/^$/p' | head -11)"
    WANT0="$(printf 'Iteration: 0\n+----------------+\n|                |\n|    []          |\n|      []        |\n|  [][][]        |\n|                |\n|                |\n|                |\n|                |\n+----------------+')"
    [ "$ITER0" = "$WANT0" ] && pass "glider, generation 0" || { fail "glider, generation 0"; printf '%s\n' "$ITER0" | sed 's/^/    /'; }

    ITER1="$(printf '%s\n' "$OUT" | sed -n '/^Iteration: 1$/,/^$/p' | head -11)"
    WANT1="$(printf 'Iteration: 1\n+----------------+\n|                |\n|                |\n|  []  []        |\n|    [][]        |\n|    []          |\n|                |\n|                |\n|                |\n+----------------+')"
    [ "$ITER1" = "$WANT1" ] && pass "glider, generation 1" || { fail "glider, generation 1"; printf '%s\n' "$ITER1" | sed 's/^/    /'; }

    COUNT="$(printf '%s\n' "$OUT" | grep -c '^Iteration: ')"
    [ "$COUNT" -eq 13 ] && pass "13 generations printed" || fail "printed $COUNT generations, expected 13"
fi

TOTAL=$((PASS + FAIL))
echo
echo "${BOLD}==============================${NC}"
echo "${BOLD}Results: $PASS/$TOTAL passed${NC}"
echo "${BOLD}==============================${NC}"
if [ "$FAIL" -eq 0 ]; then
    echo "${GREEN}All tests passed.${NC}"
    exit 0
else
    echo "${RED}$FAIL test(s) failed.${NC}"
    exit 1
fi
