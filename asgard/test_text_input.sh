#!/bin/sh
# Host test of asgard/peanuts_linux.c's software keyboard (text_input): the game's keyboard goes to Asgard's thor_text_input.py, here a stand-in
# script. Its stdout with exit 0 is the text (the host gets 1), exit 1 is a cancel (0, empty text), any other exit a failure treated as cancel; a text
# longer than the host's buffer is cut. The arguments are the helper's: --title (the guide when there is no title), --initial, --max, --min.
#   sh asgard/test_text_input.sh
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# the function alone, with the helper's path pointed at the stand-in
sed -n '/^\/\/ ---------- The software keyboard/,/^\/\/ ---------- Closing/p' "$HERE/peanuts_linux.c" | sed "s#/usr/share/asgard/thor_text_input.py#$T/helper#" > "$T/ti.c"
cat > "$T/main.c" <<'C'
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "ti.c"
int main(int argc, char **argv) {
    char out[8]; int cap = argc > 2 ? 8 : (int)sizeof out;
    int r = text_input(NULL, argv[1], "", "the guide", "Ash", 12, 1, out, cap);
    printf("%d [%s]\n", r, out);
    return 0;
}
C
cc -o "$T/t" "$T/main.c" -I"$T"
fail() { echo "FAIL: $*" >&2; exit 1; }
helper() { printf '#!/bin/sh\nprintf "%%s\\n" "$@" > "%s/args"\n%s\n' "$T" "$1" > "$T/helper"; chmod +x "$T/helper"; }
helper 'printf Chaos; exit 0'
[ "$("$T/t" "What is your name?")" = "1 [Chaos]" ] || fail "OK: $("$T/t" "What is your name?")"
[ "$(cat "$T/args")" = "$(printf -- '--title=What is your name?\n--initial=Ash\n--max=12\n--min=1')" ] || fail "args: $(cat "$T/args")"
"$T/t" "" > /dev/null; command grep -qx -- '--title=the guide' "$T/args" || fail "no title: the guide"
helper 'printf Chaosruler; exit 0'
[ "$("$T/t" x cut)" = "1 [Chaosru]" ] || fail "cut to the buffer: $("$T/t" x cut)"
helper 'printf partial; exit 1'
[ "$("$T/t" x)" = "0 []" ] || fail "cancel: $("$T/t" x)"
helper 'exit 2'
[ "$("$T/t" x 2>"$T/err")" = "0 []" ] || fail "failed"
command grep -q 'failed (status' "$T/err" || fail "a failure is logged"
rm "$T/helper"
[ "$("$T/t" x 2>"$T/err")" = "0 []" ] && command grep -q 'cannot run' "$T/err" || fail "no helper: cancel, logged"
echo ok
