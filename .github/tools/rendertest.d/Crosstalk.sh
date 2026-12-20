# shellcheck shell=bash
# The renders of Crosstalk, sourced by rendertest.sh (see the format of its test
# list there). Its curves need the parametric parameter suite (--parametric).
tests+=(
    # R->G (curve 3) from 0 at 0 to 0.5 at 1: G' = G + R / 2 = 0.2 + 0.2; R, B and alpha unchanged
    "Crosstalk R->G|net.sf.openfx.Crosstalk|filter|*|mean=0.4,0.4,0.1,1||--parametric -i Source=solid:0.4,0.2,0.1,1 crossover:3=0,0,1,0.5"
    # red (curve 0) through (0, 0) and (1, 2) keeps its last value above 1: R' = 2 for R = 1.5 (float only)
    "Crosstalk red beyond the last point|net.sf.openfx.Crosstalk|filter|float|mean=2,0.2,0.1,1+tol=1e-6||--parametric -i Source=solid:1.5,0.2,0.1,1 crossover:0=0,0,1,2"
)
