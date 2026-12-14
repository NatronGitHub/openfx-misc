# shellcheck shell=bash
# The renders of Gamma, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Gamma: a Value of 0 (used as 1e-8) gives 0 below 1 and +inf above 1, the limit (issue #661: a result
    # beyond the float range is +inf)
    "Gamma value 0|net.sf.openfx.GammaPlugin|filter|float|mean=0,inf,1,1||-i Source=solid:0.5,2,1,1 -i Mask=none value=0,0,0,1"
)
