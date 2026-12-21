#!/bin/bash
# Automated tests for the directory / inode module (myls, mydu) - Student 2.
#
#   tests/test_dir_manager.sh
#
# * Every test tree is created inside a private mktemp directory that is
#   removed on exit; nothing in the repository or the user's files is touched
#   (the only thing written outside is the ./minishell binary built by make).
# * No root privileges are required.  If the script happens to be run as
#   root, the "unreadable directory" test drops to user "nobody" with setpriv.
# * Result lines are "PASS: <name>", "FAIL: <name> - <reason>" or
#   "SKIP: <name> - <reason>"; the exit status is 1 if any test failed.

ROOT=$(cd "$(dirname "$0")/.." && pwd)
EXPECTED="$ROOT/tests/expected"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/dirmgr_test.XXXXXX") || exit 2
chmod 755 "$TMP"
trap 'rm -rf "$TMP"' EXIT

PASS=0; FAIL=0; SKIP=0
pass() { echo "PASS: $1"; PASS=$((PASS + 1)); }
fail() { echo "FAIL: $1 - $2"; FAIL=$((FAIL + 1)); }
skip() { echo "SKIP: $1 - $2"; SKIP=$((SKIP + 1)); }

# check_eq <test name> <expected> <actual>
check_eq() {
    if [ "$2" = "$3" ]; then pass "$1"; else fail "$1" "expected [$2] got [$3]"; fi
}
# check_file_eq <test name> <expected file> <actual text>
check_file_eq() {
    if [ "$(tr -d '\r' < "$2")" = "$3" ]; then pass "$1"
    else fail "$1" "output differs from $(basename "$2"): $(printf '%s' "$3" | tr '\n' '|')"; fi
}

# ---------------------------------------------------------------- build
echo "== build =="
if ! make -s -C "$ROOT" 2>"$TMP/make.err"; then
    cat "$TMP/make.err"; echo "FAIL: build - make failed"; exit 1
fi
if [ -s "$TMP/make.err" ]; then
    cat "$TMP/make.err"; fail "build is warning-free" "compiler printed output"
else
    pass "build is warning-free (make, -Wall -Wextra -Wpedantic)"
fi
SHELL_BIN="$ROOT/minishell"
CFLAGS="-Wall -Wextra -Wpedantic -g -I$ROOT/include"
DRV_SRC="$ROOT/tests/dirtool_main.c $ROOT/src/dir_manager.c"
# shellcheck disable=SC2086
gcc $CFLAGS $DRV_SRC -o "$TMP/dirtool" || { echo "FAIL: driver build"; exit 1; }
# shellcheck disable=SC2086
if gcc $CFLAGS -fsanitize=address,undefined -fno-sanitize-recover=undefined \
       $DRV_SRC -o "$TMP/dirtool_asan" 2>/dev/null; then HAVE_ASAN=1; else HAVE_ASAN=0; fi
DT="$TMP/dirtool"

# Run one line in minishell inside directory $1 and print what it wrote to
# stdout, with the "minishell> " prompts removed.
sh_run() {
    local dir=$1; shift
    local script=""
    local c
    for c in "$@"; do script+="$c"$'\n'; done
    script+=$'exit\n'
    (cd "$dir" && printf '%s' "$script" | "$SHELL_BIN" 2>"$TMP/sh.err") | sed 's/minishell> //g'
}

# field <du output> <label>  -> the number after "label : "
field() { printf '%s\n' "$1" | sed -n "s/^$2 *: *\([0-9][0-9]*\).*/\1/p"; }

# ---------------------------------------------------------------- test data
# T/ layout (sizes in bytes):
#   a 1000            regular file
#   prog 10           executable file (mode 755)
#   sub/b 2000        regular file in a sub-directory
#   sub/deep/a_hl     hard link to a
#   b_hl              hard link to sub/b
#   sym -> a          symbolic link to a file
#   loop -> .         symbolic link to a directory (a cycle if followed)
#   dangling -> missing
#   empty/            empty directory
make_tree() {
    local t=$1
    mkdir -p "$t/sub/deep" "$t/empty"
    head -c 1000 /dev/zero > "$t/a"
    head -c 2000 /dev/zero > "$t/sub/b"
    printf '#!/bin/sh\n' > "$t/prog"; chmod 755 "$t/prog"
    ln "$t/a" "$t/sub/deep/a_hl"
    ln "$t/sub/b" "$t/b_hl"
    ln -s a "$t/sym"
    ln -s . "$t/loop"
    ln -s missing "$t/dangling"
}
T="$TMP/T"; make_tree "$T"

