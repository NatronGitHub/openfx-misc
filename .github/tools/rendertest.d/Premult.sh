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

    # Clamp Alpha (issue #295) clamps alpha to [0, 1] before multiplying: 2 gives 1 and -0.5 gives 0;
    # with Invert, 1 - 2 = -1 is clamped to 0. It is on by default in Premult 3 (the highest
    # version, which hostDemo picks); Premult 2 (-m 2, obsolete) and Clamp Alpha off multiply
    # by the raw alpha (alpha 2 doubles the colour).
    "Premult alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.25,0.5,0.75,2||-i Source=solid:0.25,0.5,0.75,2"
    "Premult 2 alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.5,1,1.5,2||-m 2 -i Source=solid:0.25,0.5,0.75,2"
    "Premult no clamp alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.5,1,1.5,2||-i Source=solid:0.25,0.5,0.75,2 clampAlpha=0"
    "Premult clamp alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.25,0.5,0.75,2||-i Source=solid:0.25,0.5,0.75,2 clampAlpha=1"
    "Premult clamp alpha below 0|net.sf.openfx.Premult|filter|float|mean=0,0,0,-0.5||-i Source=solid:0.25,0.5,0.75,-0.5 clampAlpha=1"
    "Premult clamp alpha invert|net.sf.openfx.Premult|filter|float|mean=0,0,0,2||-i Source=solid:0.25,0.5,0.75,2 invert=1 clampAlpha=1"
    # With Clamp Alpha, a NaN premult channel keeps the colour, as 1 does (premult by R, which is NaN on the left half
    # and 0 on the right half: G and B are kept on the left, black on the right; R, not processed, is NaN on the left,
    # which the mean leaves out); with Invert too (1 - NaN is NaN; R is 1 on the right half, so 1 - R is 0 there)
    "Premult clamp alpha NaN|net.sf.openfx.Premult|filter|float|tol=1e-6+mean=0,0.25,0.375,1||--nonfinite-inputs -i Source=file:prnan.pfm premultChannel=0 NatronOfxParamProcessR=0"
    "Premult clamp alpha NaN invert|net.sf.openfx.Premult|filter|float|tol=1e-6+mean=1,0.25,0.375,1||--nonfinite-inputs -i Source=file:prnan1.pfm premultChannel=0 NatronOfxParamProcessR=0 invert=1"

    # Source and Output are RGBA only (issue #474): the host converts RGB and Alpha inputs to RGBA,
    # and Premult and Unpremult set Output to RGBA only in the general context. hostDemo, as Natron,
    # gives an RGB input an alpha of 1 (Opaque: passed through) and puts an Alpha input in all four
    # channels, so R, G and B are multiplied (Premult: alpha squared) or divided (Unpremult: 1) by it.
    "Premult RGB|net.sf.openfx.Premult|filter|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Premult RGB general|net.sf.openfx.Premult|general|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Premult Alpha|net.sf.openfx.Premult|filter|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.25,0.25,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
    "Premult Alpha general|net.sf.openfx.Premult|general|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.25,0.25,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
)
