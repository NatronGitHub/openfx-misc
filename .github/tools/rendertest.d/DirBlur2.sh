# shellcheck shell=bash
# The renders of DirBlur2, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # DirBlur2: tiles of each type (Linear near the edge, which it repeats; Radial in the corner, black
    # outside; Zoom with a holdout), at render scale 1 and 0.5; on a white solid, Pixel Offset 1 makes the
    # first of the 5 samples of each pixel black: 0.8, alpha kept (A is off by default); with Mix 0.5 or a
    # mask of 0.5, 0.9. The default centre and target are (320, 240) and (480, 240) in pixels: x times the
    # PAR 768/720 of the project (341.33 and 512), with or without normalised defaults.
    "DirBlur2 defaults tile|net.sf.openfx.DirBlur2|filter|*|nonconst+tile||-i Source=checker:4 --frames 0 --window 300,200,420,300"
    "DirBlur2 Linear edge tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=20 angle=30 pixelAspect=0.5 --frames 0 --window 0,0,100,80"
    "DirBlur2 Linear target tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Linear useTarget=1 center=100,100 target=300,500 length=12 samples=2 --frames 0 --window 200,200,300,280"
    "DirBlur2 Radial corner tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Radial length=10 quality=2 --frames 0 --window 600,450,720,576"
    "DirBlur2 Zoom holdout tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=file:dirblur2ho.pfm holdout=R center=68,48 length=30 --frames 0 --window 70,30,110,70"
    "DirBlur2 Linear edge tile scale 0.5|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=20 angle=30 --scale 0.5 --frames 0 --window 0,0,50,40"
    "DirBlur2 Radial corner tile scale 0.5|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Radial length=10 center=300,200 --scale 0.5 --frames 0 --window 300,225,360,288"
    "DirBlur2 Zoom tile scale 0.5|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 length=30 center=100,80 --scale 0.5 --frames 0 --window 150,100,210,150"
    "DirBlur2 pixel offset|net.sf.openfx.DirBlur2|filter|*|mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 pixelOffset=1 --frames 0"
    "DirBlur2 pixel offset mix 0.5|net.sf.openfx.DirBlur2|filter|float|mean=0.9,0.9,0.9,1||-i Source=solid:1,1,1,1 pixelOffset=1 mix=0.5 --frames 0"
    "DirBlur2 pixel offset mask 0.5|net.sf.openfx.DirBlur2|general|float|mean=0.9,0.9,0.9,1||-i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 pixelOffset=1 --frames 0"
    "DirBlur2 mix 0|net.sf.openfx.DirBlur2|filter|float|identity||-i Source=checker:4 mix=0 --frames 0"

    # The limit of 32768 samples per pixel, on Sources of zeros and ones (exact sums), just under and just over it
    # (above it, the samples are spread over the whole arc or length; the first 32768 samples alone would give
    # 0.5754, 0.2140 and 0.2991 in the three cap cases, and all the samples wanted 0.5406452, 0.2125103 and
    # 0.2962963: the cap cases are pinned at 1e-7). Radial about 200 pixels from the centre (360.53, 288.5), Length
    # 1000 (one pixel of arc apart divided by Samples): Samples 8, just under the limit; Samples 9, about 35000
    # wanted, 32768 spread over the arc (Samples 8.5 already reaches the limit)
    "DirBlur2 Radial under the limit|net.sf.openfx.DirBlur2|filter|float|tol=1e-4+mean=0.5406408,0.5406408,0.5406408,1||-i Source=file:vstep.pfm type=Radial length=1000 samples=8 center=360.53333333333333,288.5 --frames 0 --window 558,286,562,290"
    "DirBlur2 Radial cap|net.sf.openfx.DirBlur2|filter|float|tol=1e-7+mean=0.5406437,0.5406437,0.5406437,1||-i Source=file:vstep.pfm type=Radial length=1000 samples=9 center=360.53333333333333,288.5 --frames 0 --window 558,286,562,290"
    "DirBlur2 Linear under the limit|net.sf.openfx.DirBlur2|filter|float|tol=1e-4+mean=0.2125313,0.2125313,0.2125313,1||-i Source=file:vstep.pfm type=Linear length=1000 samples=32 angle=0 --frames 0 --window 358,500,362,501"
    "DirBlur2 Linear cap|net.sf.openfx.DirBlur2|filter|float|tol=1e-7+mean=0.2125244,0.2125244,0.2125244,1||-i Source=file:vstep.pfm type=Linear length=1000 samples=33 angle=0 --frames 0 --window 358,500,362,501"
    "DirBlur2 Zoom under the limit|net.sf.openfx.DirBlur2|filter|float|tol=1e-4+mean=0.2962963,0.2962963,0.2962963,1||-i Source=file:hstep.pfm length=1000 samples=48 center=-399.46666666666667,288.5 --frames 0 --window 300,288,301,289"
    "DirBlur2 Zoom cap|net.sf.openfx.DirBlur2|filter|float|tol=1e-7+mean=0.2962952,0.2962952,0.2962952,1||-i Source=file:hstep.pfm length=1000 samples=49 center=-399.46666666666667,288.5 --frames 0 --window 300,288,301,289"
    "DirBlur2 short sums|net.sf.openfx.DirBlur2|filter|short|tol=1e-6+mean=0.3000076,0.3000076,0.3000076,0.3000076||-i Source=solid:0.3,0.3,0.3,0.3 type=Linear length=100 samples=128 --frames 0 --window 358,500,362,501"
    "DirBlur2 Zoom negative pixel offset tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 pixelOffset=-40 --frames 0 --window 560,230,640,250"
    "DirBlur2 default positions|net.sf.openfx.DirBlur2|filter|float|value:center=320,240+value:target=480,240||-i Source=checker:32 --frames 0"
    "DirBlur2 pixel offset near the centre|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=solid:1,1,1,1 center=8,11 length=6 pixelOffset=1 --frames 0 --window 7,10,8,11"
    "DirBlur2 pixel offset at the centre|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 center=8,10.5 length=6 pixelOffset=1 --frames 0 --window 7,10,8,11"
    "DirBlur2 pixel offset at the centre scale 0.5|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 center=16,21 length=6 pixelOffset=1 --scale 0.5 --frames 0 --window 7,10,8,11"
    "DirBlur2 negative pixel offset near the centre|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=3,3,3,1||-i Source=solid:1,1,1,1 center=8,11 length=6 pixelOffset=-2 --frames 0 --window 7,10,8,11"
    "DirBlur2 pixel offset scale 0.5|net.sf.openfx.DirBlur2|filter|float|mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 length=10 pixelOffset=2 --scale 0.5 --frames 0 --window 0,0,20,20"
    "DirBlur2 Linear alpha kept|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0.5,0.5,0.5,0.5||-i Source=file:dirblur2a.pfm+dirblur2a.alpha.pfm type=Linear length=20 angle=90 --frames 0 --window 0,0,64,48"
    "DirBlur2 Linear Target on Center|net.sf.openfx.DirBlur2|filter|float|identity||-i Source=checker:4 type=Linear useTarget=1 center=100,100 target=100,100 length=20"
    "DirBlur2 Pixel Aspect 0|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=file:hstep.pfm type=Linear length=10 angle=270 pixelAspect=0 --frames 0 --window 300,288,301,289"
    "DirBlur2 negative pixel offset vertical|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=1.4,1.4,1.4,1||-i Source=solid:1,1,1,1 center=384,100 length=5 pixelOffset=-2 --frames 0 --window 360,300,361,301"
    "DirBlur2 holdout horizontal stop|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=file:dirblur2hw.pfm holdout=R center=21.8666667,24.5 length=5 --frames 0 --window 10,24,11,25"
    "DirBlur2 Quality 2 centred|net.sf.openfx.DirBlur2|filter|float|notidentity+tol=1e-6+mean=0.5,0.1640625,0.4270833,1||-i Source=file:dirblur2q.pfm length=0 quality=2 --frames 0 --window 10,20,11,21"
    "DirBlur2 Quality 3 tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 length=20 quality=3 center=100,80 --frames 0 --window 90,60,150,110"
    "DirBlur2 Quality 3 tile off the grid|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 length=20 quality=3 center=100,80 --frames 0 --window 91,61,150,110"
    "DirBlur2 Quality 3 Linear tile scale 0.5|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=30 angle=30 quality=3 --scale 0.5 --frames 0 --window 0,0,60,50"
    "DirBlur2 Quality 2 Zoom infinite Source|net.sf.openfx.DirBlur2|filter|float|tol=0+mean=0,0,0,0||-i Source=rod:-2147483648,-2147483648,2147483647,2147483647 length=10 quality=2 --frames 0 --window 0,0,8,8"
    "DirBlur2 Quality 3 Linear infinite Source|net.sf.openfx.DirBlur2|filter|float|tol=0+mean=0,0,0,0||-i Source=rod:-2147483648,-2147483648,2147483647,2147483647 type=Linear length=10 quality=3 --frames 0 --window 0,0,8,8"
    "DirBlur2 Radial centre column|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0,0.1171875,0.4479167,1||-i Source=file:dirblur2q.pfm type=Radial length=0.5 center=8,15.5 --frames 0 --window 7,21,8,22"
    "DirBlur2 Zoom region left|net.sf.openfx.DirBlur2|filter|float|bounds=-5,24,-4,25+tol=1e-6+mean=0.0428571,0.0428571,0.0428571,0||-i Source=file:dirblur2a.pfm -i Mask=none length=5 samples=7 center=213.8666667,24.5 --frames 0 --window -5,24,-4,25"
    "DirBlur2 Zoom region bottom|net.sf.openfx.DirBlur2|filter|float|bounds=10,-5,11,-4+tol=1e-6+mean=0.0428571,0.0428571,0.0428571,0||-i Source=file:dirblur2a.pfm -i Mask=none length=5 samples=7 center=11.2,200.5 --frames 0 --window 10,-5,11,-4"
    "DirBlur2 Linear region angle 270|net.sf.openfx.DirBlur2|filter|float|bounds=0,0,70,49||-i Source=file:dirblur2a.pfm -i Mask=none type=Linear length=5 angle=270 --frames 0"
    "DirBlur2 Linear region Pixel Aspect 0.5|net.sf.openfx.DirBlur2|filter|float|bounds=78,24,79,25+tol=1e-6+mean=0.5,0.5,0.5,0||-i Source=file:dirblur2a.pfm -i Mask=none type=Linear length=10 angle=90 pixelAspect=0.5 --frames 0 --window 78,24,79,25"
    "DirBlur2 Radial region Pixel Aspect 2|net.sf.openfx.DirBlur2|filter|float|bounds=17,-55,18,-54+tol=1e-6+mean=0.0838926,0.0838926,0.0838926,0||-i Source=file:dirblur2a.pfm -i Mask=none type=Radial length=90 samples=4 pixelAspect=2 center=17.6,16.5 --frames 0 --window 17,-55,18,-54"
)
