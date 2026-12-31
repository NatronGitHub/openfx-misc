# shellcheck shell=bash
# The renders of HueShift, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # HueShift: one matrix in CIE XYZ (Rec. 709 primaries, D65) on (0.5, 0.25, 0.125), whose luminance is
    # 0.294147. The defaults are an identity; Overall Saturation 0 gives the luminance (grey, tinted with the
    # Output Graypoint: here the source colour itself); the source as Input Graypoint has X = Z = 0, so it is
    # neutral (grey); Hue Rotation 180 is Overall Saturation -1 (2 luma - colour), 90 goes negative (float)
    "HueShift default|net.sf.openfx.HueShift|filter|*|identity+mean=0.5,0.25,0.125,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none"
    "HueShift overall saturation 0|net.sf.openfx.HueShift|filter|*|notidentity+mean=0.294147,0.294147,0.294147,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0"
    "HueShift output graypoint, saturation 0|net.sf.openfx.HueShift|filter|*|notidentity+mean=0.5,0.25,0.125,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 outGray=0.5,0.25,0.125"
    "HueShift input graypoint|net.sf.openfx.HueShift|filter|*|notidentity+mean=0.294147,0.294147,0.294147,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none inGray=0.5,0.25,0.125"
    "HueShift hue rotation 180|net.sf.openfx.HueShift|filter|*|mean=0.088293,0.338293,0.463293,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none hueRotation=180"
    "HueShift hue rotation 90|net.sf.openfx.HueShift|filter|float|mean=-0.211599,0.449571,0.244318,1+tol=0.0001||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none hueRotation=90"
    "HueShift saturation along a green axis 0|net.sf.openfx.HueShift|filter|*|mean=0.542616,0.236756,0.130657,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none color=0,1,0 colorSaturation=0"
    "HueShift brightness 0.5|net.sf.openfx.HueShift|filter|*|mean=0.25,0.125,0.0625,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none brightness=0.5"
    "HueShift red only, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.294147,0.25,0.125,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0"
    "HueShift no channel|net.sf.openfx.HueShift|filter|*|identity+mean=0.5,0.25,0.125,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0"
    "HueShift mix 0.5, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.397073,0.272073,0.209573,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 mix=0.5"
    "HueShift mask 0.5, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.397073,0.272073,0.209573,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 saturation=0"

    # Mask From Input: a channel of the source is the mask, over the Mask input; Inject (custom layers, on a
    # multiplane host) writes the mask into the mask layer, so the render is never an identity (hostDemo
    # renders the color layer only)
    "HueShift mask from input alpha, saturation 0|net.sf.openfx.HueShift|filter|*|notidentity+mean=0.397073,0.272073,0.209573,0.5||-i Source=solid:0.5,0.25,0.125,0.5 -i Mask=solid:0,0,0,0 saturation=0 maskChannelInput=A"
    "HueShift mask from input blue, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.474268,0.255518,0.146143,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 maskChannelInput=B"
    # a Mix above 1 is clamped to 1 before the mask weighs it, as with the Mask input: the same as Mix 1
    "HueShift mask from input blue, mix 2, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.474268,0.255518,0.146143,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 maskChannelInput=B mix=2"
    "HueShift mask from input blue inverted, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.319878,0.288628,0.273003,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 maskChannelInput=B maskInvert=1"
    # the weight, the mask times Mix, is clamped to [0, 1], not the mask: 0.75 for a mask of 1.5 and Mix 0.5; with
    # Fringe and Invert Mask, 0.5 (1 + 4 x 0.1 x 1.1) = 0.72 for a mask of -0.1
    "HueShift mask from input alpha 1.5, mix 0.5, saturation 0|net.sf.openfx.HueShift|filter|float|mean=0.345610,0.283110,0.251860,1.5||-i Source=solid:0.5,0.25,0.125,1.5 -i Mask=none saturation=0 maskChannelInput=A mix=0.5"
    "HueShift fringe, inverted mask from input alpha -0.1, mix 0.5, saturation 0|net.sf.openfx.HueShift|filter|float|mean=0.351786,0.281786,0.246786,-0.1||-i Source=solid:0.5,0.25,0.125,-0.1 -i Mask=none saturation=0 maskChannelInput=A maskFringe=1 maskInvert=1 mix=0.5"
    "HueShift mask from input alpha, RGB|net.sf.openfx.HueShift|filter|*|mean=0,0,0|error:the input has no alpha~Non-existent channel used for mask|--components rgba,rgb,alpha -i Source=solid:0.5,0.25,0.125,1#rgb -i Mask=none saturation=0 maskChannelInput=A"
    "HueShift multiplane, mask from input blue|net.sf.openfx.HueShift|filter|float|mean=0.474268,0.255518,0.146143,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 -s maskChannelInput=Color.B"
    "HueShift multiplane, mask from another layer of the input|net.sf.openfx.HueShift|filter|float|notidentity+mean=0.397073,0.272073,0.209573,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Source@BackMotionVector=solid:0.5,0.75,0,0 -i Mask=solid:0,0,0,0 saturation=0 -s maskChannelInput=Backward.U"
    "HueShift inject, mask 0.5, saturation 0|net.sf.openfx.HueShift|filter|float|notidentity+mean=0.397073,0.272073,0.209573,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 saturation=0 inject=1"
    "HueShift inject, mix 0|net.sf.openfx.HueShift|filter|float|notidentity+mean=0.5,0.25,0.125,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 mix=0 inject=1"
    "HueShift inject without a mask, mix 0|net.sf.openfx.HueShift|filter|float|identity+mean=0.5,0.25,0.125,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Mask=none mix=0 inject=1"
    "HueShift unpremult, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.147073,0.147073,0.147073,0.5||-i Source=solid:0.25,0.125,0.0625,0.5 -i Mask=none saturation=0 premult=1"
    "HueShift RGB, saturation 0|net.sf.openfx.HueShift|filter|*|comps=RGB+mean=0.294147,0.294147,0.294147||--components rgba,rgb,alpha -i Source=solid:0.5,0.25,0.125,1#rgb -i Mask=none saturation=0"

    # Opposite infinities in one pixel (infopp.pfm: pixel (0,0) unpremultiplies to (-inf, inf, 0.25)) give the limit
    # of the matrix product, not NaN (inf - inf): the luminance weighs green more than red, so Overall Saturation 0
    # (every channel the luminance) and Hue Rotation 180 (2 luma - colour) give +inf in every channel. The sign of an
    # expected infinity is checked on the output image.
    "HueShift opposite infinities, saturation 0|net.sf.openfx.HueShift|filter|float|max=inf,inf,inf,0.001||-i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=0 --frames 0 --window 0,0,1,1"
    "HueShift opposite infinities, hue rotation 180|net.sf.openfx.HueShift|filter|float|max=inf,inf,inf,0.001||-i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hueRotation=180 --frames 0 --window 0,0,1,1"

    # a connected mask outside the render window: the host has no image for it, and the output is the background
    # (debug builds crashed)
    "HueShift mask without an image|net.sf.openfx.HueShift|filter|*|mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=rod:10000,10000,10010,10010 saturation=0"
)
