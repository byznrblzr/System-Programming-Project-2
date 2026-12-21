---
title: "Term Project 2 – Mini-shell, Directory/Inode Analysis and I/O Benchmark"
# Build (in doc/):  pandoc Project_Report.md -o Project_Report.pdf --pdf-engine=xelatex
mainfont: "DejaVu Serif"
monofont: "DejaVu Sans Mono"
monofontoptions: "Scale=0.8"
fontsize: 10pt
papersize: letter
geometry: margin=0.9in
header-includes:
  - \usepackage{etoolbox}
  - \AtBeginEnvironment{longtable}{\scriptsize}
  - \setlength{\parskip}{3pt}
  - \usepackage{titlesec}
  - \titlespacing*{\section}{0pt}{8pt}{2pt}
  - \titlespacing*{\subsection}{0pt}{6pt}{2pt}
  - \usepackage{float}
  - \floatplacement{figure}{H}
  - \usepackage{needspace}
---

**System Programming (Fall 2026–2027), Sakarya University, Software Engineering**\
**Team:** Student 1 – Beyza Nur Bulazar (B231202051) (mini-shell, redirection) · Student 2 – Ali Rıza Beyhan (B231202031) (directory and inode analysis) · Student 3 – İsmail Dal (B221202037) (file operations, benchmark)\
**Source:** `SysProg_Project2/` (Makefile, README.md, `tests/test_suite.sh`)

# 1. Problem definition and objective

The project builds a small Unix toolkit on top of POSIX system calls and uses it to answer four research questions with measurements: **RQ1** how the order of redirection operators changes the targets of stdout and stderr; **RQ2** how directory traversal behaves as the number of files and the depth grow; **RQ3** what error appears in a computed total size when hard links are not tracked; **RQ4** how system-call-based and stdio-based copying differ. Hypotheses: **H1** one-byte `read()`/`write()` is slower than buffered `read()`/`write()`; **H2** larger buffers help, but not at a constant rate; **H3** without hard-link tracking the total is inflated; **H4** `cmd > f 2>&1` and `cmd 2>&1 > f` go to different targets. Each hypothesis is judged from the results in Sections 6–7.

# 2. Technical background

* **File descriptors.** A descriptor is an index into the per-process table of open files; 0, 1, 2 are stdin, stdout, stderr. `open()` returns the lowest free number. `dup2(old,new)` makes `new` refer to the same open file as `old`. The table survives `fork()` and `execvp()`.
* **Processes.** `fork()` copies the process (0 in the child), `execvp()` replaces the program, `waitpid()` waits for the child. `_exit()` ends a child without flushing its copy of the stdio buffers.
* **Metadata.** `stat()` follows symbolic links, `lstat()` describes the link itself. A file is identified by `(st_dev, st_ino)`; several directory entries (hard links, `st_nlink`) can name one inode. `unlink()` removes one name; the data are freed when the link count is 0 *and* no descriptor is open.
* **I/O.** `read()`/`write()` are system calls (a switch into the kernel per call, short reads/writes possible). `fgetc()`/`fread()` use a user-space buffer (4096 B in glibc here) and call the kernel only when it is empty/full. `umask()` clears permission bits of newly created files and is inherited by children.

# 3. System architecture and task allocation

    main -> shell_run: prompt -> fgets -> tokenize -> parse_line (+ redir_classify)
         -> run_command: fork()
              child : apply_redirections (open/dup2/close, left to right)
                      -> built-in (myls, mydu, mylink, ..., mycat_bench) or execvp
              parent: waitpid          (exit, cd, myumask run in the parent)

\needspace{9\baselineskip}

**Table 1 – Modules, commands and experiments of each team member.**

| Student | Modules (`src/`, `include/`) | Commands / duty | Experiments |
|--------|--------------|----------------------------------------|----------|
| 1 | `shell.c`, `redirection.c`, `main.c` | prompt loop, tokenizer, `fork`/`execvp`/`waitpid`, `>` `>>` `<` `2>` `N>` `2>&1`, `exit`, `cd` | E1 (RQ1, H4) |
| 2 | `dir_manager.c` | `myls [-F -a]`, `mydu [-n]`, hash-set inode tracking | E2 (RQ2), E3 (RQ3, H3) |
| 3 | `file_ops.c`, `bench.c` | `mylink`, `mysymlink`, `myreadlink`, `mychmod`, `myumask`, `myunlink`, `myunlinkdemo`, `mycat_bench` | E4 (RQ4, H1, H2) |

