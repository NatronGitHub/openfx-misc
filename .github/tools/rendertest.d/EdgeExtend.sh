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
)
