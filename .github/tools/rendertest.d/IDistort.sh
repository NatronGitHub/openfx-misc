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
    "IDistort blur box|net.sf.openfx.IDistort|general|float|tile+mean=0.7105,0.7105,0.7105,0.7105||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --frames 0 --window 64,10,66,20"
    "IDistort v2 blur box|net.sf.openfx.IDistort|general|float|mean=0.7,0.7,0.7,0.7||-m 2 -i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --frames 0 --window 64,10,66,20"
    "IDistort blur cubic|net.sf.openfx.IDistort|general|float|tile+tol=2e-3+mean=0.6983,0.6983,0.6983,0.6983||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 --frames 0 --window 64,10,66,20"

    # the same with a sub-pixel U of 0.3: U is in square pixels, so it moves the sample by 0.3 / PAR = 0.28125
    # pixels. The kernel is evaluated at the exact width and offset of each tap, which gives 0.7483 (the tests/nuke
    # reference rounds the scale to 13/64, which gives 0.7406, and the offsets to 1/64 steps of the kernel's unit
    # width, which gives 0.74503)
    "IDistort blur cubic sub-pixel|net.sf.openfx.IDistort|general|float|tile+tol=1e-4+mean=0.7483,0.7483,0.7483,0.7483||-i Source=checker:64 -i UV=solid:0.3,0,4,1 -i Mask=none channelBlur=2 --frames 0 --window 64,10,66,20"
    "IDistort blur shear|net.sf.openfx.IDistort|general|float|tile+tol=1e-3+mean=0.1385,0.1385,0.1385,0.1385||-i Source=checker:16 -i UV=ramp -i Mask=none uvOffset=0.5,0.5 uvScale=0,1440 channelBlur=2 blurScale=2 --frames 0 --window 350,100,352,102"
    "IDistort blur scale 0|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 blurScale=0 filter=1 --frames 0 --window 64,10,66,20"
    "IDistort blur scale 0.5|net.sf.openfx.IDistort|general|float|mean=0.837,0.837,0.837,0.837||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --scale 0.5 --frames 0 --window 32,5,34,10"
    "IDistort blur huge|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 filter=1 --frames 0 --window 300,300,302,302"
    "IDistort blur huge cubic|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 --frames 0 --window 300,300,302,302"
    "IDistort blur huge band|net.sf.openfx.IDistort|general|float|maxsec=20+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 --frames 0 --window 0,256,720,320"
    "IDistort blur huge box band|net.sf.openfx.IDistort|general|float|maxsec=20+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 filter=1 --frames 0 --window 0,256,720,320"
    "IDistort blur box outside|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:-1000,0,4,1 -i Mask=none channelBlur=2 filter=1 black_outside=0 --frames 0 --window 300,300,302,302"
    "IDistort blur 128|net.sf.openfx.IDistort|general|float|tol=1e-3+mean=0.8034,0.8034,0.8034,0.8034||-i Source=checker:512 -i UV=solid:0,0,128,1 -i Mask=none channelBlur=2 --frames 0 --window 552,300,553,301"
    "IDistort blur 64 checker 1|net.sf.openfx.IDistort|general|float|range=0.499,0.501+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 -i UV=solid:0,0,64,1 -i Mask=none channelBlur=2 --frames 0 --window 200,200,232,232"
    "IDistort blur clamp black outside|net.sf.openfx.IDistort|general|float|tol=2e-3+mean=0.5588,0.5588,0.5588,0.5588||-i Source=solid:1,1,1,1 -i UV=solid:0,0,8,1 -i Mask=none channelBlur=2 filter=6 clamp=1 black_outside=1 --frames 0 --window 0,100,1,101"
    "IDistort blur clamp|net.sf.openfx.IDistort|general|float|range=0,1||-i Source=checker:16 -i UV=solid:0,0,6,1 -i Mask=none channelBlur=2 filter=6 clamp=1 --frames 0 --window 40,40,120,120"
    "IDistort blur ramp tile|net.sf.openfx.IDistort|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none channelBlur=2 blurScale=8 --frames 0 --window 100,100,300,250"
    "IDistort blur stride tile|net.sf.openfx.IDistort|general|float|tile+range=0.45,0.55+tol=0.02+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 -i UV=ramp -i Mask=none uvOffset=0.5,0.5 uvScale=14400,14400 channelBlur=2 blurScale=40 --frames 0 --window 350,200,370,230"
    "IDistort unpremult alpha 0|net.sf.openfx.IDistort|general|float|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0 -i Mask=none unpremultUV=1 --frames 0"
    "IDistort premultiplied alpha 0.25|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0.08,0,0,0.25 -i Mask=none unpremultUV=1 filter=2 --frames 0 --window 63,10,64,11"
    "IDistort minify|net.sf.openfx.IDistort|general|float|range=0.45,0.55||-i Source=checker:1 -i UV=ramp -i Mask=none uvScale=1650,0 --frames 0 --window 50,250,150,260"
    "IDistort minify tile|net.sf.openfx.IDistort|general|float|nonconst+tile||-i Source=checker:3 -i UV=ramp -i Mask=none uvScale=1650,300 filter=Keys --frames 0 --window 60,200,160,300"
    "IDistort U square pixels|net.sf.openfx.IDistort|general|float|mean=0.75,0.75,0.75,0.75||-i Source=checker:64 -i UV=solid:4,0,0,1 -i Mask=none filter=2 --frames 0 --window 60,10,61,11"
    "IDistort v2 U pixels|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-m 2 -i Source=checker:64 -i UV=solid:4,0,0,1 -i Mask=none filter=2 --frames 0 --window 60,10,61,11"
    "IDistort sub-pixel|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"
    "IDistort v2 sub-pixel|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-m 2 -i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"
    "IDistort sub-pixel U through the PAR|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0.32,0,0,1 -i Mask=none filter=2 --frames 0 --window 63,10,64,11"
    "IDistort sub-pixel scale 0.5|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.6,0,1 -i Mask=none filter=2 --scale 0.5 --frames 0 --window 5,31,6,32"
    "IDistort box magnified|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=1 --frames 0 --window 10,63,11,64"
    "IDistort v2 box magnified|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-m 2 -i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=1 --frames 0 --window 10,63,11,64"
    "IDistort box infinite footprint|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=1,1,1,1||-i Source=checker:16 -i UV=file:uvjinf.pfm -i Mask=none uvScale=1e300,1e300 filter=1 --frames 0 --window 4,20,5,21"
    "IDistort v2 box infinite footprint|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=1,1,1,1||-m 2 -i Source=checker:16 -i UV=file:uvjinf.pfm -i Mask=none uvScale=1e300,1e300 filter=1 --frames 0 --window 4,20,5,21"
    "IDistort box blur huge|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.3870393,0.3870393,0.3870393,0.3870393||-i Source=checker:16 -i UV=solid:0,0.3,3e38,1 -i Mask=none filter=1 channelBlur=2 blurScale=100 --frames 0 --window 19,19,22,22"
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
)
