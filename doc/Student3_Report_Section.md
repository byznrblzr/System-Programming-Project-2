# Student 3 – File Operations and I/O Benchmark (`file_ops.c`, `bench.c`)

*Report section covering RQ4, H1 and H2. The numbers in Tables 3.3–3.4 were produced by `tests/exp_copy_bench.py` (raw data in `doc/data/e4_copy_runs.csv`, summary in `doc/data/e4_copy.csv`); the correctness checks by `tests/test_suite.sh` (scenarios 8–10).*

## 1. Module overview

| Item | Description |
|---|---|
| Files | `src/file_ops.c`, `include/file_ops.h` (link operations), `src/bench.c`, `include/bench.h` (copy benchmark), `tests/bench_main.c` (stand-alone driver for timing) |
| Integration | Every command is a built-in `int my_xxx(int argc, char **argv)` in the shell's built-in table; exit status 0 = ok, 1 = operation failed, 2 = usage error (same convention as `myls`/`mydu`). |

**Table 3.1 – Commands of the module.**

| Command | System call(s) | Output |
|---|---|---|
| `mylink source target` | `link()`, `lstat()` | inode number and the new link count |
| `mysymlink target link_name` | `symlink()`, `stat()` | the link; a note if the target does not exist (dangling link) |
| `myreadlink link_name` | `readlink()` | the stored path |
| `mychmod mode file` | `stat()`, `chmod()` | old and new permission bits (octal) |
| `myumask [mask]` | `umask()` | current mask, or old/new mask and the resulting file (0666) and directory (0777) modes |
| `myunlink file` | `lstat()`, `unlink()` | how many names the inode still has |
| `myunlinkdemo [file]` | `open()`, `unlink()`, `lstat()`, `fstat()`, `lseek()`, `read()`, `close()` | step-by-step proof that an unlinked file stays usable through an open descriptor |
| `mycat_bench [-m A\|B\|C\|D] [-b size] source target` | `read()`/`write()`, `fgetc()`/`fputc()`, `fread()`/`fwrite()` | without `-m`: all 10 copies + a correctness table; with `-m`: one copy (for timing) |

## 2. Technical background

* A **directory entry** maps a name to an **inode**; the inode holds the metadata (mode, size, link count `st_nlink`) and points to the data. `(st_dev, st_ino)` identifies a file uniquely.
* `link()` adds a second name for the *same* inode (`st_nlink` + 1, no data is copied; only within one file system). `symlink()` creates a *new* small inode whose content is a path; it can point to directories, to other file systems and to names that do not exist. `lstat()` describes the link itself, `stat()` follows it.
* `unlink()` removes one name and decrements `st_nlink`. The kernel frees the inode and its blocks only when **both** the link count is 0 **and** no process has the file open.
* `umask()` sets the process's file-creation mask: `open()`/`mkdir()` give a new object the mode `requested & ~mask`. The mask is inherited across `fork()` and `exec()`.
* `read()`/`write()` are system calls: each one switches into the kernel. `fgetc()`/`fread()` etc. are library functions of stdio, which keeps a buffer in user space (glibc: `st_blksize` = 4096 B here) and calls `read()`/`write()` only when that buffer is empty/full.

## 3. Design decisions

**`myumask` runs in the shell process.** Built-ins normally run in the forked child, after the redirections. A mask set in the child would disappear with the child, exactly like `chdir()` (the reason `cd` is handled in the parent). `myumask` is therefore executed in the shell itself; later commands inherit the new mask (test 8d: after `myumask 077`, `echo x > f` creates a 0600 file and `mkdir` a 0700 directory). Cost: its output cannot be redirected; the shell reports this instead of silently ignoring a redirection.

**`readlink()` with a growing buffer.** `readlink()` neither adds `'\0'` nor reports truncation. If the returned length equals the buffer size, the target may have been cut, so the buffer is doubled (`realloc`) and the call repeated. A 300-character target was read correctly; the buffer is freed on every path.

**Strict octal parsing.** Modes and masks are parsed digit by digit (only `0`–`7`, upper limit 07777 / 0777). `strtol()` would accept signs, spaces and partial input such as `8` → `0`.

