# shellcheck shell=bash
# The renders of LensDistortion, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # LensDistortion 3DE Anamorphic 4 with zero coefficients: Squeeze 1 (the default) is an
    # identity, another squeeze is not (issue #326; it tested Squeeze 0)
    "LensDistortion 3DE Anamorphic 4 default|net.sf.openfx.LensDistortion|general|*|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 model=6"
    "LensDistortion 3DE Anamorphic 4 squeeze 2|net.sf.openfx.LensDistortion|general|float|notidentity||-i Source=checker:16 model=6 tde4_Squeeze_X=2 direction=0"

    # Squeeze-X 0 maps the image to its center column: the RoI (Distort) and the RoD (Undistort)
    # are zero-wide before their margin, which aborted debug builds (issue #336). Distort: each
    # output pixel samples the center column of the source, so the output is the solid colour
    "LensDistortion 3DE Anamorphic 4 squeeze 0|net.sf.openfx.LensDistortion|general|*|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 model=6 tde4_Squeeze_X=0 direction=0"
    "LensDistortion 3DE Anamorphic 4 squeeze 0 undistort|net.sf.openfx.LensDistortion|general|float|notidentity||-i Source=checker:16 model=6 tde4_Squeeze_X=0 direction=1"

    # Issue #554: in the general context, an RGB Source with a connected mask gives an RGB Output, with the
    # expected values. These plug-ins set the Output to the components of their inputs, so that a host
    # whose default differs from Support's (counting the mask or not) no longer makes them fail to render.
    # hostDemo's default and Support's agree (both leave the masks out), so these cases check the result,
    # not the plug-ins' own Output request: they pass with or without it.
    "LensDistortion RGB with mask|net.sf.openfx.LensDistortion|general|*|comps=RGB+mean=0.25,0.5,0.75||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,1#rgb -i Mask=solid:1,1,1,1 --frames 0"

    # Without Source, Output Mode STMap with the default parameters is the identity UV map over the project
    # format (hostDemo's: 720x576 pixels), at the pixel centres: u = (x + 0.5) / 720, v = (y + 0.5) / 576, blue
    # and alpha 1 (STMap's help suggests it)
    "LensDistortion STMap without Source|net.sf.openfx.LensDistortion|general|float|bounds=0,0,720,576+mean=0.5,0.5,1,1+tol=1e-6||-i Source=none -i Mask=none outputMode=STMap --frames 0"
    "LensDistortion STMap without Source, pixel centres|net.sf.openfx.LensDistortion|general|float|mean=0.001388889,0.001736111,1,1+tol=1e-8||-i Source=none -i Mask=none outputMode=STMap --frames 0 --window 0,0,2,2"
    # With a Source, the map is over the Source's format (impulse.pfm: 64x48), at the pixel centres
    "LensDistortion STMap of a Source|net.sf.openfx.LensDistortion|general|float|mean=0.5,0.5,1,1+tol=1e-6||-i Source=file:impulse.pfm -i Mask=none outputMode=STMap --frames 0 --window 0,0,64,48"
    "LensDistortion STMap of a Source, pixel centres|net.sf.openfx.LensDistortion|general|float|mean=0.015625,0.020833333,1,1+tol=1e-8||-i Source=file:impulse.pfm -i Mask=none outputMode=STMap --frames 0 --window 0,0,2,2"

    # LensDistortion 5 (#302): Direction defaults to Undistort (version 4, obsolete: Distort). The
    # STMap output of the Nuke model with K1 0.05 and the center at 0.5,0, in the window x 100-200, y
    # 250-330: mean u 0.1692 (Undistort) or 0.2401 (Distort).
    "LensDistortion default undistort|net.sf.openfx.LensDistortion|general|float|mean=0.1692,0.5037,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 outputMode=STMap --frames 0 --window 100,250,200,330"

    # LensDistortion 5: with the Lens Spherical (the default), Squeeze, Twist, Scale and Asymmetric have no effect,
    # as in the tests/nuke reference (the cases below set Anamorphic, lens=1)
    "LensDistortion spherical lens ignores squeeze|net.sf.openfx.LensDistortion|general|float|mean=0.1692,0.5037,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 anamorphicSqueeze=2 anamorphicTwist=30 anamorphicScale=1.5,1 asymmetricDistortion=0.1,0.05 outputMode=STMap --frames 0 --window 100,250,200,330"

    # a spherical lens with K1 and K2 at 0 is an identity, whatever its anamorphic parameters
    "LensDistortion spherical lens k 0 identity|net.sf.openfx.LensDistortion|general|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=checker:16 anamorphicSqueeze=2 anamorphicTwist=30 anamorphicScale=1.5,1 asymmetricDistortion=0.1,0.05 --frames 0"
    "LensDistortion 4 default distort|net.sf.openfx.LensDistortion|general|float|mean=0.2401,0.5033,1,1||-m 4 -i Source=checker:16 k1=0.05 center=0.5,0 outputMode=STMap --frames 0 --window 100,250,200,330"

    # LensDistortion 5 Twist 30 and Scale 1.5,1 (no radial distortion, center 0.5,0, Distort): the STMap is
    # the scale along the twisted axes about the center, mean u 0.0116 and v 0.3521 in the same window
    "LensDistortion twist scale|net.sf.openfx.LensDistortion|general|float|mean=0.0116,0.3521,1,1||-i Source=checker:16 center=0.5,0 anamorphicTwist=30 anamorphicScale=1.5,1 direction=0 outputMode=STMap --frames 0 --window 100,250,200,330 lens=1"

    # Undistort (the default) with Twist and Scale: K1 0.05, center 0.5,0, in the same window, mean u, v
    # -0.0598, 1.1396 (Twist 45, Scale 2,0.5) and 0.2538, 0.5700 (Twist 20, Scale 1.2,0.9); the linear part
    # is inverted in closed form (Newton alone did not converge with Twist 45 and Scale 2,0.5)
    "LensDistortion undistort twist 45 scale 2,0.5|net.sf.openfx.LensDistortion|general|float|mean=-0.0598,1.1396,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 anamorphicTwist=45 anamorphicScale=2,0.5 outputMode=STMap --frames 0 --window 100,250,200,330 lens=1"
    "LensDistortion undistort twist 20 scale 1.2,0.9|net.sf.openfx.LensDistortion|general|float|mean=0.2538,0.57,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 anamorphicTwist=20 anamorphicScale=1.2,0.9 outputMode=STMap --frames 0 --window 100,250,200,330 lens=1"

    # LensDistortion 5 Undistort is transparent black where the solver's root is on a mirrored branch of the model
    # (#600): with K1 0.5 and K2 -0.02, the radial factor 1 + K1 r^2 + K2 r^4 vanishes at r = 5.2, and beyond that
    # pole the distorted radius grows again, mirrored through the center. Output pixel (192,80), inside the RoD,
    # has its only root there, at the source position (1701.9, 1950.4), above and right of the image although the
    # pixel is near its bottom left corner (its STMap was u, v = 2.364, 3.386, opaque). The pixel (192,82), two
    # rows above, has its root on the image's branch, at (-250.7, -461.2): u, v = -0.348, -0.801, kept.
    "LensDistortion undistort mirrored root|net.sf.openfx.LensDistortion|general|float|tol=1e-6+mean=0,0,0,0||-i Source=checker:16 k1=0.5 k2=-0.02 outputMode=STMap --frames 0 --window 192,80,193,81"
    "LensDistortion undistort root on the image's branch|net.sf.openfx.LensDistortion|general|float|tol=1e-4+mean=-0.34815,-0.80071,1,1||-i Source=checker:16 k1=0.5 k2=-0.02 outputMode=STMap --frames 0 --window 192,82,193,83"
    # The same for Distort with PanoTools, whose undistort is solved (#600): with a -0.1, the distorted radius
    # r (1.1 - 0.1 r^3) has a maximum of 1.157 (in half heights) at r = 1.40, so that the output pixel (100,20),
    # inside the RoD (the bounding box of the distorted source edges), has no undistorted position. It is
    # transparent black (its STMap was the solver's last estimate, u, v = -4.106, -5.839, opaque); the pixel
    # (200,100), where the solver converges, keeps u, v = 0.287, 0.187.
    "LensDistortion PanoTools distort beyond the fold|net.sf.openfx.LensDistortion|general|float|tol=1e-6+mean=0,0,0,0||-i Source=checker:16 model=7 pt_a=-0.1 direction=0 outputMode=STMap --frames 0 --window 100,20,101,21"
    "LensDistortion PanoTools distort inside the fold|net.sf.openfx.LensDistortion|general|float|tol=1e-4+mean=0.28689,0.18685,1,1||-i Source=checker:16 model=7 pt_a=-0.1 direction=0 outputMode=STMap --frames 0 --window 200,100,201,101"
    # Beyond r = 11^(1/3) = 2.22, both the radial and the tangential scale of that map are negative: the solver
    # converges at (120,10), near the bottom left corner, to a root rotated by 180 degrees through the centre,
    # beyond the top right corner (its STMap was u, v = 1.14, 1.43), where the determinant of the Jacobian is
    # positive but its trace is negative. Transparent black too.
    "LensDistortion PanoTools distort rotated root|net.sf.openfx.LensDistortion|general|float|tol=1e-6+mean=0,0,0,0||-i Source=checker:16 model=7 pt_a=-0.1 direction=0 outputMode=STMap --frames 0 --window 120,10,121,11"

    # LensDistortion 5 (#302): where the model minifies (Scale 3, or 1/3 with Undistort: three source pixels
    # per output pixel), the filter's kernel is stretched over the footprint of the output pixel, so a
    # one-pixel checker averages to 0.5. The filter's ordinary interpolation (version 4, here with a K1 of
    # -0.3) gives values from 0 to 1. No case has an upstream (concatenated) transform: hostDemo does not
    # concatenate; a minifying one also stretches the kernel (the footprint is in the original source).
    "LensDistortion minify distort|net.sf.openfx.LensDistortion|general|float|range=0.45,0.55+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 anamorphicScale=3,3 direction=0 --frames 0 --window 300,250,400,330 lens=1"
    "LensDistortion minify undistort|net.sf.openfx.LensDistortion|general|float|range=0.45,0.55+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 anamorphicScale=0.333333,0.333333 --frames 0 --window 300,250,400,330 lens=1"
    "LensDistortion 4 minify distort|net.sf.openfx.LensDistortion|general|float|max=1,1,1,1||-m 4 -i Source=checker:1 k1=-0.3 direction=0 --frames 0 --window 300,250,400,330"

    # the same at render scale 0.5 (checker:2 is one pixel at that scale), and with Box (the mean over the
    # 3x3-pixel footprint: 4/9 or 5/9). Impulse stays a point sample.
    "LensDistortion minify scale 0.5|net.sf.openfx.LensDistortion|general|float|range=0.45,0.55+mean=0.5,0.5,0.5,0.5||-i Source=checker:2 anamorphicScale=3,3 direction=0 --scale 0.5 --frames 0 --window 150,125,200,165 lens=1"
    "LensDistortion minify box|net.sf.openfx.LensDistortion|general|float|range=0.44,0.56+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 anamorphicScale=3,3 direction=0 filter=Box --frames 0 --window 300,250,400,330 lens=1"

    # tiled renders are the same as the full render where the kernel is stretched (the RoI covers it), with
    # Cubic and Keys (radius 2), Distort and Undistort
    "LensDistortion minify tile|net.sf.openfx.LensDistortion|general|float|nonconst+tile||-i Source=checker:3 k1=0.1 anamorphicScale=3,2.5 direction=0 --frames 0 --window 300,250,400,330 lens=1"
    "LensDistortion minify keys tile|net.sf.openfx.LensDistortion|general|float|nonconst+tile||-i Source=checker:3 k1=-0.2 anamorphicTwist=30 anamorphicScale=2.5,3 direction=0 filter=Keys --frames 0 --window 250,200,420,330 lens=1"
    "LensDistortion minify undistort tile|net.sf.openfx.LensDistortion|general|float|nonconst+tile||-i Source=checker:3 k1=0.05 anamorphicScale=0.35,0.4 filter=Keys --frames 0 --window 280,220,420,330 lens=1"

    # LensDistortion STMap output (u, v, 1, 1): PFBarrel squeeze 0, 3DE Classic filmback width 0 and
    # 3DE Standard cylindric bending b=-2 (sqrt(1+b)) gave a NaN RoD (nothing rendered). Models: 1
    # PFBarrel, 2 3DE Classic, 5 3DE4 Radial Standard Degree 4.
    "LensDistortion PFBarrel squeeze 0|net.sf.openfx.LensDistortion|general|float|mean=0.5,0.5,1,1||-i Source=checker:16 model=1 pfSqueeze=0 outputMode=STMap direction=0"
    "LensDistortion 3DE filmback 0|net.sf.openfx.LensDistortion|general|float|mean=0.5,0.5,1,1||-i Source=checker:16 model=2 tde4_filmback_width_cm=0 outputMode=STMap direction=0"
    "LensDistortion 3DE b=-2|net.sf.openfx.LensDistortion|general|float|mean=0.5,0.5,1,1||-i Source=checker:16 model=5 tde4_B_Cylindric_Bending=-2 outputMode=STMap direction=0"

    # LensDistortion with the Format extent (640x480, PAR 1) on a host without multiple clip PARs (#435):
    # the output keeps the PAR of Source (768/720), and the format its canonical size, 600x480 pixels.
    # The STMap output of the identity model at x = 300 is U = 300.5 / 600 (300.5 / 640 = 0.4695 when the
    # model used the 640 pixels of the format)
    # with a Format PAR of 2: 1280 canonical, 1200 pixels, U = 300.5 / 1200 (it was 300.5 / 640)
    "LensDistortion format PAR 2, single clip PAR|net.sf.openfx.LensDistortion|general|float|tol=1e-4+mean=0.25042,0.41771,1,1||-i Source=checker:16 extent=0 NatronParamFormatPar=2 outputMode=STMap --frames 0 --window 300,200,301,201"
    "LensDistortion format, single clip PAR|net.sf.openfx.LensDistortion|general|float|multipar=false+tol=1e-4+mean=0.50083,0.41771,1,1||-i Source=checker:16 extent=0 outputMode=STMap --frames 0 --window 300,200,301,201"

    # #539: hostDemo --transform-edges=N folds the edge handling of an upstream transform into the Source
    # clip (1 Black Outside, 2 Extend Edges, 0 none). GodRays, STMap, IDistort and LensDistortion follow it,
    # over their own Black Outside: 1 renders as Black Outside on, 2 as off, 0 keeps their setting. Full
    # frames, where the edges show. On such a host, LensDistortion's RoD always has the 1-pixel margin of
    # Black Outside (the fold is only known from the fetched image, after the RoD), which the folded value
    # fills: with 2, the edge pixels repeat there (0.4343, where Black Outside off on another host gives 0.4365).
    # GodRays 2 renders tiles: these means are over the project.
    "LensDistortion folded Black Outside, own Black Outside off|net.sf.openfx.LensDistortion|general|float|tol=0.001+mean=0.40792,0.40792,0.40792,0.40792||-i Source=checker:32 -i Mask=none k1=0.5 black_outside=0 --transform-edges=1 --frames 0"
    "LensDistortion folded Extend Edges, own Black Outside on|net.sf.openfx.LensDistortion|general|float|tol=0.001+mean=0.43432,0.43432,0.43432,0.43432||-i Source=checker:32 -i Mask=none k1=0.5 black_outside=1 --transform-edges=2 --frames 0"
    "LensDistortion folded none, own Black Outside on|net.sf.openfx.LensDistortion|general|float|tol=0.001+mean=0.40792,0.40792,0.40792,0.40792||-i Source=checker:32 -i Mask=none k1=0.5 black_outside=1 --transform-edges=0 --frames 0"

    # The time domain in the general context, where Source is optional (Natron#3010): the connected Source's frame
    # range (hostDemo gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "LensDistortion range, Source|net.sf.openfx.LensDistortion|general|float|timedomain=0,25||-i Source=ramp -i Mask=none --frames 0"
    "LensDistortion range, Mask only|net.sf.openfx.LensDistortion|general|float|timedomain=default||-i Source=none -i Mask=ramp --frames 0"
    "LensDistortion range, no input|net.sf.openfx.LensDistortion|general|float|timedomain=default||-i Source=none -i Mask=none --frames 0"
    "LensDistortion 4 range, Source|net.sf.openfx.LensDistortion|general|float|timedomain=0,25||-m 4 -i Source=ramp -i Mask=none --frames 0"

    # Clamp (#571): in the current version it sets the negative values to 0 and keeps the overshoot of Rifman
    # above 1 (max 1.478); Deringing limits it to the range of the nearby source values; the obsolete version
    # 4 keeps the Clamp of Natron 2.5.0, which also limits it (max 1)
    "LensDistortion clamp keeps the overshoot|net.sf.openfx.LensDistortion|general|float|range=0,1.5+tol=1e-3+max=1.478,1.478,1.478,1.478||-i Source=checker:3 -i Mask=none k1=0.3 filter=Rifman clamp=1 --frames 0"
    "LensDistortion deringing|net.sf.openfx.LensDistortion|general|float|range=0,1.0001||-i Source=checker:3 -i Mask=none k1=0.3 filter=Rifman clamp=0 deringing=1 --frames 0"
    "LensDistortion 4 clamp|net.sf.openfx.LensDistortion|general|float|range=0,1.0001||-m 4 -i Source=checker:3 -i Mask=none k1=0.3 filter=Rifman clamp=1 --frames 0"
    # Clamp with no distortion: the source passes through with its negative values set to 0, without the filter's
    # blur (Mitchell would give 17/18 or 1/18 next to a checker edge)
    "LensDistortion zero, clamp|net.sf.openfx.LensDistortion|general|float|tol=1e-6+mean=0,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none filter=Mitchell clamp=1 --frames 0"
    "LensDistortion zero, clamp, no blur|net.sf.openfx.LensDistortion|general|float|notidentity+tol=1e-6+mean=1,1,1,1||-i Source=checker:16 -i Mask=none filter=Mitchell clamp=1 --frames 0 --window 15,20,16,21"
    # Clamp sets only the image's negative values to 0: the STMap output keeps its negative U
    "LensDistortion STMap output, clamp|net.sf.openfx.LensDistortion|general|float|mean=-0.0598,1.1396,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 anamorphicTwist=45 anamorphicScale=2,0.5 outputMode=STMap clamp=1 --frames 0 --window 100,250,200,330 lens=1"
)
