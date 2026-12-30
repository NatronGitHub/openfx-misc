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
    # Fringe: a mask of 0.25 weighs the blur by 4 x 0.25 x 0.75 = 0.75, and by 0.25 with Invert Mask
    "DirBlur pixel offset, fringe mask 0.25|net.sf.openfx.DirBlur|general|float|mean=0.85,0.85,0.85,1||-i Source=solid:1,1,1,1 -i Mask=solid:0.25,0.25,0.25,0.25 pixelOffset=1 maskFringe=1 --frames 0"
    "DirBlur pixel offset, fringe inverted mask 0.25|net.sf.openfx.DirBlur|general|float|mean=0.95,0.95,0.95,1||-i Source=solid:1,1,1,1 -i Mask=solid:0.25,0.25,0.25,0.25 pixelOffset=1 maskFringe=1 maskInvert=1 --frames 0"
    "DirBlur mix 0|net.sf.openfx.DirBlur|filter|float|identity||-i Source=checker:4 mix=0 --frames 0"

    # The limit of 32768 samples per pixel, on Sources of zeros and ones (exact sums), just under and just over it
    # (above it, the samples are spread over the whole arc or length; the first 32768 samples alone would give
    # 0.5754, 0.2140 and 0.2991 in the three cap cases, and all the samples wanted 0.5406452, 0.2125103 and
    # 0.2962963: the cap cases are pinned at 1e-7). Radial about 200 pixels from the centre (360.53, 288.5), Length
    # 1000 (one pixel of arc apart divided by Samples): Samples 8, just under the limit; Samples 9, about 35000
    # wanted, 32768 spread over the arc (Samples 8.5 already reaches the limit)
    "DirBlur Radial under the limit|net.sf.openfx.DirBlur|filter|float|tol=1e-4+mean=0.5406408,0.5406408,0.5406408,1||-i Source=file:vstep.pfm type=Radial length=1000 samples=8 center=360.53333333333333,288.5 --frames 0 --window 558,286,562,290"
    "DirBlur Radial cap|net.sf.openfx.DirBlur|filter|float|tol=1e-7+mean=0.5406437,0.5406437,0.5406437,1||-i Source=file:vstep.pfm type=Radial length=1000 samples=9 center=360.53333333333333,288.5 --frames 0 --window 558,286,562,290"

    # Linear, Length 1000, up, on row 500 of the rows y >= 288 (below row 0, the format repeats it): Samples 32,
    # 32000 samples; Samples 33, 32768 spread over the length
    "DirBlur Linear under the limit|net.sf.openfx.DirBlur|filter|float|tol=1e-4+mean=0.2125313,0.2125313,0.2125313,1||-i Source=file:vstep.pfm type=Linear length=1000 samples=32 angle=0 --frames 0 --window 358,500,362,501"
    "DirBlur Linear cap|net.sf.openfx.DirBlur|filter|float|tol=1e-7+mean=0.2125244,0.2125244,0.2125244,1||-i Source=file:vstep.pfm type=Linear length=1000 samples=33 angle=0 --frames 0 --window 358,500,362,501"

    # Zoom, 675 pixels right of the centre (canonical -399.47 at the PAR 1.0667, the centre of pixel -375), on the
    # columns x < 200: Samples 48,
    # 32400 samples; Samples 49, 32768 spread over the 675 pixels
    "DirBlur Zoom under the limit|net.sf.openfx.DirBlur|filter|float|tol=1e-4+mean=0.2962963,0.2962963,0.2962963,1||-i Source=file:hstep.pfm length=1000 samples=48 center=-399.46666666666667,288.5 --frames 0 --window 300,288,301,289"
    "DirBlur Zoom cap|net.sf.openfx.DirBlur|filter|float|tol=1e-7+mean=0.2962952,0.2962952,0.2962952,1||-i Source=file:hstep.pfm length=1000 samples=49 center=-399.46666666666667,288.5 --frames 0 --window 300,288,301,289"

    # The samples are summed in double precision: Linear, Length 100, Samples 128 (a step of 1/128, 12800 samples),
    # 16 bits, on 0.3 (19661 / 65535; a single-precision sum is not exact)
    "DirBlur short sums|net.sf.openfx.DirBlur|filter|short|tol=1e-6+mean=0.3000076,0.3000076,0.3000076,0.3000076||-i Source=solid:0.3,0.3,0.3,0.3 type=Linear length=100 samples=128 --frames 0 --window 358,500,362,501"

    # A negative Pixel Offset adds samples beyond the length: the region of interest covers them (a tile is the same as the
    # whole image)
    "DirBlur Zoom negative pixel offset tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 pixelOffset=-40 --frames 0 --window 560,230,640,250"

    # The default Center and Target are canonical, (320, 240) and (480, 240), whatever the project's PAR (here
    # 1.0667)
    "DirBlur default positions|net.sf.openfx.DirBlur|filter|float|value:center=320,240+value:target=480,240||-i Source=checker:32 --frames 0"

    # Pixel Offset 1: a pixel closer to the centre than one step is its own first sample, as any pixel, black (half
    # a pixel from the centre), except at the centre, which has no direction, where it is kept (a pixel is sampled at
    # its centre: x 8 is 7.5 pixels at the PAR 768/720, the centre of pixel 7, and y 10.5 that of row 10); at render
    # scale 0.5, (16, 21) is the centre of pixel (7, 10), of the full-size pixels 14 and 15, 20 and 21
    "DirBlur pixel offset near the centre|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=solid:1,1,1,1 center=8,11 length=6 pixelOffset=1 --frames 0 --window 7,10,8,11"
    "DirBlur pixel offset at the centre|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 center=8,10.5 length=6 pixelOffset=1 --frames 0 --window 7,10,8,11"
    "DirBlur pixel offset at the centre scale 0.5|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 center=16,21 length=6 pixelOffset=1 --scale 0.5 --frames 0 --window 7,10,8,11"

    # Pixel Offset -2: the pixel near the centre gets its 2 added samples, as any pixel (3 samples divided by 1)
    "DirBlur negative pixel offset near the centre|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=3,3,3,1||-i Source=solid:1,1,1,1 center=8,11 length=6 pixelOffset=-2 --frames 0 --window 7,10,8,11"

    # Pixel Offset at render scale 0.5: the same share of the samples is left out as at scale 1 (4 of 5)
    "DirBlur pixel offset scale 0.5|net.sf.openfx.DirBlur|filter|float|mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 length=10 pixelOffset=2 --scale 0.5 --frames 0 --window 0,0,20,20"

    # Linear keeps the channels that are not blurred (alpha, by default): the ramp of dirblura.alpha.pfm, a mean
    # of 0.5 (not the value of its left edge, 1 / 128); with Use Target and Target on Center, there is no blur
    # (an identity); Pixel Aspect 0 is 1e-6: Linear, Angle 270, on hstep.pfm (1 for x < 200), takes its samples
    # a million pixels to the right of x = 300 for each pixel, that is on the right edge of the format, 0
    "DirBlur Linear alpha kept|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0.5,0.5,0.5,0.5||-i Source=file:dirblura.pfm+dirblura.alpha.pfm type=Linear length=20 angle=90 --frames 0 --window 0,0,64,48"
    "DirBlur Linear Target on Center|net.sf.openfx.DirBlur|filter|float|identity||-i Source=checker:4 type=Linear useTarget=1 center=100,100 target=100,100 length=20"
    "DirBlur Pixel Aspect 0|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=file:hstep.pfm type=Linear length=10 angle=270 pixelAspect=0 --frames 0 --window 300,288,301,289"

    # Zoom, Pixel Offset -2 on a white solid, a pixel 200 rows above the centre (a vertical ray): the 2 added
    # samples are kept, 7 samples divided by 5, 1.4. Zoom, Holdout R on dirblurhw.pfm, a horizontal ray from x = 10
    # to the centre at x = 20: every pixel up to one pixel past the centre is held, so the walk stops with no sample,
    # 0 (the held pixels end at x = 25, and the green beyond is not reached)
    "DirBlur negative pixel offset vertical|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=1.4,1.4,1.4,1||-i Source=solid:1,1,1,1 center=384,100 length=5 pixelOffset=-2 --frames 0 --window 360,300,361,301"
    "DirBlur holdout horizontal stop|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=file:dirblurhw.pfm holdout=R center=21.8666667,24.5 length=5 --frames 0 --window 10,24,11,25"

    # Quality 2, Length 0: the Source made 2 times smaller (each pixel the mean of 2 by 2 pixels: 0.5 for the
    # checker) and enlarged bilinearly, centred on both axes (the ramps come back unchanged, not moved by half a
    # pixel: 10.5 / 64 and 20.5 / 48 at pixel 10,20); Quality 3 by tiles, at render scale 1 and 0.5
    "DirBlur Quality 2 centred|net.sf.openfx.DirBlur|filter|float|notidentity+tol=1e-6+mean=0.5,0.1640625,0.4270833,1||-i Source=file:dirblurq.pfm length=0 quality=2 --frames 0 --window 10,20,11,21"
    "DirBlur Quality 3 tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 length=20 quality=3 center=100,80 --frames 0 --window 90,60,150,110"
    "DirBlur Quality 3 tile off the grid|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 length=20 quality=3 center=100,80 --frames 0 --window 91,61,150,110"
    "DirBlur Quality 3 Linear tile scale 0.5|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=30 angle=30 quality=3 --scale 0.5 --frames 0 --window 0,0,60,50"

    # An infinite Source at Quality 2 and 3 (Zoom and Linear: with Radial or a Holdout, Zoom reads the whole
    # Source, which hostDemo cannot make, also at Quality 1): the shrunk region stays finite, black here
    "DirBlur Quality 2 Zoom infinite Source|net.sf.openfx.DirBlur|filter|float|tol=0+mean=0,0,0,0||-i Source=rod:-2147483648,-2147483648,2147483647,2147483647 length=10 quality=2 --frames 0 --window 0,0,8,8"
    "DirBlur Quality 3 Linear infinite Source|net.sf.openfx.DirBlur|filter|float|tol=0+mean=0,0,0,0||-i Source=rod:-2147483648,-2147483648,2147483647,2147483647 type=Linear length=10 quality=3 --frames 0 --window 0,0,8,8"

    # Radial on the vertical line through the centre: a pixel there is its own first sample, as everywhere (Length
    # 0.5, one sample: dirblurq.pfm at (7, 21), green 7.5 / 64; turned as if pi / 2 pixels right of the line, it
    # read (9, 21), green 9.5 / 64). x 8 is the centre of pixel 7 at the PAR 768/720
    "DirBlur Radial centre column|net.sf.openfx.DirBlur|filter|float|tol=1e-6+mean=0,0.1171875,0.4479167,1||-i Source=file:dirblurq.pfm type=Radial length=0.5 center=8,15.5 --frames 0 --window 7,21,8,22"

    # Zoom, Length 5, Samples 7, on the grey 0.5 of dirblura.pfm (64x48 from 0, 0), centre far to the right on
    # row 24 and far above on column 10: the pixels 5 left of and 5 below the Source, (-5, 24) and (10, -5), read it
    # with their last 3 of 35 samples (0.0428571, alpha 0: not blurred, outside of the Source); the region of
    # definition holds them (it stopped 4 pixels from the Source on those sides)
    "DirBlur Zoom region left|net.sf.openfx.DirBlur|filter|float|bounds=-5,24,-4,25+tol=1e-6+mean=0.0428571,0.0428571,0.0428571,0||-i Source=file:dirblura.pfm -i Mask=none length=5 samples=7 center=213.8666667,24.5 --frames 0 --window -5,24,-4,25"
    "DirBlur Zoom region bottom|net.sf.openfx.DirBlur|filter|float|bounds=10,-5,11,-4+tol=1e-6+mean=0.0428571,0.0428571,0.0428571,0||-i Source=file:dirblura.pfm -i Mask=none length=5 samples=7 center=11.2,200.5 --frames 0 --window 10,-5,11,-4"

    # Linear, Length 5, Angle 270 (to the left), on dirblura.pfm (64x48 from 0, 0): the region grows by 6 pixels
    # (the length rounded down, plus one) along x and by 1 along y, as at any angle (it grew by 5 and 0, from Angle
    # - 270 degrees); the render window, the region clipped to the project, starts at 0, 0
    "DirBlur Linear region angle 270|net.sf.openfx.DirBlur|filter|float|bounds=0,0,70,49||-i Source=file:dirblura.pfm -i Mask=none type=Linear length=5 angle=270 --frames 0"

    # Linear, Pixel Aspect 0.5, Length 10, Angle 90 (to the right) on dirblura.pfm: the 10 samples are 2 pixels
    # apart, so (78, 24), 15 pixels right of the Source, still reads it (its last samples are 18 pixels back; the
    # format of a file input is its box, whose edge pixels Linear reads beyond it: 0.5; alpha 0: not blurred,
    # outside of the Source); the region of definition holds it (it grew by 11 pixels, the length without the
    # division by Pixel Aspect)
    "DirBlur Linear region Pixel Aspect 0.5|net.sf.openfx.DirBlur|filter|float|bounds=78,24,79,25+tol=1e-6+mean=0.5,0.5,0.5,0||-i Source=file:dirblura.pfm -i Mask=none type=Linear length=10 angle=90 pixelAspect=0.5 --frames 0 --window 78,24,79,25"

    # Radial, Pixel Aspect 2, Length 90, Samples 4, centred on pixel (16, 16) of dirblura.pfm (x 17.6 at the PAR
    # 768/720): the samples of a pixel are on an ellipse twice as high as it is wide, and (17, -55) reads the
    # Source with 75 of its 447 (0.0838926); the region of definition holds it (it was the box of a circle, down
    # to y = -41)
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
    # as Natron 2.5.0 did (#270, #493)
    "DirBlur 1 default no prefilter|net.sf.openfx.DirBlur|general|float|value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "DirBlur 1 prefilter tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-m 1 -i Source=checker:3 scale=0.3,0.3 rotate=20 downscaleFiltering=Exact --frames 0 --window 280,220,420,330"

    # Feline over many transforms (its RoI grows by its reach for each): DirBlur and motion blur, in
    # tiles. Motion Blur 0.25: 13 samples per pixel instead of up to 40 (the RoI is the same; 2 to 3
    # times faster, mostly in the full render that the tile is compared with)
    "DirBlur 1 feline tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-m 1 -i Source=checker:3 scale=0.3,0.3 rotate=20 motionBlur=0.25 downscaleFiltering=Feline --frames 0 --window 280,220,420,330"

    # SupportExt#184: DirBlur 1 with Motion Blur 0 rendered 0.999 of the transform (a 337.16 pixel
    # translation instead of 337.5 here). The mean of the shifted ramp on the window is 162.5/720
    # (it was 0.226291)
    "DirBlur 1 motion blur 0|net.sf.openfx.DirBlur|general|float|mean=0.225694,0.225694,0.225694,0.225694+tol=0.0001||-m 1 -i Source=ramp -i Mask=none translate=360,0 motionBlur=0 --window 400,100,600,200"
)
