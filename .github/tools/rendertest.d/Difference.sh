# shellcheck shell=bash
# The renders of Difference, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Difference: RGB from B, alpha = gain * sum of the squared RGB differences - offset, in an RGBA
    # unpremultiplied output (issue #275: RGB inputs gave an RGB output with the matte in blue;
    # hostDemo's inputs are RGBA, so the RGB case is not tested: only the RGBA output, the alpha
    # matte and the output premultiplication are checked here). Only the opaque-inputs case can
    # detect a wrong premultiplication flag: with unpremultiplied inputs, the host default is
    # already unpremultiplied
    "Difference|net.sf.openfx.DifferencePlugin|general|*|comps=RGBA+premult=UnPreMultiplied+mean=0.5,0.5,0.25,0.3125||-i A=solid:0.25,0.5,0.75,1 -i B=solid:0.5,0.5,0.25,0.3"

    # opaque inputs: the output is still unpremultiplied, since alpha is the matte
    "Difference opaque inputs|net.sf.openfx.DifferencePlugin|general|*|comps=RGBA+premult=UnPreMultiplied+mean=0.5,0.5,0.25,0.3125||-i A=file:diffa.pfm#opaque -i B=file:diffb.pfm#opaque"
    "Difference gain offset|net.sf.openfx.DifferencePlugin|general|*|comps=RGBA+mean=0.5,0.5,0.25,0.525||-i A=solid:0.25,0.5,0.75,1 -i B=solid:0.5,0.5,0.25,0.3 gain=2 offset=0.1"
)
