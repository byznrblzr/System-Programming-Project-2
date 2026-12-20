# Student 1 – Mini-shell and Redirection (`shell.c`, `redirection.c`)

*Report section covering RQ1 and H4. The numbers in Table 1.1 were produced by `tests/e1_redirection.sh`; the correctness checks by `tests/test_suite.sh`.*

## 1. Module overview

| Item | Description |
|---|---|
| Files | `src/main.c`, `src/shell.c`, `include/shell.h`, `src/redirection.c`, `include/redirection.h` |
| Interactive loop | Prints `minishell> `, reads a line with `fgets()`, parses it, runs it. An empty line only prints a new prompt. `exit` or Ctrl+D ends the shell. |
| Arguments | Split on whitespace; text in single or double quotes is one argument (quotes removed). |
| External commands | `fork()` + `execvp()` in the child, `waitpid()` in the parent. |
| Built-ins | `exit` and `cd` (both handled in the parent) and the built-in table of the other modules (run in the child, after the redirections). |

Supported redirection operators:

| Operator | Meaning | `open()` flags |
|---|---|---|
| `> f` | stdout to file, create/truncate | `O_WRONLY \| O_CREAT \| O_TRUNC` |
| `>> f` | stdout appended to file | `O_WRONLY \| O_CREAT \| O_APPEND` |
| `< f` | stdin from file | `O_RDONLY` |
| `2> f` | stderr to file | same as `>` |
| `N> f` | descriptor N (e.g. 3, 9) to file | same as `>` |
| `2>&1` (`N>&M`) | descriptor N becomes a copy of M | no file is opened, `dup2(M, N)` |

## 2. Technical background

* A **file descriptor (fd)** is a small integer that indexes the per-process table of open files. Descriptors 0, 1 and 2 are stdin, stdout and stderr. Programs write their output to fd 1 and their errors to fd 2 and do not know where these lead.
* `fork()` creates a copy of the process; it returns 0 in the child and the child's PID in the parent. `execvp()` replaces the process image with another program and returns only on failure. `waitpid()` lets the parent wait for the child. The descriptor table survives `execvp()`.
* `open()` returns the lowest free descriptor. `dup2(old, new)` makes `new` refer to the same open file as `old`. `close()` releases a descriptor.
* A redirection is therefore: open the file, `dup2()` it onto the wanted descriptor, `close()` the temporary descriptor. The operator `2>&1` needs no `open()`; it is `dup2(1, 2)`, i.e. "fd 2 becomes a copy of whatever fd 1 refers to *at this moment*".

