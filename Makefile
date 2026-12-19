CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -Iinclude
SRC = src/main.c src/shell.c

minishell: $(SRC) include/shell.h
	$(CC) $(CFLAGS) $(SRC) -o minishell

clean:
	rm -f minishell
