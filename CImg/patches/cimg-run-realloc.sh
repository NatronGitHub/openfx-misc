#!/bin/sh
# Patch CImg.h, extracted from the G'MIC sources, so that a fill expression whose run()
# re-allocates the image list fails with G'MIC's error, instead of reading the freed image.
# Usage: cimg-run-realloc.sh <CImg.h>
# https://github.com/NatronGitHub/openfx-gmic/issues/243, https://github.com/GreycLab/gmic/issues/231
# (closed: its fix is in 4.1.0), https://github.com/GreycLab/CImg/issues/514 (the _fill() part
# below: fixed in CImg develop, 86d066da, the same check; the issue is still open)
#
# G'MIC's 'eval[...]' and 'fill' run the math parser on images[i], a CImg<T> of the image list,
# and gmic::mp_run() runs the pipeline of run() on that same list. When the pipeline inserts
# enough images, CImgList::insert() moves the images to a larger array and frees the old one, so
# the expression's image (*this in CImg::_fill()) is freed. G'MIC 4.1.0's gmic::mp_run() then
# fails with "Running pipeline has re-allocated the image list." (GreycLab/gmic 6938fc8), but
# _fill() still reads the freed *this after that error: it falls back to _fill_from_values() on
# it, which, on a zeroed header (macOS), reports success and drops the error (the writes are
# still lost: e.g. 100,100,1,1,7 f[0] ">x==5&&y==5?(run('1x20');i(0,0)=3);i" leaves 7), and can
# write through its null _data (Linux, an expression starting with "1;"); the error message reads
# its dimensions. (4.1.0's 'arrange' (Montage), which lost tiles this way with 4.0.8, keeps them.)
# The patch remembers the list's array at entry, and rethrows the error without touching *this
# when it changed. It is inside '#ifdef cimg_mp_func_run', which only G'MIC defines (openfx-misc
# copies this script).
#
# Running it again on a patched file does nothing, and so does running it on a CImg.h that has
# upstream's fix (CImg develop since 86d066da: the same list_data declaration after the entry, and
# the same check before the value-sequence fallback): the script then says so and patches nothing,
# and the patch can go once a G'MIC release has it. The script fails in any other case: the code
# not found as expected (e.g. after a GMICVER bump: then check what upstream changed, and update
# or remove this patch), or CRLF line endings. Only POSIX sh, awk and wc are used, for Linux,
# macOS and MSYS2.
set -e
f="$1"

entry="if (result_end) result_end->assign();"
seq="// Try to fill values according to a value sequence."
fallback="if (!is_done && mode&1) is_done = !_fill_from_values(expression,repeat_values);"
marker1="// openfx-gmic patch (#243)"
marker2="// openfx-gmic patch: run() re-allocated the image list, *this may be freed: don't read it (#243)"
decl="const CImg<t> *const list_data = list_images?list_images->_data:0;"
check="if (!is_done && list_images && list_images->_data!=list_data) {"
lines=10

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the CImg sources changed: update or remove patches/cimg-run-realloc.sh (https://github.com/NatronGitHub/openfx-gmic/issues/243)" >&2
  rm -f "$f.patched"
  exit 1
}

# counts <file>: "<_fill() entries ('cimg_abort_init;' then the result_end line)> <value-sequence
# fallbacks (the comment then the call)> <_fill() entry markers> <_fill() fallback markers>
# <upstream's declarations (unmarked, right after the entry)> <upstream's checks (not after
# marker2)>"
counts() {
  awk -v entry="$entry" -v seq="$seq" -v fallback="$fallback" -v marker1="$marker1" -v marker2="$marker2" \
      -v decl="$decl" -v check="$check" '
    { t = $0; gsub(/^[ \t]+|[ \t]+$/, "", t) }
    t == entry && prev == "cimg_abort_init;" { e++ }
    t == fallback && prev == seq { s++ }
    index(t, marker1) { m1++ }
    t == marker2 { m2++ }
    t == decl && prev == entry { u1++ }
    t == check && prev != marker2 { u2++ }
    { prev = t }
    END { print e + 0, s + 0, m1 + 0, m2 + 0, u1 + 0, u2 + 0 }' "$1"
}

case "$f" in
  *CImg.h) ;;
  *) echo "Error: $0: unexpected file '$f'" >&2; exit 1;;
esac
[ -f "$f" ] || fail "file not found"
cr=`printf '\r'`
if awk -v cr="$cr" 'index($0, cr) { found = 1; exit } END { exit !found }' "$f"; then
  fail "CRLF line endings are not supported (extract CImg.h with LF line endings)"
fi

set -- `counts "$f"`
[ "$1" = 1 ] && [ "$2" = 1 ] || fail "expected _fill()'s '$entry' after 'cimg_abort_init;', and its value-sequence fallback, once each; found $1 and $2"
if [ "$3" = 0 ] && [ "$4" = 0 ] && [ "$5" = 1 ] && [ "$6" = 1 ]; then
  echo "$f: _fill() fixed upstream (https://github.com/GreycLab/CImg/issues/514): nothing to patch (#243)"
  exit 0
fi
[ "$5" = 0 ] && [ "$6" = 0 ] || fail "upstream's fix found in part ($5 declarations, $6 checks), or with this patch"
if [ "$3" = 1 ] && [ "$4" = 1 ]; then
  echo "$f: _fill() already patched (#243)"
  exit 0
fi
[ "$3" = 0 ] && [ "$4" = 0 ] || fail "_fill() is partly patched ($3 entry markers, $4 fallback markers)"

awk -v entry="$entry" -v seq="$seq" -v marker1="$marker1" -v marker2="$marker2" '
{ t = $0; gsub(/^[ \t]+|[ \t]+$/, "", t); ind = $0; sub(/[^ \t].*$/, "", ind) }
t == entry && prev == "cimg_abort_init;" {
  print
  print "#ifdef cimg_mp_func_run"
  print ind "const CImg<t> *const list_data = list_images?list_images->_data:0; " marker1
  print "#endif"
  prev = t; next
}
t == seq {
  print "#ifdef cimg_mp_func_run"
  print ind marker2
  print ind "if (!is_done && list_images && list_images->_data!=list_data) {"
  print ind "  cimg::exception_mode(excmode);"
  print ind "  throw CImgArgumentException(\"%s\",is_error_expr?is_error_expr._data:\"\");"
  print ind "}"
  print "#endif"
  print
  prev = t; next
}
{ print; prev = t }' "$f" > "$f.patched" || fail "the code to patch is not as expected"

set -- `counts "$f.patched"`
[ "$3" = 1 ] && [ "$4" = 1 ] || fail "the patch did not apply ($*)"
[ "`wc -l < "$f.patched"`" -eq $((`wc -l < "$f"` + lines)) ] || fail "the patch did not add $lines lines"
mv "$f.patched" "$f"
echo "$f: patched so that a fill fails if its run() re-allocates the image list (#243)"
