# shellcheck shell=bash
# Helpers shared by the scripts of .github/tools (sourced: . "$(dirname "$0")/lib.sh").

# os_arch: the Contents/<arch> folder of the OFX bundle binaries of this OS (the OFX spec's
# names, as openfx's cmake/OpenFX.cmake): MacOS, Linux-x86-64, Linux-x86, Linux-<uname -m>, or
# the glob Win* on Windows (Win64, Win-arm64ec, Win-arm64...). Fails on another OS.
os_arch() {
    case "$(uname -s)" in
        Darwin) echo MacOS ;;
        Linux)
            case "$(uname -m)" in
                x86_64|amd64) echo Linux-x86-64 ;;
                i[3-6]86) echo Linux-x86 ;;
                *) echo "Linux-$(uname -m)" ;;
            esac ;;
        # MSYS2: MINGW64_NT-*, UCRT64_NT-*, CLANG64_NT-*, MSYS_NT-*... (also Git for Windows' bash)
        *_NT-*) echo 'Win*' ;;
        *) return 1 ;;
    esac
}

# ofx_binaries ARCH [DIR...]: prints the plug-in binaries (*.ofx.bundle/Contents/ARCH/*.ofx) under
# the DIRs (default: the current directory), e.g. a CMake install prefix, one per line, sorted.
# Skips the openfx submodule (not our plug-ins) and DebugProxy.ofx.bundle (debug builds only),
# which wraps the plug-in named by $OFX_DEBUGPROXY_BINARY.
ofx_binaries() {
    local arch=$1
    shift
    find "${@:-.}" \( -path ./openfx -o -name DebugProxy.ofx.bundle \) -prune -o \
         -path "*.ofx.bundle/Contents/$arch/*.ofx" -print | sort
}

# The OS (uname -s), once per script that sources this file: run_with_timeout runs once per render.
_lib_uname=$(uname -s)

# run_with_timeout SECONDS COMMAND [ARG...]: exec COMMAND, killed by SIGALRM (exit status 142)
# after SECONDS (perl's alarm survives exec). It replaces the calling shell: call it in a
# subshell, ( run_with_timeout ... ). Linux and macOS (needs perl). On Windows (MSYS2 or Git for
# Windows' bash), a signal from bash does not reliably stop a native program (e.g. hostDemo.exe),
# so COMMAND runs with a watchdog instead (run_with_watchdog), with the same exit status 142.
run_with_timeout() {
    case "$_lib_uname" in
        *_NT-*) run_with_watchdog "$@"; exit $? ;;
    esac
    exec perl -e 'alarm shift; exec @ARGV or die "$!\n"' "$@"
}

