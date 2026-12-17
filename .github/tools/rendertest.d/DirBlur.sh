# shellcheck shell=bash
# The renders of DirBlur, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # DirBlur: tiles of each type (Linear near the edge, which it repeats; Radial in the corner, black
    # outside; Zoom with a holdout), at render scale 1 and 0.5; on a white solid, Pixel Offset 1 makes the
    # first of the 5 samples of each pixel black: 0.8, alpha kept (A is off by default); with Mix 0.5 or a
    # mask of 0.5, 0.9. The default centre and target are (320, 240) and (480, 240) in pixels: x times the
    # PAR 768/720 of the project (341.33 and 512), with or without normalised defaults.
    "DirBlur defaults tile|net.sf.openfx.DirBlur|filter|*|nonconst+tile||-i Source=checker:4 --frames 0 --window 300,200,420,300"
    "DirBlur Linear edge tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=20 angle=30 pixelAspect=0.5 --frames 0 --window 0,0,100,80"
    "DirBlur Linear target tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 type=Linear useTarget=1 center=100,100 target=300,500 length=12 samples=2 --frames 0 --window 200,200,300,280"
    "DirBlur Radial corner tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 type=Radial length=10 quality=2 --frames 0 --window 600,450,720,576"
    "DirBlur Zoom holdout tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=file:dirblurho.pfm holdout=R center=68,48 length=30 --frames 0 --window 70,30,110,70"
    "DirBlur Linear edge tile scale 0.5|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=20 angle=30 --scale 0.5 --frames 0 --window 0,0,50,40"
    "DirBlur Radial corner tile scale 0.5|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 type=Radial length=10 center=300,200 --scale 0.5 --frames 0 --window 300,225,360,288"
    "DirBlur Zoom tile scale 0.5|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 length=30 center=100,80 --scale 0.5 --frames 0 --window 150,100,210,150"
    "DirBlur pixel offset|net.sf.openfx.DirBlur|filter|*|mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 pixelOffset=1 --frames 0"
    "DirBlur pixel offset mix 0.5|net.sf.openfx.DirBlur|filter|float|mean=0.9,0.9,0.9,1||-i Source=solid:1,1,1,1 pixelOffset=1 mix=0.5 --frames 0"
    "DirBlur pixel offset mask 0.5|net.sf.openfx.DirBlur|general|float|mean=0.9,0.9,0.9,1||-i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 pixelOffset=1 --frames 0"
    "DirBlur mix 0|net.sf.openfx.DirBlur|filter|float|identity||-i Source=checker:4 mix=0 --frames 0"

    # The limit of 32768 samples per pixel, on Sources of zeros and ones (exact sums), just under and just over it
    # (above it, the samples are spread over the whole arc or length; the first 32768 samples alone would give
    # 0.5754, 0.2140 and 0.2991 in the three cap cases, and all the samples wanted 0.5406452, 0.2125103 and
    # 0.2962963: the cap cases are pinned at 1e-7). Radial about 200 pixels from the centre (360.53, 288.5), Length
    # 1000 (one pixel of arc apart divided by Samples): Samples 8, just under the limit; Samples 9, about 35000
    # wanted, 32768 spread over the arc (Samples 8.5 already reaches the limit)
    "DirBlur Radial under the limit|net.sf.openfx.DirBlur|filter|float|tol=1e-4+mean=0.5406408,0.5406408,0.5406408,1||-i Source=file:vstep.pfm type=Radial length=1000 samples=8 center=360.53333333333333,288.5 --frames 0 --window 558,286,562,290"
    "DirBlur Radial cap|net.sf.openfx.DirBlur|filter|float|tol=1e-7+mean=0.5406437,0.5406437,0.5406437,1||-i Source=file:vstep.pfm type=Radial length=1000 samples=9 center=360.53333333333333,288.5 --frames 0 --window 558,286,562,290"
    "DirBlur Linear under the limit|net.sf.openfx.DirBlur|filter|float|tol=1e-4+mean=0.2125313,0.2125313,0.2125313,1||-i Source=file:vstep.pfm type=Linear length=1000 samples=32 angle=0 --frames 0 --window 358,500,362,501"
    "DirBlur Linear cap|net.sf.openfx.DirBlur|filter|float|tol=1e-7+mean=0.2125244,0.2125244,0.2125244,1||-i Source=file:vstep.pfm type=Linear length=1000 samples=33 angle=0 --frames 0 --window 358,500,362,501"
    "DirBlur Zoom under the limit|net.sf.openfx.DirBlur|filter|float|tol=1e-4+mean=0.2962963,0.2962963,0.2962963,1||-i Source=file:hstep.pfm length=1000 samples=48 center=-399.46666666666667,288.5 --frames 0 --window 300,288,301,289"
    "DirBlur Zoom cap|net.sf.openfx.DirBlur|filter|float|tol=1e-7+mean=0.2962952,0.2962952,0.2962952,1||-i Source=file:hstep.pfm length=1000 samples=49 center=-399.46666666666667,288.5 --frames 0 --window 300,288,301,289"
    "DirBlur short sums|net.sf.openfx.DirBlur|filter|short|tol=1e-6+mean=0.3000076,0.3000076,0.3000076,0.3000076||-i Source=solid:0.3,0.3,0.3,0.3 type=Linear length=100 samples=128 --frames 0 --window 358,500,362,501"
    "DirBlur Zoom negative pixel offset tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 pixelOffset=-40 --frames 0 --window 560,230,640,250"
    "DirBlur default positions|net.sf.openfx.DirBlur|filter|float|value:center=320,240+value:target=480,240||-i Source=checker:32 --frames 0"
    "DirBlur pixel offset near the centre|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=solid:1,1,1,1 center=8,11 length=6 pixelOffset=1 --frames 0 --window 7,10,8,11"
    "DirBlur pixel offset at the centre|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 center=8,10.5 length=6 pixelOffset=1 --frames 0 --window 7,10,8,11"
    "DirBlur pixel offset at the centre scale 0.5|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 center=16,21 length=6 pixelOffset=1 --scale 0.5 --frames 0 --window 7,10,8,11"
    "DirBlur negative pixel offset near the centre|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=3,3,3,1||-i Source=solid:1,1,1,1 center=8,11 length=6 pixelOffset=-2 --frames 0 --window 7,10,8,11"
    "DirBlur pixel offset scale 0.5|net.sf.openfx.DirBlur|filter|float|mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 length=10 pixelOffset=2 --scale 0.5 --frames 0 --window 0,0,20,20"
    "DirBlur Linear alpha kept|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0.5,0.5,0.5,0.5||-i Source=file:dirblura.pfm+dirblura.alpha.pfm type=Linear length=20 angle=90 --frames 0 --window 0,0,64,48"
    "DirBlur Linear Target on Center|net.sf.openfx.DirBlur|filter|float|identity||-i Source=checker:4 type=Linear useTarget=1 center=100,100 target=100,100 length=20"
    "DirBlur Pixel Aspect 0|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=file:hstep.pfm type=Linear length=10 angle=270 pixelAspect=0 --frames 0 --window 300,288,301,289"
    "DirBlur negative pixel offset vertical|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=1.4,1.4,1.4,1||-i Source=solid:1,1,1,1 center=384,100 length=5 pixelOffset=-2 --frames 0 --window 360,300,361,301"
    "DirBlur holdout horizontal stop|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=file:dirblurhw.pfm holdout=R center=21.8666667,24.5 length=5 --frames 0 --window 10,24,11,25"
    "DirBlur Quality 2 centred|net.sf.openfx.DirBlur|filter|float|notidentity+tol=1e-6+mean=0.5,0.1640625,0.4270833,1||-i Source=file:dirblurq.pfm length=0 quality=2 --frames 0 --window 10,20,11,21"
    "DirBlur Quality 3 tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 length=20 quality=3 center=100,80 --frames 0 --window 90,60,150,110"
    "DirBlur Quality 3 tile off the grid|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 length=20 quality=3 center=100,80 --frames 0 --window 91,61,150,110"
    "DirBlur Quality 3 Linear tile scale 0.5|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=30 angle=30 quality=3 --scale 0.5 --frames 0 --window 0,0,60,50"
    "DirBlur Quality 2 Zoom infinite Source|net.sf.openfx.DirBlur|filter|float|tol=0+mean=0,0,0,0||-i Source=rod:-2147483648,-2147483648,2147483647,2147483647 length=10 quality=2 --frames 0 --window 0,0,8,8"
    "DirBlur Quality 3 Linear infinite Source|net.sf.openfx.DirBlur|filter|float|tol=0+mean=0,0,0,0||-i Source=rod:-2147483648,-2147483648,2147483647,2147483647 type=Linear length=10 quality=3 --frames 0 --window 0,0,8,8"
    "DirBlur Radial centre column|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0,0.1171875,0.4479167,1||-i Source=file:dirblurq.pfm type=Radial length=0.5 center=8,15.5 --frames 0 --window 7,21,8,22"
    "DirBlur Zoom region left|net.sf.openfx.DirBlur|filter|float|bounds=-5,24,-4,25+tol=1e-6+mean=0.0428571,0.0428571,0.0428571,0||-i Source=file:dirblura.pfm -i Mask=none length=5 samples=7 center=213.8666667,24.5 --frames 0 --window -5,24,-4,25"
    "DirBlur Zoom region bottom|net.sf.openfx.DirBlur|filter|float|bounds=10,-5,11,-4+tol=1e-6+mean=0.0428571,0.0428571,0.0428571,0||-i Source=file:dirblura.pfm -i Mask=none length=5 samples=7 center=11.2,200.5 --frames 0 --window 10,-5,11,-4"
    "DirBlur Linear region angle 270|net.sf.openfx.DirBlur|filter|float|bounds=0,0,70,49||-i Source=file:dirblura.pfm -i Mask=none type=Linear length=5 angle=270 --frames 0"
    "DirBlur Linear region Pixel Aspect 0.5|net.sf.openfx.DirBlur|filter|float|bounds=78,24,79,25+tol=1e-6+mean=0.5,0.5,0.5,0||-i Source=file:dirblura.pfm -i Mask=none type=Linear length=10 angle=90 pixelAspect=0.5 --frames 0 --window 78,24,79,25"
    "DirBlur Radial region Pixel Aspect 2|net.sf.openfx.DirBlur|filter|float|bounds=17,-55,18,-54+tol=1e-6+mean=0.0838926,0.0838926,0.0838926,0||-i Source=file:dirblura.pfm -i Mask=none type=Radial length=90 samples=4 pixelAspect=2 center=17.6,16.5 --frames 0 --window 17,-55,18,-54"


    # DirBlur 1 (obsolete, Transform/Transform.cpp): the mean of transformed copies of the image (Transform3x3),
    # kept for the projects saved with it
    # Hosts without normalised defaults (OFX 1.1 hosts such as VEGAS, and DaVinci Resolve; hostDemo
    # --no-normalised-defaults): the default center (0.5, 0.5) is moved to the middle of the 768x576
    # (canonical) project, not left at the bottom left corner, and Center Changed stays off (issue #66,
    # SupportExt ofxsTransformDenormaliseDefaults). hostDemo sends no instanceChanged from
    # createInstance, so the Center Changed restore is not exercised here. A host with normalised
    # defaults gives the same center. A center set by the user stays (hostDemo sets it after
    # createInstance, as a user edit, so Center Changed is on).
    "DirBlur 1 center, no normalised defaults|net.sf.openfx.DirBlur|general|float|value:center=384,288+value:transformCenterChanged=0||-m 1 -i Source=checker:32 -i Mask=none --frames 0 --no-normalised-defaults"

    # Downscale Filtering is Exact by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling in DirBlur 1 and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493); Transform 1 at Scale 0.4 aliases as "Transform no prefilter scale 0.4
    # checker"
    "DirBlur 1 default no prefilter|net.sf.openfx.DirBlur|general|float|value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"

    # Regression (SupportExt #257, fixed in #261): a transform that can't be computed renders black:
    # CornerPin with collinear "to" points (before: every pixel sampled the source at the origin, at
    # its black edge, which gave mean=0.0625,0.125,0.188,0.25 here)
    # https://github.com/NatronGitHub/openfx-supportext/pull/261
    "DirBlur 1 prefilter tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-m 1 -i Source=checker:3 scale=0.3,0.3 rotate=20 downscaleFiltering=Exact --frames 0 --window 280,220,420,330"
    "DirBlur 1 feline tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-m 1 -i Source=checker:3 scale=0.3,0.3 rotate=20 motionBlur=0.25 downscaleFiltering=Feline --frames 0 --window 280,220,420,330"

    # SupportExt#184: DirBlur 1 with Motion Blur 0 rendered 0.999 of the transform (a 337.16 pixel
    # translation instead of 337.5 here). The mean of the shifted ramp on the window is 162.5/720
    # (it was 0.226291)
    "DirBlur 1 motion blur 0|net.sf.openfx.DirBlur|general|float|mean=0.225694,0.225694,0.225694,0.225694+tol=0.0001||-m 1 -i Source=ramp -i Mask=none translate=360,0 motionBlur=0 --window 400,100,600,200"
)
