# shellcheck shell=bash
# The renders of GodRays, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Hosts without normalised defaults (OFX 1.1 hosts such as VEGAS, and DaVinci Resolve; hostDemo
    # --no-normalised-defaults): the default center (0.5, 0.5) is moved to the middle of the 768x576
    # (canonical) project, not left at the bottom left corner, and Center Changed stays off (issue #66,
    # SupportExt ofxsTransformDenormaliseDefaults). hostDemo sends no instanceChanged from
    # createInstance, so the Center Changed restore is not exercised here. A host with normalised
    # defaults gives the same center. A center set by the user stays (hostDemo sets it after
    # createInstance, as a user edit, so Center Changed is on).
    "GodRays center, no normalised defaults|net.sf.openfx.GodRays|filter|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 --frames 0 --no-normalised-defaults"
    "GodRays center set, no normalised defaults|net.sf.openfx.GodRays|filter|float|value:center=100,50+value:transformCenterChanged=1||-i Source=checker:32 center=100,50 --frames 0 --no-normalised-defaults"

    # GodRays with gamma 0 computed pow(x, 1/0) of x = 1 up to rounding: the colors were 1 (or
    # infinite). Version 1 interpolates them geometrically from fromColor to toColor (its Gamma is a power
    # mean of the two colors, the geometric mean at 0); version 2 takes the limit as Gamma tends to 0, a
    # geometric decrease from fromColor to toColor with a floor of 0, as a negative Gamma does (the tests/nuke
    # reference draws every color 1 there, a defect not copied)
    "GodRays v1 gamma 0|net.sf.openfx.GodRays|filter|float|mean=0.209,0.264,0.310,0.351||-m 1 -i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.5 gamma=0,0,0,0"

    # version 2, Gamma 0: the floor is 0, so an alpha To Color of 0.01, below Gamma 2's floor of 0.0316, is
    # reached geometrically (Gamma 2 would floor it); red to blue, above every floor, are the colors of Gamma 2
    # ("GodRays scale -1 colors": 0.2548, 0.2962, 0.3321)
    "GodRays gamma 0|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2548,0.2962,0.3321,0.1154||-i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.01 gamma=0,0,0,0 black_outside=0"
    "GodRays gamma 2 floor|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2548,0.2962,0.3321,0.1479||-i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.01 gamma=2,2,2,2 black_outside=0"

    # version 1 keeps the colors of Natron 2.5 with a Gamma other than 1 (the power mean of fromColor and
    # toColor): the same render as before
    "GodRays v1 gamma 2|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.3005,0.3282,0.3538,0.3786||-m 1 -i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2"

    # version 2 with Black Outside off: the edge pixels of the source repeat beyond it, under the window
    # across the left edge of the source
    "GodRays black outside off|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2705,0.2705,0.2705,0.2705||-i Source=checker:32 center=360,288 scale=0.5,0.5 black_outside=0 --window -32,200,32,264"
    "GodRays black outside on|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.0213,0.0213,0.0213,0.0213||-i Source=checker:32 center=360,288 scale=0.5,0.5 black_outside=1 --window -32,200,32,264"

    # GodRays 1 colors with a power that overflows (From Color 11, Gamma 300: 11^300 is beyond DBL_MAX) rendered
    # inf; they are the same power mean, computed relative to the larger color
    "GodRays v1 gamma 300|net.sf.openfx.GodRays|filter|float|range=1,11+mean=10.94,10.94,10.94,10.94||-m 1 -i Source=solid:1,1,1,1 scale=0.7,0.7 fromColor=11,11,11,11 toColor=1,1,1,1 gamma=300,300,300,300 --frames 0"

    # ... and with powers that underflow (From 0.5, To 0.1, Gamma 2000: both powers are 0): 2.5.0 rendered them
    # black; the power mean is 0.5 alpha^(1/2000), at least 0.4989 (alpha at least about 0.013)
    "GodRays v1 gamma 2000 underflow|net.sf.openfx.GodRays|filter|float|range=0.498,0.5||-m 1 -i Source=solid:1,1,1,1 scale=0.7,0.7 fromColor=0.5,0.5,0.5,0.5 toColor=0.1,0.1,0.1,0.1 gamma=2000,2000,2000,2000 --frames 0"

    # GodRays 2 with a Steps of 0 or less (one image, the source) or an identity transform (every image is the
    # source) renders the source times the mean color of its images (with Max, the largest): From Color alone at
    # Steps 0 (0.5 x 2), and 0.5 times the mean of c^(k/32), k < 32, for the identity (as "GodRays channels RGB").
    # Version 1 passes the source through at Steps 0.
    "GodRays steps 0 From Color|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,0.5 steps=0 fromColor=2,2,2,2 black_outside=0 --frames 0"
    "GodRays steps -1 From Color|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,0.5 steps=-1 fromColor=2,2,2,2 black_outside=0 --frames 0"
    "GodRays v1 steps 0 identity|net.sf.openfx.GodRays|filter|float|identity+mean=0.5,0.5,0.5,0.5||-m 1 -i Source=solid:0.5,0.5,0.5,0.5 steps=0 fromColor=2,2,2,2 --frames 0"
    "GodRays identity transform colors|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=0.2548,0.2962,0.3321,0.3646||-i Source=solid:0.5,0.5,0.5,0.5 scale=1,1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2 black_outside=0 --frames 0"
    "GodRays identity transform colors 1|net.sf.openfx.GodRays|filter|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=solid:0.5,0.5,0.5,0.5 scale=1,1 --frames 0"

    # GodRays 2 Box where a pass scales down (Scale 0.25 on a one-pixel checker, Steps 1: the mean of the
    # source and of a copy): the footprint average, 0.5 in the copy, so 0.25 to 0.75; Impulse, the nearest pixel,
    # gives 0 to 0.5 there
    "GodRays box scale 0.25 checker|net.sf.openfx.GodRays|filter|float|range=0.24,0.76+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=0.25,0.25 steps=1 filter=1 --frames 0 --window 300,250,340,290"
    "GodRays impulse scale 0.25 checker|net.sf.openfx.GodRays|filter|float|range=0,0.5+mean=0.25,0.25,0.25,0.25||-i Source=checker:1 center=360,288 scale=0.25,0.25 steps=1 filter=0 --frames 0 --window 300,250,340,290"

    # Box weights each pixel by how much of the footprint covers it, at the exact width (not widened to one pixel), so
    # that it differs from Bilinear and Impulse. Steps 1 averages the source with one copy scaled by sqrt(Scale) about
    # the center (pixel 337.5, 288 at the PAR 768/720); at the output pixel (361, 289), the source is 0. Magnified
    # (Scale 2): the copy samples (354.4706, 289.0607) with a footprint of 1/sqrt(2): Box covers pixel 354 on x, and
    # rows 288 and 289 by 0.2929 and 0.4142, so 0.5 x 0.5858 = 0.292893 (Bilinear: 0.278544; Impulse: pixel (354, 289),
    # 0.5). Scaled down (Scale 0.5): a footprint of sqrt(2), at (371.4411, 290.1213): Box 0.267767, Bilinear (its tent
    # widened to sqrt(2)) 0.256702, Impulse 0.5.
    "GodRays box scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.292893,0.292893,0.292893,0.292893||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=1 --frames 0 --window 361,289,362,290"
    "GodRays bilinear scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.278544,0.278544,0.278544,0.278544||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=2 --frames 0 --window 361,289,362,290"
    "GodRays impulse scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=0 --frames 0 --window 361,289,362,290"
    "GodRays box scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.267767,0.267767,0.267767,0.267767||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=1 --frames 0 --window 361,289,362,290"
    "GodRays bilinear scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.256702,0.256702,0.256702,0.256702||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=2 --frames 0 --window 361,289,362,290"
    "GodRays impulse scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=0 --frames 0 --window 361,289,362,290"

    # GodRays 2 with Invert: each pass's copy is transformed by the inverse transform, so Scale 2 inverted renders as
    # Scale 0.5 (the bilinear case above: 0.256702; not inverted, Scale 2 gives 0.278544)
    "GodRays bilinear scale 2 invert checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.256702,0.256702,0.256702,0.256702||-i Source=checker:1 center=360,288 scale=2,2 invert=1 steps=1 filter=2 --frames 0 --window 361,289,362,290"

    # GodRays 1 with a negative Scale flips the rays through the light (the scale goes linearly from 1 through 0
    # to -1): not an identity (its absolute value, 1, would be)
    "GodRays v1 scale -1 flips|net.sf.openfx.GodRays|filter|float|notidentity+nonconst+mean=0.1142,0.1142,0.1142,0.1142||-m 1 -i Source=ramp center=200,150 scale=-1,-1 black_outside=1 --frames 0"

    # GodRays 2 takes the absolute value of a negative Scale: Scale -1 is the identity transform, so the output
    # is the source times the mean color, on a solid 0.5: 0.5 times the mean of c^(k/32), k < 32 (0.2548,
    # 0.2962, 0.3321, 0.3646 for c = 0.2 ... 0.5, as "GodRays channels RGB"); Gamma 2 leaves them unchanged,
    # where version 1's power mean differs; and Scale -0.5 renders as 0.5 on the ramp
    "GodRays scale -1 colors|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2548,0.2962,0.3321,0.3646||-i Source=solid:0.5,0.5,0.5,0.5 scale=-1,-1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2 black_outside=0 --frames 0"
    "GodRays scale -0.5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.2763953,0.2763953,0.2763953,0.2763953||-i Source=ramp center=200,150 scale=-0.5,-0.5 --frames 0"
    "GodRays scale 0.5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.2763953,0.2763953,0.2763953,0.2763953||-i Source=ramp center=200,150 scale=0.5,0.5 --frames 0"

    # GodRays with scale 0 clamped it to 1e-4 and interpolated it geometrically (scales down to 1.3e-4,
    # each supersampled over up to 81x81 pixels per output pixel: minutes per frame, Natron#1005, and a
    # mean of 0.926 here, mostly the edge of the ramp). It is now interpolated linearly from 1 to 0, like
    # a negative scale: the mean of ramp(center + (p - center) * 32 / k) over k = 1..32 is 0.641. Version 1
    # only (version 2 renders a Scale below 1e-5 as 1e-5, geometrically), whose tiles give the window
    "GodRays v1 scale 0|net.sf.openfx.GodRays|filter|float|mean=0.641,0.641,0.641,0.641||-m 1 -i Source=ramp center=200,150 scale=0,0 --window 280,200,312,232 black_outside=0"

    # Version 2 renders Scale 0 as 1e-5, interpolated geometrically like any other Scale (image k of the 32 is at
    # the scale 1e-5^(k/32)): the same render as Scale 1e-5, and as -1e-6 (its absolute value, below the floor).
    # With Black Outside, the copies that shrink towards the center are black around it: a mean of 0.0304553
    "GodRays scale 0|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=0,0 --frames 0"
    "GodRays scale 1e-5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=1e-5,1e-5 --frames 0"
    "GodRays scale -1e-6|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=-1e-6,-1e-6 --frames 0"

    # The same on the Y axis, with a vertical ramp (any X scale gives the same result): scale 0 on Y
    # only, and with uniform scaling (Y takes the X scale). The mean of
    # vramp(center + (p - center) * 32 / k) over k = 1..32 is 0.578 (the old code gave 0.907)
    "GodRays v1 scale 0 Y|net.sf.openfx.GodRays|filter|float|mean=0.578,0.578,0.578,1||-m 1 -i Source=file:vramp.pfm center=200,150 scale=5,0 --window 280,200,312,232 black_outside=0"
    "GodRays v1 scale 0 uniform|net.sf.openfx.GodRays|filter|float|mean=0.578,0.578,0.578,1||-m 1 -i Source=file:vramp.pfm center=200,150 uniform=1 scale=0,5 --window 280,200,312,232 black_outside=0"

    # #271: the channel selectors of TransformMasked, GodRays and Dissolve leave the other channels as in the
    # source (input 0 for Dissolve): alpha stays 1 (TransformMasked: 0.74 of the project is covered), 0.5 (GodRays,
    # 0.365 with A), and 1 (Dissolve 0.5 and 1 of an opaque input 0 and a transparent input 1). The channel
    # selectors of ColorLookup and HueCorrect (parametric parameters: hostDemo --parametric) are checked in
    # tests/nuke only
    "GodRays v1 channels RGB|net.sf.openfx.GodRays|filter|float|mean=0.2548,0.2962,0.3321,0.5+tol=0.001||-m 1 -i Source=solid:0.5,0.5,0.5,0.5 scale=0.7,0.7 toColor=0.2,0.3,0.4,0.5 NatronOfxParamProcessA=0 --frames 0"
    "GodRays channels RGB|net.sf.openfx.GodRays|filter|float|mean=0.2548,0.2962,0.3321,0.5+tol=0.001||-i Source=solid:0.5,0.5,0.5,0.5 scale=0.7,0.7 toColor=0.2,0.3,0.4,0.5 NatronOfxParamProcessA=0 --frames 0 black_outside=0"

    # #539: hostDemo --transform-edges=N folds the edge handling of an upstream transform into the Source
    # clip (1 Black Outside, 2 Extend Edges, 0 none). GodRays, STMap, IDistort and LensDistortion follow it,
    # over their own Black Outside: 1 renders as Black Outside on, 2 as off, 0 keeps their setting. Full
    # frames, where the edges show. On such a host, LensDistortion's RoD always has the 1-pixel margin of
    # Black Outside (the fold is only known from the fetched image, after the RoD), which the folded value
    # fills: with 2, the edge pixels repeat there (0.4343, where Black Outside off on another host gives 0.4365).
    # GodRays 2 renders tiles: these means are over the project.
    "GodRays folded Black Outside, own Black Outside off|net.sf.openfx.GodRays|general|float|tol=0.001+mean=0.2764,0.2764,0.2764,0.2764||-i Source=checker:32 -i Mask=none scale=0.5,0.5 black_outside=0 --transform-edges=1 --frames 0"
    "GodRays folded Extend Edges, own Black Outside on|net.sf.openfx.GodRays|general|float|tol=0.001+mean=0.5,0.5,0.5,0.5||-i Source=checker:32 -i Mask=none scale=0.5,0.5 black_outside=1 --transform-edges=2 --frames 0"
    "GodRays folded none, own Black Outside on|net.sf.openfx.GodRays|general|float|tol=0.001+mean=0.2764,0.2764,0.2764,0.2764||-i Source=checker:32 -i Mask=none scale=0.5,0.5 black_outside=1 --transform-edges=0 --frames 0"

    # Clamp (#571): in the current version it sets the negative values to 0 and keeps the overshoot of Rifman
    # above 1 (max 1.3829); Deringing limits it to the range of the nearby source values; the obsolete version
    # 1 keeps the Clamp of Natron 2.5.0, which also limits it (max 1)
    "GodRays clamp keeps the overshoot|net.sf.openfx.GodRays|filter|float|range=0,1.5+tol=1e-3+max=1.3829,1.3829,1.3829,1.3829||-i Source=checker:3 scale=0.7,0.7 filter=Rifman clamp=1 --frames 0"
    "GodRays deringing|net.sf.openfx.GodRays|filter|float|range=0,1.0001||-i Source=checker:3 scale=0.7,0.7 filter=Rifman clamp=0 deringing=1 --frames 0"
    "GodRays 1 clamp|net.sf.openfx.GodRays|filter|float|range=0,1.0001||-m 1 -i Source=checker:3 scale=0.7,0.7 filter=Rifman clamp=1 --frames 0"
    # Clamp at the identity (no transform): the source passes through with its negative values set to 0, without
    # the filter's blur (Mitchell would give 17/18 or 1/18 next to a checker edge)
    "GodRays identity, clamp|net.sf.openfx.GodRays|filter|float|tol=1e-6+mean=0,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 filter=Mitchell clamp=1 --frames 0"
    "GodRays identity, clamp, no blur|net.sf.openfx.GodRays|filter|float|notidentity+tol=1e-6+mean=1,1,1,1||-i Source=checker:16 filter=Mitchell clamp=1 --frames 0 --window 15,20,16,21"
    # #557: a mask of 1.5 renders as a mask of 1 (the weight mask x Mix is clamped to [0, 1]), -0.5 as the source
    "GodRays mask 1 (reference)|net.sf.openfx.GodRays|filter|float|mean=0.361,0.361,0.361,0.361||-i Source=checker:16 -i Mask=solid:1,1,1,1 scale=0.7,0.7 --frames 0"
    "GodRays mask 1.5|net.sf.openfx.GodRays|filter|float|mean=0.361,0.361,0.361,0.361||-i Source=checker:16 -i Mask=solid:1.5,1.5,1.5,1.5 scale=0.7,0.7 --frames 0"
    "GodRays mask -0.5|net.sf.openfx.GodRays|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=checker:16 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 scale=0.7,0.7 --frames 0"
    "GodRays 1 gamma 0, mask 1.5|net.sf.openfx.GodRays|filter|float|mean=0.0635,0.146,0.215,0.2765||-m 1 -i Source=checker:16 -i Mask=solid:1.5,1.5,1.5,1.5 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.5 gamma=0,0,0,0"
)
# The GPU render of GodRays 2 (GodRaysKernels.h). With RENDERTEST_GPU=opencl, metal or cuda, rendertest.sh renders
# each float render of this list again on the GPU and compares it with the CPU render: each sample within a relative 1e-5
# (absolute floor 1e-6), with the same NaN and infinity class. These cases cover what the GPU renders: each filter with
# a rotation and a scale of mergea.pfm's colours from -1 to 3 and alphas from -0.5 to 1.5; Deringing, Clamp, Max, Black
# Outside off and Invert; a sampling along the columns (a rotation by about 90 degrees per pass); a source smaller than
# the window; a pixel aspect ratio of 2, render scales and a field; a mask, its Invert and Fringe, Mix and the channels;
# RGB and Alpha images; NaN and infinite samples (unnan.pfm's red is NaN and +inf on its left columns), also with taps
# on the zeros of the filters. Version 1 renders on the CPU: its GPU render is a CPU one, which compares equal.
_a="-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=125,116 scale=0.6,0.7 rotate=25 toColor=0.2,0.5,1.5,0.8"
for _f in Impulse Box Bilinear Cubic Keys Simon Rifman Mitchell Parzen Notch; do
    tests+=("GodRays GPU $_f|net.sf.openfx.GodRays|filter|float|nonconst||$_a filter=$_f --frames 0")
