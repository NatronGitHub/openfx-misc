# shellcheck shell=bash
# The renders of RGB709ToLab, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # an infinite colour gives the limits of the formulas (openfx-supportext#496), not NaN: pixel (0,0) of infopp.pfm
    # unpremultiplies to (-inf, inf, 0.25), whose L* is inf, a* -inf and b* 0, premultiplied again by its alpha 1e-3;
    # the other pixels are grey (a* = b* = 0). A NaN fails the render.
    "RGB709ToLab infinite colour|net.sf.openfx.RGB709ToLab|filter|float|tol=1e-3+mean=inf,-inf,0,1||-i Source=file:infopp.pfm+infsrc.alpha.pfm premult=1 --frames 0"
)
