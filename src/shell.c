#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "shell.h"
#include "redirection.h"

#define MAX_LINE 1024
#define MAX_ARGS 64

/* A parsed command: its arguments plus its redirections (in order). */
typedef struct {
    char *argv[MAX_ARGS];
    int argc;
    redir_t redirs[MAX_REDIRS];
    int nredirs;
} command_t;

/* Split the line into arguments and redirections.
 * Returns the argument count, or -1 on a syntax error. */
static int parse_line(char *line, command_t *cmd)
{
    char *tok = strtok(line, " \t\n");

    cmd->argc = 0;
    cmd->nredirs = 0;

    while (tok != NULL) {
        redir_t r;
        redir_parse_t kind = redir_classify(tok, &r);

        if (kind == REDIR_NONE) {
            if (cmd->argc >= MAX_ARGS - 1) {
                fprintf(stderr, "minishell: too many arguments\n");
                return -1;
            }
            cmd->argv[cmd->argc++] = tok;
        } else {
            if (cmd->nredirs >= MAX_REDIRS) {
                fprintf(stderr, "minishell: too many redirections\n");
                return -1;
            }
            if (kind == REDIR_NEEDS_FILE) {
                redir_t tmp;
                char *path = strtok(NULL, " \t\n");

                if (path == NULL || redir_classify(path, &tmp) != REDIR_NONE) {
                    fprintf(stderr, "minishell: syntax error: file name expected after '%s'\n", tok);
                    return -1;
                }
                r.path = path;
            }
            cmd->redirs[cmd->nredirs++] = r;
        }
        tok = strtok(NULL, " \t\n");
    }
    cmd->argv[cmd->argc] = NULL;
    return cmd->argc;
}

/* Run one external command: fork, redirect + exec in the child, wait in the parent. */
static void run_command(const command_t *cmd)
{
    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return;
    }
    if (pid == 0) {
        if (apply_redirections(cmd->redirs, cmd->nredirs) < 0)
            _exit(1);
        execvp(cmd->argv[0], cmd->argv);
        perror(cmd->argv[0]);
        _exit(127);
    }
    waitpid(pid, NULL, 0);
}

int shell_run(void)
{
    char line[MAX_LINE];
    command_t cmd;

    for (;;) {
        printf("minishell> ");
        fflush(stdout);

        if (fgets(line, sizeof line, stdin) == NULL) {
            printf("\n");          /* Ctrl+D */
            break;
        }

        if (parse_line(line, &cmd) <= 0)
            continue;              /* empty line or syntax error */

        if (strcmp(cmd.argv[0], "exit") == 0)
            break;

        run_command(&cmd);
    }
    return 0;
}
