#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
#include "shell.h"

#define MAX_LINE 1024
#define MAX_ARGS 64

/* Split the line into arguments. If a '>' token is found, the next token
 * is stored in *outfile. Returns the argument count, or -1 on syntax error. */
static int parse_line(char *line, char **argv, char **outfile)
{
    int argc = 0;
    char *tok = strtok(line, " \t\n");

    *outfile = NULL;    /* no redirection unless we find '>' */

    while (tok != NULL && argc < MAX_ARGS - 1) {
        if (strcmp(tok, ">") == 0) {
            char *filename = strtok(NULL, " \t\n");

            if (filename == NULL) {
                fprintf(stderr, "minishell: syntax error: file name expected after '>'\n");
                return -1;
            }
            *outfile = filename;
        } else {
            argv[argc++] = tok;
        }
        tok = strtok(NULL, " \t\n");
    }
    argv[argc] = NULL;
    return argc;
}

/* Run one external command. If outfile is not NULL, stdout goes to that file. */
static void run_command(char **argv, const char *outfile)
{
    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return;
    }
    if (pid == 0) {
        /* Child: redirect first, then become the command */
        if (outfile != NULL) {
            int fd = open(outfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);

            if (fd < 0) {
                perror(outfile);
                _exit(1);
            }
            if (dup2(fd, STDOUT_FILENO) < 0) {
                perror("dup2");
                _exit(1);
            }
            close(fd);
        }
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
    char *outfile;

    for (;;) {
        printf("minishell> ");
        fflush(stdout);

        if (fgets(line, sizeof line, stdin) == NULL) {
            printf("\n");          /* Ctrl+D */
            break;
        }

        int argc = parse_line(line, argv, &outfile);
        if (argc <= 0)
            continue;              /* empty line or syntax error */

        if (strcmp(argv[0], "exit") == 0)
            break;

        run_command(argv, outfile);
    }
    return 0;
}