# ================================================================ myls
echo "== myls =="
out=$(sh_run "$T" "myls -F")
check_file_eq "myls -F classifies file/dir/symlink/executable/dangling link (cwd)" "$EXPECTED/myls_F.txt" "$out"
out=$(sh_run "$TMP" "myls -F T")
check_file_eq "myls -F <dir> operand" "$EXPECTED/myls_F.txt" "$out"
out=$(sh_run "$T" "myls")
check_file_eq "myls without -F prints plain sorted names" "$EXPECTED/myls_plain.txt" "$out"

mkdir -p "$TMP/H"; : > "$TMP/H/.hidden"; : > "$TMP/H/visible"
out=$(sh_run "$TMP/H" "myls")
check_eq "myls hides dot-files by default" "visible" "$out"
out=$(sh_run "$TMP/H" "myls -a")
check_file_eq "myls -a shows dot-files but not . and .." "$EXPECTED/myls_a.txt" "$out"
out=$(sh_run "$TMP/H" "myls -aF")
check_file_eq "myls -aF (combined flags)" "$EXPECTED/myls_a.txt" "$out"

mkdir -p "$TMP/M/sub-a" "$TMP/M/sub-b"; : > "$TMP/M/sub-a/x"; : > "$TMP/M/sub-b/y"
out=$(cd "$TMP/M" && "$DT" myls sub-a sub-b)
check_file_eq "myls with several directories prints headers" "$EXPECTED/myls_multi.txt" "$out"

out=$("$DT" myls -F "$T/prog"); check_eq "myls -F on a file operand prints the file with '*'" "$T/prog*" "$out"
out=$("$DT" myls -F "$T/sym");  check_eq "myls -F on a symlink-to-file operand reports it as '@'" "$T/sym@" "$out"

# Symbolic link to a directory is reported as '@' inside the listing (lstat),
# i.e. it is NOT shown as a directory.
mkdir -p "$TMP/L/real"; ln -s real "$TMP/L/lnk"
out=$("$DT" myls -F "$TMP/L" | tr '\n' ' ')
check_eq "symlink to a directory is '@', real directory is '/'" "lnk@ real/ " "$out"

# Error handling: message names the path, exit status 1, shell keeps running.
"$DT" myls -F "$TMP/does-not-exist" >"$TMP/o" 2>"$TMP/e"; rc=$?
if [ $rc -eq 1 ] && grep -q "myls: cannot open directory '$TMP/does-not-exist': No such file" "$TMP/e" && [ ! -s "$TMP/o" ]
then pass "myls on a missing directory: perror-style message with path, exit status 1"
else fail "myls on a missing directory" "rc=$rc err=$(cat "$TMP/e")"; fi
out=$(sh_run "$TMP" "myls /nonexistent_dir_xyz" "echo shell-still-alive")
check_eq "shell keeps running after a myls error" "shell-still-alive" "$(printf '%s' "$out" | tail -n 1)"
"$DT" myls -Z >/dev/null 2>"$TMP/e"; rc=$?
if [ $rc -eq 2 ] && grep -q "usage: myls" "$TMP/e"; then pass "myls invalid option: usage message, exit status 2"
else fail "myls invalid option" "rc=$rc"; fi

# Built-in output must follow a '>' redirection (done by the shell in the child).

(cd "$T" && printf 'myls -F > ../redir.txt\nexit\n' | "$SHELL_BIN" >/dev/null 2>&1)
check_file_eq "myls -F output can be redirected with '>'" "$EXPECTED/myls_F.txt" "$(cat "$TMP/redir.txt" 2>/dev/null)"

# Many names: forces the name array to grow past its initial size; compare
# with the system sort in the C locale (bytewise order = strcmp order).
mkdir -p "$TMP/BIG"
( cd "$TMP/BIG" && for i in $(seq 1 3000); do echo "f$((i * 7919 % 100003))_$i"; done | xargs touch )
"$DT" myls "$TMP/BIG" > "$TMP/big.mine"
( cd "$TMP/BIG" && ls -1 | LC_ALL=C sort ) > "$TMP/big.ref"
if cmp -s "$TMP/big.mine" "$TMP/big.ref" && [ "$(wc -l < "$TMP/big.mine")" -eq 3000 ]
then pass "myls lists 3000 names, bytewise sorted, none lost"
else fail "myls with 3000 names" "differs from LC_ALL=C sort"; fi

