CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -Iinclude
SRC = src/main.c src/shell.c src/redirection.c src/dir_manager.c src/file_ops.c src/bench.c
HDR = include/shell.h include/redirection.h include/dir_manager.h include/file_ops.h include/bench.h
STUDENTS ?= student_numbers

.PHONY: all clean test dist

all: minishell

minishell: $(SRC) $(HDR)
	$(CC) $(CFLAGS) $(SRC) -o minishell

test: minishell
	tests/test_suite.sh

# Stand-alone copy program for timing experiment E4 by hand (same code as mycat_bench).
benchtool: tests/bench_main.c src/bench.c src/file_ops.c include/bench.h include/file_ops.h
	$(CC) $(CFLAGS) -O2 tests/bench_main.c src/bench.c src/file_ops.c -o benchtool

clean:
	rm -f minishell benchtool *.o *_SysProg_Project2.zip

# Submission archive: make dist STUDENTS=num1_num2_num3 (Makefile ends up in the top level)
dist:
	git archive --format=zip -o $(STUDENTS)_SysProg_Project2.zip HEAD
