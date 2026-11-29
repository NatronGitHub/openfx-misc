#!/bin/bash
# Regression test of .github/tools/check-cimg-patches.sh (#457), offline: curl and git are stubs
# that answer from fixtures, and the script runs in a fixture source tree.
# What it checks:
# - when openfx-gmic has no patch scripts left (its patches/ directory is gone, or has no
#   cimg-*.sh or pocketfft-*.sh), the check passes if openfx-gmic's CIMG_PATCHES and
#   POCKETFFT_PATCHES are both empty, as ours, and fails if either of them lists a patch;
# - it fails when the listing call itself fails (an HTTP error, or a curl network error);
# - with scripts, it passes when ours are the same, and reports a drift when one is missing here.
# Usage: .github/tools/tests/regression/check-cimg-patches-test.sh (from anywhere; needs bash, sed,
# grep, cmp and diff)
set -eo pipefail

tool=$(cd "$(dirname "$0")/../.." && pwd)/check-cimg-patches.sh
work=$(mktemp -d "${TMPDIR:-/tmp}/check-cimg-patches-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
gmic_sha=0123456789abcdef0123456789abcdef01234567
cimg_sha=89abcdef0123456789abcdef0123456789abcdef

# the stubs: curl answers from $STUB (commits.json, gmic_sources.txt, patches.json with the HTTP
# code in patches.code, or "curl7" for a network error, and the scripts in scripts/), with curl's
# -f, -o and -w behaviour; git ls-remote gives the CImg tag
mkdir -p "$work/bin" "$work/stub/scripts"
cat > "$work/bin/curl" <<'EOF'
#!/bin/bash
out= fmt= fail= url=
while [ $# -gt 0 ]; do
    case $1 in
        -o) out=$2; shift;;
        -w) fmt=$2; shift;;
        -H|--retry) shift;;
        -*f*) fail=1;;
        -*) ;;
        *) url=$1;;
    esac
    shift
done
case $url in
    */commits/*) body=$STUB/commits.json code=200;;
    */contents/patches\?*) body=$STUB/patches.json code=$(cat "$STUB/patches.code");;
    */gmic_sources.txt) body=$STUB/gmic_sources.txt code=200;;
    */patches/*.sh) body=$STUB/scripts/${url##*/} code=200; [ -f "$body" ] || code=404;;
    *) body= code=404;;
esac
if [ "$code" = curl7 ]; then
    echo "curl: (7) Failed to connect to api.github.com port 443" >&2
    exit 7
fi
if [ -n "$fail" ] && [ "$code" -ge 400 ]; then
    echo "curl: (22) The requested URL returned error: $code" >&2
    exit 22
fi
if [ -n "$body" ] && [ -f "$body" ]; then
    if [ -n "$out" ]; then cp "$body" "$out"; else cat "$body"; fi
else
    if [ -n "$out" ]; then echo '{"message": "Not Found"}' > "$out"; else echo '{"message": "Not Found"}'; fi
fi
[ -z "$fmt" ] || printf '%s' "$code"
EOF
cat > "$work/bin/git" <<EOF
#!/bin/bash
[ "\$1" = ls-remote ] || { echo "git stub: only ls-remote" >&2; exit 2; }
printf '%s\trefs/tags/v.4.0.8\n' $cimg_sha
EOF
chmod +x "$work/bin/curl" "$work/bin/git"
printf '{\n  "sha": "%s",\n  "node_id": "x"\n}\n' $gmic_sha > "$work/stub/commits.json"
echo 'echo a patch' > "$work/stub/scripts/cimg-a.sh"

pin='POCKETFFTCOMMIT = 4d865cba24359b05b37da4e75aee24498c3b78e7
POCKETFFT_SHA256 = 518a95c552aeaee352aa30122137cd9e135d23c91e2863d9272aaa758744c86d'
sources() { # openfx-gmic's gmic_sources.txt: CIMG_PATCHES, POCKETFFT_PATCHES
    printf 'GMICVER = 4.0.8\nCIMG_PATCHES = %s\n%s\nPOCKETFFT_PATCHES = %s\n' "$1" "$pin" "$2" \
        > "$work/stub/gmic_sources.txt"
}
ours() { # our CImg/CImgVersion.mk: CIMG_PATCHES, then the scripts in CImg/patches
    rm -rf "$work/src"
    mkdir -p "$work/src/CImg/patches"
    printf 'CIMGVERSION=%s\nCIMG_PATCHES_FROM=%s\nCIMG_PATCHES=%s\n%s\nPOCKETFFT_PATCHES=\n' \
           $cimg_sha $gmic_sha "$1" "${pin// = /=}" > "$work/src/CImg/CImgVersion.mk"
    shift
    for n in "$@"; do cp "$work/stub/scripts/$n" "$work/src/CImg/patches/$n"; done
}
listing() { # the patches/ listing: HTTP code (or curl7), then the file names in it
    echo "$1" > "$work/stub/patches.code"; shift
    { echo '['; for n in "$@"; do printf '  {\n    "name": "%s",\n    "type": "file"\n  },\n' "$n"; done; echo ']'; } \
        > "$work/stub/patches.json"
}

fails=0
# expect NAME STATUS PATTERN: run the check, compare its exit status, and grep its output
expect() {
    local name=$1 want=$2 pattern=$3 got=0
    (cd "$work/src" && PATH="$work/bin:$PATH" STUB="$work/stub" GH_TOKEN='' "$tool" master) \
        > "$work/out" 2>&1 || got=$?
    if [ "$got" != "$want" ] || ! grep -q -- "$pattern" "$work/out"; then
        echo "FAIL: $name: exit $got (expected $want), output (expected /$pattern/):"
        sed 's/^/  /' "$work/out"
        fails=$((fails + 1))
    else
        echo "ok: $name"
    fi
}

# no scripts on either side (#457)
ours ""
sources "" ""
listing 404
expect "no patches/ directory, empty lists" 0 "has no patch scripts"
listing 200 README.md
expect "no cimg-*.sh or pocketfft-*.sh, empty lists" 0 "has no patch scripts"
sources "patches/cimg-a.sh" ""
listing 404
expect "no scripts, but CIMG_PATCHES lists one" 1 "could not list patches/cimg-"
sources "" "patches/pocketfft-a.sh"
expect "no scripts, but POCKETFFT_PATCHES lists one" 1 "could not list patches/cimg-"
# the listing call fails
sources "" ""
listing 500
expect "the listing call fails" 1 "could not list patches/ in .* (500)"
listing 403
expect "the listing call is refused" 1 "could not list patches/ in .* (403)"
listing curl7
expect "the listing call has a network error" 1 "could not list patches/ in .* (curl error 7)"
# with scripts
sources "patches/cimg-a.sh" ""
listing 200 README.md cimg-a.sh
ours "patches/cimg-a.sh" cimg-a.sh
expect "the same script on both sides" 0 "ok: CImg/patches/cimg-a.sh"
ours "patches/cimg-a.sh"
expect "a script missing here" 1 "DRIFT: the CImg patch scripts differ"

[ $fails = 0 ] || { echo "$fails case(s) failed"; exit 1; }
echo "all cases passed"
