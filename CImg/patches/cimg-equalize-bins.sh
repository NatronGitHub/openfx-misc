#!/bin/sh
# Patch CImg.h, extracted from the G'MIC sources, so that equalize() looks each value up in the
# histogram bin it was counted in. Usage: cimg-equalize-bins.sh <CImg.h>
# https://github.com/GreycLab/CImg/issues/516, fixed after G'MIC 4.1.1. Remove this patch once
# G'MIC's CImg has the fix.
#
# get_histogram() counts a value in bin floor((val - vmin)*N/(vmax - vmin)), but equalize() looked
# it up in bin floor((val - vmin)*(N - 1)/(vmax - vmin)), one bin lower for most values: G'MIC's
# 'equalize' and the filters built on it gave results too dark by up to one level (with 2 levels,
# {0.6,0.6} became {0,0} instead of {1,1}). It also mapped values outside [vmin,vmax] that fell in
# the first or last bin (e.g. -0.001 to vmin). After the patch, both functions use the same bin
# (vmax and above in the last one, the bin clamped to N - 1 against rounding), and equalize()
# leaves values outside [vmin,vmax] unchanged (as its documentation says, they are not counted),
# and NaN values too (the old lookup converted NaN to int, which is undefined: x86 left NaN pixels
# unchanged, ARM mapped them to the first bin, a finite value).
#
# Running it again on a patched file does nothing. The script fails in any other case: the code not
# found as expected (e.g. after a GMICVER bump: then check what upstream changed, and update or
# remove this patch), or CRLF line endings. Only POSIX sh, awk and wc are used, for Linux, macOS
# and MSYS2.
set -e
f="$1"

hval="const T val = *ptrs;"
hold="if (val>=vmin && val<=vmax) ++res[val==vmax?nb_levels - 1:(unsigned int)((val - vmin)*nb_levels/(vmax - vmin))];"
hnew1="if (val>=vmin && val<=vmax)"
hnew2="++res[val>=vmax?nb_levels - 1:"
cumul="if (!cumul) cumul = 1;"
pragma="cimg_pragma_openmp(parallel for cimg_openmp_if_size(size(),1048576))"
dminmax="const double dmin = (double)vmin, dmax = (double)vmax;"
loop="cimg_rofoff(*this,off) {"
eold1="const int pos = (int)((_data[off] - vmin)*(nb_levels - 1.)/(vmax - vmin));"
eold2="if (pos>=0 && pos<(int)nb_levels) _data[off] = (T)(vmin + (vmax - vmin)*hist[pos]/cumul);"
enew="if (val>=dmin && val<=dmax) { // the same bin as in get_histogram()"
# lines added by the patch: 2 in get_histogram(), 5 in equalize()
nadded=7

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the CImg sources changed: update or remove patches/cimg-equalize-bins.sh (https://github.com/GreycLab/CImg/issues/516)" >&2
  rm -f "$f.patched"
  exit 1
}

# counts <file>: "<get_histogram() bins to patch> <patched ones> <equalize() loop pragmas to patch
# (after the 'cumul' line)> <patched ones (after the dmin, dmax line)> <equalize() lookups to
# patch (the two lines after the loop)> <patched ones>"
counts() {
  awk -v hval="$hval" -v hold="$hold" -v hnew1="$hnew1" -v hnew2="$hnew2" -v cumul="$cumul" \
      -v pragma="$pragma" -v dminmax="$dminmax" -v loop="$loop" -v eold1="$eold1" -v eold2="$eold2" \
      -v enew="$enew" '
    { t = $0; gsub(/^[ \t]+|[ \t]+$/, "", t) }
    t == hold && prev == hval { ho++ }
    t == hnew2 && prev == hnew1 && prev2 == hval { hn++ }
    t == pragma && prev == cumul { po++ }
    t == pragma && prev == dminmax && prev2 == cumul { pn++ }
    t == eold2 && prev == eold1 && prev2 == loop { eo++ }
    t == enew && prev == "const double val = (double)_data[off];" && prev2 == loop { en++ }
    { prev2 = prev; prev = t }
    END { print ho + 0, hn + 0, po + 0, pn + 0, eo + 0, en + 0 }' "$1"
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
if [ "$*" = "0 1 0 1 0 1" ]; then
  echo "$f: equalize() already patched (https://github.com/GreycLab/CImg/issues/516)"
  exit 0
fi
[ "$*" = "1 0 1 0 1 0" ] ||
  fail "expected get_histogram()'s bin, equalize()'s loop and its lookup once each, unpatched; found $1, $3 and $5 ($2, $4 and $6 patched)"

awk -v hval="$hval" -v hold="$hold" -v cumul="$cumul" -v pragma="$pragma" -v loop="$loop" \
    -v eold1="$eold1" -v eold2="$eold2" '
function bad(msg) { print "line " NR ": " msg > "/dev/stderr"; err = 1 }
BEGIN { pending = 0; prev = ""; err = 0 }
{ t = $0; gsub(/^[ \t]+|[ \t]+$/, "", t); ind = $0; sub(/[^ \t].*$/, "", ind) }
pending {
  pending = 0
  if (t != eold2) bad("expected the lookup after the bin of equalize()")
  print eind "const double val = (double)_data[off];"
  print eind "if (val>=dmin && val<=dmax) { // the same bin as in get_histogram()"
  print eind "  const unsigned int pos = val>=dmax?nb_levels - 1:"
  print eind "    std::min(nb_levels - 1,(unsigned int)((val - dmin)*nb_levels/(dmax - dmin)));"
  print eind "  _data[off] = (T)(vmin + (vmax - vmin)*hist[pos]/cumul);"
  print eind "}"
  prev = t; next
}
t == hold && prev == hval {
  print ind "if (val>=vmin && val<=vmax)"
  print ind "  ++res[val>=vmax?nb_levels - 1:"
  print ind "        std::min(nb_levels - 1,(unsigned int)((val - vmin)*nb_levels/(vmax - vmin)))];"
  prev = t; next
}
t == pragma && prev == cumul {
  print ind "const double dmin = (double)vmin, dmax = (double)vmax;"
  print
  prev = t; next
}
t == eold1 && prev == loop { pending = 1; eind = ind; prev = t; next }
{ print; prev = t }
END {
  if (pending) bad("unterminated equalize() loop")
  exit err
}' "$f" > "$f.patched" || fail "the code to patch is not as expected"

set -- `counts "$f.patched"`
[ "$*" = "0 1 0 1 0 1" ] || fail "the patch did not apply ($*)"
[ "`wc -l < "$f.patched"`" -eq $((`wc -l < "$f"` + nadded)) ] || fail "the patch did not add $nadded lines"
mv "$f.patched" "$f"
echo "$f: patched so that equalize() uses the histogram's bins (https://github.com/GreycLab/CImg/issues/516)"
