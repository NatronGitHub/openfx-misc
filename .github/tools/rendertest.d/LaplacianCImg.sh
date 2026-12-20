# shellcheck shell=bash
# The renders of LaplacianCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Quality (Blur 5's): Box, Triangle and Quadratic (filter=2, 3, 4) and the FIR Gaussian are blurred on the
    # image reduced by an integer factor (8 at size 40, Quality 5), which reads two reduced pixels more than the
    # kernel: a tile must match the full render, also at render scale 1/2
    "CImgLaplacian Box Quality tile|net.sf.cimg.CImgLaplacian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=5 --frames 0 --window 100,100,300,250"
    "CImgLaplacian Quadratic Quality tile|net.sf.cimg.CImgLaplacian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=4 quality=5 --frames 0 --window 100,100,300,250"
    "CImgLaplacian FIR Quality tile, scale 1/2|net.sf.cimg.CImgLaplacian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 quality=5 --scale 0.5 --frames 0 --window 50,50,150,125"
    "CImgLaplacian FIR impulse|net.sf.cimg.CImgLaplacian|filter|float|tol=1e-4+mean=0.11111,0.11111,0.11111,0||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 --frames 0 --window 32,24,33,25"

    # below size 2/3, the FIR Gaussian does not blur: Laplacian 5 is 0 everywhere, while Laplacian 4 (IIR) is not
    "CImgLaplacian FIR small|net.sf.cimg.CImgLaplacian|filter|float|tol=1e-6+max=0,0,0,0||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
    "CImgLaplacian size 0 identity|net.sf.cimg.CImgLaplacian|filter|float|identity||-i Source=file:impulse.pfm -i Mask=none size=0,0"
    "CImgLaplacian 4 small|net.sf.cimg.CImgLaplacian|filter|float|nonconst||-m 4 -i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
)
