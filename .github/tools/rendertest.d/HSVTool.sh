# shellcheck shell=bash
# The renders of HSVTool, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # HSVTool (issue #322): the default Output Alpha (Hue, full range) sets alpha to 1, even with Mix
    # 0; Clamp Black (on by default in HSVTool 1, issue #272) clamps float images; a gain other than 1 adjusts (saturation
    # 2/3 -> 0.5 here); outside the mask, a non-Source Output Alpha is 0. With Output Alpha = Source,
    # the alpha is the source alpha (it was 0), also with Premultiply.
    "HSVTool default alpha|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none"

    # with the full hue range, Hue Range Rolloff 90 fades the hue coefficient from hue 0 to 90: 1 - 30 / 90 at hue 30
    # (HSVTool 2); HSVTool 1 ignores the rolloff there (alpha 1, unchanged)
    "HSVTool full range rolloff|net.sf.openfx.HSVToolPlugin|filter|float|tol=1e-5+mean=0.75,0.5,0.25,0.666667||-i Source=solid:0.75,0.5,0.25,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none hueRangeRolloff=90"
    "HSVTool 1 full range rolloff unused|net.sf.openfx.HSVToolPlugin|filter|float|tol=1e-6+mean=0.75,0.5,0.25,1||-m 1 -i Source=solid:0.75,0.5,0.25,0.5 -i Mask=none hueRangeRolloff=90"
    "HSVTool mix 0 alpha|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none mix=0"
    "HSVTool clamp black|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=1"
    "HSVTool 1 default clamp black|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-m 1 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none outputAlpha=0"
    "HSVTool default negatives|net.sf.openfx.HSVToolPlugin|filter|float|identity+mean=-0.25,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0"
    "HSVTool gain|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.375,0.5625,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 saturationAdjustmentGain=0"
    "HSVTool out of mask|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm -i HMask=none -i SMask=none -i BMask=none hueRotation=120 --frames 0 --window 100,100,200,200"

    # no adjustment, Output Alpha = Source: an identity (Clamp Black does not change byte images)
    "HSVTool no clamp|net.sf.openfx.HSVToolPlugin|filter|*|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0"
    "HSVTool clamp byte|net.sf.openfx.HSVToolPlugin|filter|byte|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0"

    # Output Alpha = Source: an identity with Mix 0 (even with Clamp Black on float), or outside the mask
    "HSVTool source mix 0|net.sf.openfx.HSVToolPlugin|filter|*|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 hueRotation=120 mix=0"
    "HSVTool source out of mask|net.sf.openfx.HSVToolPlugin|filter|*|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 hueRotation=120 --frames 0 --window 100,100,200,200"

    # byte, Premultiply, Clamp White: a colour above its alpha is clamped (R 0.5 / 0.25 = 2 -> 1)
    "HSVTool clamp white premult|net.sf.openfx.HSVToolPlugin|filter|byte|notidentity+mean=0.25,0.25,0.25,0.25||-i Source=solid:0.5,0.25,0.25,0.25 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 clampWhite=1 premult=1"
    "HSVTool source alpha|net.sf.openfx.HSVToolPlugin|filter|*|mean=0.75,0.25,0.5,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 hueRotation=120"
    "HSVTool premult|net.sf.openfx.HSVToolPlugin|filter|*|mean=0.375,0.125,0.25,0.5||-i Source=solid:0.125,0.25,0.375,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 premult=1 hueRotation=120"
    # Premultiply at the alpha edges (version 2, SupportExt #414): at alpha 2 the colour is neither divided nor
    # multiplied, so Clamp White clamps the stored (1, 1.5, 0.5) and the alpha stays 2; version 1 divided by 2,
    # clamped nothing and multiplied by 2 again. At alpha -0.5 the colour is black and the alpha is kept
    "HSVTool premult alpha 2|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=1,1,0.5,2||-i Source=solid:1,1.5,0.5,2 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 clampWhite=1 premult=1"
    "HSVTool 1 premult alpha 2|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=1,1.5,0.5,2||-m 1 -i Source=solid:1,1.5,0.5,2 -i Mask=none outputAlpha=0 clampBlack=0 clampWhite=1 premult=1"
    "HSVTool premult alpha -0.5|net.sf.openfx.HSVToolPlugin|filter|float|mean=0,0,0,-0.5||-i Source=solid:0.25,0.5,0.75,-0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 premult=1 hueRotation=120"

    # Set Saturation and Set Brightness (issue #293, off by default): (0.25, 0.5, 0.75) is HSV (210, 2/3,
    # 0.75); saturation set to 0.2 gives min = 0.75 * (1 - 0.2) = 0.6, and G halfway at hue 210 (an
    # offset of 0.2 would give a saturation of 0.867); brightness set to 0.5 gives max 0.5, min
    # 0.5 / 3 (an offset would give 1.25)
    "HSVTool set saturation|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.6,0.675,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 setSaturation=1 saturationAdjustment=0.2"
    "HSVTool set brightness|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.16667,0.33333,0.5,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 setBrightness=1 brightnessAdjustment=0.5"

    # The adjustments are weighted by the Output Alpha coefficient (issue #293): the saturation range
    # (0, 0.5) with rolloff 0.5 gives (0.25, 0.5, 0.75) a saturation coefficient of 2/3 and a hue
    # coefficient of 1. With Output Alpha = Hue, the saturation is set to 0.2 (alpha 1); version 1
    # weights by min(all), 2/3: saturation 2/3 + 2/3 * (0.2 - 2/3) = 0.35556, min 0.48333, G 0.61667.
    "HSVTool set saturation, rolloff, output hue|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.6,0.675,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=1 clampBlack=0 setSaturation=1 saturationAdjustment=0.2 saturationRange=0,0.5 saturationRangeRolloff=0.5"
    "HSVTool 1 set saturation, rolloff, output hue|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.48333,0.61667,0.75,1||-m 1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=none outputAlpha=1 clampBlack=0 setSaturation=1 saturationAdjustment=0.2 saturationRange=0,0.5 saturationRangeRolloff=0.5"

    # Output Alpha = Source weights by the hue coefficient (1): the saturation is set to 0.2, alpha kept
    "HSVTool set saturation, rolloff, output source|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.6,0.675,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 setSaturation=1 saturationAdjustment=0.2 saturationRange=0,0.5 saturationRangeRolloff=0.5"

    # Set Brightness -0.5 in the brightness rolloff (0.6, 0.9), Output Alpha = Brightness: weight and alpha
    # 0.5, brightness 0.75 + 0.5 * (-0.5 - 0.75) = 0.125 (a target clamped to 0 would give 0.375), colour
    # 1/6 times the source
    "HSVTool set brightness negative, rolloff|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0.041667,0.083333,0.125,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=3 clampBlack=0 setBrightness=1 brightnessAdjustment=-0.5 brightnessRange=0.9,1.1 brightnessRangeRolloff=0.3"

    # The adjusted brightness is clamped to zero (issue #293); version 1 clamps it only with Set Brightness:
    # an offset of -1 gives the brightness -0.25, and the colour -1/3 times the source
    "HSVTool set brightness negative|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0,0,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 setBrightness=1 brightnessAdjustment=-0.5"
    "HSVTool brightness negative|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0,0,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 brightnessAdjustment=-1"
    "HSVTool 1 set brightness negative|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0,0,1||-m 1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=none outputAlpha=0 clampBlack=0 setBrightness=1 brightnessAdjustment=-0.5"
    "HSVTool 1 brightness negative|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=-0.08333,-0.16667,-0.25,1||-m 1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=none outputAlpha=0 clampBlack=0 brightnessAdjustment=-1"

    # Version 1 on the negative colour (-0.1, -0.2, -0.3) (saturation -2, brightness -0.1) within the
    # extended ranges: hue rotation 30 clamps the saturation to 0, and the brightness stays -0.1 (grey)
    "HSVTool 1 negative colour, hue rotation|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=-0.1,-0.1,-0.1,1||-m 1 -i Source=solid:-0.1,-0.2,-0.3,1 -i Mask=none outputAlpha=0 clampBlack=0 saturationRange=-3,1 brightnessRange=-1,1 hueRotation=30"

    # HMask, SMask and BMask inputs (issues #293, #495): the alpha of each one scales the hue, saturation or
    # brightness coefficient (the other two inputs are disconnected). HMask 0.5: the hue rotation 90 becomes
    # 45 (hue 255) and the output alpha (Hue) is 0.5. Inverted, 0.25: 1 - 0.25 = 0.75, rotation 67.5 (hue
    # 277.5), alpha 0.75 (not inverted, 0.25 would give hue 232.5). SMask with Output Alpha = Hue: the
    # saturation coefficient does not weight the adjustments (rotation 90, hue 300), alpha 1. BMask, Output
    # Alpha = Brightness, Set Brightness 0.5: brightness 0.75 + 0.5 * (0.5 - 0.75) = 0.625, alpha 0.5. Version
    # 1 has no such inputs.
    "HSVTool hue mask|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.375,0.25,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=solid:1,1,1,0.5#alpha -i SMask=none -i BMask=none hueRotation=90"
    "HSVTool hue mask inverted|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.5625,0.25,0.75,0.75||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=solid:1,1,1,0.25#alpha -i SMask=none -i BMask=none hueRotation=90 hueMaskInvert=1"

    # Invert of Output Alpha (issue #495): HMask 0.25 gives the hue coefficient 0.25 (rotation 22.5, hue
    # 232.5), and the written alpha is 1 - 0.25
    "HSVTool output alpha inverted|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.3125,0.75,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=solid:1,1,1,0.25#alpha -i SMask=none -i BMask=none hueRotation=90 outputAlphaInvert=1"

    # The output alpha of byte images is rounded: the inverted hue mask 1 - 128/255 = 127/255 is written as
    # 127 (truncated, 255 * a = 126.99998 gave 126); no adjustment, the colours are copied
    "HSVTool output alpha rounding|net.sf.openfx.HSVToolPlugin|filter|byte|mean=0.25098,0.50196,0.74902,0.49804+tol=0.002||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=solid:1,1,1,0.5#alpha -i SMask=none -i BMask=none hueMaskInvert=1"
    "HSVTool saturation mask, output hue|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.75,0.25,0.75,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=solid:1,1,1,0.5#alpha -i BMask=none hueRotation=90"
    "HSVTool brightness mask, output brightness|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.20833,0.41667,0.625,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=solid:1,1,1,0.5#alpha outputAlpha=3 setBrightness=1 brightnessAdjustment=0.5"

    # The Mask still masks the whole effect: HMask 0.5 gives the hue (255) of (0.375, 0.25, 0.75), mixed
    # half with Source by the Mask 0.5
    "HSVTool hue mask and mask|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.3125,0.375,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1,1,1,0.5#alpha -i HMask=solid:1,1,1,0.5#alpha -i SMask=none -i BMask=none outputAlpha=0 hueRotation=90"

    # Outside the HMask image (autocrop.pfm is 64x48), the hue coefficient is 0: no rotation, and the output
    # alpha (Hue) is 0
    "HSVTool hue mask outside|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=file:autocrop.pfm -i SMask=none -i BMask=none hueRotation=120 --frames 0 --window 100,100,200,200"

    # A negative Saturation or Brightness Range Rolloff shrinks the range by its magnitude at both ends, with
    # hard edges: (0.25, 0.5, 0.75) has the saturation 2/3 and the brightness 0.75, so that the saturation
    # range 0.6-0.9 with the rolloff -0.1 (0.7-0.8) and the brightness range 0.7-1 (0.8-0.9) leave it out
    # (alpha 0; a rolloff used as 0 gave 1), and 0.5-0.9 (0.6-0.8) and 0.6-1 (0.7-0.9) keep it
    "HSVTool saturation rolloff -0.1, outside|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=2 clampBlack=0 saturationRange=0.6,0.9 saturationRangeRolloff=-0.1"
    "HSVTool saturation rolloff -0.1, inside|net.sf.openfx.HSVToolPlugin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=2 clampBlack=0 saturationRange=0.5,0.9 saturationRangeRolloff=-0.1"
    "HSVTool brightness rolloff -0.1, outside|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=3 clampBlack=0 brightnessRange=0.7,1 brightnessRangeRolloff=-0.1"
    "HSVTool brightness rolloff -0.1, inside|net.sf.openfx.HSVToolPlugin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=3 clampBlack=0 brightnessRange=0.6,1 brightnessRangeRolloff=-0.1"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 applies the effect
    # fully (saturation -1: grey 0.75), a mask of -0.5 leaves the source, and Output Alpha is limited by the clamped
    # mask; the obsolete version extrapolates (source + 1.5 (effect - source))
    "HSVTool output alpha hue, mask -0.5|net.sf.openfx.HSVToolPlugin|filter|float|tol=1e-6+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i HMask=none -i SMask=none -i BMask=none outputAlpha=Hue"
    "HSVTool saturation -1, output alpha hue, mask 1.5|net.sf.openfx.HSVToolPlugin|filter|float|tol=1e-6+mean=0.75,0.75,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1.5,1.5,1.5,1.5 -i HMask=none -i SMask=none -i BMask=none outputAlpha=Hue saturationAdjustment=-1"
    "HSVTool 1 saturation -1, mask 1.5|net.sf.openfx.HSVToolPlugin|filter|float|tol=1e-6+mean=1,0.875,0.75,1||-m 1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1.5,1.5,1.5,1.5 saturationAdjustment=-1"
    "HSVTool 1 output alpha hue, mask -0.5|net.sf.openfx.HSVToolPlugin|filter|float|tol=1e-6+mean=0.25,0.5,0.75,-0.5||-m 1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 outputAlpha=Hue"
)
