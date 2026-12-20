#ifndef DIR_MANAGER_H
#define DIR_MANAGER_H

/* Built-in commands of the directory / inode module. argv is main()-style.
 * Return: 0 = ok, 1 = errors were reported (output still printed), 2 = usage error. */

/* myls [-F] [-a] [directory ...]
 * -F appends '/' (directory), '@' (symlink), '*' (executable file); -a shows dot-files. */
int my_ls(int argc, char **argv);

/* mydu [-n] [directory]
 * Total logical size (st_size) of the regular files in a tree.
 * -n turns hard-link tracking off. */
int my_du(int argc, char **argv);

#endif
