/* bench.c - mycat_bench: copy a file with four I/O methods and check the copies */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "bench.h"
#include "file_ops.h"   /* write_all(), read_all() */

#define USAGE "usage: mycat_bench source target\n" \
              "       mycat_bench -m A|B|C|D [-b size] source target"

#define MIN_SOURCE_SIZE (20L * 1024 * 1024)   /* the assignment asks for >= 20 MiB */
#define MAX_BUF_SIZE    (16UL * 1024 * 1024)
#define CMP_CHUNK       65536

/* Buffer sizes of methods B and D when every method is run. */
static const size_t buf_sizes[] = { 128, 1024, 8192, 65536 };
#define NUM_BUF_SIZES (sizeof buf_sizes / sizeof buf_sizes[0])

/* How a copy ended. A read error and a write error get different messages. */
typedef enum { COPY_OK, COPY_READ_ERR, COPY_WRITE_ERR } copy_result_t;

/* --------------------------- the four methods ---------------------------- */

/* A: one read() and one write() system call per byte. */
static copy_result_t copy_syscall_byte(int in, int out)
{
    char c;
    ssize_t r;

    while ((r = read(in, &c, 1)) == 1) {
        if (write_all(out, &c, 1) != 0)
            return COPY_WRITE_ERR;
    }
    return (r < 0) ? COPY_READ_ERR : COPY_OK;    /* r == 0: end of file */
}

/* B: read()/write() with a buffer of 'size' bytes. read() may return fewer bytes
 * than asked (a short read); exactly the bytes that came are written, and
 * write_all() repeats write() after a short write. */
static copy_result_t copy_syscall_buf(int in, int out, char *buf, size_t size)
{
    ssize_t r;

    while ((r = read(in, buf, size)) > 0) {
        if (write_all(out, buf, (size_t)r) != 0)
            return COPY_WRITE_ERR;
    }
    return (r < 0) ? COPY_READ_ERR : COPY_OK;
}

/* C: one fgetc()/fputc() call per byte; stdio collects the bytes in its own buffer. */
static copy_result_t copy_stdio_char(FILE *in, FILE *out)
{
    int c;    /* int, not char: EOF (-1) must differ from the data byte 0xFF */

    while ((c = fgetc(in)) != EOF) {
        if (fputc(c, out) == EOF)
            return COPY_WRITE_ERR;
    }
    return ferror(in) ? COPY_READ_ERR : COPY_OK;  /* EOF means end of file OR error */
}

