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
_ds_in="Source=file:dsnoise.pfm+dsnoise.alpha.pfm Mask=none AnalysisSource=none AnalysisMask=none"
_ds_lock="analysisLock=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.01 cbagNoiseLevelHigh=0.02 crbbNoiseLevelHigh=0.02 cbagNoiseLevelLow=0.005 crbbNoiseLevelVeryLow=0.002"
_ds_rect="bottomLeft=0,0 size=128,96"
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
analysis mask|float|nonconst+value:ylrNoiseLevelHigh=0.0183787+value:ylrNoiseLevelMedium=0.0204826|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm -s analyzeNoiseLevels
analysis mask, Mask Invert|float|nonconst+value:ylrNoiseLevelHigh=0.0183787+value:ylrNoiseLevelMedium=0.0204826|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm maskInvert=1 -s analyzeNoiseLevels
analysis mask inverted|float|nonconst+value:ylrNoiseLevelHigh=0.0309121+value:ylrNoiseLevelMedium=0.0305711|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm analysisMaskInvert=1 -s analyzeNoiseLevels
analysis source|float|nonconst|$_ds_rect -i AnalysisSource=file:dsnoise.pfm+dsmask.alpha.pfm -s analyzeNoiseLevels
EOF
unset _ds_in _ds_lock _ds_rect _name _d _check _args
