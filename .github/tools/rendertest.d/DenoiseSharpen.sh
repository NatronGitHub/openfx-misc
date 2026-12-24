# shellcheck shell=bash
# The renders of DenoiseSharpen, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # DenoiseSharpen, RGB color model, R unchecked: B is denoised (issue #323)
    "DenoiseSharpen B, not R|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+changed:Source||--frames 0 -i Source=file:convsrc.pfm -i Mask=none analysisLock=1 colorModel=3 NatronOfxParamProcessR=0 crbbNoiseLevelHigh=0.02"
)
# DenoiseSharpen, one case per stage of the algorithm, for .github/tools/crc-compare.sh (a refactoring
# must render the same): the color models, the B3 spline and linear wavelets, the global and adaptive
# thresholds, the gains and amounts, sharpening, the Noise and Sharpen outputs, alpha, RGB and Alpha
# inputs, mask and mix, render scale 0.5, a tile, an image too small for the five levels, and the noise
# analysis (Analyze Noise Levels, which locks the analysis, then the render; with the AnalysisMask,
# the noise levels of its non-zero pixels whatever the Mask's Invert, and those of its zero pixels
# with Invert AnalysisMask: issue #638). On dsnoise.pfm (a noisy ramp with a square); most checks are
# only nonconst and notidentity (and tile, comps), a few float cases also check their mean, so that
# the ordinary runs catch a gross regression. The byte and short Noise and Sharpen outputs check their
# mean and range: offset by half the range, 0.5 is no difference, also in the unprocessed alpha, and a
# wrapped negative difference would give values near 1 (issue #635). With a mask, the narrower ranges
# show the weight of the Mask, its Invert, Fringe and Mix: Mask Invert and Mix 0.7 scale the difference
# down (the unweighted Noise output reaches 0.36..0.59), and with Fringe the right edge of the ramp mask
# (x >= 120, where 4 m (1 - m) <= 0.21) keeps it within 0.47..0.53 (without Fringe, 0.447..0.537).
# "YCbCr global threshold large" is wide enough to split the column pass between threads: its CRC (for
# crc-compare.sh) must not change from run to run, since the sum of squares of a level is added up in
# column order (issue #637).
# Color Model and B3 Spline come before the noise levels ($_ds_lock): changing them resets the noise
# levels to 0 (the analysis no longer applies), which would make the render an identity.
# DenoiseSharpen 2, (Un)premult by the reference rule (SupportExt #414), on a constant colour (0.2, 0.4, 0.6), which
# the denoising leaves as it is: black where the alpha is 0 or less (-inf included), the colour where it is in (0, 1)
# (divided, denoised, multiplied back), and as stored where it is 1 or more (+inf and NaN included); the alpha is the
# input's. Version 1 doesn't divide by an alpha up to FLT_EPSILON (1e-8: the
# colour times 1e-8).
_ds_pe="-i Mask=none -i AnalysisSource=none -i AnalysisMask=none --frames 0 analysisLock=1 ylrNoiseLevelHigh=0.03 cbagNoiseLevelHigh=0.02 premult=1"
tests+=(
    "DenoiseSharpen unpremult, alpha -0.5|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+mean=0,0,0,-0.5+tol=1e-5||-i Source=solid:0.2,0.4,0.6,-0.5 $_ds_pe"
    "DenoiseSharpen unpremult, alpha 1e-8|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+mean=0.2,0.4,0.6,1e-8+tol=1e-5||-i Source=solid:0.2,0.4,0.6,1e-8 $_ds_pe"
    "DenoiseSharpen unpremult, alpha 1.5|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+mean=0.2,0.4,0.6,1.5+tol=1e-5||-i Source=solid:0.2,0.4,0.6,1.5 $_ds_pe"
    "DenoiseSharpen unpremult, NaN alpha|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+mean=0.2,0.4,0.6,1+tol=1e-5||--nonfinite-inputs -i Source=file:pe.pfm+penan.alpha.pfm $_ds_pe"
    "DenoiseSharpen unpremult, +inf alpha|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+mean=0.2,0.4,0.6,inf+tol=1e-5||--nonfinite-inputs -i Source=file:pe.pfm+peinf.alpha.pfm $_ds_pe"
    "DenoiseSharpen unpremult, -inf alpha|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+mean=0.1,0.2,0.3,-inf+tol=1e-5||--nonfinite-inputs -i Source=file:pe.pfm+peninf.alpha.pfm $_ds_pe"
    # the 8-bit and 16-bit Noise output with (Un)premult (ofxsPremultByInput before the offset difference): no
    # difference on the constant colour, and none in the alpha, left out: half the range everywhere
    "DenoiseSharpen unpremult, output noise|net.sf.openfx.DenoiseSharpen|filter|byte short|notidentity+mean=0.5,0.5,0.5,0.5+tol=0.003+range=0.49,0.51||-i Source=solid:0.2,0.4,0.6,0.5 $_ds_pe outputMode=1 NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.03"
    "DenoiseSharpen 1 unpremult, alpha 1e-8|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+mean=0,0,0,1e-8+tol=1e-5||-m 1 -i Source=solid:0.2,0.4,0.6,1e-8 $_ds_pe"
)
_ds_in="Source=file:dsnoise.pfm+dsnoise.alpha.pfm Mask=none AnalysisSource=none AnalysisMask=none"
_ds_lock="analysisLock=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.01 cbagNoiseLevelHigh=0.02 crbbNoiseLevelHigh=0.02 cbagNoiseLevelLow=0.005 crbbNoiseLevelVeryLow=0.002"
# the analysis rectangle is canonical: 137 covers the 128 pixels of dsnoise.pfm at hostDemo's PAR of 16/15 (at 128,
# the Source and the AnalysisMask fetched in the rectangle were 120 pixels wide)
_ds_rect="bottomLeft=0,0 size=137,96"
# DenoiseSharpen 2 with (Un)premult and only A checked: the alpha is left out, so nothing is processed, an identity
# (the input's means); version 1 denoises the alpha
_ds_aonly="-i Source=file:dsnoise.pfm+dsnoise.alpha.pfm -i Mask=none -i AnalysisSource=none -i AnalysisMask=none --frames 0 $_ds_lock premult=1 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.03 alphaNoiseLevelMedium=0.01"
tests+=(
    "DenoiseSharpen unpremult, only A checked|net.sf.openfx.DenoiseSharpen|filter|float|identity+mean=0.442153,0.428086,0.414031,0.5999705+tol=1e-6||$_ds_aonly"
    "DenoiseSharpen 1 unpremult, only A checked|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+mean=0.44,0.43,0.41,0.6+tol=0.01||-m 1 $_ds_aonly"
)
while IFS='|' read -r _name _d _check _args; do
    tests+=("DenoiseSharpen stages $_name|net.sf.openfx.DenoiseSharpen|filter|$_d|$_check||$(_stage_inputs "$_ds_in" "--frames 0 $_args")")
