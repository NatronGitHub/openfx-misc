# shellcheck shell=bash
# The renders of HueCorrect, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # an infinite colour gives the limits of the HSV conversions (openfx-supportext#496), not NaN: pixel (0,0) of
    # infsrc.pfm unpremultiplies to (inf, 0.5, 0.25), and a Hue curve of 1.5 everywhere makes it (inf, inf, 0),
    # premultiplied again by its alpha 1e-3; the grey pixels (S = 0) are unchanged. A NaN fails the render.
    "HueCorrect infinite colour|net.sf.openfx.HueCorrect|filter|float|tol=1e-3+mean=inf,inf,0.5,1||--parametric -i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:0=0,1.5,1,1.5 --frames 0"
)
