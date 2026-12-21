#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "shell.h"
#include "redirection.h"
#include "dir_manager.h"
#include "file_ops.h"
#include "bench.h"

#define MAX_LINE 1024
#define MAX_ARGS 64
#define MAX_TOKENS 128

/* One piece of the command line. is_op is 1 for an unquoted redirection
 * operator such as ">", ">>", "2>" or "2>&1". */
typedef struct {
    char *text;
    int is_op;
} token_t;

/* A parsed command: its arguments plus its redirections (in order). */
typedef struct {
    char *argv[MAX_ARGS];
    int argc;
    redir_t redirs[MAX_REDIRS];
    int nredirs;
} command_t;

/* Copy one operator starting at *rp (which points at '<' or '>') to *wp.
 * Handles <  >  >>  >&N  (a leading fd number is already in the output). */
static void copy_operator(const char **rp, char **wp)
{
    const char *r = *rp;
    char *w = *wp;

    *w++ = *r++;                         /* '<' or the first '>' */
    if (w[-1] == '>') {
        if (*r == '>') {
            *w++ = *r++;                 /* '>>' */
        } else if (*r == '&') {
            *w++ = *r++;                 /* '>&' followed by digits */
            while (isdigit((unsigned char)*r))
                *w++ = *r++;
        }
    }
    *rp = r;
    *wp = w;
}

/* Split 'line' into tokens. Text is copied into 'buf' (quotes removed), which
 * must hold at least 2 * strlen(line) + 1 bytes. Returns the token count or -1. */
static int tokenize(const char *line, char *buf, token_t *toks, int max_toks)
{
    const char *r = line;
    char *w = buf;
    int n = 0;

    for (;;) {
        while (*r == ' ' || *r == '\t' || *r == '\n')
            r++;
        if (*r == '\0')
            break;
        if (n >= max_toks) {
            fprintf(stderr, "minishell: too many tokens\n");
            return -1;
        }

        char *start = w;
        int is_op = 0;

        if (*r == '<' || *r == '>') {
            copy_operator(&r, &w);
            is_op = 1;
        } else {
            int quoted = 0;
            int all_digits = 1;

            while (*r != '\0' && *r != ' ' && *r != '\t' && *r != '\n'
                   && *r != '<' && *r != '>') {
                if (*r == '\'' || *r == '"') {
                    char q = *r++;

                    quoted = 1;
                    while (*r != '\0' && *r != q)
                        *w++ = *r++;
                    if (*r == '\0') {
                        fprintf(stderr, "minishell: syntax error: unterminated quote\n");
                        return -1;
                    }
                    r++;                 /* skip the closing quote */
                } else {
                    if (!isdigit((unsigned char)*r))
                        all_digits = 0;
                    *w++ = *r++;
                }
            }
            /* Digits glued to an operator ("2>") form one operator token. */
            if (!quoted && all_digits && w > start && (*r == '<' || *r == '>')) {
                copy_operator(&r, &w);
                is_op = 1;
            }
        }
        *w++ = '\0';
        toks[n].text = start;
        toks[n].is_op = is_op;
        n++;
    }
    return n;
}

/* Turn the line into a command: arguments and redirections.
 * Returns the argument count, or -1 on a syntax error. */
static int parse_line(const char *line, char *buf, command_t *cmd)
{
    token_t toks[MAX_TOKENS];
    int ntoks = tokenize(line, buf, toks, MAX_TOKENS);

    cmd->argc = 0;
    cmd->nredirs = 0;
    if (ntoks < 0)
        return -1;

    for (int i = 0; i < ntoks; i++) {
        redir_t r;
        redir_parse_t kind;

        if (!toks[i].is_op) {
            if (cmd->argc >= MAX_ARGS - 1) {
                fprintf(stderr, "minishell: too many arguments\n");
                return -1;
            }
            cmd->argv[cmd->argc++] = toks[i].text;
            continue;
        }

        kind = redir_classify(toks[i].text, &r);
        if (kind == REDIR_NONE) {
            fprintf(stderr, "minishell: unsupported redirection '%s'\n", toks[i].text);
            return -1;
        }
        if (cmd->nredirs >= MAX_REDIRS) {
            fprintf(stderr, "minishell: too many redirections\n");
            return -1;
        }
        if (kind == REDIR_NEEDS_FILE) {
            if (i + 1 >= ntoks || toks[i + 1].is_op) {
                fprintf(stderr, "minishell: syntax error: file name expected after '%s'\n",
                        toks[i].text);
                return -1;
            }
            r.path = toks[++i].text;
        }
        cmd->redirs[cmd->nredirs++] = r;
    }
    cmd->argv[cmd->argc] = NULL;
    return cmd->argc;
}

