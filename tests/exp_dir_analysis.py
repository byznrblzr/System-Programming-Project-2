#!/usr/bin/env python3
"""Experiments E2 (directory traversal) and E3 (inode effect) - Student 2.

    python3 tests/exp_dir_analysis.py [--runs 7] [--out doc/data] [--quick]

* Builds its own test trees in a private temporary directory (removed at the
  end) and compiles tests/dirtool_main.c + src/dir_manager.c there, so the
  user's files are never touched.
* E2  independent variable: number of files (fixed depth) and directory depth
      (fixed number of files).  Outcome: wall/user/system time of `mydu`,
      counts of files/directories, number of errors.
* E3  independent variable: hard-link tracking on/off, at different numbers /
      fractions of extra hard links.  Outcome: computed total vs. the
      expected correct total.
* Each configuration is run once as warm-up (discarded) and then --runs
  times; mean, sd, min are reported.  Timing uses os.wait4(), which returns
  the child's own user/system CPU time, so no timing code is needed in C.
* Writes CSV files and PNG charts to --out (default doc/data).
"""
import argparse, csv, os, platform, re, shutil, statistics, subprocess, sys, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILE_SIZE = 100          # bytes per file in E2
E3_SIZE = 4096           # bytes per file in E3


# ------------------------------------------------------------------ helpers
def build_tool(tmp):
    exe = os.path.join(tmp, "dirtool")
    subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-Wpedantic", "-I" + os.path.join(ROOT, "include"),
                    os.path.join(ROOT, "tests", "dirtool_main.c"),
                    os.path.join(ROOT, "src", "dir_manager.c"), "-o", exe], check=True)
    return exe


def run_timed(cmd):
    """Run cmd with stdout/stderr discarded -> (wall_s, user_s, sys_s)."""
    fa = [(os.POSIX_SPAWN_OPEN, 1, os.devnull, os.O_WRONLY, 0),
          (os.POSIX_SPAWN_OPEN, 2, os.devnull, os.O_WRONLY, 0)]
    t0 = time.perf_counter()
    pid = os.posix_spawn(cmd[0], cmd, os.environ, file_actions=fa)
    _, status, ru = os.wait4(pid, 0)
    wall = time.perf_counter() - t0
    if not (os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0):
        raise RuntimeError("command failed: %s (status %s)" % (cmd, status))
    return wall, ru.ru_utime, ru.ru_stime


def du_fields(exe, args):
    out = subprocess.run([exe, "mydu"] + args, capture_output=True, text=True, check=True).stdout
    def f(label):
        return int(re.search(r"^%s *: *(\d+)" % re.escape(label), out, re.M).group(1))
    return dict(total=f("Total size"), files=f("Regular files counted"), dirs=f("Directories"),
                dups=f("Hard-link names skipped"), errors=f("Errors"))


def measure(cmd, runs):
    run_timed(cmd)                                  # warm-up, discarded
    s = [run_timed(cmd) for _ in range(runs)]
    w = [x[0] * 1000 for x in s]
    return dict(wall_mean=statistics.mean(w), wall_sd=statistics.stdev(w) if runs > 1 else 0.0,
                wall_min=min(w), user_mean=statistics.mean(x[1] * 1000 for x in s),
                sys_mean=statistics.mean(x[2] * 1000 for x in s))


def make_file(path, size):
    with open(path, "wb") as f:
        f.write(b"x" * size)


# ------------------------------------------------------------------ E2 trees
def tree_by_files(base, nfiles):
    """Fixed shape: 3 levels, fan-out 10  -> 1000 leaf dirs, 1111 dirs in total."""
    leaves = []
    for a in range(10):
        for b in range(10):
            for c in range(10):
                p = os.path.join(base, "a%d" % a, "b%d" % b, "c%d" % c)
                os.makedirs(p)
                leaves.append(p)
    per, extra = divmod(nfiles, len(leaves))
    k = 0
    for i, p in enumerate(leaves):
        for j in range(per + (1 if i < extra else 0)):
            make_file(os.path.join(p, "f%d" % j), FILE_SIZE)
            k += 1
    return k, 1111


