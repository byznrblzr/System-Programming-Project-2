#ifndef FILE_OPS_H
#define FILE_OPS_H

#include <sys/types.h>   /* ssize_t, size_t */

/* Helpers that hide short reads and writes (also used by bench.c).
 * write_all: writes all n bytes; returns 0, or -1 with errno set.
 * read_all : reads until n bytes or end of file; returns the byte count, or -1 with errno set. */
int write_all(int fd, const void *data, size_t n);
ssize_t read_all(int fd, void *data, size_t n);

/* Built-in commands of the file and link operations module. argv is main()-style.
 * Return: 0 = ok, 1 = the operation failed (message already printed), 2 = usage error. */

/* mylink source target
 * Creates the hard link 'target': a second directory entry for the inode of 'source' (link()). */
int my_link(int argc, char **argv);

/* mysymlink target link_name
 * Creates the symbolic link 'link_name' whose content is the path 'target' (symlink()). */
int my_symlink(int argc, char **argv);

/* myreadlink link_name
 * Prints the path stored in a symbolic link (readlink()). */
int my_readlink(int argc, char **argv);

/* mychmod mode file
 * Sets the permission bits of 'file'; mode is octal, e.g. 640 (chmod()). */
int my_chmod(int argc, char **argv);

/* myumask [mask]
 * Without an argument prints the current mask; with one sets it (umask()) and shows
 * which modes new files and directories will get. Must be called in the shell
 * process itself (like cd), so that the commands started later inherit the mask. */
int my_umask(int argc, char **argv);

/* myunlink file
 * Removes one name of a file from its directory (unlink()). */
int my_unlink(int argc, char **argv);

/* myunlinkdemo [file]
 * open() a new file, unlink() its name, then read the data back through the
 * still-open descriptor: the data lives until the last close(). */
int my_unlink_demo(int argc, char **argv);

#endif
