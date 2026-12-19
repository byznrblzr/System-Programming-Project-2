CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -Iinclude
SRC = src/main.c src/shell.c src/redirection.c
HDR = include/shell.h include/redirection.h

minishell: $(SRC) $(HDR)
	$(CC) $(CFLAGS) $(SRC) -o minishell

clean:
	rm -f minishell
