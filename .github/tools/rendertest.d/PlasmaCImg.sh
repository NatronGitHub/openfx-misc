# shellcheck shell=bash
# The renders of PlasmaCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Plasma has no Source in the generator context (CImgFilter), and its Offset defaults to 0.5
    # there: the plasma is around grey, not added to an input
    "Plasma generator|net.sf.cimg.CImgPlasma|generator|float|nonconst+bounds=0,0,720,576||"

    # The time domain in the general context, where Source is optional (Natron#3010): the connected Source's frame
    # range (hostDemo gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "PlasmaCImg range, Source|net.sf.cimg.CImgPlasma|general|float|timedomain=0,25||-i Source=ramp -i Mask=none --frames 0"
    "PlasmaCImg range, Mask only|net.sf.cimg.CImgPlasma|general|float|timedomain=default||-i Source=none -i Mask=ramp --frames 0"
    "PlasmaCImg range, no input|net.sf.cimg.CImgPlasma|general|float|timedomain=default||-i Source=none -i Mask=none --frames 0"
    "PlasmaCImg range, filter context (host default)|net.sf.cimg.CImgPlasma|filter|float|timedomain=default||-i Source=ramp -i Mask=none --frames 0"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgPlasma mask 1|net.sf.cimg.CImgPlasma|filter|float|tol=1e-5+mean=0.1860928,0.6874628,0.8265371,1+max=0.9374765,1.189884,1.323055,1||-i Mask=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 staticSeed=1 --frames 0"
    "CImgPlasma mask 1.5|net.sf.cimg.CImgPlasma|filter|float|tol=1e-5+mean=0.1860928,0.6874628,0.8265371,1+max=0.9374765,1.189884,1.323055,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.25,0.5,0.75,1 staticSeed=1 --frames 0"
    "CImgPlasma mask -0.5|net.sf.cimg.CImgPlasma|filter|float|tol=1e-5+mean=0.25,0.5,0.75,1+max=0.25,0.5,0.75,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=solid:0.25,0.5,0.75,1 staticSeed=1 --frames 0"
    "CImgPlasma 2 mask 1.5|net.sf.cimg.CImgPlasma|filter|float|tol=1e-5+mean=0.1541392,0.7811941,0.8648057,1+max=1.281215,1.534825,1.609583,1||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.25,0.5,0.75,1 staticSeed=1 --frames 0"
)