done << EOF
YCbCr adaptive|*|nonconst+notidentity|$_ds_lock
YCbCr global threshold|float|nonconst+notidentity+mean=0.441,0.427,0.413,0.6+tol=0.002|$_ds_lock adaptiveRadius=0
YCbCr global threshold large|float|nonconst+notidentity|$_ds_lock adaptiveRadius=0 -i Source=file:dstilenoise.pfm
linear wavelet|float|nonconst+notidentity|useB3Spline=0 $_ds_lock
linear wavelet global threshold|float|nonconst+notidentity|useB3Spline=0 adaptiveRadius=0 $_ds_lock
Lab|*|nonconst+notidentity|colorModel=1 $_ds_lock
gamma RGB R unchecked|*|nonconst+notidentity|colorModel=2 $_ds_lock NatronOfxParamProcessR=0
linear RGB|float|nonconst+notidentity+mean=0.442,0.428,0.414,0.6+tol=0.002|colorModel=3 adaptiveRadius=2 $_ds_lock
sharpen Y only|short float|nonconst+notidentity|$_ds_lock sharpenAmount=2 sharpenSize=5
sharpen all channels|float|nonconst+notidentity|colorModel=2 $_ds_lock sharpenAmount=2 sharpenLuminance=0
sharpen size 0|float|nonconst+notidentity|$_ds_lock sharpenAmount=1 sharpenSize=0
output noise|byte short|nonconst+notidentity+mean=0.5,0.5,0.5,0.5+tol=0.005+range=0.1,0.9|$_ds_lock outputMode=1
output sharpen|byte short|nonconst+notidentity+mean=0.5,0.5,0.5,0.5+tol=0.005+range=0.1,0.9|$_ds_lock outputMode=2 sharpenAmount=3
output noise mask mix|byte short|nonconst+notidentity+mean=0.5,0.5,0.5,0.5+tol=0.005+range=0.38,0.58|$_ds_lock outputMode=1 -i Mask=file:dsnoise.pfm+dsmask.alpha.pfm mix=0.7 maskInvert=1
output noise mask fringe|byte short|nonconst+notidentity+mean=0.5,0.5,0.5,0.5+tol=0.005+range=0.47,0.53|$_ds_lock outputMode=1 -i Mask=file:dsnoise.pfm+dsmask.alpha.pfm maskFringe=1 --window 120,0,128,96
output noise|float|nonconst+notidentity+mean=-0.000745,-0.000637,-0.000657,0+tol=0.0001|$_ds_lock outputMode=1
output sharpen|float|nonconst+notidentity|$_ds_lock outputMode=2 sharpenAmount=3
output sharpen no denoise|float|nonconst+notidentity+max=0.201,0.185,0.168,0+tol=0.005|analysisLock=1 outputMode=2 sharpenAmount=1
output sharpen no denoise scale 0.5|float|nonconst+notidentity+max=0.133,0.123,0.111,0+tol=0.005|analysisLock=1 outputMode=2 sharpenAmount=1 --scale 0.5
alpha|float|nonconst+notidentity|$_ds_lock NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.03 alphaNoiseLevelMedium=0.01
amounts and gains|float|nonconst+notidentity|$_ds_lock denoiseAmount=0.6 ylrAmount=0.5 cbagGain=2 noiseLevelGain=1.2 enableFreqMedium=0 gainFreqHigh=1.5
mask mix premult|float|nonconst+notidentity|$_ds_lock -i Mask=file:dsnoise.pfm+dsmask.alpha.pfm mix=0.7 maskInvert=1 premult=1
scale 0.5|float|nonconst+notidentity|$_ds_lock --scale 0.5
tile|float|nonconst+notidentity+tile|$_ds_lock --window 20,10,90,70
tile adaptive radius 4 noise|float|nonconst+notidentity+tile|colorModel=3 $_ds_lock -i Source=file:dstilenoise.pfm --window 600,400,700,500
tile adaptive radius 1|float|nonconst+notidentity+tile|colorModel=3 adaptiveRadius=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.03 ylrNoiseLevelLow=0.03 ylrNoiseLevelVeryLow=0.03 analysisLock=1 -i Source=file:dstile.pfm --window 100,60,200,140
RGB|float|comps=RGB+nonconst+notidentity|--components rgba,rgb,alpha $_ds_lock -i Source=file:dsnoise.pfm#rgb
Alpha|float|comps=Alpha+nonconst+notidentity|$_ds_lock -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm#alpha NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.03
Alpha output noise R unchecked|float|comps=Alpha+nonconst+notidentity|$_ds_lock -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm#alpha NatronOfxParamProcessR=0 NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.03 outputMode=1
small image|float|nonconst+notidentity|colorModel=3 $_ds_lock -i Source=file:mergea.pfm+mergea.alpha.pfm NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.1
analysis|float|nonconst|$_ds_rect -s analyzeNoiseLevels
analysis linear wavelet Lab|float|nonconst|$_ds_rect useB3Spline=0 colorModel=1 -s analyzeNoiseLevels
analysis mask alpha|float|nonconst|$_ds_rect NatronOfxParamProcessA=1 -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm -s analyzeNoiseLevels
analysis mask|float|nonconst+value:ylrNoiseLevelHigh=0.0180037+value:ylrNoiseLevelMedium=0.0200157|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm -s analyzeNoiseLevels
analysis mask, Mask Invert|float|nonconst+value:ylrNoiseLevelHigh=0.0180037+value:ylrNoiseLevelMedium=0.0200157|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm maskInvert=1 -s analyzeNoiseLevels
analysis mask inverted|float|nonconst+value:ylrNoiseLevelHigh=0.0309121+value:ylrNoiseLevelMedium=0.0305711|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm analysisMaskInvert=1 -s analyzeNoiseLevels
analysis source|float|nonconst|$_ds_rect -i AnalysisSource=file:dsnoise.pfm+dsmask.alpha.pfm -s analyzeNoiseLevels
EOF
# The analysis inputs keep their own components and pixel aspect ratio, and the Output follows the Source: in the
# general context, an RGB Source with an RGBA AnalysisSource renders RGB and opaque (the host's default would be
# RGBA, "RGBA if any of the inputs is RGBA", and the RGB Source failed the render), and the analysis reads the
# AnalysisSource's colours, the same noise levels as the RGBA Source's; an RGB AnalysisSource for an RGBA Source gives
# the same colour noise levels and alpha 1 (no alpha noise). In the filter context, where the Output has the Source's
# components, the premultiplication is the Source's, not the RGBA AnalysisSource's. The analysis rectangle is in canonical coordinates: at
# PAR 2, x from 90 to 256 is pixels 45 to 128, wide enough for the analysis (read as pixels, 90 to 128 was too narrow),
# and it gives the noise levels of the same pixels at the default PAR, x from 48 to 136.6.
tests+=(
    "DenoiseSharpen general RGB Source, RGBA AnalysisSource|net.sf.openfx.DenoiseSharpen|general|float|comps=RGB+premult=Opaque+nonconst+value:ylrNoiseLevelHigh=0.0180037+value:ylrNoiseLevelMedium=0.0200157||--components rgba,rgb,alpha -i Source=file:dsnoise.pfm#rgb -i AnalysisSource=file:dsnoise.pfm+dsnoise.alpha.pfm -i Mask=none -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm --frames 0 $_ds_rect -s analyzeNoiseLevels"
    "DenoiseSharpen RGBA Source, RGB AnalysisSource|net.sf.openfx.DenoiseSharpen|general|float|comps=RGBA+nonconst+value:ylrNoiseLevelHigh=0.0180037+value:ylrNoiseLevelMedium=0.0200157+value:alphaNoiseLevelHigh=0||--components rgba,rgb,alpha -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm -i AnalysisSource=file:dsnoise.pfm#rgb -i Mask=none -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm --frames 0 $_ds_rect NatronOfxParamProcessA=1 -s analyzeNoiseLevels"
    "DenoiseSharpen filter RGB Source, RGBA AnalysisSource premult|net.sf.openfx.DenoiseSharpen|filter|float|comps=RGB+premult=Opaque+nonconst||$(_stage_inputs "Source=file:dsnoise.pfm#rgb Mask=none AnalysisSource=file:dsnoise.pfm+dsnoise.alpha.pfm AnalysisMask=none" "--frames 0 $_ds_lock")"
    "DenoiseSharpen analysis rectangle at PAR 2|net.sf.openfx.DenoiseSharpen|filter|float|nonconst+value:ylrNoiseLevelHigh=0.0158848+value:ylrNoiseLevelMedium=0.0180935||$(_stage_inputs "$_ds_in" "--frames 0 --par=2 bottomLeft=90,0 size=166,96 -s analyzeNoiseLevels")"
    "DenoiseSharpen analysis rectangle, same pixels at the default PAR|net.sf.openfx.DenoiseSharpen|filter|float|nonconst+value:ylrNoiseLevelHigh=0.0158848+value:ylrNoiseLevelMedium=0.0180935||$(_stage_inputs "$_ds_in" "--frames 0 bottomLeft=48,0 size=88.6,96 -s analyzeNoiseLevels")"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 1 extrapolates the effect
    "DenoiseSharpen mask 1|net.sf.openfx.DenoiseSharpen|filter|float|tol=1e-5+mean=0.4414081,0.4274484,0.413374,0.5999705+max=0.7571554,0.6720536,0.5959156,0.9297038||-i Mask=solid:1,1,1,1 -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm -i AnalysisSource=none -i AnalysisMask=none --frames 0 analysisLock=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.01 cbagNoiseLevelHigh=0.02 crbbNoiseLevelHigh=0.02 cbagNoiseLevelLow=0.005 crbbNoiseLevelVeryLow=0.002"
    "DenoiseSharpen mask 1.5|net.sf.openfx.DenoiseSharpen|filter|float|tol=1e-5+mean=0.4414081,0.4274484,0.413374,0.5999705+max=0.7571554,0.6720536,0.5959156,0.9297038||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm -i AnalysisSource=none -i AnalysisMask=none --frames 0 analysisLock=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.01 cbagNoiseLevelHigh=0.02 crbbNoiseLevelHigh=0.02 cbagNoiseLevelLow=0.005 crbbNoiseLevelVeryLow=0.002"
    "DenoiseSharpen mask -0.5|net.sf.openfx.DenoiseSharpen|filter|float|tol=1e-5+mean=0.4421533,0.4280858,0.4140314,0.5999705+max=0.8129057,0.7137779,0.6396036,0.9297038||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm -i AnalysisSource=none -i AnalysisMask=none --frames 0 analysisLock=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.01 cbagNoiseLevelHigh=0.02 crbbNoiseLevelHigh=0.02 cbagNoiseLevelLow=0.005 crbbNoiseLevelVeryLow=0.002"
    "DenoiseSharpen 1 mask 1.5|net.sf.openfx.DenoiseSharpen|filter|float|tol=1e-5+mean=0.4410355,0.4271297,0.4130453,0.5999705+max=0.765906,0.6750258,0.6152771,0.9297038||-m 1 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm -i AnalysisSource=none -i AnalysisMask=none --frames 0 analysisLock=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.01 cbagNoiseLevelHigh=0.02 crbbNoiseLevelHigh=0.02 cbagNoiseLevelLow=0.005 crbbNoiseLevelVeryLow=0.002"
)
unset _ds_in _ds_lock _ds_rect _name _d _check _args