## 3. Architecture and data flow

    shell_run -> tokenize -> parse_line (+ redir_classify) -> run_command
                                                               |- fork()
                                                               |- child:  apply_redirections -> built-in or execvp
                                                               `- parent: waitpid

* `tokenize()` turns the line into tokens and marks unquoted redirection operators.
* `parse_line()` puts normal tokens into `cmd.argv` and operators into an ordered list `cmd.redirs`. For an operator that needs a file, the next token is taken as the file name.
* `redir_classify()` (in `redirection.c`) recognises the operator text and fills a `redir_t` record (kind, fd, `open()` flags, path, source fd).
* `apply_redirections()` applies the list in order, left to right, in the child.

## 4. Design decisions

**Redirection in the child, before `execvp()`.** `dup2()` changes the descriptor table of the calling process. If the shell did it, its own prompt would end up in the file and it could not be undone easily. In the child only the copy is changed; after `waitpid()` the shell's descriptors are exactly as before (test 1 and the manual checks show the next prompt on the terminal).

**Ordered list instead of one variable per stream.** A command may contain several redirections (`> out 2>&1`) and their *order* is the subject of RQ1. The list preserves the order and `apply_redirections()` walks it from left to right.

**Own tokenizer instead of `strtok()`.** `strtok()` cuts only at delimiters. It cannot keep `"a   b"` as one argument and it treats `hi>out.txt` as one word. The tokenizer (a) toggles a quoting state, (b) ends a word at `<` or `>` even without spaces, (c) joins digits that touch an operator into one operator (`2>`), but only if they are unquoted and directly attached (`echo 2 > f` writes "2" into the file, `echo 2> f` redirects stderr). An operator inside quotes (`echo ">"`) is plain text because its token is not marked as an operator.

**Syntax errors never stop the shell.** A missing file name (`echo hi >`), two operators in a row, an unterminated quote or an unsupported operator (`>&` without a number) print a message on stderr and the loop continues.

**Resource handling.** The temporary descriptor returned by `open()` is closed after `dup2()`. If `open()` already returned the wanted number (possible for `3> f` when fd 3 is free) `dup2()` and `close()` are skipped, otherwise `close()` would destroy the redirection. The module uses fixed-size buffers only (no `malloc()`), so there is nothing to free; the token text lives in a buffer of `2*MAX_LINE+1` bytes (every input character yields at most one output character plus one terminator per token).

**Errors and exit codes.** If `open()` or `dup2()` fails, the message names the file (`perror`), the child ends with `_exit(1)` and the shell goes on. If `execvp()` fails (command not found, permission denied) the child prints `perror(argv[0])` and ends with `_exit(127)` if the command was not found (`ENOENT`) and `_exit(126)` otherwise (found but not executable, e.g. permission denied). `_exit()` is used instead of `exit()` so that the child does not flush a copy of the parent's stdio buffers.

**`exit` is handled in the parent.** If `exit` were run in a forked child, only the child would end and the shell would keep running. `exit` therefore breaks the shell's own loop without `fork()`. `cd` follows the same rule: `chdir()` changes the calling process's working directory, so in a child it would be lost; it is executed in the shell itself (`chdir()`; errors are reported with `strerror()` and the shell goes on).

## 5. Experiment E1 – order of redirections (RQ1, H4)

**Research question RQ1:** How does the order in which redirection operators are applied affect the targets of stdout and stderr?
**Hypothesis H4:** `command > file 2>&1` and `command 2>&1 > file` send the output to different targets; the result depends on applying the redirections from left to right.

**Method.** The test command writes one line to each stream: `sh -c 'echo OUT; echo ERR >&2'` (`OUT` on stdout, `ERR` on stderr). `tests/e1_redirection.sh` appends six redirection variants to it, runs each in `minishell` and, as a reference, in `bash`, each in a fresh `mktemp` directory, and records where `OUT` and `ERR` ended up (terminal, `out.txt` or `err.txt`) and the contents of `out.txt`.

* **Independent variable:** the redirection operators after the command and their order.
* **Recorded outcome:** stdout target, stderr target, file contents.
* **Held constant:** the test command, the shell binary, an empty working directory, the same machine.

**Environment:** Ubuntu 26.04.1 LTS, Linux 7.0.0-48-generic (aarch64), virtual machine with 4 virtual CPUs on a MacBook host, ext4 file system (LVM volume), gcc 15.2.0. The CPU model name is not reported by the virtual machine.

**Table 1.1 – E1 results (stdout/stderr target for each redirection).**

| Redirections after the command | stdout | stderr | `out.txt` | minishell = bash |
|---|---|---|---|---|
| `> out.txt` | out.txt | terminal | `OUT` | PASS |
| `2> out.txt` | terminal | out.txt | `ERR` | PASS |
| `> out.txt 2>&1` | out.txt | out.txt | `OUT ERR` | PASS |
| `2>&1 > out.txt` | out.txt | **terminal** | `OUT` | PASS |
| `2>&1` | terminal | terminal | (no file) | PASS |
| `> out.txt 2> err.txt` | out.txt | err.txt | `OUT` | PASS |

**Table 1.2 – Descriptor states for the two decisive cases** (derived from the semantics of `dup2()`; consistent with Table 1.1).

| Step | `> out.txt 2>&1`: fd 1 / fd 2 | `2>&1 > out.txt`: fd 1 / fd 2 |
|---|---|---|
| start | terminal / terminal | terminal / terminal |
| first operator | `> out.txt`: **out.txt** / terminal | `2>&1`: terminal / **terminal** |
| second operator | `2>&1`: out.txt / **out.txt** | `> out.txt`: **out.txt** / terminal |

**Discussion.** H4 is **supported**. Rows 3 and 4 of Table 1.1 use the same two operators and differ only in order, yet stderr goes to the file in one case and stays on the terminal in the other. The cause is that `2>&1` copies the target of fd 1 *at the moment it is applied*; it does not make fd 2 follow fd 1 later. In the first command fd 1 already points to `out.txt`, in the second it still points to the terminal (Table 1.2). In row 3 the file holds `OUT` before `ERR` because both descriptors share one open file description and therefore one file offset. All six rows were identical in `bash`, which supports the correctness of the implementation. No result contradicted the hypothesis.

*Limitations of E1:* one command and one environment; the outcome is deterministic (no timing is involved), so repeated measurements are not needed, and re-running the script reproduces the table; only regular files and the terminal were used as targets, pipes were not tested.

**Descriptor numbers above 2.** Scenario 5 of the test suite runs `sh -c 'echo to-fd3 >&3' 3> f3.txt` and the same with fd 9; the text appears in the files, i.e. `N>` works for arbitrary descriptors. A listing of `/proc/self/fd` with `3> f` shows fd 3 pointing to the file and no extra descriptor left open by the shell.

## 6. Verification

`tests/test_suite.sh` runs in a `mktemp` directory, needs no root and prints PASS/FAIL per scenario. The scenarios of this module: (1) external command and waiting for the child, (2) `>` and `>>`, (3) `<`, (4a/4b) both `2>&1` orders, (5) `3>` and `9>`, plus two extra checks (errors do not stop the shell; quoted argument). All 8 pass. The same redirection scenarios were also compared by hand against `bash`.

## 7. Limitations

* Not implemented (outside the mandatory scope): pipes, background execution, variable expansion, backslash escapes, here-documents (`<<`), `>&` without a number, `<&`.
* A command consisting only of redirections (`> f`) does nothing; `bash` would create the file.
* Limits: 63 arguments, 16 redirections, descriptor numbers up to 1023, input lines up to 1023 characters (a longer line is rejected with an error message; the rest of it is discarded so it is not executed as a second command).
* The exit status of the child is not evaluated or displayed. Signals are not handled (Ctrl+C ends the shell).
* The tokenizer is hand-written and covers the cases of the assignment; it is not a complete POSIX shell grammar.