# ================================================================ mydu
echo "== mydu =="
# Expected values follow from make_tree: tracked = 1000 + 2000 + 10.
out=$("$DT" mydu "$T"); rc=$?
check_eq "mydu total with hard-link tracking = 3010"  "3010" "$(field "$out" 'Total size')"
check_eq "mydu counts 3 distinct regular files"       "3"    "$(field "$out" 'Regular files counted')"
check_eq "mydu skips 2 extra hard-link names"         "2"    "$(field "$out" 'Hard-link names skipped')"
check_eq "mydu counts 4 directories (root included)"  "4"    "$(field "$out" 'Directories')"
check_eq "mydu counts 3 symlinks and does not follow" "3"    "$(field "$out" 'Symbolic links')"
check_eq "mydu reports 0 errors, exit status 0"       "0/0"  "$(field "$out" 'Errors')/$rc"
printf '%s\n' "$out" | grep -q "^Total size *: 3010 bytes (2.94 KiB)" \
    && pass "mydu prints bytes and a human-readable unit" || fail "mydu human-readable unit" "$out"

out=$("$DT" mydu -n "$T")
check_eq "mydu -n total without tracking = 6010 (3000 double counted)" "6010" "$(field "$out" 'Total size')"
check_eq "mydu -n counts 5 file names"                                  "5"    "$(field "$out" 'Regular files counted')"
check_eq "mydu -n skips no names"                                       "0"    "$(field "$out" 'Hard-link names skipped')"

# Independent oracle: find prints (dev:inode size) for every regular file.
oracle_tracked=$(find "$T" -type f -printf '%D:%i %s\n' | sort -u | awk '{s+=$2} END{print s}')
oracle_naive=$(find "$T" -type f -printf '%s\n' | awk '{s+=$1} END{print s}')
check_eq "mydu tracked total equals the find|sort -u oracle" "$oracle_tracked" "$(field "$("$DT" mydu "$T")" 'Total size')"
check_eq "mydu -n total equals the find (every name) oracle" "$oracle_naive"   "$(field "$("$DT" mydu -n "$T")" 'Total size')"

out=$(sh_run "$TMP" "mydu T")
check_eq "mydu works as a minishell built-in" "3010" "$(field "$out" 'Total size')"

# Symlink cycle: loop -> . must not be followed, so this terminates at once.
if timeout 10 "$DT" mydu "$T" >/dev/null 2>&1; then pass "symlink cycle (loop -> .) terminates"
else fail "symlink cycle" "timeout or failure"; fi

# Operand variants.
out=$("$DT" mydu "$T/a")
check_eq "mydu on a single regular file" "1000" "$(field "$out" 'Total size')"
out=$(cd "$T/sub" && "$DT" mydu)
# sub/ holds b (2000) and deep/a_hl (1000, a hard link whose other name is
# outside sub/, so it is still counted once inside this tree): 3000.
check_eq "mydu with no operand uses '.'" "3000" "$(field "$out" 'Total size')"
"$DT" mydu "$TMP/does-not-exist" >"$TMP/o" 2>"$TMP/e"; rc=$?
if [ $rc -eq 1 ] && grep -q "mydu: cannot stat '$TMP/does-not-exist': No such file" "$TMP/e"
then pass "mydu on a missing path: message with path, exit status 1"
else fail "mydu on a missing path" "rc=$rc err=$(cat "$TMP/e")"; fi
"$DT" mydu a b >/dev/null 2>&1; rc1=$?
"$DT" mydu -x   >/dev/null 2>&1; rc2=$?
check_eq "mydu usage errors (too many operands / bad option) exit with 2" "2/2" "$rc1/$rc2"

# Error during traversal: an unreadable sub-directory is reported and the
# traversal continues with everything else.
as_user() {
    if [ "$(id -u)" -eq 0 ]; then
        command -v setpriv >/dev/null 2>&1 || return 127
        setpriv --reuid=65534 --regid=65534 --clear-groups "$@"
    else
        "$@"
    fi
}
U="$TMP/U"; mkdir -p "$U/ok" "$U/locked"
head -c 500 /dev/zero > "$U/ok/f"; head -c 700 /dev/zero > "$U/locked/g"
chmod 755 "$U" "$U/ok"; chmod 644 "$U/ok/f"; chmod 000 "$U/locked"
if as_user "$DT" mydu "$U" >"$TMP/o" 2>"$TMP/e"; rc=$?; [ $rc -eq 127 ]; then
    skip "mydu continues after an unreadable directory" "running as root and setpriv is unavailable"