def tree_by_depth(base, nfiles, depth):
    """A single chain of `depth` directories named d; files spread evenly."""
    p = base
    levels = []
    for _ in range(depth):
        p = os.path.join(p, "d")
        os.mkdir(p)
        levels.append(p)
    per, extra = divmod(nfiles, depth)
    for i, p in enumerate(levels):
        for j in range(per + (1 if i < extra else 0)):
            make_file(os.path.join(p, "f%d" % j), FILE_SIZE)
    return nfiles, depth + 1


def du_reference(path):
    """GNU du (apparent size, hard links counted once) - only a reference point."""
    du = shutil.which("du")
    if du is None:
        return float("nan")
    return measure([du, "-s", "--apparent-size", "-B1", path], 3)["wall_mean"]


def exp_e2(tmp, exe, runs, quick):
    rows = []
    file_counts = [1000, 10000, 50000] if quick else [1000, 5000, 10000, 50000, 100000]
    depths = [1, 10, 100, 500] if quick else [1, 10, 50, 100, 250, 500, 1000]
    for n in file_counts:
        base = os.path.join(tmp, "e2_files_%d" % n); os.mkdir(base)
        nf, nd = tree_by_files(base, n)
        r = du_fields(exe, [base])
        m = measure([exe, "mydu", base], runs)
        ok = (r["files"], r["dirs"], r["errors"], r["total"]) == (nf, nd, 0, nf * FILE_SIZE)
        rows.append(dict(series="files", n_files=nf, depth=3, dirs=r["dirs"], errors=r["errors"],
                         correct=ok, du_ref_ms=du_reference(base) * 1, **m))
        print("E2 files=%-7d dirs=%-5d wall=%7.2f ms  correct=%s" % (nf, r["dirs"], m["wall_mean"], ok), flush=True)
        shutil.rmtree(base)
    for d in depths:
        base = os.path.join(tmp, "e2_depth_%d" % d); os.mkdir(base)
        nf, nd = tree_by_depth(base, 10000, d)
        r = du_fields(exe, [base])
        m = measure([exe, "mydu", base], runs)
        ok = (r["files"], r["dirs"], r["errors"], r["total"]) == (nf, nd, 0, nf * FILE_SIZE)
        rows.append(dict(series="depth", n_files=nf, depth=d, dirs=r["dirs"], errors=r["errors"],
                         correct=ok, du_ref_ms=du_reference(base) * 1, **m))
        print("E2 depth=%-5d dirs=%-5d wall=%7.2f ms  correct=%s" % (d, r["dirs"], m["wall_mean"], ok), flush=True)
        shutil.rmtree(base)
    return rows


# ------------------------------------------------------------------ E3 trees
def tree_with_links(base, nfiles, frac, extra_links):
    """nfiles files in base/orig; the first round(frac*nfiles) of them get
    `extra_links` additional names in base/link1.., base/link2.. ."""
    orig = os.path.join(base, "orig"); os.mkdir(orig)
    for i in range(nfiles):
        make_file(os.path.join(orig, "f%d" % i), E3_SIZE)
    nlinked = round(frac * nfiles)
    for k in range(1, extra_links + 1):
        d = os.path.join(base, "link%d" % k); os.mkdir(d)
        for i in range(nlinked):
            os.link(os.path.join(orig, "f%d" % i), os.path.join(d, "f%d" % i))
    return nlinked


