# Student 2 – Directory and Inode Analysis (`myls`, `mydu`)

*Report section covering RQ2 and RQ3 / H3. All numbers below were produced by `tests/exp_dir_analysis.py`; raw data are in `doc/data/*.csv`. Re-run the script on the demonstration machine and update the tables if the hardware differs from the one stated in 5.1.*

## 1. Module overview

| Item | Description |
|---|---|
| Files | `include/dir_manager.h`, `src/dir_manager.c` |
| Built-ins | `int my_ls(int argc, char **argv)` and `int my_du(int argc, char **argv)`, registered in the shell's built-in table (`src/shell.c`) |
| `myls [-F] [-a] [dir ...]` | Sorted listing. `-F` appends `/` (directory), `@` (symbolic link), `*` (executable regular file). `-a` also shows dot-files. |
| `mydu [-n] [dir]` | Total logical size (`st_size`) of the regular files in a tree, in bytes and KiB/MiB/GiB, plus counts of files, directories, symbolic links, skipped hard-link names and errors. `-n` disables hard-link tracking. |
| Return value | 0 = success, 1 = at least one error was reported (output is still printed), 2 = usage error |

## 2. Design decisions

**Type detection with `lstat()`.** `stat()` follows links, so a symbolic link to a directory would be printed as `name/` and a dangling link would fail. `lstat()` describes the link itself, which is what `@` requires and what keeps `mydu` from entering `loop -> .`. Test `symlink to a directory is '@'` fails if `lstat()` is replaced by `stat()` (checked as a mutation test).

**Ordering and name ownership in `myls`.** `readdir()` returns a pointer into a buffer owned by the `DIR` stream that the next call overwrites, so each name is copied with `strdup()` into a growing `char **` array (doubling `realloc`). The directory stream is closed *before* sorting and before the `lstat()` calls. Names are sorted with `qsort()`/`strcmp()`, i.e. bytewise (the "C" locale): uppercase before lowercase, `.hidden` before `a`. Every name and the array are released with `free()` on every path, including out-of-memory.

**Bounded number of open `DIR*` streams in `mydu`.** The traversal is iterative, not recursive. A heap-allocated stack holds the paths of directories still to be visited; `du_scan()` opens one directory, reads all its entries, **closes the stream**, and only then does the main loop pop the next path. At most one `DIR*` is open at any time, independent of the depth. This is tested by running a depth-300 tree under `ulimit -n 16` (a recursive version that keeps each stream open fails with `EMFILE`). A stack (LIFO) was chosen instead of a queue because it keeps the number of pending paths small in deep trees.

**Inode tracking.** `(st_dev, st_ino)` identifies a file system object; `st_ino` alone is not unique across file systems. Regular files are inserted into a hash set (open addressing, linear probing, load factor ≤ 0.7, doubling growth). If the pair is already in the set the name is another hard link to an already counted file: it is not added to the total but counted in `Hard-link names skipped` together with its size. Directories are kept in a second set when they are pushed on the stack; a directory that is reached a second time (cycle, bind mount) is skipped. All regular files are inserted, not only those with `st_nlink > 1`, so the module does not depend on a file system reporting `st_nlink` correctly. The cost is memory proportional to the number of regular files.

**Symbolic links.** Never followed (the default required by the assignment). They are counted in `Symbolic links` and contribute 0 bytes, because `mydu` sums regular files only. `loop -> .` and dangling links are therefore harmless. A symbolic link given as the *operand* itself is also not followed.

**Logical size.** The total is the sum of `st_size`. It is not the disk space allocated (`st_blocks`): a sparse file counts its full logical length, and a 1-byte file occupies a whole block on disk. Directory entries themselves (`st_size` of a directory) are not included.

**Error handling.** `opendir()`, `readdir()` (`errno` is cleared before each call), `lstat()` and `malloc()` failures are reported on stderr with the failing path and `strerror()`, e.g. `mydu: cannot open directory 'x/locked': Permission denied`. The error is counted, the traversal continues, and the final line shows `Errors : n`. Only out-of-memory aborts the scan (it still frees everything and prints what it has).

