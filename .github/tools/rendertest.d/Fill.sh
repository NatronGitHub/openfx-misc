# shellcheck shell=bash
# The renders of Fill, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # every channel is replaced by the colour (R, G, B and A are processed by default, (Un)premult is off)
    "Fill color|net.sf.openfx.Fill|filter|*|mean=0.6,0.5,0.4,0.9||-i Source=solid:0.4,0.3,0.2,0.5 color=0.6,0.5,0.4,0.9"
    # A unchecked: the alpha of the input is kept; Mix 0.5 blends the colour channels with the input
    "Fill rgb, mix 0.5|net.sf.openfx.Fill|filter|float|mean=0.5,0.4,0.3,0.5+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0.5 color=0.6,0.5,0.4,0.9 NatronOfxParamProcessA=0 mix=0.5"
)