def exp_e3(tmp, exe, runs, quick):
    n = 10000
    cases = [("extra_links", k, 1.0, k) for k in ([0, 1, 2, 4, 8] if not quick else [0, 1, 4])]
    cases += [("fraction", f, f, 1) for f in ([0.0, 0.1, 0.25, 0.5, 1.0] if not quick else [0.0, 0.5, 1.0])]
    rows = []
    for series, x, frac, k in cases:
        base = os.path.join(tmp, "e3"); os.mkdir(base)
        nlinked = tree_with_links(base, n, frac, k)
        expected = n * E3_SIZE                              # every inode counted once
        naive_expected = (n + nlinked * k) * E3_SIZE        # every name counted
        on, off = du_fields(exe, [base]), du_fields(exe, ["-n", base])
        t_on = measure([exe, "mydu", base], runs)
        t_off = measure([exe, "mydu", "-n", base], runs)
        # independent oracle: find prints (dev:inode size); sort -u keeps one line per inode
        oracle = int(subprocess.run("find %s -type f -printf '%%D:%%i %%s\\n' | sort -u | awk '{s+=$2} END{print s}'" % base,
                                    shell=True, capture_output=True, text=True).stdout)
        row = dict(series=series, x=x, names=n + nlinked * k, inodes=n, expected_bytes=expected,
                   tracked_bytes=on["total"], untracked_bytes=off["total"], oracle_bytes=oracle,
                   deviation_bytes=off["total"] - expected,
                   deviation_pct=100.0 * (off["total"] - expected) / expected,
                   tracked_correct=(on["total"] == expected == oracle),
                   untracked_matches_names=(off["total"] == naive_expected),
                   skipped_names=on["dups"],
                   time_on_ms=t_on["wall_mean"], time_off_ms=t_off["wall_mean"],
                   time_on_sd=t_on["wall_sd"], time_off_sd=t_off["wall_sd"])
        rows.append(row)
        print("E3 %-11s x=%-5s names=%-6d tracked=%d untracked=%d dev=%+.1f%% ok=%s" %
              (series, x, row["names"], on["total"], off["total"], row["deviation_pct"], row["tracked_correct"]), flush=True)
        shutil.rmtree(base)
    return rows


# ------------------------------------------------------------------ output
def write_csv(path, rows):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        for r in rows:
            w.writerow({k: ("%.3f" % v if isinstance(v, float) else v) for k, v in r.items()})


def environment(tmp):
    def sh(c):
        return subprocess.run(c, shell=True, capture_output=True, text=True).stdout.strip()
    return "\n".join([
        "OS            : " + platform.platform(),
        "CPU           : " + sh("lscpu | sed -n 's/^Model name: *//p'") + " (%d cores)" % os.cpu_count(),
        "Filesystem    : " + sh("df -T %s | awk 'NR==2{print $2}'" % tmp) + " (test trees in " + tmp + ")",
        "gcc           : " + sh("gcc --version | head -1"),
        "Python        : " + platform.python_version(),
    ])


