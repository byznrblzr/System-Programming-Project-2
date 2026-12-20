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

# Scenarios 8-10 (links, unlink, benchmark) are added by Student 3.
# Student 2 also has a larger suite: tests/test_dir_manager.sh (41 checks).

echo "Passed: $PASS  Failed: $FAIL"
[ "$FAIL" -eq 0 ]