# run_with_watchdog SECONDS COMMAND [ARG...]: run COMMAND, and return its exit status; after
# SECONDS, kill it with its child processes (kill_tree) and return 142 (the callers report the
# timeout: they know the time limit and where the log is). No polling while it runs: bash waits
# for COMMAND or a "sleep SECONDS", whichever ends first (wait -n -p: bash 5.1, as MSYS2's and Git
# for Windows'; an older bash runs COMMAND without a time limit). After the kill, it waits at most
# about _lib_kill_wait seconds (10) for COMMAND to end, then returns 142 anyway, with a message (on
# Windows, each "sleep 0.1" of that wait costs a fork: 13 to 20 s in all). So a process that could
# not be killed does not block this function. It still blocks a caller that reads COMMAND's output
# through a pipe or $(...), which waits for the end of the output (the process keeps the pipe
# open): send that output to a file instead, as smoketest.sh and rendertest.sh do.
# SECONDS is read as perl's alarm reads it (run_with_timeout elsewhere): 0 or a non-number means
# no time limit.
run_with_watchdog() {
    local secs=$1 pid wpid first status
    shift
    # as perl's alarm: the leading digits of SECONDS (10abc, 2.5: 10, 2), and no time limit if they
    # are 0 or missing (0, abc, -5, empty)
    secs=${secs#"${secs%%[![:space:]]*}"}
    secs=${secs%%[!0-9]*}
    secs=${secs#"${secs%%[!0]*}"}
    if [ -z "$secs" ] ||
           [ "${BASH_VERSINFO[0]}" -lt 5 ] || { [ "${BASH_VERSINFO[0]}" = 5 ] && [ "${BASH_VERSINFO[1]}" -lt 1 ]; }; then
        "$@"
        return
    fi
    "$@" &
    pid=$!
    sleep "$secs" &
    wpid=$!
    # (each wait and kill in a || list: a caller with errexit would otherwise leave here when
    # COMMAND fails, when the sleep has already ended, or when the killed process is reaped, with
    # the sleep or COMMAND still running)
    status=0
    wait -n -p first "$pid" "$wpid" || status=$?
    if [ "$first" = "$pid" ]; then
        kill "$wpid" 2> /dev/null || true
        wait "$wpid" 2> /dev/null || true
        return "$status"
    fi
    kill_tree "$pid"
    local n=0
    while kill -0 "$pid" 2> /dev/null && [ $n -lt $(( ${_lib_kill_wait:-10} * 10 )) ]; do
        sleep 0.1
        n=$((n + 1))
    done
    if kill -0 "$pid" 2> /dev/null; then
        echo "run_with_watchdog: $1 (pid $pid) did not end ${_lib_kill_wait:-10}s after the kill: not waited for" >&2
        # (what each taskkill said, to tell a refused kill from a process that could not end)
        [ -z "$_lib_kill_log" ] || printf '%s' "$_lib_kill_log" >&2
    else
        wait "$pid" 2> /dev/null || true
    fi
    return 142
}

# kill_tree PID: kill the process PID (a child of this shell). On Windows, with its child
# processes, by taskkill /F /T (TerminateProcess) on its Windows process ID: a native program
# ignores the signals that MSYS2 emulates. The Windows process ID is read from /proc/PID/winpid
# and from ps (MSYS2's and Git for Windows': [status] PID PPID PGID WINPID ...), which also gives
# the MSYS2 children of PID (e.g. a shell between PID and the native program), killed the same
# way; a failed lookup is reported on stderr. Elsewhere, only PID, with SIGKILL (not its
# children: run_with_timeout uses perl's alarm there, and this is only its Windows fallback).
kill_tree() {
    local winpids w out st
    _lib_kill_log=
    case "$_lib_uname" in
        *_NT-*)
            # (|| true: a failing ps must not leave a caller with errexit before taskkill. awk, not
            # sort, removes the duplicates: Windows has its own sort.exe, maybe first in PATH)
            winpids=$( { cat "/proc/$1/winpid" 2> /dev/null
                         ps 2> /dev/null | awk -v p="$1" '
                             $1 !~ /^[0-9]+$/ { $1 = ""; $0 = $0 }  # a status letter (I, S, O...)
                             $1 == p || $2 == p { print $4 }'; } |
                           awk 'NF && !seen[$1]++') || true
            if [ -z "$winpids" ]; then
                echo "kill_tree: no Windows process ID for pid $1 (/proc/$1/winpid, ps)" >&2
            fi
            for w in $winpids; do
                # (its output and status in _lib_kill_log, which run_with_watchdog prints if the
                # process outlives the kill)
                st=0
                out=$(MSYS2_ARG_CONV_EXCL='*' taskkill /F /T /PID "$w" 2>&1) || st=$?
                _lib_kill_log+="kill_tree: taskkill /F /T /PID $w: exit status $st${out:+: $(printf '%s' "$out" | tr -d '\r' | tr '\n' ' ')}"$'\n'
            done
            kill -KILL "$1" 2> /dev/null || true
            ;;
        *) kill -KILL "$1" 2> /dev/null || true ;;
    esac
    return 0
}

# sha256_of FILE: the SHA256 of FILE (sha256sum, or macOS's shasum)
sha256_of() {
    if command -v sha256sum > /dev/null; then
        sha256sum "$1" | cut -d' ' -f1
    else
        shasum -a 256 "$1" | cut -d' ' -f1
    fi
}

# gpu_probe_ok FILE: whether FILE, the output (stdout and stderr) of
#   hostDemo --no-std-paths --gpu=opengl -p <a plug-in that doesn't exist>
# says that hostDemo renders with OpenGL here (rendertest.sh, smoketest.sh). An older hostDemo
# rejects the option, one built without OFX_HOSTSUPPORT_OPENGL says so, one without a context
# warns: each prints an "Error:" or "Warning:" line that names --gpu. A capable one only prints
# the "Error: plug-in ... not found" line. Only hostDemo's own lines are matched, so that a
# wrapper that echoes the command line (e.g. a debugger) doesn't change the result.
gpu_probe_ok() {
    ! grep -q -E -e '^(Error|Warning): .*--gpu' "$1" && grep -q -E -e '^Error: plug-in .* not found' "$1"
}

# gpu_probe_why FILE: hostDemo's lines of FILE that say why it doesn't render with OpenGL
gpu_probe_why() {
    grep -E -e '^(Error|Warning): .*--gpu' "$1" || true
}

# shadertoy_presets BUNDLE: the presets of the Shadertoy.ofx.bundle BUNDLE, one "INDEX|NAME" line
# each, INDEX being the option of its "Load from Preset" choice (imageShaderPreset; 0 is "No
# preset"). As the plug-in's presetsFromDir: the lines of Contents/Resources/presets/default/
# Shadertoy.txt that don't start with "#" and have two quoted strings (the name and the file),
# whose file exists, the first one of each file only. A line that the plug-in skips though it
# isn't a comment or blank (fewer than four quotes, or a missing file) gets a warning on stderr.
shadertoy_presets() {
    local dir=$1/Contents/Resources/presets/default line rest name file i=0 n=0 seen=' '
    [ -f "$dir/Shadertoy.txt" ] || { echo "shadertoy_presets: no $dir/Shadertoy.txt" >&2; return 1; }
    while IFS= read -r line || [ -n "$line" ]; do
        line=${line%$'\r'}
        n=$((n + 1))
        case "$line" in
            '#'*|'') continue ;;
            *'"'*'"'*'"'*'"'*) ;;
            *) case "$line" in *[![:space:]]*)
                   echo "warning: Shadertoy.txt:$n is not a preset (two quoted strings): $line" >&2 ;;
               esac
               continue ;;
        esac
        rest=${line#*\"} name=${rest%%\"*} rest=${rest#*\"} rest=${rest#*\"} file=${rest%%\"*}
        [ -f "$dir/$file" ] || { echo "warning: Shadertoy.txt:$n: no file $file" >&2; continue; }
        case "$seen" in *" /$file/ "*) continue ;; esac
        seen="$seen/$file/ "
        i=$((i + 1))
        echo "$i|$name"
    done < "$dir/Shadertoy.txt"
}
