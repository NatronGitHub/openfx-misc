# shellcheck shell=bash
# The renders of Fill, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # every channel is replaced by the colour (R, G, B and A are processed by default, (Un)premult is off)
    "Fill color|net.sf.openfx.Fill|filter|*|mean=0.6,0.5,0.4,0.9||-i Source=solid:0.4,0.3,0.2,0.5 color=0.6,0.5,0.4,0.9"
    # A unchecked: the alpha of the input is kept; Mix 0.5 blends the colour channels with the input
    "Fill rgb, mix 0.5|net.sf.openfx.Fill|filter|float|mean=0.5,0.4,0.3,0.5+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0.5 color=0.6,0.5,0.4,0.9 NatronOfxParamProcessA=0 mix=0.5"
    # (Un)premult with A checked: A is not filled (its checkbox is disabled), alpha keeps its input value (0.5),
    # and the colour is Color times it
    "Fill unpremult, A checked|net.sf.openfx.Fill|filter|float|mean=0.3,0.25,0.2,0.5+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0.5 color=0.6,0.5,0.4,0.9 premult=1"
    # the edges of the input alpha: black for alpha <= 0, Color (not Color times alpha) for alpha >= 1
    "Fill unpremult, alpha 0|net.sf.openfx.Fill|filter|float|mean=0,0,0,0+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0 color=0.6,0.5,0.4,0.9 premult=1"
    "Fill unpremult, alpha -0.5|net.sf.openfx.Fill|filter|float|mean=0,0,0,-0.5+tol=1e-6||-i Source=solid:0.4,0.3,0.2,-0.5 color=0.6,0.5,0.4,0.9 premult=1"
    "Fill unpremult, alpha 2|net.sf.openfx.Fill|filter|float|mean=0.6,0.5,0.4,2+tol=1e-6||-i Source=solid:0.4,0.3,0.2,2 color=0.6,0.5,0.4,0.9 premult=1"
    # (Un)premult with Invert: the weight is 1 - alpha (0.75 here), and alpha keeps its input value
    "Fill unpremult, Invert|net.sf.openfx.Fill|filter|float|mean=0.45,0.375,0.3,0.25+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0.25 color=0.6,0.5,0.4,0.9 premult=1 premultInvert=1"
    # (Un)premult with Mix 0.5: the mean of the premultiplied fill (0.3, 0.25, 0.2) and the input; alpha stays 0.5
    "Fill unpremult, mix 0.5|net.sf.openfx.Fill|filter|float|mean=0.35,0.275,0.2,0.5+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0.5 color=0.6,0.5,0.4,0.9 premult=1 mix=0.5"
    # (Un)premult with only A checked: nothing is filled
    "Fill unpremult, only A|net.sf.openfx.Fill|filter|float|identity+mean=0.4,0.3,0.2,0.5+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0.5 color=0.6,0.5,0.4,0.9 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 premult=1"
    # (Un)premult on an Alpha-only input: A is not filled there either, so nothing is
    "Fill unpremult, Alpha input|net.sf.openfx.Fill|filter|float|identity+comps=Alpha+mean=0.5+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0.5#alpha color=0.6,0.5,0.4,0.9 premult=1"
    # a user edit of A never changes (Un)premult (the connection itself is checked in Natron-Tests)
    "Fill A unchecked, premultiplied input|net.sf.openfx.Fill|filter|float|value:premult=0||-i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult NatronOfxParamProcessA=0 --frames 0"
)
