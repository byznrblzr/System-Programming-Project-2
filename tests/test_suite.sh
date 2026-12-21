#!/bin/bash
# Automated tests for minishell. Runs in a temporary directory, needs no root
# and does not touch the user's files. Prints PASS/FAIL for every scenario.
# Usage: tests/test_suite.sh [path-to-minishell]

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MINISHELL=${1:-"$ROOT/minishell"}
DATA="$ROOT/tests/testdata"
EXPECTED="$ROOT/tests/expected"

[ -x "$MINISHELL" ] || { echo "minishell not found: $MINISHELL (run make first)"; exit 2; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 2
cp "$DATA"/* . 2>/dev/null

PASS=0
FAIL=0

# report NAME STATUS  (STATUS 0 = passed)
report() {
    if [ "$2" -eq 0 ]; then
        echo "PASS: $1"
        PASS=$((PASS + 1))
    else
        echo "FAIL: $1"
        FAIL=$((FAIL + 1))
    fi
}

# Feed each argument to minishell as one command line, then "exit".
# Prints what appeared on the screen (stdout+stderr) without the prompts.
msh() {
    printf '%s\n' "$@" exit | "$MINISHELL" 2>&1 | sed 's/minishell> //g'
}

BOTH="sh -c 'echo OUT; echo ERR >&2'"   # writes OUT to stdout, ERR to stderr

# 1. External command is executed and the shell waits for the child.
out=$(msh "sh -c 'sleep 0.2; echo child-done'" "echo after")
[ "$out" = "$(printf 'child-done\nafter')" ]
report "1  external command and waitpid" $?

# 2. Write (>) and append (>>).
rm -f out.txt
msh "echo test > out.txt" "echo more >> out.txt" > /dev/null
diff -q out.txt "$EXPECTED/append_result.txt" > /dev/null
report "2  > and >> redirection" $?

# 3. Standard input redirection.
out=$(msh "cat < input.txt")
[ "$out" = "$(cat "$EXPECTED/input_cat.txt")" ]
report "3  < redirection" $?

# 4a. command > out.txt 2>&1 : both streams in the file, nothing on screen.
rm -f out.txt
screen=$(msh "$BOTH > out.txt 2>&1")
[ -z "$screen" ] && [ "$(cat out.txt)" = "$(printf 'OUT\nERR')" ]
report "4a > out.txt 2>&1 (both to file)" $?

# 4b. command 2>&1 > out.txt : stderr stays on screen, stdout in the file.
rm -f out.txt
screen=$(msh "$BOTH 2>&1 > out.txt")
[ "$screen" = "ERR" ] && [ "$(cat out.txt)" = "OUT" ]
report "4b 2>&1 > out.txt (stderr on screen)" $?

# 5. N> redirection with fd 3 and fd 9.
msh "sh -c 'echo to-fd3 >&3' 3> f3.txt" "sh -c 'echo to-fd9 >&9' 9> f9.txt" > /dev/null
[ "$(cat f3.txt)" = "to-fd3" ] && [ "$(cat f9.txt)" = "to-fd9" ]
report "5  3> and 9> redirection" $?

# Extra: errors are reported and the shell keeps running.
out=$(msh "echo hi >" "olmayankomut" "cat < yok.txt" "echo alive")
[ "$(echo "$out" | tail -n 1)" = "alive" ]
report "E  errors do not stop the shell" $?

# Extra: quotes make one argument.
out=$(msh "echo \"a   b\"")
[ "$out" = "a   b" ]
report "Q  quoted argument" $?

# Extra: a line longer than 1023 characters is rejected, the shell keeps running.
long=$(printf 'echo %01100d' 0)
out=$(msh "$long" "echo alive")
[ "$(echo "$out" | tail -n 1)" = "alive" ] && echo "$out" | grep -q "line too long"
report "L  over-long line rejected, shell continues" $?

# Extra: cd changes the shell's own directory; a failed cd does not stop it.
mkdir -p tcd
out=$(msh "cd tcd" "pwd")
case "$out" in */tcd) r=0 ;; *) r=1 ;; esac
report "C1 cd changes the working directory" $r
out=$(msh "cd no_such_dir" "echo alive")
[ "$(echo "$out" | tail -n 1)" = "alive" ] && echo "$out" | grep -q "cd: no_such_dir"
report "C2 failed cd reports an error and the shell continues" $?

