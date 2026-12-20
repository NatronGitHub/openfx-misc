# shellcheck shell=bash
# The renders of STMap, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Issue #554: in the general context, an RGB Source with a connected mask gives an RGB Output, with the
    # expected values. These plug-ins set the Output to the components of their inputs, so that a host
    # whose default differs from Support's (counting the mask or not) no longer makes them fail to render.
    # hostDemo's default and Support's agree (both leave the masks out), so these cases check the result,
    # not the plug-ins' own Output request: they pass with or without it.
    "STMap RGB with mask|net.sf.openfx.STMap|general|float|comps=RGB+mean=0.25,0.5,0.75||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,1#rgb -i UV=solid:0.5,0.5,0,1#rgb -i Mask=solid:1,1,1,1 --frames 0"

    # IDistort and STMap (#303), float (the UV input has the output depth, and only float UV values
    # are supported). Version 3 does not multiply the output by the UV alpha; version 2 (-m 2,
    # obsolete) does.
    "STMap UV alpha|net.sf.openfx.STMap|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.5,0.5,0,0.5 -i Mask=none"
    "STMap v2 UV alpha|net.sf.openfx.STMap|general|float|mean=0.25,0.25,0.25,0.5||-m 2 -i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.5,0.5,0,0.5 -i Mask=none"

    # Multiple clip PARs (#435): STMap sets the output PAR to that of UV (only on hosts that support
    # multiple clip PARs, not hostDemo), and reads Source in its own pixels; IDistort and LensDistortion
    # need a single PAR, so they don't set it
    "STMap multiple clip PARs|net.sf.openfx.STMap|general|float|multipar=true+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.5,0.5,0,1 -i Mask=none --frames 0"

    # Premultiplied (unpremultUV) with a UV alpha of 0: no UV, transparent black (version 3; version 2 multiplies by 0)
    "STMap unpremult alpha 0|net.sf.openfx.STMap|general|float|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0 -i Mask=none unpremultUV=1 --frames 0"

    # Premultiplied with a fractional UV alpha (#271): the UV values, premultiplied by 0.25, are divided by it
    # (exactly: a power of two), so these sample as "STMap sub-pixel" below and "IDistort sub-pixel U through
    # the PAR" in IDistort.sh (unchecked: 0.25 x the offset or position)
    "STMap premultiplied alpha 0.25|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0.300003,0.300003,0.300003,0.300003||-i Source=checker:64 -i UV=solid:0.00364583325,0.0276909725,0,0.25 -i Mask=none unpremultUV=1 filter=2 --frames 0 --window 10,63,11,64"

    # STMap and IDistort 3 without a blur (#302): where the UV map minifies (U scaled by 3.3, a ramp UV: 3.3
    # source pixels per output pixel along x), the filter's kernel is stretched over the footprint, so a
    # one-pixel checker averages to about 0.5 (supersampling gave up to 0.12 away from it); tiled renders are
    # the same as the full render. Version 2 (obsolete) is unchanged.
    "STMap minify|net.sf.openfx.STMap|general|float|range=0.45,0.55||-i Source=checker:1 -i UV=ramp -i Mask=none uvScale=3.3,1 --frames 0 --window 50,250,150,260"
    "STMap minify tile|net.sf.openfx.STMap|general|float|nonconst+tile||-i Source=checker:3 -i UV=ramp -i Mask=none uvScale=3.3,1 filter=Keys --frames 0 --window 60,200,160,300"

    # STMap 3.0 likewise: V = 0.11076389 samples y = 576 V = 63.800003, so 0.300003, as version 2
    "STMap sub-pixel|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0.300003,0.300003,0.300003,0.300003||-i Source=checker:64 -i UV=solid:0.014583333,0.11076389,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"
    "STMap v2 sub-pixel|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0.300003,0.300003,0.300003,0.300003||-m 2 -i Source=checker:64 -i UV=solid:0.014583333,0.11076389,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"

    # Box (no blur) at a NaN position with a footprint of one pixel (stnan.pfm): the pixels render as with the other
    # filters, where ofxsFilterInterpolate2DSuper's Box integrated a NaN area (a debug build asserts, a release build
    # left the 9 pixels unwritten); in every version. Version 3 (Black Outside off by default) gives the edge pixel,
    # version 2 (on) black
    "STMap box NaN position|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0.3333333,0.3333333,0.3333333,0.3333333||-i Source=checker:16 -i UV=file:stnan.pfm -i Mask=none uvScale=1e300,1 wrapU=1 filter=1 --frames 0 --window 19,19,22,22"
    "STMap v2 box NaN position|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0,0,0,0||-m 2 -i Source=checker:16 -i UV=file:stnan.pfm -i Mask=none uvScale=1e300,1 wrapU=1 filter=1 --frames 0 --window 19,19,22,22"

    # where the map minifies, Box is the mean over the footprint: a tile matches the full render
    "STMap minify tile box|net.sf.openfx.STMap|general|float|nonconst+tile||-i Source=checker:3 -i UV=ramp -i Mask=none uvScale=3.3,1 filter=1 --frames 0 --window 60,200,160,300"

    # where the map minifies (#302), the kernel is stretched over the footprint: U = 3 (ramp - 0.0001), so
    # pixel 100 samples x = 301.284 with a footprint of 3 pixels, on checker:2 (V = 0: the bottom row, repeated
    # below), with the kernel read at the exact width and arguments (0.400798 with the width rounded to 64/21 and the
    # arguments to 1/64; 0.402444 with only the width rounded)
    "STMap minify 3 value|net.sf.openfx.STMap|general|float|tol=1e-5+mean=0.394667,0.394667,0.394667,0.394667||-i Source=checker:2 -i UV=ramp -i Mask=none uvScale=3,0 uvOffset=0.0001,0 black_outside=0 --frames 0 --window 100,10,101,11"

    # #539: hostDemo --transform-edges=N folds the edge handling of an upstream transform into the Source
    # clip (1 Black Outside, 2 Extend Edges, 0 none). GodRays, STMap, IDistort and LensDistortion follow it,
    # over their own Black Outside: 1 renders as Black Outside on, 2 as off, 0 keeps their setting. Full
    # frames, where the edges show. On such a host, LensDistortion's RoD always has the 1-pixel margin of
    # Black Outside (the fold is only known from the fetched image, after the RoD), which the folded value
    # fills: with 2, the edge pixels repeat there (0.4343, where Black Outside off on another host gives 0.4365).
    # GodRays 2 renders tiles: these means are over the project.
    "STMap folded Black Outside, own Black Outside off|net.sf.openfx.STMap|general|float|tol=0.001+mean=0.26663,0.26663,0.26663,0.26663||-i Source=checker:32 -i UV=ramp -i Mask=none uvOffset=0.5,0 black_outside=0 --transform-edges=1 --frames 0"
    "STMap folded Extend Edges, own Black Outside on|net.sf.openfx.STMap|general|float|tol=0.001+mean=0.48889,0.48889,0.48889,0.48889||-i Source=checker:32 -i UV=ramp -i Mask=none uvOffset=0.5,0 black_outside=1 --transform-edges=2 --frames 0"
    "STMap folded none, own Black Outside on|net.sf.openfx.STMap|general|float|tol=0.001+mean=0.26663,0.26663,0.26663,0.26663||-i Source=checker:32 -i UV=ramp -i Mask=none uvOffset=0.5,0 black_outside=1 --transform-edges=0 --frames 0"

    # With the multiplane suites, Color.R of an Alpha-only UV input (SupportExt#465): its alpha in version 2, as
    # in Natron 2.5.0, whose projects load it, and 0 in version 3, since the input has no red. Alpha from UV set
    # to Color.R: version 2 multiplies the output by it (0.5); version 3, with Premultiplied, gives transparent
    # black where it is 0. V reads Color.A (0.5), so that the solid Source is sampled inside.
    "STMap v2 multiplane alpha-only UV, R is alpha|net.sf.openfx.STMap|general|float|mean=0.25,0.25,0.25,0.5||-m 2 --multiplane -i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.9,0.8,0.7,0.5#alpha -i Mask=none channelV=Color.A channelA=Color.R --frames 0 --window 100,100,110,110"
    "STMap multiplane alpha-only UV, R is 0|net.sf.openfx.STMap|general|float|mean=0,0,0,0||--multiplane -i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.9,0.8,0.7,0.5#alpha -i Mask=none channelV=Color.A channelA=Color.R unpremultUV=1 --frames 0 --window 100,100,110,110"

    # Clamp (#571): in the current version it sets the negative values to 0 and keeps the overshoot of Rifman
    # above 1 (max 1.147); Deringing limits it to the range of the nearby source values; the obsolete version
    # 2 keeps the Clamp of Natron 2.5.0, which also limits it (max 1)
    "STMap clamp keeps the overshoot|net.sf.openfx.STMap|general|float|range=0,1.5+tol=1e-3+max=1.147,1.147,1.147,1.147||-i Source=checker:3 -i UV=ramp -i Mask=none filter=Rifman clamp=1 --frames 0"
    "STMap deringing|net.sf.openfx.STMap|general|float|range=0,1.0001||-i Source=checker:3 -i UV=ramp -i Mask=none filter=Rifman clamp=0 deringing=1 --frames 0"
    "STMap 2 clamp|net.sf.openfx.STMap|general|float|range=0,1.0001||-m 2 -i Source=checker:3 -i UV=ramp -i Mask=none filter=Rifman clamp=1 --frames 0"
)