/* D: fread()/fwrite() with a buffer of 'size' bytes. */
static copy_result_t copy_stdio_buf(FILE *in, FILE *out, char *buf, size_t size)
{
    size_t n;

    while ((n = fread(buf, 1, size, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n)
            return COPY_WRITE_ERR;
    }
    return ferror(in) ? COPY_READ_ERR : COPY_OK;
}

/* ------------------------------- helpers -------------------------------- */

/* Parse a buffer size: decimal bytes, optionally followed by K (KiB) or M (MiB).
 * Returns 0 and stores the size, or -1 if invalid or not in 1..MAX_BUF_SIZE. */
static int parse_size(const char *s, size_t *out)
{
    unsigned long value = 0;
    const char *p = s;

    if (*p < '0' || *p > '9')
        return -1;
    for (; *p >= '0' && *p <= '9'; p++) {
        value = value * 10 + (unsigned long)(*p - '0');
        if (value > MAX_BUF_SIZE)
            return -1;
    }
    if (*p == 'K' || *p == 'k') {
        value *= 1024;
        p++;
    } else if (*p == 'M' || *p == 'm') {
        value *= 1024 * 1024;
        p++;
    }
    if (*p != '\0' || value == 0 || value > MAX_BUF_SIZE)
        return -1;
    *out = (size_t)value;
    return 0;
}

/* Refuse to use the source as target: deleting the "old target" would delete the
 * source, and reading and writing one file at once gives undefined results. */
static int same_file(const struct stat *src_st, const char *target)
{
    struct stat st;

    return stat(target, &st) == 0 &&
           st.st_dev == src_st->st_dev && st.st_ino == src_st->st_ino;
}

/* Delete a target left over from an earlier run, so every run writes a new file. */
static int remove_old_target(const char *path)
{
    if (unlink(path) != 0 && errno != ENOENT) {
        fprintf(stderr, "mycat_bench: cannot remove old target '%s': %s\n",
                path, strerror(errno));
        return -1;
    }
    return 0;
}

/* Print the message for a failed copy. errno still holds the cause. */
static void report_copy_error(copy_result_t res, const char *src, const char *dst)
{
    if (res == COPY_READ_ERR)
        fprintf(stderr, "mycat_bench: read error on '%s': %s\n", src, strerror(errno));
    else
        fprintf(stderr, "mycat_bench: write error on '%s': %s\n", dst, strerror(errno));
}

/* Methods A and B: system calls. buf_size 0 means method A.
 * Returns 0 on success, -1 on error (message printed). */
static int run_syscall_copy(const char *src, const char *dst, size_t buf_size)
{
    copy_result_t res;
    char *buf = NULL;
    int in, out, rc = 0;

    if (buf_size > 0 && (buf = malloc(buf_size)) == NULL) {
        fprintf(stderr, "mycat_bench: out of memory (%zu byte buffer)\n", buf_size);
        return -1;
    }
    in = open(src, O_RDONLY);
    if (in < 0) {
        fprintf(stderr, "mycat_bench: cannot open '%s': %s\n", src, strerror(errno));
        free(buf);
        return -1;
    }
    if (remove_old_target(dst) != 0) {
        close(in);
        free(buf);
        return -1;
    }
    out = open(dst, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (out < 0) {
        fprintf(stderr, "mycat_bench: cannot create '%s': %s\n", dst, strerror(errno));
        close(in);
        free(buf);
        return -1;
    }

    res = (buf_size == 0) ? copy_syscall_byte(in, out)
                          : copy_syscall_buf(in, out, buf, buf_size);
    if (res != COPY_OK) {
        report_copy_error(res, src, dst);
        rc = -1;
    }
    /* close() can report a delayed write error, so its result is checked too. */
    if (close(out) != 0 && rc == 0) {
        fprintf(stderr, "mycat_bench: close '%s': %s\n", dst, strerror(errno));
        rc = -1;
    }
    close(in);
    free(buf);
    return rc;
}

/* Methods C and D: stdio. buf_size 0 means method C.
 * Returns 0 on success, -1 on error (message printed). */
static int run_stdio_copy(const char *src, const char *dst, size_t buf_size)
{
    copy_result_t res;
    char *buf = NULL;
    FILE *in, *out;
    int rc = 0;

    if (buf_size > 0 && (buf = malloc(buf_size)) == NULL) {
        fprintf(stderr, "mycat_bench: out of memory (%zu byte buffer)\n", buf_size);
        return -1;
    }
    in = fopen(src, "rb");
    if (in == NULL) {
        fprintf(stderr, "mycat_bench: cannot open '%s': %s\n", src, strerror(errno));
        free(buf);
        return -1;
    }
    if (remove_old_target(dst) != 0) {
        fclose(in);
        free(buf);
        return -1;
    }
    out = fopen(dst, "wb");
    if (out == NULL) {
        fprintf(stderr, "mycat_bench: cannot create '%s': %s\n", dst, strerror(errno));
        fclose(in);
        free(buf);
        return -1;
    }

    res = (buf_size == 0) ? copy_stdio_char(in, out)
                          : copy_stdio_buf(in, out, buf, buf_size);
    if (res != COPY_OK) {
        report_copy_error(res, src, dst);
        rc = -1;
    }
    /* The last bytes are still in stdio's buffer: fflush() writes them with
     * write(). Write errors are checked here, BEFORE fclose(). */
    if (rc == 0 && (fflush(out) != 0 || ferror(out))) {
        fprintf(stderr, "mycat_bench: write error on '%s': %s\n", dst, strerror(errno));
        rc = -1;
    }
    if (fclose(out) != 0 && rc == 0) {
        fprintf(stderr, "mycat_bench: close '%s': %s\n", dst, strerror(errno));
        rc = -1;
    }
    fclose(in);
    free(buf);
    return rc;
}

/* Run one method. method is 'A'..'D'; buf_size is ignored for A and C. */
static int run_method(char method, size_t buf_size, const char *src, const char *dst)
{
    switch (method) {
    case 'A': return run_syscall_copy(src, dst, 0);
    case 'B': return run_syscall_copy(src, dst, buf_size);
    case 'C': return run_stdio_copy(src, dst, 0);
    default:  return run_stdio_copy(src, dst, buf_size);
    }
}

/* Compare two files byte by byte.
 * Returns 1 if identical, 0 if they differ (reason in 'why'), -1 on error. */
static int files_identical(const char *a, const char *b, const char **why)
{
    char *ba = malloc(CMP_CHUNK), *bb = malloc(CMP_CHUNK);
    struct stat sa, sb;
    int fa = -1, fb = -1, result = -1;

    *why = "";
    if (ba == NULL || bb == NULL) {
        fprintf(stderr, "mycat_bench: out of memory\n");
        goto done;
    }
    if ((fa = open(a, O_RDONLY)) < 0 || (fb = open(b, O_RDONLY)) < 0) {
        fprintf(stderr, "mycat_bench: cannot open '%s' for checking: %s\n",
                fa < 0 ? a : b, strerror(errno));
        goto done;
    }
    if (fstat(fa, &sa) != 0 || fstat(fb, &sb) != 0) {
        fprintf(stderr, "mycat_bench: fstat failed while checking: %s\n", strerror(errno));
        goto done;
    }
    if (sa.st_size != sb.st_size) {
        *why = "size differs";
        result = 0;
        goto done;
    }
    for (;;) {
        ssize_t na = read_all(fa, ba, CMP_CHUNK);
        ssize_t nb = read_all(fb, bb, CMP_CHUNK);

        if (na < 0 || nb < 0) {
            fprintf(stderr, "mycat_bench: read error while checking: %s\n", strerror(errno));
            break;
        }
        if (na != nb || memcmp(ba, bb, (size_t)na) != 0) {
            *why = "content differs";
            result = 0;
            break;
        }
        if (na == 0) {
            result = 1;                      /* both ended at the same place */
            break;
        }
    }
done:
    if (fa >= 0)
        close(fa);
    if (fb >= 0)
        close(fb);
    free(ba);
    free(bb);
    return result;
}

/* Run all 10 copies into target.A, target.B128, ... and check each one. */
static int run_all(const char *src, const char *target, const struct stat *src_st)
{
    /* One row per copy: the method letter and its buffer size (0 for A and C). */
    struct { char method; size_t size; const char *what; } rows[2 + 2 * NUM_BUF_SIZES];
    size_t nrows = 0, ok_count = 0;
    size_t name_len = strlen(target) + 16;   /* ".D65536" and more fit */
    char *dst = malloc(name_len);

    if (dst == NULL) {
        fprintf(stderr, "mycat_bench: out of memory\n");
        return 1;
    }
    rows[nrows].method = 'A'; rows[nrows].size = 0; rows[nrows++].what = "read/write, 1 byte";
    for (size_t i = 0; i < NUM_BUF_SIZES; i++) {
        rows[nrows].method = 'B'; rows[nrows].size = buf_sizes[i]; rows[nrows++].what = "read/write, buffer";
    }
    rows[nrows].method = 'C'; rows[nrows].size = 0; rows[nrows++].what = "fgetc/fputc";
    for (size_t i = 0; i < NUM_BUF_SIZES; i++) {
        rows[nrows].method = 'D'; rows[nrows].size = buf_sizes[i]; rows[nrows++].what = "fread/fwrite, buffer";
    }

    printf("source '%s': %lld bytes (%.2f MiB)\n", src,
           (long long)src_st->st_size, (double)src_st->st_size / (1024.0 * 1024.0));
    printf("%-6s %-22s %8s  %-28s %s\n", "method", "description", "buffer", "target", "result");

    for (size_t i = 0; i < nrows; i++) {
        char label[24];                       /* buffer column: bytes, "1" for A, "-" for C */
        const char *why;
        int same;

        if (rows[i].size > 0) {
            snprintf(dst, name_len, "%s.%c%zu", target, rows[i].method, rows[i].size);
            snprintf(label, sizeof label, "%zu", rows[i].size);
        } else {
            snprintf(dst, name_len, "%s.%c", target, rows[i].method);
            snprintf(label, sizeof label, "%s", rows[i].method == 'A' ? "1" : "-");
        }

        if (same_file(src_st, dst)) {
            printf("%-6c %-22s %8s  %-28s FAILED (this name is the source file)\n",
                   rows[i].method, rows[i].what, label, dst);
            continue;
        }
        if (run_method(rows[i].method, rows[i].size, src, dst) != 0) {
            printf("%-6c %-22s %8s  %-28s FAILED (copy error)\n",
                   rows[i].method, rows[i].what, label, dst);
            continue;
        }
        same = files_identical(src, dst, &why);
        printf("%-6c %-22s %8s  %-28s %s%s\n",
               rows[i].method, rows[i].what, label, dst,
               same == 1 ? "OK, identical" : same == 0 ? "DIFFERENT: " : "CHECK ERROR", why);
        if (same == 1)
            ok_count++;
    }
    printf("%zu of %zu copies identical to the source\n", ok_count, nrows);
    free(dst);
    return ok_count == nrows ? 0 : 1;
}

/* ------------------------------ mycat_bench ----------------------------- */

int my_cat_bench(int argc, char **argv)
{
    const char *src = NULL, *target = NULL;
    char method = '\0';
    size_t buf_size = 0;
    struct stat src_st;

    /* Options are parsed by hand (getopt() keeps global state between calls). */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) {
            const char *m = argv[++i];

            if (m[0] < 'A' || m[0] > 'D' || m[1] != '\0') {
                fprintf(stderr, "mycat_bench: method must be A, B, C or D\n" USAGE "\n");
                return 2;
            }
            method = m[0];
        } else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
            if (parse_size(argv[++i], &buf_size) != 0) {
                fprintf(stderr, "mycat_bench: invalid buffer size '%s' (1 to 16M bytes)\n", argv[i]);
                return 2;
            }
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "mycat_bench: invalid option '%s'\n" USAGE "\n", argv[i]);
            return 2;
        } else if (src == NULL) {
            src = argv[i];
        } else if (target == NULL) {
            target = argv[i];
        } else {
            fprintf(stderr, "mycat_bench: too many arguments\n" USAGE "\n");
            return 2;
        }
    }
    if (src == NULL || target == NULL) {
        fprintf(stderr, USAGE "\n");
        return 2;
    }
    if (method == '\0' && buf_size != 0) {
        fprintf(stderr, "mycat_bench: -b needs -m B or -m D\n" USAGE "\n");
        return 2;
    }
    if ((method == 'B' || method == 'D') && buf_size == 0) {
        fprintf(stderr, "mycat_bench: method %c needs a buffer size (-b)\n", method);
        return 2;
    }
    if ((method == 'A' || method == 'C') && buf_size != 0) {
        fprintf(stderr, "mycat_bench: method %c does not use a buffer size\n", method);
        return 2;
    }

    if (stat(src, &src_st) != 0) {
        fprintf(stderr, "mycat_bench: cannot access '%s': %s\n", src, strerror(errno));
        return 1;
    }
    if (!S_ISREG(src_st.st_mode)) {
        fprintf(stderr, "mycat_bench: '%s' is not a regular file\n", src);
        return 1;
    }
    if (src_st.st_size < MIN_SOURCE_SIZE)
        fprintf(stderr, "mycat_bench: note: source is smaller than 20 MiB "
                        "(the experiment needs at least 20 MiB)\n");

    if (method == '\0')
        return run_all(src, target, &src_st);

    if (same_file(&src_st, target)) {
        fprintf(stderr, "mycat_bench: source and target are the same file\n");
        return 1;
    }
    return run_method(method, buf_size, src, target) == 0 ? 0 : 1;
}
