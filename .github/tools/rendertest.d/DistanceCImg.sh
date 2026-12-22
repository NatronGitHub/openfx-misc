# shellcheck shell=bash
# The renders of DistanceCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 1 extrapolates the effect
    "CImgDistance mask 1|eu.cimg.Distance|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.001313229+max=1,1,1,0.01111111||-i Mask=solid:1,1,1,1 -i Source=checker:8"
    "CImgDistance mask 1.5|eu.cimg.Distance|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.001313229+max=1,1,1,0.01111111||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=checker:8"
    "CImgDistance mask -0.5|eu.cimg.Distance|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=1,1,1,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=checker:8"
    "CImgDistance 1 mask 1.5|eu.cimg.Distance|filter|float|tol=1e-5+mean=0.5,0.5,0.5,-0.2480302+max=1,1,1,0||-m 1 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=checker:8"
)
