#!/usr/bin/env python3
"""Experiment E4 (copy performance, RQ4 / H1 / H2) - Student 3.

    python3 tests/exp_copy_bench.py [--runs 3] [--size-mib 20] [--out doc/data] [--quick]
    python3 tests/exp_copy_bench.py --plot-only [--out doc/data]

* Works in a private temporary directory (removed at the end); the user's files
  are never touched. Compiles tests/bench_main.c + src/bench.c + src/file_ops.c
  there with -O2.
* Independent variable: copy method (A read/write 1 byte, B read/write buffer,
  C fgetc/fputc, D fread/fwrite buffer) and buffer size (128 B, 1 KiB, 8 KiB, 64 KiB).
  Held constant: the same random source file, machine, file system and binary.
* Outcome: real (wall), user and system time of one copy, and whether the copy
  is identical to the source (checked after EVERY run).
* Each configuration is run once as warm-up (discarded, it puts the source in the
  page cache) and then --runs times; mean, sd, min and max are reported.
* Timing: the copy program is started with posix_spawn() and reaped with
  os.wait4(), which returns the child's own user/system CPU time (struct rusage),
  the same source /usr/bin/time uses; real time is measured around it with
  time.perf_counter(). No timing code is inside the C program.
* Writes e4_copy_runs.csv, e4_copy.csv, e4_table.md, e4_verify.txt,
  e4_environment.txt and (if matplotlib is installed) fig_e4_*.png to --out.
"""
import argparse, csv, filecmp, os, platform, shutil, statistics, subprocess, sys, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUF_SIZES = [128, 1024, 8192, 65536]