# 6. myls -F classifies directory / executable / symlink (Student 2's module).
mkdir -p t6/dir && echo hello > t6/f && ln t6/f t6/hard && ln -s f t6/sym
printf '#!/bin/sh\n' > t6/prog && chmod +x t6/prog
out=$(msh "myls -F t6")
[ "$out" = "$(printf 'dir/\nf\nhard\nprog*\nsym@')" ]
report "6  myls -F classification (/ * @)" $?

# 7. mydu counts a hard-linked file once; mydu -n counts it twice.
out=$(msh "mydu t6")
out_n=$(msh "mydu -n t6")
[ "$(echo "$out"   | grep 'Total size')" = "Total size              : 16 bytes (16 B)" ] &&
[ "$(echo "$out_n" | grep 'Total size')" = "Total size              : 22 bytes (22 B)" ]
report "7  mydu hard-link tracking (16 B vs 22 B with -n)" $?

# 8. Hard links, symbolic links, readlink, chmod, umask, unlink (Student 3's module).
mkdir -p t8 && echo data > t8/orig
msh "mylink t8/orig t8/hard" "mysymlink orig t8/sym" > /dev/null
[ "$(stat -c %i t8/orig)" = "$(stat -c %i t8/hard)" ] && [ "$(stat -c %h t8/orig)" = 2 ] &&
[ -L t8/sym ] && [ "$(cat t8/sym)" = "data" ]
report "8a mylink/mysymlink (same inode, link count 2, symlink resolves)" $?

out=$(msh "myreadlink t8/sym")
[ "$out" = "orig" ]
report "8b myreadlink prints the stored target" $?

msh "mychmod 640 t8/orig" > /dev/null
[ "$(stat -c %a t8/orig)" = 640 ]
report "8c mychmod 640" $?

# The mask must survive into later commands: '> file' asks for 0644, mkdir for 0777.
out=$(msh "myumask 077" "echo x > t8/new" "mkdir t8/newdir" "myumask")
[ "$(stat -c %a t8/new)" = 600 ] && [ "$(stat -c %a t8/newdir)" = 700 ] &&
echo "$out" | grep -qx "0077"
report "8d myumask 077 inherited by later commands (file 600, dir 700)" $?

msh "myunlink t8/hard" > /dev/null
[ ! -e t8/hard ] && [ -e t8/orig ] && [ "$(stat -c %h t8/orig)" = 1 ]
report "8e myunlink removes one name (link count back to 1)" $?

out=$(msh "myreadlink t8/orig" "mylink no_such_file t8/x" "mychmod 9x9 t8/orig" "echo alive")
[ "$(echo "$out" | tail -n 1)" = "alive" ] &&
echo "$out" | grep -q "Not a symbolic link" &&
echo "$out" | grep -q "mylink: cannot create hard link" &&
echo "$out" | grep -q "mychmod: invalid mode"
report "8f link errors are reported and the shell continues" $?

# 9. unlink() while the file is open: the name disappears, the data stays readable.
out=$(msh "myunlinkdemo t9.tmp")
echo "$out" | grep -q "RESULT: PASS" && [ ! -e t9.tmp ]
report "9  data readable through an open fd after unlink()" $?

# 10. mycat_bench: all four methods produce copies identical to the source.
# A small random source keeps the test fast (the 20 MiB runs are in tests/exp_copy_bench.py).
head -c 300000 /dev/urandom > src.bin
printf 'old target from an earlier run, longer than nothing\n' > cp.A   # must be recreated
out=$(msh "mycat_bench src.bin cp")
r=0
echo "$out" | grep -q "10 of 10 copies identical" || r=1
for f in cp.A cp.B128 cp.B1024 cp.B8192 cp.B65536 cp.C cp.D128 cp.D1024 cp.D8192 cp.D65536; do
    cmp -s src.bin "$f" || { echo "   $f differs from the source"; r=1; }
done
report "10a mycat_bench: 10 copies (A, B x4, C, D x4) identical, old target recreated" $r

msh "mycat_bench -m D -b 8K src.bin one.bin" > /dev/null
cmp -s src.bin one.bin
report "10b mycat_bench -m D -b 8K makes one identical copy" $?

cp src.bin keep.bin
out=$(msh "mycat_bench -m B -b 128 keep.bin keep.bin" "mycat_bench -m B src.bin x" "echo alive")
cmp -s src.bin keep.bin && echo "$out" | grep -q "same file" &&
echo "$out" | grep -q "needs a buffer size" && [ "$(echo "$out" | tail -n 1)" = "alive" ]
report "10c mycat_bench refuses source==target and a missing -b" $?
# Student 2 also has a larger suite: tests/test_dir_manager.sh (41 checks).

echo "Passed: $PASS  Failed: $FAIL"
[ "$FAIL" -eq 0 ]