**Built-ins run in the child.** `run_builtin()` is called in the forked child after the redirections have been applied, so `myls -F dir > out.txt` works through Student 1's `dup2()` code and the shell's own descriptors are never modified. The child calls `fflush(stdout)` before `_exit()`, because `_exit()` does not flush stdio buffers.

**Option parsing.** Done by hand instead of `getopt()` so that no global state (`optind`) has to be reset when the built-in is called repeatedly.

## 3. Verification (summary)

`tests/test_dir_manager.sh` creates its trees in a `mktemp` directory, needs no root, and prints PASS/FAIL per scenario. 41 checks, all passing on the development machine; the main groups are: classification of regular file / directory / symbolic link (to file, to directory, dangling) / executable (expected output in `tests/expected/`), sorting of 3000 names against `LC_ALL=C sort`, `mydu` on a tree with nested directories and hard links (3010 B tracked, 6010 B untracked) cross-checked against an independent `find -printf '%D:%i %s' | sort -u` oracle, symlink cycle termination, missing/unreadable paths (message and exit status, traversal continues), 4500 names for 1500 inodes (forces the hash set to grow), the descriptor bound, redirection of built-in output, and AddressSanitizer + UBSan + LeakSanitizer + Valgrind runs (no leak, no invalid access, no leaked descriptor). Two deliberate faults were injected to check that the tests can fail: replacing `lstat()` by `stat()` made several `myls`/`mydu` checks fail, and disabling duplicate detection made the tracked-total checks fail.

## 4. Experiments

### 4.1 Experimental conditions (common to E2 and E3)

* **Environment:** Linux 6.18 (x86-64 virtual machine / container), Intel Xeon @ 2.30 GHz, 2 vCPUs, ext4 file system on a virtual disk, gcc 13.3.0, the experiment driver was built with `-O2 -Wall -Wextra -Wpedantic` (the project Makefile uses no `-O` level). (Replace with the demonstration machine if you re-run.)
* **Program measured:** the same `my_du()` as in the shell, called through the small driver `tests/dirtool_main.c` (`dirtool mydu <tree>`), so that the shell's start-up and prompt are not part of the measurement. The measurement therefore includes process creation and `exec` of `dirtool`; this constant was not measured separately.
* **Timing:** `os.wait4()` in the experiment script returns the child's *real* time (measured around `posix_spawn`+wait) and its *user* and *system* CPU time. No timing code is in the C program. Each configuration: 1 warm-up run (discarded) + **7 measured runs**; the tables give the mean and the standard deviation.
* **Cache state:** warm. All trees had just been created, so directory and inode metadata were in the kernel's dentry/inode caches; disk I/O is **not** measured. Cold-cache behaviour will be very different and was not studied.
* **Held constant:** hardware, file system, binary, file size (100 B for E2, 4096 B for E3), stdout/stderr discarded. Correctness of every run (file count, directory count, total bytes, 0 errors) was verified against the value known from how the tree was built.

### 4.2 E2 – Traversal behaviour (RQ2)

**Independent variables:** (a) number of files with a fixed tree shape (3 levels, fan-out 10, 1111 directories); (b) directory depth with a fixed 10 000 files (one chain of nested directories, files spread evenly over the levels). **Outcome:** real / user / system time, number of files and directories, number of errors.

**Table 1 – E2a: increasing number of files (1111 directories, depth 3).**

| Files | Real mean (ms) | sd (ms) | User (ms) | System (ms) | Real per file (µs) | Dirs found | Errors | Correct |
|---:|---:|---:|---:|---:|---:|---:|---:|:--:|
| 1 000 | 5.1 | 0.7 | 0.6 | 4.0 | 5.07 | 1111 | 0 | yes |
| 5 000 | 7.4 | 0.5 | 0.5 | 6.6 | 1.48 | 1111 | 0 | yes |
| 10 000 | 13.3 | 0.6 | 1.1 | 11.8 | 1.33 | 1111 | 0 | yes |
| 50 000 | 58.4 | 1.4 | 6.4 | 51.5 | 1.17 | 1111 | 0 | yes |
| 100 000 | 112.2 | 3.1 | 17.2 | 94.6 | 1.12 | 1111 | 0 | yes |

**Table 2 – E2b: increasing depth (10 000 files in total).**

