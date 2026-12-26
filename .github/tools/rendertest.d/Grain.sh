# shellcheck shell=bash
# The renders of Grain, sourced by rendertest.sh (see the format of its test
# list there). The means of the float renders, and the maxima of two of them,
# are golden values (measured at the commit that added Grain): they pin the
# noise, which is frozen to about 1e-15 across platforms (SupportExt's
# ofxsNoise.h), so they agree to 1e-5. The mean of the grain is small (about
# 1/700 of its amplitude), so the maxima pin the amplitude and the octaves.
tests+=(
    # the defaults on grey (Apply Only Through Alpha, alpha 1), at every depth, and their golden means at
    # frames 1 and 0; the grain moves with the frame; a tile is the same region of the full render
    "Grain defaults|net.sf.openfx.GrainPlugin|filter|*|nonconst+changed:Source+comps=RGBA+framesdiffer+range=0,1||-i Source=solid:0.5,0.5,0.5,1 --frames 1,2"
    "Grain defaults golden|net.sf.openfx.GrainPlugin|filter|float|mean=0.500286,0.499861,0.500159,1+max=0.7236033,0.7505996,0.9652871,1+tol=1e-5||-i Source=solid:0.5,0.5,0.5,1 --frames 1"
    "Grain defaults golden frame 0|net.sf.openfx.GrainPlugin|filter|float|mean=0.50017,0.50021,0.499739,1+tol=1e-5||-i Source=solid:0.5,0.5,0.5,1 --frames 0"
    "Grain defaults tile|net.sf.openfx.GrainPlugin|filter|float|tile||-i Source=solid:0.5,0.5,0.5,1 --frames 1 --window 100,80,260,200"
    # render scale 0.5: the same grain at half the size (one octave below 2 pixels)
    "Grain render scale 0.5|net.sf.openfx.GrainPlugin|filter|float|mean=0.500293,0.499831,0.500131,1+max=0.6875088,0.6868684,0.8622665,1+tol=1e-5||-i Source=solid:0.5,0.5,0.5,1 --frames 1 --scale 0.5"
    # a preset sets the sizes, irregularities and intensities, and Black to 0
    "Grain preset Kodak 5279|net.sf.openfx.GrainPlugin|filter|float|mean=0.499956,0.499992,0.500057,1+tol=1e-5+value:redSize=2.7,2.7+value:redIrregularity=1+value:blueIntensity=1.65+value:black=0,0,0||-i Source=solid:0.5,0.5,0.5,1 --frames 1 black=0.1,0.1,0.1 presets=1"
    # Minimum: the output of black is at least Minimum
    "Grain minimum on black|net.sf.openfx.GrainPlugin|filter|float|mean=0.005,0.006,0.007,1+tol=1e-7||-i Source=solid:0,0,0,1 --frames 1 minimum=0.005,0.006,0.007"
    # Black: grain on a dark grey (no alpha mix)
    "Grain black|net.sf.openfx.GrainPlugin|filter|float|mean=0.250171,0.249901,0.250121,1+tol=1e-5||-i Source=solid:0.25,0.25,0.25,1 --frames 1 black=0.02,0.05,0.1 maskGrain=0"
    # the alpha mix: alpha 0.5, alpha 0.25 inverted (0.75), alpha 0 (no grain); the alpha is the input's
    "Grain alpha 0.5|net.sf.openfx.GrainPlugin|filter|float|mean=0.500143,0.499931,0.500079,0.5+tol=1e-5||-i Source=solid:0.5,0.5,0.5,0.5 --frames 1"
    "Grain alpha 0.25 inverted|net.sf.openfx.GrainPlugin|filter|float|mean=0.500215,0.499896,0.500119,0.25+tol=1e-5||-i Source=solid:0.5,0.5,0.5,0.25 --frames 1 maskInvert=1"
    "Grain alpha 0|net.sf.openfx.GrainPlugin|filter|float|mean=0.5,0.5,0.5,0+tol=1e-7||-i Source=solid:0.5,0.5,0.5,0 --frames 1"
    # size 0: no grain
    "Grain sizes 0|net.sf.openfx.GrainPlugin|filter|float|mean=0.5,0.5,0.5,1+tol=1e-7+range=0.5,1||-i Source=solid:0.5,0.5,0.5,1 --frames 1 redSize=0,0 greenSize=0,0 blueSize=0,0"
    # an RGB input: an error with Apply Only Through Alpha, grain without it
    "Grain RGB input|net.sf.openfx.GrainPlugin|filter|float||error:no alpha~Apply Only Through Alpha needs an input with alpha|-i Source=solid:0.5,0.5,0.5,1#rgb --frames 1"
    "Grain RGB input, not through alpha|net.sf.openfx.GrainPlugin|filter|float|comps=RGB+mean=0.500286,0.499861,0.500159+tol=1e-5||-i Source=solid:0.5,0.5,0.5,1#rgb --frames 1 maskGrain=0"
)

