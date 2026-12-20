/* dir_manager.c - myls (directory listing) and mydu (recursive size analysis) */
#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "dir_manager.h"

/* ---------------------------- shared helpers ---------------------------- */

/* Build "dir/name" on the heap; the caller frees it. NULL if malloc fails. */
static char *join_path(const char *dir, const char *name)
{
    size_t dlen = strlen(dir);
    size_t nlen = strlen(name);
    size_t slash = (dlen > 0 && dir[dlen - 1] != '/') ? 1 : 0;
    char *path = malloc(dlen + slash + nlen + 1);

    if (path == NULL)
        return NULL;
    memcpy(path, dir, dlen);
    if (slash)
        path[dlen] = '/';
    memcpy(path + dlen + slash, name, nlen + 1);
    return path;
}

/* "." and ".." must be skipped in every scan. */
static int is_dot_or_dotdot(const char *name)
{
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

/* -------------------------------- myls ---------------------------------- */

typedef struct {
    int classify;   /* -F */
    int all;        /* -a */
} ls_opts;

/* Suffix for -F; st must come from lstat() so a symlink is not seen as its target. */
static char type_suffix(const struct stat *st)
{
    if (S_ISDIR(st->st_mode))
        return '/';
    if (S_ISLNK(st->st_mode))
        return '@';
    if (S_ISREG(st->st_mode) &&
        (st->st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)))
        return '*';
    return '\0';
}

/* qsort callback: bytewise order of two char * elements. */
static int cmp_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* Print `name`, with a type suffix when -F is set; `path` is used for lstat(). */
static int print_entry(const char *path, const char *name, const ls_opts *o)
{
    struct stat st;
    char suffix = '\0';
    int rc = 0;

    if (o->classify) {
        if (lstat(path, &st) != 0) {
            fprintf(stderr, "myls: cannot stat '%s': %s\n", path, strerror(errno));
            rc = 1;
        } else {
            suffix = type_suffix(&st);
        }
    }
    if (suffix != '\0')
        printf("%s%c\n", name, suffix);
    else
        printf("%s\n", name);
    return rc;
}

/* List one operand: collect names, close the stream, sort, print. */
static int list_one(const char *dir, const ls_opts *o)
{
    DIR *d = opendir(dir);
    char **names = NULL;
    size_t n = 0, cap = 0, i;
    int rc = 0;

    if (d == NULL) {
        if (errno == ENOTDIR)           /* operand is a file: print it as is */
            return print_entry(dir, dir, o);
        fprintf(stderr, "myls: cannot open directory '%s': %s\n", dir, strerror(errno));
        return 1;
    }

    /* d_name is overwritten by the next readdir(), so every name is copied. */
    errno = 0;
    for (;;) {
        struct dirent *e = readdir(d);
        char *copy;

        if (e == NULL)
            break;
        if (is_dot_or_dotdot(e->d_name))
            continue;
        if (!o->all && e->d_name[0] == '.')
            continue;

        if (n == cap) {                 /* grow the array by doubling */
            size_t ncap = cap ? cap * 2 : 64;
            char **tmp = realloc(names, ncap * sizeof *names);

            if (tmp == NULL) {
                fprintf(stderr, "myls: out of memory while reading '%s'\n", dir);
                rc = 1;
                errno = 0;
                break;
            }
            names = tmp;
            cap = ncap;
        }
        copy = strdup(e->d_name);
        if (copy == NULL) {
            fprintf(stderr, "myls: out of memory while reading '%s'\n", dir);
            rc = 1;
            errno = 0;
            break;
        }
        names[n++] = copy;
        errno = 0;                      /* readdir() sets errno only on error */
    }
    if (errno != 0) {                   /* NULL with errno set: read error */
        fprintf(stderr, "myls: error reading directory '%s': %s\n", dir, strerror(errno));
        rc = 1;
    }
    closedir(d);

    qsort(names, n, sizeof *names, cmp_names);
    for (i = 0; i < n; i++) {
        char *path = join_path(dir, names[i]);

        if (path == NULL) {
            fprintf(stderr, "myls: out of memory\n");
            rc = 1;
            break;
        }
        if (print_entry(path, names[i], o) != 0)
            rc = 1;
        free(path);
    }

    for (i = 0; i < n; i++)
        free(names[i]);
    free(names);
    return rc;
}

