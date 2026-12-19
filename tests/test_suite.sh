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

# Scenarios 6-10 (myls, mydu, links, unlink, benchmark) are added by Students 2 and 3.

echo "Passed: $PASS  Failed: $FAIL"
[ "$FAIL" -eq 0 ]