Joint work: integration (built-in table in `shell.c`), Makefile (`-Wall -Wextra -Wpedantic`, targets `all clean test dist`), README, `tests/test_suite.sh` (23 scenarios, temporary directory, no root, PASS/FAIL), shared test data. The build is warning-free and `make test` passes 23/23.

# 4. Design decisions

**Process model and redirection order (Student 1).** Redirections are applied in the child, after `fork()` and before `execvp()`, so the shell's own descriptors never change. They are stored in an ordered list and applied left to right, because order is the subject of RQ1. `open()` is followed by `dup2()` and `close()` of the temporary descriptor (skipped if `open()` already returned the wanted number). `2>&1` is `dup2(1,2)`. A hand-written tokenizer replaces `strtok()` (quotes, `hi>f` without spaces, `2>` only when the digit touches the operator). Errors never stop the shell; the child ends with `_exit(1)`, or `_exit(127/126)` if `execvp()` fails. `exit` and `cd` must run in the parent: in a child they would only end or change the child.

**Inode tracking and traversal (Student 2).** `lstat()` is used everywhere, so symbolic links are classified (`@`) and never followed (a `loop -> .` link cannot cause a cycle). `myls` prints the names sorted bytewise with `strcmp()` (`qsort`). `mydu` is iterative with an explicit stack and closes each `DIR*` before continuing, so at most one directory stream is open at any depth (tested with `ulimit -n 16` and depth 300). `(st_dev, st_ino)` of every regular file goes into an open-addressing hash set; a second name of a known file is counted as "skipped" and not added. Names from `readdir()` are copied with `strdup()` because the buffer is overwritten by the next call. The total is the logical size (`st_size`), not allocated blocks. Errors are reported with the path and counted; traversal continues.

**Link operations and benchmark (Student 3).** `myumask` runs in the shell process, because a mask set in a child would be lost (same reason as `cd`); later commands inherit it. `readlink()` is called with a growing buffer (it neither terminates nor reports truncation). Modes are parsed strictly in octal. `write_all()`/`read_all()` handle short reads and writes. `myunlinkdemo` creates its file with `O_EXCL`, so it cannot delete user data. In the benchmark every method writes its own freshly created target, source and target must differ, `fgetc()` results are kept in an `int` (a `char` would confuse byte 0xFF with `EOF`), `ferror()` and the return values of `fflush()`/`fclose()` are checked, and no timing code is inside the C program.

**Resource management.** No leaks and no leaked descriptors: Valgrind and AddressSanitizer/UBSan runs of the shell (redirections) and of both library modules were clean.

# 5. Experimental method

**Table 2 – Design of the four experiments.**

| Exp. | Independent variable | Recorded outcome | Held constant |
|--|------------------------|--------------------|------------------------|
| E1 | order of redirection operators (6 variants) | stdout target, stderr target, file contents | test command `sh -c 'echo OUT; echo ERR >&2'`, empty directory |
| E2 | (a) files 1 000–100 000, 1111 dirs; (b) depth 1–1000, 10 000 files | real/user/system time, files, dirs, errors | machine, file system, 100 B files, warm cache |
| E3 | inode tracking on/off; extra names per file *k* = 0–8, fraction linked | computed total vs expected total | 10 000 files of 4096 B |
| E4 | method (A–D) and buffer 128 B–64 KiB | real/user/system time, correctness | one 20 MiB random source, warm cache |

