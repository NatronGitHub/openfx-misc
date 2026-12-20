# shellcheck shell=bash
# The renders of SharpenCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    "CImgSharpen FIR impulse|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.11111,1.11111,1.11111,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 --frames 0 --window 32,24,33,25"
    "CImgSharpen maximum|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.05,1.05,1.05,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 maximum=0.05 --frames 0 --window 32,24,33,25"
    "CImgSharpen minimum|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.01111,1.01111,1.01111,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 minimum=0.1 --frames 0 --window 32,24,33,25"
    "CImgSharpen 4 box|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.66667,1.66667,1.66667,1||-m 4 -i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"

    # a difference of 3 - 1 = 2 (box of 3 on a peak of 3): clamped to the Maximum 1 in version 5, not in version 4
    "CImgSharpen box above 1|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=4,4,4,1||-i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSharpen 4 box above 1|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=5,5,5,1||-m 4 -i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"

    # the default FIR Gaussian does not blur below size 2/3 (an identity); the IIR Gaussian of version 4 does
    "CImgSharpen FIR small|net.sf.cimg.CImgSharpen|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none size=0.5,0.5"
    "CImgSharpen 4 small|net.sf.cimg.CImgSharpen|filter|float|notidentity||-m 4 -i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
    # Quality (Blur 5's, see LaplacianCImg.sh): a tile must match the full render
    "CImgSharpen Box Quality tile|net.sf.cimg.CImgSharpen|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=5 --frames 0 --window 100,100,300,250"
    "CImgSharpen Triangle Quality tile|net.sf.cimg.CImgSharpen|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=3 quality=5 --frames 0 --window 100,100,300,250"
    "CImgSharpen maximum 0|net.sf.cimg.CImgSharpen|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none maximum=0"
)