**Short reads and writes.** `write_all()` repeats `write()` until all bytes are written; `read_all()` repeats `read()` until the requested amount or end of file. In method B a short `read()` is not an error: exactly the bytes received are written.

**`myunlinkdemo` cannot destroy user files.** It creates its file with `O_CREAT | O_EXCL`, so an existing file with that name is never opened or deleted. It checks every step and ends with `RESULT: PASS/FAIL`; step 3 (`lstat()` → `ENOENT`: the name is gone) and step 4/5 (`fstat()` shows link count 0, `read()` still returns the data) separate *absence of the name* from *continued access through the descriptor*.

**Benchmark safety and fairness.**
* Each method writes to its own file (`target.A`, `target.B128`, …). A target left over from a previous run is removed with `unlink()` and created again (`O_CREAT | O_EXCL`), so no run reuses an old file's blocks.
* Source and target must not be the same file (compared by `(st_dev, st_ino)`), otherwise deleting the old target would delete the source.
* Method C stores the result of `fgetc()` in an `int`: in a `char`, the data byte 0xFF would be indistinguishable from `EOF` (−1). The random source contains every byte value, so this case is exercised.
* `EOF` from `fgetc()`/`fread()` can mean end of file *or* error, so `ferror()` is checked afterwards. For the stdio methods, the remaining buffered bytes are written by `fflush()` and write errors are checked **before** `fclose()`; the return value of `fclose()`/`close()` is checked as well.
* No timing code is inside the C program. `tests/bench_main.c` calls the same `my_cat_bench()` as the shell, so the measurement does not include starting the shell.

## 4. Experiment E4 – copy performance (RQ4, H1, H2)

### 4.1 Conditions

**Table 3.2 – Experimental environment.**

| Item | Value |
|---|---|
| OS | Ubuntu 24.04.4 LTS on WSL2, Linux kernel 6.18.58.1-microsoft-standard-WSL2 |
| Hardware | AMD Ryzen 7 6800H (16 logical CPUs), 7.4 GiB RAM available to WSL2 |
| File system | ext4 (WSL2 virtual disk); source and targets in a temporary directory under `/tmp` |
| Compiler | gcc 13.3.0, `-O2 -Wall -Wextra -Wpedantic` (driver only; the Makefile uses no `-O`) |
| Source file | 20 971 520 B (20 MiB) of random data, the same file for all configurations |
| Runs | 1 warm-up (discarded) + 3 measured runs per configuration; mean and standard deviation reported |

* **Independent variables:** method (A, B, C, D) and buffer size (128 B, 1 KiB, 8 KiB, 64 KiB for B and D).
* **Measured outcome:** real, user and system time of one copy; correctness of the copy.
* **Measurement:** the script starts `benchtool -m X [-b N] source.bin copy.out` with `posix_spawn()` and collects it with `os.wait4()`, which returns the child's user and system CPU time (`struct rusage`) – the same mechanism as `/usr/bin/time -f '%e %U %S' benchtool …`. Real time is taken with `time.perf_counter()` around spawn and wait. The time **covers** process start, `open()`, all reads and writes, the final `fflush()`/`fclose()` or `close()`, and process exit.
* **Cache state:** warm. The warm-up run puts the source into the page cache; written data goes to the page cache and is not forced to disk (no `fsync()`), so the measurement compares the cost of the **I/O methods**, not of the disk.
* **Correctness:** after *every* measured run the copy is compared byte by byte with the source (`filecmp.cmp(shallow=False)`); in addition `mycat_bench source verify` checks all 10 copies inside the program (`doc/data/e4_verify.txt`). All 30 timed copies and all 10 verification copies were identical.

### 4.2 Results