Methods of E4: **A** `read()`/`write()` 1 byte, **B** `read()`/`write()` with buffer *n*, **C** `fgetc()`/`fputc()`, **D** `fread()`/`fwrite()` with buffer *n*. **Measurement commands:** E2/E3 `dirtool mydu <tree>` (`-n` for tracking off); E4 `benchtool -m <A|B|C|D> [-b <size>] source.bin copy.out`, both started by `tests/exp_dir_analysis.py` / `tests/exp_copy_bench.py` with `posix_spawn()`. Times come from `os.wait4()` (user/system `rusage` of the child) and `time.perf_counter()` around `posix_spawn`+wait, the same quantities as `/usr/bin/time -f '%e %U %S'`; they include process start-up, which was not subtracted. The E4 time covers `open()`, all reads and writes, the final `fflush()`/`fclose()` (or `close()`) and process exit, so for the stdio methods writing to the file and flushing the buffer are inside the measurement; the data go to the page cache and are not forced to disk (no `fsync()`). E2/E3 run `my_du()` through the driver `tests/dirtool_main.c`, E4 runs `mycat_bench` through `tests/bench_main.c`, so shell start-up is excluded. E2/E3: 1 warm-up + 7 runs, E4: 1 warm-up + 3 runs; mean and standard deviation (SD) are given. Test data: trees generated by the scripts (files of 100 B for E2, 4096 B for E3, `mktemp` directories) and one 20 MiB random file for E4. Every run was checked for correctness (counts and totals against the known tree; `filecmp` byte by byte for copies). Page cache is warm in all experiments; no disk I/O is measured.

**Table 3 – Experimental environments.** The experiments were run on three different machines, so absolute times of different experiments are not compared with each other.

| Exp. | Operating system / kernel | Hardware | File system | gcc |
|---|------------------------|----------------------|-------------|-------|
| E1 | Ubuntu 26.04.1, Linux 7.0.0-48 (aarch64) | VM, 4 vCPU on a MacBook | ext4 (LVM) | 15.2.0 |
| E2, E3 | Linux 6.18 (x86-64 VM) | Intel Xeon 2.30 GHz, 2 vCPU | ext4 (virtual disk) | 13.3.0, `-O2` |
| E4 | Ubuntu 24.04.4 on WSL2, Linux 6.18.58.1 | AMD Ryzen 7 6800H, 7.4 GiB RAM for WSL2 | ext4 (virtual disk) | 13.3.0, `-O2` |

# 6. Results

## 6.1 E1 – redirection order (RQ1, H4)

All six variants were run in `minishell` and, as a reference, in `bash`; the results were identical.

**Table 4 – E1: where stdout and stderr go.**

| Redirections after the command | stdout | stderr | `out.txt` | = bash |
|---|---|---|---|---|
| `> out.txt` | out.txt | terminal | `OUT` | yes |
| `2> out.txt` | terminal | out.txt | `ERR` | yes |
| `> out.txt 2>&1` | out.txt | out.txt | `OUT ERR` | yes |
| `2>&1 > out.txt` | out.txt | **terminal** | `OUT` | yes |
| `2>&1` | terminal | terminal | (none) | yes |
| `> out.txt 2> err.txt` | out.txt | err.txt | `OUT` | yes |

**Table 5 – Descriptor states (fd 1 / fd 2) of the two decisive cases.**

| Step | `> out.txt 2>&1` | `2>&1 > out.txt` |
|---|---|---|
| start | terminal / terminal | terminal / terminal |
| first operator | out.txt / terminal | terminal / terminal |
| second operator | out.txt / out.txt | out.txt / terminal |

Rows 3 and 4 of Table 4 use the same operators in different order and give different targets. Table 5 shows why: `2>&1` copies where fd 1 points *at that moment*. In row 3 the file holds `OUT` before `ERR` because both descriptors share one open file description and one offset. Scenario 5 of the test suite shows that `3>` and `9>` work as well (`echo x >&3`). The outcome is deterministic, so no repetition was needed.

\needspace{12\baselineskip}

## 6.2 E2 – traversal (RQ2)

**Table 6 – E2a: increasing number of files (1111 directories, 7 runs).**

| Files | Real mean (ms) | SD (ms) | User (ms) | System (ms) | µs per file | Errors |
|---:|---:|---:|---:|---:|---:|---:|
| 1 000 | 5.1 | 0.7 | 0.6 | 4.0 | 5.07 | 0 |
| 5 000 | 7.4 | 0.5 | 0.5 | 6.6 | 1.48 | 0 |
| 10 000 | 13.3 | 0.6 | 1.1 | 11.8 | 1.33 | 0 |
| 50 000 | 58.4 | 1.4 | 6.4 | 51.5 | 1.17 | 0 |
| 100 000 | 112.2 | 3.1 | 17.2 | 94.6 | 1.12 | 0 |

