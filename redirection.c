#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "redirection.h"

#define MAX_FD 1023

/* Read a run of digits starting at *pp. Moves *pp past them.
 * Returns the number, or -1 if there are no digits or the number is too big. */
static int read_number(const char **pp)
{
    const char *p = *pp;
    int n = 0;

    if (!isdigit((unsigned char)*p))
        return -1;
    while (isdigit((unsigned char)*p)) {
        n = n * 10 + (*p - '0');
        if (n > MAX_FD)
            return -1;
        p++;
    }
    *pp = p;
    return n;
}

redir_parse_t redir_classify(const char *tok, redir_t *r)
{
    const char *p = tok;
    int fd;

    memset(r, 0, sizeof *r);

    /* Optional leading fd number: the "2" in "2>" */
    fd = read_number(&p);
    if (fd < 0 && isdigit((unsigned char)*tok))
        return REDIR_NONE;                  /* number too large */

    if (*p == '<') {
        if (p[1] != '\0')
            return REDIR_NONE;
        r->kind = REDIR_FILE;
        r->fd = (fd < 0) ? STDIN_FILENO : fd;
        r->flags = O_RDONLY;
        return REDIR_NEEDS_FILE;
    }

    if (*p == '>') {
        int append = 0;

        p++;
        if (*p == '>') {
            append = 1;
            p++;
        }
        if (*p == '\0') {
            r->kind = REDIR_FILE;
            r->fd = (fd < 0) ? STDOUT_FILENO : fd;
            r->flags = O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC);
            return REDIR_NEEDS_FILE;
        }
        if (!append && *p == '&') {
            int src;

            p++;
            src = read_number(&p);
            if (src >= 0 && *p == '\0') {
                r->kind = REDIR_DUP;
                r->fd = (fd < 0) ? STDOUT_FILENO : fd;
                r->src_fd = src;
                return REDIR_COMPLETE;
            }
        }
    }
    return REDIR_NONE;
}

int apply_redirections(const redir_t *redirs, int count)
{
    for (int i = 0; i < count; i++) {
        const redir_t *r = &redirs[i];

        if (r->kind == REDIR_DUP) {
            /* e.g. 2>&1  ->  dup2(1, 2) */
            if (dup2(r->src_fd, r->fd) < 0) {
                fprintf(stderr, "minishell: %d>&%d: %s\n",
                        r->fd, r->src_fd, strerror(errno));
                return -1;
            }
            continue;
        }

        int fd = open(r->path, r->flags, 0644);

        if (fd < 0) {
            perror(r->path);
            return -1;
        }
        /* If open() already returned the wanted fd, dup2 is not needed and
         * close() would destroy the redirection. */
        if (fd != r->fd) {
            if (dup2(fd, r->fd) < 0) {
                perror("dup2");
                close(fd);
                return -1;
            }
            close(fd);   /* the temporary fd is no longer needed */
        }
    }
    return 0;
}
