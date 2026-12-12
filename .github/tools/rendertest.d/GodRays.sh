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
    "GodRays v1 gamma 2|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.3005,0.3282,0.3538,0.3786||-m 1 -i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2"
    "GodRays black outside off|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2705,0.2705,0.2705,0.2705||-i Source=checker:32 center=360,288 scale=0.5,0.5 black_outside=0 --window -32,200,32,264"
    "GodRays black outside on|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.0213,0.0213,0.0213,0.0213||-i Source=checker:32 center=360,288 scale=0.5,0.5 black_outside=1 --window -32,200,32,264"
    "GodRays v1 gamma 300|net.sf.openfx.GodRays|filter|float|range=1,11+mean=10.94,10.94,10.94,10.94||-m 1 -i Source=solid:1,1,1,1 scale=0.7,0.7 fromColor=11,11,11,11 toColor=1,1,1,1 gamma=300,300,300,300 --frames 0"
    "GodRays v1 gamma 2000 underflow|net.sf.openfx.GodRays|filter|float|range=0.498,0.5||-m 1 -i Source=solid:1,1,1,1 scale=0.7,0.7 fromColor=0.5,0.5,0.5,0.5 toColor=0.1,0.1,0.1,0.1 gamma=2000,2000,2000,2000 --frames 0"
    "GodRays steps 0 From Color|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,0.5 steps=0 fromColor=2,2,2,2 black_outside=0 --frames 0"
    "GodRays steps -1 From Color|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,0.5 steps=-1 fromColor=2,2,2,2 black_outside=0 --frames 0"
    "GodRays v1 steps 0 identity|net.sf.openfx.GodRays|filter|float|identity+mean=0.5,0.5,0.5,0.5||-m 1 -i Source=solid:0.5,0.5,0.5,0.5 steps=0 fromColor=2,2,2,2 --frames 0"
    "GodRays identity transform colors|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=0.2548,0.2962,0.3321,0.3646||-i Source=solid:0.5,0.5,0.5,0.5 scale=1,1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2 black_outside=0 --frames 0"
    "GodRays identity transform colors 1|net.sf.openfx.GodRays|filter|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=solid:0.5,0.5,0.5,0.5 scale=1,1 --frames 0"
    "GodRays box scale 0.25 checker|net.sf.openfx.GodRays|filter|float|range=0.24,0.76+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=0.25,0.25 steps=1 filter=1 --frames 0 --window 300,250,340,290"
    "GodRays impulse scale 0.25 checker|net.sf.openfx.GodRays|filter|float|range=0,0.5+mean=0.25,0.25,0.25,0.25||-i Source=checker:1 center=360,288 scale=0.25,0.25 steps=1 filter=0 --frames 0 --window 300,250,340,290"
    "GodRays box scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.292893,0.292893,0.292893,0.292893||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=1 --frames 0 --window 361,289,362,290"
    "GodRays bilinear scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.278544,0.278544,0.278544,0.278544||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=2 --frames 0 --window 361,289,362,290"
    "GodRays impulse scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=0 --frames 0 --window 361,289,362,290"
    "GodRays box scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.267767,0.267767,0.267767,0.267767||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=1 --frames 0 --window 361,289,362,290"
    "GodRays bilinear scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.256702,0.256702,0.256702,0.256702||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=2 --frames 0 --window 361,289,362,290"
    "GodRays impulse scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=0 --frames 0 --window 361,289,362,290"
    "GodRays bilinear scale 2 invert checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.256702,0.256702,0.256702,0.256702||-i Source=checker:1 center=360,288 scale=2,2 invert=1 steps=1 filter=2 --frames 0 --window 361,289,362,290"
    "GodRays v1 scale -1 flips|net.sf.openfx.GodRays|filter|float|notidentity+nonconst+mean=0.1142,0.1142,0.1142,0.1142||-m 1 -i Source=ramp center=200,150 scale=-1,-1 black_outside=1 --frames 0"
    "GodRays scale -1 colors|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2548,0.2962,0.3321,0.3646||-i Source=solid:0.5,0.5,0.5,0.5 scale=-1,-1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2 black_outside=0 --frames 0"
    "GodRays scale -0.5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.2763953,0.2763953,0.2763953,0.2763953||-i Source=ramp center=200,150 scale=-0.5,-0.5 --frames 0"
    "GodRays scale 0.5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.2763953,0.2763953,0.2763953,0.2763953||-i Source=ramp center=200,150 scale=0.5,0.5 --frames 0"
    "GodRays v1 scale 0|net.sf.openfx.GodRays|filter|float|mean=0.641,0.641,0.641,0.641||-m 1 -i Source=ramp center=200,150 scale=0,0 --window 280,200,312,232 black_outside=0"
    "GodRays scale 0|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=0,0 --frames 0"
    "GodRays scale 1e-5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=1e-5,1e-5 --frames 0"
    "GodRays scale -1e-6|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=-1e-6,-1e-6 --frames 0"
    "GodRays v1 scale 0 Y|net.sf.openfx.GodRays|filter|float|mean=0.578,0.578,0.578,1||-m 1 -i Source=file:vramp.pfm center=200,150 scale=5,0 --window 280,200,312,232 black_outside=0"
    "GodRays v1 scale 0 uniform|net.sf.openfx.GodRays|filter|float|mean=0.578,0.578,0.578,1||-m 1 -i Source=file:vramp.pfm center=200,150 uniform=1 scale=0,5 --window 280,200,312,232 black_outside=0"

    # #271: the channel selectors of TransformMasked, GodRays and Dissolve leave the other channels as in the
    # source (input 0 for Dissolve): alpha stays 1 (TransformMasked: 0.74 of the project is covered), 0.5 (GodRays,
    # 0.365 with A), and 1 (Dissolve 0.5 and 1 of an opaque input 0 and a transparent input 1). ColorLookup and
    # HueCorrect need parametric parameters, which hostDemo has only with --parametric, which smoketest and
    # rendertest do not pass yet (#569; smoketest.sh SKIP): tests/nuke only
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
)
