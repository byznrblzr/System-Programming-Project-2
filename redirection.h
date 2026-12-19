#ifndef REDIRECTION_H
#define REDIRECTION_H

#define MAX_REDIRS 16

/* Two kinds of redirection:
 *   REDIR_FILE: open 'path' with 'flags' and attach it to 'fd'   (>, >>, <, 2>, 3> ...)
 *   REDIR_DUP : make 'fd' a copy of 'src_fd'                      (2>&1 ...)       */
typedef enum { REDIR_FILE, REDIR_DUP } redir_kind_t;

typedef struct {
    redir_kind_t kind;
    int fd;              /* the file descriptor being redirected */
    int flags;           /* open() flags            (REDIR_FILE only) */
    const char *path;    /* file name               (REDIR_FILE only) */
    int src_fd;          /* fd to copy from         (REDIR_DUP only)  */
} redir_t;

/* Result of looking at one token of the command line. */
typedef enum {
    REDIR_NONE,          /* not a redirection operator: normal argument      */
    REDIR_NEEDS_FILE,    /* operator like '>' or '2>>': a file name follows  */
    REDIR_COMPLETE       /* complete operator like '2>&1': nothing follows   */
} redir_parse_t;

/* Check whether 'tok' is a redirection operator and fill 'r' if it is.
 * For REDIR_NEEDS_FILE the caller must set r->path afterwards. */
redir_parse_t redir_classify(const char *tok, redir_t *r);

/* Apply all redirections in order, left to right.
 * Must be called in the child process, before execvp().
 * Returns 0 on success, -1 on error (message already printed). */
int apply_redirections(const redir_t *redirs, int count);

#endif
