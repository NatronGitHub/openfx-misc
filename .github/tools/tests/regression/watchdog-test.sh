#!/usr/bin/env bash
# Regression test of lib.sh's run_with_watchdog and kill_tree, the per-render time limit of
# smoketest.sh and rendertest.sh on Windows, offline. It runs on Linux or macOS: the Windows path
# is forced (_lib_uname), and ps and taskkill are stubs. The stub ps prints this system's processes
# in the MSYS2 format ([status] PID PPID PGID WINPID ...), with WINPID = PID + 1000000, and the
# stub taskkill kills PID = WINPID - 1000000.
# What it checks, each in a shell with errexit, as a caller with set -e:
# - COMMAND's exit status when it ends first (0 and 3), never the status of the watchdog's kill
#   or wait;
# - a timeout gives 142;
# - without /proc/PID/winpid (always the case here), kill_tree takes the Windows process ID of the
#   command, and of its MSYS2 children, from ps, and kills them all: nothing is left running;
# - when ps finds no Windows process ID, kill_tree says so;
# - a command that survives the kill (kill_tree stubbed out) does not block: 142 after the bound
#   (_lib_kill_wait), with a message;
# - a command that survives a kill that taskkill refused: the message also gives what taskkill said
#   and its exit status.
# Usage: .github/tools/tests/regression/watchdog-test.sh (from anywhere). Needs bash 5.1 or later
# first in PATH (on macOS, e.g. MacPorts' bash), and ps with -A -o, awk and pgrep.
set -eo pipefail

lib=$(cd "$(dirname "$0")/../.." && pwd)/lib.sh
if [ "${BASH_VERSINFO[0]}" -lt 5 ] || { [ "${BASH_VERSINFO[0]}" = 5 ] && [ "${BASH_VERSINFO[1]}" -lt 1 ]; }; then
    echo "watchdog-test.sh: needs bash 5.1 or later (wait -n -p), this is $BASH_VERSION"
    exit 1
fi
work=$(mktemp -d "${TMPDIR:-/tmp}/watchdog-test.XXXXXX")
trap 'pkill -f "$work/nap" 2> /dev/null || true; rm -rf "$work"' EXIT
mkdir "$work/bin"
cat > "$work/bin/ps" <<'EOF'
#!/bin/bash
echo "      PID    PPID    PGID     WINPID   TTY         UID    STIME COMMAND"
/bin/ps -A -o pid=,ppid=,pgid= | while read -r p pp pg; do
    printf 'I %8s %7s %7s %10s  ?  1000 10:00:00 /usr/bin/x\n' "$p" "$pp" "$pg" $((p + 1000000))
done
EOF
cat > "$work/bin/taskkill" <<'EOF'
#!/bin/bash
echo "taskkill $*" >> "$TASKKILL_LOG"
while [ $# -gt 0 ]; do
    [ "$1" != /PID ] || kill -KILL $(($2 - 1000000)) 2> /dev/null || true
    shift
done
EOF
chmod +x "$work/bin/ps" "$work/bin/taskkill"
export TASKKILL_LOG=$work/taskkill.log
# a sleep under a unique name, to find the processes left behind
nap=$work/nap$$
ln -s "$(command -v sleep)" "$nap"

fail=0
# check NAME EXPECTED-STATUS MAX-SECONDS PATTERN SCRIPT: runs SCRIPT (after sourcing lib.sh, with
# errexit, the Windows path and the stubs) and checks its last line ("status N"), its duration and,
# if PATTERN is not empty, that its output matches PATTERN
check() {
    local name=$1 want=$2 max=$3 pattern=$4 start out got
    start=$SECONDS
    out=$(PATH=$work/bin:$PATH bash -c "set -eo pipefail; . '$lib'; _lib_uname=MINGW64_NT-10.0
st=0; $5 || st=\$?; echo \"status \$st\"" 2>&1) || true
    got=$(printf '%s\n' "$out" | sed -n 's/^status //p' | tail -n 1)
    if [ "$got" != "$want" ]; then
        echo "FAIL $name: status '$got', expected $want"; printf '%s\n' "$out" | sed 's/^/  | /'; fail=1
    elif [ $((SECONDS - start)) -gt "$max" ]; then
        echo "FAIL $name: took $((SECONDS - start))s, more than ${max}s"; fail=1
    elif [ -n "$pattern" ] && ! printf '%s\n' "$out" | grep -q -- "$pattern"; then
        echo "FAIL $name: no line matches '$pattern'"; printf '%s\n' "$out" | sed 's/^/  | /'; fail=1
    else
        echo "ok   $name (status $got)"
    fi
}

check success 0 5 '' "run_with_watchdog 5 true"
check failure 3 5 '' "run_with_watchdog 5 sh -c 'exit 3'"
# the command and the watchdog's sleep end at about the same time: 0 or 142, never 1 (the kill of
# an ended sleep)
tie_fail=0
for i in 1 2 3 4 5; do
    out=$(PATH=$work/bin:$PATH bash -c "set -e; . '$lib'; _lib_uname=MINGW64_NT-10.0; run_with_watchdog 1 sleep 1" 2>&1) &&
        s=0 || s=$?
    case $s in
        0|142) ;;
        *) echo "FAIL tie $i: status $s"; printf '%s\n' "$out" | sed 's/^/  | /'; fail=1 tie_fail=1 ;;
    esac
done
[ $tie_fail = 1 ] || echo "ok   tie (a command that ends with the time limit, 5 times)"
: > "$TASKKILL_LOG"
check timeout 142 8 '' \
      "run_with_watchdog 2 bash -c '$nap 61 & $nap 62; wait'"
sleep 1
if pgrep -f "$nap" > /dev/null; then
    echo "FAIL timeout: processes left: $(pgrep -fl "$nap" | tr '\n' ' ')"; fail=1
    pkill -f "$nap" || true
elif [ "$(wc -l < "$TASKKILL_LOG")" -lt 2 ]; then
    echo "FAIL timeout: taskkill was not called for the command and its child:"; cat "$TASKKILL_LOG"; fail=1
else
    echo "ok   timeout: the command and its child killed by taskkill (from ps), none left"
fi
check no-winpid 142 8 'no Windows process ID' "ps() { :; }; run_with_watchdog 1 $nap 63"
# (its output goes elsewhere: a process that survives keeps the pipe of $(...) open, see lib.sh)
check unkillable 142 9 'did not end 2s after the kill' \
      "kill_tree() { :; }; _lib_kill_wait=2; run_with_watchdog 1 sh -c 'exec $nap 64 > /dev/null 2>&1'"
# a process that outlives a kill that taskkill refused: what taskkill said, and its status
check refused 142 9 'taskkill /F /T /PID .*: exit status 5: ERROR: Access is denied' \
      "taskkill() { echo 'ERROR: Access is denied.'; return 5; }; kill() { [ \"\$1\" = -KILL ] || builtin kill \"\$@\"; }; _lib_kill_wait=2; run_with_watchdog 1 sh -c 'exec $nap 65 > /dev/null 2>&1'"
pkill -f "$nap" || true

[ $fail = 0 ] && echo "all cases passed"
exit $fail
