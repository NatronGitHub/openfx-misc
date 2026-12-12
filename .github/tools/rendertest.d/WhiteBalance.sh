# shellcheck shell=bash
# The renders of WhiteBalance, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # WhiteBalance. The default (source 6504 K, i.e. D65, and the working space white
    # target) is an identity in the D65 working spaces (Rec. 709, Rec. 2020)
    "WhiteBalance default|net.sf.openfx.WhiteBalance|filter|*|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "WhiteBalance default Rec.2020|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none workingSpace=1"

    # the same temperatures (and tints) for the source and target whites: an identity
    "WhiteBalance same whites|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none sourceTemperature=3200 sourceTint=0.01 targetWhite=0 targetTemperature=3200 targetTint=0.01"
    "WhiteBalance ramp masked|net.sf.openfx.WhiteBalance|filter|*|nonconst+changed:Source||-i Source=ramp -i Mask=checker:32 sourceTemperature=3200"
    "WhiteBalance Bradford X|net.sf.openfx.WhiteBalance|filter|float|tol=2e-5+mean=1.0476843,0.0294033,-0.0092620,1||-i Source=solid:1,0,0,1 -i Mask=none workingSpace=5 targetWhite=0 targetTemperature=5003"
    "WhiteBalance Bradford Y|net.sf.openfx.WhiteBalance|filter|float|tol=2e-5+mean=0.0228019,0.9906383,0.0150977,1||-i Source=solid:0,1,0,1 -i Mask=none workingSpace=5 targetWhite=0 targetTemperature=5003"
    "WhiteBalance Bradford Z|net.sf.openfx.WhiteBalance|filter|float|tol=2e-5+mean=-0.0502026,-0.0170650,0.7515227,1||-i Source=solid:0,0,1,1 -i Mask=none workingSpace=5 targetWhite=0 targetTemperature=5003"
    "WhiteBalance 3200K to working|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=1,1,1,1||-i Source=solid:1.6013659,0.903962,0.1800995,1 -i Mask=none sourceTemperature=3200 sourceTint=0.01"
    "WhiteBalance D65 to 3200K|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=1.6013659,0.903962,0.1800995,1||-i Source=solid:1,1,1,1 -i Mask=none targetWhite=0 targetTemperature=3200 targetTint=0.01"
    "WhiteBalance neutral|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.5,0.5,0.5,1||-i Source=solid:0.6764015,0.458127,0.1972952,1 -i Mask=none workingSpace=1 sourceWhite=1 neutral=1.3528031,0.916254,0.3945904"
    "WhiteBalance Daylight 1000K|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=1,1,1,1||-i Source=solid:1.3876891,0.935643,0.4956286,1 -i Mask=none locus=2 sourceTemperature=1000"
    "WhiteBalance Daylight clamp|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none locus=2 sourceTemperature=1000 targetWhite=0 targetTemperature=3000"
    "WhiteBalance Planckian clamp|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none locus=1 sourceTemperature=25000 targetWhite=0 targetTemperature=15000"
    "WhiteBalance neutral Y<0|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none sourceWhite=1 neutral=-1,-1,0.5"
    "WhiteBalance neutral huge|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.2296509,0.2296509,0.2296509,1||-i Source=solid:0.2,0.2,0.7,1 -i Mask=none workingSpace=1 sourceWhite=1 neutral=0.5e308,0.5e308,1.75e308"
    "WhiteBalance AP1 CAT02|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.1301937,0.5979903,1.1143985,1||-i Source=solid:0.3,0.5,0.7,1 -i Mask=none workingSpace=3 adaptation=1 sourceTemperature=3200 sourceTint=-0.02 targetWhite=0 targetTemperature=7500 targetTint=0.005"
    "WhiteBalance P3 von Kries Daylight|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.2494918,0.4910365,0.9323406,1||-i Source=solid:0.3,0.5,0.7,1 -i Mask=none workingSpace=4 adaptation=2 locus=2 sourceTemperature=5000"
    "WhiteBalance AP0 XYZ scaling Planckian|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.2238629,0.9481926,4.8613681,1||-i Source=solid:0.3,0.5,0.7,1 -i Mask=none workingSpace=2 adaptation=3 locus=1 sourceTemperature=2000"

    # The colour plug-ins keep the infinity, and give no NaN where their formula meets it: a zero matrix
    # coefficient (ColorMatrix, WhiteBalance with XYZ Scaling in XYZ), Multiply by 0, Saturation 2 ((1 - s) l + s v
    # is -inf + inf in red: the limit is +inf, and -inf in green and blue), a suppression of the infinite channel
    # (ColorSuppress Red 1: inf - inf, whose limit is the largest other channel, 0.5; Red 0.5 stays infinite), the
    # Preserve Luminance shift (the limit of the difference of the luminances, +inf where the infinite red is
    # suppressed, so that every channel is +inf), Saturation 1 (0 inf: the input) and Saturation 0 with the Maximum
    # luminance (the luminance, +inf). The sign of an expected infinity is checked on the output image.
    "WhiteBalance infinity|net.sf.openfx.WhiteBalance|filter|float|tol=1e-6+max=inf,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 workingSpace=5 adaptation=3 sourceTemperature=3200 NatronOfxParamProcessB=0 --frames 0 --window 0,0,1,1"
)
