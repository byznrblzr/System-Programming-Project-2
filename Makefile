CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -Iinclude
SRC = src/main.c src/shell.c src/redirection.c src/dir_manager.c src/file_ops.c
HDR = include/shell.h include/redirection.h include/dir_manager.h include/file_ops.h
STUDENTS ?= student_numbers

.PHONY: all clean test dist

all: minishell

minishell: $(SRC) $(HDR)
	$(CC) $(CFLAGS) $(SRC) -o minishell

test: minishell
	tests/test_suite.sh

clean:
	rm -f minishell *.o *_SysProg_Project2.zip

# Submission archive: make dist STUDENTS=num1_num2_num3 (Makefile ends up in the top level)
dist:
	git archive --format=zip -o $(STUDENTS)_SysProg_Project2.zip HEAD
