#!/bin/bash
# Regression test of .github/tools/crc-compare.sh (#485), offline: rendertest.sh is a stub that
# copies hand-made RENDERTEST_KEEP directories (a status and a report.json per render), so no
# plug-in or hostDemo is needed.
# What it checks:
# - the same CRC32s on both sides: exit status 0;
# - another CRC32 for one render: exit status 1, and that render is reported as DIFF;
# - two kept renders of one run with the same "label (depth)" (they would merge into one entry,
#   and one of them would never be compared): exit status 2, with both directories named.
# Usage: .github/tools/tests/regression/crc-compare-test.sh (from anywhere; needs bash, python3
# and grep)
set -eo pipefail

src=$(cd "$(dirname "$0")/../.." && pwd)/crc-compare.sh
work=$(mktemp -d "${TMPDIR:-/tmp}/crc-compare-test.XXXXXX")
trap 'rm -rf "$work"' EXIT

# crc-compare.sh runs the rendertest.sh next to it: a copy of it next to the stub
mkdir -p "$work/tools"
cp "$src" "$work/tools/crc-compare.sh"
cat > "$work/tools/rendertest.sh" <<'EOF'
#!/bin/bash
# stub: the "install prefix" $1 holds the kept renders in keep/
mkdir -p "$RENDERTEST_KEEP"
cp -R "$1/keep/." "$RENDERTEST_KEEP/"
echo "rendertest: stub, $(ls "$1/keep" | wc -l | tr -d ' ') renders kept"
EOF
chmod +x "$work/tools/crc-compare.sh" "$work/tools/rendertest.sh"

# keep PREFIX DIR LABEL CRC32: a kept render that passed its checks, with one output at time 0
keep() {
    mkdir -p "$1/keep/$2"
    printf '%s|ok=1\n' "$3" > "$1/keep/$2/status"
    printf '{"renders": [{"time": 0, "view": 0, "output": {"crc32": "%s"}}]}\n' "$4" \
        > "$1/keep/$2/report.json"
}

fail=0
# check NAME EXPECTED-STATUS [PATTERN]: runs crc-compare.sh on $work/NAME/{old,new}
check() {
    local status=0
    (cd "$work" && tools/crc-compare.sh "$1/old" "$1/new") > "$work/$1.log" 2>&1 || status=$?
    if [ "$status" -ne "$2" ]; then
        echo "FAIL $1: exit status $status, expected $2"; cat "$work/$1.log"; fail=1
    elif [ -n "$3" ] && ! grep -q -- "$3" "$work/$1.log"; then
        echo "FAIL $1: no line matches $3"; cat "$work/$1.log"; fail=1
    else
        echo "ok   $1 (exit status $status)"
    fi
}

for side in old new; do
    keep "$work/same/$side" 0001_A_byte_ 'A (byte)' 1111
    keep "$work/same/$side" 0002_B_byte_ 'B (byte)' 2222
done
check same 0 '2 renders compared (2 identical'

keep "$work/diff/old" 0001_A_byte_ 'A (byte)' 1111
keep "$work/diff/new" 0001_A_byte_ 'A (byte)' 1112
check diff 1 '^DIFF     A (byte): time 0 view 0: 1111 -> 1112'

# two cases labelled A in the new run: the second one renders differently
keep "$work/dup/old" 0001_A_byte_ 'A (byte)' 1111
keep "$work/dup/new" 0001_A_byte_ 'A (byte)' 1111
keep "$work/dup/new" 0002_A_byte_ 'A (byte)' 3333
check dup 2 "0002_A_byte_: the render 'A (byte)' is also kept in .*0001_A_byte_"

exit $fail
