/* file_ops.c - file and link operations: link, symlink, readlink, chmod, umask, unlink */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "file_ops.h"

/* ---------------------------- shared helpers ---------------------------- */

/* Print a usage line and return the "usage error" status. */
static int usage(const char *text)
{
    fprintf(stderr, "usage: %s\n", text);
    return 2;
}

/* Parse an octal number such as "644" or "0755" that must not be larger than max.
 * Parsed by hand so that signs, spaces and digits 8/9 are all rejected.
 * Returns 0 and stores the value in *out, or -1 if 's' is not valid. */
static int parse_octal(const char *s, unsigned long max, mode_t *out)
{
    unsigned long value = 0;

    if (*s == '\0')
        return -1;
    for (const char *p = s; *p != '\0'; p++) {
        if (*p < '0' || *p > '7')
            return -1;
        value = value * 8 + (unsigned long)(*p - '0');
        if (value > max)
            return -1;
    }
    *out = (mode_t)value;
    return 0;
}

/* write() may write fewer bytes than asked (a "short write"): repeat until all
 * n bytes are written. Returns 0, or -1 with errno set. Also used by bench.c. */
int write_all(int fd, const void *data, size_t n)
{
    const char *buf = data;

    while (n > 0) {
        ssize_t w = write(fd, buf, n);

        if (w < 0)
            return -1;
        buf += w;
        n -= (size_t)w;
    }
    return 0;
}

/* read() may return fewer bytes than asked: repeat until n bytes or end of file.
 * Returns the number of bytes read, or -1 with errno set. Also used by bench.c. */
ssize_t read_all(int fd, void *data, size_t n)
{
    char *buf = data;
    size_t got = 0;

    while (got < n) {
        ssize_t r = read(fd, buf + got, n - got);

        if (r < 0)
            return -1;
        if (r == 0)
            break;                       /* end of file */
        got += (size_t)r;
    }
    return (ssize_t)got;
}

/* ------------------------------- mylink --------------------------------- */

int my_link(int argc, char **argv)
{
    struct stat st;

    if (argc != 3)
        return usage("mylink source target");

    /* link() adds a new directory entry for the SAME inode; no data is copied. */
    if (link(argv[1], argv[2]) != 0) {
        fprintf(stderr, "mylink: cannot create hard link '%s' -> '%s': %s\n",
                argv[2], argv[1], strerror(errno));
        return 1;
    }
    if (lstat(argv[2], &st) != 0) {
        fprintf(stderr, "mylink: link created, but cannot stat '%s': %s\n",
                argv[2], strerror(errno));
        return 1;
    }
    printf("hard link '%s' -> '%s' (inode %llu, link count now %lu)\n",
           argv[2], argv[1], (unsigned long long)st.st_ino, (unsigned long)st.st_nlink);
    return 0;
}

/* ------------------------------ mysymlink ------------------------------- */

int my_symlink(int argc, char **argv)
{
    struct stat st;

    if (argc != 3)
        return usage("mysymlink target link_name");

    /* A symbolic link is a small file of its own that only stores a path.
     * The path is interpreted relative to the directory of the link. */
    if (symlink(argv[1], argv[2]) != 0) {
        fprintf(stderr, "mysymlink: cannot create symbolic link '%s' -> '%s': %s\n",
                argv[2], argv[1], strerror(errno));
        return 1;
    }
    printf("symbolic link '%s' -> '%s'\n", argv[2], argv[1]);

    /* symlink() does not check the target, so a link to a missing file is legal.
     * stat() follows the link: ENOENT means the target does not exist. */
    if (stat(argv[2], &st) != 0 && errno == ENOENT)
        printf("note: target '%s' does not exist (dangling link)\n", argv[1]);
    return 0;
}

/* ------------------------------ myreadlink ------------------------------ */

