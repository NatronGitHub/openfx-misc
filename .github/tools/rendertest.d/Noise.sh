# shellcheck shell=bash
# The renders of Noise, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "Rand|net.sf.openfx.Noise|general|*|nonconst||-i Source=none"

    # NoiseOFX (#566): all the depths, tiles (the same pixels as the full render) and render scale 0.5
    "Noise|net.sf.openfx.NoisePlugin|general|*|nonconst+premult=PreMultiplied||-i Source=none"
    "Noise tile|net.sf.openfx.NoisePlugin|general|*|nonconst+tile||-i Source=none --frames 0 --window 100,100,300,250"
    "Noise scale 0.5|net.sf.openfx.NoisePlugin|general|*|nonconst||-i Source=none --scale 0.5"
    "Noise scale 0.5 tile|net.sf.openfx.NoisePlugin|general|float|nonconst+tile||-i Source=none --scale 0.5 --frames 0 --window 50,60,150,140"
    "Noise turbulence|net.sf.openfx.NoisePlugin|general|*|nonconst||-i Source=none type=1"
    # golden values at single pixels, from a C++ port of the NumPy prototype of the spec onto
    # SupportExt's ofxsNoise.h (the hashed lattice, the octaves in double precision, the Nyquist
    # limit, gamma, the 2D transform and the 3D rotation; the port is not in the repository: a
    # golden that a change to the noise moves is updated from the mean that rendertest prints, once
    # the change is understood), in canonical coordinates: hostDemo's PAR is 768/720, so these
    # values pin the x of the noise (x times the PAR)
    "Noise golden defaults, pixel 100,200|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.1650644,0.1650644,0.1650644,0.1650644||-i Source=none --frames 0 --window 100,200,101,201"
    "Noise golden defaults, pixel 523,77|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.2172913,0.2172913,0.2172913,0.2172913||-i Source=none --frames 0 --window 523,77,524,78"
    "Noise golden defaults, pixel 719,575|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.342076,0.342076,0.342076,0.342076||-i Source=none --frames 0 --window 719,575,720,576"
    "Noise golden turbulence size 50, 4 octaves, gamma 1, pixel 300,300|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.6120701,0.6120701,0.6120701,0.6120701||-i Source=none type=1 noiseSize=50,50 octaves=4 gamma=1 --frames 0 --window 300,300,301,301"
    "Noise golden x/y rotate 0, z 0.37, size 20, 1 octave, gamma 1, pixel 31,45|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.5727596,0.5727596,0.5727596,0.5727596||-i Source=none xrotate=0 yrotate=0 zoffset=0.37 noiseSize=20,20 octaves=1 gamma=1 --frames 0 --window 31,45,32,46"
    # the z lattice is hashed like x and y: Z 16.37 (and 8.37) is another pattern than Z 0.37, without
    # the 3D rotation too (Z is added before it); the rotation mixes Z into x and y
    "Noise golden x/y rotate 0, z 16.37 (not as z 0.37: no period 16), size 20, 1 octave, gamma 1, pixel 31,45|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.5417813,0.5417813,0.5417813,0.5417813||-i Source=none xrotate=0 yrotate=0 zoffset=16.37 noiseSize=20,20 octaves=1 gamma=1 --frames 0 --window 31,45,32,46"
    "Noise golden x/y rotate 0, z 8.37, size 20, 1 octave, gamma 1, pixel 31,45|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.5193914,0.5193914,0.5193914,0.5193914||-i Source=none xrotate=0 yrotate=0 zoffset=8.37 noiseSize=20,20 octaves=1 gamma=1 --frames 0 --window 31,45,32,46"
    "Noise golden z 16 (default rotation), pixel 100,200|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.5777867,0.5777867,0.5777867,0.5777867||-i Source=none zoffset=16 --frames 0 --window 100,200,101,201"
    # Period (0, 0, 16): Z 16.37 is Z 0.37 with the same period again without the 3D rotation;
    # the rotation mixes the lattice's z into x and y, so with the default rotation the period is
    # hidden. A z period that is a multiple of 16 uses SupportExt's periodic z lattice
    # (consecutive gradients along z), so these two differ from the aperiodic values above (Z 0.37
    # is 0.5727596 there)
    "Noise golden period (0, 0, 16), x/y rotate 0, z 16.37 (as z 0.37 with this period), size 20, 1 octave, gamma 1, pixel 31,45|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.613964,0.613964,0.613964,0.613964||-i Source=none xrotate=0 yrotate=0 zoffset=16.37 period=0,0,16 noiseSize=20,20 octaves=1 gamma=1 --frames 0 --window 31,45,32,46"
    "Noise golden period (0, 0, 16), z 16.37 (default rotation), pixel 100,200|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.4705565,0.4705565,0.4705565,0.4705565||-i Source=none zoffset=16.37 period=0,0,16 --frames 0 --window 100,200,101,201"
    "Noise golden lacunarity 3, gain 0.7, 6 octaves, size (30, 45), gamma 2, no Nyquist, pixel 412,250|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.6922097,0.6922097,0.6922097,0.6922097||-i Source=none lacunarity=3 gain=0.7 octaves=6 noiseSize=30,45 gamma=2 nyquist=0 --frames 0 --window 412,250,413,251"
    # a huge Gain makes the amplitude of octave 2 infinite: times the 0 of a lattice point (pixel 0,0
    # at the defaults) that was NaN, which the noise does not have: 0, so fBm is 0.5 there
    "Noise golden gain 1e300, 3 octaves, lattice point, pixel 0,0|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.25,0.25,0.25,0.25||-i Source=none gain=1e300 octaves=3 --frames 0 --window 0,0,1,1"
    # off a lattice point the noise is infinite there: a zero factor still gives nothing (no NaN),
    # a Mask of 0 (with a Ramp, whose Color 0 is 0) leaves Source, and so does Opacity 0 where Clip
    # To Format makes NoiseOFX render (Source's region, convsrc.pfm, is past its format 100x80)
    "Noise golden gain 1e300, 3 octaves, Mask 0, Ramp Linear, pixel 101,101|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.2,0.4,0.6,0.8||-i Source=solid:0.2,0.4,0.6,0.8 gain=1e300 octaves=3 ramp=1 -i Mask=solid:0,0,0,0 --frames 0 --window 101,101,102,102"
    "Noise golden gain 1e300, 3 octaves, Opacity 0, Clip To Format, pixel 50,40|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.2120912,0.2745292,0.3369673,1||-i Source=file:convsrc.pfm%0,0,100,80 gain=1e300 octaves=3 opacity=0 --frames 0 --window 50,40,51,41"
    "Noise golden transform, pixel 250,333|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.1081356,0.1081356,0.1081356,0.1081356||-i Source=none noiseSize=40,40 transformTranslate=12.8,7 transformRotate=30 transformScale=2,0.5 transformSkewX=0.3 transformCenter=106.66666666666667,50 --frames 0 --window 250,333,251,334"
    "Noise golden transform skew Y, order YX, inverted, pixel 250,333|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.1936357,0.1936357,0.1936357,0.1936357||-i Source=none noiseSize=40,40 transformTranslate=12.8,7 transformRotate=30 transformScale=2,0.5 transformSkewX=0.3 transformSkewY=-0.2 transformSkewOrder=1 transformCenter=106.66666666666667,50 invertMatrix=1 --frames 0 --window 250,333,251,334"
    "Noise golden render scale 0.5, gain 0.9, pixel 50,100|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.3851523,0.3851523,0.3851523,0.3851523||-i Source=none gain=0.9 --scale 0.5 --frames 0 --window 50,100,51,101"
    "Noise golden full size, gain 0.9 (9 octaves: the render scale 0.5 case has 8), pixel 100,200|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.5656035,0.5656035,0.5656035,0.5656035||-i Source=none gain=0.9 --frames 0 --window 100,200,101,201"
    "Noise golden Nyquist, anisotropic size (5, 50), pixel 77,88|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.6032775,0.6032775,0.6032775,0.6032775||-i Source=none noiseSize=5,50 gamma=1 --frames 0 --window 77,88,78,89"
    "Noise golden Nyquist, size (5, 50), rotate 45, pixel 77,88|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.5135893,0.5135893,0.5135893,0.5135893||-i Source=none noiseSize=5,50 gamma=1 transformRotate=45 --frames 0 --window 77,88,78,89"
    "Noise golden octaves 0, pixel 300,300|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.6720053,0.6720053,0.6720053,0.6720053||-i Source=none octaves=0 noiseSize=20,20 gamma=1 nyquist=0 --frames 0 --window 300,300,301,301"
    "Noise golden negative value, gamma 0.5, pixel 0,33|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=-0.1040534,-0.1040534,-0.1040534,-0.1040534||-i Source=none noiseSize=20,20 gain=1 nyquist=0 --frames 0 --window 0,33,1,34"
    "Noise golden negative value, gamma 0, pixel 0,33|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0,0,0,0||-i Source=none noiseSize=20,20 gain=1 nyquist=0 gamma=0 --frames 0 --window 0,33,1,34"
    "Noise golden canonical x (pixel 75 is x 80 at PAR 768/720: lattice x 4), x/y rotate 0, size 20, 1 octave, gamma 1, pixel 75,10|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.625,0.625,0.625,0.625||-i Source=none xrotate=0 yrotate=0 noiseSize=20,20 octaves=1 gamma=1 --frames 0 --window 75,10,76,11"
    # the drawing, at one pixel of a flat noise (size 0: the value 0.5, 0.25 after gamma 0.5) over a
    # solid Source: the value v drawn with color C over Source is v C + (1 - v) Source, Premult and
    # Replace drop the Source term, the Opacity and the Mask multiply v
    "Noise draw over Source|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.4,0.55,0.7,0.85||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 --frames 0 --window 100,100,101,101"
    "Noise draw Premult R|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.25,0.55,0.7,0.85||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 premultR=1 --frames 0 --window 100,100,101,101"
    "Noise draw Premult RGBA|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.25,0.25,0.25,0.25||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 premultR=1 premultG=1 premultB=1 premultA=1 --frames 0 --window 100,100,101,101"
    "Noise draw Replace|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.25,0.25,0.25,0.25||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 replace=1 --frames 0 --window 100,100,101,101"
    "Noise draw Opacity 2 (clamped to 1)|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.4,0.55,0.7,0.85||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 opacity=2 --frames 0 --window 100,100,101,101"
    "Noise draw Opacity 0.5|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.3,0.475,0.65,0.825||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 opacity=0.5 --frames 0 --window 100,100,101,101"
    "Noise draw Invert|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.8,0.85,0.9,0.95||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 invert=1 --frames 0 --window 100,100,101,101"
    "Noise draw Output RGB|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.4,0.55,0.7,0.8||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 NatronOfxParamProcessA=0 --frames 0 --window 100,100,101,101"
    "Noise draw Color|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.65,0.55,0.575,0.85||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 color=2,1,0.5,1 --frames 0 --window 100,100,101,101"
    "Noise draw Mask|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.28,0.46,0.64,0.82||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 -i Mask=solid:0,0,0,0.4 --frames 0 --window 100,100,101,101"
    # #557: the mask (after Invert Mask) is clamped to [0, 1]: a mask of 1.5 draws as a mask of 1, a mask of -0.5
    # leaves the Source
    "Noise draw Mask 1.5|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.4,0.55,0.7,0.85||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 -i Mask=solid:0,0,0,1.5 --frames 0 --window 100,100,101,101"
    "Noise draw Mask 1|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.4,0.55,0.7,0.85||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 -i Mask=solid:0,0,0,1 --frames 0 --window 100,100,101,101"
    "Noise draw Mask -0.5|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.2,0.4,0.6,0.8||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 -i Mask=solid:0,0,0,-0.5 --frames 0 --window 100,100,101,101"
    "Noise draw Invert Mask|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.32,0.49,0.66,0.83||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 -i Mask=solid:0,0,0,0.4 maskInvert=1 --frames 0 --window 100,100,101,101"
    "Noise draw Mask Channel from Source A, Mask connected|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.36,0.52,0.68,0.84||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 -i Mask=solid:0,0,0,0.4 maskChannelInput=4 --frames 0 --window 100,100,101,101"
    # the ramp Smooth at y 175, a quarter from Point 0 (100, 100) to Point 1 (100, 400): t^2 (3 - 2t) = 0.15625
    "Noise draw ramp Smooth, pixel 100,175|net.sf.openfx.NoisePlugin|general|float|tol=1e-5+mean=0.1890625,0.3390625,0.4890625,0.6390625||-i Source=solid:0.2,0.4,0.6,0.8 noiseSize=0,0 ramp=4 --frames 0 --window 100,175,101,176"
    # nothing drawn (Opacity 0, or no Output channel) is an identity only where Clip To keeps Source's
    # RoD: a rod: input keeps the PAL format, so Clip To Format crops it
    "Noise Opacity 0, Clip To Format, Source RoD past the format|net.sf.openfx.NoisePlugin|general|*|notidentity||-i Source=rod:-100,-50,900,700 opacity=0 --frames 0"
    "Noise Opacity 0, Clip To BBox|net.sf.openfx.NoisePlugin|general|*|identity||-i Source=rod:-100,-50,900,700 opacity=0 cliptype=1 --frames 0"
    "Noise no Output channel, Clip To Format, Source RoD past the format|net.sf.openfx.NoisePlugin|general|float|notidentity||-i Source=rod:-100,-50,900,700 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=0 --frames 0"
    "Noise no Output channel, Clip To BBox|net.sf.openfx.NoisePlugin|general|float|identity||-i Source=rod:-100,-50,900,700 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=0 cliptype=1 --frames 0"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "Rand generator|net.sf.openfx.Noise|generator|*|nonconst||-i Source=none"
    "Noise generator|net.sf.openfx.NoisePlugin|generator|*|nonconst+bounds=0,0,720,576||-i Source=none"
    # the time domain (openfx-supportext#425): with From Source (checked by default), a connected Source's frame
    # range (hostDemo's inputs have frames 0 to 25), else 1-1; unchecked, Frame Range (1-1 by default)
    "Noise time domain, Source|net.sf.openfx.NoisePlugin|general|float|timedomain=0,25||--frames 0"
    "Noise time domain, Source, From Source set|net.sf.openfx.NoisePlugin|general|float|timedomain=0,25+value:frameRange=0,25||frameRangeFromSource=1 --frames 0"
    "Noise time domain, no Source|net.sf.openfx.NoisePlugin|general|float|timedomain=1,1||-i Source=none --frames 1"
    "Noise time domain, Source, From Source off|net.sf.openfx.NoisePlugin|general|float|timedomain=1,1||frameRangeFromSource=0 --frames 1"
    # Rand 1 is in Natron 2.5.0: From Source is unchecked by default, so Frame Range (1-1 by default) sets the time
    # domain, Source connected or not; checked, a connected Source's frame range, which Frame Range shows
    "Rand time domain, Source|net.sf.openfx.Noise|general|float|timedomain=1,1||--frames 1"
    "Rand time domain, no Source|net.sf.openfx.Noise|general|float|timedomain=1,1||-i Source=none --frames 1"
    "Rand time domain, Source, From Source on|net.sf.openfx.Noise|general|float|timedomain=0,25+value:frameRange=0,25||frameRangeFromSource=1 --frames 0"

    # With --view-params, hostDemo has the view chooser and view pair params, so the plug-ins
    # define them instead of their index fallback; the values are the same view indices.
    "Rand t=0,0.5|net.sf.openfx.Noise|general|float|nonconst+framesdiffer||-i Source=none --frames 0,0.5"

    # Rand with density 0 computed 0/0 for its noise level
    "Rand density 0|net.sf.openfx.Noise|general|*|mean=0,0,0,0||-i Source=none density=0"
)
