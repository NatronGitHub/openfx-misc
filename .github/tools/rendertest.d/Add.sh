# shellcheck shell=bash
# The renders of Add, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Add 3 (SupportExt #414): with (Un)premult, alpha is left out even with A checked, and the colour is
    # multiplied back by the input alpha: (0.8, 0.6, 0.4) + 0.1, times 0.5. Add 2 added 0.1 to the alpha too, and
    # multiplied by it (0.6).
    "Add unpremult, A checked|net.sf.openfx.AddPlugin|filter|float|mean=0.45,0.35,0.25,0.5||-i Source=solid:0.4,0.3,0.2,0.5 -i Mask=none premult=1 NatronOfxParamProcessA=1 value=0.1,0.1,0.1,0.1"
    "Add 2 unpremult, A checked|net.sf.openfx.AddPlugin|filter|float|mean=0.54,0.42,0.3,0.6||-m 2 -i Source=solid:0.4,0.3,0.2,0.5 -i Mask=none premult=1 NatronOfxParamProcessA=1 value=0.1,0.1,0.1,0.1"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 applies the effect
    # fully, a mask of -0.5 leaves the source; the obsolete version extrapolates (source + 1.5 (effect - source))
    "Add mask 1.5|net.sf.openfx.AddPlugin|filter|float|mean=0.35,0.6,0.225,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:1.5,1.5,1.5,1.5 value=0.1,0.1,0.1,0.1"
    "Add mask -0.5|net.sf.openfx.AddPlugin|filter|float|mean=0.25,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 value=0.1,0.1,0.1,0.1"
    "Add 2 mask 1.5|net.sf.openfx.AddPlugin|filter|float|mean=0.4,0.65,0.275,1||-m 2 -i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:1.5,1.5,1.5,1.5 value=0.1,0.1,0.1,0.1"
)
