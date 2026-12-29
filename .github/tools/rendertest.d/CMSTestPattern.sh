# shellcheck shell=bash
# The renders of CMSTestPattern, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the default cube size, 32: 182 x 181 patches of 7x7 pixels, larger than the project (the bounds are those
    # of the render window)
    "CMSTestPattern defaults|net.sf.openfx.CMSTestPattern|generator|float|nonconst+bounds=0,0,1274,1267+range=0,1||--frames 0 --window 0,0,1280,1280"
    # cube size 16: 64 x 64 patches
    "CMSTestPattern cube size 16|net.sf.openfx.CMSTestPattern|generator|byte|bounds=0,0,448,448+range=0,1||cubeSize=16 --frames 0"
    # cube size 2: 3 x 3 patches, the 8 corners of the cube and a black slot, so each colour channel is 1 in
    # 4 patches of 9
    "CMSTestPattern cube size 2|net.sf.openfx.CMSTestPattern|generator|*|multipar=true+bounds=0,0,21,21+mean=0.444444,0.444444,0.444444,1+tol=1e-5||cubeSize=2 --frames 0"
    # the same image at every frame
    "CMSTestPattern frames|net.sf.openfx.CMSTestPattern|generator|float|framessame||cubeSize=3 --frames 0,1"
)
