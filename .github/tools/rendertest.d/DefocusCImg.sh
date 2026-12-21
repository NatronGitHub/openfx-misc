# shellcheck shell=bash
# The renders of DefocusCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # DefocusCImg (#605), on the impulse at PAR 16/15: the Disc of radius r (Defocus r, its
    # horizontal radius r*15/16) is the ellipse whose four quarters are one pixel apart, each row a
    # span whose end pixel is partially covered (see spanDiscWeight()). Defocus 1 (the default) is
    # a 3x3 box whose left and right columns are 0.9375 covered: 1/8.625 = 0.115942 at the centre.
    "CImgDefocus defaults|net.sf.cimg.CImgDefocus|general|float|max=0.115942,0.115942,0.115942,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none"
    # Defocus 0: an identity
    "CImgDefocus defocus 0|net.sf.cimg.CImgDefocus|general|float|identity+max=1,1,1,1||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=0"
    # Defocus 5: 0.009908 inside, 0.006812 at the end of the centre row (x + 5, covered 0.6875),
    # nothing one pixel beyond the radius vertically (y + 6); a tile is the same region of the
    # full render
    "CImgDefocus defocus 5|net.sf.cimg.CImgDefocus|general|float|max=0.009908,0.009908,0.009908,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5"
    # a negative Defocus (#578: no hard range) is its magnitude, and a Mix above 1 is 1
    "CImgDefocus defocus -5|net.sf.cimg.CImgDefocus|general|float|max=0.009908,0.009908,0.009908,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=-5"
    "CImgDefocus defocus 5, mix 2|net.sf.cimg.CImgDefocus|general|float|max=0.009908,0.009908,0.009908,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 mix=2"
    "CImgDefocus defocus 5, row end|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.006812,0.006812,0.006812,1||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 --window 37,24,38,25"
    "CImgDefocus defocus 5, beyond the radius|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0,0,0,1||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 --window 32,30,33,31"
    "CImgDefocus defocus 5, tile|net.sf.cimg.CImgDefocus|general|float|tile+tol=1e-6+mean=0.009225,0.009225,0.009225,1||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 --window 30,20,38,28"
    # Aspect Ratio 2 doubles the horizontal radius, Scaling 2 1 the same
    "CImgDefocus aspect ratio 2|net.sf.cimg.CImgDefocus|general|float|max=0.005239,0.005239,0.005239,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 ratio=2"
    "CImgDefocus scaling 2 1|net.sf.cimg.CImgDefocus|general|float|max=0.005239,0.005239,0.005239,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 scale=2,1"
    # Filter Shape 0: the Gaussian of standard deviation r/sqrt(8), truncated at floor(r); 0.5: the
    # blend, flat up to half the radius
    "CImgDefocus filter shape 0|net.sf.cimg.CImgDefocus|general|float|max=0.054732,0.054732,0.054732,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterShape=0"
    "CImgDefocus filter shape 0.5|net.sf.cimg.CImgDefocus|general|float|max=0.025511,0.025511,0.025511,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterShape=0.5"
    # Bladed, 5 blades (the default): a regression value (108 pixels, summing to 1)
    "CImgDefocus bladed|net.sf.cimg.CImgDefocus|general|float|max=0.012526,0.012526,0.012526,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1"
    # Bladed beyond the sliders (regression values): Inner Brightness -10, whose filter sums to a
    # negative value and is normalized by it (a positive center, a negative edge); Inner Brightness
    # 1e300 (finite, see the Filter Shape Setup cases of ZDefocusCImg); Roundness 2, sides that bulge
    # out of the circle; and Roundness 1e300, whose sides bulge out to the whole 13x13 kernel window
    # (1/169 per pixel), its edge table still sorted
    "CImgDefocus bladed, Inner Brightness -10|net.sf.cimg.CImgDefocus|general|float|max=0.014477,0.014477,0.014477,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 innerBrightness=-10"
    "CImgDefocus bladed, Inner Brightness 1e300|net.sf.cimg.CImgDefocus|general|float|max=0.014159,0.014159,0.014159,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 innerBrightness=1e300"
    "CImgDefocus bladed, Roundness 2|net.sf.cimg.CImgDefocus|general|float|max=0.008268,0.008268,0.008268,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 roundness=2"
    "CImgDefocus bladed, Roundness 1e300|net.sf.cimg.CImgDefocus|general|float|max=0.005917,0.005917,0.005917,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 roundness=1e300"
    # The star-shaped limit: Roundness -4 at 5 blades is used as -3.11, a star of thin spikes (the
    # tests/nuke twin of the reference's fold-over bounds only the deviation; this holds the value)
    "CImgDefocus bladed, Roundness -4|net.sf.cimg.CImgDefocus|general|float|max=0.087411,0.087411,0.087411,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 roundness=-4"
    # A Catadioptric Size below 0 is 0, no hole: the value of "CImgDefocus bladed" above (the
    # tests/nuke bound bounds only the deviation from the reference's magnitude rule)
    "CImgDefocus bladed, Catadioptric Size -1|net.sf.cimg.CImgDefocus|general|float|max=0.012526,0.012526,0.012526,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 catadioptric=1 catadioptricSize=-1"
    # Catadioptric Size 1, the slider's end: the hole covers the whole aperture and leaves the tips
    # of its corners, half a pixel deep (the tests/nuke bound of the reference's deeper tips, #318,
    # only limits the deviation; this holds our value); above 1 it is 1, the same render
    "CImgDefocus bladed, Catadioptric Size 1|net.sf.cimg.CImgDefocus|general|float|max=0.139248,0.139248,0.139248,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 catadioptric=1 catadioptricSize=1"
    # Catadioptric Size 0.95, within the last pixel of the corners: at this blur the corners are at
    # 5.6 pixels along x, so one pixel is 0.179 of their radius, and the hole grows at half the
    # rate from 0.821 on, to 0.886, so that the tips still thin up to 1 (it used to stop at the
    # tips' half-pixel depth, 0.911, and render every size from there to 1 as 1)
    "CImgDefocus bladed, Catadioptric Size 0.95|net.sf.cimg.CImgDefocus|general|float|max=0.105468,0.105468,0.105468,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 catadioptric=1 catadioptricSize=0.95"
    "CImgDefocus bladed, Catadioptric Size 2|net.sf.cimg.CImgDefocus|general|float|max=0.139248,0.139248,0.139248,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 catadioptric=1 catadioptricSize=2"
    # Inner Size above 1: the ramp from Inner Feather 0.2 to 1.5 ends beyond the edge, at
    # 0.3 + 0.7*0.8/1.3 = 0.73 (clamping Inner Size to 1, as before, gives 0.015002)
    "CImgDefocus bladed, Inner Size 1.5|net.sf.cimg.CImgDefocus|general|float|max=0.014291,0.014291,0.014291,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 innerSize=1.5 innerFeather=0.2 innerBrightness=0.3"
    # Inner Size and Inner Feather at 1, Inner Brightness 0, all within the sliders: the inner
    # polygon fills the edge, and the filter is the uniform polygon, as at any other Inner
    # Brightness there (it was a filter of no area, which left the image sharp)
    "CImgDefocus bladed, Inner Size 1, Feather 1, Brightness 0|net.sf.cimg.CImgDefocus|general|float|max=0.011607,0.011607,0.011607,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 innerSize=1 innerFeather=1 innerBrightness=0"
    "CImgDefocus bladed, Inner Size 1, Feather 1, Brightness 0.3|net.sf.cimg.CImgDefocus|general|float|max=0.011607,0.011607,0.011607,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=5 filterType=1 innerSize=1 innerFeather=1 innerBrightness=0.3"
    # Image, on a constant Filter of 16x8 pixels: its larger dimension spans twice the radius (20
    # pixels at Defocus 10, without the PAR, and 10 pixels the other one), so that the impulse
    # gives a box of 20x10 pixels of 1/200 (x 22 to 41, y 19 to 28: the Filter's edges fall on
    # pixel centers)
    "CImgDefocus image, constant Filter|net.sf.cimg.CImgDefocus|general|float|max=0.005,0.005,0.005,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=file:white16x8.pfm@8,12 -i Mask=none defocus=10 filterType=2 imageFilter=0"
    # a constant image stays constant (the edge pixels are repeated outside the Source)
    "CImgDefocus constant|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.2,0.4,0.6,1+range=0.2,1||--frames 0 -i Source=solid:0.2,0.4,0.6,1 -i Filter=none -i Mask=none defocus=5"
    # the bounding box grows by ceil(r) on each side (5 pixels at Defocus 5, either axis), inside
    # the format of the Source
    "CImgDefocus bounds|net.sf.cimg.CImgDefocus|general|float|bounds=95,45,169,103||--frames 0 -i Source=file:impulse.pfm@100,50%0,0,720,576 -i Filter=none -i Mask=none defocus=5"
    # the sides of the Source inside its format stay inside it (here, all the sides are at the
    # format, the default format of a file input)
    "CImgDefocus bounds, in format|net.sf.cimg.CImgDefocus|general|float|bounds=0,0,64,48||--frames 0 -i Source=file:impulse.pfm%0,0,64,48 -i Filter=none -i Mask=none defocus=5"
    # a large Disc (the FFT of the same kernel), on the premultiplied impulse: Defocus 100 at
    # Quality 100 (every row; not a tile: the FFT of a tile rounds differently from the FFT of
    # the full render)
    "CImgDefocus large disc|net.sf.cimg.CImgDefocus|general|float|tol=1e-8+max=0.0000333140,0.0000333140,0.0000333140,0.0000333140||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult -i Filter=none -i Mask=none defocus=100 quality=100 --window 64,64,192,192"
    "CImgDefocus large disc, row end|net.sf.cimg.CImgDefocus|general|float|tol=1e-8+mean=0.0000249855,0.0000249855,0.0000249855,0.0000249855||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult -i Filter=none -i Mask=none defocus=100 quality=100 --window 222,128,223,129"
    # Quality 4: from Defocus 8 on, one row in floor(Defocus/4), the rows y that are multiples of
    # it, each output pixel normalized by the weights of its rows: the impulse at y = 24 is on
    # them at Defocus 10 (every 2nd row) and 12 (every 3rd), not at Defocus 20 (every 5th). The
    # largest values are on the rows next to it, whose kernel rows weigh less (0.005844 and
    # 0.006211, 0.005604 and 0.005942 on its row). A constant image stays constant.
    "CImgDefocus quality 4, defocus 10|net.sf.cimg.CImgDefocus|general|float|max=0.005844,0.005844,0.005844,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=10 quality=4"
    "CImgDefocus quality 4, defocus 12|net.sf.cimg.CImgDefocus|general|float|max=0.006211,0.006211,0.006211,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=12 quality=4"
    "CImgDefocus quality 4, defocus 20|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0,0,0,1||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=20 quality=4"
    "CImgDefocus quality 4, constant|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.2,0.4,0.6,1+range=0.2,1||--frames 0 -i Source=solid:0.2,0.4,0.6,1 -i Filter=none -i Mask=none defocus=10 quality=4"
    # Full Precision: no FFT, so the large disc is exactly zero beyond its radius (y + 101)
    "CImgDefocus full precision, large disc|net.sf.cimg.CImgDefocus|general|float|tol=1e-8+max=0.0000333140,0.0000333140,0.0000333140,0.0000333140||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult -i Filter=none -i Mask=none defocus=100 quality=100 method=1"
    "CImgDefocus full precision, beyond the radius|net.sf.cimg.CImgDefocus|general|float|tol=0+range=0,0||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult -i Filter=none -i Mask=none defocus=100 quality=100 method=1 --window 128,229,129,230"
    # a Mask of 0: the Source
    "CImgDefocus mask 0|net.sf.cimg.CImgDefocus|general|float|max=1,1,1,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=solid:0,0,0,0 defocus=5"
    # An infinite pixel of the premultiplied Source (+inf and -inf: hot64.pfm, hot256.pfm) only
    # reaches the pixels whose kernel covers it, and the constant 0.5 around stays 0.5 beyond it, as
    # for ZDefocusCImg. DefocusCImg reads the render window grown by ceil(Defocus), so each window
    # is just beyond a corner of the disc around the -inf pixel, which it reads: (22,28) is 4 pixels
    # right of and below (18,24), outside the disc of radius 4, on the direct path (whose prefix
    # sums spread it over the rest of the row: NaN); (216,190) is 16 pixels right of and 100 below
    # (200,90), outside the disc of radius 100, on the FFT path (which spread it over the whole
    # render; Quality 100 uses every row), and on the direct path of Full Precision; (24,34) is 6
    # pixels right of and 10 below (18,24), outside the disc of radius 10, with the Quality row step
    # (2 at Defocus 10, Quality 4), whose rows keep the infinite pixels at y = 24
    "CImgDefocus non-finite pixels, disc|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Filter=none -i Mask=none defocus=4 --window 22,28,41,29"
    "CImgDefocus non-finite pixels, disc, FFT|net.sf.cimg.CImgDefocus|general|float|tol=1e-5+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Filter=none -i Mask=none defocus=100 quality=100 --window 216,190,250,191"
    "CImgDefocus non-finite pixels, full precision|net.sf.cimg.CImgDefocus|general|float|tol=1e-5+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Filter=none -i Mask=none defocus=100 quality=100 method=1 --window 216,190,250,191"
    "CImgDefocus non-finite pixels, quality 4|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Filter=none -i Mask=none defocus=10 quality=4 --window 24,34,41,35"
    # Quality steps the rows of the Disc at Filter Shape 1 only: the Gaussian (Filter Shape 0) and
    # the Image filter use every row whatever Quality, so that the Gaussian of Defocus 10 at Quality
    # 4 is the one at Quality 100 (0.013675 at the centre), and a constant image stays constant,
    # with Use Input Channels too (one kernel per channel)
    "CImgDefocus filter shape 0, quality 4|net.sf.cimg.CImgDefocus|general|float|max=0.013675,0.013675,0.013675,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=10 filterShape=0 quality=4"
    "CImgDefocus filter shape 0, quality 4, constant|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.2,0.4,0.6,1+range=0.2,1||--frames 0 -i Source=solid:0.2,0.4,0.6,1 -i Filter=none -i Mask=none defocus=10 filterShape=0 quality=4"
    "CImgDefocus image, use input channels, quality 4, constant|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.2,0.4,0.6,1+range=0.2,1||--frames 0 -i Source=solid:0.2,0.4,0.6,1 -i Filter=file:convk.pfm -i Mask=none defocus=10 filterType=2 imageFilter=0 useInputChannels=1 quality=4"
    # Full Precision, Bladed, on an infinite pixel (hotimp64.pfm: +inf at (10,24), 1e6 at (32,24),
    # transparent black elsewhere): no FFT, with non-finite pixels too, so that row 29, which reads
    # both pixels, is never negative (the FFT's round-off on the 1e6 pixel gives about -19 there),
    # and the infinite pixel stays infinite
    "CImgDefocus full precision, bladed, non-finite pixels|net.sf.cimg.CImgDefocus|general|float|range=0,1e7||--frames 0 -i Source=file:hotimp64.pfm+hotimp64.alpha.pfm -i Filter=none -i Mask=none defocus=4 filterType=1 method=1 --window 15,29,64,30"
    "CImgDefocus full precision, bladed, at the infinite pixel|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=inf,inf,inf,0.031810||--frames 0 -i Source=file:hotimp64.pfm+hotimp64.alpha.pfm -i Filter=none -i Mask=none defocus=4 filterType=1 method=1 --window 10,24,11,25"
    # at render scale 0.5, the radius in pixels is half: Defocus 10 renders as Defocus 5 at scale 1
    # (0.009908), and the Quality row step follows the radius in pixels (Defocus 20, Quality 4: one
    # row in 2, as Defocus 10 at scale 1, 0.005844); a constant image stays constant
    "CImgDefocus scale 0.5|net.sf.cimg.CImgDefocus|general|float|max=0.009908,0.009908,0.009908,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=10 --scale 0.5"
    "CImgDefocus scale 0.5, quality 4|net.sf.cimg.CImgDefocus|general|float|max=0.005844,0.005844,0.005844,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Filter=none -i Mask=none defocus=20 quality=4 --scale 0.5"
    "CImgDefocus scale 0.5, quality 4, constant|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.2,0.4,0.6,1+range=0.2,1||--frames 0 -i Source=solid:0.2,0.4,0.6,1 -i Filter=none -i Mask=none defocus=20 quality=4 --scale 0.5"
    # a huge Defocus is clamped to a radius of 1000: it renders (a constant stays constant)
    "CImgDefocus huge defocus|net.sf.cimg.CImgDefocus|general|float|tol=1e-6+mean=0.2,0.4,0.6,1||--frames 0 -i Source=solid:0.2,0.4,0.6,1 -i Filter=none -i Mask=none defocus=1e300 --window 0,0,4,4"
)