int my_ls(int argc, char **argv)
{
    ls_opts o = { 0, 0 };
    int i = 1, rc = 0, ndirs;

    /* Options are parsed by hand: getopt() keeps global state (optind). */
    for (; i < argc && argv[i][0] == '-' && argv[i][1] != '\0'; i++) {
        const char *p;

        if (strcmp(argv[i], "--") == 0) {
            i++;
            break;
        }
        for (p = argv[i] + 1; *p != '\0'; p++) {
            if (*p == 'F') {
                o.classify = 1;
            } else if (*p == 'a') {
                o.all = 1;
            } else {
                fprintf(stderr, "myls: invalid option -- '%c'\n"
                                "usage: myls [-F] [-a] [directory ...]\n", *p);
                return 2;
            }
        }
    }

    ndirs = argc - i;
    if (ndirs <= 0)
        return list_one(".", &o);

    for (; i < argc; i++) {
        if (ndirs > 1)
            printf("%s:\n", argv[i]);
        if (list_one(argv[i], &o) != 0)
            rc = 1;
        if (ndirs > 1 && i + 1 < argc)
            printf("\n");
    }
    return rc;
}

/* ------------------- mydu: set of (st_dev, st_ino) pairs ---------------- */

typedef struct {
    dev_t dev;
    ino_t ino;
    int used;
} id_slot;

/* Open-addressing hash set, linear probing, power-of-two capacity. */
typedef struct {
    id_slot *slots;
    size_t cap;
    size_t count;
} id_set;

static size_t hash_id(dev_t dev, ino_t ino)
{
    uint64_t h = (uint64_t)ino * 0x9E3779B97F4A7C15ULL;

    h ^= (uint64_t)dev * 0xC2B2AE3D27D4EB4FULL;
    h ^= h >> 32;
    return (size_t)h;
}

/* Place a pair without a duplicate check (used only while rehashing). */
static void id_set_place(id_slot *slots, size_t cap, const id_slot *s)
{
    size_t i = hash_id(s->dev, s->ino) & (cap - 1);

    while (slots[i].used)
        i = (i + 1) & (cap - 1);
    slots[i] = *s;
}

/* Double the capacity (64 at first) and rehash every entry. */
static int id_set_grow(id_set *set)
{
    size_t ncap = set->cap ? set->cap * 2 : 64;
    id_slot *ns = calloc(ncap, sizeof *ns);
    size_t i;

    if (ns == NULL)
        return -1;
    for (i = 0; i < set->cap; i++)
        if (set->slots[i].used)
            id_set_place(ns, ncap, &set->slots[i]);
    free(set->slots);
    set->slots = ns;
    set->cap = ncap;
    return 0;
}

/* Returns 1 if the pair is new, 0 if already present, -1 if out of memory. */
static int id_set_insert(id_set *set, dev_t dev, ino_t ino)
{
    size_t i;

    if ((set->count + 1) * 10 > set->cap * 7 && id_set_grow(set) != 0)
        return -1;                      /* keep the load factor <= 0.7 */

    i = hash_id(dev, ino) & (set->cap - 1);
    while (set->slots[i].used) {
        if (set->slots[i].dev == dev && set->slots[i].ino == ino)
            return 0;
        i = (i + 1) & (set->cap - 1);
    }
    set->slots[i].dev = dev;
    set->slots[i].ino = ino;
    set->slots[i].used = 1;
    set->count++;
    return 1;
}

static void id_set_free(id_set *set)
{
    free(set->slots);
    set->slots = NULL;
    set->cap = set->count = 0;
}

/* ------------------- mydu: stack of directories to visit ---------------- */

typedef struct {
    char **items;       /* heap strings owned by the stack */
    size_t len;
    size_t cap;
} path_stack;

