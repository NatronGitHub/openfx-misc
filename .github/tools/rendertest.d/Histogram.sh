# shellcheck shell=bash
# The renders of Histogram, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the defaults clamp to [0, 1]: an identity on the integer depths, a clamp in float; the alpha (not
    # processed by default) is unchanged
    "Histogram defaults|net.sf.openfx.Histogram|filter|byte|identity||-i Source=ramp"
    "Histogram defaults|net.sf.openfx.Histogram|filter|short|identity||-i Source=ramp"
    "Histogram defaults|net.sf.openfx.Histogram|filter|float|mean=0,0.5,1,1.5+notidentity||-i Source=solid:-0.2,0.5,1.5,1.5"
    # input 0.2 to 0.8, gamma 0.8: 0.5 -> 0.5^0.8; 0.1 -> 0 and 0.9 -> 1 (clamped)
    "Histogram input range|net.sf.openfx.Histogram|filter|float|mean=0.574349,0,1,1+tol=2e-6||-i Source=solid:0.5,0.1,0.9,1 inputRange=0.2,0.8,0.8"
    # input 0.2 to 0.5, gamma 2, output 0.1 to 0.9: 0.25 -> 0.1 + 0.8 (1/6)^2; 0.6 -> 0.9; 0.1 -> 0.1
    "Histogram both ranges|net.sf.openfx.Histogram|filter|float|mean=0.122222,0.9,0.1,1+tol=2e-6||-i Source=solid:0.25,0.6,0.1,1 inputRange=0.2,2,0.5 outputRange=0.1,0.9"
    # a negative gamma: r^-1, above the output White
    "Histogram gamma -1|net.sf.openfx.Histogram|filter|float|mean=2,4,8,1+tol=2e-6||-i Source=solid:0.5,0.25,0.125,1 inputRange=0,-1,1"
    # input Black == White: a step at Black
    "Histogram step|net.sf.openfx.Histogram|filter|float|mean=0,1,1,1||-i Source=solid:0.4,0.5,0.6,1 inputRange=0.5,1,0.5"
    # (Un)premult is automatic until the user edits it (A is off by default): an edit is recorded in
    # premultChanged, so that connecting an input no longer changes it (checked in Natron-Tests)
    "Histogram premult edited|net.sf.openfx.Histogram|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"
)