int my_readlink(int argc, char **argv)
{
    size_t size = 64;
    char *buf = NULL;
    ssize_t n;

    if (argc != 2)
        return usage("myreadlink link_name");

    /* readlink() does not add a '\0' and silently cuts a target that does not
     * fit. If the buffer was filled completely the target may have been cut,
     * so try again with a buffer twice as big. */
    for (;;) {
        char *bigger = realloc(buf, size);

        if (bigger == NULL) {
            free(buf);
            fprintf(stderr, "myreadlink: out of memory\n");
            return 1;
        }
        buf = bigger;

        n = readlink(argv[1], buf, size);
        if (n < 0) {
            int err = errno;

            fprintf(stderr, "myreadlink: cannot read '%s': %s\n", argv[1],
                    err == EINVAL ? "Not a symbolic link" : strerror(err));
            free(buf);
            return 1;
        }
        if ((size_t)n < size)
            break;                       /* fitted, with room for the '\0' */
        size *= 2;
    }
    buf[n] = '\0';
    printf("%s\n", buf);
    free(buf);
    return 0;
}

/* ------------------------------- mychmod -------------------------------- */

int my_chmod(int argc, char **argv)
{
    struct stat st;
    mode_t mode;

    if (argc != 3)
        return usage("mychmod mode file   (mode in octal, e.g. 640)");
    if (parse_octal(argv[1], 07777, &mode) != 0) {
        fprintf(stderr, "mychmod: invalid mode '%s' (octal 0-7777 expected)\n", argv[1]);
        return 2;
    }
    /* The old mode is read only to show the change. chmod() and stat() both
     * follow symbolic links, so they talk about the same file. */
    if (stat(argv[2], &st) != 0) {
        fprintf(stderr, "mychmod: cannot access '%s': %s\n", argv[2], strerror(errno));
        return 1;
    }
    if (chmod(argv[2], mode) != 0) {
        fprintf(stderr, "mychmod: cannot change mode of '%s': %s\n", argv[2], strerror(errno));
        return 1;
    }
    printf("mode of '%s' changed from %04o to %04o\n",
           argv[2], (unsigned)(st.st_mode & 07777), (unsigned)mode);
    return 0;
}

/* ------------------------------- myumask -------------------------------- */

int my_umask(int argc, char **argv)
{
    mode_t old, mask;

    if (argc > 2)
        return usage("myumask [mask]   (mask in octal, e.g. 022)");

    if (argc == 1) {
        /* There is no "get" call: umask() always sets a new mask and returns
         * the old one, so set a temporary value and put the old one back. */
        old = umask(0);
        umask(old);
        printf("%04o\n", (unsigned)old);
        return 0;
    }

    if (parse_octal(argv[1], 0777, &mask) != 0) {
        fprintf(stderr, "myumask: invalid mask '%s' (octal 0-777 expected)\n", argv[1]);
        return 2;
    }
    old = umask(mask);

    /* The effect: open(), creat() and mkdir() clear every bit that is set in the
     * mask from the mode they are asked for (mode & ~mask). */
    printf("umask changed from %04o to %04o\n", (unsigned)old, (unsigned)mask);
    printf("new file      (requested 0666) -> %04o\n", (unsigned)(0666 & ~mask));
    printf("new directory (requested 0777) -> %04o\n", (unsigned)(0777 & ~mask));
    return 0;
}

/* ------------------------------- myunlink ------------------------------- */

int my_unlink(int argc, char **argv)
{
    struct stat st;

    if (argc != 2)
        return usage("myunlink file");

    /* lstat(): look at the name itself, so a symbolic link is removed, not its target. */
    if (lstat(argv[1], &st) != 0) {
        fprintf(stderr, "myunlink: cannot access '%s': %s\n", argv[1], strerror(errno));
        return 1;
    }
    /* unlink() only removes the name; it fails on a directory (EISDIR). */
    if (unlink(argv[1]) != 0) {
        fprintf(stderr, "myunlink: cannot remove '%s': %s\n", argv[1], strerror(errno));
        return 1;
    }
    if (st.st_nlink > 1)
        printf("removed '%s' (inode %llu still has %lu other name(s))\n",
               argv[1], (unsigned long long)st.st_ino, (unsigned long)st.st_nlink - 1);
    else
        printf("removed '%s' (last name of inode %llu: its data is freed once no process has it open)\n",
               argv[1], (unsigned long long)st.st_ino);
    return 0;
}