# Analyze Sample (-s analyzeSample) on grainsample.pfm, a ramp with grain of a known amplitude
# (rendertest.sh): the params that it sets are golden values, measured with Apple clang on arm64 at the
# SupportExt bump to 3484c653, whose level bins have their edges snapped to cells of the level value (the
# noise is frozen to about 1e-15, ofxsNoise.h, the input is made with random.Random, and value: allows 1e-4
# times the larger of 1 and the value for the rounding of the fit). Presets becomes Other, and the sign of a
# mirrored Size is kept. Grain/tests/hostdemo_analyze.py checks the round trip of
# Grain's own grain, the messages, and that the errors set nothing.
_grain_analyze="-i Source=solid:0.5,0.5,0.5,1 --frames 1 bottomLeft=0,0 size=1000,1000 sampleFrameRange=1,1"
tests+=(
    "Grain Analyze Sample|net.sf.openfx.GrainPlugin|filter|float|value:redSize=-3.85573,-3.87426+value:greenSize=3.73243,3.8872+value:blueSize=3.83982,3.93967+value:redIntensity=0.388485+value:greenIntensity=0.378379+value:blueIntensity=0.36431+value:black=0.0803778,0.0797459,0.086547+value:presets=Other||$_grain_analyze -i Sample=file:grainsample.pfm -i SampleClean=file:grainclean.pfm redSize=-1,-1 -s analyzeSample"
    # without SampleClean: a local mean estimates the clean plate
    "Grain Analyze Sample, local mean|net.sf.openfx.GrainPlugin|filter|float|value:redSize=3.76073,3.80962+value:greenSize=3.65496,3.81099+value:blueSize=3.66147,3.81611+value:redIntensity=0.393643+value:greenIntensity=0.384907+value:blueIntensity=0.359024+value:black=0.076482,0.0741221,0.0847153+value:presets=Other||$_grain_analyze -i Sample=file:grainsample.pfm -i SampleClean=none -s analyzeSample"
    # the errors: no Sample, a rectangle under 16 pixels, a sample without grain (hostdemo_analyze.py checks that
    # they set nothing)
    "Grain Analyze Sample without Sample|net.sf.openfx.GrainPlugin|filter|float||error:no Sample~Analyze Sample: connect the Sample input|$_grain_analyze -i Sample=none -i SampleClean=none -s analyzeSample"
    "Grain Analyze Sample, rectangle too small|net.sf.openfx.GrainPlugin|filter|float||error:8 x 8 pixels~Analyze Sample: the sample rectangle is too small|$_grain_analyze -i Sample=file:grainsample.pfm -i SampleClean=file:grainclean.pfm size=8,8 -s analyzeSample"
    "Grain Analyze Sample, no grain|net.sf.openfx.GrainPlugin|filter|float||error:the clean plate as Sample~Analyze Sample: the sample has no grain|$_grain_analyze -i Sample=file:grainclean.pfm -i SampleClean=file:grainclean.pfm -s analyzeSample"
    # the Output follows Source, not an RGBA Sample (general context)
    "Grain general RGB Source, RGBA Sample|net.sf.openfx.GrainPlugin|general|float|comps=RGB+premult=Opaque+nonconst||--components rgba,rgb,alpha -i Source=solid:0.5,0.5,0.5,1#rgb -i Sample=solid:0.5,0.5,0.5,1 -i SampleClean=none --frames 1 maskGrain=0"
)
unset _grain_analyze
