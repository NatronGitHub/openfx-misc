# shellcheck shell=bash
# The renders of PlasmaCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Plasma has no Source in the generator context (CImgFilter), and its Offset defaults to 0.5
    # there: the plasma is around grey, not added to an input
    "Plasma generator|net.sf.cimg.CImgPlasma|generator|float|nonconst+bounds=0,0,720,576||"
)
