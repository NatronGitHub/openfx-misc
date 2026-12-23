# shellcheck shell=bash
# The renders of InpaintCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a region (the Mask) of 1.5
    # renders as a region of 1; the obsolete version 1 extrapolates the inpainting there
    "CImgInpaint region 1|eu.cimg.Inpaint|filter|float|tol=1e-5+mean=0,0,0,1+max=0,0,0,1||-i Mask=file:inpregion.pfm+inpregion.alpha.pfm -i Source=file:impulse3.pfm --frames 0"
    "CImgInpaint region 1.5|eu.cimg.Inpaint|filter|float|tol=1e-5+mean=0,0,0,1+max=0,0,0,1||-i Mask=file:inpregion15.pfm+inpregion15.alpha.pfm -i Source=file:impulse3.pfm --frames 0"
    "CImgInpaint 1 region 1.5|eu.cimg.Inpaint|filter|float|tol=1e-5+mean=-0.0004882812,-0.0004882812,-0.0004882812,1+max=0,0,0,1||-m 1 -i Mask=file:inpregion15.pfm+inpregion15.alpha.pfm -i Source=file:impulse3.pfm --frames 0"
)
