# shellcheck shell=bash
# The renders of IDistort, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the 2- and 4-tap filters, the same impulse: row 32 is the weight of the next pixel at d = 0.75, row 33
    # that of the current one, times the x weight of the current pixel at d = 0 (1, but 8/9 for Mitchell,
    # 2/3 for Parzen and 1/2 for Notch, which do not interpolate): the formulas of ofxsFilter.h. Transform
    # renders this translation in two separable passes; IDistort, with a constant UV of (0, -0.25) (uvOffset
    # subtracts 0.25), samples each pixel with ofxsFilterInterpolate2D (four channels at once, float RGBA)
    "IDistort Bilinear impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.75,0.75,0.75,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Bilinear clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Bilinear impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Bilinear clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Keys impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.86719,0.86719,0.86719,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Keys clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Keys impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.22656,0.22656,0.22656,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Keys clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Simon impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.87891,0.87891,0.87891,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Simon clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Simon impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.26172,0.26172,0.26172,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Simon clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Rifman impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.89062,0.89062,0.89062,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Rifman clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Rifman impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.29688,0.29688,0.29688,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Rifman clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Mitchell impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.69522,0.69522,0.69522,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Mitchell clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Mitchell impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.22762,0.22762,0.22762,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Mitchell clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Parzen impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.40799,0.40799,0.40799,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Parzen clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Parzen impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.21007,0.21007,0.21007,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Parzen clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Notch impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.24219,0.24219,0.24219,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Notch clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Notch impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.17969,0.17969,0.17969,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Notch clamp=0 --frames 0 --window 32,33,33,34"

    # Issue #554: in the general context, an RGB Source with a connected mask gives an RGB Output, with the
    # expected values. These plug-ins set the Output to the components of their inputs, so that a host
    # whose default differs from Support's (counting the mask or not) no longer makes them fail to render.
    # hostDemo's default and Support's agree (both leave the masks out), so these cases check the result,
    # not the plug-ins' own Output request: they pass with or without it.
    "IDistort RGB with mask|net.sf.openfx.IDistort|general|float|comps=RGB+mean=0.25,0.5,0.75||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,1#rgb -i UV=solid:0,0,0,1#rgb -i Mask=solid:1,1,1,1 --frames 0"

    # IDistort and STMap (#303), float (the UV input has the output depth, and only float UV values
    # are supported). Version 3 does not multiply the output by the UV alpha; version 2 (-m 2,
    # obsolete) does.
    "IDistort UV alpha|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0.5 -i Mask=none"
    "IDistort v2 UV alpha|net.sf.openfx.IDistort|general|float|mean=0.25,0.25,0.25,0.5||-m 2 -i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0.5 -i Mask=none"

    # Multiple clip PARs (#435): STMap sets the output PAR to that of UV (only on hosts that support
    # multiple clip PARs, not hostDemo), and reads Source in its own pixels; IDistort and LensDistortion
    # need a single PAR, so they don't set it
    "IDistort single clip PAR|net.sf.openfx.IDistort|general|float|multipar=false+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,1 -i Mask=none --frames 0"

    # Blur Channel B = 4 (square) pixels, across the edge of a 64-pixel checker at x=64: the pixels x=64
    # and 65 are white without blur (Blur Scale 0). The blur along x is 4 / PAR = 3.75 pixels (hostDemo's
    # PAR is 768/720), so with the Box filter (filter=1) the sampled area is 4.75 pixels wide: 2.875/4.75
    # and 3.875/4.75 white (mean 0.7105; version 2, in x pixels: 5 pixels wide, 3/5 and 4/5, mean 0.7).
    # The default Cubic filter is a separable kernel 4.75 pixels wide along x, at that exact width: the white part
    # of the normalized kernel weights gives a mean of 0.6983 (0.6922 with the scale rounded to 13/64, 4.923
    # pixels, as the tests/nuke reference does). tile: the render window matches the full render (the
    # UV RoI includes the pixels around the window).
    "IDistort blur box|net.sf.openfx.IDistort|general|float|tile+mean=0.7105,0.7105,0.7105,0.7105||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --frames 0 --window 64,10,66,20"
    "IDistort v2 blur box|net.sf.openfx.IDistort|general|float|mean=0.7,0.7,0.7,0.7||-m 2 -i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --frames 0 --window 64,10,66,20"
    "IDistort blur cubic|net.sf.openfx.IDistort|general|float|tile+tol=2e-3+mean=0.6983,0.6983,0.6983,0.6983||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 --frames 0 --window 64,10,66,20"

    # the same with a sub-pixel U of 0.3: U is in square pixels, so it moves the sample by 0.3 / PAR = 0.28125
    # pixels. The kernel is evaluated at the exact width and offset of each tap, which gives 0.7483 (the tests/nuke
    # reference rounds the scale to 13/64, which gives 0.7406, and the offsets to 1/64 steps of the kernel's unit
    # width, which gives 0.74503)
    "IDistort blur cubic sub-pixel|net.sf.openfx.IDistort|general|float|tile+tol=1e-4+mean=0.7483,0.7483,0.7483,0.7483||-i Source=checker:64 -i UV=solid:0.3,0,4,1 -i Mask=none channelBlur=2 --frames 0 --window 64,10,66,20"

    # a sheared footprint with a blur: V = 1440 x (ramp - 0.5), so dv/dX = 2, and the blur is 2 x the ramp
    # (about 1 pixel here). Each axis gets the length of its own row of the blurred footprint: along x, 1 + 0.91
    # (dx/dY is 0), which gives 0.1385 near this checker edge (the tests/nuke reference gives the longer row,
    # along y, its length hypot(1 + 0.97, 2), and x the footprint's area divided by it: 0.0797)
    "IDistort blur shear|net.sf.openfx.IDistort|general|float|tile+tol=1e-3+mean=0.1385,0.1385,0.1385,0.1385||-i Source=checker:16 -i UV=ramp -i Mask=none uvOffset=0.5,0.5 uvScale=0,1440 channelBlur=2 blurScale=2 --frames 0 --window 350,100,352,102"
    "IDistort blur scale 0|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 blurScale=0 filter=1 --frames 0 --window 64,10,66,20"
    # the blur is the Blur Channel times Blur Scale where that product is positive: -4 times -1 blurs as "blur box"
    # (4), and 4 times -1 does not blur
    "IDistort blur scale -1, negative blur|net.sf.openfx.IDistort|general|float|tile+mean=0.7105,0.7105,0.7105,0.7105||-i Source=checker:64 -i UV=solid:0,0,-4,1 -i Mask=none channelBlur=2 blurScale=-1 filter=1 --frames 0 --window 64,10,66,20"
    "IDistort blur scale -1, positive blur|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 blurScale=-1 filter=1 --frames 0 --window 64,10,66,20"

    # the same at render scale 0.5: the blur is in full-scale pixels, so the Box area is 1 + 1.875 pixels
    # wide at x=32 and 33 (the edge is at x=32): 1.9375/2.875 and 1 white (mean 0.837; 0.7 if the blur
    # ignored the scale)
    "IDistort blur scale 0.5|net.sf.openfx.IDistort|general|float|mean=0.837,0.837,0.837,0.837||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --scale 0.5 --frames 0 --window 32,5,34,10"

    # a huge blur (1e30, unpremultiplied by alpha 1e-30: inf without the clamp to the source size) is
    # finite: the average of the solid source, with the Box and the Cubic filters
    "IDistort blur huge|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 filter=1 --frames 0 --window 300,300,302,302"
    "IDistort blur huge cubic|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 --frames 0 --window 300,300,302,302"

    # a full-width band of 64 rows with that blur: the taps per pixel are bounded (at most 64 x 64,
    # or O(1) for Box). The Cubic band renders in about 5 s in a release build (the full frame, 9
    # times the rows, took 32 s, and 4.5 minutes in a debug build): maxsec=20 keeps the 4x margin of
    # the full frame's 120 s, for slower runners, and fails if the taps per pixel grow 4 times.
    "IDistort blur huge band|net.sf.openfx.IDistort|general|float|maxsec=20+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 --frames 0 --window 0,256,720,320"
    "IDistort blur huge box band|net.sf.openfx.IDistort|general|float|maxsec=20+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 filter=1 --frames 0 --window 0,256,720,320"

    # Box with a blur, Black Outside off (the default): the sampled area far outside the image (U = -1000)
    # repeats the edge pixels (a solid 0.5), it is not black
    "IDistort blur box outside|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:-1000,0,4,1 -i Mask=none channelBlur=2 filter=1 black_outside=0 --frames 0 --window 300,300,302,302"

    # a blur of 128 square pixels (a Cubic kernel 1 + 128/PAR = 121 pixels wide along x, with a tap every
    # 4 pixels, each the mean of its 4-pixel cell centred on the tap), 40 pixels right of the edge of a
    # 512-pixel checker at x=512: the white part of the kernel is 0.8034 (another width gives another value)
    "IDistort blur 128|net.sf.openfx.IDistort|general|float|tol=1e-3+mean=0.8034,0.8034,0.8034,0.8034||-i Source=checker:512 -i UV=solid:0,0,128,1 -i Mask=none channelBlur=2 --frames 0 --window 552,300,553,301"

    # the same blur at the edges of a solid white source: with Black Outside, 40 pixels right of the left edge, the
    # kernel reads the same white part as above (the black outside instead of the black square); without it
    # (edge repeat), near the lower-left corner, the cells across the edges read the repeated edge: white
    "IDistort blur 128 black outside|net.sf.openfx.IDistort|general|float|tol=1e-3+mean=0.8034,0.8034,0.8034,0.8034||-i Source=solid:1,1,1,1 -i UV=solid:0,0,128,1 -i Mask=none channelBlur=2 black_outside=1 --frames 0 --window 40,300,41,301"
    "IDistort blur 128 edge repeat|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 -i UV=solid:0,0,128,1 -i Mask=none channelBlur=2 black_outside=0 --frames 0 --window 40,40,41,41"
    # the same blur on a source with one infinite red pixel (infblur.pfm, at (600,400)): a kernel that covers it gives
    # an infinite red and keeps the other channels; one that misses it (about 560 pixels away, beyond its 260-pixel
    # reach) gives the finite mean
    "IDistort blur 128 infinite pixel covered|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=inf,0.5,0.5,1||--nonfinite-inputs -i Source=file:infblur.pfm -i UV=solid:0,0,128,1 -i Mask=none channelBlur=2 --frames 0 --window 600,400,601,401"
    "IDistort blur 128 infinite pixel missed|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.5,0.5,0.5,1||--nonfinite-inputs -i Source=file:infblur.pfm -i UV=solid:0,0,128,1 -i Mask=none channelBlur=2 --frames 0 --window 40,40,41,41"
    # a full-width band of 64 rows with that blur on a 1-pixel checker (64 x 64 cells per pixel, with strides of 8
    # along x and 9 along y): the cells' sums come from the summed-area table read once at each of their shared
    # corners. The run takes about 3 s in a release build on one thread on the shared Mac, where master's separate
    # reads of each cell's four corners took 13 s. maxsec=12 keeps a 4x margin for slower runners: it catches that
    # regression on the shared Mac only; CI's runners, about 3 times faster, catch only a larger one
    "IDistort blur 128 band|net.sf.openfx.IDistort|general|float|maxsec=12+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 -i UV=solid:0,0,128,1 -i Mask=none channelBlur=2 --frames 0 --window 0,256,720,320"

    # a blur of 64 square pixels on a 1-pixel checker: the kernel (61 pixels wide along x, 65 along y) is
    # sampled every 2 x 3 pixels, each tap the mean of its 2x3 cell (a summed-area table), so the output is
    # 0.5 everywhere (point samples every 2 pixels would read only white or only black)
    "IDistort blur 64 checker 1|net.sf.openfx.IDistort|general|float|range=0.499,0.501+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 -i UV=solid:0,0,64,1 -i Mask=none channelBlur=2 --frames 0 --window 200,200,232,232"

    # Deringing (in version 3; Clamp in version 2) with Black Outside: at x=0, a Rifman kernel 1 + 8/PAR = 8.5
    # pixels wide reads 0.5588 of white (0.5625 with its scale rounded to 8/64: 8 pixels) (the rest is the black
    # outside), and the clamp to the values read (black included) keeps it
    "IDistort blur deringing black outside|net.sf.openfx.IDistort|general|float|tol=2e-3+mean=0.5588,0.5588,0.5588,0.5588||-i Source=solid:1,1,1,1 -i UV=solid:0,0,8,1 -i Mask=none channelBlur=2 filter=6 deringing=1 black_outside=1 --frames 0 --window 0,100,1,101"

    # Deringing (in version 3; Clamp in version 2) with the separable blur: Rifman's negative lobes would ring
    # around the edges; clamped, the values are within the source's [0, 1]
    "IDistort blur deringing|net.sf.openfx.IDistort|general|float|range=0,1||-i Source=checker:16 -i UV=solid:0,0,6,1 -i Mask=none channelBlur=2 filter=6 deringing=1 --frames 0 --window 40,40,120,120"

    # a blur that varies (blur = 8 x the ramp), rendered in a window: the tile matches the full render
    "IDistort blur ramp tile|net.sf.openfx.IDistort|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none channelBlur=2 blurScale=8 --frames 0 --window 100,100,300,250"

    # a blur that varies (B of the ramp x 40: about 20 here, 40 at the right edge) with large UV gradients
    # (U and V = 14400 x (ramp - 0.5): du/dx = dv/dx = 20), on a 1-pixel checker: the kernels here are about
    # 80 taps wide along x and y (the samples stay inside the image here), so they are strided (2 x 2 cells). Cells
    # read 0.5 (point taps with a stride of 2 would read one colour of the checker: 0 or 1), and the tile
    # matches the full render, whatever blur the rest of the frame has.
    "IDistort blur stride tile|net.sf.openfx.IDistort|general|float|tile+range=0.45,0.55+tol=0.02+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 -i UV=ramp -i Mask=none uvOffset=0.5,0.5 uvScale=14400,14400 channelBlur=2 blurScale=40 --frames 0 --window 350,200,370,230"

    # Premultiplied (unpremultUV) with a UV alpha of 0: no UV, transparent black (version 3; version 2 multiplies by 0)
    "IDistort unpremult alpha 0|net.sf.openfx.IDistort|general|float|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0 -i Mask=none unpremultUV=1 --frames 0"

    # Premultiplied with a fractional UV alpha (#271): the UV values, premultiplied by 0.25, are divided by it
    # (exactly: a power of two), so these sample as "IDistort sub-pixel U through the PAR" below and "STMap
    # sub-pixel" in STMap.sh (unchecked: 0.25 x the offset or position)
    "IDistort premultiplied alpha 0.25|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0.08,0,0,0.25 -i Mask=none unpremultUV=1 filter=2 --frames 0 --window 63,10,64,11"

    # STMap and IDistort 3 without a blur (#302): where the UV map minifies (U scaled by 3.3, a ramp UV: 3.3
    # source pixels per output pixel along x), the filter's kernel is stretched over the footprint, so a
    # one-pixel checker averages to about 0.5 (supersampling gave up to 0.12 away from it); tiled renders are
    # the same as the full render. Version 2 (obsolete) is unchanged.
    "IDistort minify|net.sf.openfx.IDistort|general|float|range=0.45,0.55||-i Source=checker:1 -i UV=ramp -i Mask=none uvScale=1650,0 --frames 0 --window 50,250,150,260"
    "IDistort minify tile|net.sf.openfx.IDistort|general|float|nonconst+tile||-i Source=checker:3 -i UV=ramp -i Mask=none uvScale=1650,300 filter=Keys --frames 0 --window 60,200,160,300"

    # IDistort 3.0 takes U in square pixels: U = 4 moves by 4/PAR = 3.75 pixels along x, so with the
    # Bilinear filter (filter=2) pixel 60 samples x = 64.25, 0.75 white; version 2 samples 64.5, white
    "IDistort U square pixels|net.sf.openfx.IDistort|general|float|mean=0.75,0.75,0.75,0.75||-i Source=checker:64 -i UV=solid:4,0,0,1 -i Mask=none filter=2 --frames 0 --window 60,10,61,11"
    "IDistort v2 U pixels|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-m 2 -i Source=checker:64 -i UV=solid:4,0,0,1 -i Mask=none filter=2 --frames 0 --window 60,10,61,11"

    # IDistort 3.0 without a blur samples at the exact position (the tests/nuke reference rounds it to 1/64
    # pixel, a precision limit not copied). V = 0.3: pixel 63 (black, white above) samples y = 63.8, so Bilinear
    # (filter=2) gives 0.3, as version 2.
    "IDistort sub-pixel|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"
    "IDistort v2 sub-pixel|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-m 2 -i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"

    # U = 0.32 is divided by the PAR (16/15): pixel 63 (black, white on its right) samples x = 63.8; and at
    # --scale 0.5, V = 0.6 is 0.3 pixel: pixel 31 (the edge is at 32) samples y = 31.8
    "IDistort sub-pixel U through the PAR|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0.32,0,0,1 -i Mask=none filter=2 --frames 0 --window 63,10,64,11"
    "IDistort sub-pixel scale 0.5|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.6,0,1 -i Mask=none filter=2 --scale 0.5 --frames 0 --window 5,31,6,32"

    # Box (filter=1) where the map magnifies averages the pixel's area: pixel 63 samples y = 63.8, so 0.3, as
    # version 2
    "IDistort box magnified|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=1 --frames 0 --window 10,63,11,64"
    "IDistort v2 box magnified|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-m 2 -i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=1 --frames 0 --window 10,63,11,64"

    # Box at a finite position with an infinite footprint (uvjinf.pfm, pixel (4,20)): the per-pixel interpolation,
    # where boxBlurSample got an infinite box (and version 2's ofxsFilterInterpolate2DSuper an infinite area); the
    # white pixel at the position (master's version 2 rendered the same, so this only guards the result)
    "IDistort box infinite footprint|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=1,1,1,1||-i Source=checker:16 -i UV=file:uvjinf.pfm -i Mask=none uvScale=1e300,1e300 filter=1 --frames 0 --window 4,20,5,21"
    "IDistort v2 box infinite footprint|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=1,1,1,1||-m 2 -i Source=checker:16 -i UV=file:uvjinf.pfm -i Mask=none uvScale=1e300,1e300 filter=1 --frames 0 --window 4,20,5,21"

    # a huge blur (3e38 at Blur Scale 100) with Box: capped at the largest blur (twice the source's size), the
    # mean of the frame around the pixel, its repeated edges included (finite)
    "IDistort box blur huge|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.4051634,0.4051634,0.4051634,0.4051634||-i Source=checker:16 -i UV=solid:0,0.3,3e38,1 -i Mask=none filter=1 channelBlur=2 blurScale=100 --frames 0 --window 19,19,22,22"
    # the same blur with Cubic (the separable blur): its kernel is the blur plus one pixel, capped at twice the
    # source's size plus one pixel (a blur capped at the source's size gave a narrower kernel)
    "IDistort cubic blur huge|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.4028087,0.4028087,0.4028087,0.4028087||-i Source=checker:16 -i UV=solid:0,0.3,3e38,1 -i Mask=none channelBlur=2 blurScale=100 --frames 0 --window 19,19,22,22"

    # Impulse (filter=0) takes the pixel that contains the position plus 1e-4 pixel (#467), a tie-break for
    # float UV maps aimed at pixel edges: V = 0.49995 samples y = 63.99995, which takes pixel 64 (white), and
    # V = 0.495 samples y = 63.995, which takes pixel 63 (black), as version 2
    "IDistort impulse tie-break at an edge|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-i Source=checker:64 -i UV=solid:0,0.49995,0,1 -i Mask=none filter=0 --frames 0 --window 10,63,11,64"
    "IDistort impulse near an edge|net.sf.openfx.IDistort|general|float|mean=0,0,0,0||-i Source=checker:64 -i UV=solid:0,0.495,0,1 -i Mask=none filter=0 --frames 0 --window 10,63,11,64"
    "IDistort v2 impulse near an edge|net.sf.openfx.IDistort|general|float|mean=0,0,0,0||-m 2 -i Source=checker:64 -i UV=solid:0,0.495,0,1 -i Mask=none filter=0 --frames 0 --window 10,63,11,64"

    # #539: hostDemo --transform-edges=N folds the edge handling of an upstream transform into the Source
    # clip (1 Black Outside, 2 Extend Edges, 0 none). GodRays, STMap, IDistort and LensDistortion follow it,
    # over their own Black Outside: 1 renders as Black Outside on, 2 as off, 0 keeps their setting. Full
    # frames, where the edges show. On such a host, LensDistortion's RoD always has the 1-pixel margin of
    # Black Outside (the fold is only known from the fetched image, after the RoD), which the folded value
    # fills: with 2, the edge pixels repeat there (0.4343, where Black Outside off on another host gives 0.4365).
    # GodRays 2 renders tiles: these means are over the project.
    "IDistort folded Black Outside, own Black Outside off|net.sf.openfx.IDistort|general|float|tol=0.001+mean=0.36979,0.36979,0.36979,0.36979||-i Source=checker:32 -i UV=solid:200,0,0,1 -i Mask=none black_outside=0 --transform-edges=1 --frames 0"
    "IDistort folded Extend Edges, own Black Outside on|net.sf.openfx.IDistort|general|float|tol=0.001+mean=0.5,0.5,0.5,0.5||-i Source=checker:32 -i UV=solid:200,0,0,1 -i Mask=none black_outside=1 --transform-edges=2 --frames 0"
    "IDistort folded none, own Black Outside on|net.sf.openfx.IDistort|general|float|tol=0.001+mean=0.36979,0.36979,0.36979,0.36979||-i Source=checker:32 -i UV=solid:200,0,0,1 -i Mask=none black_outside=1 --transform-edges=0 --frames 0"

    # With the multiplane suites, Color.R of an Alpha-only UV input (SupportExt#465): its alpha in version 2, as
    # in Natron 2.5.0, whose projects load it, and 0 in version 3, since the input has no red. Alpha from UV set
    # to Color.R: version 2 multiplies the output by it (0.5); version 3, with Premultiplied, gives transparent
    # black where it is 0. U (Color.R) moves the solid Source by half a pixel or not at all, inside the window.
    "IDistort v2 multiplane alpha-only UV, R is alpha|net.sf.openfx.IDistort|general|float|mean=0.25,0.25,0.25,0.5||-m 2 --multiplane -i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.9,0.8,0.7,0.5#alpha -i Mask=none channelA=Color.R --frames 0 --window 100,100,110,110"
    "IDistort multiplane alpha-only UV, R is 0|net.sf.openfx.IDistort|general|float|mean=0,0,0,0||--multiplane -i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.9,0.8,0.7,0.5#alpha -i Mask=none channelA=Color.R unpremultUV=1 --frames 0 --window 100,100,110,110"

    # Clamp (#571): in the current version it sets the negative values to 0 and keeps the overshoot of Rifman
    # above 1 (max 1.3311); Deringing limits it to the range of the nearby source values; the obsolete version
    # 2 keeps the Clamp of Natron 2.5.0, which also limits it (max 1)
    "IDistort clamp keeps the overshoot|net.sf.openfx.IDistort|general|float|range=0,1.5+tol=1e-3+max=1.3311,1.3311,1.3311,1.3311||-i Source=checker:3 -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0.3,0.6 filter=Rifman clamp=1 --frames 0"
    "IDistort deringing|net.sf.openfx.IDistort|general|float|range=0,1.0001||-i Source=checker:3 -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0.3,0.6 filter=Rifman clamp=0 deringing=1 --frames 0"
    "IDistort 2 clamp|net.sf.openfx.IDistort|general|float|range=0,1.0001||-m 2 -i Source=checker:3 -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0.3,0.6 filter=Rifman clamp=1 --frames 0"
    # IDistort 2's Clamp (to the range of the values read) on the blur: within the source's [0, 1]
    "IDistort 2 blur clamp|net.sf.openfx.IDistort|general|float|range=0,1||-m 2 -i Source=checker:16 -i UV=solid:0,0,6,1 -i Mask=none channelBlur=2 filter=6 clamp=1 --frames 0 --window 40,40,120,120"
)