/* Built-in commands: name -> function. To add one, add a line here. */
struct builtin {
    const char *name;
    int (*fn)(int argc, char **argv);
};

static const struct builtin builtins[] = {
    { "myls", my_ls },
    { "mydu", my_du },
    { "mylink", my_link },
    { "mysymlink", my_symlink },
    { "myreadlink", my_readlink },
    { "mychmod", my_chmod },
    { "myunlink", my_unlink },
    { "myunlinkdemo", my_unlink_demo },
    { "mycat_bench", my_cat_bench },
    { NULL, NULL }   /* myumask is not here: it runs in the shell itself, see shell_run() */
};

/* If cmd is a built-in, run it and store its status; returns 1 if it was one. */
static int run_builtin(const command_t *cmd, int *status)
{
    for (const struct builtin *b = builtins; b->name != NULL; b++) {
        if (strcmp(cmd->argv[0], b->name) == 0) {
            *status = b->fn(cmd->argc, (char **)cmd->argv);   /* same as execvp(): argv is not modified */
            return 1;
        }
    }
    return 0;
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
        int status;

        if (apply_redirections(cmd->redirs, cmd->nredirs) < 0)
            _exit(1);
        if (run_builtin(cmd, &status)) {   /* runs after the redirections */
            fflush(stdout);                /* _exit() does not flush stdio */
            _exit(status);
        }
        execvp(cmd->argv[0], cmd->argv);
        {
            int err = errno;

            perror(cmd->argv[0]);
            _exit(err == ENOENT ? 127 : 126);   /* 127 = not found, 126 = found but not executable */
        }
    }
    waitpid(pid, NULL, 0);
}

int shell_run(void)
{
    char line[MAX_LINE];
    char buf[2 * MAX_LINE + 1];      /* token text lives here while the command runs */
    command_t cmd;

    for (;;) {
        printf("minishell> ");
        fflush(stdout);

        if (fgets(line, sizeof line, stdin) == NULL) {
            printf("\n");          /* Ctrl+D */
            break;
        }

        size_t len = strlen(line);

        if (len == sizeof line - 1 && line[len - 1] != '\n') {
            int c;

            while ((c = getchar()) != '\n' && c != EOF)
                ;                  /* throw away the rest of the long line */
            fprintf(stderr, "minishell: line too long (max %d characters)\n",
                    MAX_LINE - 1);
            continue;
        }
        if (parse_line(line, buf, &cmd) <= 0)
            continue;              /* empty line or syntax error */

        if (strcmp(cmd.argv[0], "exit") == 0)
            break;

        /* cd must run in the shell itself: a child's chdir() would be lost. */
        if (strcmp(cmd.argv[0], "cd") == 0) {
            const char *dir = cmd.argc > 1 ? cmd.argv[1] : getenv("HOME");

            if (dir == NULL)
                fprintf(stderr, "minishell: cd: HOME not set\n");
            else if (chdir(dir) != 0)
                fprintf(stderr, "minishell: cd: %s: %s\n", dir, strerror(errno));
            continue;
        }

        /* myumask also changes the shell's own state: in a child the new mask
         * would be lost, so it runs here and later commands inherit the mask. */
        if (strcmp(cmd.argv[0], "myumask") == 0) {
            if (cmd.nredirs > 0)
                fprintf(stderr, "minishell: myumask: redirections are not supported "
                                "(it runs in the shell itself, like cd)\n");
            else
                my_umask(cmd.argc, cmd.argv);
            continue;
        }

        run_command(&cmd);
    }
    return 0;
}
