# shellcheck shell=bash
# The renders of AddMix, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # AddMix: A x lutA(a) + B x lutB(a), a the alpha of A (0.25), alpha 1 - lutB(a) (1 - alpha of B); the
    # default curves (a, 1 - a) without parametric parameters, and through hostDemo's parametric suite
    "AddMix default|net.sf.openfx.AddMix|general|*|notidentity+mean=0.35,0.325,0.525,0.625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix default, parametric curves|net.sf.openfx.AddMix|general|*|notidentity+mean=0.35,0.325,0.525,0.625||--parametric -i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"

    # curves set through hostDemo's parametric suite (-s lut:C=X0,Y0,...): lutA(a) = a / 2 and lutB(a) = 1 give
    # 0.125 A + B, alpha 1 - (1 - 0.5); with Nonlinear, lutA = lutB = 1 add up to more than 1: the red sum,
    # compress(3) + compress(1) = 1.25, reaches 1 and gives the largest float, the green one
    # 2 compress(0.2) = 1/3 gives 0.5
    "AddMix curves set|net.sf.openfx.AddMix|general|*|mean=0.3,0.4125,0.6375,0.5||--parametric -i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none lut:0=0,0,1,0.5 lut:1=0,1,1,1"
    "AddMix nonlinear, curves over 1|net.sf.openfx.AddMix|general|float|mean=3.4028235e38,0.5,0,0.5+rtol=1e-6||--parametric -i A=solid:3,0.2,0,0.25 -i B=solid:1,0.2,0,0.5 -i Mask=none nonlinear=1 lut:0=0,1,1,1 lut:1=0,1,1,1"

    # Premultiplied: A / a x lutA(a) = A, plus B x 0.75; where the alpha of A is 0, A is added
    "AddMix premultiplied|net.sf.openfx.AddMix|general|*|mean=0.95,0.4,0.75,0.625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none premultiplied=1"
    "AddMix premultiplied, A alpha 0|net.sf.openfx.AddMix|general|*|mean=0.5,0.6,0.7,0.5||-i A=solid:0.3,0.2,0.1,0 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none premultiplied=1"
    "AddMix nonlinear|net.sf.openfx.AddMix|general|*|mean=0.309091,0.310638,0.512727,0.625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none nonlinear=1"
    "AddMix nonlinear, premultiplied|net.sf.openfx.AddMix|general|float|mean=0.460870,0.4,0.717073,0.625+tol=0.0001||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none nonlinear=1 premultiplied=1"
    "AddMix nonlinear, premultiplied, A alpha 0|net.sf.openfx.AddMix|general|float|mean=0.2,0.4,0.081081,0.5+tol=0.00001||-i A=solid:0.5,0.0002,-0.3,0 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none nonlinear=1 premultiplied=1"
    "AddMix nonlinear, premultiplied, A alpha 0.0001|net.sf.openfx.AddMix|general|float|mean=0.200120,0.400075,0.081037,0.50005+tol=0.00001||-i A=solid:0.5,0.0002,-0.3,0.0001 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none nonlinear=1 premultiplied=1"
    "AddMix A alpha off|net.sf.openfx.AddMix|general|*|notidentity+mean=0.2,0.4,0.6,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none AChannelsA=0"
    "AddMix B none|net.sf.openfx.AddMix|general|*|mean=0.2,0.025,0.075,0.25||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none BChannelsR=0 BChannelsG=0 BChannelsB=0 BChannelsA=0"
    "AddMix output RGB|net.sf.openfx.AddMix|general|*|mean=0.35,0.325,0.525,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none OutputChannelsA=0"
    "AddMix nothing written|net.sf.openfx.AddMix|general|*|identity+mean=0.2,0.4,0.6,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none OutputChannelsR=0 OutputChannelsG=0 OutputChannelsB=0 OutputChannelsA=0"
    "AddMix mask 0.5|net.sf.openfx.AddMix|general|*|mean=0.275,0.3625,0.5625,0.5625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=solid:0.5,0.5,0.5,0.5"
    "AddMix mask 0.25 inverted|net.sf.openfx.AddMix|general|*|mean=0.3125,0.34375,0.54375,0.59375||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=solid:0.25,0.25,0.25,0.25 maskInvert=1"
    "AddMix mask 0.2 with fringe|net.sf.openfx.AddMix|general|*|mean=0.296,0.352,0.552,0.58||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=solid:0.2,0.2,0.2,0.2 maskFringe=1"
    "AddMix mix 0|net.sf.openfx.AddMix|general|*|identity+mean=0.2,0.4,0.6,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none mix=0"
    "AddMix A disconnected|net.sf.openfx.AddMix|general|*|mean=0.2,0.4,0.6,0.5||-i A=none -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix B disconnected|net.sf.openfx.AddMix|general|*|mean=0.2,0.025,0.075,0.25||-i A=solid:0.8,0.1,0.3,0.25 -i B=none -i Mask=none"
    "AddMix RGB A, RGBA B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.8,0.1,0.3,1||-i A=solid:0.8,0.1,0.3,0.25#rgb -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix RGB A, RGB B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.8,0.1,0.3,1||-i A=solid:0.8,0.1,0.3,0.25#rgb -i B=solid:0.2,0.4,0.6,0.5#rgb -i Mask=none"
    "AddMix RGBA A, RGB B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.35,0.325,0.525,1||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5#rgb -i Mask=none"
    "AddMix unmapped RGB A, RGBA B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.8,0.1,0.3,1||--keep-components=inputs -i A=solid:0.8,0.1,0.3,0.25#rgb -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix RGBA A, unmapped RGB B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.35,0.325,0.525,1||--keep-components=inputs -i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5#rgb -i Mask=none"
    "AddMix Alpha A, RGBA B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.15,0.3,0.45,0.625||-i A=solid:0.8,0.1,0.3,0.25#alpha -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix Alpha B, mix 0|net.sf.openfx.AddMix|general|*|notidentity+comps=RGBA+mean=0,0,0,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5#alpha -i Mask=none mix=0"
    "AddMix RGBA A, Alpha B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.2,0.025,0.075,0.625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5#alpha -i Mask=none"
    "AddMix bbox union|net.sf.openfx.AddMix|general|*|notidentity+bounds=0,0,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none --frames 0"

    # The time domain (Natron#3010): the union of the connected inputs' frame ranges (hostDemo gives every connected
    # input the frames 0-25), else the host's default; the Mask never counts
    "AddMix range, A only|net.sf.openfx.AddMix|general|float|timedomain=0,25||-i A=ramp -i B=none -i Mask=none --frames 0"
    "AddMix range, Mask only|net.sf.openfx.AddMix|general|float|timedomain=default||-i A=none -i B=none -i Mask=ramp --frames 0"
    "AddMix range, no input|net.sf.openfx.AddMix|general|float|timedomain=default||-i A=none -i B=none -i Mask=none --frames 0"
)