**Table 7 – E2b: increasing depth (10 000 files, 7 runs).**

| Depth | Real mean (ms) | SD (ms) | User (ms) | System (ms) | µs per file | Errors |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 13.2 | 2.0 | 2.1 | 10.6 | 1.32 | 0 |
| 10 | 13.6 | 2.4 | 1.8 | 11.2 | 1.36 | 0 |
| 50 | 14.9 | 0.7 | 1.1 | 13.3 | 1.49 | 0 |
| 100 | 20.8 | 0.3 | 1.7 | 18.4 | 2.08 | 0 |
| 250 | 43.6 | 2.2 | 2.8 | 39.9 | 4.36 | 0 |
| 500 | 84.0 | 5.1 | 3.8 | 78.6 | 8.40 | 0 |
| 1 000 | 174.4 | 7.1 | 4.5 | 165.7 | 17.44 | 0 |

![E2a: mean time of `mydu` against the number of files (log-log axes, mean ± SD of 7 runs).](data/fig_e2_files.png){width=62%}

![E2b: mean time of `mydu` against directory depth for 10 000 files (mean ± SD of 7 runs).](data/fig_e2_depth.png){width=62%}

**Figure 1 / Table 6:** 20 times more files (5 000 → 100 000) cost 15 times more time, and the cost per file settles at 1.1–1.5 µs, so growth is close to linear. The 1 000-file row is higher per file because start-up and the 1111 directories are a fixed cost. At 100 000 files 84 % of the time is system time (94.6 of 112.2 ms): one `lstat()` per entry and `getdents` dominate, not the user-space hash set. **Figure 2 / Table 7:** time is flat up to depth ≈ 50 and then rises to 174.4 ms at depth 1000, 13 times the depth-1 value, almost all of it system time (165.7 ms). `mydu` passes the full path to `lstat()`, and the kernel resolves every component each time. The extra cost per file divided by the average extra components is (17.44 − 1.32) µs / 500 ≈ 32 ns at depth 1000 and (8.40 − 1.32) µs / 250 ≈ 28 ns at depth 500; the two agree, which is consistent with a cost linear in path length (an inference; the kernel was not profiled). GNU `du` stays at 10–20 ms because it uses descriptor-relative calls (`fstatat`), which are outside the course scope. Errors: 0 in all runs.

## 6.3 E3 – inode effect (RQ3, H3)

**Table 8 – E3a: *k* extra hard-link names per file (10 000 files of 4096 B; expected total 40 960 000 B).**

| *k* | Names | Tracking ON (B) | Tracking OFF (B) | Deviation OFF | Time ON (ms) | Time OFF (ms) |
|---:|---:|---:|---:|---:|---:|---:|
| 0 | 10 000 | 40 960 000 | 40 960 000 | 0 % | 12.1 | 10.3 |
| 1 | 20 000 | 40 960 000 | 81 920 000 | +100 % | 20.6 | 18.7 |
| 2 | 30 000 | 40 960 000 | 122 880 000 | +200 % | 36.3 | 26.5 |
| 4 | 50 000 | 40 960 000 | 204 800 000 | +400 % | 39.3 | 36.0 |
| 8 | 90 000 | 40 960 000 | 368 640 000 | +800 % | 98.0 | 89.1 |

**Table 9 – E3b: fraction of files with one extra name (tracking ON always 40 960 000 B).**

| Linked fraction | 0 | 0.10 | 0.25 | 0.50 | 1.00 |
|---|---:|---:|---:|---:|---:|
| Tracking OFF (B) | 40 960 000 | 45 056 000 | 51 200 000 | 61 440 000 | 81 920 000 |
| Deviation OFF | 0 % | +10 % | +25 % | +50 % | +100 % |

![E3a: total computed by `mydu` with and without hard-link tracking (labels: deviation of the OFF value).](data/fig_e3_inode.png){width=62%}

