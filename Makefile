CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -Iinclude
SRC = src/main.c src/shell.c src/redirection.c src/dir_manager.c
HDR = include/shell.h include/redirection.h include/dir_manager.h

minishell: $(SRC) $(HDR)
	$(CC) $(CFLAGS) $(SRC) -o minishell

clean:
	rm -f minishell