| Depth (levels) | Real mean (ms) | sd (ms) | User (ms) | System (ms) | Real per file (µs) | Errors | Correct |
|---:|---:|---:|---:|---:|---:|---:|:--:|
| 1 | 13.2 | 2.0 | 2.1 | 10.6 | 1.32 | 0 | yes |
| 10 | 13.6 | 2.4 | 1.8 | 11.2 | 1.36 | 0 | yes |
| 50 | 14.9 | 0.7 | 1.1 | 13.3 | 1.49 | 0 | yes |
| 100 | 20.8 | 0.3 | 1.7 | 18.4 | 2.08 | 0 | yes |
| 250 | 43.6 | 2.2 | 2.8 | 39.9 | 4.36 | 0 | yes |
| 500 | 84.0 | 5.1 | 3.8 | 78.6 | 8.40 | 0 | yes |
| 1 000 | 174.4 | 7.1 | 4.5 | 165.7 | 17.44 | 0 | yes |

*(User + system can differ slightly from real time because of process start-up and rounding of the kernel's CPU accounting.)*

![Figure 1](data/fig_e2_files.png)

**Figure 1 – E2a: `mydu` time against the number of files (log-log axes; mean ± sd of 7 runs).**

![Figure 2](data/fig_e2_depth.png)

**Figure 2 – E2b: `mydu` time against directory depth for 10 000 files (mean ± sd of 7 runs).**

**Interpretation.**

* *Number of files (Table 1, Figure 1).* From 5 000 to 100 000 files the time grows from 7.4 ms to 112.2 ms, i.e. 20× the files for 15× the time; the cost per file settles at about 1.1–1.5 µs. The growth is therefore close to linear. The 1 000-file row has a high per-file value (5.07 µs) because the fixed cost — process start-up and visiting 1111 directories (`opendir`/`getdents`/`closedir`) — is spread over only 1 000 files. About 84 % of the time at 100 000 files is *system* time (94.6 of 112.2 ms): the work is dominated by one `lstat()` per entry and the `getdents` calls, not by the user-space hash set or the loop.
* *Depth (Table 2, Figure 2).* With the same 10 000 files the time is flat up to depth ≈ 50 (13–15 ms) and then rises: 20.8 ms at depth 100, 84.0 ms at 500 and 174.4 ms at 1000 — 13× the depth-1 time. Almost all of the increase is system time (165.7 of 174.4 ms at depth 1000); user time hardly changes (4.5 ms). Cause: `mydu` passes the full path (`d/d/d/…/f`) to `lstat()`, and the kernel must resolve every path component on each call. The mean file sits at depth/2, so the per-file cost should grow roughly linearly with depth. Checking this against the table: the extra cost per file over the depth-1 value, divided by the average number of extra components, is (17.44 − 1.32) µs / 500 ≈ 32 ns at depth 1000 and (8.40 − 1.32) µs / 250 ≈ 28 ns at depth 500. The two estimates agree, so a cost linear in the path length is consistent with the data (this is an inference from the timings; the kernel path walk itself was not profiled). Number of errors was 0 in every configuration.
* GNU `du` (reference column `du_ref_ms` in the CSV) stays near 10–20 ms at all depths because it uses descriptors relative to the open directory (`fstatat`/`openat`) instead of full paths. This avoids the depth penalty but needs system calls beyond the course scope (`stat()`/`lstat()`/`opendir()`), so it was not used. Passing long paths to `lstat()` also means a tree deeper than `PATH_MAX` (4096 bytes) would give `ENAMETOOLONG` errors, which `mydu` reports and counts rather than crashing; this case was not tested.

### 4.3 E3 – Inode effect (RQ3, H3)

**Independent variable:** hard-link tracking ON (default) or OFF (`mydu -n`), at different amounts of hard linking. **Outcome:** computed total against the *expected correct total* (every inode counted once = number of files × 4096 B; verified independently with `find -printf '%D:%i %s\n' | sort -u`). 10 000 files of 4096 B in `orig/`; E3a adds *k* extra names per file in directories `link1…linkk`; E3b gives only a fraction of the files one extra name.

**Table 3 – E3a: extra hard-link names per file (all 10 000 files linked).**

| Extra names per file | Names in tree | Expected correct (B) | Tracking ON (B) | Tracking OFF (B) | Deviation OFF (B) | Deviation OFF (%) | Time ON (ms) | Time OFF (ms) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 10 000 | 40 960 000 | 40 960 000 | 40 960 000 | 0 | 0 | 12.1 | 10.3 |
| 1 | 20 000 | 40 960 000 | 40 960 000 | 81 920 000 | 40 960 000 | +100 | 20.6 | 18.7 |
| 2 | 30 000 | 40 960 000 | 40 960 000 | 122 880 000 | 81 920 000 | +200 | 36.3 | 26.5 |
| 4 | 50 000 | 40 960 000 | 40 960 000 | 204 800 000 | 163 840 000 | +400 | 39.3 | 36.0 |
| 8 | 90 000 | 40 960 000 | 40 960 000 | 368 640 000 | 327 680 000 | +800 | 98.0 | 89.1 |

**Table 4 – E3b: fraction of files that have one extra name.**

| Linked fraction | Names in tree | Expected correct (B) | Tracking ON (B) | Tracking OFF (B) | Deviation OFF (%) |
|---:|---:|---:|---:|---:|---:|
| 0 | 10 000 | 40 960 000 | 40 960 000 | 40 960 000 | 0 |
| 0.10 | 11 000 | 40 960 000 | 40 960 000 | 45 056 000 | +10 |
| 0.25 | 12 500 | 40 960 000 | 40 960 000 | 51 200 000 | +25 |
| 0.50 | 15 000 | 40 960 000 | 40 960 000 | 61 440 000 | +50 |
| 1.00 | 20 000 | 40 960 000 | 40 960 000 | 81 920 000 | +100 |

![Figure 3](data/fig_e3_inode.png)

**Figure 3 – E3a: total computed by `mydu` with and without hard-link tracking (10 000 files of 4 KiB; label = deviation of the OFF value from the expected total).**

**Interpretation.** With tracking ON the result equals the expected value and the independent oracle in all 10 configurations. With tracking OFF the error is exactly `k × 100 %` (Table 3) or `fraction × 100 %` (Table 4): every extra name adds one more copy of the file's `st_size`. There is no randomness in this deviation; it is determined by the link structure. **H3 is supported**, and quantitatively: the inflation equals (number of names − number of inodes) × file size. In practice the deviation is the same percentage whatever the file size, but its absolute value (e.g. 327 680 000 B ≈ 312 MiB at k = 8) shows why a backup- or quota-style total without inode tracking can be badly wrong. Tracking cost: tracking ON was 9–37 % slower than OFF in the means of Table 3 (e.g. 20.6 vs 18.7 ms, 36.3 vs 26.5 ms), which is the price of one hash-set insertion per regular file; however the standard deviations are comparable in size to several of these differences (sd of the ON runs up to 5 ms at k = 1 and 2, see `e3_inode.csv`), so only the direction, not the exact percentage, should be taken from this experiment.

## 5. Limitations and possible causes of error

* **Warm cache only; one machine.** The numbers are from a virtualized 2-vCPU machine with ext4; absolute values will differ on the demonstration machine and on other file systems. Other scheduling noise on a shared VM may have increased the standard deviations. The depth effect (Section 4.2) is a property of path resolution and should appear everywhere, but its slope will differ.
* **Process start-up is inside every measurement** (a constant), which is why the 1 000-file row of Table 1 does not scale linearly.
* **Logical vs. physical size:** `mydu` reports `st_size`. Sparse files, block rounding, and directories' own sizes are not reflected; they were not measured.
* **Single device in the tests.** The `(st_dev, st_ino)` pair is implemented and `st_dev` takes part in the hash and the comparison, but no test used a tree spanning two file systems (this would need a second mount, which a non-root test must not create).
* **Only warm, sequential traversal** was implemented; the order of files is the one returned by `readdir()`, which is not sorted and differs between file systems (it does not influence the totals).
* **Out-of-memory handling** is implemented (everything is freed and the partial result is printed) but not exercised by an automated test.
* The assignment's hypotheses H1, H2, H4 and RQ1/RQ4 belong to the other team members and are not discussed here.
