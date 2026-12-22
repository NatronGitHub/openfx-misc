# shellcheck shell=bash
# The renders of Despill, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 1 extrapolates the effect
    "Despill mask 1|net.sf.openfx.Despill|filter|float|tol=1e-5+mean=0.2,0.25,0.3,1+max=0.2,0.25,0.3,1||-i Mask=solid:1,1,1,1 -i Source=solid:0.2,0.8,0.3,1"
    "Despill mask 1.5|net.sf.openfx.Despill|filter|float|tol=1e-5+mean=0.2,0.25,0.3,1+max=0.2,0.25,0.3,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.2,0.8,0.3,1"
    "Despill mask -0.5|net.sf.openfx.Despill|filter|float|tol=1e-5+mean=0.2,0.8,0.3,1+max=0.2,0.8,0.3,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=solid:0.2,0.8,0.3,1"
    "Despill 1 mask 1.5|net.sf.openfx.Despill|filter|float|tol=1e-5+mean=0.2,-0.02500001,0.3,1+max=0.2,-0.02500001,0.3,1||-m 1 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.2,0.8,0.3,1"
)
