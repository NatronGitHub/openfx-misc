# shellcheck shell=bash
# The renders of ErodeBlur, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ErodeBlur 4 remaps and clamps the values (here only the alpha, the default) even when the blur
    # does nothing (size 0.25: (0.5 - 0.125) / 0.875), and the Blur Alpha Threshold zeroes the alpha
    # even when a box-type filter does not blur (issue #324); with the default (Quasi-Gaussian)
    # filter and a tiny size, the render skips the threshold: an identity.
    "ErodeBlur 4 small|eu.cimg.ErodeBlur|filter|float|notidentity+mean=0.5,0.5,0.5,0.4286||-m 4 -i Source=solid:0.5,0.5,0.5,0.5 -i Mask=none size=0.25"

    # ErodeBlur 4 with equal thresholds (#497; a NaN pixel fails the render): size -0.25 with Blur 3 gives
    # 0 and 0, so a transparent alpha stays 0; size 0.25 with Blur 3 gives 1 and 1, so an opaque alpha stays
    # 1 (the triangle filter of width 0.5 does not reach the next pixel center, even at the image edge)
    "ErodeBlur 4 equal thresholds dilate|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,0||-m 4 -i Source=solid:0.5,0.5,0.5,0 -i Mask=none size=-0.25 blur=3"
    "ErodeBlur 4 equal thresholds erode|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,1||-m 4 -i Source=solid:0.5,0.5,0.5,1 -i Mask=none size=0.25 blur=3"

    # ErodeBlur 5 (#433): on a uniform image the blur does nothing (the edge pixels are repeated), so
    # the alpha is remapped by the thresholds of the radius r = sqrt(|size|/PAR * |size|) (PAR 16/15):
    # defaults (dilate, size 1, r = 0.968): thresholds 0.119263 - 0.109473/r and (1+r-r^2)/(1+3r) - d r^2
    # (d = 1/4 - 0.119263 - 0.124277), 0.1 -> 0.3726; erode, size 3 (r = 2.905), Blur 0.5: 1 - (0.119263 +
    # 0.124277/r), moved halfway to 0.5, and 1 - (0.119263 - 0.109473/r), 0.8 -> 0.5253; size 0.25 (r = 0.242,
    # the low threshold clamped to 0): 0.6 -> 0.4166. Size 0 is an identity.
    "ErodeBlur defaults|eu.cimg.ErodeBlur|filter|float|notidentity+mean=0.5,0.5,0.5,0.3726+tol=0.001||-i Source=solid:0.5,0.5,0.5,0.1 -i Mask=none"
    "ErodeBlur size 3 blur 0.5|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,0.5253+tol=0.001||-i Source=solid:0.5,0.5,0.5,0.8 -i Mask=none size=3,3 blur=0.5"
    "ErodeBlur size 0.25|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,0.4166+tol=0.001||-i Source=solid:0.5,0.5,0.5,0.6 -i Mask=none size=0.25,0.25"
    "ErodeBlur size 0|eu.cimg.ErodeBlur|filter|float|identity+mean=0.5,0.5,0.5,0.6||-i Source=solid:0.5,0.5,0.5,0.6 -i Mask=none size=0,0"
    "ErodeBlur tile|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=-2.5,-2.5 blur=0.3 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 100,100,300,250"

    # Some tiles process R, G and B as well (the RGB of the full render is then filtered too), the
    # others only alpha, the default (the tile check compares every channel). Quality (#490): the
    # reduced blur is the same in a tile (its blocks are aligned on the pixel coordinates), inside
    # the image, along its right edge and at its bottom right corner (the windows stay in the
    # project, as the full render), at render scale 1 (factors 3 and 2) and 0.5 (factor 2); the
    # means, strictly between 0 and 1, show that the result is not uniform; per-axis sizes of
    # different signs (#491)
    "ErodeBlur tile quality|eu.cimg.ErodeBlur|filter|float|nonconst+tile+mean=0.2478,0.2478,0.2478,0.2478+tol=0.001||-i Source=checker:64 -i Mask=none size=12,8 quality=10 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 101,99,301,251"
    # a Quality of 0 or less (#578: no hard range) is 1
    "ErodeBlur quality 1|eu.cimg.ErodeBlur|filter|float|mean=0.192073,0.192073,0.192073,0.192073+tol=0.001||-i Source=checker:64 -i Mask=none size=12,8 quality=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 101,99,301,251"
    "ErodeBlur quality -5|eu.cimg.ErodeBlur|filter|float|mean=0.192073,0.192073,0.192073,0.192073+tol=0.001||-i Source=checker:64 -i Mask=none size=12,8 quality=-5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 101,99,301,251"
    "ErodeBlur tile quality right edge|eu.cimg.ErodeBlur|filter|float|nonconst+tile+mean=0.2535,0.2535,0.2535,0.2535+tol=0.001||-i Source=checker:64 -i Mask=none size=12,8 quality=10 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 640,200,720,300"
    "ErodeBlur tile quality bottom right corner|eu.cimg.ErodeBlur|filter|float|nonconst+tile+mean=0.0820,0.0820,0.0820,0.0820+tol=0.001||-i Source=checker:64 -i Mask=none size=12,8 quality=10 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 640,0,720,80"
    "ErodeBlur tile quality scale 0.5|eu.cimg.ErodeBlur|filter|float|nonconst+tile+mean=0.6671,0.6671,0.6671,0.6671+tol=0.001||-i Source=checker:64 -i Mask=none size=-6,-6 quality=4 --scale 0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 51,49,151,125"
    "ErodeBlur tile signs differ|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:16 -i Mask=none size=3,-2 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 100,100,300,250"

    # ErodeBlur 5: an axis of size 0 is not blurred. With size 4,0, the edges between rows are kept as they are
    # (a window across one, far from the edges between columns, keeps a mean of 0.5), and the edges between
    # columns are eroded
    "ErodeBlur size 4,0 keeps the y edges|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,0.5+tol=1e-6||-i Source=checker:64 -i Mask=none size=4,0 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 20,56,44,72"
    "ErodeBlur size 4,0 erodes the x edges|eu.cimg.ErodeBlur|filter|float|mean=0.2676,0.2676,0.2676,0.2676+tol=0.001||-i Source=checker:64 -i Mask=none size=4,0 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 56,20,72,44"
    "ErodeBlur tile scale 0.5|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=1.5,1.5 --scale 0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 50,50,150,125"

    # The default channels (alpha only, #503): the tile check compares the filtered alpha. An Alpha
    # input gives an Alpha output (one-channel files), an RGB input an RGB output (no alpha file).
    "ErodeBlur tile alpha|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=-2.5,-2.5 blur=0.3 --frames 0 --window 100,100,300,250"
    "ErodeBlur tile quality alpha|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:64 -i Mask=none size=12,8 quality=10 --frames 0 --window 101,99,301,251"
    "ErodeBlur tile quality scale 0.5 alpha|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:64 -i Mask=none size=-6,-6 quality=4 --scale 0.5 --frames 0 --window 51,49,151,125"
    "ErodeBlur tile Alpha input|eu.cimg.ErodeBlur|filter|float|comps=Alpha+nonconst+tile||-i Source=checker:8#alpha -i Mask=none size=-2.5,-2.5 blur=0.3 --frames 0 --window 100,100,300,250"
    "ErodeBlur tile RGB input|eu.cimg.ErodeBlur|filter|float|comps=RGB+nonconst+tile||-i Source=checker:8#rgb -i Mask=none size=-2.5,-2.5 blur=0.3 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 100,100,300,250"
    # ErodeBlur 5 takes the pixels outside the image as the nearest pixel: a matte that fills the image
    # keeps its border (PIKColor's Erode1: alpha only, both sizes from Erode, Blur 0)
    "ErodeBlur alpha 1 keeps the image border|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,1+tol=1e-6||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none size=2,2 blur=0 --frames 0 --window 0,0,8,8"
    # An infinite value through the reduced blur (Size -16: a blur of 32 above Quality 15, reduced by 3, an odd
    # factor) gives no NaN (#690): infmid's (32,24) unpremultiplies to +inf (0 times +inf was NaN next to where it
    # ends), and the remap clamps the dilated values to 1
    "ErodeBlur quality infinity|eu.cimg.ErodeBlur|filter|float|max=1,1,1,1||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 size=-16,-16 --frames 0"

    # ErodeBlur 5 (the nearest pixel repeated outside the image): the masked-out margin of the expanded RoD is
    # black outside the source, as in the full render (CImgFilter.h; see BlurCImg.sh)
    "ErodeBlur masked-out margin tile|eu.cimg.ErodeBlur|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=-2,-2 --frames 0 --window 99,104,101,120"

)
# ErodeBlur 5, non-finite samples (nfblur.pfm, see BlurCImg.sh) dilated by 3 (the FIR Gaussian of size 6, radius 9):
# the remap of a NaN blur is NaN (uncrossed; (18,8): a NaN sample; (39,40): opposite infinities), that of +inf is 1,
# that of -inf 0 ((48,40)); with Blur -3 the thresholds cross, and the remap is a step at the low one, 1 for NaN as
# well; with Blur -1e40 the high threshold is beyond the float range, and ErodeBlur renders the same step on the CPU
_a="--nonfinite-inputs -i Source=file:nfblur.pfm -i Mask=none size=-3,-3 expandRoD=0 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0"
tests+=(
    "ErodeBlur non-finite, NaN|eu.cimg.ErodeBlur|filter|float|mean=nan,1,1,1+tol=1e-6||$_a --window 18,8,19,9"
    "ErodeBlur non-finite, opposite infinities|eu.cimg.ErodeBlur|filter|float|mean=1,nan,1,1+tol=1e-6||$_a --window 39,40,40,41"
    "ErodeBlur non-finite, -inf|eu.cimg.ErodeBlur|filter|float|mean=1,0,1,1+tol=1e-6||$_a --window 48,40,49,41"
    "ErodeBlur non-finite, crossed thresholds|eu.cimg.ErodeBlur|filter|float|mean=1,1,1,1+tol=1e-6||$_a blur=-3 --window 18,8,19,9"
    "ErodeBlur crossed thresholds beyond FLT_MAX|eu.cimg.ErodeBlur|filter|float|mean=1,1,1,1+tol=1e-6||$_a blur=-1e40 --window 18,8,19,9"
)
unset _a

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "ErodeBlur GPU keyed|eu.cimg.ErodeBlur|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 -i Mask=none -s size@0=-2,-2 -s size@4=6,6 -s blur@0=0.5 -s blur@4=2 --window 105,103,145,129 --frames 3,0,1"
)
