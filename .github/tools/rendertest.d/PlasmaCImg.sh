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
)