def plots(out, e2, e3):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    BLUE, ORANGE, AQUA = "#257de0", "#f47230", "#00b894"
    INK, MUTED, GRID = "#191919", "#666666", "#e6e6e6"
    plt.rcParams.update({"font.size": 10, "axes.edgecolor": GRID, "axes.labelcolor": INK, "text.color": INK,
                         "xtick.color": MUTED, "ytick.color": MUTED, "axes.spines.top": False,
                         "axes.spines.right": False, "axes.grid": True, "grid.color": GRID, "axes.axisbelow": True})

    def style(ax):
        ax.grid(axis="x", visible=False)

    a = [r for r in e2 if r["series"] == "files"]
    fig, ax = plt.subplots(figsize=(6.2, 3.6))
    ax.errorbar([r["n_files"] for r in a], [r["wall_mean"] for r in a], yerr=[r["wall_sd"] for r in a],
                color=BLUE, marker="o", ms=6, lw=2, capsize=3, label="mydu, real time (mean ± sd)")
    ax.plot([r["n_files"] for r in a], [r["user_mean"] + r["sys_mean"] for r in a], color=ORANGE, marker="s",
            ms=6, lw=2, label="user + system CPU time (mean)")
    ax.set_xscale("log"); ax.set_yscale("log")
    ax.set_xlabel("number of files (3 levels, 1111 directories)"); ax.set_ylabel("time (ms, log scale)")
    ax.legend(frameon=False); style(ax); fig.tight_layout()
    fig.savefig(os.path.join(out, "fig_e2_files.png"), dpi=200); plt.close(fig)

    b = [r for r in e2 if r["series"] == "depth"]
    fig, ax = plt.subplots(figsize=(6.2, 3.6))
    ax.errorbar([r["depth"] for r in b], [r["wall_mean"] for r in b], yerr=[r["wall_sd"] for r in b],
                color=BLUE, marker="o", ms=6, lw=2, capsize=3, label="mydu, real time (mean ± sd)")
    ax.plot([r["depth"] for r in b], [r["user_mean"] + r["sys_mean"] for r in b], color=ORANGE, marker="s",
            ms=6, lw=2, label="user + system CPU time (mean)")
    ax.set_xscale("log"); ax.set_ylim(bottom=0)
    ax.set_xlabel("directory depth (10 000 files in total)"); ax.set_ylabel("time (ms)")
    ax.legend(frameon=False); style(ax); fig.tight_layout()
    fig.savefig(os.path.join(out, "fig_e2_depth.png"), dpi=200); plt.close(fig)

    c = [r for r in e3 if r["series"] == "extra_links"]
    fig, ax = plt.subplots(figsize=(6.2, 3.6))
    xs = list(range(len(c))); w = 0.38
    ax.bar([x - w / 2 for x in xs], [r["tracked_bytes"] / 2**20 for r in c], w - 0.04, color=BLUE,
           label="tracking ON (= expected correct value)")
    ax.bar([x + w / 2 for x in xs], [r["untracked_bytes"] / 2**20 for r in c], w - 0.04, color=ORANGE,
           label="tracking OFF (mydu -n)")
    for x, r in zip(xs, c):
        ax.text(x + w / 2, r["untracked_bytes"] / 2**20 + 1, "+%d%%" % round(r["deviation_pct"]),
                ha="center", fontsize=9, color=INK)
    ax.set_xticks(xs); ax.set_xticklabels([str(r["x"]) for r in c])
    ax.set_xlabel("extra hard-link names per file (10 000 files of 4 KiB)"); ax.set_ylabel("computed total (MiB)")
    ax.set_ylim(0, max(r["untracked_bytes"] for r in c) / 2**20 * 1.12)
    ax.legend(frameon=False, loc="upper left"); style(ax); fig.tight_layout()
    fig.savefig(os.path.join(out, "fig_e3_inode.png"), dpi=200); plt.close(fig)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=int, default=7)
    ap.add_argument("--out", default=os.path.join(ROOT, "doc", "data"))
    ap.add_argument("--quick", action="store_true", help="smaller sweep for a fast check")
    ap.add_argument("--no-plots", action="store_true")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="dirmgr_exp.")
    try:
        exe = build_tool(tmp)
        env = environment(tmp)
        print(env)
        e2 = exp_e2(tmp, exe, a.runs, a.quick)
        e3 = exp_e3(tmp, exe, a.runs, a.quick)
        write_csv(os.path.join(a.out, "e2_traversal.csv"), e2)
        write_csv(os.path.join(a.out, "e3_inode.csv"), e3)
        with open(os.path.join(a.out, "environment.txt"), "w") as f:
            f.write(env + "\nruns per configuration: %d (+1 warm-up, discarded)\n" % a.runs)
        if not a.no_plots:
            plots(a.out, e2, e3)
        bad = [r for r in e2 if not r["correct"]] + [r for r in e3 if not (r["tracked_correct"] and r["untracked_matches_names"])]
        print("\nCorrectness checks:", "ALL OK" if not bad else "FAILED %d" % len(bad))
        return 1 if bad else 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
