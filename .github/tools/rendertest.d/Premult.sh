# shellcheck shell=bash
# The renders of Premult, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Premult and Unpremult (R, G and B by A by default); Invert uses 1 - A (issue #295)
    "Premult|net.sf.openfx.Premult|filter|*|mean=0.0625,0.125,0.1875,0.25||-i Source=solid:0.25,0.5,0.75,0.25"
    "Premult invert|net.sf.openfx.Premult|filter|*|mean=0.1875,0.375,0.5625,0.25||-i Source=solid:0.25,0.5,0.75,0.25 invert=1"

    # Invert swaps the constant channels (premultChannel 4: 0, 5: 1): Unpremult by 1 - 0 is an identity
    # (Premult is not: the hostDemo input is not PreMultiplied, and Premult changes that state)
    "Premult invert 0|net.sf.openfx.Premult|filter|*|mean=0.25,0.5,0.75,0.25||-i Source=solid:0.25,0.5,0.75,0.25 premultChannel=4 invert=1"
    "Premult invert 1|net.sf.openfx.Premult|filter|*|mean=0,0,0,0.25||-i Source=solid:0.25,0.5,0.75,0.25 premultChannel=5 invert=1"
    "Premult alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.25,0.5,0.75,2||-i Source=solid:0.25,0.5,0.75,2"
    "Premult 2 alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.5,1,1.5,2||-m 2 -i Source=solid:0.25,0.5,0.75,2"
    "Premult no clamp alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.5,1,1.5,2||-i Source=solid:0.25,0.5,0.75,2 clampAlpha=0"
    "Premult clamp alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.25,0.5,0.75,2||-i Source=solid:0.25,0.5,0.75,2 clampAlpha=1"
    "Premult clamp alpha below 0|net.sf.openfx.Premult|filter|float|mean=0,0,0,-0.5||-i Source=solid:0.25,0.5,0.75,-0.5 clampAlpha=1"
    "Premult clamp alpha invert|net.sf.openfx.Premult|filter|float|mean=0,0,0,2||-i Source=solid:0.25,0.5,0.75,2 invert=1 clampAlpha=1"
    "Premult RGB|net.sf.openfx.Premult|filter|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Premult RGB general|net.sf.openfx.Premult|general|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Premult Alpha|net.sf.openfx.Premult|filter|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.25,0.25,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
    "Premult Alpha general|net.sf.openfx.Premult|general|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.25,0.25,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
)
