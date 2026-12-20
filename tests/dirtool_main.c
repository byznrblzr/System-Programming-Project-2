/* Test/benchmark driver for the directory module.
 *   dirtool myls [options] [dir ...]
 *   dirtool mydu [-n] [dir]
 * It calls exactly the same my_ls()/my_du() the shell uses, but without the
 * shell, so exit codes can be checked and timings do not include the shell's
 * start-up.  Built by the tests/ scripts into a temporary directory; not part of the
 * minishell executable. */
#include <stdio.h>
#include <string.h>
#include "dir_manager.h"

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "myls") == 0)
        return my_ls(argc - 1, argv + 1);
    if (argc >= 2 && strcmp(argv[1], "mydu") == 0)
        return my_du(argc - 1, argv + 1);
    fprintf(stderr, "usage: %s (myls|mydu) [args...]\n", argv[0]);
    return 2;
}