**Table 3.3 – E4: real time of one 20 MiB copy (s).** Calculated number of system calls = reads + writes for a 20 MiB file (not traced; for C and D ≤ 4 KiB from glibc's 4096-byte stdio buffer).

| Method / Buffer | Run 1 | Run 2 | Run 3 | **Mean** | SD | Mean user | Mean sys | Calls (calc.) | Identical |
|---|---:|---:|---:|---:|---:|---:|---:|---:|:--:|
| read/write – 1 byte (A) | 27.3396 | 28.9783 | 28.5443 | **28.2874** | 0.8490 | 1.6799 | 26.1192 | 41 943 040 | yes |
| read/write – 128 B (B) | 0.2320 | 0.2402 | 0.2343 | **0.2355** | 0.0042 | 0.0134 | 0.2222 | 327 680 | yes |
| read/write – 1 KiB (B) | 0.0432 | 0.0457 | 0.0466 | **0.0452** | 0.0018 | 0.0012 | 0.0431 | 40 960 | yes |
| read/write – 8 KiB (B) | 0.0182 | 0.0179 | 0.0173 | **0.0178** | 0.0005 | 0.0000 | 0.0170 | 5 120 | yes |
| read/write – 64 KiB (B) | 0.0093 | 0.0089 | 0.0097 | **0.0093** | 0.0004 | 0.0000 | 0.0085 | 640 | yes |
| fgetc/fputc (C) | 0.1347 | 0.1386 | 0.1295 | **0.1342** | 0.0046 | 0.1084 | 0.0256 | 10 240 | yes |
| fread/fwrite – 128 B (D) | 0.0253 | 0.0283 | 0.0262 | **0.0266** | 0.0015 | 0.0040 | 0.0215 | 10 240 | yes |
| fread/fwrite – 1 KiB (D) | 0.0244 | 0.0240 | 0.0228 | **0.0237** | 0.0008 | 0.0000 | 0.0235 | 10 240 | yes |
| fread/fwrite – 8 KiB (D) | 0.0219 | 0.0221 | 0.0219 | **0.0220** | 0.0001 | 0.0000 | 0.0206 | 5 120 | yes |
| fread/fwrite – 64 KiB (D) | 0.0114 | 0.0127 | 0.0110 | **0.0117** | 0.0009 | 0.0011 | 0.0100 | 640 | yes |

**Table 3.4 – Speed-up of method B when the buffer grows.**

| Step | Buffer × | System calls ÷ | Real time ÷ |
|---|---:|---:|---:|
| 1 B (A) → 128 B | 128 | 128 | 120.1 |
| 128 B → 1 KiB | 8 | 8 | 5.2 |
| 1 KiB → 8 KiB | 8 | 8 | 2.5 |
| 8 KiB → 64 KiB | 8 | 8 | 1.9 |

**Figure 3.1** (`doc/data/fig_e4_buffer.png`) shows the mean real time (s, log scale) against the buffer size (log scale) for read/write (A and B) and fread/fwrite (D), with fgetc/fputc (C) as a horizontal reference line. **Figure 3.2** (`doc/data/fig_e4_user_sys.png`) shows the mean user and system time (s, log scale) of every configuration as bars side by side; a user time below the accounting resolution (0.0000 s in Table 3.3) has no bar. Both are drawn from `e4_copy.csv` by `python3 tests/exp_copy_bench.py --plot-only` (needs matplotlib).

![Figure 3.1 – E4: mean real time of one 20 MiB copy against buffer size](data/fig_e4_buffer.png)

![Figure 3.2 – E4: mean user and system time by method and buffer size](data/fig_e4_user_sys.png)

### 4.3 Discussion

**H1 – supported.** Copying one byte per `read()`/`write()` took 28.29 s, the buffered system-call method 0.236 s (128 B) to 0.0093 s (64 KiB): 120 to about 3000 times faster. 92 % of method A's time is system time (26.12 s of 28.29 s): it makes about 42 million system calls, ≈ 0.67 µs each, and every call pays for the switch into the kernel, argument checking and the file-position update, for one byte of work. With a 128-byte buffer the cost per call is almost the same (0.2355 s / 327 680 calls ≈ 0.72 µs), so the time falls almost exactly in proportion to the number of calls (÷120 for ÷128 calls; Table 3.4).

**H2 – supported.** Each further eight-fold increase of the buffer also divides the number of calls by 8, but the time only by 5.2, 2.5 and finally 1.9 (Table 3.4). The time consists of a per-call part and a per-byte part. At 64 KiB only 640 calls remain (≈ 0.5 ms at 0.7 µs), yet a copy still takes 9.3 ms: the per-byte work now dominates – copying 20 MiB from the page cache into the user buffer and 20 MiB back into the page cache, allocating the 5120 pages of the new file, plus process start-up and exit, which are part of every measurement (not measured separately, estimated at about 1 ms). Larger buffers cannot reduce that part, so the curve in Figure 3.1 flattens.

**RQ4 – system calls versus stdio.**
* *Character-level stdio (C) versus byte-level system calls (A):* both handle one byte per call in the program, but C is 211 times faster (0.134 s vs 28.29 s). `fgetc()`/`fputc()` are ordinary function calls that take the byte from stdio's 4096-byte buffer; only about 10 240 real system calls are made. Accordingly C is the only configuration dominated by **user** time (0.108 s of 0.134 s, ≈ 2.6 ns per call, including stdio's per-call locking) instead of system time. C is even 1.75 times faster than B with 128 B, because B with 128 B still makes 32 times more system calls.
* *Buffered stdio (D) versus buffered system calls (B):* with small buffers D is clearly faster (128 B: 0.0266 s vs 0.2355 s, 8.9×; 1 KiB: 1.9×), because stdio collects the small requests into 4 KiB system calls. D 128 B and D 1 KiB are therefore almost equal (both make the same ~10 240 calls). With buffers ≥ 4 KiB the order turns: D is 24 % (8 KiB) and 26 % (64 KiB) slower than B. glibc passes such large requests directly to `read()`/`write()` (this is glibc behaviour, not traced here), so D then does the same system calls as B and adds a library layer; the remaining difference of 2–4 ms could not be attributed more precisely without a tracing tool (`strace`/`perf` were not available).
* *Conclusion:* the number of system calls is the deciding factor. stdio is the safe choice when the program naturally works in small pieces; when the program already uses large buffers, direct system calls are slightly faster.