elif [ "$(id -u)" -eq 0 ] && ! as_user test ! -r "$U/locked" 2>/dev/null; then
    skip "mydu continues after an unreadable directory" "permissions are not enforced here"
else
    err=$(field "$(cat "$TMP/o")" 'Errors'); tot=$(field "$(cat "$TMP/o")" 'Total size')
    if [ "$rc" -eq 1 ] && [ "$err" = "1" ] && [ "$tot" = "500" ] && grep -q "cannot open directory '$U/locked': Permission denied" "$TMP/e"
    then pass "mydu reports an unreadable directory (1 error), keeps going, exit status 1"
    else fail "mydu unreadable directory" "rc=$rc errors=$err total=$tot stderr=$(cat "$TMP/e")"; fi
fi
chmod 755 "$U/locked"

# Resource bound: a 300-level-deep chain with at most 16 open descriptors.
# A recursive implementation that keeps every DIR* open would hit EMFILE.
D="$TMP/DEEP"; mkdir -p "$D"
deep=$(printf 'd/%.0s' $(seq 1 300)); mkdir -p "$D/$deep"; head -c 123 /dev/zero > "$D/${deep}leaf"
out=$( ( ulimit -n 16; "$DT" mydu "$D" ) 2>&1 ); rc=$?
check_eq "depth-300 tree under 'ulimit -n 16': 0 errors, 301 dirs, no EMFILE" "0/301/123/0" \
    "$(field "$out" 'Errors')/$(field "$out" 'Directories')/$(field "$out" 'Total size')/$rc"

# Hash-set growth: 1500 files, each with 2 extra names (4500 names).
S="$TMP/HL"; mkdir -p "$S/d1" "$S/d2" "$S/d3"
( cd "$S/d1" && seq 1 1500 | xargs -I{} sh -c 'head -c 100 /dev/zero > f{}' )
( cd "$S/d1" && seq 1 1500 | xargs -I{} ln f{} ../d2/g{} && seq 1 1500 | xargs -I{} ln f{} ../d3/h{} )
check_eq "4500 names / 1500 inodes: tracked total = 150000"   "150000" "$(field "$("$DT" mydu "$S")" 'Total size')"
check_eq "4500 names / 1500 inodes: -n total = 450000"        "450000" "$(field "$("$DT" mydu -n "$S")" 'Total size')"
check_eq "3000 hard-link names reported as skipped"           "3000"   "$(field "$("$DT" mydu "$S")" 'Hard-link names skipped')"

# ============================================================ resources
echo "== memory / descriptor checks =="
if [ "$HAVE_ASAN" -eq 1 ]; then
    ok=1
    for args in "myls -F -a $T" "myls -F $TMP/BIG" "myls -F /nonexistent" "mydu $T" "mydu -n $T" "mydu $D" "mydu $S" "mydu /nonexistent"; do
        # shellcheck disable=SC2086
        ASAN_OPTIONS=detect_leaks=1 "$TMP/dirtool_asan" $args >/dev/null 2>"$TMP/asan.err"
        if grep -q -e "ERROR: AddressSanitizer" -e "ERROR: LeakSanitizer" -e "runtime error" "$TMP/asan.err"; then
            ok=0; fail "AddressSanitizer/UBSan/LeakSanitizer: $args" "$(head -n 3 "$TMP/asan.err" | tr '\n' ' ')"
        fi
    done
    [ $ok -eq 1 ] && pass "ASan + UBSan + LeakSanitizer: no errors, no leaks (8 scenarios)"
else
    skip "ASan/UBSan run" "compiler has no sanitizer support"
fi
if command -v valgrind >/dev/null 2>&1; then
    ok=1
    for args in "myls -F $T" "mydu $T" "mydu -n $T"; do
        # shellcheck disable=SC2086
        valgrind -q --leak-check=full --errors-for-leak-kinds=all --show-leak-kinds=all \
                 --track-fds=yes --error-exitcode=99 "$DT" $args >/dev/null 2>"$TMP/vg.err"
        if [ $? -eq 99 ] || grep -q "Open file descriptor" "$TMP/vg.err"; then
            ok=0; fail "valgrind: $args" "$(head -n 5 "$TMP/vg.err" | tr '\n' ' ')"
        fi
    done
    [ $ok -eq 1 ] && pass "valgrind: no leaks, no invalid accesses, no leaked descriptors"
else
    skip "valgrind run" "valgrind not installed"
fi

echo
echo "Summary: $PASS passed, $FAIL failed, $SKIP skipped"
[ "$FAIL" -eq 0 ]