/* Takes ownership of `path` only when it returns 0. */
static int stack_push(path_stack *s, char *path)
{
    if (s->len == s->cap) {
        size_t ncap = s->cap ? s->cap * 2 : 32;
        char **tmp = realloc(s->items, ncap * sizeof *tmp);

        if (tmp == NULL)
            return -1;
        s->items = tmp;
        s->cap = ncap;
    }
    s->items[s->len++] = path;
    return 0;
}

static char *stack_pop(path_stack *s)
{
    return s->len ? s->items[--s->len] : NULL;
}

static void stack_free(path_stack *s)
{
    while (s->len)
        free(s->items[--s->len]);
    free(s->items);
    s->items = NULL;
    s->cap = 0;
}

/* ----------------------------- mydu: traversal -------------------------- */

typedef struct {
    int track_links;                /* 0 when -n was given */
    id_set files;                   /* counted regular files */
    id_set dirs;                    /* directories already scheduled */
    path_stack pending;             /* directories still to scan */
    unsigned long long total_bytes; /* sum of st_size of counted files */
    unsigned long long dup_bytes;   /* st_size skipped as hard-link duplicates */
    unsigned long n_files;
    unsigned long n_dups;           /* hard-link names skipped */
    unsigned long n_dirs;           /* root included */
    unsigned long n_links;          /* symlinks, never followed */
    unsigned long n_other;          /* FIFOs, sockets, devices */
    unsigned long n_repeat_dirs;    /* directories skipped as already seen */
    unsigned long n_errors;
    int out_of_memory;
} du_state;

/* Report an error with the path and count it; traversal goes on. */
static void du_error(du_state *st, const char *what, const char *path)
{
    int saved = errno;

    fprintf(stderr, "mydu: %s '%s': %s\n", what, path, strerror(saved));
    st->n_errors++;
}

static void du_oom(du_state *st)
{
    if (!st->out_of_memory)
        fprintf(stderr, "mydu: out of memory, traversal aborted\n");
    st->out_of_memory = 1;
    st->n_errors++;
}

/* Add a regular file; with tracking on, a repeated (dev, ino) is not added. */
static void du_count_file(du_state *st, const struct stat *sb)
{
    unsigned long long size = (unsigned long long)sb->st_size;

    if (st->track_links) {
        int r = id_set_insert(&st->files, sb->st_dev, sb->st_ino);

        if (r < 0) {
            du_oom(st);
            return;
        }
        if (r == 0) {                   /* another name of a counted file */
            st->n_dups++;
            st->dup_bytes += size;
            return;
        }
    }
    st->n_files++;
    st->total_bytes += size;
}

/* Handle one entry; takes ownership of `path` (frees it or pushes it). */
static void du_entry(du_state *st, char *path)
{
    struct stat sb;
    int keep = 0;

    if (lstat(path, &sb) != 0) {
        du_error(st, "cannot stat", path);
    } else if (S_ISREG(sb.st_mode)) {
        du_count_file(st, &sb);
    } else if (S_ISDIR(sb.st_mode)) {
        int r = id_set_insert(&st->dirs, sb.st_dev, sb.st_ino);

        if (r < 0) {
            du_oom(st);
        } else if (r == 0) {
            st->n_repeat_dirs++;        /* already visited: breaks cycles */
        } else if (stack_push(&st->pending, path) != 0) {
            du_oom(st);
        } else {
            st->n_dirs++;
            keep = 1;                   /* the stack owns `path` now */
        }
    } else if (S_ISLNK(sb.st_mode)) {
        st->n_links++;                  /* counted, not followed */
    } else {
        st->n_other++;
    }
    if (!keep)
        free(path);
}

/* Scan one directory; its DIR* is closed before returning, so at most one
 * stream is open at a time whatever the depth. */
