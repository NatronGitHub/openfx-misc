# shellcheck shell=bash
# The renders of EdgeExtend, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # EdgeExtend merges the image over its blurred version even when the size is too small to blur:
    # A over A is not A where alpha < 1 (5 slices: alpha 1 - 0.5^32, RGB 0.5 * alpha), not an identity (issue #337)
    "EdgeExtend small|eu.cimg.EdgeExtend|filter|float|notidentity+mean=0.5,1,1.5,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none edgeExtendSize=0.1"
    # Unpremult Result divides by every alpha above 0: a uniform premultiplied colour (0.25, 0.5, 0.75) at alpha
    # 1e-10, whose merged alpha stays below FLT_EPSILON, comes out as that colour (version 4.1 left it undivided, black)
    "EdgeExtend unpremult tiny alpha|eu.cimg.EdgeExtend|filter|float|tol=1e-6+mean=0.25,0.5,0.75,3.2e-9||-i Source=solid:2.5e-11,5e-11,7.5e-11,1e-10 -i Mask=none edgeExtendUnpremult=1"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 4 extrapolates the effect
    "EdgeExtend mask 1|eu.cimg.EdgeExtend|filter|float|tol=1e-5+mean=0.5,1,1.5,1+max=0.5,1,1.5,1||-i Mask=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,0.5 edgeExtendSize=0.1"
    "EdgeExtend mask 1.5|eu.cimg.EdgeExtend|filter|float|tol=1e-5+mean=0.5,1,1.5,1+max=0.5,1,1.5,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.25,0.5,0.75,0.5 edgeExtendSize=0.1"
    "EdgeExtend mask -0.5|eu.cimg.EdgeExtend|filter|float|tol=1e-5+mean=0.25,0.5,0.75,0.5+max=0.25,0.5,0.75,0.5||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=solid:0.25,0.5,0.75,0.5 edgeExtendSize=0.1"
    "EdgeExtend 4 mask 1.5|eu.cimg.EdgeExtend|filter|float|tol=1e-5+mean=0.625,1.25,1.875,1.25+max=0.625,1.25,1.875,1.25||-m 4 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.25,0.5,0.75,0.5 edgeExtendSize=0.1"

    # the masked-out margin of the expanded RoD is black outside the source (the Nearest boundary), as in the
    # full render (CImgFilter.h; see BlurCImg.sh)
    "EdgeExtend masked-out margin tile|eu.cimg.EdgeExtend|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 edgeExtendSize=5 --frames 0 --window 99,104,101,120"
    "EdgeExtend 4 masked-out margin tile|eu.cimg.EdgeExtend|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-m 4 -i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 edgeExtendSize=5 --frames 0 --window 99,104,101,120"
)
tests+=(
    # the channels to process are secret (render() needs all four): one unchecked by a script is ignored, where it
    # made render() overrun its image and crash. In the margin that Expand RoD adds, an ignored R is extended like G
    # and B (an unprocessed one would be black there, as the source is, CImgFilter.h)
    "EdgeExtend secret channels to process|eu.cimg.EdgeExtend|filter|float|tol=1e-5+mean=0.2,0.4,0.6,1||-i Source=file:pe.pfm@100,100 -i Mask=none NatronOfxParamProcessR=0 --frames 0 --window 98,110,99,111"
    "EdgeExtend 4 secret channels to process|eu.cimg.EdgeExtend|filter|float|tol=1e-5+mean=0.2,0.4,0.6,1||-m 4 -i Source=file:pe.pfm@100,100 -i Mask=none NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 --frames 0 --window 98,110,99,111"
)
