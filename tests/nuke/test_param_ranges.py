"""Parameter ranges: each plug-in against the Nuke node of the same name.

Maintainer rule (2026-12-08): the parity tests also check that the ranges
and the display ranges of the parameters match.

The plug-ins and the param-to-knob names are those of test_param_order.py
(PLUGINS, COMPARED, NAMES, COMMON_NAMES). A Nuke knob has one range
(SetRange: knob.min() and knob.max()) and flags (harness.KNOB_FLAGS):
SLIDER (a slider is shown), LOG_SLIDER, STORE_INTEGER (the value is an
integer) and FORCE_RANGE (the stored value is clamped to the range). An OFX
param has a hard range (kOfxParamPropMin/Max) and a display range
(kOfxParamPropDisplayMin/Max), from hostDemo --describe. For each numeric
param that maps to one numeric knob (a knob that several params map to is
not compared):

- type: an Integer param is a STORE_INTEGER knob, a Double (or colour)
  param is not;
- display range: on a knob with a slider, the display range of every
  dimension is the knob's range, within our hard range (a knob without a
  slider has no visible range: its difference is only reported, see
  findings);
- hard range (the maintainer's rule, 2026-12-14): on a FORCE_RANGE knob,
  the knob's range. Otherwise each side follows what the reference renders
  for a value beyond the slider on that side (REFERENCE_SIDES, measured by
  the render test below):
  - used (a different picture): unbounded (-DBL_MAX or DBL_MAX, INT_MIN or
    INT_MAX), and our render must match the reference's;
  - clamped (the picture at the slider's bound): bounded at the slider's
    bound, so that the host clamps the value, as the reference does;
  - reset (the picture at the default): bounded at the slider's bound, as
    for a clamp, and any pixel difference that is left is a known render
    difference: copying the reset would copy a likely defect;
  - error (no picture): bounded at the slider's bound when it is exact (a
    closed bound, such as a count of at least 1), and our render of the
    clamped value is accepted; for an open bound, such as Scale > 0
    (OPEN_BOUNDS), unbounded, and the plug-in fails to render there too,
    never a tiny epsilon bound.
  A side is clamped or reset only if no setup uses the value: the probe
  case must render differently at the bound and a tenth of the range inside
  it (else the side is "insensitive", counted as used), and the sides that
  a mask, a mode or more inputs use are listed in COMMON_USED_ELSEWHERE and
  USED_ELSEWHERE. Another bounded hard range than the rule's is allowed
  only where the plug-in computes nothing beyond it (time or memory:
  COMMON_HARD_RANGE_EXCEPTIONS and HARD_RANGE_EXCEPTIONS, with the
  reason). The render code keeps its cheap clamps and guards, for the
  hosts that do not enforce hard ranges.

LOG_SLIDER has no OFX equivalent: it is only reported.

A known difference is a strict expected failure (KNOWN): a change that the
maintainer has to decide, a param that openfx-supportext defines (fixed
there first), or a plug-in that an open pull request fixes. It stays an
expected failure only while the failing params are exactly those recorded,
so a new difference fails, and a fixed one passes (a strict XPASS). A
documented difference (DOCUMENTED, #318), intended or decided, is the same
strict expected failure, kept apart from the open ones; the renders have
the same two tables (KNOWN_RENDERS, DOCUMENTED_RENDERS).
"""

import json
import math
import os
import re
import sys

import pytest

import cases
import harness
import test_param_order as order

# The numeric param types of OFX.
INT_TYPES = ("OfxParamTypeInteger", "OfxParamTypeInteger2D",
             "OfxParamTypeInteger3D")
DOUBLE_TYPES = ("OfxParamTypeDouble", "OfxParamTypeDouble2D",
                "OfxParamTypeDouble3D", "OfxParamTypeRGB",
                "OfxParamTypeRGBA")
# The Nuke knob classes that have a range but are not numbers.
NOT_NUMERIC_KNOBS = ("Boolean_Knob", "Enumeration_Knob", "Radio_Knob",
                     "Pulldown_Knob", "Disable_Knob", "ColorChip_Knob")
# The unbounded hard range of a Double and of an Integer param.
DOUBLE_UNBOUNDED = (-sys.float_info.max, sys.float_info.max)
INT_UNBOUNDED = (-2 ** 31, 2 ** 31 - 1)