static void du_scan(du_state *st, const char *dir)
{
    DIR *d = opendir(dir);

    if (d == NULL) {
        du_error(st, "cannot open directory", dir);
        return;
    }
    errno = 0;
    while (!st->out_of_memory) {
        struct dirent *e = readdir(d);
        char *path;

        if (e == NULL)
            break;
        if (is_dot_or_dotdot(e->d_name))
            continue;
        path = join_path(dir, e->d_name);
        if (path == NULL) {
            du_oom(st);
            break;
        }
        du_entry(st, path);
        errno = 0;
    }
    if (errno != 0 && !st->out_of_memory)
        du_error(st, "error reading directory", dir);
    closedir(d);
}

/* Bytes -> "B", "KiB", "MiB", "GiB" or "TiB". */
static void format_size(unsigned long long bytes, char *buf, size_t len)
{
    static const char *const unit[] = { "B", "KiB", "MiB", "GiB", "TiB" };
    double v = (double)bytes;
    int u = 0;

    if (bytes < 1024) {
        snprintf(buf, len, "%llu B", bytes);
        return;
    }
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        u++;
    }
    snprintf(buf, len, "%.2f %s", v, unit[u]);
}

static void du_report(const du_state *st, const char *root)
{
    char human[32];

    format_size(st->total_bytes, human, sizeof human);
    printf("%-24s: %s\n", "Directory", root);
    printf("%-24s: %s\n", "Hard-link tracking", st->track_links ? "ON" : "OFF");
    printf("%-24s: %llu bytes (%s)\n", "Total size", st->total_bytes, human);
    printf("%-24s: %lu\n", "Regular files counted", st->n_files);
    printf("%-24s: %lu\n", "Directories", st->n_dirs);
    printf("%-24s: %lu (not followed)\n", "Symbolic links", st->n_links);
    printf("%-24s: %lu\n", "Other file types", st->n_other);
    printf("%-24s: %lu (%llu bytes not double counted)\n",
           "Hard-link names skipped", st->n_dups, st->dup_bytes);
    printf("%-24s: %lu\n", "Repeated directories", st->n_repeat_dirs);
    printf("%-24s: %lu\n", "Errors", st->n_errors);
}

int my_du(int argc, char **argv)
{
    du_state st;
    const char *root = ".";
    struct stat sb;
    int i = 1, nargs;
    char *start = NULL;

    memset(&st, 0, sizeof st);
    st.track_links = 1;

    for (; i < argc && argv[i][0] == '-' && argv[i][1] != '\0'; i++) {
        if (strcmp(argv[i], "--") == 0) {
            i++;
            break;
        }
        if (strcmp(argv[i], "-n") == 0) {
            st.track_links = 0;
        } else {
            fprintf(stderr, "mydu: invalid option '%s'\n"
                            "usage: mydu [-n] [directory]\n", argv[i]);
            return 2;
        }
    }
    nargs = argc - i;
    if (nargs > 1) {
        fprintf(stderr, "mydu: too many arguments\nusage: mydu [-n] [directory]\n");
        return 2;
    }
    if (nargs == 1)
        root = argv[i];

    if (lstat(root, &sb) != 0) {
        fprintf(stderr, "mydu: cannot stat '%s': %s\n", root, strerror(errno));
        return 1;
    }

    if (S_ISDIR(sb.st_mode)) {
        /* Register the root first so a link back to it is recognised. */
        if (id_set_insert(&st.dirs, sb.st_dev, sb.st_ino) < 0 ||
            (start = strdup(root)) == NULL) {
            du_oom(&st);
        } else if (stack_push(&st.pending, start) != 0) {
            free(start);
            du_oom(&st);
        } else {
            st.n_dirs++;
        }
    } else if (S_ISREG(sb.st_mode)) {
        du_count_file(&st, &sb);
    } else if (S_ISLNK(sb.st_mode)) {
        st.n_links++;
    } else {
        st.n_other++;
    }

    /* Pop a directory, scan it (this may push more), repeat. */
    while (!st.out_of_memory) {
        char *dir = stack_pop(&st.pending);

        if (dir == NULL)
            break;
        du_scan(&st, dir);
        free(dir);
    }

    du_report(&st, root);

    stack_free(&st.pending);
    id_set_free(&st.files);
    id_set_free(&st.dirs);
    return st.n_errors ? 1 : 0;
}