# (method, buffer size or 0, label used in tables and charts)
CONFIGS = ([("A", 0, "read/write - 1 byte")] +
           [("B", b, "read/write - %s" % (("%d KiB" % (b // 1024)) if b >= 1024 else "%d B" % b)) for b in BUF_SIZES] +
           [("C", 0, "fgetc/fputc")] +
           [("D", b, "fread/fwrite - %s" % (("%d KiB" % (b // 1024)) if b >= 1024 else "%d B" % b)) for b in BUF_SIZES])


# ------------------------------------------------------------------ helpers
def build_tool(tmp):
    exe = os.path.join(tmp, "benchtool")
    subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-Wpedantic", "-I" + os.path.join(ROOT, "include"),
                    os.path.join(ROOT, "tests", "bench_main.c"),
                    os.path.join(ROOT, "src", "bench.c"),
                    os.path.join(ROOT, "src", "file_ops.c"), "-o", exe], check=True)
    return exe


def run_timed(cmd):
    """Run cmd with stdout/stderr discarded -> (real_s, user_s, sys_s)."""
    fa = [(os.POSIX_SPAWN_OPEN, 1, os.devnull, os.O_WRONLY, 0),
          (os.POSIX_SPAWN_OPEN, 2, os.devnull, os.O_WRONLY, 0)]
    t0 = time.perf_counter()
    pid = os.posix_spawn(cmd[0], cmd, os.environ, file_actions=fa)
    _, status, ru = os.wait4(pid, 0)
    real = time.perf_counter() - t0
    if not (os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0):
        raise RuntimeError("command failed: %s (status %s)" % (cmd, status))
    return real, ru.ru_utime, ru.ru_stime


def make_source(path, size):
    """Random bytes, so every byte value (also 0xFF, which looks like EOF in a char) occurs."""
    with open(path, "wb") as f:
        left = size
        while left > 0:
            n = min(left, 1 << 20)
            f.write(os.urandom(n))
            left -= n


def cmd_for(exe, method, buf, src, dst):
    cmd = [exe, "-m", method]
    if buf:
        cmd += ["-b", str(buf)]
    return cmd + [src, dst]


def sh(c):
    return subprocess.run(c, shell=True, capture_output=True, text=True).stdout.strip()


def environment(tmp, size, runs):
    os_name = sh(". /etc/os-release 2>/dev/null && echo \"$PRETTY_NAME\"") or platform.system()
    kernel = platform.release()
    return "\n".join([
        "OS            : %s, kernel %s%s" % (os_name, kernel, " (WSL2)" if "microsoft" in kernel.lower() else ""),
        "CPU           : %s (%s logical CPUs)" % (sh("grep -m1 'model name' /proc/cpuinfo | cut -d: -f2").strip(), os.cpu_count()),
        "RAM           : %s MiB" % sh("free -m | awk '/Mem:/{print $2}'"),
        "Filesystem    : %s (source and targets in %s)" % (sh("df -T %s | awk 'NR==2{print $2}'" % tmp), tmp),
        "gcc           : %s, flags -O2 -Wall -Wextra -Wpedantic" % sh("gcc --version | head -1"),
        "Python        : %s" % platform.python_version(),
        "Source file   : %d bytes (%.1f MiB) of random data" % (size, size / 1048576),
        "Buffer sizes  : %s bytes" % ", ".join(str(b) for b in BUF_SIZES),
        "Runs          : %d per configuration (+1 warm-up, discarded)" % runs,
        "Timing        : posix_spawn() + os.wait4() rusage (user/sys) and perf_counter() (real),",
        "                like /usr/bin/time -f '%e %U %S' benchtool -m X [-b N] src dst",
        "Covers        : one full copy incl. open, all read/write calls, fflush/fclose or close;",
        "                data goes to the page cache (no fsync), so the disk itself is not measured",
    ])


# ------------------------------------------------------------------ experiment
def experiment(tmp, exe, src, runs):
    runs_rows, summary = [], []
    for method, buf, label in CONFIGS:
        dst = os.path.join(tmp, "copy.out")
        cmd = cmd_for(exe, method, buf, src, dst)
        run_timed(cmd)                                          # warm-up, discarded
        samples, identical = [], True
        for i in range(runs):
            real, user, sys_ = run_timed(cmd)
            same = filecmp.cmp(src, dst, shallow=False)         # size and every byte
            identical = identical and same
            samples.append((real, user, sys_))
            runs_rows.append(dict(method=method, buffer=buf or (1 if method == "A" else 0), label=label,
                                  run=i + 1, real_s="%.4f" % real, user_s="%.4f" % user,
                                  sys_s="%.4f" % sys_, identical=same))
        reals = [s[0] for s in samples]
        row = dict(method=method, buffer=buf or (1 if method == "A" else 0), label=label)
        for i, r in enumerate(reals):
            row["run%d_real_s" % (i + 1)] = "%.4f" % r
        row.update(real_mean_s="%.4f" % statistics.mean(reals),
                   real_sd_s="%.4f" % (statistics.stdev(reals) if runs > 1 else 0.0),
                   real_min_s="%.4f" % min(reals), real_max_s="%.4f" % max(reals),
                   user_mean_s="%.4f" % statistics.mean(s[1] for s in samples),
                   sys_mean_s="%.4f" % statistics.mean(s[2] for s in samples),
                   identical=identical)
        summary.append(row)
        print("  %-22s real %8.4f s (sd %.4f)  user %7.4f  sys %7.4f  identical=%s"
              % (label, float(row["real_mean_s"]), float(row["real_sd_s"]),
                 float(row["user_mean_s"]), float(row["sys_mean_s"]), identical), flush=True)
    return runs_rows, summary


def write_csv(path, rows):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)


def read_csv(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def markdown_table(summary, runs):
    head = "| Method / Buffer | " + " | ".join("Run %d" % (i + 1) for i in range(runs)) + \
           " | Mean real (s) | SD (s) | Mean user (s) | Mean sys (s) | Identical |"
    sep = "|---|" + "---:|" * runs + "---:|---:|---:|---:|:---:|"
    lines = [head, sep]
    for r in summary:
        lines.append("| %s | %s | %s | %s | %s | %s | %s |" % (
            r["label"], " | ".join(r["run%d_real_s" % (i + 1)] for i in range(runs)),
            r["real_mean_s"], r["real_sd_s"], r["user_mean_s"], r["sys_mean_s"],
            "yes" if str(r["identical"]) == "True" else "NO"))
    return "\n".join(lines) + "\n"


# ------------------------------------------------------------------ charts
def plots(out, summary):
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        print("matplotlib is not installed: charts skipped (run again later with --plot-only)")
        return
    get = lambda m: [r for r in summary if r["method"] == m]
    f = lambda r, k: float(r[k])

    # Figure 1: real time against buffer size (log-log). Method A is the 1-byte
    # point of the read/write line; method C is drawn as a horizontal reference.
    fig, ax = plt.subplots(figsize=(7, 4.2))
    rw = get("A") + get("B")
    ax.plot([int(r["buffer"]) for r in rw], [f(r, "real_mean_s") for r in rw], "o-",
            label="read()/write() (A = 1 B, B = buffered)")
    ax.plot([int(r["buffer"]) for r in get("D")], [f(r, "real_mean_s") for r in get("D")], "s-",
            label="fread()/fwrite() (D)")
    for r in get("C"):
        ax.axhline(f(r, "real_mean_s"), color="gray", ls="--", lw=1, label="fgetc()/fputc() (C)")
    ax.set_xscale("log", base=2)
    ax.set_yscale("log")
    ax.set_xticks([1, 128, 1024, 8192, 65536])
    ax.set_xticklabels(["1 B", "128 B", "1 KiB", "8 KiB", "64 KiB"])
    ax.set_xlabel("Buffer size (log scale)")
    ax.set_ylabel("Real time per copy (s, log scale)")
    ax.set_title("E4: copying a 20 MiB file - mean real time")
    ax.grid(True, which="both", alpha=0.3)
    ax.legend(fontsize=8)
    fig.tight_layout()
    fig.savefig(os.path.join(out, "fig_e4_buffer.png"), dpi=200)
    plt.close(fig)

    # Figure 2: user vs system time per configuration. Bars side by side, not
    # stacked: on a log axis the height of a stacked segment would be misleading.
    # A user time below the accounting resolution (0.0000 s) has no bar.
    fig, ax = plt.subplots(figsize=(8, 4.2))
    labels = [r["label"] for r in summary]
    user = [f(r, "user_mean_s") for r in summary]
    sys_ = [f(r, "sys_mean_s") for r in summary]
    x = range(len(summary))
    w = 0.38
    ax.bar([i - w / 2 for i in x], user, width=w, label="user time")
    ax.bar([i + w / 2 for i in x], sys_, width=w, label="system time")
    ax.set_yscale("log")
    ax.set_xticks(list(x))
    ax.set_xticklabels(labels, rotation=40, ha="right", fontsize=8)
    ax.set_ylabel("Mean CPU time per copy (s, log scale)")
    ax.set_title("E4: user and system time by method and buffer size (20 MiB file)")
    ax.grid(True, axis="y", which="both", alpha=0.3)
    ax.legend(fontsize=8)
    fig.tight_layout()
    fig.savefig(os.path.join(out, "fig_e4_user_sys.png"), dpi=200)
    plt.close(fig)
    print("charts written: fig_e4_buffer.png, fig_e4_user_sys.png")


# ------------------------------------------------------------------ main
def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--runs", type=int, default=3, help="measured runs per configuration (>= 3)")
    p.add_argument("--size-mib", type=int, default=20, help="source file size in MiB (>= 20)")
    p.add_argument("--out", default=os.path.join(ROOT, "doc", "data"))
    p.add_argument("--quick", action="store_true", help="2 MiB source, for a fast trial run only")
    p.add_argument("--plot-only", action="store_true", help="only draw the charts from e4_copy.csv")
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)

    if a.plot_only:
        plots(a.out, read_csv(os.path.join(a.out, "e4_copy.csv")))
        return
    if a.runs < 3 and not a.quick:
        sys.exit("--runs must be at least 3")
    size = (2 if a.quick else a.size_mib) * 1048576
    if size < 20 * 1048576 and not a.quick:
        sys.exit("--size-mib must be at least 20")

    tmp = tempfile.mkdtemp(prefix="copybench_")
    try:
        if tmp.startswith("/mnt/"):
            print("warning: %s is on a Windows drive; results would measure the WSL file bridge" % tmp)
        exe = build_tool(tmp)
        src = os.path.join(tmp, "source.bin")
        make_source(src, size)
        env = environment(tmp, size, a.runs)
        print(env, "\n", flush=True)

        # In-program correctness check: all 10 copies, each compared with the source.
        # Run inside tmp with relative names, so the printed table shows short paths.
        verify = subprocess.run([exe, "source.bin", "verify"], cwd=tmp, capture_output=True, text=True)
        verify_text = verify.stdout
        print(verify_text)
        if verify.returncode != 0:
            sys.exit("correctness check failed:\n" + verify.stderr)
        for f in os.listdir(tmp):
            if f.startswith("verify."):
                os.remove(os.path.join(tmp, f))

        print("timing (%d runs + 1 warm-up per configuration):" % a.runs, flush=True)
        runs_rows, summary = experiment(tmp, exe, src, a.runs)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    if a.quick:
        print("\n--quick: trial run only, nothing written to %s" % a.out)
        return
    write_csv(os.path.join(a.out, "e4_copy_runs.csv"), runs_rows)
    write_csv(os.path.join(a.out, "e4_copy.csv"), summary)
    with open(os.path.join(a.out, "e4_table.md"), "w") as f:
        f.write(markdown_table(summary, a.runs))
    with open(os.path.join(a.out, "e4_verify.txt"), "w") as f:
        f.write(verify_text)
    with open(os.path.join(a.out, "e4_environment.txt"), "w") as f:
        f.write(env + "\n")
    print("\nwritten to %s: e4_copy_runs.csv, e4_copy.csv, e4_table.md, e4_verify.txt, e4_environment.txt" % a.out)
    plots(a.out, summary)


if __name__ == "__main__":
    main()
