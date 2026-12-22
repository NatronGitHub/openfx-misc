# shellcheck shell=bash
# The renders of ColorLookup, sourced by rendertest.sh (see the format of its test
# list there). The curves are set through hostDemo's parametric suite (-s lookupTable:C=X0,Y0,...: C 0 is the
# master curve, 4 the alpha curve).
tests+=(
    # The master curve 0.5 x, with Master Curve on Alpha (the default): (Un)premult is off by default and
    # connecting an input doesn't check it (version 2), so the four channels are halved
    "ColorLookup master half, on alpha|net.sf.openfx.ColorLookupPlugin|filter|float|mean=0.1,0.2,0.3,0.5+tol=1e-6||--parametric -i Source=solid:0.2,0.4,0.6,1 -i Mask=none lookupTable:0=0,0,1,0.5"
    # ColorLookup 2 (SupportExt #414): with (Un)premult, alpha is left out even with A checked (the default), so
    # an alpha curve at 0 leaves the source; with (Un)premult off, it sends the alpha to 0
    "ColorLookup alpha curve 0, unpremult|net.sf.openfx.ColorLookupPlugin|filter|float|mean=0.5,0.25,0.125,0.5+tol=1e-6||--parametric -i Source=solid:0.5,0.25,0.125,0.5 -i Mask=none premult=1 lookupTable:4=0,0,1,0"
    "ColorLookup alpha curve 0|net.sf.openfx.ColorLookupPlugin|filter|float|mean=0.5,0.25,0.125,0+tol=1e-6||--parametric -i Source=solid:0.5,0.25,0.125,0.5 -i Mask=none lookupTable:4=0,0,1,0"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version, on the RGB and Alpha paths too
    "ColorLookup RGB, mask 1.5|net.sf.openfx.ColorLookupPlugin|filter|float|comps=RGB+mean=0,0,0+tol=1e-6||--parametric --components rgba,rgb,alpha --keep-components=all -i Source=solid:0.5,0.25,0.125,1#rgb -i Mask=solid:1.5,1.5,1.5,1.5 lookupTable:0=0,0,1,0"
    "ColorLookup 1 RGB, mask 1.5|net.sf.openfx.ColorLookupPlugin|filter|float|comps=RGB+mean=-0.25,-0.125,-0.0625+tol=1e-6||-m 1 --parametric --components rgba,rgb,alpha --keep-components=all -i Source=solid:0.5,0.25,0.125,1#rgb -i Mask=solid:1.5,1.5,1.5,1.5 lookupTable:0=0,0,1,0"
    "ColorLookup Alpha, mask -0.5|net.sf.openfx.ColorLookupPlugin|filter|float|comps=Alpha+mean=0.5+tol=1e-6||--parametric --components rgba,rgb,alpha --keep-components=all -i Source=solid:0.5,0.25,0.125,0.5#alpha -i Mask=solid:-0.5,-0.5,-0.5,-0.5 lookupTable:4=0,0,1,0"
)