# The hard-range rule (the maintainer's, 2026-12-14): the reference's class of
# the values outside the slider on each side of each probed param, measured
# by test_renders_outside_slider (reference_sides), which fails if they
# change: plug-in -> {param: (below the slider, above it)}, "clamped",
# "reset", "error" or "insensitive" (a side that the probe case cannot tell,
# see reference_sides: the rule counts it as used, and every insensitive side
# has its reason in COMMON_USED_ELSEWHERE, USED_ELSEWHERE or a hard-range
# exception, see test_tables); a param or a plug-in that is not listed is
# "used" on both sides. Regenerate it from the "sides" of the renders.*.json
# files that the render test writes (pytest --keep).
REFERENCE_SIDES = {
    "eu.cimg.CImgMatrix3x3": {"mix": ("clamped", "clamped")},
    "eu.cimg.EdgeDetect": {"threshold": ("clamped", "used")},
    "eu.cimg.EdgeDetectWrapper": {
        "threshold": ("clamped", "used"),
        "erodeSize": ("insensitive", "insensitive"),
    },
    "eu.cimg.ErodeBlur": {
        "size": ("insensitive", "insensitive"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.cimg.CImgBlur": {"mix": ("clamped", "clamped")},
    "net.sf.cimg.CImgConvolve": {"mix": ("clamped", "clamped")},
    "net.sf.cimg.CImgDefocus": {
        "defocus": ("used", "clamped"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.cimg.CImgDilate": {
        "size": ("insensitive", "insensitive"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.cimg.CImgErode": {
        "size": ("insensitive", "insensitive"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.cimg.CImgExpression": {"mix": ("clamped", "clamped")},
    "net.sf.cimg.CImgFilterErode": {"mix": ("clamped", "clamped")},
    "net.sf.cimg.CImgLaplacian": {"mix": ("clamped", "clamped")},
    "net.sf.cimg.CImgMedian": {"mix": ("clamped", "clamped")},
    "net.sf.cimg.CImgSharpen": {"mix": ("clamped", "clamped")},
    "net.sf.cimg.CImgSoften": {"mix": ("clamped", "clamped")},
    "net.sf.cimg.CImgZDefocus": {
        "bloomGain": ("insensitive", "insensitive"),
        "bloomThreshold": ("insensitive", "insensitive"),
        "depthOfFocus": ("insensitive", "used"),
        "filterShape": ("clamped", "used"),
        "innerFeather": ("insensitive", "used"),
        "layerCurve": ("used", "insensitive"),
        "maxSize": ("clamped", "used"),
        "mix": ("clamped", "clamped"),
        "size": ("used", "insensitive"),
    },
    "net.sf.openfx.AddPlugin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.Card3D": {
        "motionBlur": ("clamped", "insensitive"),
        "shutter": ("insensitive", "insensitive"),
        "shutterCustomOffset": ("insensitive", "insensitive"),
    },
    "net.sf.openfx.CheckerBoardPlugin": {
        "boxSize": ("clamped", "used"),
        "lineWidth": ("clamped", "used"),
        "centerlineWidth": ("clamped", "used"),
    },
    "net.sf.openfx.Clamp": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.ColorCorrectPlugin": {
        "mixLuminance": ("clamped", "used"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.openfx.ColorMatrixPlugin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.ColorWheel": {"gamma": ("clamped", "clamped")},
    "net.sf.openfx.CopyPlugin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.CopyRectanglePlugin": {"softness": ("used", "insensitive")},
    "net.sf.openfx.CornerPinMaskedPlugin": {
        "motionBlur": ("clamped", "insensitive"),
        "shutter": ("insensitive", "insensitive"),
        "shutterCustomOffset": ("insensitive", "insensitive"),
    },
    "net.sf.openfx.CornerPinPlugin": {
        "motionBlur": ("clamped", "insensitive"),
        "shutter": ("clamped", "used"),
        "shutterCustomOffset": ("used", "insensitive"),
    },
    "net.sf.openfx.CropPlugin": {"softness": ("clamped", "used")},
    "net.sf.openfx.Crosstalk": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.DirBlur": {
        "angle": ("insensitive", "insensitive"),
        "samples": ("clamped", "used"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.openfx.DirBlurBare": {
        "angle": ("insensitive", "insensitive"),
        "samples": ("clamped", "used"),
    },
    # measured by the statistics cases of cases/Dither.py ("mono, mix 1.5")
    "net.sf.openfx.Dither": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.DissolvePlugin": {"which": ("clamped", "clamped")},
    "net.sf.openfx.ExposurePlugin": {"mix": ("insensitive", "insensitive")},
    "net.sf.openfx.Fill": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.Flare": {
        "flattening": ("clamped", "used"),
        "sizeMult": ("used", "insensitive"),
        "visIn": ("used", "insensitive"),
        "visOut": ("used", "insensitive"),
        "visMaskSize": ("clamped", "used"),
        **{_p: ("insensitive", "insensitive")
           for _p in ("multOffset", "multSize", "multColor", "multBrightness",
                      "multVisibility", "multFlattening", "multRotate")},
    },
    "net.sf.openfx.FrameBlend": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.GammaPlugin": {
        "value": ("clamped", "used"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.openfx.Glint": {
        "length": ("clamped", "used"),
        "rotation": ("clamped", "clamped"),
        "fromColor": ("clamped", "used"),
        "toColor": ("clamped", "used"),
        "tolerance": ("insensitive", "used"),
        "gamma": ("clamped", "used"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.openfx.GodRays": {
        "fromColor": ("clamped", "used"),
        "toColor": ("clamped", "used"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.openfx.GradePlugin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.GridWarp": {
        "backgroundMix": ("clamped", "clamped"),
        "mix": ("clamped", "clamped"),
        # (Rotate: see USED_ELSEWHERE)
        "sourceRotate": ("clamped", "clamped"),
        **{_p: ("insensitive", "insensitive")
           for _p in ("sourceColor", "destinationColor", "divisions",
                      "destinationRotate", "destinationScale",
                      "destinationSkewX", "destinationSkewY")},
    },
    "net.sf.openfx.HueShift": {
        "inGray": ("insensitive", "insensitive"),
        "outGray": ("insensitive", "insensitive"),
        "color": ("used", "insensitive"),
        "mix": ("insensitive", "insensitive"),
    },
    "net.sf.openfx.Invert": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.KeyMix": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.LensDistortion": {
        "anamorphicSqueeze": ("used", "insensitive"),
        "anamorphicTwist": ("insensitive", "insensitive"),
    },
    "net.sf.openfx.Histogram": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.Log2Lin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.MergePlugin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.MinColor": {"target": ("insensitive", "insensitive")},
    "net.sf.openfx.MultiplyPlugin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.NoisePlugin": {
        "opacity": ("clamped", "clamped"),
        "gamma": ("clamped", "used"),
        "color0": ("insensitive", "insensitive"),
    },
    "net.sf.openfx.PIK": {"color": ("insensitive", "insensitive")},
    "net.sf.openfx.Sparkles": {
        "brokenStart": ("used", "clamped"),
        "vismaskSize": ("insensitive", "used"),
        # (Direction: see USED_ELSEWHERE)
        "direction": ("used", "insensitive"),
        "fadeTolerance": ("clamped", "used"),
        **{_p: ("insensitive", "insensitive")
           for _p in ("brokenAffected", "sparksDirection")}},
    "net.sf.openfx.ScreenKeyer": {
        "alphaBias": ("used", "insensitive"),
        "despillBias": ("used", "insensitive"),
        "cropBottom": ("clamped", "clamped"),
        "cropEdgeColor": ("clamped", "clamped"),
        "cropLeft": ("clamped", "clamped"),
        "cropRight": ("clamped", "clamped"),
        "cropTop": ("clamped", "clamped"),
        "highlightsGain": ("clamped", "used"),
        "midPoint": ("clamped", "clamped"),
        "midtonesGain": ("clamped", "used"),
        "screenBalance": ("clamped", "clamped"),
        "screenClipMax": ("clamped", "clamped"),
        "screenClipMin": ("clamped", "clamped"),
        "screenClipRollback": ("clamped", "insensitive"),
        "screenColor": ("insensitive", "insensitive"),
        "screenDespotBlack": ("clamped", "insensitive"),
        "screenDespotWhite": ("clamped", "insensitive"),
        "screenDilate": ("insensitive", "insensitive"),
        "screenGain": ("clamped", "used"),
        "screenPreBlur": ("clamped", "used"),
        "screenSoftness": ("clamped", "used"),
        "shadowGain": ("clamped", "used"),
    },
    "net.sf.openfx.PLogLin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.Quantize": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.Radial": {"softness": ("clamped", "used")},
    "net.sf.openfx.Rectangle": {"softness": ("clamped", "used")},
    "net.sf.openfx.Reformat": {"reformatScale": ("error", "used")},
    "net.sf.openfx.Retime": {"shutter": ("insensitive", "insensitive")},
    "net.sf.openfx.RolloffContrast": {
        "range": ("insensitive", "used"),
        "mix": ("clamped", "clamped"),
    },
    "net.sf.openfx.STMap": {"blurScale": ("used", "insensitive")},
    "net.sf.openfx.SaturationPlugin": {"mix": ("clamped", "clamped")},
    "net.sf.openfx.TimeBlur": {
        "division": ("clamped", "used"),
        "shutter": ("clamped", "used"),
        "shutterCustomOffset": ("insensitive", "insensitive"),
    },
    "net.sf.openfx.Toe": {"lift": ("clamped", "used"), "mix": ("clamped", "clamped")},
    "net.sf.openfx.TransformMaskedPlugin": {
        "motionBlur": ("clamped", "insensitive"),
        "shutter": ("insensitive", "insensitive"),
        "shutterCustomOffset": ("insensitive", "insensitive"),
        "mix": ("clamped", "used"),
    },
    "net.sf.openfx.TransformPlugin": {
        "motionBlur": ("clamped", "insensitive"),
        "shutter": ("clamped", "used"),
        "shutterCustomOffset": ("used", "insensitive"),
    },
    "net.sf.openfx.VectorBlur": {
        "motionFalloff": ("clamped", "used"),
        "growBbox": ("used", "insensitive"),
        "mix": ("insensitive", "insensitive"),
    },
    "net.sf.openfx.anaglyphPlugin": {"amtcolor": ("used", "clamped")},
}

# The sides that the probe case renders as clamped or reset, but that another
# setup uses (a mask, a mode, more inputs, another colour), and the reasons
# of the insensitive sides (where no probe case can tell): they are "used",
# so the hard range is unbounded there. param -> (side, the reason), side
# "low", "high" or "both"; in every plug-in that has the param, and by
# plug-in.
COMMON_USED_ELSEWHERE = {}
# Why a colour param's probes cannot tell its use.
_FIXED_PROBES = "the probes set every channel to the same value, a grey"
# The issue that lists the sides that a probe case could not tell, and the
# render differences found while probing them (G37).
_PROBES = "https://github.com/NatronGitHub/openfx-misc/issues/707"
USED_ELSEWHERE = {
    "eu.cimg.EdgeDetectWrapper": {
        "erodeSize": ("both", "a size in pixels: at -9 or 9, the erosion "
                              "or the dilation of the probe case's edges "
                              "has removed or filled all of the 32-pixel "
                              "image (on the checker, 210 renders "
                              "differently from 10, measured)")},
    "eu.cimg.ErodeBlur": {
        "size": ("both", "a size in pixels: at -90 or 90, the erosion or the "
                         "dilation has removed or filled all of the "
                         "32-pixel image")},
    "net.sf.cimg.CImgDefocus": {
        "defocus": ("high", "with a Scaling of 0.5, the reference renders a "
                            "Defocus of 150 differently from 100 (and 150 as "
                            "200): its limit is not on Defocus, and the "
                            "probe case's Scaling is 1")},
    "net.sf.cimg.CImgZDefocus": {
        **{_p: ("both", "Bloom is off in the probe case, and every Bloom "
                        "case is a known difference at the defaults "
                        "(cases/ZDefocusCImg.py), so that no probe case "
                        "tells the reference's sides")
           for _p in ("bloomGain", "bloomThreshold")},
        "depthOfFocus": ("low", "the probe case's pixels are blurred at "
                                "Maximum Size, which a Depth of Field near "
                                "0 does not change, and the Depth of Field "
                                "case is a known difference"),
        "innerFeather": ("low", "the knob's range is forced to 0..1 "
                                "(FORCE_RANGE), which the rule follows: "
                                "the probe case renders -1 as 0"),
        "layerCurve": ("high", "above 1, the spacing is that of 1 in both "
                               "(the Layer Curve hint), so that the probe "
                               "case renders 5 and 6 alike, while every "
                               "value up to 1 changes the spacing"),
        "size": ("high", "the blur radius is Size*|1 - C/Z|, at most Maximum "
                         "Size: above the slider, the probe case's pixels "
                         "are at Maximum Size, while a pixel near enough "
                         "to the focus plane takes any Size")},
    "net.sf.openfx.ScreenKeyer": {
        **{_p: ("high", "the probe case renders the same at 0.9 and 1: "
                        "the bias weights the two channels other than the "
                        "screen's primary, and the case's colours do not "
                        "tell the top of the slider; below 0, the "
                        "reference uses the value")
           for _p in ("alphaBias", "despillBias")},
        "screenColor": ("both", _FIXED_PROBES + ", which has no "
                                "saturation: nothing is keyed"),
        "screenDilate": ("both", "a size in pixels: at -58 or 58, the "
                                 "erosion or the dilation of the probe "
                                 "case's step has removed or filled all of "
                                 "the 32-pixel image"),
        **{_p: ("high", "a size in pixels: at 58, the probe case's "
                        "operation already covers all of the 32-pixel "
                        "image") for _p in ("screenClipRollback",
                                            "screenDespotBlack",
                                            "screenDespotWhite")}},
    "net.sf.openfx.CopyRectanglePlugin": {
        "softness": ("high", "a fade wider than the 32-pixel image: from 90 "
                             "on, the factor changes by less than the "
                             "tolerance (measured on the area 2,2-30,30: "
                             "1.1e-5 from 90 to 100, 9.3e-6 from 100 to "
                             "200, 0.0014 from 50 to 90)")},
    "net.sf.openfx.DirBlur": {
        "angle": ("both", "an angle: the default Zoom blur does not use it, "
                          "and with a Linear blur the probes outside the "
                          "slider are whole turns (-3600, 3960) or within "
                          "the tolerance of the bound (-1, 361); a quarter "
                          "turn past the slider is another direction (-90 "
                          "renders as 270 and 450 as 90, and differently "
                          "from 0 and 360, up to 0.68, measured)")},
    "net.sf.openfx.DirBlurBare": {"angle": ("both", "as DirBlur's")},
    "net.sf.openfx.Glint": {
        "rotation": ("both", "an angle: the probes outside the slider are "
                             "whole turns (-3600, 3960) or within the "
                             "tolerance of the bound (-1, 361); a quarter "
                             "turn past it is another direction"),
        "tolerance": ("low", "the probe case renders the same at 0 and at "
                             "0.1, within its tolerance (the rays that the "
                             "ramp's darkest rows add are that faint); a "
                             "Tolerance below 0 makes the negative pixels of "
                             "an image sources too"),
        "length": ("low", "a negative length points the rays the other way, "
                          "and the probe case's rays are symmetric through "
                          "their source (No. of Rays 4)")},
    "net.sf.openfx.Flare": dict(
        sizeMult=("high", "the probe case's flare covers the whole project "
                          "from a Size Multiplier of 90 (its Inner Color "
                          "everywhere): a smaller flare grows past 100"),
        visIn=("high", "the visibility fades the flare only when the light "
                       "leaves the project (a distance from the center "
                       "above 1); the probe case's light is inside it"),
        visOut=("high", "as Vis In"),
        **{_p: ("both", "a random variation of several flares: used only "
                        "with Repeat above 1, whose random flares are a "
                        "documented difference (\"Flare repeat 3, size "
                        "0.5\", cases/Flare.py)")
           for _p in ("multOffset", "multSize", "multColor", "multBrightness",
                      "multVisibility", "multFlattening", "multRotate")}),
    "net.sf.openfx.Sparkles": dict(
        direction=("high", "an angle, periodic: the probe ray's end moves "
                           "by 7.8 pixels at the bound 0 and 5.3 at 36, and "
                           "by 7.8 at 360 and 7.35 at 324, the same whole "
                           "pixel in the reference's renders; a quarter "
                           "turn past the slider is another direction"),
        brokenAffected=("both", "the probe case's one ray is broken at any "
                                "percentage above its random draw, so the "
                                "same at a bound and a tenth inside it; "
                                "with more rays, whose draws are a "
                                "documented difference, the percentage "
                                "selects more or fewer"),
        sparksDirection=("both", "the probe case's one ray is kept near "
                                 "both bounds (0 and 360 degrees are the "
                                 "same direction, as any multiple of 360 "
                                 "in both)"),
        vismaskSize=("low", "the mask's mean around the light is 1 at a "
                            "Mask Blur of 1 and of 3.9 (both within the "
                            "alpha step's opaque side); a step nearer the "
                            "light uses the small values")),
    "net.sf.openfx.DissolvePlugin": {
        "which": ("high", "with more inputs, Which selects them up to the "
                          "number of inputs minus 1; the probe case has "
                          "two: a static hard range cannot follow the "
                          "inputs, and the render clamps Which to the last "
                          "connected input")},
    "net.sf.openfx.GridWarp": {
        "sourceRotate": ("both", "an angle: the probes outside the slider "
                                 "are a degree past a half turn (181, -181) "
                                 "or whole half turns (3780, -3780), which "
                                 "move the probe case's covered area by "
                                 "less than half a pixel, so that they "
                                 "render as the bound; any angle turns the "
                                 "grids"),
        **{_p: ("both", "the destination transform applies only with Use "
                        "Source Transform off, which the reference's node "
                        "ignores unless it is set from its panel "
                        "(cases/GridWarp.py)")
           for _p in ("destinationRotate", "destinationScale",
                      "destinationSkewX", "destinationSkewY")},
        **{_p: ("both", "a colour of the grids' overlay: no render reads it")
           for _p in ("sourceColor", "destinationColor")},
        "divisions": ("both", "the reference rebuilds its grids for a change "
                              "from its panel only: no render reads it")},
    "net.sf.openfx.HueShift": {
        **{_p: ("both", "a grey's chromaticity does not depend on its "
                        "value, so every grey renders as the default (" +
                        _FIXED_PROBES + "); a colour outside [0, 1] that is "
                        "not a grey is used: (-0.1, 0.2, 0.3) renders "
                        "differently from (0, 0.2, 0.3) and (0.1, 0.2, "
                        "0.3), up to 1.4 (measured)")
           for _p in ("inGray", "outGray")},
        "color": ("high", "only the colour's chromaticity is used: every grey "
                          "renders the same (" + _FIXED_PROBES + "), and a "
                          "colour above 1 that is not a grey has the "
                          "chromaticity of no colour in [0, 1]")},
    "net.sf.openfx.LensDistortion": {
        "anamorphicTwist": ("both", "an angle, of period 90 in the probe "
                                    "case's model: -180, -90, 0, 90 and 180 "
                                    "render the same, and 45 differently "
                                    "(up to 0.0016, measured); the probes "
                                    "outside the slider are whole half "
                                    "turns or within the tolerance of the "
                                    "bound"),
        "anamorphicSqueeze": ("high", "the reference's knob forces "
                                      "0.1..10 (FORCE_RANGE): on the probe "
                                      "case, 11 and 109 render as 10 "
                                      "within 0.016")},
    "net.sf.openfx.MinColor": {
        "target": ("both", "only Find Pixel Delta reads it, and sets Delta "
                           "to Target minus the image's minimum: the render "
                           "never reads it")},
    "net.sf.openfx.NoisePlugin": {
        "color0": ("both", "drawn only with a Ramp, which the probe case "
                           "has not; with a linear ramp, the reference "
                           "draws Color 0 (-0.5, 1.5, 2, -1) as it is, below "
                           "and above the slider (cases/Noise.py, \"ramp "
                           "linear, color 0 outside [0, 1]\", measured)")},
    "net.sf.openfx.PIK": {
        "color": ("both", "the probe case's screen type (C-Blue) does not "
                          "use the colour; with Pick, every grey renders "
                          "the same (" + _FIXED_PROBES + "), and a colour "
                          "outside [0, 1] that is not a grey is used: (-0.5, "
                          "0, 1) and (0, 0, 2) render differently from (0, "
                          "0, 1), by 0.33 (measured)")},
    "net.sf.openfx.RolloffContrast": {
        "range": ("low", "the extent of the reference's lookup table, "
                         "where values below 1 change nothing (the probe "
                         "case renders them as 1, cases/RolloffContrast.py, "
                         "measured); RolloffContrast ignores Range, so that "
                         "no bound would change its renders")},
    "net.sf.openfx.STMap": {
        "blurScale": ("high", "above the slider, the probe case's blur is "
                              "wider than its image in both: 90, 100 and "
                              "200 render the same in the reference (and "
                              "in ours); ours differs from it there by the "
                              "documented \"Filter precision\" difference "
                              "of the blurred kernel (DOCUMENTED_RENDERS)")},
    "net.sf.openfx.VectorBlur": {
        "growBbox": ("high", "it grows the region of definition only, "
                             "which the probes do not compare (0 to 200 "
                             "render the same pixels, measured)")},
}

# The "error" sides whose bound is open (the value at the bound is valid,
# beyond it is not, e.g. Scale > 0): unbounded, and the plug-in fails to
# render there, as the reference does (a tiny epsilon bound shows badly in
# the user interface). plug-in -> {param: (side, the reason)}.
OPEN_BOUNDS = {
    "net.sf.openfx.Reformat": {
        "reformatScale": ("low", "a Scale of 0 or below is an error (Scale "
                                 "> 0)")},
}

# The params whose hard range stays bounded where the rule wants it
# unbounded (or bounded elsewhere), in every plug-in that has them: param ->
# the reason (the maintainer's decision of #700: they stay bounded).
COMMON_HARD_RANGE_EXCEPTIONS = {
    "shutter": "the region of definition samples the transform every "
               "quarter frame of the shutter interval (openfx-supportext's "
               "transforms), an action that cannot be cancelled, so its "
               "cost grows with the shutter; a negative one has no meaning",
    "motionBlur": "each pixel takes up to 40 times Motion Blur samples, "
                  "and abort is checked once per row only, so the cost of "
                  "a row that cannot be cancelled grows with it; a "
                  "negative one has no meaning",
    "shutterCustomOffset": "as the shutter: the region of definition "
                           "samples the transform every quarter frame "
                           "from the offset (openfx-supportext's "
                           "ofxsShutter, -1000..1000 frames), an action "
                           "that cannot be cancelled",
}

# The same, by plug-in: plug-in -> {param: the reason}. Only for values
# where the plug-in computes nothing.
_PIXELS = ("a size in pixels: the render pads the input region by it on "
           "each side, so its memory grows with the size (and a pass of "
           "Erode or Dilate checks abort only at its end): it stays bounded "
           "(the maintainer's rule: a reasonable hard range where a huge "
           "value cannot be cancelled)")
_CONTACT_SHEET = {
    "resolution": "an output of less than one pixel has no meaning",
    "gap": "a negative gap would overlap the cells, which the layout does "
           "not draw",
}
# A Mix that the render clamps to [0, 1] (openfx-supportext's eMixClamp, which
# gives it that hard range), where no probe case tells the reference's
# sides: nothing is computed beyond the bounds
_MIX_CLAMPED = ("the render clamps Mix to [0, 1] (openfx-supportext's "
                "ofxsMaskMix.h eMixClamp, whose hard range is 0..1): a Mix "
                "outside it computes nothing more, and no probe case tells "
                "the reference's sides")
# A count of rays, drawn one by one: the reference has no bound, and a huge
# count only fails to allocate, so ours stops at 10000, far beyond any
# reasonable count (the maintainer's decision on #779)
_RAY_COUNT = ("a count of rays, each drawn in full: time and memory grow "
              "with it, and a huge count fails to allocate; the hard "
              "maximum, 10000, is far beyond any reasonable count (#779)")
HARD_RANGE_EXCEPTIONS = {
    "net.sf.openfx.Glint": {"repeat": _RAY_COUNT},
    "net.sf.openfx.Sparkles": {"rayNb": _RAY_COUNT},
    "net.sf.openfx.ExposurePlugin": {"mix": _MIX_CLAMPED},
    "net.sf.openfx.HueShift": {"mix": _MIX_CLAMPED},
    "net.sf.openfx.VectorBlur": {"mix": _MIX_CLAMPED},
    "net.sf.openfx.Reformat": {
        "boxPar": "a pixel aspect ratio <= 0 has no meaning"},
    "net.sf.cimg.CImgDilate": {"size": _PIXELS},
    "net.sf.cimg.CImgErode": {"size": _PIXELS},
    "net.sf.cimg.CImgFilterErode": {"size": _PIXELS},
    "net.sf.cimg.CImgMedian": {"size": _PIXELS},
    "net.sf.cimg.CImgZDefocus": {"maxSize": _PIXELS},
    # -1000..1000: a negative size is its magnitude, as in the reference
    "net.sf.cimg.CImgBlur": {"size": _PIXELS},
    "net.sf.cimg.CImgLaplacian": {"size": _PIXELS},
    "net.sf.cimg.CImgSharpen": {"size": _PIXELS},
    "net.sf.cimg.CImgSoften": {"size": _PIXELS},
    "eu.cimg.EdgeDetectWrapper": {"blurSize": _PIXELS},
    "net.sf.openfx.AppendClip": {
        _p: "a negative number of frames has no meaning (and -1 divides "
            "by 0)" for _p in ("fadeIn", "fadeOut", "crossDissolve")},
    "net.sf.openfx.ContactSheetOFX": _CONTACT_SHEET,
    # Nuke's LayerContactSheet doesn't clamp its rows and columns (its
    # ContactSheet does, to 1..4096)
    "net.sf.openfx.LayerContactSheetOFX": dict(
        _CONTACT_SHEET,
        rowsColumns="fewer than one row or column has no meaning"),
    "net.sf.openfx.anaglyphPlugin": {
        "offset": "a shift in pixels: the region of interest of the source "
                  "grows by half of it on each side, so the memory of the "
                  "fetched source grows with it"},
}

# The reasons of the known differences. The maintainer's decisions are in
# _DECISION.
_DECISION = "https://github.com/NatronGitHub/openfx-misc/issues/700"

# The known differences: plug-in -> (the reason, the params whose checks
# fail, space-separated). See the module docstring.
KNOWN = {
}

# The documented differences (#318): intended or decided, with the same
# (reason, params) entries and the same strict expected failure as KNOWN.
DOCUMENTED = {
    "net.sf.openfx.MatchGrade": (
        "#318: LUT Resolution's hard limits are 2 to 128 and Iterations' 0 to 100, where the "
        "reference's knobs declare 8 to 64 and 0 to 20 as forced ranges; the reference stores "
        "and analyses a scripted value beyond them (LUT Resolution 2 to 128, Iterations up to "
        "100), and the plug-in's limits bound that: 128 keeps the stored block at 33.6 MB and "
        "100 bounds the analysis time; the sliders are the reference's (MatchGrade.md, the "
        "appendix)",
        "lutres iterations"),
    "net.sf.openfx.ScreenKeyer": (
        "#318: the reference's sliders of the sizes in pixels span 0.028 of "
        "the width of the project's format (57.344 for 2048 pixels, -57.344 "
        "to 57.344 for Screen Dilate), a range per format that no OFX "
        "descriptor can express: the descriptor keeps 0 to 50 (-50 to 50 "
        "for Screen Dilate), and the instance sets 0.028 of the source "
        "format's width (in the compatibility build, the project's) on the "
        "hosts that allow it (the maintainer's decision, 2026-12-15)",
        "screenPreBlur screenClipRollback screenDilate screenSoftness "
        "screenDespotBlack screenDespotWhite"),
    "net.sf.openfx.TimeBlur": (
        "#318: Divisions is an Integer, a Double in Nuke, which renders a "
        "fractional Divisions as its floor (2.5 and 2.9 render as 2, with "
        "no blend): an Integer gives every render that Nuke gives, so it "
        "stays one (the maintainer's decision: " + _DECISION + ")",
        "division"),
}
EXPECTED = dict(KNOWN, **DOCUMENTED)


def _dims(value, dimension):
    """A --describe range value as a list of one value per dimension."""
    if isinstance(value, list):
        return value
    return [value] * dimension


def _same(a, b):
    """Two range bounds are equal (Nuke stores some as floats)."""
    return math.isclose(a, b, rel_tol=1e-6, abs_tol=1e-9)


def _same_range(lows, highs, low, high):
    """Every (lows[i], highs[i]) is (low, high)."""
    return all(_same(lo, low) and _same(hi, high)
               for lo, hi in zip(lows, highs))


def _fmt(lows, highs):
    """A per-dimension range, written once if all dimensions agree."""
    pairs = sorted(set(zip(lows, highs)))
    text = ["%s..%s" % (_bound(lo), _bound(hi)) for lo, hi in pairs]
    return " ".join(text)


def _bound(value):
    """A range bound, with the unbounded values written by name."""
    names = {DOUBLE_UNBOUNDED[0]: "-DBL_MAX", DOUBLE_UNBOUNDED[1]: "DBL_MAX",
             INT_UNBOUNDED[0]: "INT_MIN", INT_UNBOUNDED[1]: "INT_MAX"}
    return names.get(value, "%.6g" % value)


def compared(plugin, params, knobs):
    """The numeric params compared with a knob.

    Args:
        plugin: the OFX plug-in identifier.
        params: the plug-in's param dicts (harness.describe_params).
        knobs: the Nuke node's knob dicts (harness.KNOB_SCRIPT).

    Returns:
        (pairs, shared): pairs is a list of (param dict, knob dict); shared
        lists the numeric params left out because another param maps to
        the same knob.
    """
    by_key = {order._key(k["name"]): k for k in knobs}
    mapped = {}
    for param in params:
        if param["type"] not in INT_TYPES + DOUBLE_TYPES:
            continue
        name = order._mapped(plugin, param["name"])
        knob = by_key.get(order._key(name)) if name else None
        if (knob and "min" in knob
                and knob["class"] not in NOT_NUMERIC_KNOBS):
            mapped.setdefault(knob["name"], []).append(param)
    pairs, shared = [], []
    for knob_name, ps in mapped.items():
        if len(ps) == 1:
            pairs.append((ps[0], next(k for k in knobs
                                      if k["name"] == knob_name)))
        else:
            shared += [p["name"] for p in ps]
    return pairs, shared


def rule_sides(plugin, param):
    """The reference's (low, high) classes of a param for the hard-range
    rule: REFERENCE_SIDES, with the insensitive sides and those of
    USED_ELSEWHERE as "used"."""
    sides = ["used" if c == "insensitive" else c for c in
             REFERENCE_SIDES.get(plugin, {}).get(param, ("used", "used"))]
    elsewhere = dict(COMMON_USED_ELSEWHERE,
                     **USED_ELSEWHERE.get(plugin, {})).get(param)
    if elsewhere:
        for i, side in enumerate(("low", "high")):
            if elsewhere[0] in (side, "both"):
                sides[i] = "used"
    return tuple(sides)


def expected_hard_range(plugin, param, knob, integer):
    """The hard range that the rule expects (see the module docstring), and
    its description.

    Returns:
        ((low, high), text).
    """
    unbounded = INT_UNBOUNDED if integer else DOUBLE_UNBOUNDED
    if knob["force_range"]:
        return ((knob["min"], knob["max"]),
                "%s..%s (FORCE_RANGE)" % (_bound(knob["min"]),
                                          _bound(knob["max"])))
    open_sides = OPEN_BOUNDS.get(plugin, {}).get(param, ("", ""))[0]
    bounds, text = [], []
    for i, (side, cls) in enumerate(zip(("low", "high"),
                                        rule_sides(plugin, param))):
        bounded = (cls in ("clamped", "reset")
                   or (cls == "error" and open_sides not in (side, "both")))
        bounds.append((knob["min"], knob["max"])[i] if bounded
                      else unbounded[i])
        text.append("%s %s" % (side, cls))
    return tuple(bounds), "%s..%s (%s)" % (
        _bound(bounds[0]), _bound(bounds[1]), ", ".join(text))


def findings(plugin, params, knobs):
    """The range differences of a plug-in with its Nuke node.

    Args:
        plugin: the OFX plug-in identifier.
        params: the plug-in's param dicts (harness.describe_params).
        knobs: the Nuke node's knob dicts (harness.KNOB_SCRIPT).

    Returns:
        A list of (kind, param, knob, ours, Nuke's) tuples. The kinds
        "type", "display" and "hard" fail the test; "display (no slider)"
        and "log slider" are only reported; "hard (exception)" is a
        difference listed in HARD_RANGE_EXCEPTIONS.
    """
    exceptions = dict(COMMON_HARD_RANGE_EXCEPTIONS,
                      **HARD_RANGE_EXCEPTIONS.get(plugin, {}))
    result = []
    pairs, _ = compared(plugin, params, knobs)
    for param, knob in pairs:
        name = param["name"]
        dimension = max(1, param["dimension"])
        integer = param["type"] in INT_TYPES
        ours_type = "Integer" if integer else "Double"
        if integer != knob["integer"]:
            result.append(("type", name, knob["name"], ours_type,
                           "Integer" if knob["integer"] else "Double"))
        nuke_range = "%s..%s" % (_bound(knob["min"]), _bound(knob["max"]))
        # the display range is the knob's, within our hard range (which
        # may be bounded: HARD_RANGE_EXCEPTIONS)
        hard_lows = _dims(param["min"], dimension)
        hard_highs = _dims(param["max"], dimension)
        lows = _dims(param["displayMin"], dimension)
        highs = _dims(param["displayMax"], dimension)
        if not all(_same(lo, max(knob["min"], hard_lo))
                   and _same(hi, min(knob["max"], hard_hi))
                   for lo, hi, hard_lo, hard_hi
                   in zip(lows, highs, hard_lows, hard_highs)):
            kind = "display" if knob["slider"] else "display (no slider)"
            result.append((kind, name, knob["name"], _fmt(lows, highs),
                           nuke_range))
        expected, wanted = expected_hard_range(plugin, name, knob, integer)
        if not _same_range(hard_lows, hard_highs, *expected):
            kind = "hard (exception)" if name in exceptions else "hard"
            result.append((kind, name, knob["name"],
                           _fmt(hard_lows, hard_highs), wanted))
        if knob["log_slider"]:
            result.append(("log slider", name, knob["name"], "linear",
                           "log"))
    return result


FAILING_KINDS = ("type", "display", "hard")


def test_tables():
    """KNOWN, DOCUMENTED, KNOWN_RENDERS, DOCUMENTED_RENDERS,
    HARD_RANGE_EXCEPTIONS and the rule's tables name compared plug-ins
    (KNOWN_RENDERS and DOCUMENTED_RENDERS: with a probe case, and bounds
    whose keys name its probes, or "*", with a bound for every probe), no
    plug-in is both KNOWN and DOCUMENTED, and the rule's tables hold valid
    classes and sides; every compared plug-in has either a probe case or a
    NO_PROBE_CASE reason, except those in PROBE_CASE_SKIPPED, whose reason
    cites their issue."""
    assert not set(KNOWN) & set(DOCUMENTED), "both KNOWN and DOCUMENTED"
    assert not set(KNOWN_RENDERS) & set(DOCUMENTED_RENDERS), (
        "both KNOWN_RENDERS and DOCUMENTED_RENDERS")
    missing = sorted(set(EXPECTED_RENDERS) - set(PROBE_CASES))
    assert not missing, "no probe case: %s" % missing
    # neither: the plug-in would drop out of test_renders_outside_slider
    # with no reason; both: its probe case would never run (NO_PROBE_CASE
    # skips first)
    neither = sorted(set(order.COMPARED) - set(PROBE_CASES)
                     - set(NO_PROBE_CASE))
    assert not neither, ("no probe case and no NO_PROBE_CASE reason: %s"
                         % neither)
    both = sorted((set(PROBE_CASES) & set(NO_PROBE_CASE))
                  - set(PROBE_CASE_SKIPPED))
    assert not both, "a probe case and a NO_PROBE_CASE reason: %s" % both
    stale = sorted(set(PROBE_CASE_SKIPPED)
                   - (set(PROBE_CASES) & set(NO_PROBE_CASE)))
    assert not stale, "stale PROBE_CASE_SKIPPED entries: %s" % stale
    for plugin, issue in PROBE_CASE_SKIPPED.items():
        assert re.search(re.escape(issue) + r"\b", NO_PROBE_CASE[plugin]), (
            "%s: the NO_PROBE_CASE reason does not cite %s" % (plugin, issue))
    for plugin, entry in EXPECTED_RENDERS.items():
        assert len(entry) == 3, "%s: not (reason, probes, bounds)" % plugin
        stray = sorted(set(entry[2]) - set(entry[1].split()) - {"*"})
        assert not stray, "%s: bounds of no probe: %s" % (plugin, stray)
        unbound = sorted(set(entry[1].split()) - set(entry[2])
                         if "*" not in entry[2] else ())
        assert not unbound, "%s: probes without a bound: %s" % (plugin,
                                                               unbound)
    missing = sorted(set(BOUND_NAN_OURS_INF) - set(EXPECTED_RENDERS))
    assert not missing, "BOUND_NAN_OURS_INF without bounds: %s" % missing
    for table in (KNOWN, DOCUMENTED, HARD_RANGE_EXCEPTIONS, REFERENCE_SIDES,
                  USED_ELSEWHERE, OPEN_BOUNDS, PROBE_VARIANTS,
                  NO_PROBE_CASE, PROBE_CASE_SKIPPED):
        missing = sorted(set(table) - set(order.COMPARED))
        assert not missing, "not a compared plug-in: %s" % missing
    for plugin, params in REFERENCE_SIDES.items():
        for name, classes in params.items():
            assert (len(classes) == 2 and classes != ("used", "used")
                    and set(classes) <= {"used", "clamped", "reset",
                                         "error", "insensitive"}), (
                plugin, name, classes)
            # an insensitive side has its reason: a hard-range exception,
            # or COMMON_USED_ELSEWHERE or USED_ELSEWHERE
            elsewhere = dict(COMMON_USED_ELSEWHERE,
                             **USED_ELSEWHERE.get(plugin, {})).get(name)
            excepted = name in dict(COMMON_HARD_RANGE_EXCEPTIONS,
                                    **HARD_RANGE_EXCEPTIONS.get(plugin, {}))
            for side, cls in zip(("low", "high"), classes):
                assert cls != "insensitive" or excepted or (
                    elsewhere and elsewhere[0] in (side, "both")), (
                    "an insensitive side without a reason: %s %s %s"
                    % (plugin, name, side))
    for table in [COMMON_USED_ELSEWHERE] + list(USED_ELSEWHERE.values()) + [
            *OPEN_BOUNDS.values()]:
        for name, (side, _) in table.items():
            assert side in ("low", "high", "both"), (name, side)
    for plugin, params in OPEN_BOUNDS.items():
        for name, (side, _) in params.items():
            classes = REFERENCE_SIDES.get(plugin, {}).get(name, ())
            assert all(classes[i] == "error" for i, s in
                       enumerate(("low", "high")) if side in (s, "both")), (
                "OPEN_BOUNDS of a side that is not an error: %s %s"
                % (plugin, name))


def _record(renderer, kind, plugin, data):
    """Writes a test's findings to the work directory (kept with --keep),
    for a report of all the plug-ins."""
    path = os.path.join(renderer.work, "ranges", "%s.%s.json"
                        % (kind, harness.plugin_name(plugin)))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        json.dump({"plugin": plugin, "data": data}, f)


def _param(plugin):
    """The pytest parameter of a plug-in, with its marks."""
    marks = [pytest.mark.nuke]
    if plugin in EXPECTED:
        marks.append(pytest.mark.xfail(strict=True, raises=AssertionError,
                                       reason=EXPECTED[plugin][0]))
    return pytest.param(plugin, id=harness.plugin_name(plugin),
                        marks=marks)


def ranges(renderer, plugin):
    """The plug-in's param dicts and its Nuke node's knob dicts."""
    node_class, context = order.PLUGINS[plugin]
    batch = next(b for b in order.NUKE_BATCHES if node_class in b)
    return (renderer.params(plugin, context),
            renderer.knobs(node_class, batch))


@pytest.mark.parametrize("plugin", [_param(p) for p in order.COMPARED])
def test_param_ranges(plugin, renderer):
    """The numeric params have the type and ranges of their Nuke knobs.

    Only the range checks raise AssertionError (the xfail of a KNOWN or
    DOCUMENTED difference); the other checks fail with pytest.fail.
    """
    params, knobs = ranges(renderer, plugin)
    node_class = order.PLUGINS[plugin][0]
    found = findings(plugin, params, knobs)
    _record(renderer, "ranges", plugin,
            {"findings": found,
             "shared": compared(plugin, params, knobs)[1]})
    used = set(f[1] for f in found if f[0] == "hard (exception)")
    stale = sorted(set(HARD_RANGE_EXCEPTIONS.get(plugin, {})) - used)
    if stale:
        pytest.fail("HARD_RANGE_EXCEPTIONS entries of %s whose hard range "
                    "is not bounded (or that is not compared): %s"
                    % (plugin, " ".join(stale)))
    failed = [f for f in found if f[0] in FAILING_KINDS]
    names = sorted(set(f[1] for f in failed))
    known = EXPECTED.get(plugin, (None, None))[1]
    if failed and known and names != sorted(known.split()):
        pytest.fail("the params with range differences are not the known "
                    "ones (KNOWN or DOCUMENTED)\n  known: %s\n  now:   %s"
                    % (known, " ".join(names)))
    assert not failed, "range differences with %s:\n%s" % (
        node_class, "\n".join(
            "  %s %s (knob %s): ours %s, Nuke %s" % f for f in failed))


@pytest.mark.nuke
def test_common_exceptions_used(renderer):
    """Every COMMON_HARD_RANGE_EXCEPTIONS entry excuses a bounded range."""
    unused = set(COMMON_HARD_RANGE_EXCEPTIONS)
    missing = []
    for plugin in order.COMPARED:
        try:
            params, knobs = ranges(renderer, plugin)
        except pytest.skip.Exception:  # the plug-in is not installed
            missing.append(plugin)
            continue
        unused -= set(f[1] for f in findings(plugin, params, knobs)
                      if f[0] == "hard (exception)")
    if unused and missing:
        pytest.skip("partial install: %s may be used by %s"
                    % (" ".join(sorted(unused)), " ".join(missing)))
    assert not unused, ("COMMON_HARD_RANGE_EXCEPTIONS entries that excuse "
                        "no bounded range: %s" % " ".join(sorted(unused)))


# ------------------------------------------------- renders outside the slider
# Maintainer rule (2026-12-08): a value outside the display range must
# render what it renders in Nuke. For each compared param whose knob has a
# slider (lo..hi), the plug-in's probe case (PROBE_CASES, or the param's
# in PARAM_PROBE_CASE_NAMES) is rendered on
# both sides with the param at its default, at lo, at hi and at each of
# probe_values(lo, hi); everything else is as in the case. Our side gets
# each value clamped to the param's hard range, as a host clamps it
# (hostDemo doesn't). The renders at the default and at both bounds must
# be the same as Nuke's: they are values inside the slider. Each value
# outside the slider is classified on each side (classify): "used" (its
# render differs from the render at the nearest bound), "clamped" (the
# same as at the nearest bound), "reset" (the same as at the default) or
# "error" (no render). Both sides must have the same class and the same
# pixels. Every probe is compared, also those of a param that the case
# depends on on neither side (reported as "independent"): ours may depend
# on it where Nuke does not.

# The probe case of a plug-in, when it is not its first case that compares
# pixels and has no known difference: plug-in -> case name.
PROBE_CASE_NAMES = {
    # Process A on: the reference processes the alpha too (#271; Multiply 3
    # processes it by default)
    cases.ofx_id("AddPlugin"): "Add 0.1 alpha processed",
    # four rays, so that every param matters (Odd Ray Length the odd ones)
    cases.ofx_id("Glint"): "Glint repeat 4, length 7.5, odd ray length 0.5",
    cases.ofx_id("MultiplyPlugin"): "Multiply 2, all channels",
    # a flare whose every param matters: off the center, inside the project
    cases.ofx_id("Flare"): "Flare light 250 200, radius 40 50 60",
    # one ray up from the light: every other case has random rays
    cases.ofx_id("Sparkles"): "Sparkles one ray",
    # with its default channels (rgb), the reference ignores the colour's
    # alpha (see the Constant cases)
    cases.ofx_id("ConstantPlugin"): "Constant rgba (0.25, -0.5, 1.5, 0.75)",
    # a case that is not an identity, so that Mix and the other params
    # matter, and on an image that a half turn changes (rotate)
    cases.ofx_id("TransformPlugin"): "Transform rotate 30",
    cases.ofx_id("TransformMaskedPlugin"):
        "TransformMasked rotate 30 with a mask, ramp",
    "net.sf.cimg.CImgBlur": "Blur size 3, impulse (BlurCImg size 3)",
    cases.ofx_id("GammaPlugin"): "Gamma 0.7",
    cases.ofx_id("ColorMatrixPlugin"): "ColorMatrix Rec.709 to XYZ",
    cases.ofx_id("ColorCorrectPlugin"): "ColorCorrect contrast 2",
    "net.sf.cimg.CImgExpression": "Expression x/32 (CImgExpression x/32)",
    cases.ofx_id("Clamp"): "Clamp -0.5..2 with clamp to 0.1..0.9",
    # the defaults convert and compress nothing; Logarithmic Compress uses Softclip Min and Max on both sides
    cases.ofx_id("SoftClip"): "SoftClip log, min 0.5 max 2",
    # a lift of 0 (the default) changes only the negative values
    cases.ofx_id("Toe"): "Toe lift 0.3",
    # the default curves are an identity
    cases.ofx_id("Crosstalk"): "Crosstalk R->G",
    # a Delta of 0 (the default) is an identity, and Up ignores a negative one
    cases.ofx_id("MinColor"): "MinColor delta -0.1, both",
    # every Ramp case is a documented difference (PROBE_TOLERANCES)
    cases.ofx_id("Ramp"): "Ramp defaults",
    # a black screen colour (the default) keys nothing
    "net.sf.openfx.ScreenKeyer": "ScreenKeyer blue screen",
    # the CDL's knobs matter only in a CDL render, locked so that the fit keeps them
    "net.sf.openfx.MatchGrade": "MatchGrade CDL render, locked",
    # equal grids are an identity: a warp, on black, so that the grid
    # transform moves the covered area
    cases.ofx_id("GridWarp"): "GridWarp source rotate 10, on black",
    # the defaults only clamp: every value of both ranges changes this one
    cases.ofx_id("Histogram"): "Histogram input 0.2-0.5, gamma 2, output 0.1-0.9",
    # the defaults are the identity: a shoulder at both ends, so that every
    # param changes the render
    cases.ofx_id("RolloffContrast"): "RolloffContrast contrast 2, soft clip 0.4",
}

# The params probed with another case than the plug-in's probe case:
# plug-in -> {param: the case name}. The shutter params need a moving
# image, and Shutter Custom Offset the Custom Shutter Offset; the others need
# a case where the param changes the render near both ends of the slider
# (else their sides are "insensitive", see reference_sides).
_MOVING = {"motionBlur": "", "shutter": "",
           "shutterCustomOffset": ", custom shutter offset"}
PARAM_PROBE_CASE_NAMES = {
    cases.ofx_id("TransformPlugin"): {
        _p: "Transform moving, motion blur 4" + _s
        for _p, _s in _MOVING.items()},
    cases.ofx_id("CornerPinPlugin"): {
        _p: "CornerPin2D moving, motion blur 4" + _s
        for _p, _s in _MOVING.items()},
    cases.ofx_id("CheckerBoardPlugin"): {
        _p: "CheckerBoard line width 2, corner"
        for _p in ("lineWidth", "lineColor", "boxSize")},
    cases.ofx_id("CropPlugin"): {"softness": "Crop 2,2-30,30"},
    # Warp and Mix act in the Morph output only, Background Mix on a
    # background that differs from the warped Source
    cases.ofx_id("GridWarp"): dict(
        warp="GridWarp morph warp 0.5 mix 0.5",
        mix="GridWarp morph warp 0.5 mix 0.5",
        backgroundMix="GridWarp small grid, on bg, background mix 0.5"),
    cases.ofx_id("DifferencePlugin"): {"gain": "Difference offset -0.5"},
    "eu.cimg.EdgeDetect": {
        "threshold": "EdgeDetect defaults on the bokeh kernel"},
    # an edge past the slider and one under a tenth of it, each where the
    # dilation fills it on both sides (cases/EdgeDetectWrapper.py)
    "eu.cimg.EdgeDetectWrapper": {
        "threshold": "EdgeDetectWrapper sobel, two edges, one pixel of each, "
                     "erodesize -1"},
    cases.ofx_id("ExposurePlugin"): {"blackPoint": "Exposure stops 1"},
    # the params that the probe case does not use: its polygon, its
    # asymmetry, its chromatic shift, its visibility mask, and an Offset that
    # keeps the flare in the project at the ends of the slider
    cases.ofx_id("Flare"): dict(
        sharpness="Flare flattening 1, sharpness 0.5",
        cornersAngle="Flare flattening 1, sharpness 1, corners 8, angle 20",
        chromaShiftAngle="Flare chroma shift 10, angle 30",
        asymAngle="Flare asym repeat 3, multiplier 0.2, falloff 2, angle 30",
        asymFalloff="Flare asym repeat 3, multiplier 0.2, falloff 2, "
                    "angle 30",
        offset="Flare offset 0.5, light 350 280",
        visMaskSize="Flare vis mask red, blur 10, light 330 288"),
    # the six shoulder values are read only with Override Values
    cases.ofx_id("RolloffContrast"): {
        _p: "RolloffContrast contrast 3, soft clip 0.3, override values"
        for _p in ("slopeMagLow1", "slopeMagLow2", "blackLow",
                   "slopeMagHigh1", "slopeMagHigh2", "whiteHigh")},
    cases.ofx_id("GodRays"): {
        "gamma": "GodRays scale 2, steps 3, from 2, to 0.25, gamma 2"},
    # the params of the Effects, the Sparkles mode and the visibility mask,
    # which the probe case leaves off: each on the ray up
    cases.ofx_id("Sparkles"): dict(
        vismaskSize="Sparkles one ray, mask alpha, blur 10",
        sparkFalloff=("Sparkles one ray, Sparkles, falloff 1, sparkle falloff "
                      "0.3"),
        **{_p: "Sparkles one ray, broken, 100%, breaks 0.3"
           for _p in ("brokenAffected", "brokenStart", "brokenHoles")},
        **{_p: "Sparkles one ray, sparks, direction 170, angle 30"
           for _p in ("sparksDirection", "sparksAngle")},
        # (Sparkle Crawl on the ray of the Fireworks and Sparkles modes: the
        # crawl, and Ray Fade in the Sparkles mode)
        **{_p: "Sparkles one ray, Fireworks, crawl grows, motion 8"
           for _p in ("motion", "direction")},
        fadeTolerance="Sparkles one ray, Sparkles, crawl grows, motion 8"),
    cases.ofx_id("HueShift"): {
        "color": "HueShift saturation along the default axis 2"},
    # the saturation and brightness adjustments and rolloffs need ranges
    # with rolloffs, and an Output Alpha that weights the adjustments by
    # them (the probe case has the full ranges)
    cases.ofx_id("HSVToolPlugin"): dict(
        **{_p: "HSVTool saturation range 0.2-0.6, rolloff 0.2, saturation "
               "-1, output saturation"
           for _p in ("saturationAdjustment", "saturationRangeRolloff")},
        **{_p: "HSVTool brightness range 0.5-1, rolloff 0.2, brightness "
               "-0.5, output brightness"
           for _p in ("brightnessAdjustment", "brightnessRangeRolloff")}),
    # Blur Scale needs a Blur Channel, which the probe cases have not
    cases.ofx_id("IDistort"): {"blurScale": "IDistort uv = rgb, blur = blue"},
    cases.ofx_id("STMap"): {
        "blurScale": "STMap uv = rgb, blur = blue (1), inside the border"},
    # Motion Falloff needs a Scale that moves the pixels and a falloff
    # below 1, and so do UV Offset and Shutter Offset
    cases.ofx_id("VectorBlur"): {
        _p: "VectorBlur2 uv = forward, gaussian, falloff 0.5, scale 2"
        for _p in ("motionFalloff", "uvOffset", "shutterOffset")},
    # Anamorphic Squeeze needs an anamorphic lens, which the probe case has
    # not
    cases.ofx_id("LensDistortion"): {
        "anamorphicSqueeze": "LensDistortion twist 20, scale 1.2,0.9, "
                             "undistort"},
    # Minimum and Maximum above 1 need Laplacian magnitudes above 1: the
    # kernel's box (outside it, ours is black, cases/SharpenCImg.py)
    "net.sf.cimg.CImgSharpen": {
        _p: "Sharpen defaults on the kernel box" for _p in ("minimum",
                                                           "maximum")},
    "net.sf.cimg.CImgSoften": {
        _p: "Soften defaults on the kernel box" for _p in ("minimum",
                                                          "maximum")},
    # the Bladed params need the Bladed filter, Layer Curve the automatic
    # layer spacing off
    "net.sf.cimg.CImgZDefocus": dict(
        roundness="ZDefocus2 bladed, 6 blades, roundness 0, rotation 90 "
                  "(ZDefocusCImg Blades, Roundness, Rotation)",
        **{_p: "ZDefocus2 bladed, inner size 0.5, feather 0.2, brightness "
               "0.3 (ZDefocusCImg Inner Size, Inner Feather, Inner "
               "Brightness)"
           for _p in ("innerSize", "innerFeather", "innerBrightness")},
        catadioptricSize="ZDefocus2 bladed, catadioptric 0.5 (ZDefocusCImg "
                         "Catadioptric, Catadioptric Size)",
        layerCurve="ZDefocus2 10 layers, curve 0.5 (ZDefocusCImg Layer "
                   "Curve)"),
    "net.sf.openfx.ScreenKeyer": dict(
        **{_p: "ScreenKeyer clip 0.2-0.7, Hard Colour"
         for _p in ("screenClipMin", "screenClipMax", "screenReplaceColor")},
        **{_p: "ScreenKeyer crop Colour, Colour"
         for _p in ("cropLeft", "cropRight", "cropBottom", "cropTop",
                    "cropEdgeColor")},
        screenClipRollback="ScreenKeyer rollback 1, clip black 0.3, ramp",
        despillBias="ScreenKeyer despill bias, not ganged",
        midPoint="ScreenKeyer midtones gain 2",
        screenPreBlur="ScreenKeyer pre-blur 1.5, step",
        screenDilate="ScreenKeyer dilate 2, step",
        screenSoftness="ScreenKeyer softness 3, step",
        screenDespotBlack="ScreenKeyer despot black 3, holes",
        screenDespotWhite="ScreenKeyer despot white 3, white spots",
        insideReplaceColor="ScreenKeyer inside mask, Hard Colour, "
                           "clip white 0.6"),
}

# The params that are not probed: plug-in -> {param: the reason}. They are
# listed as skipped.
_SKEW = ("documented differences (#318) at a skew of 1: Exact, the default "
         "Downscale Filtering, widens the filter along shears, and the skew "
         "brings the image edge in, where ours is black outside the image "
         "and Nuke repeats the edge pixels")
UNPROBED_PARAMS = {
    cases.ofx_id("ColorCorrectPlugin"): {
        "%s%s" % (_zone, _p): "the tone ranges are weighted differently "
                              "(#289): every value differs"
        for _zone in ("Shadows", "Midtones", "Highlights")
        for _p in ("Saturation", "Contrast", "Gamma", "Gain", "Offset")},
    cases.ofx_id("HSVToolPlugin"): {
        _k: "a user edit of the source or destination colour sets the hue, "
            "saturation and brightness ranges and rotation (hostDemo sets "
            "the params as user edits, Nuke's Python does not run its "
            "knob callbacks); Nuke renders the probe case the same at every "
            "value" for _k in ("srcColor", "dstColor")},
    cases.ofx_id("NoisePlugin"): {
        _k: "a param of the noise pattern, which cannot match pixel for "
            "pixel (the lattice hash differs: cases/Noise.py compares its "
            "statistics); the probe case's noise is flat (Size (0, 20)), "
            "so that only the drawing params are probed. Beyond both ends "
            "of each slider, the statistics cases show that the reference "
            "uses the value, which would render differently if it were "
            "clamped (measured): Size -20, -30 and 1500 (with Scale 0.02), "
            "Lacunarity -2, 0 and 20, Gain -0.5 and 2, X Rotate -30 and 400, "
            "Z -5 and 6.25, Rotate -270 and 270, Scale -0.5 and 20, Skew X "
            "and Skew Y -3 and 3: the hard ranges are unbounded"
        for _k in ("noiseSize", "zoffset", "lacunarity", "gain",
                   "transformRotate", "transformScale", "transformSkewX",
                   "transformSkewY", "xrotate")},
    cases.ofx_id("TransformPlugin"): {
        _k: _SKEW for _k in ("skewX", "skewY")},
    "net.sf.cimg.CImgZDefocus": {
        "rotation": "an angle: the probe values beyond the slider (-3600 "
                    "and 3960) are whole turns from its ends, and -1 and "
                    "361 are a degree past them, which the probe case "
                    "renders within its tolerance in both (ours, "
                    "unbounded, renders them as the ends too), so that no "
                    "probe tells a clamp from a periodic angle"},
    cases.ofx_id("TransformMaskedPlugin"): {
        _k: _SKEW for _k in ("skewX", "skewY")},
}


# The factor from a knob value to the param value, where they differ:
# plug-in -> {param: factor}.
PROBE_FACTORS = {
    # Erode is the reference's Dilate with the opposite size
    "net.sf.cimg.CImgErode": {"size": -1.},
    # the reference's Length is in pixels along x, ours in canonical
    # coordinates (cases/Glint.py; in pixels along x too in its
    # compatibility mode)
    cases.ofx_id("Glint"): {"length": 1. if cases.MODULES["Glint"].COMPAT
                            else cases.PAR},
}

# The probe tolerance, where the probe case's is too tight for the values
# outside the slider: plug-in -> (tolerance, the reason).
PROBE_TOLERANCES = {
    cases.ofx_id("Ramp"): (
        6e-3, "the falloff curves differ by up to 0.005 of the colour "
              "difference, a documented difference (#318); "
              "COLOUR_SCALED_TOLERANCES scales it"),
    cases.ofx_id("HueShift"): (
        2e-4, "the values reach 90 at a Saturation of 44 (float rounding, "
              "relatively 3e-6); the values above 1 compare relatively, but "
              "those of 1 or less compare absolutely and need this "
              "tolerance (at 5e-5, Saturation -40 and 44 differ); a Hue "
              "Rotation of 21 half turns rounds to 4e-5"),
    "net.sf.openfx.DirBlurBare": (
        2e-3, "as DirBlur"),
    "net.sf.openfx.DirBlur": (
        2e-3, "at 101 and 1090 samples, a few samples on a pixel edge round "
              "to the other pixel (up to 0.0018 on 2 values)"),
    "net.sf.openfx.GodRays": (
        4e-3, "the colours above 1 (From Color and To Color 2 and 11) "
              "differ by their float rounding, up to 0.0038"),
    cases.ofx_id("Glint"): (
        1.3e-2, "a rotation or an aspect ratio moves the rays off the pixel "
                "grid, where the reference's renders match a filter read "
                "from a table of 1/64 pixel, and differ from ours (up to "
                "0.012 at a rotation of 30, the case \"Glint repeat 1, "
                "length 7.5, rotation 30\")"),
    cases.ofx_id("CopyRectanglePlugin"): (
        1e-4, "a softness of 100 or more (six times the rectangle) "
              "differs by up to 8e-5, the float precision of the ramp: "
              "the tolerance of the other soft-edge cases"),
}


# The pairs of colour params whose difference scales the probe tolerance
# (by max(1, |difference|)): plug-in -> (param, param). A probe of one of
# them is compared with the other at its default.
COLOUR_SCALED_TOLERANCES = {
    cases.ofx_id("Ramp"): ("color0", "color1"),
}


def _probe_tolerance_case(plugin, case, params, name, value):
    """The case whose tolerance compares the probe name=value (see
    COLOUR_SCALED_TOLERANCES)."""
    pair = COLOUR_SCALED_TOLERANCES.get(plugin, ())
    if value is None or name not in pair:
        return case
    other = next(p for p in params
                 if p["name"] == pair[1 - pair.index(name)])
    span = max(abs(value - d)
               for d in _dims(other["default"], max(1, other["dimension"])))
    return dict(case, tolerance=case["tolerance"] * max(1., span))


def _probe_cases():
    """The probe case of each compared plug-in: PROBE_CASE_NAMES, else its
    first case that compares pixels (not its region of definition, nor the
    statistics of a noise or a grain, nor the slide of a noise) and has no
    known difference, nor is the twin of one (a plug-in whose cases all have
    one has none)."""
    by_name = {case["name"]: case for case in cases.CASES}
    result = {plugin: by_name[name]
              for plugin, name in PROBE_CASE_NAMES.items()}
    for case in cases.CASES:
        plugin = case["ofx"][0]
        if (plugin in order.COMPARED and plugin not in result
                and case.get("compare") not in ("rod", "stats", "slide",
                                                "grain")
                and not case.get("known")
                and case["name"] not in cases.TWIN_OF):
            result[plugin] = case
    for plugin, (tolerance, _) in PROBE_TOLERANCES.items():
        result[plugin] = dict(result[plugin], tolerance=tolerance)
    return result


PROBE_CASES = _probe_cases()
_BY_NAME = {_case["name"]: _case for _case in cases.CASES}


def _param_probe_case(plugin, param):
    """The case that probes a param (PARAM_PROBE_CASE_NAMES, else the
    plug-in's probe case), with the plug-in's PROBE_TOLERANCES where they
    are looser than the case's own."""
    name = PARAM_PROBE_CASE_NAMES.get(plugin, {}).get(param)
    if not name:
        return PROBE_CASES[plugin]
    case = _BY_NAME[name]
    if plugin in PROBE_TOLERANCES:
        case = dict(case, tolerance=max(case["tolerance"],
                                        PROBE_TOLERANCES[plugin][0]))
    return case


# The known render differences outside the slider: plug-in -> (the reason,
# the "param=value" probes that differ, space-separated, and their bounds).
# The bounds are the passing twins of the strict xfail (G41): "param=value"
# (or "*", every other probe) -> (outliers, outlier_tolerance), up to
# outliers pixels past the probe case's tolerance, each within
# outlier_tolerance, set just above the measured deviation (outliers 0:
# every pixel within outlier_tolerance); or ALL_DIFFER, a probe whose every
# compared pixel differs (or that fails to render on a side), which has no
# twin. A known probe past its bound fails (pytest.fail).
ALL_DIFFER = "all differ"
_RENDER_COST = ("ours caps the size at 1000, which bounds the memory of "
                "the input region (padded by the size); Nuke does not (the "
                "maintainer's decision: " + _DECISION + ")")
_RENDER_PHASE = ("with Downscale Filtering Exact (the default, #318), ours "
                 "filters at the exact sample positions; Rows, which reads "
                 "its kernels from a table of 64 entries per pixel, "
                 "matches Nuke's renders to 1e-7: up to 0.02 at a "
                 "magnification of 5 or more, or a minification by 10; "
                 "Exact stays the default (the maintainer's decision: "
                 + _DECISION + "), and PROBE_VARIANTS compares Rows too")
_ROWS_WORK = ("the fix is SupportExt's Rows width cap "
              "(NatronGitHub/openfx-supportext#379)")
_RENDER_ROTATED_MINIFY = (
    "the probe case is rotated by 30 degrees, with Rows: a Scale of 0.1 "
    "differs by up to 0.31 (0.19 with the mask), where Rows matches Nuke "
    "at a Scale of 0.1 without the rotation and at a rotation without the "
    "scale: the filter matches, and the difference is at a few edge "
    "pixels that Nuke leaves black and Rows renders with Black Outside "
    "(NatronGitHub/openfx-supportext#378)")
_RENDER_STILL_BLUR = (
    "with Motion Blur on (4 is the slider's end), Nuke's render of an "
    "image, even a still one, fits 13 nearest-pixel samples per pixel at "
    "fixed sub-pixel positions (x offsets -0.4, -0.4, -0.3, -0.3, -0.2, "
    "-0.1, 0, 0.1, 0.2, 0.3, 0.3, 0.4, 0.4), without the filter (up to %s "
    "here); "
    "ours renders a still image as without motion blur. Those samples "
    "alias the edges and snap sub-pixel positions, a defect of the "
    "reference that ours does not copy (the maintainer's decision: "
    + _DECISION + ")")
KNOWN_RENDERS = {
    "net.sf.cimg.CImgZDefocus": (
        "the Disc's edge is softer in the reference, a documented "
        "difference (#318, cases/ZDefocusCImg.py): its coverage differs by "
        "up to 0.007 on the probe case (Size 1, Focus, Depth of Field 11, "
        "Aspect Ratio 0.5 to 3, Layer Curve below 0), more where the disc "
        "is thin, at an Aspect Ratio of 17 (0.047) or of 0.01 (0.031: ours "
        "uses an Aspect Ratio below 0.01 as 0.01, as the reference renders "
        "-0.5, -1 and -14.5); the reference's defects, not copied: a Size "
        "of 0 renders black, -1 as the default Size, and an Aspect Ratio "
        "of 0 black (up to 0.56 at the 3x3 kernel of Blur Inside, 0.074 "
        "at an Aspect Ratio of 0), where ours uses a Size of 0 or less as "
        "0 (no defocus: Size -989 renders as ours but for one pixel, 0.005, "
        "the Disc's edge as at Depth of Field 11); at Catadioptric Size 1, "
        "the slider's end, which ours uses unchanged, the hole covers the "
        "whole aperture in both and leaves only its corner tips, which lie "
        "about 0.6 pixel farther out in the reference (a mean radius of "
        "11.2 canonical pixels, ours 10.6, at the kernel level 10.09): the "
        "documented difference of the Bladed filter's size, whose renders "
        "have the corners at ceil(r) + 1/2 (11.5) in the reference and at "
        "r + 1 in ours "
        "(11.09), with ours keeping the tips half a pixel deep inside its "
        "corners, where the reference's render spreads them over the "
        "pixels around its corners; up to 0.18 at 23 "
        "pixels (#318; the bound only limits the deviation, and the "
        "rendertests \"CImgDefocus bladed, Catadioptric Size 1\" and "
        "\"... 2\", which ours uses as 1, hold our value); Inner "
        "Brightness -10, which ours uses since #756: "
        "the Bladed filter's edge, as at the defaults, ten times as "
        "contrasted (up to 0.005); the reference's defects, not copied "
        "(#756, the maintainer's decision, https://github.com/NatronGitHub/"
        "openfx-misc/issues/756#issuecomment-7865158364; "
        "cases/ZDefocusCImg.py has the reference's rules): Filter Shape "
        "above 1 (0.003), which ours renders "
        "as the Disc of 1, Inner Size below 0 (up to 0.02), which ours "
        "uses as 0, Inner Size above 1 (up to 0.05), which ours ends at the "
        "edge, where the reference also renders light outside the edge, "
        "as far as its kernel window shows (+-21 pixels at the radius 20, "
        "measured at 1.5, 2 and 3 with Feather 0.2, 0.5 and 1): negative "
        "at 1.5 and 2, and at 3 the inside is negative and the outside "
        "positive, and Roundness -21, beyond "
        "the Roundness at which ours stops so that the edge stays "
        "star-shaped (-4.8 at 6 blades), where the reference's shape folds "
        "over itself (up to 0.022; at Roundness -2, within that limit, "
        "both curve the sides alike and only 2 pixels of the edge differ, "
        "by up to 0.0032); Catadioptric Size below 0, which ours uses as "
        "0 (no hole) and the reference as its magnitude (-1 as 1 within "
        "3e-6, the hole covering the whole aperture but the corner tips, "
        "up to 0.18; -10 as 10, mostly NaN; the bound only limits the "
        "deviation, and the rendertest \"CImgDefocus bladed, Catadioptric "
        "Size -1\" holds our value, that of no hole); Inner Feather "
        "is forced to 0..1 by the reference's knob, where a script value "
        "beyond renders differently (up to 0.04), "
        "and Catadioptric Size above 1 renders mostly inf or NaN in the "
        "reference (not compared); beyond "
        "1000: " + _RENDER_COST,
        "aspectRatio=-0.5 aspectRatio=-1 aspectRatio=-14.5 aspectRatio=0 "
        "aspectRatio=0.5 aspectRatio=17 aspectRatio=2 aspectRatio=3 "
        "catadioptricSize=-1 catadioptricSize=1 depthOfFocus=11 "
        "filterShape=11 filterShape=2 focus=-1 focus=-10 focus=11 focus=2 "
        "innerBrightness=-10 innerFeather=11 innerFeather=2 innerSize=-1 "
        "innerSize=-10 innerSize=11 innerSize=2 layerCurve=-1 "
        "layerCurve=-50 maxSize=1090 roundness=-2 roundness=-21 "
        "size=-1 size=-989 size=0 size=1",
        {"aspectRatio=-0.5": (21, 0.036), "aspectRatio=-1": (21, 0.036),
         "aspectRatio=-14.5": (21, 0.036), "aspectRatio=0": (21, 0.085),
         "aspectRatio=0.5": (31, 0.0027), "aspectRatio=17": (21, 0.055),
         "aspectRatio=2": (131, 0.0056), "aspectRatio=3": (92, 0.0073),
         "catadioptricSize=-1": (310, 0.19), "catadioptricSize=1": (26, 0.21),
         "depthOfFocus=11": (3, 0.0057), "filterShape=11": (415, 0.0029),
         "filterShape=2": (415, 0.0029), "focus=-1": (25, 0.0025),
         "focus=-10": (25, 0.0025), "focus=11": (14, 0.0064),
         "focus=2": (25, 0.0025), "innerBrightness=-10": (25, 0.0057),
         "innerFeather=11": (527, 0.036), "innerFeather=2": (503, 0.0097),
         "innerSize=-1": (66, 0.0093), "innerSize=-10": (523, 0.024),
         "innerSize=11": (527, 0.056), "innerSize=2": (162, 0.0047),
         "layerCurve=-1": (18, 0.0016), "layerCurve=-50": (18, 0.0016),
         "maxSize=1090": (303, 0.0015), "roundness=-2": (4, 0.0037),
         "roundness=-21": (139, 0.026),
         "size=-1": (252, 0.65), "size=-989": (3, 0.0057),
         "size=0": (11, 0.65), "size=1": (14, 0.0064)}),
    "net.sf.openfx.Flare": (
        "#782: the probe cases' documented differences (cases/Flare.py): "
        "the Offset probes (the half-pixel center of the project), Corner "
        "Sharpness 1, and Corners Angle at"
        " multiples of 45 degrees (the row gap through the center), up to 1"
        " on 18 pixels (at Corner Sharpness 2 and 11 the reference's renders "
        "have the sharp polygon without that gap, as ours does from 1 on, so "
        "the renders are the same but the reference's class is \"used\" and "
        "ours \"clamped\"); float rounding of Falloff 0.1 and of the mask blur "
        "at 30 (up to 1.2e-4); Vis In at or below 0, the same half-pixel "
        "center (the visibility fades from In on, up to 0.0018). Defects of"
        " the reference, not copied: a negative Anamorph or Size Mult is "
        "its absolute value in both, but the reference's renders have no "
        "flare where that flare is small (Anamorph -0.5 and -1, Size Mult "
        "-1: as if culled below a size that depends on the image's size, "
        "probe f6; at Anamorph -14.5 and Size Mult -1000 they have the "
        "flare, as ours); a negative falloff makes the fade oscillate "
        "towards the end of the ring, where the reference's renders are NaN "
        "(at -98.9, and at the exact inner radius, as if its float powers "
        "overflowed) and the fast oscillation amplifies the "
        "rounding (up to 0.9, probe f7); a Chroma Spread below -1 fills the"
        " frame with red's Inner Color, a jump from no red at -1 (ours "
        "keeps red empty; blue fills the frame in both); a Corner Sharpness"
        " below 0 turns the reference's polygon into a star at -0.25, a "
        "flat disc at -1 and a single row at -10 (probe f5), where ours "
        "keeps the inscribed circle of 0 (both kept unbounded with ours "
        "continuous, maintainer's decision, #780; Flare/Flare.md, The "
        "radial profile and The polygon, describe them); at a Vis Mask "
        "Size of 1 or less, the reference's renders ignore the mask (a "
        "uniform red of 0.5 gives a mask of 1 up to 1 and of 0.5 from 1.01 "
        "on, probe f6), a jump, where "
        "ours reads the pixel at the light; the reference's renders match "
        "a mask kernel of radius 64 / k, k = 64 / Vis Mask Size rounded to "
        "an integer of at least 1 (probes m1 to m3 of #794), whose radius "
        "stops at 64 pixels: at "
        "320 (0.15) and from about 64 on, its mask stops growing, a "
        "defect not copied (ours blurs over the whole Vis Mask Size), and "
        "it quantizes the radius below (32 at 30, 1.2e-4)",
        "anamorph=-0.5 anamorph=-1 asymFalloff=-0.9 asymFalloff=-1 "
        "asymFalloff=-98.9 asymFalloff=0.1 chromaSpread=-1.25 "
        "chromaSpread=-5.25 cornersAngle=-180 cornersAngle=-3780 "
        "cornersAngle=180 cornersAngle=3780 cornersAngle=default "
        "innerFalloff=-0.9 innerFalloff=-1 innerFalloff=-98.9 "
        "innerFalloff=0.1 offset=-5 offset=-6 offset=5 offset=6 "
        "outerFalloff=-0.9 outerFalloff=-1 outerFalloff=-98.9 sharpness=-1 "
        "sharpness=-10 sharpness=1 sharpness=11 sharpness=2 sizeMult=-1 "
        "visIn=-0.1"
        " visIn=-1 visIn=0 visMaskSize=-1 visMaskSize=-289 visMaskSize=0 "
        "visMaskSize=1 visMaskSize=30 visMaskSize=31 visMaskSize=320",
        {"anamorph=-0.5": (173, 1.1),
         "anamorph=-1": (171, 1.0),
         "asymFalloff=-0.9": (171, 0.75),
         "asymFalloff=-1": (154, 0.74),
         "asymFalloff=-98.9": (170, 0.8),
         "asymFalloff=0.1": (3, 1.1e-05),
         "chromaSpread=-1.25": ALL_DIFFER,
         "chromaSpread=-5.25": ALL_DIFFER,
         "cornersAngle=-180": (14, 0.81),
         "cornersAngle=-3780": (14, 0.81),
         "cornersAngle=180": (18, 1.0),
         "cornersAngle=3780": (14, 0.81),
         "cornersAngle=default": (18, 1.0),
         "innerFalloff=-0.9": (47, 0.37),
         "innerFalloff=-1": (47, 0.4),
         "innerFalloff=-98.9": (28, 0.41),
         "innerFalloff=0.1": (4, 0.064),
         "offset=-5": (105, 0.56),
         "offset=-6": (108, 0.67),
         "offset=5": (106, 0.57),
         "offset=6": (109, 0.63),
         "outerFalloff=-0.9": (52, 0.64),
         "outerFalloff=-1": (52, 0.9),
         "outerFalloff=-98.9": (29, 0.91),
         "sharpness=-1": (129, 0.53),
         "sharpness=-10": (108, 1.1),
         "sharpness=1": (11, 1.0),
         "sharpness=11": (0, 1e-5),
         "sharpness=2": (0, 1e-5),
         "sizeMult=-1": (171, 1.0),
         "visIn=-0.1": (169, 0.0018),
         "visIn=-1": (169, 0.0011),
         "visIn=0": (169, 0.0017),
         "visMaskSize=-1": (171, 0.52),
         "visMaskSize=-289": (171, 0.52),
         "visMaskSize=0": (171, 0.52),
         "visMaskSize=1": (171, 0.52),
         "visMaskSize=30": (161, 0.00012),
         "visMaskSize=31": (161, 0.00012),
         "visMaskSize=320": (171, 0.16)}),
    "net.sf.openfx.Card3D": (
        "the Uniform Scale, a Lens-In H.Aperture of -10 or 11 (the same "
        "renders as a Uniform Scale of 10 or 11: Nuke's Lens-In scales the "
        "card by H.Aperture / Focal, as ours): "
        + _RENDER_PHASE + "; a Lens-In Focal of -10 or 11 minifies the "
        "card by 20 or 22, and ours widens the filter by at most 16 (Exact "
        "and Rows), where Nuke's renders fit a filter widened up to 64 (a "
        "model of that filter, read from a table of 64 entries per pixel, "
        "gives Nuke's alpha of the centre pixels, 0.5714 and 0.5132; ours "
        "0.6929 and 0.6193): "
        + _ROWS_WORK + "; " + _RENDER_STILL_BLUR % "0.25",
        "cardUniformScale=-0.99 cardUniformScale=-99.89 "
        "cardUniformScale=10 cardUniformScale=109.9 cardUniformScale=11 "
        "lensInFocal=-10 lensInFocal=11 "
        "lensInHAperture=-10 lensInHAperture=11 "
        "motionBlur=4 motionBlur=44 motionBlur=5",
        {"cardUniformScale=-0.99": (190, 0.022),
         "cardUniformScale=-99.89": (160, 0.011),
         "cardUniformScale=10": (100, 0.018),
         "cardUniformScale=109.9": (165, 0.013),
         "cardUniformScale=11": (105, 0.021), "lensInFocal=-10": (14, 0.036),
         "lensInFocal=11": (14, 0.021), "lensInHAperture=-10": (100, 0.018),
         "lensInHAperture=11": (105, 0.021), "motionBlur=4": ALL_DIFFER,
         "motionBlur=44": ALL_DIFFER, "motionBlur=5": ALL_DIFFER}),
    "net.sf.openfx.TransformPlugin": (
        _RENDER_ROTATED_MINIFY, "scale=0.1", {"scale=0.1": (9, 0.34)}),
    "net.sf.openfx.TransformMaskedPlugin": (
        _RENDER_ROTATED_MINIFY + "; " + _RENDER_STILL_BLUR % "0.019",
        "motionBlur=4 motionBlur=44 motionBlur=5 scale=0.1",
        {"motionBlur=4": (370, 0.021), "motionBlur=44": (370, 0.021),
         "motionBlur=5": (370, 0.021), "scale=0.1": (8, 0.21)}),
}

# The documented differences of the renders (#318), as KNOWN_RENDERS.
DOCUMENTED_RENDERS = {
    "eu.cimg.ErodeBlur": (
        "#318: at its default Size (the probe case's is -3), the edge of the "
        "mask differs by up to 0.008 in alpha (192 of 4096 values): the "
        "documented thresholds at radii up to 1 pixel (cases/ErodeBlur.py, "
        "\"Erode (blur) defaults (ErodeBlur)\"; no reduction at that size)",
        "size=default",
        {"size=default": (0, 0.0087)}),
    "net.sf.cimg.CImgFilterErode": (
        "#318: the reference's erosion (a positive Size) and dilation (a "
        "negative one) are offset from a Size of about 30 on: on the probe "
        "case (a 0-1 mask, Box), which both erode to 0 (dilate to 1) from a "
        "Size of 20, the reference's erosion is e and its dilation 1 - e (on "
        "all 1024 pixels where e is negative; where e is positive, on 736 "
        "pixels of the erosion and 768 of the dilation, the others staying 0 "
        "and 1), with the same e for Size and -Size (measured at each Size "
        "below, both signs): e = -2e-5 at 30, -1.8e-4 at 60, +2.3e-4 at 80, "
        "-4.55e-4 at 100, +3.38e-4 at 101, +6.4e-4 at 200, -0.0088 at 500, "
        "+0.0138 at 1000 and -0.352 at 2100. A negative e takes both out of "
        "the input's range (below 0 and above 1), a positive one inside it, "
        "as if the weights of the structuring element were not exactly 1; up "
        "to a Size of 20, both agree within 6e-6. Ours keeps the minimum and "
        "the maximum of the input: an erosion or a dilation that leaves the "
        "input's range (by 35 % at 2100) is a defect, not copied. The bounds "
        "of -100 and -2100 are smaller than those of 100 and 2100 only "
        "because the comparison of values above 1 is relative "
        "(RELATIVE_TOLERANCE). Beyond 1000: "
        + _RENDER_COST + "; on this probe the cap doesn't change ours "
        "(all 0, or all 1, at "
        "1000 and at 2100), so the difference at 2100 is the reference's "
        "offset alone",
        "size=-100 size=-101 size=-2100 size=100 size=101 size=2100",
        {"size=-100": (0, 5e-05), "size=-101": (0, 0.00038),
         "size=-2100": (0, 0.029), "size=100": (0, 0.0005),
         "size=101": (0, 0.00038), "size=2100": ALL_DIFFER}),
    "net.sf.cimg.CImgSharpen": (
        "#700: " + _RENDER_COST + "; below 1000, ours reduces the image "
        "above a size of Quality pixels as BlurCImg 5 does, and the renders "
        "agree within 1e-6 at the probes (BlurCImg's documented #543 "
        "differences, the reduction factor at some sizes and the "
        "enlargement at an even factor, are not at the probes)",
        "size=1100", {"size=1100": (0, 0.00015)}),
    "net.sf.cimg.CImgSoften": (
        "#700: as Sharpen's", "size=1100", {"size=1100": (0, 8e-05)}),
    "net.sf.openfx.Glint": (
        "#782: the default Length, 50, canonical in ours and in pixels along "
        "x in the reference (the documented difference of \"Glint "
        "defaults\", cases/Glint.py), up to 0.8 on 50 pixels; an Aspect "
        "Ratio of -14.5 moves the rays off the pixel grid, where the "
        "reference's renders match a filter read from a table of 1/64 "
        "pixel, and differ from ours (0.022 on 7 pixels, past the probe "
        "tolerance); a To Color of 3 or 22 makes the moved copies brighter "
        "than the sources, so that they win the Max, and the odd rays' "
        "fifth pass moves them by 7.5/64 pixel, off that grid: the "
        "same difference, scaled by the brighter copies, up to 0.02 "
        "and 0.122 on 5 and 19 pixels (the colors above 1 follow the same "
        "law as within the slider: the cases \"Glint length 7.5, to color "
        "22\" and \"... steps 4, to color 22\", on the grid, match)",
        "aspect=-14.5 length=default toColor=22 toColor=3",
        {"aspect=-14.5": (7, 0.025), "length=default": (50, 0.8),
         "toColor=22": (20, 0.13), "toColor=3": (5, 0.02)}),
    "net.sf.openfx.GodRays": (
        "#318: a Scale of 0.1 or less, or -0.9 (a negative Scale renders as "
        "its magnitude on both hosts), and a Rotate of 180 or more: the "
        "documented edge difference of the full-frame cases of "
        "cases/GodRays.py (the maintainer's decision of 2026-12-10, not "
        "copied). Every pixel that differs has, in our passes, a sample "
        "within 2 pixels of the edge of a transformed copy (one pass alone "
        "agrees within the documented filter precision, 0.012). With Black "
        "Outside, the reference's renders of scales and rotations match a "
        "model in which each pass's copy covers the transform of the previous "
        "image's box grown by 3 pixels, the next image's box is the union of "
        "the two, and the previous image's edge pixels repeat over it, so "
        "the source's edge pixels leak outside it and back into the frame "
        "through the next passes (ours: black beyond the box of each image "
        "and of each copy). That model (GODRAYS_NK_COMPAT) matches the "
        "reference's scale and rotation sweeps within 0.016 (0.032 at a Scale "
        "of exactly 0 with 2 steps), and here the Rotate probes and Scale "
        "0.1 within the probe tolerance, Scale -0.9 and 0 within 0.0134 and "
        "0.0054 (and the case \"translate 3 -2, rotate 10, steps 3, full "
        "frame\" within 0.0065), but doesn't explain a translation without a "
        "rotation or a scale. Here: up to 0.6 at -0.9, 0.083 at 0.1, 0.007 at "
        "0 (a Scale of 1e-5, its copies a few pixels wide), 0.94 at 180 and "
        "0.38 at 3780 (both hosts turn the rays alike: neither wraps the "
        "angle, 180 and 181 agree, 180 and -180 mirror); a Gamma of 0: the "
        "reference renders as if every intermediate image were drawn in the "
        "colour 1, a defect not copied (the case \"GodRays scale 2, steps 3, "
        "from 2, to 0.5, gamma 0\"), up to 0.135 here",
        "gamma=0 rotate=-180 rotate=-181 rotate=-3780 rotate=180 "
        "rotate=181 rotate=3780 scale=-0.9 scale=0 scale=0.1",
        {"rotate=-180": (145, 0.95), "rotate=-181": (145, 0.95),
         "rotate=-3780": (215, 0.4), "rotate=180": (145, 0.95),
         "rotate=181": (145, 0.95), "rotate=3780": (215, 0.4),
         "scale=-0.9": (295, 0.65), "scale=0": (32, 0.0077),
         "scale=0.1": (860, 0.09), "gamma=0": (0, 0.14)}),
    "net.sf.openfx.RolloffContrast": (
        "#318: beyond the sliders, slope magnitudes outside [0, 1] put a "
        "shoulder's control points out of order; both sides draw the Bezier "
        "curve of these points, its y not clamped, and differ only where "
        "x(t) turns back or is nearly vertical (a few pixels per value, "
        "up to 80 at Slope Mag 2 Low 11, the deepest fold); where x(t) "
        "turns back, the two sides pick different points of the fold. The "
        "reference's curves break (jumps, values outside "
        "[0, 1]) at Soft Clip outside [0, 1], points above 1 and the "
        "shoulders of a negative Contrast; RolloffContrast keeps Soft Clip "
        "within [0, 1], renders a negative Contrast as the line, and a "
        "point above 1 as the Bezier curve, which stays continuous. The "
        "bounds of a negative Contrast, and of points of 2, bound the count "
        "of differing pixels but not tightly their values: the reference's "
        "renders of the shoulders break there, and are those of inputs "
        "clipped to [0, 1] (KNOWN in cases/RolloffContrast.py), where the "
        "line reaches 15 at Contrast -30. Inside the sliders, the "
        "reference's renders, "
        "linear between 128 points per octave (cases/RolloffContrast.py), "
        "are off the curve where it bends between two points: near 0 and 1 "
        "at Contrast 0 (vertical tangents, up to 0.078 on 46 pixels), at "
        "Contrast 33 (shoulders narrower than the spacing of those points, "
        "up to 0.02 on 25 pixels, as "
        "\"contrast 5, soft clip 0.05\"), and at the corner where a White "
        "Point of 1 starts the shoulder (up to 0.0024 on 5 pixels); a Range "
        "of 166 spreads those points further (up to 0.0058), where ours "
        "ignores Range",
        "range=166 contrast=0 contrast=33 whiteHigh=1 contrast=-1 "
        "contrast=-30 softClip=-1 softClip=2 softClip=-10 softClip=11 "
        "blackLow=11 blackLow=2 slopeMagHigh1=-1 slopeMagHigh1=-10 "
        "slopeMagHigh1=11 slopeMagHigh2=-1 "
        "slopeMagHigh2=-10 slopeMagHigh2=11 slopeMagHigh2=2 "
        "slopeMagLow1=11 slopeMagLow1=2 "
        "slopeMagLow2=-1 slopeMagLow2=-10 slopeMagLow2=11 "
        "whiteHigh=11 whiteHigh=2",
        {"range=166": (0, 0.0064),
         "contrast=0": (0, 0.087),
         "contrast=33": (0, 0.022),
         "whiteHigh=1": (0, 0.0027),
         "contrast=-1": (690, 0.98),
         "contrast=-30": (690, 15.2),
         "softClip=-1": ALL_DIFFER,
         "softClip=2": ALL_DIFFER,
         "softClip=-10": ALL_DIFFER,
         "softClip=11": ALL_DIFFER,
         "blackLow=11": ALL_DIFFER,
         "blackLow=2": (600, 1.0),
         "slopeMagHigh1=-1": (14, 0.03),
         "slopeMagHigh1=-10": (14, 0.2),
         "slopeMagHigh1=11": (17, 0.52),
         "slopeMagHigh2=-1": (14, 0.02),
         "slopeMagHigh2=-10": (14, 0.067),
         "slopeMagHigh2=11": (14, 0.11),
         "slopeMagHigh2=2": (30, 0.13),
         "slopeMagLow1=11": (7, 0.043),
         "slopeMagLow1=2": (17, 0.15),
         "slopeMagLow2=-1": (7, 0.012),
         "slopeMagLow2=-10": (7, 0.1),
         "slopeMagLow2=11": (80, 0.69),
         "whiteHigh=11": (0, 1.1),
         "whiteHigh=2": (600, 1.0)}),
    "net.sf.openfx.Sparkles": (
        "Every probe keeps its probe case's documented difference "
        "(cases/Sparkles.py): \"Sparkles one ray\" (the antialiasing across "
        "the ray, and the reference's hole at the light's pixel, which "
        "more rays make larger; both clip the rays' sum to 1) for most "
        "params, and the Effects', the Sparkles mode's and the mask's own "
        "cases for theirs (the crawl's on the one ray of the Fireworks and "
        "Sparkles modes, whose period is the ray's length in both, "
        "continuous in ours, in whole pixels in the reference's: large "
        "Motions move the two ends apart; a Ray Fade below 0 does nothing "
        "in both, as 0). A negative Ray Falloff brightens the ray "
        "towards its end in both, clipped to 1 (up to 1 at its end, where "
        "the reference's renders break at -100, as an overflowing float "
        "power would make them, probe s5); a "
        "Rotation of -1890 renders as -90 in ours, and within 2.1e-5 of it "
        "in the reference (the float rounding of its angle, probe s5); an "
        "Anamorphic other than 1 stretches the probe case's ray by its "
        "direction in the star, which is random (ours at 114.06 degrees, "
        "the reference's at 167.179, at 166.355 at this pixel aspect ratio "
        "where its star is not round: the anamorphic cases compare the law "
        "on the same direction), and at 0 or below neither draws a ray",
        "anamorphic=0.5 anamorphic=17 anamorphic=2 anamorphic=3 "
        "anamorphic=default brightness=-1 brightness=-20 brightness=2 "
        "brightness=22 brightness=3 brightness=default brokenAffected=-1 "
        "brokenAffected=-1000 brokenAffected=0 brokenAffected=100 "
        "brokenAffected=101 brokenAffected=1100 brokenAffected=default "
        "brokenHoles=-0.9 brokenHoles=-1 brokenHoles=-8.9 brokenHoles=0 "
        "brokenHoles=0.1 brokenHoles=1 brokenHoles=10 brokenHoles=2 "
        "brokenHoles=default brokenStart=-1 brokenStart=-10 brokenStart=0 "
        "brokenStart=1 brokenStart=11 brokenStart=2 brokenStart=default "
        "chromaShift=-2 chromaShift=-3 chromaShift=-42 chromaShift=2 "
        "chromaShift=3 chromaShift=42 chromaShift=default chromaSpread=-0.5"
        " chromaSpread=-1.5 chromaSpread=-10.5 chromaSpread=0.5 "
        "chromaSpread=1.5 chromaSpread=10.5 chromaSpread=default color=-1 "
        "color=-10 color=1 color=11 color=2 color=default direction=-1 "
        "direction=-3600 direction=0 direction=360 direction=361 "
        "direction=3960 direction=default fadeTolerance=-1 "
        "fadeTolerance=-5000 fadeTolerance=0 fadeTolerance=500 "
        "fadeTolerance=501 fadeTolerance=5500 fadeTolerance=default "
        "motion=-1 motion=-10000 motion=0 motion=1000 motion=1001 "
        "motion=11000 motion=default rayFalloff=-1 rayFalloff=-100 "
        "rayFalloff=0 rayFalloff=10 rayFalloff=11 rayFalloff=110 "
        "rayFalloff=default rayNb=1 rayNb=500 rayNb=501 rayNb=5490 "
        "rayNb=default rayThick=1 rayThick=15 rayThick=155 rayThick=16 "
        "rayThick=default rotation=-1890 rotation=-90 rotation=-91 "
        "rotation=1890 rotation=90 rotation=91 rotation=default size=100 "
        "size=1000 size=10000 size=1001 size=99 size=default "
        "sparkFalloff=0 sparkFalloff=0.5 "
        "sparkFalloff=1.5 sparkFalloff=5.5 sparkFalloff=default "
        "sparksAngle=-1 sparksAngle=-3600 sparksAngle=0 sparksAngle=360 "
        "sparksAngle=361 sparksAngle=3960 sparksAngle=default "
        "vismaskSize=-1 vismaskSize=-289 "
        "vismaskSize=0 vismaskSize=1 vismaskSize=30 vismaskSize=31 "
        "vismaskSize=320 vismaskSize=default",
        {"anamorphic=0.5": (299, 0.72),
         "anamorphic=17": (86, 0.26),
         "anamorphic=2": (322, 0.57),
         "anamorphic=3": (230, 0.42),
         "anamorphic=default": (506, 0.46),
         "brightness=-1": (506, 0.46),
         "brightness=-20": (581, 9.2),
         "brightness=2": (534, 0.92),
         "brightness=22": (582, 11),
         "brightness=3": (544, 1.4),
         "brightness=default": (506, 0.46),
         "brokenAffected=-1": (506, 0.46),
         "brokenAffected=-1000": (506, 0.46),
         "brokenAffected=0": (506, 0.46),
         "brokenAffected=100": (483, 0.46),
         "brokenAffected=101": (483, 0.46),
         "brokenAffected=1100": (483, 0.46),
         "brokenAffected=default": (509, 0.46),
         "brokenHoles=-0.9": (513, 0.46),
         "brokenHoles=-1": (514, 0.46),
         "brokenHoles=-8.9": (514, 0.46),
         "brokenHoles=0": (506, 0.46),
         "brokenHoles=0.1": (476, 0.46),
         "brokenHoles=1": (499, 0.46),
         "brokenHoles=10": (506, 0.46),
         "brokenHoles=2": (506, 0.46),
         "brokenHoles=default": (472, 0.46),
         "brokenStart=-1": (353, 0.58),
         "brokenStart=-10": (350, 0.58),
         "brokenStart=0": (425, 0.51),
         "brokenStart=1": (506, 0.46),
         "brokenStart=11": (506, 0.46),
         "brokenStart=2": (506, 0.46),
         "brokenStart=default": (483, 0.46),
         "chromaShift=-2": (689, 0.46),
         "chromaShift=-3": (792, 0.46),
         "chromaShift=-42": (649, 0.46),
         "chromaShift=2": (689, 0.46),
         "chromaShift=3": (792, 0.46),
         "chromaShift=42": (649, 0.46),
         "chromaShift=default": (506, 0.46),
         "chromaSpread=-0.5": (987, 0.46),
         "chromaSpread=-1.5": (701, 0.57),
         "chromaSpread=-10.5": (666, 0.6),
         "chromaSpread=0.5": (987, 0.46),
         "chromaSpread=1.5": (701, 0.57),
         "chromaSpread=10.5": (666, 0.6),
         "chromaSpread=default": (506, 0.46),
         "color=-1": (506, 0.46),
         "color=-10": (572, 4.6),
         "color=1": (506, 0.46),
         "color=11": (577, 5.1),
         "color=2": (534, 0.92),
         "color=default": (506, 0.46),
         "direction=-1": (63, 0.076),
         "direction=-3600": (63, 0.29),
         "direction=0": (63, 0.29),
         "direction=360": (63, 0.29),
         "direction=361": (63, 0.29),
         "direction=3960": (63, 0.29),
         "direction=default": (63, 0.29),
         "fadeTolerance=-1": (59, 0.086),
         "fadeTolerance=-5000": (59, 0.086),
         "fadeTolerance=0": (59, 0.086),
         "fadeTolerance=500": (34, 0.0023),
         "fadeTolerance=501": (34, 0.0023),
         "fadeTolerance=5500": (16, 0.0002),
         "fadeTolerance=default": (52, 0.037),
         "motion=-1": (122, 0.25),
         "motion=-10000": (95, 0.5),
         "motion=0": (127, 0.08),
         "motion=1000": (86, 0.46),
         "motion=1001": (93, 0.45),
         "motion=11000": (128, 0.53),
         "motion=default": (104, 0.51),
         "rayFalloff=-1": (581, 0.66),
         "rayFalloff=-100": (342, 1.1),
         "rayFalloff=0": (601, 0.46),
         "rayFalloff=10": (250, 0.46),
         "rayFalloff=11": (233, 0.46),
         "rayFalloff=110": (54, 0.46),
         "rayFalloff=default": (506, 0.46),
         "rayNb=1": (506, 0.46),
         "rayNb=500": (1277, 1.1),
         "rayNb=501": (1277, 1.1),
         "rayNb=5490": (781, 1.1),
         "rayNb=default": (1505, 1.1),
         "rayThick=1": (561, 1.1),
         "rayThick=15": (1157, 1.1),
         "rayThick=155": (876, 1.1),
         "rayThick=16": (1133, 1.1),
         "rayThick=default": (506, 0.46),
         "rotation=-1890": (287, 0.62),
         "rotation=-90": (287, 0.62),
         "rotation=-91": (314, 0.6),
         "rotation=1890": (82, 0.62),
         "rotation=90": (82, 0.62),
         "rotation=91": (84, 0.6),
         "rotation=default": (239, 0.6),
         "size=100": (598, 0.46),
         "size=1000": (665, 0.46),
         "size=10000": (665, 0.46),
         "size=1001": (665, 0.46),
         "size=99": (598, 0.46),
         "size=default": (665, 0.46),
         "sparkFalloff=0": (79, 0.078),
         "sparkFalloff=0.5": (134, 0.1),
         "sparkFalloff=1.5": (147, 0.145),
         "sparkFalloff=5.5": (151, 0.24),
         "sparkFalloff=default": (118, 0.08),
         "sparksAngle=-1": (410, 0.57),
         "sparksAngle=-3600": (410, 0.57),
         "sparksAngle=0": (410, 0.57),
         "sparksAngle=360": (506, 0.46),
         "sparksAngle=361": (521, 0.58),
         "sparksAngle=3960": (506, 0.46),
         "sparksAngle=default": (506, 0.46),
         "vismaskSize=-1": (506, 0.46),
         "vismaskSize=-289": (506, 0.46),
         "vismaskSize=0": (506, 0.46),
         "vismaskSize=1": (506, 0.46),
         "vismaskSize=30": (485, 0.3),
         "vismaskSize=31": (486, 0.3),
         "vismaskSize=320": (470, 0.23),
         "vismaskSize=default": (506, 0.46)}),
    "net.sf.openfx.ScreenKeyer": (
        "#318: a Screen Softness of 630 on the 32-pixel step: the "
        "reference's renders keep changing up to a box radius of about 100 "
        "and on this image settle within 5.1e-4 of ours, which stop at the "
        "image size less one (they differ elsewhere, ScreenKeyer-compat.md "
        "section 3); an Inside Replace "
        "Colour of -10 or 11 scales the difference from the reference's "
        "renders, which match an inside mask truncated to multiples of "
        "1/65535, up to 1.6e-4 (ScreenKeyer keeps the mask in floating "
        "point)",
        "insideReplaceColor=-10 insideReplaceColor=11 "
        "screenSoftness=630.784",
        {"insideReplaceColor=-10": (0, 0.0002),
         "insideReplaceColor=11": (0, 0.0002),
         "screenSoftness=630.784": (0, 0.00062)}),
    "eu.cimg.EdgeDetectWrapper": (
        "#318: Erode Size 0 (the default): the documented difference of the "
        "cases \"EdgeDetectWrapper defaults\" (cases/EdgeDetectWrapper.py), "
        "where the reference still dilates the edges; all 1024 "
        "compared pixels differ, by up to 0.866, so no twin; a Blur Size "
        "of 2100 or -2100 (the reference renders both the same, its "
        "magnitude, as ours): " + _RENDER_COST + "; the reference's edges "
        "are 0.03 to 0.07 in alpha there, and all 1024 pixels differ, by "
        "up to 0.128 (more than the signal: no tight value bound, so no "
        "twin)",
        "blurSize=-2100 blurSize=2100 erodeSize=default",
        {"blurSize=-2100": ALL_DIFFER, "blurSize=2100": ALL_DIFFER,
         "erodeSize=default": ALL_DIFFER}),
    "net.sf.cimg.CImgDefocus": (
        "#318: an Aspect Ratio of 0 or less, a defect of the reference: at 0, "
        "its vertical line keeps half of the image (a white impulse gives "
        "three pixels of 0.167, ours 0.333: the filter is not normalized); at "
        "-1 it renders negative values (the sum of the image's RGB values is "
        "-21, against 3 at the default) and at -50 black; ours is the "
        "normalized vertical line of an Aspect Ratio of 0, at every value "
        "of 0 or less",
        "ratio=-1 ratio=-50 ratio=0",
        {"ratio=-1": (3, 0.13), "ratio=-50": (3, 0.37), "ratio=0": (3, 0.19)}),
    "net.sf.openfx.ColorCorrectPlugin": (
        "#318: Mix Luminance after a Contrast of 2 (the probe case), at the "
        "slider's end (1) already: both agree within 2e-4 (relatively "
        "above 1) wherever the input is in [0, 1] (the case \"ColorCorrect "
        "contrast 2, mix luminance 1\"); only the ramp's pixels that have "
        "a negative channel and another above 1 differ: at pixel (0, 0), "
        "input (-0.938, -0.461, 1.469), Nuke's red moves by about 0.38 of "
        "the luminance shift at a Mix Luminance of 1, more at 2 and 11, a "
        "toe that is not decoded: ours is kept (the maintainer's decision: "
        + _DECISION + ")",
        "mixLuminance=1 mixLuminance=11 mixLuminance=2",
        {"mixLuminance=1": (830, 0.38), "mixLuminance=11": (690, 38),
         "mixLuminance=2": (800, 0.97)}),
    cases.ofx_id("CornerPinMaskedPlugin"): (
        "#318: " + _RENDER_STILL_BLUR % "0.51",
        "motionBlur=4 motionBlur=44 motionBlur=5",
        {"*": ALL_DIFFER}),
    "net.sf.openfx.CopyRectanglePlugin": (
        "#318: a negative Softness (-1 or -1000), a reference defect not "
        "copied: the reference copies the rectangle as with a Softness "
        "of 0, and also the row just below it (the 16 pixels of y = 7 under "
        "the area 8,8-24,20); ours uses a negative Softness as 0, and those "
        "16 pixels differ by up to 1.5",
        "softness=-1 softness=-1000",
        {"softness=-1": (17, 1.6), "softness=-1000": (17, 1.6)}),
    "net.sf.openfx.DirBlur": (
        "#318: a Pixel Aspect of 0: ours uses it as 1e-6; the reference's "
        "samples all read column 0 (x divided by 0), so that each of its rows "
        "is one value, a defect: the documented difference of the cases "
        "\"DirBlurWrapper ... PixelAspect 0\"",
        "pixelAspect=0",
        {"pixelAspect=0": (1023, 0.65)}),
    "net.sf.openfx.DirBlurBare": (
        "#318: a Pixel Aspect of 0 is used as 1e-6, as in DirBlur",
        "pixelAspect=0",
        {"pixelAspect=0": (1023, 0.65)}),
    "net.sf.openfx.GridWarp": (
        "#318: the documented fold difference (cases/GridWarp.py, \"GridWarp "
        "fold\"): a Warp of -10 or 11 moves the probe case's centre point "
        "30 or 33 pixels from its place in the source grid, and a Skew of "
        "-21 or 21 shears its 3-pixel move into a 33-pixel one, far past its "
        "neighbours, so that cells overlap, where the reference and ours "
        "show different cells: 2 to 94 pixels differ, by up to 0.31 "
        "(measured). A Divisions of 3 (the hard minimum, for the lower "
        "values too): a change of ours resamples the probe case's edited "
        "grid of 5 x 5 points, to a coarser grid here, so that the warp is "
        "only approximate; the reference resamples from its panel only, not "
        "from a script",
        "divisions=-1 divisions=-167 divisions=0 divisions=2 divisions=3 "
        "sourceSkewX=-21 sourceSkewX=21 sourceSkewY=-21 sourceSkewY=21 "
        "warp=-10 warp=11",
        {**{"divisions=%d" % _n: (600, 0.065) for _n in (-1, -167, 0, 2, 3)},
         "sourceSkewX=-21": (20, 0.075), "sourceSkewX=21": (22, 0.045),
         "sourceSkewY=-21": (21, 0.11), "sourceSkewY=21": (18, 0.06),
         "warp=-10": (100, 0.32), "warp=11": (3, 0.08)}),
    "net.sf.openfx.HSVToolPlugin": (
        "#318: a Hue Rotation of 21 half turns (3780 or -3780), a reference "
        "defect not copied: the reference renders black (RGB 0) "
        "every pixel whose channels are all in [0, 1], the 104 such pixels "
        "of the probe case, and the others as a half turn (180 or -180), "
        "as ours renders them all; on those 104 pixels the values differ "
        "by up to 0.969",
        "hueRotation=-3780 hueRotation=3780",
        {"hueRotation=-3780": (110, 1.), "hueRotation=3780": (110, 1.)}),
    "net.sf.openfx.Log2Lin": (
        "#318: a Gamma of 0 (the slider's end): the reference gives NaN on "
        "664 of the 912 RGB values and 0 on the others, a defect not copied; "
        "ours uses a gamma from 0 to 0.001 as 0.001, and renders +inf on 349 "
        "of those 664 values (the formula's overflow, #666), finite values up "
        "to 4.2e36 on the other 315, and the reference's 0 exactly on the 248 "
        "others (the bound: no pixel past the probe case's tolerance, with "
        "our inf matching the reference's NaN and a NaN of ours "
        "failing, BOUND_NAN_OURS_INF)",
        "gamma=0",
        {"gamma=0": (0, 1e-3)}),
    "net.sf.openfx.Radial": (
        "#318: a softness of 0 or below is 0 on both sides, the documented "
        "difference of the case \"Radial softness 0\": ours "
        "anti-aliases the ellipse's edge; on the 31 compared pixels of the "
        "edge the reference's values differ from ours by up to 0.58, and "
        "inside and outside the ellipse both match",
        "softness=-1 softness=-10 softness=0",
        {"*": (33, 0.59)}),
    "net.sf.openfx.Reformat": (
        "#318: a Scale of 11 or 109, a reference defect not copied: "
        "the reference renders every pixel 0, RGBA (at 10, the scaled image); "
        "ours renders the scaled image, so all 1024 compared pixels differ, "
        "by up to 1 (the whole signal: no tight value bound, so no "
        "twin)",
        "reformatScale=109 reformatScale=11",
        {"*": ALL_DIFFER}),
    "net.sf.openfx.VectorBlur": (
        "#318: a Motion Amount of 100 (the slider's end) or more makes every "
        "segment of the probe case's vectors, (3, -2), cross every edge: "
        "ours cuts a segment at the edges and its weights sum to 1 over "
        "what is left, so 100, 101, 1100 and -1000 render alike, while the "
        "reference weighs the segments that cross the left and bottom edges "
        "asymmetrically (up to 0.36 here): the documented difference of the "
        "case \"VectorBlur2 uniform, vb_edges\" (the maintainer's decision "
        "of 2026-12-10, not copied); and a Motion Falloff above 1: the "
        "reference's knob forces it to 0.08..1 (FORCE_RANGE), so that only "
        "a script sets a larger value, which the reference renders "
        "differently from 1 (448 of 1024 pixels, up to 0.053 at 2 and "
        "0.072 at 10.2), and ours, which the hard range follows, renders "
        "as 1; on the same case (\"VectorBlur2 uv = forward, gaussian, "
        "falloff 0.5, scale 2\"), a UV Offset, which both hosts scale by "
        "the Motion Amount, moves the segments across the edges, at the "
        "slider's ends already (-1 and 1): the pixels that differ are those "
        "whose segments the edges cut, the same documented edge difference "
        "(up to 0.053 at -1 and 1, 0.26 at 2, 0.74 at 21); and a Shutter "
        "Offset outside [-1, 0] moves the segments off their own pixels: "
        "the pixels that differ are the holes, which no segment reaches "
        "and which ours, with Normalize, keeps from the Source where the "
        "reference gives 0, the documented \"Holes\" difference of "
        "VectorBlur/VectorBlur.md (up to 3, the Source's range)",
        "motionAmount=-1000 motionAmount=100 motionAmount=101 "
        "motionAmount=1100 motionFalloff=10.2 motionFalloff=2 "
        "shutterOffset=-11 shutterOffset=-2 shutterOffset=1 "
        "shutterOffset=10 uvOffset=-1 uvOffset=-2 uvOffset=-21 uvOffset=1 "
        "uvOffset=2 uvOffset=21",
        {"motionAmount=-1000": (760, 0.39), "motionAmount=100": (750, 0.36),
         "motionAmount=101": (750, 0.36), "motionAmount=1100": (760, 0.39),
         "motionFalloff=10.2": (453, 0.072),
         "motionFalloff=2": (453, 0.054),
         "shutterOffset=-11": (259, 3.1), "shutterOffset=-2": (229, 3.1),
         "shutterOffset=1": (229, 3.1), "shutterOffset=10": (259, 3.1),
         "uvOffset=-1": (243, 0.054), "uvOffset=1": (243, 0.054),
         "uvOffset=-2": (427, 0.27), "uvOffset=2": (427, 0.27),
         "uvOffset=-21": (1023, 0.70), "uvOffset=21": (1023, 0.75)}),
    "net.sf.openfx.ExposurePlugin": (
        "#318: a Red, Green or Blue of 42.966: the multiplier exceeds the "
        "float range, so ours renders +inf (the float result of the formula, "
        "the "
        "overflow rule of #666), and the reference NaN, a defect",
        "blue=42.966 green=42.966 red=42.966",
        {"*": ALL_DIFFER}),
    "net.sf.openfx.LensDistortion": (
        "#318: from the slider's ends (-0.5 and 0.5) on, k1 and k2 put the "
        "probe case's corners beyond a fold of the model, where Undistort has "
        "no inverse or its Newton solver converges slowly: ours (version 5) "
        "is transparent black where the solver does not converge or lands on "
        "a mirrored or rotated branch (104 pixels at k1 0.5, 176 at k2 0.5, "
        "all of them non-converged, against the reference's 4 and 24), where "
        "the reference keeps its last estimate (up to 2.87 there), and the "
        "converged estimates differ near the fold (0.073 at k1 -0.5, 1.48 at "
        "k2 -0.5, with no black pixel); from 10.5 on, the reference is black "
        "on 64 pixels: the documented \"Beyond a fold\" difference of "
        "Distortion/Distortion.md; the same difference with an anamorphic "
        "lens (\"LensDistortion twist 20, scale 1.2,0.9, undistort\", "
        "the probe case of Anamorphic Squeeze, whose knob forces 0.1..10, "
        "FORCE_RANGE, and renders 11 and 109 as 10): ours is black where "
        "its solver finds no inverse, and there the reference's "
        "render is either black too or not an inverse of the model (its "
        "positions land 1.2 to 1.6 pixels off, the median), never a valid "
        "inverse; at the default Squeeze (2) on 4 pixels, up to 0.06, at "
        "0.1 on 205 of the 323 pixels, up to 2.77, and below 0.1, which "
        "ours renders as 0.1 and the reference as given, on 223, up to "
        "2.56",
        "anamorphicSqueeze=-0.9 anamorphicSqueeze=-1 anamorphicSqueeze=-98.9 "
        "anamorphicSqueeze=0 anamorphicSqueeze=0.1 "
        "anamorphicSqueeze=default "
        "k1=-0.5 k1=-1.5 k1=-10.5 k1=0.5 k1=1.5 k1=10.5 k2=-0.5 k2=-1.5 "
        "k2=-10.5 k2=0.5 k2=1.5 k2=10.5",
        {"anamorphicSqueeze=-0.9": (226, 2.6),
         "anamorphicSqueeze=-1": (226, 2.6),
         "anamorphicSqueeze=-98.9": (226, 2.6),
         "anamorphicSqueeze=0": (226, 2.6),
         "anamorphicSqueeze=0.1": (208, 2.8),
         "anamorphicSqueeze=default": (6, 0.088),
         "k1=-0.5": (340, 0.08), "k1=-1.5": (482, 1.8),
         "k1=-10.5": (105, 1.25), "k1=0.5": (400, 3.1), "k1=1.5": (285, 2.9),
         "k1=10.5": (100, 2.4), "k2=-0.5": (475, 1.6), "k2=-1.5": ALL_DIFFER,
         "k2=-10.5": (105, 1.3), "k2=0.5": (380, 2.9), "k2=1.5": (350, 2.6),
         "k2=10.5": (105, 2.1)}),
    "net.sf.openfx.IDistort": (
        "#318: a UV Scale of 100 or more widens the filter footprint past "
        "the probe case's 32-pixel image: at 1100 and -1000 the reference's "
        "rows nearly repeat in pairs (rows 1-2, 3-4, ... differ by at most "
        "0.011 in red, the next pairs by 0.115), up to 0.066 from ours, the "
        "stairs of the documented \"Very wide footprints\" difference "
        "(Distortion/Distortion.md, cases/IDistort.py, where the column whose "
        "samples stay inside the image repeats exactly, as if the sample "
        "position stepped by two pixels); at 100 and 101 its kernel scale and "
        "argument, rounded to steps of 1/64, differ from ours by up to 0.011, "
        "the documented \"Filter precision\" difference (ours evaluates the "
        "kernel at the exact width and position); a Blur Scale of 100 or "
        "more, or of -1000 (which blurs the pixels whose blur value is "
        "negative, in both), blurs the probe case's pixels over more than the "
        "32-pixel image: where the product is positive, the reference's "
        "renders match kernels 64/m wide, the documented \"Filter precision\" "
        "difference (cases/IDistort.py, \"IDistort uv = rgb, blur 1, blur "
        "scale 40\") and ours the blur plus one pixel, up to its cap of 65 "
        "pixels, so they differ by up to 0.21 at 100; where the product is "
        "below -2 (the pixels whose blur value is negative at 100 and 1100, "
        "positive at -1000), the reference renders as a blur of -2 minus that "
        "product (the documented case \"IDistort uv = rgb, blur 1, blur scale "
        "-3\", a reference defect not copied: ours does not blur a negative "
        "product, which -1 and -0.5 show to match the reference above -2), "
        "up to 1.14",
        "blurScale=-1000 blurScale=100 blurScale=101 blurScale=1100 "
        "uvScale=-1000 uvScale=100 uvScale=101 uvScale=1100",
        {"uvScale=-1000": (92, 0.073), "uvScale=100": (190, 0.012),
         "uvScale=101": (190, 0.012), "uvScale=1100": (72, 0.068),
         "blurScale=-1000": (1023, 1.2), "blurScale=100": (982, 1.1),
         "blurScale=101": (1012, 1.1), "blurScale=1100": (1023, 1.2)}),
    "net.sf.openfx.STMap": (
        "#318: a Blur Scale of 100 or more (the probe case's Blur Channel "
        "is 1) blurs its pixels over more than the image: the reference's "
        "renders match kernels 64/m wide, the documented \"Filter precision\" "
        "difference, and ours the blur plus one pixel, up to its cap of 65 "
        "pixels (twice the image's size plus one), so they differ by up to "
        "0.059; and -1000, where "
        "the Blur Channel times Blur Scale is below -2: the reference "
        "renders as a blur of -2 minus that product, a defect not copied (the documented "
        "IDistort case \"IDistort uv = rgb, blur 1, blur scale -3\" shows "
        "the same rule), and ours does not blur",
        "blurScale=-1000 blurScale=100 blurScale=101 blurScale=1100",
        {"blurScale=-1000": ALL_DIFFER, "blurScale=100": (894, 0.063),
         "blurScale=101": (894, 0.063), "blurScale=1100": (894, 0.063)}),
}


# ScreenKeyer's default build evaluates the tuning curve's warp exactly, where
# the reference's renders fit a table of 1024 entries read at (n - 1) v, the
# documented difference of "ScreenKeyer tuning, ramp of every level"
# (cases/ScreenKeyer.py; the compatibility mode reads the table): every probe
# of a gain on "ScreenKeyer blue screen", and of the Mid Point on "ScreenKeyer
# midtones gain 2", differs by a few 1e-3 at most, bounded just above the
# deviation measured.
if not cases.MODULES["ScreenKeyer"].COMPAT:
    _SK_TUNING = {
        **{"shadowGain=%s" % _v: (0, 0.00048) for _v in ("-1", "-20", "0",
                                                          "2")},
        "shadowGain=3": (0, 0.00096), "shadowGain=22": (0, 0.0058),
        **{"midtonesGain=%s" % _v: (0, 0.0024) for _v in ("-1", "-20", "0")},
        "midtonesGain=2": (0, 0.0021), "midtonesGain=3": (0, 0.0042),
        "midtonesGain=22": (0, 0.0088),
        **{"highlightsGain=%s" % _v: (0, 0.0024) for _v in ("-1", "-20",
                                                             "0")},
        "highlightsGain=2": (0, 0.0021), "highlightsGain=3": (0, 0.003),
        "highlightsGain=22": (0, 0.0062),
        **{"midPoint=%s" % _v: (0, 0.00086) for _v in ("-1", "-10", "0")},
        **{"midPoint=%s" % _v: (0, 0.00065) for _v in ("1", "2", "11")},
        "midPoint=default": (0, 0.0021),
    }
    _sk = DOCUMENTED_RENDERS["net.sf.openfx.ScreenKeyer"]
    DOCUMENTED_RENDERS["net.sf.openfx.ScreenKeyer"] = (
        _sk[0] + "; the tuning curve's warp, evaluated exactly where the "
        "reference's renders fit a table of 1024 entries, differs by up to "
        "8e-3 on the probes of the gains and the Mid Point",
        " ".join(sorted(_sk[1].split() + list(_SK_TUNING))),
        dict(_sk[2], **_SK_TUNING))

# The second comparison of every probe of a plug-in, with other OFX params
# (#700: Card3D and Transform keep Exact as their default Downscale
# Filtering, and are compared with both Exact and Rows): plug-in -> (the
# label, the OFX params set on the probe case, the bound of every probe, as
# in KNOWN_RENDERS, {"param=value": its own bound}, the reason). The
# reference's renders are those of the main comparison. A probe past its
# bound fails (pytest.fail), so these are passing checks, not expected
# failures.
PROBE_VARIANTS = {
    "net.sf.openfx.Card3D": (
        "Rows", {"downscaleFiltering": "Rows"}, (0, 1e-6),
        {"lensInFocal=-10": (16, 0.03), "lensInFocal=11": (8, 0.007),
         **{"motionBlur=%s" % _v: ALL_DIFFER for _v in ("4", "5", "44")}},
        "Rows reads its kernels from a table of 64 entries per pixel, as "
        "the reference's renders fit: every probe within 1e-6 (1.2e-7 "
        "measured), except a Lens-In Focal of -10 or 11, which minifies the "
        "card by 20 or 22, past the filter widening of 16 (up to 0.027 on 16 "
        "pixels and 0.006 on 8), and Motion Blur on a still image (a "
        "defect of the reference, KNOWN_RENDERS); the main comparison uses "
        "Exact, the default"),
    "net.sf.openfx.TransformPlugin": (
        "Exact", {"downscaleFiltering": "Exact"}, (0, 0.013),
        {"scale=-0.9": (0, 0.22), "scale=0.1": (30, 0.19),
         **{"%s=%s" % (_p, _v): (0, 0.045) for _p, _vs in (
             ("motionBlur", ("default", "0", "4", "-1", "5", "-40", "44")),
             ("shutter", ("default", "0", "2", "-1", "3", "-20", "22")),
             ("shutterCustomOffset", ("default", "-1"))) for _v in _vs}},
        "Exact, the default, filters at the exact sample positions: every "
        "pixel within 0.013 (0.012 measured, at a Scale of 10 or 11), "
        "except a Scale of -0.9 (up to 0.214), and 0.1 (up to 0.184 on 26 "
        "pixels, the edge pixels of KNOWN_RENDERS), the moving case of the "
        "shutter params (up to 0.042, within that case's tolerance; "
        "Shutter Custom Offset beyond the keys, a still image, renders "
        "within 1e-6); the main comparison uses Rows, which matches the "
        "reference"),
}


# The probes that are not rendered, because Nuke takes too long on them or
# crashes: plug-in -> {"param=value": the reason}. They are listed as
# skipped.
UNPROBED = {
    "net.sf.cimg.CImgMedian": {
        "size=100": "a median of radius 100 takes Nuke more than 20 minutes",
        **{_k: "Nuke 17.1 crashes on a negative median size"
           for _k in ("size=-1", "size=-89")}},
}


def probe_values(lo, hi, integer):
    """The values outside the slider range lo..hi that are probed.

    Just outside each bound, far outside (ten times the range), and 0 and
    -1 when the range is positive.
    """
    span = hi - lo
    values = [lo - 1, hi + 1, lo - 10 * span, hi + 10 * span]
    if lo > 0:
        values += [0., -1.]
    if integer:
        values = [float(round(v)) for v in values]
    result = []
    for v in values:
        if (v < lo or v > hi) and v not in result:
            result.append(v)
    return result


def inside_values(lo, hi, integer):
    """The values inside the slider lo..hi, a tenth of the range from each
    bound, that tell whether the probe case depends on the param near that
    bound (reference_sides): {"low": value, "high": value}, without a side
    whose value would not be inside."""
    step = .1 * (hi - lo)
    if integer:
        step = max(1., float(round(step)))
    values = {"low": lo + step, "high": hi - step}
    return {side: v for side, v in values.items() if lo < v < hi}


def reference_sides(case, renders, param, values, lo, hi, integer):
    """The reference's class of the values outside the slider, on each side
    (the hard-range rule, see the module docstring).

    Args:
        case: the probe case.
        renders: the reference's probe renders.
        param: the param name.
        values: the probed values outside the slider.
        lo: the slider's minimum.
        hi: the slider's maximum.
        integer: an Integer param.

    Returns:
        (low, high): each "used", "clamped", "reset" or "error" when every
        value of that side has that class, or "insensitive" where the case
        cannot tell: a side whose values all look clamped while the case
        renders the same at the bound and a tenth of the range inside it,
        or all look reset while the case renders the same a tenth inside
        the bound and at the default (a box larger than the image, an
        erosion that has removed everything, a param that the case does
        not use). The rule counts an insensitive side as used, and so two
        other cases: a side whose values have different classes (e.g.
        "clamped" just outside the slider and "error" far outside) is
        "used"; and an Integer slider of span 1 or less has no value
        inside it, so that a clamped or reset side is "insensitive".
    """
    near = inside_values(lo, hi, integer)
    result = []
    for side in ("low", "high"):
        side_values = [v for v in values if (v < lo) == (side == "low")]
        classes = set(classify(case, renders, param, v, lo, hi)
                      for v in side_values)
        cls = classes.pop() if len(classes) == 1 else "used"
        if cls in ("clamped", "reset"):
            bound = renders[_key(param, lo if side == "low" else hi)]
            inside = (renders[_key(param, near[side])] if side in near
                      else None)
            # clamped: the bound against the value inside; reset: the
            # value inside against the default
            other = bound if cls == "clamped" else renders[_key(param,
                                                                None)]
            if (inside is None or isinstance(other, str)
                    or isinstance(inside, str)
                    or _same_render(case, other, inside)):
                cls = "insensitive"
        result.append(cls)
    return tuple(result)


def probed(plugin, params, knobs):
    """The (param dict, knob dict) pairs probed: the knob has a slider, and
    the param is not in UNPROBED_PARAMS."""
    pairs, _ = compared(plugin, params, knobs)
    excluded = UNPROBED_PARAMS.get(plugin, {})
    return [(p, k) for p, k in pairs
            if k["slider"] and p["name"] not in excluded]


def _key(param, value):
    """The key of a probe ("default" for None)."""
    return "%s=%s" % (param, "default" if value is None else "%g" % value)


# The relative tolerance of the values larger than 1 in magnitude (see
# _same_render).
RELATIVE_TOLERANCE = 1e-4


def _same_render(case, a, b, across=False):
    """Two probe renders are the same (errors only equal errors).

    The values up to 1 in magnitude compare with the case's tolerance. The
    larger ones compare relatively, with RELATIVE_TOLERANCE: outside the
    slider, the values can be large (e.g. 36855 for a PLogLin Lin Reference
    of 11), and the float precision of both renders is relative (about
    1e-7, a few times more after a pow or a log; the probes agree to 2e-5).
    An error is a clean render failure on our side (harness.RenderFailed:
    a crash or a timeout fails the test) and any error on Nuke's. With
    across (a is Nuke's), a finite value of b matches an inf or NaN of a:
    ours stays finite where Nuke does not, the maintainer's decision.
    """
    if isinstance(a, str) or isinstance(b, str):
        return isinstance(a, str) and isinstance(b, str)
    return harness.compare(dict(case, relative="rgba",
                                relative_tolerance=RELATIVE_TOLERANCE,
                                finite_ours=across),
                           a, b)[0] <= case["tolerance"]


def _non_finite(render):
    """The fraction of the inf and NaN values of a render (0 for an
    error)."""
    if isinstance(render, str):
        return 0.
    values = [v for pixels in render.values() for pixel in pixels
              for v in pixel]
    return sum(not math.isfinite(v) for v in values) / max(1, len(values))


# The pixels of a probe whose Nuke render is mostly inf or NaN: they are
# compared, but say little (a finite value of ours of the same sign matches
# an inf, and any finite value a NaN).
COMPARES_LITTLE = "same, compares little (Nuke: mostly inf or NaN)"


def classify(case, renders, param, value, lo, hi):
    """The class of a probe value on one side (see the section comment)."""
    render = renders[_key(param, value)]
    if isinstance(render, str):
        return "error"
    nearest = renders[_key(param, lo if value < lo else hi)]
    if not isinstance(nearest, str) and _same_render(case, render, nearest):
        return "clamped"
    default = renders[_key(param, None)]
    if not isinstance(default, str) and _same_render(case, render, default):
        return "reset"
    return "used"


def probe_plan(plugin, params, knobs):
    """The probes: a list of (param dict, knob dict, values), where values
    are those of probe_values, minus the UNPROBED."""
    slow = UNPROBED.get(plugin, {})
    return [(p, k, [v for v in probe_values(k["min"], k["max"],
                                            p["type"] in INT_TYPES)
                    if _key(p["name"], v) not in slow])
            for p, k in probed(plugin, params, knobs)]


def render_findings(plugin, params, knobs, nuke_probes, ofx_probe):
    """The renders outside the slider, on both sides.

    Args:
        plugin: the OFX plug-in identifier.
        params: the plug-in's param dicts.
        knobs: the Nuke node's knob dicts.
        nuke_probes: a function (case, [(key, knob, value)]) -> {key:
            render}, rendering all the probes in one Nuke process.
        ofx_probe: a function (case) -> render (or error message).

    Returns:
        (rows, skipped, independent, deviations, sides, variant): rows is a
        list of
        (param, value, Nuke's class, our class, pixels), value None for the
        default, where pixels is "same", COMPARES_LITTLE or "differ" (the
        default and the bounds have the class "default" or "bound" on both
        sides); skipped lists the UNPROBED and UNPROBED_PARAMS; independent
        lists the params that the probe case depends on on neither side
        (every render the same as the default's, on both sides), whose rows
        are compared too; deviations maps the "param=value" of each row
        whose pixels differ to (its pixel differences, the case they were
        compared with: harness.pixel_differences), or to None where a side
        failed to render; sides maps each probed param to the reference's
        (low, high) classes (reference_sides); variant maps the
        "param=value" of every probe to its deviation (as in deviations)
        with the OFX params of PROBE_VARIANTS, for a plug-in that has some.
    """
    plan = probe_plan(plugin, params, knobs)
    # the Nuke probes, one Nuke process per probe case
    nuke_lists = {}
    for param, knob, values in plan:
        case = _param_probe_case(plugin, param["name"])
        nuke_list = nuke_lists.setdefault(case["name"], (case, []))[1]
        integer = param["type"] in INT_TYPES
        for value in ([None, knob["min"], knob["max"]] + values
                      + list(inside_values(knob["min"], knob["max"],
                                           integer).values())):
            item = (_key(param["name"], value), knob["name"], value)
            if item not in nuke_list:
                nuke_list.append(item)
    nuke_by_case = {name: nuke_probes(case, nuke_list)
                    for name, (case, nuke_list) in nuke_lists.items()}
    rows, skipped, independent, deviations, sides = [], [], [], {}, {}
    variant = {}
    variant_params = PROBE_VARIANTS.get(plugin, (None, {}))[1]
    for param, knob, values in plan:
        name, lo, hi = param["name"], knob["min"], knob["max"]
        case = _param_probe_case(plugin, name)
        nuke_renders = nuke_by_case[case["name"]]
        dimension = max(1, param["dimension"])
        integer = param["type"] in INT_TYPES
        hard = list(zip(_dims(param["min"], dimension),
                        _dims(param["max"], dimension)))
        ours, ours_variant = {}, {}
        factor = PROBE_FACTORS.get(plugin, {}).get(name, 1.)
        for value in [None, lo, hi] + values:
            # a host clamps the value to the hard range (hostDemo doesn't)
            clamped = (None if value is None else
                       [min(max(value * factor, h_lo), h_hi)
                        for h_lo, h_hi in hard])
            ours[_key(name, value)] = ofx_probe(harness.probe_case(
                case, name, clamped, integer))
            if variant_params:
                variant_case = dict(case, ofx=(plugin, dict(
                    case["ofx"][1], **variant_params)))
                ours_variant[_key(name, value)] = ofx_probe(
                    harness.probe_case(variant_case, name, clamped, integer))
        for value in [None, lo, hi] + values:
            value_case = _probe_tolerance_case(plugin, case, params, name,
                                               value)
            if value is None or value in (lo, hi):
                theirs_class = ours_class = ("default" if value is None
                                             else "bound")
            else:
                theirs_class = classify(value_case, nuke_renders, name,
                                        value, lo, hi)
                ours_class = classify(value_case, ours, name, value, lo, hi)
            pixels = ("same" if _same_render(
                value_case, nuke_renders[_key(name, value)],
                ours[_key(name, value)], across=True) else "differ")
            non_finite = _non_finite(nuke_renders[_key(name, value)])
            if pixels == "same" and non_finite:
                # Nuke's class is not defined where it renders inf or NaN
                # (ours stays finite there): the pixels decide
                theirs_class = ours_class
                if non_finite > .5:
                    pixels = COMPARES_LITTLE
            rows.append((name, value, theirs_class, ours_class, pixels))
            if variant_params:
                theirs, mine = (nuke_renders[_key(name, value)],
                                ours_variant[_key(name, value)])
                variant[_key(name, value)] = (
                    None if isinstance(theirs, str) or isinstance(mine, str)
                    else (harness.pixel_differences(
                        _bound_case(value_case, plugin), theirs, mine),
                        value_case))
            if pixels == "differ":
                theirs, mine = (nuke_renders[_key(name, value)],
                                ours[_key(name, value)])
                deviations[_key(name, value)] = (
                    None if isinstance(theirs, str) or isinstance(mine, str)
                    else (harness.pixel_differences(
                        _bound_case(value_case, plugin), theirs, mine),
                        value_case))
        keys = [_key(name, v) for v in [lo, hi] + values]
        if all(_same_render(case, side[_key(name, None)], side[k])
               for side in (nuke_renders, ours) for k in keys):
            independent.append(name)
        sides[name] = reference_sides(case, nuke_renders, name, values, lo,
                                      hi, integer)
    skipped += sorted(UNPROBED.get(plugin, {}))
    skipped += sorted(UNPROBED_PARAMS.get(plugin, {}))
    return rows, skipped, independent, deviations, sides, variant


# The plug-ins whose bounds pair the reference's NaN with our inf or -inf,
# where a NaN of ours fails even against the reference's NaN (harness
# "nan_ours_inf"): plug-in -> the reason.
BOUND_NAN_OURS_INF = {
    "net.sf.openfx.Log2Lin": "at a Gamma of 0, the reference's NaN where our "
                             "formula (at a gamma of 0.001) overflows to "
                             "+inf",
}


def _bound_case(case, plugin):
    """The case that compares a probe of plugin with its bound: as
    _same_render, and BOUND_NAN_OURS_INF."""
    return dict(case, relative="rgba", relative_tolerance=RELATIVE_TOLERANCE,
                finite_ours=True,
                nan_ours_inf=plugin in BOUND_NAN_OURS_INF)


def _bound_failure(key, deviation, bound):
    """Why a known probe is past its bound (KNOWN_RENDERS), or None.

    bound is ALL_DIFFER, or (outliers, outlier_tolerance): up to outliers
    pixels past the probe case's tolerance, each within outlier_tolerance
    (harness.compare's "outliers"); outliers 0 makes outlier_tolerance the
    tolerance of every pixel.
    """
    if deviation is None:
        return (None if bound == ALL_DIFFER else
                "%s: a side failed to render (only ALL_DIFFER allows it)"
                % key)
    pixels, case = deviation
    tolerance = case["tolerance"]
    past = sorted((d for d, _ in pixels if d > tolerance), reverse=True)
    measured = ("%d of %d pixels past %g, up to %.3g (all pixels: up to "
                "%.3g)" % (len(past), len(pixels), tolerance,
                           past[0] if past else 0.,
                           max((d for d, _ in pixels), default=0.)))
    if bound is None:
        return "%s: no bound (measured: %s)" % (key, measured)
    if bound == ALL_DIFFER:
        return (None if len(past) == len(pixels) else
                "%s: ALL_DIFFER, but %s" % (key, measured))
    outliers, outlier_tolerance = bound
    if outliers == 0:
        ok = all(math.isfinite(d) and d <= outlier_tolerance
                 for d, _ in pixels)
    else:
        ok = (len(past) <= outliers
              and all(math.isfinite(d) and d <= outlier_tolerance
                      for d in past))
    return None if ok else "%s: past its bound %r (measured: %s)" % (
        key, bound, measured)


def _closed_error(plugin, row, lows):
    """A row that the rule accepts: the reference fails to render a value
    beyond a closed bound, where our hard range clamps it to the bound."""
    name, value, theirs, ours = row[:4]
    if value is None or (theirs, ours) != ("error", "clamped"):
        return False
    side = "low" if value < lows[name] else "high"
    cls = rule_sides(plugin, name)[0 if side == "low" else 1]
    open_sides = OPEN_BOUNDS.get(plugin, {}).get(name, ("", ""))[0]
    return cls == "error" and open_sides not in (side, "both")


def _render_param(plugin):
    """The pytest parameter of a plug-in's render test, with its marks."""
    marks = [pytest.mark.nuke]
    if plugin in EXPECTED_RENDERS:
        marks.append(pytest.mark.xfail(strict=True, raises=AssertionError,
                                       reason=EXPECTED_RENDERS[plugin][0]))
    return pytest.param(plugin, id=harness.plugin_name(plugin), marks=marks)


# ScreenKeyer's compatibility mode (cases/ScreenKeyer.py): the reference
# side of its spatial probe cases renders its source at hostDemo's project
# aspect, so a probe that sets their size to 0 or below (no spatial
# processing) loses the reference's last column there, the documented
# difference of "ScreenKeyer PAR of the project": 32 pixels (one column), by
# up to 1. That build truncates the inside mask to 16 bits as the reference
# does, so the Inside Replace Colour probes match there.
if cases.MODULES["ScreenKeyer"].COMPAT:
    _SK_COLUMN = " ".join(
        "%s=%s" % (_p, _v)
        for _p in ("screenClipRollback", "screenDespotBlack",
                   "screenDespotWhite", "screenPreBlur", "screenSoftness")
        for _v in ("-1", "-573.44", "0", "default")) + " screenDilate=default"
    _sk = DOCUMENTED_RENDERS["net.sf.openfx.ScreenKeyer"]
    _SK_MATCHED = ("insideReplaceColor=-10", "insideReplaceColor=11")
    DOCUMENTED_RENDERS["net.sf.openfx.ScreenKeyer"] = (
        _sk[0] + "; in the compatibility mode, the Inside Replace Colour "
        "probes match, and the probes without spatial processing lose the "
        "reference's last column at the aspect of hostDemo's project",
        " ".join(_k for _k in _sk[1].split() if _k not in _SK_MATCHED)
        + " " + _SK_COLUMN,
        dict({_k: _b for _k, _b in _sk[2].items() if _k not in _SK_MATCHED},
             **{"*": (43, 1.1)}))
# RolloffContrast's compatibility mode (cases/RolloffContrast.py) renders
# the curve linear between 128 points per octave on [Range / 1024, Range], as
# the reference's renders are, and follows their rules beyond the sliders:
# the probes of Range, Soft Clip and of points above 1 match there. What is
# left: the reference's renders equal the exact curve at an x up to 1e-4
# lower (no rule found), which shows near the vertical tangents of a
# Contrast below 1 or negative (Contrast 0, -1 and -30, whose bounds also
# cover the shoulders of a negative Contrast, which that mode draws) and on
# the steep shoulders of Contrast 33, where that offset in x meets a slope
# of 33 (3 pixels, up to 1.1e-3); and, where x(t) turns back on the
# shoulders whose slope magnitudes are out of order, the two sides pick
# different points of the fold.
if cases.MODULES["RolloffContrast"].COMPAT:
    DOCUMENTED_RENDERS["net.sf.openfx.RolloffContrast"] = (
        "#318: in the compatibility mode, the reference's renders equal "
        "the exact curve at an x up to 1e-4 lower (no rule found), which "
        "shows near the vertical tangents of a Contrast below 1 or negative "
        "and on the steep shoulders of Contrast 33; where x(t) turns back "
        "on the shoulders whose control points are out of order, the two "
        "sides pick different points of the fold",
        "contrast=-1 contrast=-30 contrast=0 contrast=33 slopeMagHigh1=11 "
        "slopeMagHigh2=2 slopeMagLow1=2 slopeMagLow2=11",
        # measured with that build: pixels past 0.001, and the largest
        # deviation
        {"contrast=-1": (50, 0.01), "contrast=-30": (320, 0.15),
         "contrast=0": (22, 0.005), "contrast=33": (4, 0.0012),
         "slopeMagHigh1=11": (26, 0.42), "slopeMagHigh2=2": (38, 0.12),
         "slopeMagLow1=2": (20, 0.14), "slopeMagLow2=11": (75, 0.64)})
# Glint's compatibility mode (cases/Glint.py): its Length is in pixels along
# x, as the reference's, so the probe at the default Length differs only
# where the reference's renders match a filter read from a table (the rays of
# 50 pixels along x move off the pixel grid at this pixel aspect ratio, as in
# "Glint length 50"): measured 2026-12-20, 8 pixels past the probe tolerance,
# up to 0.0167.
if cases.MODULES["Glint"].COMPAT:
    _gl = DOCUMENTED_RENDERS["net.sf.openfx.Glint"]
    DOCUMENTED_RENDERS["net.sf.openfx.Glint"] = (
        _gl[0] + "; in the compatibility mode, the default Length differs "
        "only where the reference's renders match a filter read from a "
        "table (as \"Glint length 50\"), up to 0.0167 on 8 pixels",
        _gl[1], dict(_gl[2], **{"length=default": (9, 0.018)}))
# MatchGrade's CDL defaults are the identity (offset 0, power 1); the reference's fresh node has
# offset 1 and power 0 (MatchGrade-compat.md, section 2.1), so the probes at the default render
# another CDL; the compatibility build has the reference's defaults.
if not cases.MODULES["MatchGrade"].COMPAT:
    DOCUMENTED_RENDERS["net.sf.openfx.MatchGrade"] = (
        "#318: the CDL defaults of a fresh node are the identity, offset 0 and power 1, where the "
        "reference's are offset 1 and power 0 (MatchGrade-compat.md, section 2.1)",
        "offset=default power=default", {"offset=default": ALL_DIFFER, "power=default": ALL_DIFFER})
# GodRays' compatibility mode (cases/GodRays.py): the model of the
# reference's edges matches the Rotate probes and Scale 0.1; a Scale of
# -0.9 or 0 still differs (measured: 197 of 1024 pixels past the
# tolerance, up to 0.0134, and 12 pixels, up to 0.0054), and so does the
# Gamma probe at 0, which the model doesn't change.
if cases.MODULES["GodRays"].COMPAT:
    _gr = DOCUMENTED_RENDERS["net.sf.openfx.GodRays"]
    _GR_KEPT = ("gamma=0", "scale=-0.9", "scale=0")
    DOCUMENTED_RENDERS["net.sf.openfx.GodRays"] = (
        _gr[0] + "; in the compatibility mode, the Rotate probes and "
        "Scale 0.1 match, and Scale -0.9 and 0 differ by up to 0.0134 "
        "and 0.0054",
        " ".join(_GR_KEPT),
        dict({"gamma=0": _gr[2]["gamma=0"]},
             **{"scale=-0.9": (205, 0.014), "scale=0": (16, 0.0059)}))
# ZDefocusCImg's compatibility mode (cases/ZDefocusCImg.py): that build has
# the reference's Disc edge as fitted to its renders (ZDefocus-compat.md,
# section 2.1), so the probes that differed only by the Disc's edge match,
# except at an Aspect Ratio of 2, 3 or 17 (measured with that build: 115
# pixels by up to 0.0050, 85 by up to 0.0068 and 27 by up to 0.028). Above
# an Aspect Ratio of 1 the disc of that build still differs a little (the
# case "ZDefocus2 aspect 2" passes there only at its tolerance of 2e-3, and
# is a known difference in the default build; the probe at 0.5 matches),
# and at 17 the disc is about one pixel tall.
if cases.MODULES["ZDefocusCImg"].COMPAT:
    _zd = KNOWN_RENDERS["net.sf.cimg.CImgZDefocus"]
    _ZD_MATCHED = ("aspectRatio=0.5", "depthOfFocus=11", "focus=-1",
                   "focus=-10", "focus=2", "layerCurve=-1", "layerCurve=-50",
                   "size=-989")
    KNOWN_RENDERS["net.sf.cimg.CImgZDefocus"] = (
        _zd[0] + "; in the compatibility mode, the probes that differed only "
        "by the Disc's edge match, except at an Aspect Ratio of 2, 3 and 17 "
        "(115 pixels by up to 0.0050, 85 by up to 0.0068 and 27 by up to "
        "0.028), where the disc is wider than tall: above an Aspect Ratio of "
        "1 it still differs a little in that build (the case at 2 passes "
        "there only at its tolerance of 2e-3), and at 17 it is about one "
        "pixel tall",
        " ".join(_k for _k in _zd[1].split() if _k not in _ZD_MATCHED),
        dict({_k: _b for _k, _b in _zd[2].items() if _k not in _ZD_MATCHED},
             **{"aspectRatio=2": (117, 0.0052), "aspectRatio=3": (87, 0.0070),
                "aspectRatio=17": (29, 0.029)}))
EXPECTED_RENDERS = dict(KNOWN_RENDERS, **DOCUMENTED_RENDERS)


# The compared plug-ins without a probe case, because all their cases have
# a known difference or compare statistics, or whose probe case is not
# run yet (PROBE_CASE_SKIPPED): plug-in -> the reason. Only those of
# PROBE_CASE_SKIPPED are parametrized in test_renders_outside_slider (a
# skip with this reason); the others have nothing to render there, so a
# test of theirs would be a skip on every run.
NO_PROBE_CASE = {
    # Beyond both ends of each slider, a statistics case of cases/Grain.py
    # passes with the value on both sides: Size -3 ("sizes (10, 4), 1.5,
    # -3") and 300 ("red size (300, 3), lag 100"), Irregularity -0.5
    # ("irregularity -0.5") and 1.5, 2 ("irregularities 0.3, 1, 1.5",
    # "irregularity 2"), Intensity -0.4 ("intensity -0.4") and 2
    # ("intensities 0.2, 1, 2"), Black -0.05 and 1.5 ("black -0.05, 1.5,
    # 0.1"), Minimum -0.05 ("minimum -0.05, black 0.1") and 0.09 ("minimum
    # 0.09, 0.08, 0.07"). Controls with our side clamped to the slider or
    # reset to the default fail (measured) for Size -3 reset, Size 300
    # clamped, and Irregularity -0.5, Black -0.05 and 1.5 and Minimum -0.05
    # clamped and reset; for the other sides, a clamp or a reset would
    # change the compared statistics (no grain, or another amplitude or
    # plane). Seed has no slider.
    # Amount beyond both ends of its slider (-0.2, 2) and Seed beyond it (-3
    # to 12) pass as statistics cases of cases/Dither.py, and so does Mix 1.5
    # with ours clamped to 1.
    cases.ofx_id("Dither"):
        "Dither's cases compare noise statistics, not pixels (the hash "
        "differs), and its statistics cases beyond the sliders pass "
        "(cases/Dither.py)",
    cases.ofx_id("GrainPlugin"):
        "Grain's cases compare grain statistics, not pixels (the noise's "
        "hash differs), and its statistics cases beyond both ends of each "
        "slider pass, so its hard ranges stay unbounded (cases/Grain.py)",
}


# The plug-ins that have a probe case but are skipped through NO_PROBE_CASE
# all the same, until their probes are recorded: plug-in -> the issue.
PROBE_CASE_SKIPPED = {}


@pytest.mark.parametrize("plugin", [
    _render_param(p) for p in order.COMPARED
    if p in PROBE_CASES])
def test_renders_outside_slider(plugin, renderer):
    """Inside the slider and outside, each probe renders as in Nuke (see
    above).

    Only the render checks raise AssertionError (the xfail of a
    KNOWN_RENDERS or DOCUMENTED_RENDERS difference); the other checks fail
    with pytest.fail.
    """
    if plugin in NO_PROBE_CASE:  # PROBE_CASE_SKIPPED: not recorded yet
        pytest.skip("probe case not run: %s" % NO_PROBE_CASE[plugin])
    params, knobs = ranges(renderer, plugin)
    rows, skipped, independent, deviations, sides, variant = (
        render_findings(plugin, params, knobs, renderer.probes,
                        renderer.ofx_probe))
    _record(renderer, "renders", plugin, {"rows": rows, "skipped": skipped,
                                          "independent": independent,
                                          "sides": sides})
    # the checks that fail with pytest.fail, reported together
    problems = []
    # the reference's classes must be those that the hard-range rule was
    # applied with (REFERENCE_SIDES)
    table = REFERENCE_SIDES.get(plugin, {})
    changed = ["%s: recorded %s, now %s" % (
        name, "/".join(table.get(name, ("used", "used"))), "/".join(cs))
        for name, cs in sorted(sides.items())
        if cs != table.get(name, ("used", "used"))]
    changed += ["%s: recorded, not probed" % name
                for name in sorted(set(table) - set(sides))]
    if changed:
        problems.append("the reference's classes outside the slider are not "
                        "those of REFERENCE_SIDES (low/high):\n  "
                        + "\n  ".join(changed))
    if plugin in PROBE_VARIANTS:
        # the second comparison (#700): every probe within its bound
        label, _, bound, bounds, _ = PROBE_VARIANTS[plugin]
        past = [_bound_failure(k, variant[k], bounds.get(k, bound))
                for k in sorted(variant)]
        past = [p for p in past if p]
        if past:
            problems.append("probes with %s past their bounds "
                            "(PROBE_VARIANTS):\n  %s"
                            % (label, "\n  ".join(past)))
    lows = {p["name"]: k["min"] for p, k in probed(plugin, params, knobs)}
    failed = [r for r in rows if (r[2] != r[3] or r[4] == "differ")
              and not _closed_error(plugin, r, lows)]
    names = sorted(_key(r[0], r[1]) for r in failed)
    known = EXPECTED_RENDERS.get(plugin, (None, None))[1]
    if failed and known and names != sorted(known.split()):
        problems.append("the probes that render differently are not the "
                        "known ones (KNOWN_RENDERS or DOCUMENTED_RENDERS)"
                        "\n  known: %s\n  now:   %s"
                        % (known, " ".join(names)))
    if known:
        # the bound twin of each known probe (G41): a known difference that
        # grows fails, not only an unknown one
        bounds = EXPECTED_RENDERS[plugin][2]
        past = [_bound_failure(k, deviations[k],
                               bounds.get(k, bounds.get("*")))
                for k in sorted(deviations)]
        past = [p for p in past if p]
        if past:
            problems.append("known probes past their bounds (KNOWN_RENDERS "
                            "or DOCUMENTED_RENDERS):\n  "
                            + "\n  ".join(past))
    if problems:
        pytest.fail("\n".join(problems))
    assert not failed, "renders outside the slider differ from %s:\n%s" % (
        order.PLUGINS[plugin][0], "\n".join(
            "  %s: Nuke %s, ours %s, pixels %s"
            % ((_key(r[0], r[1]),) + r[2:]) for r in failed))
