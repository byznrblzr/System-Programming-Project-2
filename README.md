# System Programming – Term Project 2: Mini-Shell and File System Analysis Tool

Sakarya University, Software Engineering – 2026-2027 Fall.

## Build and run

```
make            # builds ./minishell with -Wall -Wextra -Wpedantic
make clean
./minishell
```

Tests (no root needed, work in a temporary directory):

```
tests/test_dir_manager.sh        # myls / mydu: 41 PASS/FAIL checks incl. ASan and Valgrind
python3 tests/exp_dir_analysis.py   # experiments E2/E3 -> doc/data/*.csv and charts
```

## Directory and inode analysis (Student 2): `myls`, `mydu`

Both are built-ins of the shell (`int my_ls(int argc, char **argv)`, `int my_du(int argc, char **argv)`
in `src/dir_manager.c`). They run in the forked child after redirections are applied,
so their output can be redirected.

### `myls [-F] [-a] [directory ...]`

| Flag | Meaning |
|---|---|
| `-F` | append `/` to directories, `@` to symbolic links, `*` to executable regular files (type from `lstat()`) |
| `-a` | also list names starting with `.` (`.` and `..` are never listed) |

Names are sorted bytewise (`strcmp`, like the `C` locale). Default directory: `.`.

```
minishell> myls -F tests
dirtool_main.c
exp_dir_analysis.py
expected/
test_dir_manager.sh*
test_suite.sh
testdata/
minishell> myls -F > listing.txt
```

### `mydu [-n] [directory]`

Prints the total *logical* size (sum of `st_size` of regular files) in bytes and KiB/MiB/GiB, and the
number of files, directories, symbolic links, skipped hard-link names and errors.
Hard links are detected with `(st_dev, st_ino)`; `-n` switches this off, so a file with several names
is counted once per name (used for experiment E3).

```
minishell> mydu project
Directory               : project
Hard-link tracking      : ON
Total size              : 3010 bytes (2.94 KiB)
Regular files counted   : 3
Directories             : 4
Symbolic links          : 3 (not followed)
Other file types        : 0
Hard-link names skipped : 2 (3000 bytes not double counted)
Repeated directories    : 0
Errors                  : 0
```

Exit status of both: 0 = ok, 1 = errors were reported but output was produced, 2 = usage error.

### Known limitations

* `mydu` reports logical size, not disk usage (`st_blocks`); symbolic links count 0 bytes and are not followed.
* Paths longer than `PATH_MAX` produce `ENAMETOOLONG` errors (reported, traversal continues).
* Directory depth increases `mydu` time (full paths are passed to `lstat()`); see `doc/Student2_Report_Section.md`.

<!-- Student 1 (shell / redirection) and Student 3 (file operations / benchmark) sections go below. -->
