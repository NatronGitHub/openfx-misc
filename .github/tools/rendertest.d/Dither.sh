# shellcheck shell=bash
# The renders of Dither, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the noise is uniform in +- (Amount/2) (1 + 2 sqrt(x)): on a mid grey, +- 0.1207 at the default Amount
    # (0.1); the mean stays 0.5 and the image is not constant (all the channels, alpha included, are
    # processed by default)
    "Dither defaults|net.sf.openfx.Dither|filter|float|mean=0.5,0.5,0.5,0.5+tol=2e-3+nonconst+range=0.379,0.621||-i Source=solid:0.5,0.5,0.5,0.5"
    # an Amount of 0 is an identity
    "Dither amount 0|net.sf.openfx.Dither|filter|*|identity||-i Source=solid:0.2,0.5,0.8,1 amount=0"
    # Amount 0.5 on black: within +- 0.25 (float; the integer depths clamp)
    "Dither amount 0.5, black|net.sf.openfx.Dither|filter|float|mean=0,0,0,0+tol=3e-3+nonconst+range=-0.25,0.25||-i Source=solid:0,0,0,0 amount=0.5"
    # without Static Seed, each frame gets its own pattern; with it, the frames get the same one
    "Dither frames differ|net.sf.openfx.Dither|filter|float|mean=0.5,0.5,0.5,0.5+tol=2e-3+framesdiffer||-i Source=solid:0.5,0.5,0.5,0.5"
    "Dither static seed|net.sf.openfx.Dither|filter|float|mean=0.5,0.5,0.5,0.5+tol=2e-3+framessame||-i Source=solid:0.5,0.5,0.5,0.5 staticSeed=1"
    # the pattern depends only on the pixel, the seed and the frame: a tile rendered with 4 threads is the same
    # region of the full render, bit for bit, with and without Mono Dither
    "Dither tile|net.sf.openfx.Dither|filter|float|nonconst+tile||-i Source=solid:0.5,0.5,0.5,0.5 --threads 4 --frames 0 --window 100,100,300,250"
    # (Un)premult with A checked (the default): A is not dithered (its checkbox is disabled), and the dithered
    # unpremultiplied colour (1 +- 0.15) is multiplied back by the input alpha; at alpha 2, the colour is dithered
    # as it is (SupportExt #414)
    "Dither unpremult keeps alpha|net.sf.openfx.Dither|filter|float|mean=0.5,0.5,0.5,0.5+tol=2e-3+nonconst||-i Source=solid:0.5,0.5,0.5,0.5 premult=1"
    "Dither unpremult, alpha 2|net.sf.openfx.Dither|filter|float|mean=0.5,0.5,0.5,2+tol=2e-3+nonconst||-i Source=solid:0.5,0.5,0.5,2 premult=1"
    "Dither mono tile|net.sf.openfx.Dither|filter|float|nonconst+tile||-i Source=solid:0.5,0.5,0.5,0.5 monoDither=1 --threads 4 --frames 0 --window 100,100,300,250"
)
