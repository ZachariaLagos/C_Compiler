CC      ?= gcc
CFLAGS  ?= -Wall -Wextra -std=c11 -O2
BUILD   := build
JIVE    := $(BUILD)/jive
SRC     := src/main.c
DEPS    := $(wildcard src/*.c)

UNIT    := $(BUILD)/test_suggest

.PHONY: all debug test unit clean run-gol

all: $(JIVE)

$(JIVE): $(DEPS) | $(BUILD)
	$(CC) $(CFLAGS) $(SRC) -o $@

debug: CFLAGS := -Wall -Wextra -std=c11 -ggdb -fsanitize=address,undefined
debug: clean $(JIVE)

$(BUILD):
	mkdir -p $(BUILD)

test: unit $(JIVE)
	./tests/run_tests.sh

# Unit tests link the symbol table directly, so they see functions the test
# itself never calls; -Wno-unused-function keeps that from failing the build.
unit: $(UNIT)
	./$(UNIT)

$(UNIT): tests/test_suggest.c $(DEPS) | $(BUILD)
	$(CC) -Wall -Wextra -Wno-unused-function -std=c11 -ggdb tests/test_suggest.c -o $@

# Compile, assemble, link and run Conway's Game of Life.
run-gol: $(JIVE)
	$(JIVE) examples/game_of_life.jive -o $(BUILD)/gol.asm
	nasm -felf64 $(BUILD)/gol.asm -o $(BUILD)/gol.o
	ld $(BUILD)/gol.o -o $(BUILD)/gol
	$(BUILD)/gol

clean:
	rm -rf $(BUILD)
