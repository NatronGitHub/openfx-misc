# shellcheck shell=bash
# The renders of EqualizeCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # EqualizeCImg 2.1 (default levels 4096, Min 0, Max 1) on eq*.pfm: half a constant, half a ramp of 32 values
    # u_k = (64 k + 32.25) / 4095 (48 pixels each). The histogram counts u_k in level floor(4096 u_k) = 64 k + 32,
    # and equalize() looks it up in that level: u_k becomes 48 (k + 1) / counted. Clamp to Range
    # (the default) counts the constant as Max (1): counted = 3072, u_k becomes (k + 1) / 64, the constant 1, and
    # the mean is (1536 + 48 * 528 / 64) / 3072 = 0.62890625, the same for 1 + 2^-23, 1 and 2 (their clamped
    # value). Unchecked, 1 + 2^-23 and 2 are not counted: counted = 1536 and u_k becomes (k + 1) / 32; they are
    # left unchanged, a mean of (1536 + 792) / 3072 + 2^-24 = 0.7578125 (1 + 2^-23) and
    # (3072 + 792) / 3072 = 1.2578125 (2); 1 is counted (0.62890625).
    # With 2 levels, a uniform 0.6 is counted in level 1 and becomes 1 (CImg 4.1.1 looked it up one level lower,
    # level 0, and gave 0, #586). A uniform 0.6 above Max 0.5, Clamp to Range unchecked, is left unchanged
    # (4.1.1 looked it up in the last level, which is empty here since nothing is counted, and gave Min, 0). NaN
    # values are left unchanged too: see
    # the CImgExpression equalize() cases (hostDemo inputs must be finite).
    "CImgEqualize above max|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.62890625,0.62890625,0.62890625,1||-i Source=file:eqhi.pfm"
    "CImgEqualize max|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.62890625,0.62890625,0.62890625,1||-i Source=file:eq1.pfm"
    "CImgEqualize 2|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.62890625,0.62890625,0.62890625,1||-i Source=file:eq2.pfm"
    "CImgEqualize above max no clamp|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.7578125,0.7578125,0.7578125,1||-i Source=file:eqhi.pfm clampToRange=0"
    "CImgEqualize max no clamp|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.62890625,0.62890625,0.62890625,1||-i Source=file:eq1.pfm clampToRange=0"
    "CImgEqualize 2 no clamp|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=1.2578125,1.2578125,1.2578125,1||-i Source=file:eq2.pfm clampToRange=0"
    "CImgEqualize 2 levels, uniform|net.sf.cimg.CImgEqualize|filter|float|mean=1,1,1,1||-i Source=solid:0.6,0.6,0.6,1 nb_levels=2"
    "CImgEqualize 2 levels, above max no clamp|net.sf.cimg.CImgEqualize|filter|float|mean=0.6,0.6,0.6,1||-i Source=solid:0.6,0.6,0.6,1 nb_levels=2 max_value=0.5 clampToRange=0"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgEqualize mask 1|net.sf.cimg.CImgEqualize|filter|float|tol=1e-5+mean=0.6289062,0.6289062,0.6289062,1+max=1,1,1,1||-i Mask=solid:1,1,1,1 -i Source=file:eq2.pfm"
    "CImgEqualize mask 1.5|net.sf.cimg.CImgEqualize|filter|float|tol=1e-5+mean=0.6289062,0.6289062,0.6289062,1+max=1,1,1,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:eq2.pfm"
    "CImgEqualize mask -0.5|net.sf.cimg.CImgEqualize|filter|float|tol=1e-5+mean=1.125061,1.125061,1.125061,1+max=2,2,2,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=file:eq2.pfm"
    "CImgEqualize 2 mask 1.5|net.sf.cimg.CImgEqualize|filter|float|tol=1e-5+mean=0.3808289,0.3808289,0.3808289,1+max=0.5038157,0.5038157,0.5038157,1||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:eq2.pfm"
)