With tracking ON the result equals the expected value and an independent oracle (`find -printf '%D:%i %s' | sort -u`) in all 10 configurations. With tracking OFF the deviation is exactly *k* × 100 % (Table 8) or fraction × 100 % (Table 9): every extra name adds the file's `st_size` once more, so inflation = (names − inodes) × file size (327 680 000 B ≈ 312 MiB at *k* = 8). Figure 3 shows this: the ON bars stay at 39 MiB for every *k* while the OFF bars grow in equal steps. Tracking ON was 9–37 % slower in the means (one hash insertion per file), but the SD of several runs is of the same size as these differences (up to 5 ms), so only the direction is reliable.

\needspace{18\baselineskip}

## 6.4 E4 – copy performance (RQ4, H1, H2)

**Table 10 – E4: real time (s) of one 20 MiB copy, 3 runs; all 30 copies were byte-identical to the source.** Calls = calculated reads + writes (not traced).

| Method / Buffer | Run 1 | Run 2 | Run 3 | **Mean** | SD | User | Sys | Calls |
|----------------------------|-------:|-------:|-------:|-------:|-------:|-------:|-------:|-----------:|
| read/write – 1 byte (A) | 27.3396 | 28.9783 | 28.5443 | **28.2874** | 0.8490 | 1.6799 | 26.1192 | 41 943 040 |
| read/write – 128 B (B) | 0.2320 | 0.2402 | 0.2343 | **0.2355** | 0.0042 | 0.0134 | 0.2222 | 327 680 |
| read/write – 1 KiB (B) | 0.0432 | 0.0457 | 0.0466 | **0.0452** | 0.0018 | 0.0012 | 0.0431 | 40 960 |
| read/write – 8 KiB (B) | 0.0182 | 0.0179 | 0.0173 | **0.0178** | 0.0005 | 0.0000 | 0.0170 | 5 120 |
| read/write – 64 KiB (B) | 0.0093 | 0.0089 | 0.0097 | **0.0093** | 0.0004 | 0.0000 | 0.0085 | 640 |
| fgetc/fputc (C) | 0.1347 | 0.1386 | 0.1295 | **0.1342** | 0.0046 | 0.1084 | 0.0256 | 10 240 |
| fread/fwrite – 128 B (D) | 0.0253 | 0.0283 | 0.0262 | **0.0266** | 0.0015 | 0.0040 | 0.0215 | 10 240 |
| fread/fwrite – 1 KiB (D) | 0.0244 | 0.0240 | 0.0228 | **0.0237** | 0.0008 | 0.0000 | 0.0235 | 10 240 |
| fread/fwrite – 8 KiB (D) | 0.0219 | 0.0221 | 0.0219 | **0.0220** | 0.0001 | 0.0000 | 0.0206 | 5 120 |
| fread/fwrite – 64 KiB (D) | 0.0114 | 0.0127 | 0.0110 | **0.0117** | 0.0009 | 0.0011 | 0.0100 | 640 |

**Table 11 – Speed-up of method B when the buffer grows.**

| Step | Buffer × | System calls ÷ | Real time ÷ |
|---|---:|---:|---:|
| 1 B (A) → 128 B | 128 | 128 | 120.1 |
| 128 B → 1 KiB | 8 | 8 | 5.2 |
| 1 KiB → 8 KiB | 8 | 8 | 2.5 |
| 8 KiB → 64 KiB | 8 | 8 | 1.9 |

![E4: mean real time of one 20 MiB copy against buffer size (log-log axes; C as horizontal reference).](data/fig_e4_buffer.png){width=62%}

![E4: mean user and system time of every configuration.](data/fig_e4_user_sys.png){width=62%}

