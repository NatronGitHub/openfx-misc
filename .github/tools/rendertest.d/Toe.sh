# shellcheck shell=bash
# The renders of Toe, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # f(x) = x + L (1 - x / (2 L))^2 below 2 L: 0.1 -> 0.308333 and 0.5 -> 0.508333 with L = 0.3; 1 (above 2 L) and
    # the alpha (A unchecked) are unchanged
    "Toe lift 0.3|net.sf.openfx.Toe|filter|*|mean=0.308333,0.508333,1,1||-i Source=solid:0.1,0.5,1,1 lift=0.3,0.3,0.3,0.3"
    # below 0, the value becomes L: -0.2 -> 0.3 (and 0 -> 0.2 with L = 0.2), 0.5 (above 2 L) unchanged (float only: the integer depths have no negatives)
    "Toe negative|net.sf.openfx.Toe|filter|float|mean=0.3,0.2,0.5,1+tol=1e-6||-i Source=solid:-0.2,0,0.5,1 lift=0.3,0.2,0.2,0"
    # with the default Lift (0), the negative values become 0: the render is not an identity
    "Toe negative, lift 0|net.sf.openfx.Toe|filter|float|mean=0,0,0.5,1+tol=1e-6||-i Source=solid:-0.2,-0.1,0.5,1"
    # (Un)premult is automatic until the user edits it (A is off by default): an edit is recorded in
    # premultChanged, so that connecting an input no longer changes it (checked in Natron-Tests)
    "Toe premult edited|net.sf.openfx.Toe|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"
)
