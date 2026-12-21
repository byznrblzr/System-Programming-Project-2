/* Driver for experiment E4:
 *   benchtool [-m A|B|C|D] [-b size] source target
 * It calls exactly the same my_cat_bench() the shell uses, but without the shell,
 * so the time measured for one copy does not include starting the shell or
 * reading the command line. Built by tests/exp_copy_bench.py into a temporary
 * directory; not part of the minishell executable. */
#include "bench.h"

int main(int argc, char **argv)
{
    return my_cat_bench(argc, argv);
}