**Variation between runs.** The relative standard deviation was 0.5–7.7 % (A: 3.0 %, D 64 KiB: 7.7 %). Possible causes: WSL2 runs Linux in a virtual machine whose virtual CPUs are scheduled by Windows together with other programs; CPU frequency boosting; page-cache and memory-allocation state; and for the very short configurations (< 20 ms) the fixed process start-up cost and timer resolution weigh more. The user/system values come from the kernel's CPU-time accounting, which is coarse for such short runs (several 0.0000 user values); for these configurations the real time is the reliable figure.

## 5. Verification

`tests/test_suite.sh` (temporary directory, no root, PASS/FAIL per scenario) contains for this module:

| Scenario | Checks |
|---|---|
| 8a | `mylink` + `mysymlink`: same inode number, link count 2, the symlink resolves to the data |
| 8b | `myreadlink` prints the stored target |
| 8c | `mychmod 640` → `stat -c %a` = 640 |
| 8d | `myumask 077` is inherited: file from `>` gets 600, `mkdir` gets 700, `myumask` prints 0077 |
| 8e | `myunlink` removes one name; the other name remains with link count 1 |
| 8f | errors (not a symlink, missing source, invalid mode) are reported and the shell continues |
| 9 | `myunlinkdemo`: data readable through the open descriptor after `unlink()`, name gone afterwards |
| 10a | `mycat_bench`: all 10 copies identical (`cmp`), a stale old target is recreated |
| 10b | single method run (`-m D -b 8K`) produces an identical copy |
| 10c | source = target and a missing `-b` are refused; the source stays unchanged |

All 23 scenarios of the suite pass. Additionally, the module was run under Valgrind (no leaks, no invalid accesses, no descriptors left open) and AddressSanitizer/UBSan, including edge cases: an empty source, a 300-character symlink target, a dangling symlink, `myunlink` on a directory (`EISDIR`), invalid modes (`8`, `-1`, `1000`), an unwritable target directory, and `myunlinkdemo` on an existing file (refused by `O_EXCL`).

## 6. Limitations

* E4 was measured with a warm page cache and without `fsync()`; dropping the caches needs root. Cold-cache or disk-bound results will differ and were not studied.
* The measurements were made on one machine in a WSL2 virtual machine and with one file size (20 MiB); they must not be generalized to other hardware or file systems.
* Process start-up is included in every timing and was not subtracted; it matters only for the fastest configurations.
* System-call counts in Table 3.3 are calculated, not traced (`strace` was not installed).
* `myumask` output cannot be redirected (it runs in the shell process). `mychmod` accepts only octal modes. `myunlink` does not remove directories (that would need `rmdir()`).
