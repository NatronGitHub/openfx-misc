# shellcheck shell=bash
# The renders of HistEQCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # HistEQCImg on histeq.pfm (halves 0.25 and 0.75). Mode Input Range (mode=0) maps the left
    # half to 0.5 (half the pixels are at or below it, in [0.25, 0.75]) and keeps the right one. A
    # uniform image is kept, and so is any image with NbLevels 0 (a value saved before NbLevels had a
    # minimum of 1). On histeq3.pfm (0.25, 0.5 and 0.75 on a quarter, a quarter and a half) with 2
    # levels, 0.5 is counted in level 1 with 0.75 and becomes 0.75, 0.25 becomes 0.375: a mean of
    # 0.65625 (CImg 4.1.1 looked 0.5 up in level 0 and gave 0.375, a mean of 0.5625, #586).
    "CImgHistEQ Input Range|net.sf.cimg.CImgHistEQ|filter|float|mean=0.625,0.625,0.625,1||-i Source=file:histeq.pfm -i Mask=none mode=0"
    "CImgHistEQ Input Range, 2 levels|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-6+mean=0.65625,0.65625,0.65625,1||-i Source=file:histeq3.pfm -i Mask=none mode=0 nb_levels=2"
    "CImgHistEQ Input Range, uniform|net.sf.cimg.CImgHistEQ|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none mode=0"
    "CImgHistEQ Input Range, NbLevels 0|net.sf.cimg.CImgHistEQ|filter|float|mean=0.5,0.5,0.5,1||-i Source=file:histeq.pfm -i Mask=none mode=0 nb_levels=0"
    # a negative NbLevels (#578: no hard range) leaves the image unchanged, as 0
    "CImgHistEQ Input Range, NbLevels -1|net.sf.cimg.CImgHistEQ|filter|float|mean=0.5,0.5,0.5,1||-i Source=file:histeq.pfm -i Mask=none mode=0 nb_levels=-1"

    # Mode Fraction (mode=1, the default) maps the left half to 0.5 and the right one to 1, and a
    # uniform image to 1 (scaled by 1 / 0.75); NbLevels 1 maps everything to 1, and so does NbLevels
    # 0 (taken as 1). Masked by the alpha histeqm.alpha.pfm (the left half), Fraction counts the
    # left half only (it becomes 1, the right half is kept), or the right half only with Invert (it
    # becomes 1); a mask of 0.5 counts every pixel and blends the result half-way (0.375 and 0.875).
    # With Input Range instead, every max= below would be 0.75, and the means 0.625, except
    # NbLevels 1 (0.75) and 0 (0.5).
    "CImgHistEQ defaults|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.75,0.75,0.75,1+max=1,1,1,1||-i Source=file:histeq.pfm -i Mask=none"
    "CImgHistEQ Fraction|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.75,0.75,0.75,1+max=1,1,1,1||-i Source=file:histeq.pfm -i Mask=none mode=1"
    "CImgHistEQ Fraction, uniform|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.333333,0.666667,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none mode=1"
    "CImgHistEQ Fraction, NbLevels 1|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:histeq.pfm -i Mask=none mode=1 nb_levels=1"
    "CImgHistEQ Fraction, NbLevels 0|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:histeq.pfm -i Mask=none mode=1 nb_levels=0"
    "CImgHistEQ Fraction, mask|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.875,0.875,0.875,1+max=1,1,1,1||-i Source=file:histeq.pfm -i Mask=file:histeq.pfm+histeqm.alpha.pfm mode=1"
    "CImgHistEQ Fraction, inverted mask|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.625,0.625,0.625,1+max=1,1,1,1||-i Source=file:histeq.pfm -i Mask=file:histeq.pfm+histeqm.alpha.pfm mode=1 maskInvert=1"
    "CImgHistEQ Fraction, mask 0.5|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.625,0.625,0.625,1+max=0.875,0.875,0.875,1||-i Source=file:histeq.pfm -i Mask=solid:0.5,0.5,0.5,0.5 mode=1"

    # An infinite input (openfx-misc#601): pixel (0,0) of infsrc.pfm unpremultiplies to (inf, 0.5, 0.25) at alpha
    # 1e-3. HistEQCImg (which renders the whole image, ignoring --window) leaves it out of the range and unchanged,
    # and premultiplies it back to (inf, 5e-4, 2.5e-4), so that the mean of red is infinite; green and blue
    # equalize as histeq.pfm (the infinity gave FLT_MAX, which squashed every other pixel into the first level, and
    # Input Range gave a NaN pixel)
    "CImgHistEQ Input Range, infinity|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-3+mean=inf,0.625,0.625,1+max=inf,0.75,0.75,1||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none mode=0 premult=1 --frames 0"
    "CImgHistEQ Fraction, infinity|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-3+mean=inf,0.75,0.75,1+max=inf,1,1,1||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 --frames 0"
    "CImgHistEQ v2 infinity|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-3+mean=inf,0.625,0.625,1+max=inf,0.75,0.75,1||-m 2 -i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 --frames 0"
)
