# shellcheck shell=bash
# The renders of Unpremult, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Premult and Unpremult (R, G and B by A by default); Invert uses 1 - A (issue #295)
    "Unpremult|net.sf.openfx.Unpremult|filter|*|mean=0.25,0.5,0.75,0.25||-i Source=solid:0.0625,0.125,0.1875,0.25"
    "Unpremult invert|net.sf.openfx.Unpremult|filter|*|mean=0.25,0.5,0.75,0.75||-i Source=solid:0.0625,0.125,0.1875,0.75 invert=1"

    # Invert swaps the constant channels (premultChannel 4: 0, 5: 1): Unpremult by 1 - 0 is an identity
    # (Premult is not: the hostDemo input is not PreMultiplied, and Premult changes that state)
    "Unpremult invert 0|net.sf.openfx.Unpremult|filter|*|identity+mean=0.25,0.5,0.75,0.25||-i Source=solid:0.25,0.5,0.75,0.25 premultChannel=4 invert=1"

    # Source and Output are RGBA only (issue #474): the host converts RGB and Alpha inputs to RGBA,
    # and Premult and Unpremult set Output to RGBA only in the general context. hostDemo, as Natron,
    # gives an RGB input an alpha of 1 (Opaque: passed through) and puts an Alpha input in all four
    # channels, so R, G and B are multiplied (Premult: alpha squared) or divided (Unpremult: 1) by it.
    "Unpremult RGB|net.sf.openfx.Unpremult|filter|*|comps=RGBA+premult=UnPreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Unpremult Alpha|net.sf.openfx.Unpremult|filter|*|comps=RGBA+premult=UnPreMultiplied+mean=1,1,1,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
)
