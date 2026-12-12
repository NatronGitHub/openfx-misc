# shellcheck shell=bash
# The renders of EdgeExtend, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # EdgeExtend merges the image over its blurred version even when the size is too small to blur:
    # A over A is not A where alpha < 1 (5 slices: alpha 1 - 0.5^32, RGB 0.5 * alpha), not an identity (issue #337)
    "EdgeExtend small|eu.cimg.EdgeExtend|filter|float|notidentity+mean=0.5,1,1.5,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none edgeExtendSize=0.1"
)