done
_m="-i Mask=file:cmmask.pfm+cmmask.alpha.pfm@80,90"
tests+=(
    "GodRays GPU deringing|net.sf.openfx.GodRays|filter|float|nonconst||$_a filter=Rifman deringing=1 --frames 0"
    "GodRays GPU deringing black outside 0 max|net.sf.openfx.GodRays|filter|float|nonconst||$_a filter=Keys deringing=1 black_outside=0 max=1 --frames 0"
    "GodRays GPU clamp invert|net.sf.openfx.GodRays|filter|float|nonconst||$_a filter=Rifman clamp=1 invert=1 --frames 0"
    "GodRays GPU rotate 170 skew|net.sf.openfx.GodRays|filter|float|nonconst||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=125,116 scale=1.4,0.8 rotate=170 skewX=0.4 steps=3 --frames 0"
    "GodRays GPU small source, black outside 0|net.sf.openfx.GodRays|filter|float|nonconst||$_a black_outside=0 gamma=20,1,1,1 --frames 0 --window 0,0,300,250"
    "GodRays GPU PAR 2|net.sf.openfx.GodRays|filter|float|nonconst||$_a --par=2 --frames 0"
    "GodRays GPU scale 0.5|net.sf.openfx.GodRays|filter|float|nonconst||-i Source=checker:5 scale=0.6,0.7 rotate=25 --scale 0.5 --frames 0"
    "GodRays GPU scale 0.5,0.25|net.sf.openfx.GodRays|filter|float|nonconst||-i Source=checker:5 scale=0.6,0.7 rotate=25 filter=Box --scale 0.5,0.25 --frames 0"
    "GodRays GPU field|net.sf.openfx.GodRays|filter|float|nonconst||$_a --field-order Source=lower --field-to-render lower --frames 0"
    "GodRays GPU steps 0|net.sf.openfx.GodRays|filter|float|nonconst||$_a steps=0 --frames 0"
    "GodRays GPU steps 12|net.sf.openfx.GodRays|filter|float|nonconst||$_a steps=12 --frames 0"
    "GodRays GPU mask mix 0.5|net.sf.openfx.GodRays|general|float|nonconst||$_a $_m mix=0.5 --frames 0"
    "GodRays GPU mask invert fringe, no alpha|net.sf.openfx.GodRays|general|float|nonconst||$_a $_m maskInvert=1 maskFringe=1 NatronOfxParamProcessA=0 --frames 0"
    "GodRays GPU RGB|net.sf.openfx.GodRays|filter|float|nonconst+comps=RGB||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100#rgb center=125,116 scale=0.6,0.7 rotate=25 --frames 0"
    "GodRays GPU Alpha|net.sf.openfx.GodRays|filter|float|nonconst+comps=Alpha||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100#alpha center=125,116 scale=0.6,0.7 rotate=25 --frames 0"
    # a Center at a pixel's centre: taps fall on the zeros of the filters, and rounding must not decide whether they are
    # read (kGodRaysMinWeight)
    "GodRays GPU centered on a pixel, Rifman deringing|net.sf.openfx.GodRays|filter|float|nonconst||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=130.5,120.5 scale=0.5,0.5 filter=Rifman deringing=1 --frames 0"
    "GodRays GPU centered on a pixel, Keys deringing|net.sf.openfx.GodRays|filter|float|nonconst||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=130.5,120.5 scale=0.7,0.7 filter=Keys deringing=1 --frames 0"
    "GodRays GPU centered on a pixel, NaN and infinities Simon|net.sf.openfx.GodRays|filter|float|notidentity||--nonfinite-inputs -i Source=file:unnan.pfm center=34.5,24.5 scale=0.7,0.7 rotate=90 filter=Simon --frames 0"
    "GodRays GPU centered on a pixel, NaN and infinities Keys|net.sf.openfx.GodRays|filter|float|notidentity||--nonfinite-inputs -i Source=file:unnan.pfm center=20.5,10.5 scale=0.7,0.7 rotate=90 filter=Keys --frames 0"
    # the cost cap (kGodRaysGPUMaxPixelTaps): a filter 44 pixels wide renders on the GPU, one of 64 on the CPU, which a GPU
    # render retries
    "GodRays GPU under the cost cap|net.sf.openfx.GodRays|filter|float|nonconst||$_a --window 110,105,140,125 black_outside=0 steps=1 filter=Mitchell deringing=1 scale=0.000516529,0.000516529 --frames 0"
    "GodRays GPU over the cost cap|net.sf.openfx.GodRays|filter|float|nonconst||$_a --window 110,105,140,125 black_outside=0 steps=1 filter=Mitchell deringing=1 scale=0,0 --frames 0"
    "GodRays GPU NaN and infinities|net.sf.openfx.GodRays|filter|float|notidentity||--nonfinite-inputs -i Source=file:unnan.pfm center=34,24 scale=0.7,0.7 rotate=10 --frames 0"
    "GodRays GPU NaN and infinities Rifman deringing max|net.sf.openfx.GodRays|filter|float|notidentity||--nonfinite-inputs -i Source=file:unnan.pfm center=34,24 scale=0.7,0.7 rotate=10 filter=Rifman deringing=1 max=1 --frames 0"
)
unset _a _f _m

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "GodRays GPU keyed|net.sf.openfx.GodRays|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 -s center@0=125,116 -s center@4=145,126 -s scale@0=0.9,0.9 -s scale@4=0.5,0.7 -s rotate@0=5 -s rotate@4=40 --window 105,103,145,129 --frames 3,0,1"
)
