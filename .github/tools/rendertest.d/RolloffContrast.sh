# shellcheck shell=bash
# The renders of RolloffContrast, sourced by rendertest.sh (see the format of its test
# list there). The expected values are the exact curve (the Bezier shoulders solved in double precision).
tests+=(
    # the defaults (Contrast 1, Soft Clip 0) are the identity on [0, 1], so on the integer depths; on float
    # images, they clamp to [0, 1]
    "RolloffContrast defaults|net.sf.openfx.RolloffContrast|filter|byte|identity||-i Source=solid:0.2,0.5,0.8,1"
    "RolloffContrast defaults|net.sf.openfx.RolloffContrast|filter|short|identity||-i Source=solid:0.2,0.5,0.8,1"
    "RolloffContrast defaults, float|net.sf.openfx.RolloffContrast|filter|float|mean=0,0.5,1,1+tol=1e-6+notidentity||-i Source=solid:-0.2,0.5,1.5,1"
    # Soft Clip 0: the line 2 (x - 0.5) + 0.5, clamped to [0, 1] (alpha, processed by default, too)
    "RolloffContrast contrast 2|net.sf.openfx.RolloffContrast|filter|*|mean=0.1,0.5,1,1||-i Source=solid:0.3,0.5,0.9,1 contrast=2"
    # the computed shoulders: 0.1 -> 0.004077, 0.3 -> 0.127434 (low shoulder), 0.75 -> 0.926968, 0.95 -> 0.999609 (high)
    "RolloffContrast contrast 2, soft clip 0.5|net.sf.openfx.RolloffContrast|filter|float|mean=0.004077,0.127434,0.926968,0.999609+tol=2e-6||-i Source=solid:0.1,0.3,0.75,0.95 contrast=2 softClip=0.5"
    # Contrast below 1: the shoulders join the line to the sides; values outside [0, 1] get the curve's value at 0
    # (the black point 2^-2.5 times L(0) = 0.25: 0.044194) and at 1 (0.955806)
    "RolloffContrast contrast 0.5, soft clip 0.25|net.sf.openfx.RolloffContrast|filter|float|mean=0.044194,0.298893,0.701107,0.955806+tol=2e-6||-i Source=solid:-0.2,0.1,0.9,1.5 contrast=0.5 softClip=0.25"
    # Override Values: the six shoulder values instead of the computed ones
    "RolloffContrast override values|net.sf.openfx.RolloffContrast|filter|float|mean=0.018540,0.058749,0.947643,0.994606+tol=2e-6||-i Source=solid:0.2,0.3,0.7,0.8 contrast=3 softClip=0.3 valueOverride=1 slopeMagLow1=0.4 slopeMagLow2=0.7 blackLow=0.2 slopeMagHigh1=0.6 slopeMagHigh2=0.3 whiteHigh=0.5"
    # Center 0.3, Soft Clip 1: the shoulders meet at the center
    "RolloffContrast center 0.3, soft clip 1|net.sf.openfx.RolloffContrast|filter|float|mean=0.008175,0.134288,0.640961,0.986258+tol=2e-6||-i Source=solid:0.05,0.2,0.5,0.9 contrast=2 center=0.3 softClip=1"
    # next to the vertical tangent of Contrast 0.5 (a cube root near 0 and 1): the cells of the table where it
    # bends are evaluated exactly (0.99985 is 0.99984998 in float, 0.9151859 on the curve)
    "RolloffContrast vertical tangent|net.sf.openfx.RolloffContrast|filter|float|mean=0.0848119,0.0947307,0.9151859,0.955806+tol=2e-6||-i Source=solid:0.00015,0.0003,0.99985,1 contrast=0.5 softClip=0.25"
    # a negative Contrast inverts around Center: 1 - x, not clamped (above 1, the value at 1: 1.5 gives 0)
    "RolloffContrast contrast -1|net.sf.openfx.RolloffContrast|filter|float|mean=0.8,0.3,0,1+tol=2e-6||-i Source=solid:0.2,0.7,1.5,0 contrast=-1"
    # Contrast -2, Center 0.4: the line 1.2 - 2 x, not clamped (0.9 gives -0.6)
    "RolloffContrast contrast -2|net.sf.openfx.RolloffContrast|filter|float|mean=1.2,0.4,-0.6,0.1+tol=2e-6||-i Source=solid:0,0.4,0.9,0.1 contrast=-2 center=0.4 NatronOfxParamProcessA=0"
)
