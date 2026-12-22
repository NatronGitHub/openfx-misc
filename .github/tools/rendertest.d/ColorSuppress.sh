# shellcheck shell=bash
# The renders of ColorSuppress, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # The colour plug-ins keep the infinity, and give no NaN where their formula meets it: a zero matrix
    # coefficient (ColorMatrix, WhiteBalance with XYZ Scaling in XYZ), Multiply by 0, Saturation 2 ((1 - s) l + s v
    # is -inf + inf in red: the limit is +inf, and -inf in green and blue), a suppression of the infinite channel
    # (ColorSuppress Red 1: inf - inf, whose limit is the largest other channel, 0.5; Red 0.5 stays infinite), the
    # Preserve Luminance shift (the limit of the difference of the luminances, +inf where the infinite red is
    # suppressed, so that every channel is +inf), Saturation 1 (0 inf: the input) and Saturation 0 with the Maximum
    # luminance (the luminance, +inf). The sign of an expected infinity is checked on the output image.
    "ColorSuppress red 1 infinity|net.sf.openfx.ColorSuppress|filter|float|tol=1e-6+max=0.0005,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 redSuppress=1 --frames 0 --window 0,0,1,1"
    "ColorSuppress red 0.5 infinity|net.sf.openfx.ColorSuppress|filter|float|tol=1e-6+max=inf,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 redSuppress=0.5 --frames 0 --window 0,0,1,1"
    "ColorSuppress red 1 preserve luminance infinity|net.sf.openfx.ColorSuppress|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 redSuppress=1 preserveLuma=1 --frames 0 --window 0,0,1,1"
    "ColorSuppress red 0.5 preserve luminance infinity|net.sf.openfx.ColorSuppress|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 redSuppress=0.5 preserveLuma=1 --frames 0 --window 0,0,1,1"
    # An RGB image has no alpha to premultiply by: with Output "Image and Alpha", (Un)premult and its Invert on, version
    # 2 keeps the suppressed colour (0.3, 0.1, 0.3; it multiplied it by 1 - 1 = 0, black, before). Version 1
    # premultiplies it by the suppress mask (0.5 here), as before. The output is RGB only on a host that ignores the
    # clip preferences (RGBA is requested for that mode, and the filter context's Source is RGBA).
    "ColorSuppress RGB, image and alpha, premult inverted|net.sf.openfx.ColorSuppress|general|float|comps=RGB+mean=0.3,0.1,0.3+tol=1e-6||--components rgba,rgb,alpha --keep-components=all -i Source=solid:0.8,0.1,0.3,1#rgb -i Mask=none redSuppress=1 outputMode=2 premult=1 premultInvert=1"
    "ColorSuppress 1 RGB, image and alpha, premult inverted|net.sf.openfx.ColorSuppress|general|float|comps=RGB+mean=0.15,0.05,0.15+tol=1e-6||-m 1 --components rgba,rgb,alpha --keep-components=all -i Source=solid:0.8,0.1,0.3,1#rgb -i Mask=none redSuppress=1 outputMode=2 premult=1 premultInvert=1"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version, in the Alpha and Image and Alpha
    # output modes too
    "ColorSuppress alpha, mask -0.5|net.sf.openfx.ColorSuppress|filter|float|mean=0.8,0.1,0.3,1+tol=1e-6||-i Source=solid:0.8,0.1,0.3,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 redSuppress=1 outputMode=1"
    "ColorSuppress image and alpha, mask 1.5|net.sf.openfx.ColorSuppress|filter|float|mean=0.3,0.1,0.3,0.5+tol=1e-6||-i Source=solid:0.8,0.1,0.3,1 -i Mask=solid:1.5,1.5,1.5,1.5 redSuppress=1 outputMode=2"
    "ColorSuppress 1 image and alpha, mask 1.5|net.sf.openfx.ColorSuppress|filter|float|mean=0.05,0.1,0.3,0.25+tol=1e-6||-m 1 -i Source=solid:0.8,0.1,0.3,1 -i Mask=solid:1.5,1.5,1.5,1.5 redSuppress=1 outputMode=2"
)
