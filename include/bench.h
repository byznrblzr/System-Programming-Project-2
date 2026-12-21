#ifndef BENCH_H
#define BENCH_H

/* mycat_bench - copy a file with four I/O methods (experiment E4).
 *
 *   mycat_bench source target
 *       Runs every method (A, B and D with 128 B, 1 KiB, 8 KiB and 64 KiB buffers, C)
 *       into the separate files target.A, target.B128, ..., target.D65536 and checks
 *       that each copy has the same size and content as the source.
 *
 *   mycat_bench -m A|B|C|D [-b size] source target
 *       Makes exactly one copy into 'target', for timing with /usr/bin/time.
 *       -b is the buffer size in bytes (a K suffix means KiB) and is needed for B and D.
 *
 * Methods: A = read()/write() one byte at a time   B = read()/write() with a buffer
 *          C = fgetc()/fputc()                      D = fread()/fwrite() with a buffer
 * A target left over from an earlier run is deleted and created again.
 * Return: 0 = ok (and all copies identical), 1 = error or a copy differs, 2 = usage error. */
int my_cat_bench(int argc, char **argv);

#endif
