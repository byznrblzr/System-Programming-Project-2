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

## Mini-shell and redirection (Student 1)

Files: `src/main.c`, `src/shell.c`, `src/redirection.c`, `include/shell.h`, `include/redirection.h`.

### Running commands

The shell prints `minishell> `, reads a line, runs it and prints the prompt again. An empty line is ignored.
`exit` (or Ctrl+D) leaves the shell; `cd [dir]` changes the shell's own working directory (no argument: `$HOME`). External commands are started with `fork()` + `execvp()` and the shell
waits for them with `waitpid()`. Built-ins (`myls`, `mydu`, ...) run in the child after the redirections.
Single or double quotes make one argument: `echo "a   b"` prints `a   b`. Operators inside quotes are plain text.

### Redirection operators

| Operator | Meaning |
|---|---|
| `> file` | stdout to file (create or truncate) |
| `>> file` | append stdout to file |
| `< file` | stdin from file |
| `2> file` | stderr to file |
| `N> file` | descriptor N (e.g. `3>`, `9>`) to file |
| `2>&1`, `N>&M` | descriptor N becomes a copy of descriptor M |

Redirections are applied in the child, before `execvp()`, **from left to right**, so the shell's own
descriptors never change. The spaces around operators are optional (`echo hi>a.txt` works).

```
minishell> echo "two   words" > a.txt
minishell> cat < a.txt
two   words
minishell> ls missing > o1.txt 2>&1        # stdout to o1.txt, then stderr to the same place: o1.txt holds the error
minishell> ls missing 2>&1 > o2.txt        # stderr copies the terminal first, then stdout goes to o2.txt
ls: cannot access 'missing': No such file or directory
minishell> sh -c 'echo hello >&3' 3> f3.txt
```

### Errors (the shell keeps running)

```
minishell> echo hi >
minishell: syntax error: file name expected after '>'
minishell> echo "abc
minishell: syntax error: unterminated quote
minishell> cat < nofile
nofile: No such file or directory
minishell> nosuchcommand
nosuchcommand: No such file or directory
```

If `open()` or `dup2()` fails, the child exits with status 1; if the command is not found it exits with 127, and with 126 if it exists but cannot be executed (e.g. permission denied).

### Tests and experiment E1

```
make test                    # runs tests/test_suite.sh (scenarios 1-5 plus extras), PASS/FAIL per scenario
tests/e1_redirection.sh      # experiment E1: stdout/stderr targets for six redirection orders, minishell vs bash
```

The report section is in `doc/Student1_Report_Section.md`.

### Known limitations

* Not implemented (outside the assignment's core scope): pipes, background jobs, variable expansion, backslash escapes, here-documents, `>&` without a number.
* A command made only of redirections (`> f`) does nothing (bash would create `f`).
* Limits: 63 arguments, 16 redirections, descriptors up to 1023, input lines up to 1023 characters (a longer line is rejected with an error and the shell continues).
* The child's exit status is not displayed; Ctrl+C ends the shell (no signal handling).

## File and link operations (Student 3)

Files: `src/file_ops.c`, `include/file_ops.h`. Each command is a built-in with the signature
`int my_xxx(int argc, char **argv)` and exit status 0 = ok, 1 = the operation failed, 2 = usage error.

| Command | System call | What it does |
|---|---|---|
| `mylink source target` | `link()` | new hard link: a second name for the same inode (prints inode and link count) |
| `mysymlink target link_name` | `symlink()` | symbolic link storing the path `target` (warns if the target does not exist) |
| `myreadlink link_name` | `readlink()` | prints the path stored in the link |
| `mychmod mode file` | `chmod()` | sets the permission bits; `mode` is octal (`640`, `0755`) |
| `myumask [mask]` | `umask()` | no argument: prints the mask; with an argument: sets it and shows the resulting file/directory modes |
| `myunlink file` | `unlink()` | removes one name; the data is freed only when no name and no open descriptor is left |
| `myunlinkdemo [file]` | `open()`, `unlink()`, `fstat()`, `read()`, `close()` | shows that an unlinked file stays readable through an open descriptor |

```
minishell> mylink a.txt b.txt
hard link 'b.txt' -> 'a.txt' (inode 12345, link count now 2)
minishell> mysymlink a.txt s
symbolic link 's' -> 'a.txt'
minishell> myreadlink s
a.txt
minishell> mychmod 640 a.txt
mode of 'a.txt' changed from 0644 to 0640
minishell> myumask 077
umask changed from 0022 to 0077
new file      (requested 0666) -> 0600
new directory (requested 0777) -> 0700
minishell> myunlinkdemo
1. open("unlink_demo.tmp") -> fd 3, wrote 28 bytes (inode 12356, link count 1)
2. unlink("unlink_demo.tmp") succeeded
3. lstat("unlink_demo.tmp") -> No such file or directory: the name is no longer in the directory
4. fstat(fd) -> inode 12356, link count 0, size 28: the file itself still exists
5. read(fd) -> "data written before unlink()": the data is still readable
6. close(fd): last reference gone, the kernel now frees the inode and its data
RESULT: PASS
```

`myumask` runs in the shell process itself (like `cd`), because a mask set in a forked child would be
lost; commands started afterwards inherit it. The other commands run in the child like `myls`/`mydu`,
so their output can be redirected.

### Known limitations

* `myumask` output cannot be redirected (it runs in the shell process, not in a child).
* `mychmod` accepts only octal modes (no `u+x` style); `mychmod` and `mysymlink` follow symbolic links when they report on the target.
* `myunlink` does not remove directories (`unlink()` fails with `EISDIR`; `rmdir()` would be needed).

## I/O buffering benchmark (Student 3): `mycat_bench`

Files: `src/bench.c`, `include/bench.h`, driver `tests/bench_main.c`, experiment `tests/exp_copy_bench.py`.

| Method | Implementation |
|---|---|
| A | `read(fd, &c, 1)` / `write(fd, &c, 1)` |
| B | `read()` / `write()` with a buffer (128 B, 1 KiB, 8 KiB, 64 KiB) |
| C | `fgetc()` / `fputc()` (the value is kept in an `int`) |
| D | `fread()` / `fwrite()` with the same buffer sizes |

```
minishell> mycat_bench big.bin out          # all 10 copies -> out.A, out.B128 ... out.D65536, each verified
source 'big.bin': 20971520 bytes (20.00 MiB)
method description              buffer  target                       result
A      read/write, 1 byte            1  out.A                        OK, identical
B      read/write, buffer          128  out.B128                     OK, identical
...
10 of 10 copies identical to the source
minishell> mycat_bench -m B -b 8K big.bin one.bin   # exactly one copy (for timing)
```

Short reads/writes and errors are handled; stdio write errors are checked before `fclose()`. An old target is
deleted and created again; the source cannot be used as the target.

Experiment E4 (20 MiB random file, 1 warm-up + 3 runs per configuration, results in `doc/data/e4_*`):

```
python3 tests/exp_copy_bench.py              # measure, write CSV/Markdown tables (and charts if matplotlib is installed)
python3 tests/exp_copy_bench.py --plot-only  # only draw fig_e4_*.png from doc/data/e4_copy.csv
make benchtool                               # stand-alone copy program, for manual timing:
/usr/bin/time -f '%e s real, %U s user, %S s sys' ./benchtool -m B -b 8K big.bin out.bin
```

The report section is in `doc/Student3_Report_Section.md`.

### Known limitations

* Measured with a warm page cache and without `fsync()`; the disk itself is not measured.
* `-b` accepts at most 16 MiB; the full run (without `-m`) always uses the four buffer sizes of the assignment.
