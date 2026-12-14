#!/bin/bash
# Check that a Ninja build tree compiles every plug-in for x86-64-v2, the baseline of Natron's
# x86-64 packages (openfx's OFX_X86_64_V2): every compile command of the plug-in binaries
# (*.ofx: their own sources and openfx::Support's) has FLAG, /arch:SSE4.2 (MSVC) or
# -march=x86-64-v2 (GCC, Clang). An openfx without OFX_X86_64_V2 ignores the option, which this
# check catches. Run after configuring; needs ninja.
#   .github/tools/check-x86-64-v2.sh BUILDDIR FLAG
set -eo pipefail
[ $# = 2 ] || { echo "Usage: $0 BUILDDIR FLAG"; exit 2; }
b=$1 flag=$2
# the plug-in binaries (not their phony aliases)
ofx=()
while IFS= read -r f; do ofx+=("$f"); done < <(ninja -C "$b" -t targets all | tr -d '\r' |
    awk -F': ' '$1 ~ /\.ofx$/ && $2 != "phony" {print $1}')
[ ${#ofx[@]} -gt 0 ] || { echo "ERROR: $b: no plug-in binary (*.ofx) to build"; exit 1; }
# the objects linked into them: their explicit and implicit inputs (ninja -t query; not the
# order-only ones, e.g. plugin-unload-test, a host program), and those of the static libraries
# among them (openfx::Support), whose compile commands are the last command of each object
# (ninja -t commands -s). CMake's Ninja rules end a compile command with "-c <source>".
inputs() {
    ninja -C "$b" -t query "$@" | tr -d '\r' |
        awk '/^  input:/ {i = 1; next} /^  outputs:/ {i = 0} i && $1 != "||" {print $NF}'
}
objects=() libs=() seen=" "
queue=("${ofx[@]}")
while [ ${#queue[@]} -gt 0 ]; do
    next=()
    while IFS= read -r f; do
        case "$seen" in *" $f "*) continue ;; esac
        seen="$seen$f "
        case "$f" in
            *.o|*.obj) objects+=("$f") ;;
            *.a|*.lib) libs+=("$f"); next+=("$f") ;;
        esac
    done < <(inputs "${queue[@]}")
    queue=(${next[@]+"${next[@]}"})
done
# one command per object; each must be a compile of an unquoted source path, else the check fails
# rather than leave the object unchecked (another rule layout, a quoted path with spaces)
commands=$(ninja -C "$b" -t commands -s "${objects[@]}" | tr -d '\r')
compiles=$(printf '%s\n' "$commands" | grep -E -- ' -c [^ "]+\.(c|cc|cpp|cxx|m|mm)$' || true)
n=$(printf '%s' "$compiles" | grep -c . || true)
missing=$(printf '%s' "$compiles" | grep -v -F -- " $flag " || true)
nmissing=$(printf '%s' "$missing" | grep -c . || true)
echo "$b: ${#ofx[@]} plug-in binaries, ${#libs[@]} static libraries, ${#objects[@]} objects," \
    "$n compile commands, $nmissing without $flag"
[ "$n" -gt 0 ] || { echo "ERROR: $b: no compile command found"; exit 1; }
if [ "$n" -ne ${#objects[@]} ]; then
    # (sed -n, not head: head's early exit would kill the pipeline, under pipefail, before ERROR)
    printf '%s\n' "$commands" | grep -v -E -- ' -c [^ "]+\.(c|cc|cpp|cxx|m|mm)$' | sed -n '1,20p' || true
    echo "ERROR: $b: ${#objects[@]} objects but $n compile commands of the form \"... -c <source>\" (above: the others)"
    exit 1
fi
if [ -n "$missing" ]; then
    printf '%s\n' "$missing" | sed -n '1,20s/.* -c /  /p'
    echo "ERROR: $b: compile commands without $flag (OFX_X86_64_V2=ON, with an openfx that has it?)"
    exit 1
fi
