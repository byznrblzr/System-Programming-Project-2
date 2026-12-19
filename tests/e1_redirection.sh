#!/bin/bash
# Experiment E1 (RQ1 / H4): effect of the order of redirection operators.
# Runs the same redirections in minishell and in bash (reference) inside a
# temporary directory and reports where stdout and stderr ended up.
# Usage: tests/e1_redirection.sh [path-to-minishell]

MINISHELL=${1:-"$(cd "$(dirname "$0")/.." && pwd)/minishell"}
[ -x "$MINISHELL" ] || { echo "minishell not found: $MINISHELL (run make first)"; exit 2; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

# A command that writes one line to stdout (OUT) and one line to stderr (ERR).
CMD="sh -c 'echo OUT; echo ERR >&2'"
SCENARIOS=(
    "> out.txt"
    "2> out.txt"
    "> out.txt 2>&1"
    "2>&1 > out.txt"
    "2>&1"
    "> out.txt 2> err.txt"
)

# Where did the word $1 end up? (screen, out.txt, err.txt or lost)
where() {
    if grep -q "$1" screen.txt 2>/dev/null; then echo screen
    elif grep -q "$1" out.txt 2>/dev/null; then echo out.txt
    elif grep -q "$1" err.txt 2>/dev/null; then echo err.txt
    else echo lost
    fi
}

# $1 = minishell|bash, $2 = redirection text. Prints one result string.
run_case() {
    local dir="$WORK/$1"
    rm -rf "$dir"
    mkdir -p "$dir"
    cd "$dir" || exit 2
    local line="$CMD $2"
    if [ "$1" = minishell ]; then
        printf '%s\nexit\n' "$line" | "$MINISHELL" 2>&1 | sed 's/minishell> //g' > screen.txt
    else
        bash -c "$line" > screen.txt 2>&1
    fi
    local content="(no file)"
    [ -f out.txt ] && content=$(tr '\n' ' ' < out.txt)
    echo "stdout=$(where OUT), stderr=$(where ERR), out.txt=[${content% }]"
}

fail=0
echo "| Redirections after the command | minishell | bash (reference) | Result |"
echo "|---|---|---|---|"
for s in "${SCENARIOS[@]}"; do
    m=$(run_case minishell "$s")
    b=$(run_case bash "$s")
    if [ "$m" = "$b" ]; then r=PASS; else r=FAIL; fail=1; fi
    echo "| \`$s\` | $m | $b | $r |"
done
exit $fail