/* ----------------------------- myunlinkdemo ----------------------------- */

int my_unlink_demo(int argc, char **argv)
{
    static const char msg[] = "data written before unlink()";
    const size_t len = sizeof msg - 1;
    const char *path = (argc > 1) ? argv[1] : "unlink_demo.tmp";
    char buf[sizeof msg];
    struct stat st;
    ssize_t got;
    int ok = 1;
    int fd;

    if (argc > 2)
        return usage("myunlinkdemo [file]");

    /* 1. Create a NEW file (O_EXCL: never overwrite an existing one) and write to it. */
    fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        fprintf(stderr, "myunlinkdemo: cannot create '%s': %s\n", path, strerror(errno));
        return 1;
    }
    if (write_all(fd, msg, len) != 0 || fstat(fd, &st) != 0) {
        fprintf(stderr, "myunlinkdemo: write/fstat on '%s' failed: %s\n", path, strerror(errno));
        unlink(path);
        close(fd);
        return 1;
    }
    printf("1. open(\"%s\") -> fd %d, wrote %zu bytes (inode %llu, link count %lu)\n",
           path, fd, len, (unsigned long long)st.st_ino, (unsigned long)st.st_nlink);

    /* 2. Remove the only name of the file while the descriptor is still open. */
    if (unlink(path) != 0) {
        fprintf(stderr, "myunlinkdemo: cannot unlink '%s': %s\n", path, strerror(errno));
        close(fd);
        return 1;
    }
    printf("2. unlink(\"%s\") succeeded\n", path);

    /* 3. The NAME is gone: looking it up in the directory fails with ENOENT. */
    if (lstat(path, &st) != 0 && errno == ENOENT) {
        printf("3. lstat(\"%s\") -> %s: the name is no longer in the directory\n",
               path, strerror(ENOENT));
    } else {
        printf("3. FAIL: '%s' can still be found in the directory\n", path);
        ok = 0;
    }

    /* 4. The FILE (inode) still exists: the open descriptor keeps it alive. */
    if (fstat(fd, &st) == 0) {
        printf("4. fstat(fd) -> inode %llu, link count %lu, size %lld: the file itself still exists\n",
               (unsigned long long)st.st_ino, (unsigned long)st.st_nlink, (long long)st.st_size);
    } else {
        printf("4. FAIL: fstat(fd): %s\n", strerror(errno));
        ok = 0;
    }

    /* 5. The data can still be read through the descriptor. */
    if (lseek(fd, 0, SEEK_SET) < 0) {
        printf("5. FAIL: lseek(fd): %s\n", strerror(errno));
        ok = 0;
    } else if ((got = read_all(fd, buf, len)) < 0) {
        printf("5. FAIL: read(fd): %s\n", strerror(errno));
        ok = 0;
    } else if ((size_t)got != len || memcmp(buf, msg, len) != 0) {
        printf("5. FAIL: read back %zd bytes that differ from what was written\n", got);
        ok = 0;
    } else {
        buf[len] = '\0';
        printf("5. read(fd) -> \"%s\": the data is still readable\n", buf);
    }

    /* 6. Link count 0 and no open descriptor left: the kernel frees the inode and its blocks. */
    if (close(fd) != 0) {
        printf("6. FAIL: close(fd): %s\n", strerror(errno));
        ok = 0;
    } else {
        printf("6. close(fd): last reference gone, the kernel now frees the inode and its data\n");
    }

    printf("RESULT: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
