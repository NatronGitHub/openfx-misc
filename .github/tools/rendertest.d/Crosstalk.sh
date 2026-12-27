# shellcheck shell=bash
# The renders of Crosstalk, sourced by rendertest.sh (see the format of its test
# list there). Its curves need the parametric parameter suite (--parametric).
tests+=(
    # R->G (curve 3) from 0 at 0 to 0.5 at 1: G' = G + R / 2 = 0.2 + 0.2; R, B and alpha unchanged
    "Crosstalk R->G|net.sf.openfx.Crosstalk|filter|*|mean=0.4,0.4,0.1,1||--parametric -i Source=solid:0.4,0.2,0.1,1 crossover:3=0,0,1,0.5"
    # red (curve 0) through (0, 0) and (1, 2) keeps its last value above 1: R' = 2 for R = 1.5 (float only)
    "Crosstalk red beyond the last point|net.sf.openfx.Crosstalk|filter|float|mean=2,0.2,0.1,1+tol=1e-6||--parametric -i Source=solid:1.5,0.2,0.1,1 crossover:0=0,0,1,2"
    # Range [0, 4]: the curves' [0, 1] spans [0, 4] on both axes, so R->G (0 at 0, 0.5 at 1) still adds R / 2
    # for R = 2, beyond 1: G' = 0.2 + 1 (with the default Range, R->G keeps 0.5 above 1: G' = 0.7)
    "Crosstalk R->G, Range 0 4|net.sf.openfx.Crosstalk|filter|float|mean=2,1.2,0.1,1+tol=1e-6||--parametric -i Source=solid:2,0.2,0.1,1 crossover:3=0,0,1,0.5 range=0,4"
    # Range [-1, 3]: R = 1 is read at 0.5 on red (0 at 0, 2 at 1), which gives 1, mapped back to -1 + 4 = 3;
    # the default green and blue curves leave G and B unchanged
    "Crosstalk red, Range -1 3|net.sf.openfx.Crosstalk|filter|float|mean=3,0.2,0.1,1+tol=1e-6||--parametric -i Source=solid:1,0.2,0.1,1 crossover:0=0,0,1,2 range=-1,3"
    # (Un)premult is automatic until the user edits it (Crosstalk leaves the alpha alone): an edit is recorded in
    # premultChanged, so that connecting an input no longer changes it (checked in Natron-Tests)
    "Crosstalk premult edited|net.sf.openfx.Crosstalk|filter|float|value:premult=1+value:premultChanged=1||--parametric -i Source=checker:32 premult=1 --frames 0"
)
