# shellcheck shell=bash
# The renders of Log2Lin, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Log2Lin: black and white so close that the offset rounds to 1 (was an infinite gain)
    "Log2Lin black ~ white|net.sf.openfx.Log2Lin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none black=0,0,0 white=1e-15,1e-15,1e-15"

    # Log2Lin: the offset 10^((black-white)*0.002/gamma) overflows to +inf (was NaN): pass through
    "Log2Lin offset overflow|net.sf.openfx.Log2Lin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none black=1023,1023,1023 white=0,0,0 gamma=0.001,0.001,0.001"
    # A Log to Lin result beyond the float range is +inf (issue #661; it was FLT_MAX): 10^67.6 with gamma 0.01
    "Log2Lin gamma 0.01 overflow|net.sf.openfx.Log2Lin|filter|float|mean=inf,inf,inf,1||-i Source=solid:1,1,1,1 -i Mask=none gamma=0.01,0.01,0.01"

    # Log2Lin: the minimum gamma overflows the float range (+inf), and premultiplying by alpha 0 gives 0
    # (the premultiply is NaN- and inf-safe)
    "Log2Lin gamma min alpha 0|net.sf.openfx.Log2Lin|filter|*|mean=0,0,0,0||-i Source=solid:0.25,0.5,0.75,0 -i Mask=none gamma=0.001,0.001,0.001 premult=1"

    # A user edit of Premult (or of a channel) sets the secret premultChanged (processChanged) flag, so a
    # later Source connection keeps the value (#460). hostDemo connects the clips before setting the
    # params and sends no clip instanceChanged, so the connection itself is not exercised here (#462).
    "Log2Lin premult edited|net.sf.openfx.Log2Lin|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"
)
