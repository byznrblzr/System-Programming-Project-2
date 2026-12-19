#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "shell.h"

#define MAX_LINE 1024
#define MAX_ARGS 64

/* Split line into argv (NULL-terminated). Returns the argument count. */
static int parse_line(char *line, char **argv)
{
    int argc = 0;
    char *tok = strtok(line, " \t\n");

    while (tok != NULL && argc < MAX_ARGS - 1) {
        argv[argc++] = tok;
        tok = strtok(NULL, " \t\n");
    }
    argv[argc] = NULL;
    return argc;
}

/* Run one external command: fork, exec in the child, wait in the parent. */
static void run_command(char **argv)
{
    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return;
    }
    if (pid == 0) {
        execvp(argv[0], argv);
        perror(argv[0]);
        _exit(127);
    }
    waitpid(pid, NULL, 0);
}

int shell_run(void)
{
    char line[MAX_LINE];
    char *argv[MAX_ARGS];

    for (;;) {
        printf("minishell> ");
        fflush(stdout);

        if (fgets(line, sizeof line, stdin) == NULL) {
            printf("\n");          /* Ctrl+D */
            break;
        }

        if (parse_line(line, argv) == 0)
            continue;              /* empty line */

        if (strcmp(argv[0], "exit") == 0)
            break;

        run_command(argv);
    }
    return 0;
}