**Method A vs B (Table 10, 11).** One byte per call took 28.29 s, 92 % of it system time (26.12 s): about 42 million calls at ≈ 0.67 µs. With a 128 B buffer the cost per call is nearly the same (0.2355 s / 327 680 ≈ 0.72 µs), so time falls almost in proportion to the calls (÷120 for ÷128). Each further eight-fold buffer reduces the calls by 8 but the time only by 5.2, 2.5, 1.9: at 64 KiB only 640 calls remain (≈ 0.5 ms) but a copy still takes 9.3 ms, now dominated by moving 20 MiB in and out of the page cache, page allocation and process start-up. **C vs A:** `fgetc()` is 211 times faster than 1-byte `read()` (0.134 s) because it takes bytes from stdio's 4096-byte buffer and makes only ≈ 10 240 real calls; C is the only configuration dominated by user time (0.108 of 0.134 s); in Figure 5 it is the only one whose user bar is higher than its system bar. **D vs B:** with small requests D wins (128 B: 8.9×, 1 KiB: 1.9×), since stdio gathers them into 4 KiB calls (D 128 B and D 1 KiB make the same ≈ 10 240 calls). For buffers ≥ 4 KiB B is faster (D is 24 % and 26 % slower at 8 and 64 KiB). glibc then passes the large requests straight to the kernel, so D makes the same calls as B plus a library layer (glibc behaviour assumed, not traced). **Variation:** the relative SD is 0.5–7.7 % (A 3.0 %, D 64 KiB 7.7 %); likely causes are WSL2 scheduling by the host, CPU boost, page-cache state, and, for runs under 20 ms, start-up cost and the coarse CPU accounting (several user times show 0.0000 s, so real time is the reliable figure there).

## 6.5 Correctness checks

`tests/test_suite.sh` covers the ten required scenarios (1 external command and `waitpid`; 2 `>`/`>>`; 3 `<`; 4 both `2>&1` orders; 5 `3>`/`9>`; 6 `myls -F`; 7 `mydu` with hard links, 16 B tracked vs 22 B with `-n`; 8 link, symlink, readlink, chmod, umask, unlink; 9 data readable through an open descriptor after `unlink()`; 10 all ten benchmark copies identical) plus extra checks for errors, quoting, long lines and `cd`: **23 of 23 pass**. Student 2's own suite (41 checks incl. sanitizers and Valgrind, and two injected faults that made it fail as intended) also passes.

# 7. Discussion

**Table 12 – Verdict on the four hypotheses.**

| Hypothesis | Verdict | Evidence |
|---------|---------|--------------------------------------------------|
| H1 | **supported** | 28.29 s (1 B) vs 0.236 s (128 B) to 0.0093 s (64 KiB): 120–3000× faster; time follows the number of system calls (Table 10, 11) |
| H2 | **supported** | calls ÷8 per step, time only ÷5.2, ÷2.5, ÷1.9; the curve flattens (Figure 4) |
| H3 | **supported** | OFF deviation = *k* × 100 % exactly; ON always equals the expected total (Tables 8, 9) |
| H4 | **supported** | same two operators, different order, different targets (Tables 4, 5); identical to `bash` |

RQ2 has no hypothesis: traversal is close to linear in the number of files, and depth costs time through path resolution, not through the number of open directories. **Limitations.** All timing is warm-cache and without `fsync()`; cold-cache or disk-bound results will differ. Each experiment ran on one machine (Table 3) and one file size, so the numbers must not be generalised to other hardware or file systems. Process start-up is inside every timing. System-call counts are calculated, not traced (`strace` was not available). The ON/OFF timing differences in E3 are comparable to the standard deviations. `mydu` reports logical size, not disk blocks, and the `(st_dev, st_ino)` pair was not tested across two file systems (it would need a mount). The shell has no pipes, background jobs, variable expansion, backslash escapes or here-documents; a line with only redirections (`> f`) does nothing; `myumask` output cannot be redirected.

# 8. Conclusion and future work

Redirection order is a real semantic difference, not syntax: `2>&1` copies a descriptor's current target, so left-to-right application is required. Inode identity, not the file name, is what must be counted for a correct total size: ignoring hard links inflated the total by exactly the number of extra names. For I/O, the number of system calls decided performance: 42 million calls took 28 s, 640 calls 9 ms, and stdio hides this cost for small requests. Possible extensions: pipes (`|`), descriptor-relative traversal with `openat()`/`fstatat()` to remove the depth penalty, cold-cache and `fsync()` measurements, tracing with `strace` to confirm the call counts, and repeating all experiments on a single machine.
