/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2021 The Natron Developers
 * (C) 2013-2018 INRIA
 *
 * openfx-misc is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-misc is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * OFX DenoiseSharpen plugin.
 */

/*
   TODO:
   - add "Luminance Blend [0.7]" and "Chrominance Blend [1.0]" settings to YCbCr and Lab, which is like "mix", but only on luminance or chrominance.
   - bandlets (see fig 25 of http://www.cmap.polytechnique.fr/~mallat/papiers/07-NumerAlgo-MallatPeyre-BandletsReview.pdf )
   - edge-aware version
   - estimate a per-intensity noise gain, based on analysis of the HH1 subband, in conjunction with the first smoothed level. analyze the noise in one channel only (luminance or green).
   is this is film, analyze at 9 values from 0.1 to 1.0, with a geometric progression, thus x = 0.1*a^i for i = 0..8, whith a = (1/0.1)^(1./8) = 1.13314845307
   if this is digital, use an arithmetic progression, x=0.1 + 0.1*i

   Notes on edge-aware version:

   - multiply side weights (which are 1 for now) by exp(-||c_i(p)-c_i(q)||^2/(2sigma_r^2) and normalize the total weight
   - the problem is that the filtering order (column, then rows, or rows, then columns) has a strong influence on the result. Check
   - can be color or luminance difference

   - Hanika et al. test several values of sigma_r and

   - In the context of denoising by bilateral filtering,
   Liu et al. [41] show that adapting the range parameter σr to estimates of the local noise level yields
   more satisfying results. The authors recommend a linear dependence:
   σ_r = 1.95 σ_n, where σ_n is the local noise level estimate.
   [41]  C. Liu, W. T. Freeman, R. Szeliski, and S. Kang, “Noise estimation from a single image,” in Proceedings of the Conference on IEEE Computer Vision and Pattern Recognition, volume 1, pp. 901–908, 2006.

   - as an estimate of sigma_n, we can use the
 */

//#define DEBUG_STDOUT // output debugging messages on stdout (for Resolve)

#if defined(_OPENMP)
#define _GLIBCXX_PARALLEL // enable libstdc++ parallel STL algorithm (eg nth_element, sort...)
#include <omp.h>
#else
#define kUseMultithread // define to use the multithread suite
#endif
#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm> // max
#include <sstream>
#include <string>
#include <memory> // unique_ptr
#ifdef DEBUG_STDOUT
#include <iostream>
#define DBG(x) (x)
#else
#define DBG(x) (void)0
#endif
#ifdef DEBUG
#include <iostream>
#include <cstdio>
#define DBG_(x) (x)
#else
#define DBG_(x) (void)0
#endif

#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h" // ofxsMaskRoDExcludesRenderWindow
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsLut.h"
#include "ofxsRectangleInteract.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"
#include "ofxsCopier.h"
#include "ofxsNonFinite.h" // finiteSample
#include "ofxsAnalysisScope.h" // InAnalysisScope, ProgressScope
#include "ofxOld.h"

#include <mutex>

using namespace OFX;
#ifdef DEBUG_STDOUT
using std::cout;
using std::endl;
#endif

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "DenoiseSharpen"
#define kPluginGrouping "Filter"
#define kPluginDescriptionShort \
    "Denoise and/or sharpen images using wavelet-based algorithms.\n" \
    "\n" \
    "## Description\n" \
    "\n" \
    "This plugin allows the separate denoising of image channels in multiple color spaces using wavelets, using the BayesShrink algorithm, and can also sharpen the image details.\n" \
    "\n" \
    "Noise levels for each channel may be either set manually, or analyzed from the image data in each wavelet subband using the MAD (median absolute deviation) estimator.\n" \
    "Noise analysis is based on the assumption that the noise is Gaussian and additive (it is not intensity-dependent). If there is speckle or salt-and-pepper noise in the images, the Median or SmoothPatchBased filters may be more appropriate.\n" \
    "The color model specifies the channels and the transforms used. Noise levels have to be re-adjusted or re-analyzed when changing the color model.\n" \
    "\n" \
    "## Basic Usage\n" \
    "\n" \
    "The input image should be in linear RGB.\n" \
    "\n" \
    "For most footage, the effect works best by keeping the default Y'CbCr color model. The color models are made to work with Rec.709 data, but DenoiseSharpen will still work if the input is in another colorspace, as long as the input is linear RGB:\n" \
    "\n" \
    "- The Y'CbCr color model uses the Rec.709 opto-electronic transfer function to convert from RGB to R'G'B' and the the Rec.709 primaries to convert from R'G'B' to Y'CbCr.\n" \
    "- The L * a * b color model uses the Rec.709 RGB primaries to convert from RGB to L * a * b.\n" \
    "- The R'G'B' color model uses the Rec.709 opto-electronic transfer function to convert from RGB to R'G'B'.\n" \
    "- The RGB color model (linear) makes no assumption about the RGB color space, and works directly on the RGB components, assuming additive noise. This is the only option if the noisy source contains negative values. If, say, the noise is known to be multiplicative, one can convert the images to Log before denoising, use this option, and convert back to linear after denoising.\n" \
    "- The Alpha channel, if processed, is always considered to be linear.\n" \
    "\n" \
    "The simplest way to use this plugin is to leave the noise analysis area to the whole image, and click \"Analyze Noise Levels\". Once the analysis is done, \"Lock Noise Analysis\" is checked in order to avoid modifying the essential parameters by mistake.\n" \
    "\n" \
    "If the image has many textured areas, it may be preferable to select an analysis area with flat colors, free from any details, shadows or highlights, to avoid considering texture as noise. The AnalysisMask input can be used to mask the analysis, if the rectangular area is not appropriate. Any non-zero pixels in the mask are taken into account (the zero pixels if Invert AnalysisMask is checked; the Invert checkbox of the Mask input only applies to the render). A good option for the AnalysisMask would be to take the inverse of the output of an edge detector and clamp it correctly so that all pixels near the edges have a value of zero.\n" \
    "\n" \
    "The analysis warns if the analysis area is likely to give wrong noise levels: a color channel has many clipped values, or the area contains details or texture rather than flat areas (only the processed channels are checked), or the AnalysisMask leaves too few pixels. The warning is shown in the \"Analysis Warning\" parameter (hidden when there is no warning), until the next analysis or a change of the color model or of B3 Spline Interpolation. The coarse wavelet levels see the image up to about 15 pixels (linear wavelet) or 30 pixels (B3 spline wavelet) outside the AnalysisMask, so masking out an edge may not clear a warning about very low frequencies: the mask should also leave out a margin of that width around the edges.\n" \
    "\n" \
    "If the sequence to be denoised does not have enough flat areas, you can also connect a reference footage with the same kind of noise to the AnalysisSource input: that source will be used for the analysis only. If no source with flat areas is available, and noise analysis can only be performed on areas which also contain details, it is often preferable to disable very low, low, and sometimes medium frequencies in the \"Frequency Tuning\" parameters group, or at least to lower their gain, since they may be misestimated by the noise analysis process.\n" \
    "If the noise is IID (independent and identically distributed), such as digital sensor noise, only \"Denoise High Frequencies\" should be checked. If the noise has some grain (i.e. it comes from lossy compression of noisy images by a camera, or it is scanned film), then you may want to enable medium frequencies as well. If low and very low frequencies are enabled, but the analysis area is not a flat zone, the signal itself (i.e. the noise-free image) could be considered as noise, and the result may exhibit low contrast and blur.\n" \
    "\n" \
    "To check what details have been kept after denoising, you can raise the Sharpen Amount to something like 10, and then adjust the Noise Level Gain to get the desired denoising amount, until no noise is left and only image details remain in the sharpened image. You can then reset the Sharpen Amount to zero, unless you actually want to enhance the contrast of your denoised footage.\n" \
    "\n" \
    "You can also check what was actually removed from the original image by selecting the \"Noise\" Output mode (instead of \"Result\"). If too many image details are visible in the noise, noise parameters may need to be tuned.\n"


#define kPluginDescription kPluginDescriptionShort
#define kPluginIdentifier "net.sf.openfx.DenoiseSharpen"
// History:
// version 1.0: initial version
// version 1.1: warn when the noise analysis region is unsuitable (clipped values, details, too few pixels),
//              with the analysisWarning status parameter (the analysis and the render are unchanged);
//              NaN/inf-safe premultiply (SupportExt #73, #79);
//              a NaN Mask sample is outside the analysis mask, as a 0 sample (#220);
//              with the R'G'B' or RGB color model and R unchecked, the blue channel is denoised (#323)
//              with an Alpha image, the Noise and Sharpen outputs show the difference if A is checked
//              (they followed R)
//              the finest computed level is sharpened too (level 0, or the level of the render scale: the
//              sharpening depended on the render scale, and the finest level, which has the largest
//              weight, was not sharpened)
//              with the B3 spline and an Adaptive Radius of 1, the border read around a tile covers the
//              adaptive window of the coarsest level (it was 15 pixels short, so tiles differed from the full render)
//              with an Adaptive Radius above 0, the summed-area table of the squared coefficients is in double
//              (it was in float, whose large sums far from its origin, the corner of the source window, rounded
//              differently in a tile and in the full render, by up to about 1e-3) (#636)
//              with an Adaptive Radius of 0, the sum of the squared coefficients of a level is added up column by
//              column, not in the order the threads finish, so that renders are the same from run to run (#637)
//              the AnalysisSource and the AnalysisMask keep their own depth, components and pixel aspect ratio, and
//              the Output follows the Source: connecting them no longer changes the output's format, the analysis
//              rectangle is converted to pixels with the analysed image's pixel aspect ratio (it was read as
//              pixels), and the AnalysisMask is read at the canonical position of each analysed pixel
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult (off by default)
//      divides and re-multiplies by 1 - alpha
// version 2.0 (#557): the weight of the mask (after Invert Mask and Fringe) times Mix is clamped to [0, 1], as in
//              the reference host: a mask outside [0, 1] no longer extrapolates the effect (version 1 is kept, with
//              the raw mask)
//              the (Un)premult rule of the reference host (SupportExt #414): with (Un)premult on, the colour is divided
//              by the input alpha only where it is in (0, 1), and multiplied back by the input alpha, which is left
//              unprocessed even if A is checked (A is then disabled): black where it is 0 or less, processed as it is
//              where it is 1 or more; connecting a premultiplied Source no longer checks (Un)premult (version 1 is
//              kept, with the former rule and the automatic check)
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 2 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kVersionPremultReference 2 // the first major version with PremultRuleEnum::ePremultRuleReference
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
// the Output follows the Source, whatever AnalysisSource and AnalysisMask are (getClipPreferences())
#define kSupportsMultipleClipPARs true
#define kSupportsMultipleClipDepths true
#define kRenderThreadSafety eRenderFullySafe

#define kClipSourceHint "The footage to be denoised. If nothing is connected to the AnalysisSource input, this is also used for noise analysis."
#define kClipMaskHint "Optional mask, read from its alpha: the result is applied in proportion to the mask, so the Source is output unchanged where the mask is 0 (where it is 1 with Invert Mask)."
#define kClipAnalysisSource "AnalysisSource"
#define kClipAnalysisSourceHint "An optional noise source. If connected, this is used instead of the Source input for the noise analysis. This is used to analyse noise from some footage by apply it on another footage, in case the footage to be denoised does not have enough flat areas."
#define kClipAnalysisMask "AnalysisMask"
#define kClipAnalysisMaskHint "An optional mask for the analysis area. This mask is intersected with the Analysis Rectangle. Non-zero pixels are taken into account in the noise analysis phase (zero pixels if Invert AnalysisMask is checked)."

#define kParamAnalysisMaskInvert "analysisMaskInvert"
#define kParamAnalysisMaskInvertLabel "Invert AnalysisMask"
#define kParamAnalysisMaskInvertHint "When checked, the noise analysis takes into account the pixels where the AnalysisMask is zero, instead of the non-zero ones. The Invert checkbox of the Mask input only applies to the render, not to the analysis."

#ifdef OFX_EXTENSIONS_NATRON
#define kParamProcessR kNatronOfxParamProcessR
#define kParamProcessRLabel kNatronOfxParamProcessRLabel
#define kParamProcessRHint kNatronOfxParamProcessRHint
#define kParamProcessG kNatronOfxParamProcessG
#define kParamProcessGLabel kNatronOfxParamProcessGLabel
#define kParamProcessGHint kNatronOfxParamProcessGHint
#define kParamProcessB kNatronOfxParamProcessB
#define kParamProcessBLabel kNatronOfxParamProcessBLabel
#define kParamProcessBHint kNatronOfxParamProcessBHint
#define kParamProcessA kNatronOfxParamProcessA
#define kParamProcessALabel kNatronOfxParamProcessALabel
#define kParamProcessAHint kNatronOfxParamProcessAHint
#else
#define kParamProcessR      "processR"
#define kParamProcessRLabel "R"
#define kParamProcessRHint  "Process red channel."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G"
#define kParamProcessGHint  "Process green channel."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B"
#define kParamProcessBHint  "Process blue channel."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A"
#define kParamProcessAHint  "Process alpha channel."
#endif

#define kParamOutputMode "outputMode"
#define kParamOutputModeLabel "Output"
#define kParamOutputModeHint "Select which image is output when analysis is locked. When analysis is not locked, the effect does nothing (the output is the source image). The Noise and Sharpen outputs are the difference between the result and the source. Float images hold the plain difference: 0 means no difference, and the unprocessed channels are 0. 8-bit and 16-bit images cannot hold negative values: the difference is computed before rounding, then offset by half the range and clamped, so 0.5 means no difference (also in the unprocessed channels, which have no difference), and differences beyond -0.5 or +0.5 are clipped."
#define kParamOutputModeOptionResult "Result", "The result of denoising and sharpening the Source image.", "result"
#define kParamOutputModeOptionNoise "Noise", "An image containing what would be added to the image to denoise it. If 'Denoise Amount' is zero, this image should be black (0.5 grey in 8-bit and 16-bit images). It should look like noise alone: image detail showing in it means that the denoising is too strong and smooths the picture; then lower the noise levels or the noise level gain.", "noise"
#define kParamOutputModeOptionSharpen "Sharpen", "An image containing what would be added to the image to sharpen it. If 'Sharpen Amount' is zero, this image should be black (0.5 grey in 8-bit and 16-bit images). It should show image detail alone: noise showing in it means that the denoising is too weak, and that the sharpening amplifies the remaining noise; then raise the noise levels or the noise level gain.", "sharpen"
enum OutputModeEnum
{
    eOutputModeResult = 0,
    eOutputModeNoise,
    eOutputModeSharpen,
};

#define kParamColorModel "colorModel"
#define kParamColorModelLabel "Color Model"
#define kParamColorModelHint "The colorspace where denoising is performed. These colorspaces assume that input and output use the Rec.709/sRGB chromaticities and the D65 illuminant, but should tolerate other input colorspaces (the output colorspace will always be the same as the input colorspace). Noise levels are reset when the color model is changed."
#define kParamColorModelOptionYCbCr "Y'CbCr(A)", "The YCbCr color model has one luminance channel (Y) which contains most of the detail information of an image (such as brightness and contrast) and two chroma channels (Cb = blueness, Cr = reddness) that hold the color information. Note that this choice drastically affects the result. Uses the Rec.709 opto-electronic transfer function to convert from RGB to R'G'B' and the the Rec.709 primaries to convert from R'G'B' to Y'CbCr.", "ycbcr"
#define kParamColorModelOptionLab "CIE L*a*b(A)", "CIE L*a*b* is a color model in which chrominance is separated from lightness and color distances are perceptually uniform. Note that this choice drastically affects the result. Uses the Rec.709 primaries to convert from RGB to L*a*b.", "cielab"
#define kParamColorModelOptionRGB "R'G'B'(A)", "The R'G'B' color model (gamma-corrected RGB) separates an image into channels of red, green, and blue. Note that this choice drastically affects the result. Uses the Rec.709 opto-electronic transfer function to convert from RGB to R'G'B'.", "gammargb"
#define kParamColorModelOptionLinearRGB "RGB(A)", "The Linear RGB color model processes the raw linear components. Usually a bad choice, except when denoising non-color data (e.g. depth or motion vectors). No assumption is made about the RGB color space.", "linearrgb"
enum ColorModelEnum
{
    eColorModelYCbCr = 0,
    eColorModelLab,
    eColorModelRGB,
    eColorModelLinearRGB,
    eColorModelAny, // used for channelLabel()
};

#define kGroupAnalysis "analysis"
#define kGroupAnalysisLabel "Analysis"
#define kParamAnalysisLock "analysisLock"
#define kParamAnalysisLockLabel "Lock Analysis and Apply"
#define kParamAnalysisLockHint "Lock all noise analysis parameters and apply denoising. When the analysis is not locked, the source image is output."
#define kParamB3 "useB3Spline"
#define kParamB3Label "B3 Spline Interpolation"
#define kParamB3Hint "For wavelet decomposition, use a 5x5 filter based on B3 spline interpolation rather than a 3x3 Lagrange linear filter. Noise levels are reset when this setting is changed. The influence of this parameter is minimal, and it should not be changed."
#define kParamAnalysisFrame "analysisFrame"
#define kParamAnalysisFrameLabel "Analysis Frame"
#define kParamAnalysisFrameHint "The frame number where the noise levels were analyzed."

#define kGroupNoiseLevels "noiseLevels"
#define kGroupNoiseLevelsLabel "Noise Levels"
#define kParamNoiseLevelHint "Adjusts the noise variance of the selected channel for the given noise frequency. May be estimated from image data by pressing the \"Analyze Noise\" button."
#define kParamNoiseLevelMax 0.05 // noise level is at most 1/sqrt(12) ~=0.29 (stddev of a uniform distribution between 0 and 1)
#define kParamYLRNoiseLevel "ylrNoiseLevel"
#define kParamYLRNoiseLevelLabel "Y/L/R Level"
#define kParamYNoiseLevelLabel "Y Level"
#define kParamLNoiseLevelLabel "L Level"
#define kParamRNoiseLevelLabel "R Level"
#define kParamCbAGNoiseLevel "cbagNoiseLevel"
#define kParamCbAGNoiseLevelLabel "Cb/A/G Level"
#define kParamCbNoiseLevelLabel "Cb Level"
#define kParamANoiseLevelLabel "A Level"
#define kParamGNoiseLevelLabel "G Level"
#define kParamCrBBNoiseLevel "crbbNoiseLevel"
#define kParamCrBBNoiseLevelLabel "Cr/B/B Level"
#define kParamCrNoiseLevelLabel "Cr Level"
#define kParamBNoiseLevelLabel "B Level"
#define kParamAlphaNoiseLevel "alphaNoiseLevel"
#define kParamAlphaNoiseLevelLabel "Alpha Level"
#define kParamHigh "High"
#define kParamNoiseLevelHighLabel " (High)"
#define kParamMedium "Medium"
#define kParamNoiseLevelMediumLabel " (Medium)"
#define kParamLow "Low"
#define kParamNoiseLevelLowLabel " (Low)"
#define kParamVeryLow "VeryLow"
#define kParamNoiseLevelVeryLowLabel " (Very Low)"
#define kParamAnalyzeNoiseLevels "analyzeNoiseLevels"
#define kParamAnalyzeNoiseLevelsLabel "Analyze Noise Levels"
#define kParamAnalyzeNoiseLevelsHint "Computes the noise levels from the current frame and current color model. To use the same settings for the whole sequence, analyze a frame that is representative of the sequence. If a mask is set, it is used to compute the noise levels from areas where the mask is non-zero. If there are keyframes on the noise level parameters, this sets a keyframe at the current frame. The noise levels can then be fine-tuned. The \"Analysis Warning\" parameter is shown if the analysis region is likely to give wrong noise levels (clipped values, details or texture, too few pixels)."

#define kParamAnalysisWarning "analysisWarning"
#define kParamAnalysisWarningLabel "Analysis Warning"
#define kParamAnalysisWarningHint "Set by \"Analyze Noise Levels\" if the analysis region is likely to give wrong noise levels: a channel has many clipped values, or the region contains details or texture rather than flat areas, or the AnalysisMask leaves too few pixels. Empty (and hidden) if the last analysis found no problem. The coarse wavelet levels see up to about 15 pixels (linear) or 30 pixels (B3 spline) outside the AnalysisMask, so a mask may not clear a warning about very low frequencies. The analysis results are not changed: the noise levels may still be used, but it is better to analyze a flat area, free from details, shadows, highlights and clipped values."

// Noise analysis checks (issue #142). These only produce a warning: the analysis results never depend on them.
// The thresholds below are initial values, chosen from simulations, to be tuned from user feedback.
// NaN: the checks contain no division by a value that can be zero and no NaN test. NaN or Inf values in the
// input image (input data) may only change the warning, never the noise levels.
//
// Minimum size of the analysis window, in pixels (an error, as before: the analysis is not done).
#define kAnalysisMinSize 80
// Minimum number of analyzed pixels when an AnalysisMask is connected (a warning): the same number of pixels as the
// minimum window.
#define kAnalysisMinSamples (kAnalysisMinSize * kAnalysisMinSize)
// Clipping: a color channel is clipped in the analysis region if more than this fraction of its (unpremultiplied)
// values are equal to the minimum value of the region, and that minimum is <= 0, or to the maximum value of the
// region, and that maximum is >= 1. For byte and short images, these are the values 0 and 255/65535. Comparing to
// the extremal values of the region, rather than only to 0 and 1, avoids warning about float HDR (> 1) or negative
// noisy values, which are rarely exactly equal. Clipped values have no noise: if a fraction p of the detail
// coefficients are zero, the MAD (median of the absolute values) is the (0.5-p)/(1-p) quantile of the noise, so the
// noise is underestimated by 2.3% at p=2%, 6% at p=5%, 13% at p=10% (Gaussian noise). 2% is about the statistical
// uncertainty of the estimate on the minimum window.
#define kAnalysisClipFractionMax 0.02
// Details or texture: for Gaussian noise, the absolute wavelet detail coefficients of a level are half-normal, so
// the ratio of their 90th percentile to their median is 1.6449/0.6745 = 2.44; edges, details and texture give
// heavier tails. On simulated 80x80 regions, pure noise (white, correlated, quantized or Laplacian) gave ratios up
// to 2.9 (3.2 at the coarsest B3 spline level: false warnings are possible there on small windows), and regions
// with edges, flat shapes or clipped values 3 to 30. Not checked: the finest level (quantized low noise gives
// ratios above 4), and levels whose median is 0 (their noise estimate cannot be too high). Smooth Gaussian-like
// textures look like correlated noise, and are not detected.
#define kAnalysisDetailRatioMax 3.5
#define kAnalysisDetailQuantile 0.9

#define kParamNoiseLevelGain "noiseLevelGain"
#define kParamNoiseLevelGainLabel "Noise Level Gain"
#define kParamNoiseLevelGainHint "Global gain to apply to the noise level thresholds. 0 means no denoising, 1 means use the estimated thresholds multiplied by the per-frequency gain and the channel gain. The default value (1.0) is rather conservative (it does not destroy any kind of signal). Values around 1.1 or 1.2 usually give more pleasing results."

#define kParamDenoiseAmount "denoiseAmount"
#define kParamDenoiseAmountLabel "Denoise Amount"
#define kParamDenoiseAmountHint "The amount of denoising to apply. 0 means no denoising (which may be useful to sharpen without denoising), between 0 and 1 does a soft thresholding of below the thresholds, thus keeping some noise, and 1 applies the threshold strictly and removes everything below the thresholds. This should be used only if you want to keep some noise, for example for noise matching. This value is multiplied by the per-channel amount se in the 'Channel Tuning' group. Remember that the thresholds are multiplied by the per-frequency gain, the channel gain, and the Noise Level Gain first."

#define kGroupTuning "freqTuning"
#define kGroupTuningLabel "Frequency Tuning"
#define kParamEnable "enableFreq"
#define kParamGain "gainFreq"
#define kParamEnableHighLabel "Denoise High Frequencies"
#define kParamEnableHighHint "Check to enable the high frequency noise level thresholds. It is recommended to always leave this checked."
#define kParamGainHighLabel "High Gain"
#define kParamGainHighHint "Gain to apply to the high frequency noise level thresholds. 0 means no denoising, 1 means use the estimated thresholds multiplied by the channel Gain and the Noise Level Gain."
#define kParamEnableMediumLabel "Denoise Medium Frequencies"
#define kParamEnableMediumHint "Check to enable the medium frequency noise level thresholds. Can be disabled if the analysis area contains high frequency texture, or if the the noise is known to be IID (independent and identically distributed), for example if this is only sensor noise and lossless compression is used, and not grain or compression noise."
#define kParamGainMediumLabel "Medium Gain"
#define kParamGainMediumHint "Gain to apply to the medium frequency noise level thresholds. 0 means no denoising, 1 means use the estimated thresholds multiplied by the channel Gain and the Noise Level Gain."
#define kParamEnableLowLabel "Denoise Low Frequencies"
#define kParamEnableLowHint "Check to enable the low frequency noise level thresholds. Must be disabled if the analysis area contains texture, or if the noise is known to be IID (independent and identically distributed), for example if this is only sensor noise and lossless compression is used, and not grain or compression noise."
#define kParamGainLowLabel "Low Gain"
#define kParamGainLowHint "Gain to apply to the low frequency noise level thresholds. 0 means no denoising, 1 means use the estimated thresholds multiplied by the channel Gain and the Noise Level Gain."
#define kParamEnableVeryLowLabel "Denoise Very Low Frequencies"
#define kParamEnableVeryLowHint "Check to enable the very low frequency noise level thresholds. Can be disabled in most cases. Must be disabled if the analysis area contains texture, or if the noise is known to be IID (independent and identically distributed), for example if this is only sensor noise and lossless compression is used, and not grain or compression noise."
#define kParamGainVeryLowLabel "Very Low Gain"
#define kParamGainVeryLowHint "Gain to apply to the very low frequency noise level thresholds. 0 means no denoising, 1 means use the estimated thresholds multiplied by the channel Gain and the global Noise Level Gain."

#define kParamAdaptiveRadius "adaptiveRadius"
#define kParamAdaptiveRadiusLabel "Adaptive Radius"
#define kParamAdaptiveRadiusHint "Radius of the window where the signal level is analyzed at each scale. If zero, the signal level is computed from the whole image, which may excessively blur the edges if the image has many flat color areas. A reasonable value should to be in the range 2-4."
#define kParamAdaptiveRadiusDefault 4

#define kGroupChannelTuning "channelTuning"
#define kGroupChannelTuningLabel "Channel Tuning"
#define kParamChannelGainHint "Gain to apply to the thresholds for this channel. 0 means no denoising, 1 means use the estimated thresholds multiplied by the per-frequency gain and the global Noise Level Gain."
#define kParamYLRGain "ylrGain"
#define kParamYLRGainLabel "Y/L/R Gain"
#define kParamYGainLabel "Y Gain"
#define kParamLGainLabel "L Gain"
#define kParamRGainLabel "R Gain"
#define kParamCbAGGain "cbagGain"
#define kParamCbAGGainLabel "Cb/A/G Gain"
#define kParamCbGainLabel "Cb Gain"
#define kParamAGainLabel "A Gain"
#define kParamGGainLabel "G Gain"
#define kParamCrBBGain "crbbGain"
#define kParamCrBBGainLabel "Cr/B/B Gain"
#define kParamCrGainLabel "Cr Gain"
#define kParamBGainLabel "B Gain"
#define kParamAlphaGain "alphaGain"
#define kParamAlphaGainLabel "Alpha Gain"

#define kParamAmountHint "The amount of denoising to apply to the specified channel. 0 means no denoising, between 0 and 1 does a soft thresholding of below the thresholds, thus keeping some noise, and 1 applies the threshold strictly and removes everything below the thresholds. This should be used only if you want to keep some noise, for example for noise matching. This value is multiplied by the global Denoise Amount. Remember that the thresholds are multiplied by the per-frequency gain, the channel gain, and the Noise Level Gain first."
#define kParamYLRAmount "ylrAmount"
#define kParamYLRAmountLabel "Y/L/R Amount"
#define kParamYAmountLabel "Y Amount"
#define kParamLAmountLabel "L Amount"
#define kParamRAmountLabel "R Amount"
#define kParamCbAGAmount "cbagAmount"
#define kParamCbAGAmountLabel "Cb/A/G Amount"
#define kParamCbAmountLabel "Cb Amount"
#define kParamAAmountLabel "A Amount"
#define kParamGAmountLabel "G Amount"
#define kParamCrBBAmount "crbbAmount"
#define kParamCrBBAmountLabel "Cr/B/B Amount"
#define kParamCrAmountLabel "Cr Amount"
#define kParamBAmountLabel "B Amount"
#define kParamAlphaAmount "alphaAmount"
#define kParamAlphaAmountLabel "Alpha Amount"


#define kGroupSharpen "sharpen"
#define kGroupSharpenLabel "Sharpen"

#define kParamSharpenAmount "sharpenAmount"
#define kParamSharpenAmountLabel "Sharpen Amount"
#define kParamSharpenAmountHint "Adjusts the amount of sharpening applied. Be careful that only components that are above the noise levels are enhanced, so the noise level gain parameters are very important for proper sharpening. For example, if 'Noise Level Gain' is set to zero (0), then noise is sharpened as well as signal. If the 'Noise Level Gain' is set to one (1), only signal is sharpened. In order to sharpen without denoising, set the 'Denoise Amount' parameter to zero (0)."

// see setup() for the difference between this and the GIMP wavelet sharpen's radius
#define kParamSharpenSize "sharpenSize"
#define kParamSharpenSizeLabel "Sharpen Size"
#define kParamSharpenSizeHint "Adjusts the size of the sharpening. For very unsharp images it is recommended to use higher values. Default is 10."

#define kParamSharpenLuminance "sharpenLuminance"
#define kParamSharpenLuminanceLabel "Sharpen Y Only"
#define kParamSharpenLuminanceHint "Sharpens luminance only (if colormodel is R'G'B', sharpen only RGB). This avoids color artifacts to appear. Colour sharpness in natural images is not critical for the human eye."

// Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
#define kParamDefaultsNormalised "defaultsNormalised"

#define kLevelMax 4 // 7 // maximum level for denoising

#define kProgressAnalysis // define to enable progress for analysis
//#define kProgressRender // define to enable progress for render


// the analysis progress starts and ends with a ProgressScope (analyzeNoiseLevels())
#ifdef kProgressAnalysis
#define progressUpdateAnalysis(x) progressUpdate(x)
#else
#define progressUpdateAnalysis(x) unused(x)
#endif

#ifdef kProgressRender
#define progressStartRender(x) progressStart(x)
#define progressUpdateRender(x) progressUpdate(x)
#define progressEndRender() progressEnd()
#else
#define progressStartRender(x) unused(x)
#define progressUpdateRender(x) unused(x)
#define progressEndRender() ( (void)0 )
#endif

static bool gHostSupportsDefaultCoordinateSystem = true; // for kParamDefaultsNormalised
// those are the noise levels on HHi subands that correspond to a
// Gaussian noise, with the dcraw "a trous" wavelets.
// dcraw's version:
//static const float noise[] = { 0.8002,   0.2735,   0.1202,   0.0585,    0.0291,    0.0152,    0.0080,     0.0044 };
// my version (use a NoiseCImg with sigma=1 on input, and uncomment the printf below to get stdev
//static const float noise[] = { 0.800519, 0.272892, 0.119716, 0.0577944, 0.0285969, 0.0143022, 0.00723830, 0.00372276 };
//static const float noise[] = { 0.800635, 0.272677, 0.119736, 0.0578772, 0.0288094, 0.0143987, 0.00715343, 0.00360457 };
//static const float noise[] = { 0.800487, 0.272707, 0.11954,  0.0575443, 0.0285203, 0.0142214, 0.00711241, 0.00362163 };
//static const float noise[] = { 0.800539, 0.273004, 0.119987, 0.0578018, 0.0285823, 0.0143751, 0.00710835, 0.00360699 };
//static const float noise[] = { 0.800521, 0.272831, 0.119881, 0.0578049, 0.0287941, 0.0144411, 0.00739661, 0.00370236 };
//static const float noise[] = { 0.800543, 0.272880, 0.119764, 0.0577759, 0.0285594, 0.0143134, 0.00717619, 0.00366561 };
//static const float noise[] = { 0.800370, 0.272859, 0.119750, 0.0577506, 0.0285429, 0.0144341, 0.00733049, 0.00362141 };
static const float noise[] = { 0.8005f,   0.2729f,   0.1197f,   0.0578f,    0.0286f,    0.0144f,    0.0073f,     0.0037f };

// for B3 Splines, the noise levels are different
//static const float noise_b3[] = { 0.890983, 0.200605, 0.0855252, 0.0412078, 0.0204200, 0.0104461, 0.00657528, 0.00447530 };
//static const float noise_b3[] = { 0.890774, 0.200587, 0.0855374, 0.0411216, 0.0205889, 0.0104974, 0.00661727, 0.00445607 };
//static const float noise_b3[] = { 0.890663, 0.200599, 0.0854052, 0.0412852, 0.0207739, 0.0104784, 0.00634701, 0.00447869  };
//static const float noise_b3[] = { 0.890611, 0.200791, 0.0856202, 0.0412572, 0.0206385, 0.0103060, 0.00653794, 0.00458579  };
//static const float noise_b3[] = { 0.890800, 0.200619, 0.0856033, 0.0412239, 0.0206324, 0.0104488, 0.00664716, 0.00440302  };
//static const float noise_b3[] = { 0.890912, 0.200739, 0.0856778, 0.0412566, 0.0205922, 0.0103516, 0.00650336, 0.00445504  };
static const float noise_b3[] = { 0.8908f,   0.2007f,   0.0855f,    0.0412f,    0.0206f,    0.0104f,    0.0065f,     0.0045f  };

#if defined(_OPENMP)
#define abort_test() if ( !omp_get_thread_num() && abort() ) { throwSuiteStatusException(kOfxStatFailed); }
// OpenMP 2.5 specs (https://www.openmp.org/wp-content/uploads/spec25.pdf):
// "The for-loop must be a structured block, and in addition, its execution
// must not be terminated by a break statement."
// So we must use continue instead of break.
// Besides, it seems like even throwing an exception from the master thread is risky,
// so let's wait till the loop is finished.
// Version that throws an exception from the master thread:
//   #define abort_test_loop() if ( abort() ) { if ( !omp_get_thread_num() ) {throwSuiteStatusException(kOfxStatFailed);}
//                                              else { continue;} }
// Version that never throws an exception inside a loop:
#define abort_test_loop() if ( abort() ) { continue;}
#else
#define abort_test() if ( abort() ) { throwSuiteStatusException(kOfxStatFailed); }
#define abort_test_loop() abort_test()
#endif

static std::unique_ptr<Color::LutManager<std::mutex> > gLutManager;
static int gLutManagerUsers = 0; // the loaded versions of the plug-in: the first load creates gLutManager, the last
                                 // unload deletes it

static void
lutManagerLoad()
{
    if (gLutManagerUsers == 0) {
        gLutManager = std::make_unique<Color::LutManager<std::mutex> >(); // counted only once it exists (a throw counts nothing)
    }
    ++gLutManagerUsers;
}

static void
lutManagerUnload()
{
    if (--gLutManagerUsers == 0) {
        gLutManager.reset();
    }
}

template<typename T>
static inline void
unused(const T&) {}

static
const char*
fToParam(unsigned f)
{
    switch (f) {
    case 0:

        return kParamHigh;
    case 1:

        return kParamMedium;
    case 2:

        return kParamLow;
    case 3:

        return kParamVeryLow;
    default:

        return "";
    }
}

static
const char*
fToLabel(unsigned f)
{
    switch (f) {
    case 0:

        return kParamNoiseLevelHighLabel;
    case 1:

        return kParamNoiseLevelMediumLabel;
    case 2:

        return kParamNoiseLevelLowLabel;
    case 3:

        return kParamNoiseLevelVeryLowLabel;
    default:

        return "";
    }
}

static
std::string
channelParam(unsigned c,
             unsigned f)
{
    const char* fstr = fToParam(f);

    if (c == 3) {
    }
    switch (c) {
    case 0:

        return std::string(kParamYLRNoiseLevel) + fstr;
    case 1:

        return std::string(kParamCbAGNoiseLevel) + fstr;
    case 2:

        return std::string(kParamCrBBNoiseLevel) + fstr;
    case 3:

        return std::string(kParamAlphaNoiseLevel) + fstr;
    default:
        break;
    }
    assert(false);

    return std::string();
}

static
std::string
enableParam(unsigned f)
{
    const char* fstr = fToParam(f);

    return std::string(kParamEnable) + fstr;
}

static
std::string
gainParam(unsigned f)
{
    const char* fstr = fToParam(f);

    return std::string(kParamGain) + fstr;
}

static
std::string
channelLabel(ColorModelEnum e,
             unsigned c,
             unsigned f)
{
    const char* fstr = fToLabel(f);

    if (c == 3) {
        return std::string(kParamAlphaNoiseLevelLabel) + fstr;
    }
    switch (e) {
    case eColorModelYCbCr:
        switch (c) {
        case 0:

            return std::string(kParamYNoiseLevelLabel) + fstr;
        case 1:

            return std::string(kParamCbNoiseLevelLabel) + fstr;
        case 2:

            return std::string(kParamCrNoiseLevelLabel) + fstr;
        default:
            break;
        }
        break;

    case eColorModelLab:
        switch (c) {
        case 0:

            return std::string(kParamLNoiseLevelLabel) + fstr;
        case 1:

            return std::string(kParamANoiseLevelLabel) + fstr;
        case 2:

            return std::string(kParamBNoiseLevelLabel) + fstr;
        default:
            break;
        }
        break;

    case eColorModelRGB:
    case eColorModelLinearRGB:
        switch (c) {
        case 0:

            return std::string(kParamRNoiseLevelLabel) + fstr;
        case 1:

            return std::string(kParamGNoiseLevelLabel) + fstr;
        case 2:

            return std::string(kParamBNoiseLevelLabel) + fstr;
        default:
            break;
        }
        break;

    case eColorModelAny:
        switch (c) {
        case 0:

            return std::string(kParamYLRNoiseLevelLabel) + fstr;
        case 1:

            return std::string(kParamCbAGNoiseLevelLabel) + fstr;
        case 2:

            return std::string(kParamCrBBNoiseLevelLabel) + fstr;
        default:
            break;
        }
        break;
    } // switch
    assert(false);

    return std::string();
} // channelLabel

// the short name of an analysis channel, for the analysis warnings
static
const char*
analysisChannelName(ColorModelEnum e,
                    unsigned c)
{
    static const char* const names[3][3] = { { "Y", "Cb", "Cr" }, { "L", "a", "b" }, { "R", "G", "B" } };

    if (c >= 3) {
        return "Alpha";
    }
    switch (e) {
    case eColorModelYCbCr:

        return names[0][c];
    case eColorModelLab:

        return names[1][c];
    default:

        return names[2][c];
    }
}

// append "channel (frequencies)" to os if some levels of the channel contain details, for the analysis warnings
static
void
appendDetailChannel(std::ostringstream& os,
                    const char* channel,
                    const bool detail[4])
{
    static const char* const freqName[4] = { "high", "medium", "low", "very low" };
    bool first = true;

    for (unsigned f = 0; f < 4; ++f) {
        if (!detail[f]) {
            continue;
        }
        if (first) {
            if ( !os.str().empty() ) {
                os << ", ";
            }
            os << channel << " (" << freqName[f];
            first = false;
        } else {
            os << ", " << freqName[f];
        }
    }
    if (!first) {
        os << " frequencies)";
    }
}

static
const char*
amountLabel(ColorModelEnum e,
            unsigned c)
{
    if (c == 3) {
        return kParamAlphaAmountLabel;
    }
    switch (e) {
    case eColorModelYCbCr:
        switch (c) {
        case 0:

            return kParamYAmountLabel;
        case 1:

            return kParamCbAmountLabel;
        case 2:

            return kParamCrAmountLabel;
        default:
            break;
        }
        break;

    case eColorModelLab:
        switch (c) {
        case 0:

            return kParamLAmountLabel;
        case 1:

            return kParamAAmountLabel;
        case 2:

            return kParamBAmountLabel;
        default:
            break;
        }
        break;

    case eColorModelRGB:
    case eColorModelLinearRGB:
        switch (c) {
        case 0:

            return kParamRAmountLabel;
        case 1:

            return kParamGAmountLabel;
        case 2:

            return kParamBAmountLabel;
        default:
            break;
        }
        break;

    case eColorModelAny:
        switch (c) {
        case 0:

            return kParamYLRAmountLabel;
        case 1:

            return kParamCbAGAmountLabel;
        case 2:

            return kParamCrBBAmountLabel;
        default:
            break;
        }
        break;
    } // switch
    assert(false);

    return "";
} // amountLabel

static
const char*
channelGainLabel(ColorModelEnum e,
                 unsigned c)
{
    if (c == 3) {
        return kParamAlphaGainLabel;
    }
    switch (e) {
    case eColorModelYCbCr:
        switch (c) {
        case 0:

            return kParamYGainLabel;
        case 1:

            return kParamCbGainLabel;
        case 2:

            return kParamCrGainLabel;
        default:
            break;
        }
        break;

    case eColorModelLab:
        switch (c) {
        case 0:

            return kParamLGainLabel;
        case 1:

            return kParamAGainLabel;
        case 2:

            return kParamBGainLabel;
        default:
            break;
        }
        break;

    case eColorModelRGB:
    case eColorModelLinearRGB:
        switch (c) {
        case 0:

            return kParamRGainLabel;
        case 1:

            return kParamGGainLabel;
        case 2:

            return kParamBGainLabel;
        default:
            break;
        }
        break;

    case eColorModelAny:
        switch (c) {
        case 0:

            return kParamYLRGainLabel;
        case 1:

            return kParamCbAGGainLabel;
        case 2:

            return kParamCrBBGainLabel;
        default:
            break;
        }
        break;
    } // switch
    assert(false);

    return "";
} // channelGainLabel

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class DenoiseSharpenPlugin
    : public ImageEffect
{
    struct Params;

public:

    /** @brief ctor */
    DenoiseSharpenPlugin(OfxImageEffectHandle handle,
                         int majorVersion)
        : ImageEffect(handle)
        , _lut( gLutManager->Rec709Lut() ) // TODO: work in different colorspaces
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _analysisSrcClip(NULL)
        , _analysisMaskClip(NULL)
        , _processR(NULL)
        , _processG(NULL)
        , _processB(NULL)
        , _processA(NULL)
        , _outputMode(NULL)
        , _colorModel(NULL)
        , _analysisLock(NULL)
        , _btmLeft(NULL)
        , _size(NULL)
        , _hiDPI(NULL)
        , _analysisFrame(NULL)
        , _analyze(NULL)
        , _analysisWarning(NULL)
        , _noiseLevel()
        , _adaptiveRadius(NULL)
        , _noiseLevelGain(NULL)
        , _denoiseAmount(NULL)
        , _enableFreq()
        , _gainFreq()
        , _channelGain()
        , _amount()
        , _sharpenAmount(NULL)
        , _sharpenSize(NULL)
        , _sharpenLuminance(NULL)
        , _premult(NULL)
        , _premultChannel(NULL)
        , _premultInvert(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _analysisMaskInvert(NULL)
        , _maskFringe(NULL)
        , _premultChanged(NULL)
        , _b3(NULL)
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) )
        , _premultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) )
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (_dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA ||
                             _dstClip->getPixelComponents() == ePixelComponentAlpha) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() ||
                               _srcClip->getPixelComponents() == ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA ||
                               _srcClip->getPixelComponents() == ePixelComponentAlpha) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _analysisSrcClip = fetchClip(kClipAnalysisSource);
        assert( _analysisSrcClip && (!_analysisSrcClip->isConnected() ||
                                     _analysisSrcClip->getPixelComponents() == ePixelComponentRGB ||
                                     _analysisSrcClip->getPixelComponents() == ePixelComponentRGBA ||
                                     _analysisSrcClip->getPixelComponents() == ePixelComponentAlpha) );
        _analysisMaskClip = fetchClip(kClipAnalysisMask);
        assert(!_analysisMaskClip || !_analysisMaskClip->isConnected() || _analysisMaskClip->getPixelComponents() == ePixelComponentAlpha);

        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = ( paramExists(kParamPremultInvert) ? fetchBooleanParam(kParamPremultInvert) : NULL );
        assert(_premult && _premultChannel);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = ( paramExists(kParamMaskFringe) ? fetchBooleanParam(kParamMaskFringe) : NULL );
        assert(_mix && _maskInvert);
        _analysisMaskInvert = fetchBooleanParam(kParamAnalysisMaskInvert);
        assert(_analysisMaskInvert);

        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);


        // fetch noise parameters
        _outputMode = fetchChoiceParam(kParamOutputMode);
        _colorModel = fetchChoiceParam(kParamColorModel);
        _analysisLock = fetchBooleanParam(kParamAnalysisLock);
        _btmLeft = fetchDouble2DParam(kParamRectangleInteractBtmLeft);
        _size = fetchDouble2DParam(kParamRectangleInteractSize);
        _hiDPI = paramExists(kParamHiDPI) ? fetchBooleanParam(kParamHiDPI) : NULL;
        _analysisFrame = fetchIntParam(kParamAnalysisFrame);
        _analyze = fetchPushButtonParam(kParamAnalyzeNoiseLevels);
        _analysisWarning = paramExists(kParamAnalysisWarning) ? fetchStringParam(kParamAnalysisWarning) : NULL;
        syncAnalysisWarningVisibility();

        // noise levels
        for (unsigned f = 0; f < 4; ++f) {
            for (unsigned c = 0; c < 4; ++c) {
                _noiseLevel[c][f] = fetchDoubleParam( channelParam(c, f) );
            }
        }

        _adaptiveRadius = fetchIntParam(kParamAdaptiveRadius);

        _noiseLevelGain = fetchDoubleParam(kParamNoiseLevelGain);

        _denoiseAmount = fetchDoubleParam(kParamDenoiseAmount);

        // frequency tuning
        for (unsigned int f = 0; f < 4; ++f) {
            _enableFreq[f] = fetchBooleanParam( enableParam(f) );
            _gainFreq[f] = fetchDoubleParam( gainParam(f) );
        }

        // channel tuning
        for (unsigned c = 0; c < 4; ++c) {
            _channelGain[c] = fetchDoubleParam( ( c == 0 ? kParamYLRGain :
                                                  ( c == 1 ? kParamCbAGGain :
                                                    (c == 2 ? kParamCrBBGain :
                                                     kParamAlphaGain) ) ) );
            _amount[c] = fetchDoubleParam( ( c == 0 ? kParamYLRAmount :
                                             ( c == 1 ? kParamCbAGAmount :
                                               (c == 2 ? kParamCrBBAmount :
                                                kParamAlphaAmount) ) ) );
        }

        // sharpen
        _sharpenAmount = fetchDoubleParam(kParamSharpenAmount);
        _sharpenSize = fetchDoubleParam(kParamSharpenSize);
        _sharpenLuminance = fetchBooleanParam(kParamSharpenLuminance);

        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);

        _b3 = fetchBooleanParam(kParamB3);

        // honor kParamDefaultsNormalised
        if ( paramExists(kParamDefaultsNormalised) ) {
            // Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
            // handle these ourselves!
            BooleanParam* param = fetchBooleanParam(kParamDefaultsNormalised);
            assert(param);
            bool normalised = param->getValue();
            if (normalised) {
                OfxPointD size = getProjectExtent();
                OfxPointD origin = getProjectOffset();
                OfxPointD p;
                // we must denormalise all parameters for which setDefaultCoordinateSystem(eCoordinatesNormalised) couldn't be done
                //EditBlock eb(*this, kParamDefaultsNormalised);
                p = _btmLeft->getValue();
                _btmLeft->setValue(p.x * size.x + origin.x, p.y * size.y + origin.y);
                p = _size->getValue();
                _size->setValue(p.x * size.x, p.y * size.y);
                param->setValue(false);
            }
        }

        // finally
        syncPrivateData();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template<int nComponents>
    void renderForComponents(const RenderArguments &args);

    template <class PIX, int nComponents, int maxValue>
    void renderForBitDepth(const RenderArguments &args);

    void setup(const RenderArguments &args,
               auto_ptr<const Image>& src,
               auto_ptr<Image>& dst,
               auto_ptr<const Image>& mask,
               Params& p);

    // override the roi call
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        // update the channel labels
        updateLabels();
        updateSecret();
        analysisLock();
        // A has no effect while (Un)premult is on, with the reference rule
        ofxsPremultUpdateProcessAEnabled(_processA, _premult, _premultRule);
        // if adaptiveRadius <= 0, we need to render the whole image anyway, so disable tiles support
        int adaptiveRadius = _adaptiveRadius->getValue();
        setSupportsTiles(adaptiveRadius > 0); // normally allowed only in instancechanged()
    }

    void analyzeNoiseLevels(const InstanceChangedArgs &args);

    template<int nComponents>
    void analyzeNoiseLevelsForComponents(const InstanceChangedArgs &args);

    template <class PIX, int nComponents, int maxValue>
    void analyzeNoiseLevelsForBitDepth(const InstanceChangedArgs &args);

    void updateLabels();

    void updateSecret();

    void wavelet_denoise(float *fimg[3], //!< fimg[0] is the channel to process with intensities between 0. and 1., of size iwidth*iheight, fimg[1] and fimg[2] are working space images of the same size
                         double* sat, //!< a working image of the same size, the summed-area table used when adaptiveRadius > 0 (else NULL)
                         unsigned int iwidth, //!< width of the image
                         unsigned int iheight, //!< height of the image
                         bool b3,
                         const double noiselevels[4], //!< noise levels for high/medium/low/very low frequencies
                         int adaptiveRadius,
                         double denoise_amount, //!< amount parameter
                         double sharpen_amount, //!< contrast boost amount
                         double sharpen_radius, //!< contrast boost radius
                         int startLevel,
                         float a, // progress amount at start
                         float b); // progress increment

    void sigma_mad(float *fimg[4], //!< fimg[0] is the channel to process with intensities between 0. and 1., of size iwidth*iheight, fimg[1-3] are working space images of the same size
                   bool *bimgmask,
                   unsigned int iwidth, //!< width of the image
                   unsigned int iheight, //!< height of the image
                   bool b3,
                   double noiselevels[4], //!< output: the sigma for each frequency
                   bool detail[4], //!< output: true if the detail coefficients of this level are not Gaussian (details or texture)
                   float a, //!< progress amount at start
                   float b); //!< progress increment

    // the stages of wavelet_denoise() and sigma_mad() that run over a whole image (OpenMP or multithread suite)
    void smoothRows(float* fimg_hpass, float* fimg_lpass, unsigned int iwidth, unsigned int iheight, bool b3, int sc);
    double smoothColumns(float* fimg_hpass, float* fimg_lpass, unsigned int iwidth, unsigned int iheight, bool b3, int sc);
    void shrinkAndAddDetails(float* fimg_hpass, float* fimg_0, unsigned int size, float thold, double denoise_amount, double beta);
    void sumSquaresTable(const float* fimg_hpass, double* fimg_sat, unsigned int iwidth, unsigned int iheight);
    void shrinkAndAddDetailsAdaptive(float* fimg_hpass, float* fimg_0, const double* fimg_sat, unsigned int iwidth, unsigned int iheight,
                                     int adaptiveRadiusPixel, double sigma_n_i_sq, double denoise_amount, double beta);
    void addLowPass(float* fimg_0, float* fimg_lpass, unsigned int size);

    // the stages of the render around wavelet_denoise(): the colour model conversion, and the output
    template <class PIX, int nComponents, int maxValue>
    void extractChannels(const Image& src, const Params& p, float* const fimgcolor[3], float* fimgalpha, unsigned int iwidth);
    template <class PIX, int nComponents, int maxValue>
    void writeOutput(const OfxRectI& procWindow, const Image& src, Image& dst, const Image* mask, const Params& p,
                     float* const fimgcolor[3], const float* fimgalpha, unsigned int iwidth);

    // the parameters of the render: the thresholds and amounts of each channel, and the channels that change
    void fetchThresholdsAndAmounts(double time, Params& p);
    static void selectProcessedChannels(Params& p);

    void setAnalysisWarning(const std::string& warning);

    void syncAnalysisWarningVisibility(const std::string& warning);
    void syncAnalysisWarningVisibility();

    template <class PIX, int nComponents, int maxValue>
    std::string clippedChannelsReport(const Image& src,
                                      int srcComponents,
                                      const OfxRectI& srcWindow,
                                      const bool* bimgmask,
                                      bool premult,
                                      int premultChannel,
                                      bool premultInvert,
                                      unsigned int nSamples);

    void analysisLock()
    {
        bool locked = _analysisLock->getValue();

        // unlock the output mode
        _outputMode->setEnabled( locked );
        // lock the color model
        _colorModel->setEnabled( !locked );
        _b3->setEnabled( !locked );
        // disable the interact
        _btmLeft->setEnabled( !locked );
        _size->setEnabled( !locked );
        if (_hiDPI) {
            _hiDPI->setEnabled( !locked );
        }
        // lock the noise levels
        for (unsigned f = 0; f < 4; ++f) {
            for (unsigned c = 0; c < 4; ++c) {
                _noiseLevel[c][f]->setEnabled( !locked );
            }
        }
        _analyze->setEnabled( !locked );
        _analysisMaskInvert->setEnabled( !locked );
    }

private:
    struct Params
    {
        bool doMasking;
        bool maskInvert;
        bool maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
        MaskClampEnum maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)
        bool analysisLock;
        bool premult;
        int premultChannel;
        bool premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
        PremultRuleEnum premultRule; // the (un)premult rule (ofxsMaskMix.h)
        double mix;
        OutputModeEnum outputMode;
        ColorModelEnum colorModel;
        bool b3;
        int startLevel;
        bool process[4];
        double noiseLevel[4][4]; // first index: channel second index: frequency
        int adaptiveRadius;
        double denoise_amount[4];
        double sharpen_amount[4];
        double sharpen_radius;
        OfxRectI srcWindow;

        Params()
            : doMasking(false)
            , maskInvert(false)
            , maskFringe(false)
            , maskClamp(MaskClampEnum::eMaskClampNone)
            , analysisLock(false)
            , premult(false)
            , premultChannel(3)
            , premultInvert(false)
            , premultRule(PremultRuleEnum::ePremultRuleLegacy)
            , mix(1.)
            , outputMode(eOutputModeResult)
            , colorModel(eColorModelYCbCr)
            , b3(false)
            , startLevel(0)
            , adaptiveRadius(0)
            , sharpen_radius(0.5)
        {
            for (unsigned int c = 0; c < 4; ++c) {
                process[c] = true;
                for (unsigned int f = 0; f < 4; ++f) {
                    noiseLevel[c][f] = 0.;
                }
                denoise_amount[c] = 0.;
                sharpen_amount[c] = 0.;
            }
            srcWindow.x1 = srcWindow.x2 = srcWindow.y1 = srcWindow.y2 = 0;
        }

        // true if channel c (0 to 2: the channels of the colour model, 3: alpha) is changed: it has a
        // positive threshold at some frequency and a positive denoise amount, or it is sharpened
        bool changesChannel(int c) const
        {
            return ( (noiseLevel[c][0] > 0 ||
                      noiseLevel[c][1] > 0 ||
                      noiseLevel[c][2] > 0 ||
                      noiseLevel[c][3] > 0) && denoise_amount[c] > 0. ) || sharpen_amount[c] > 0.;
        }
    };

    const Color::Lut* _lut;

    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    Clip *_analysisSrcClip;
    Clip *_analysisMaskClip;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    ChoiceParam* _outputMode;
    ChoiceParam* _colorModel;
    BooleanParam* _analysisLock;
    Double2DParam* _btmLeft;
    Double2DParam* _size;
    BooleanParam* _hiDPI;
    IntParam* _analysisFrame;
    PushButtonParam* _analyze;
    StringParam* _analysisWarning;
    DoubleParam* _noiseLevel[4][4];
    IntParam* _adaptiveRadius;
    DoubleParam* _noiseLevelGain;
    DoubleParam* _denoiseAmount;
    BooleanParam* _enableFreq[4];
    DoubleParam* _gainFreq[4];
    DoubleParam* _channelGain[4];
    DoubleParam* _amount[4];
    DoubleParam* _sharpenAmount;
    DoubleParam* _sharpenSize;
    BooleanParam* _sharpenLuminance;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert; // NULL if there is none (kParamPremultInvert is opt-in)
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _analysisMaskInvert; // only for the analysis (issue #638)
    BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    BooleanParam* _premultChanged; // set to true the first time the user connects src
    BooleanParam* _b3;
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
};

////////////////////////////////////////////////////////////////////////////////
// The algorithm, one function per stage, in the order of the render (DenoiseSharpen.md describes
// each stage): the colour model conversion, the wavelet decomposition (one level at a time), the noise
// thresholds of each level, the shrinkage of the detail coefficients (with the global or the adaptive
// signal level), the sharpening, and the reconstruction; then the output (back to RGB, mask and mix),
// and the noise analysis. Each computation is a function named after what it computes, written once
// and called both by the multithread-suite processors and by the OpenMP loops.

// The R'G'B' and RGB colour models process the three channels separately (each one may be unchecked);
// Y'CbCr and L*a*b* mix them, so that all three are processed if any is.
static inline bool
isRGBColorModel(ColorModelEnum colorModel)
{
    return (colorModel == eColorModelRGB) || (colorModel == eColorModelLinearRGB);
}

// Stage 1, colour model conversion: converts the unpremultiplied colour pix[0..2] (linear RGB; for
// byte images, the samples are taken as already gamma-compressed) in place to the channels of the
// colour model, where the noise is removed: Y'CbCr (Rec. 709 transfer function and primaries),
// L*a*b* (from linear Rec. 709 RGB), R'G'B' (Rec. 709 transfer function) or linear RGB (unchanged).
static inline void
toColorModel(const Color::Lut* lut,
             ColorModelEnum colorModel,
             bool byteImage,
             float pix[3])
{
    if (colorModel == eColorModelLab) {
        if (byteImage) {
            // convert to linear
            for (int c = 0; c < 3; ++c) {
                pix[c] = lut->fromColorSpaceFloatToLinearFloat(pix[c]);
            }
        }
        Color::rgb709_to_lab(pix[0], pix[1], pix[2], &pix[0], &pix[1], &pix[2]);
    } else {
        if ( (colorModel != eColorModelLinearRGB) && !byteImage ) {
            // convert to rec709
            for (int c = 0; c < 3; ++c) {
                pix[c] = lut->toColorSpaceFloatFromLinearFloat(pix[c]);
            }
        }
        if (colorModel == eColorModelYCbCr) {
            Color::rgb_to_ypbpr709(pix[0], pix[1], pix[2], &pix[0], &pix[1], &pix[2]);
        }
    }
}

// The inverse of toColorModel(), back to the RGB of the image (the output stage).
static inline void
fromColorModel(const Color::Lut* lut,
               ColorModelEnum colorModel,
               bool byteImage,
               float pix[3])
{
    if (colorModel == eColorModelLab) {
        Color::lab_to_rgb709(pix[0], pix[1], pix[2], &pix[0], &pix[1], &pix[2]);
        if (byteImage) {
            // convert from linear
            for (int c = 0; c < 3; ++c) {
                pix[c] = lut->toColorSpaceFloatFromLinearFloat(pix[c]);
            }
        }
    } else {
        if (colorModel == eColorModelYCbCr) {
            Color::ypbpr_to_rgb709(pix[0], pix[1], pix[2], &pix[0], &pix[1], &pix[2]);
        }
        if ( (colorModel != eColorModelLinearRGB) && !byteImage ) {
            // convert from rec709
            for (int c = 0; c < 3; ++c) {
                pix[c] = lut->fromColorSpaceFloatToLinearFloat(pix[c]);
            }
        }
    }
}

// The level of the render scale: wavelet level 0 at this render scale is level startLevel at full
// resolution (each level halves the resolution of the details).
inline
int
startLevelFromRenderScale(const OfxPointD& renderScale)
{
    double s = (std::min)(renderScale.x, renderScale.y);

    assert(0. < s && s <= 1.);
    int retval = -(int)std::floor(std::log(s) / OFXS_LN2);
    assert(retval >= 0);

    return retval;
}

// Stage 2, wavelet decomposition: the "a trous" (with holes) algorithm. At level lev, the image is
// smoothed by the separable filter h, whose taps are sc = 2^lev pixels apart, and the detail
// coefficients of the level are the image minus its smoothed version; the next level decomposes the
// smoothed image. hat_transform and wavelet_denoise are from LibRaw 0.17.2 (LGPL 2.1), with local
// modifications.

// h = (0.25,0.5,0.25) linear Lagrange interpolation, with mirroring at the edges.
// could be made edge-aware, maybe?
// - https://www.darktable.org/wp-content/uploads/2011/11/hdl11_talk.pdf
// - https://jo.dreggn.org/home/2011_atrous.pdf
// for the edge-avoiding a trous, just multiply the side coefficients by
// exp(-(dist2/(2.f*sigma_r*sigma_r)));
// where dist2 is the squared color distance with the center, and sigma_r = 0.1
static
void
hat_transform_linear (float *temp, //!< output vector
                      const float *base, //!< input vector
                      int st, //!< input stride (1 for line, iwidth for column)
                      int size, //!< vector size
                      int sc) //!< scale
{
    assert(sc - 1 + sc < size);
    int i;
    for (i = 0; i < sc; ++i) {
        temp[i] = (2 * base[st * i] + base[st * (sc - i)] + base[st * (i + sc)]) / 4;
    }
    for (; i + sc < size; ++i) {
        temp[i] = (2 * base[st * i] + base[st * (i - sc)] + base[st * (i + sc)]) / 4;
    }
    for (; i < size; ++i) {
        temp[i] = (2 * base[st * i] + base[st * (i - sc)] + base[st * ( 2 * size - 2 - (i + sc) )]) / 4;
    }
}

// h = (1/16, 1/4, 3/8, 1/4, 1/16) (Murtagh F.:  Multiscale transform methods in data analysis)
static
void
hat_transform_b3 (float *temp, //!< output vector
                  const float *base, //!< input vector
                  int st, //!< input stride (1 for line, iwidth for column)
                  int size, //!< vector size
                  int sc) //!< scale
{
    assert(2 * sc - 1 + 2 * sc < size);
    int i;
    for (i = 0; i < sc; ++i) {
        temp[i] = (6 * base[st * i] + 4 * base[st * (sc - i)] + 4 * base[st * (i + sc)] + 1 * base[st * (2 * sc - i)] + 1 * base[st * (i + 2 * sc)]) / 16;
    }
    for (; i < 2 * sc; ++i) {
        temp[i] = (6 * base[st * i] + 4 * base[st * (i - sc)] + 4 * base[st * (i + sc)] + 1 * base[st * (2 * sc - i)] + 1 * base[st * (i + 2 * sc)]) / 16;
    }
    for (; i + 2 * sc < size; ++i) {
        temp[i] = (6 * base[st * i] + 4 * base[st * (i - sc)] + 4 * base[st * (i + sc)] + 1 * base[st * (i - 2 * sc)] + 1 * base[st * (i + 2 * sc)]) / 16;
    }
    for (; i + sc < size; ++i) {
        temp[i] = (6 * base[st * i] + 4 * base[st * (i - sc)] + 4 * base[st * (i + sc)] + 1 * base[st * (i - 2 * sc)] + 1 * base[st * ( 2 * size - 2 - (i + 2 * sc) )]) / 16;
    }
    for (; i < size; ++i) {
        temp[i] = (6 * base[st * i] + 4 * base[st * (i - sc)] + 4 * base[st * ( 2 * size - 2 - (i + sc) )] + 1 * base[st * (i - 2 * sc)] + 1 * base[st * ( 2 * size - 2 - (i + 2 * sc) )]) / 16;
    }
}

static
void
hat_transform (float *temp, //!< output vector
               const float *base, //!< input vector
               int st, //!< input stride (1 for line, iwidth for column)
               int size, //!< vector size
               bool b3,
               int sc) //!< scale
{
    if (b3) {
        hat_transform_b3(temp, base, st, size, sc);
    } else {
        hat_transform_linear(temp, base, st, size, sc);
    }
}

// The last level of the decomposition (the levels go from 0 to the returned value), or -1 if the
// image is not processed: kLevelMax at full resolution, one level less for each halving of the render
// scale (startLevel), and fewer if the image is too small for the filter at the coarsest scale
// (hat_transform requires size >= 2*sc for the linear filter, size >= 4*sc for the B3 filter).
static int
lastWaveletLevel(unsigned int iwidth,
                 unsigned int iheight,
                 bool b3,
                 int startLevel)
{
    int maxLevel = kLevelMax - startLevel;

    if (maxLevel < 0) {
        return -1;
    }
    const unsigned int minSize = (std::min)(iwidth, iheight);
    const unsigned int k = b3 ? 4 : 2;
    while ( maxLevel >= 0 && (k << maxLevel) > minSize ) {
        --maxLevel;
    }

    return maxLevel; // -1 if the image is too small to be processed: it is left unchanged
}

// Stage 2a, the row pass of a level: row `row` of `smoothed` is that row of `image` filtered by h at
// scale sc (temp: a buffer of iwidth floats).
static inline void
smoothRow(const float* image,
          float* smoothed,
          float* temp,
          unsigned int iwidth,
          unsigned int row,
          bool b3,
          int sc)
{
    hat_transform (temp, image + row * iwidth, 1, iwidth, b3, sc);
    for (unsigned int col = 0; col < iwidth; ++col) {
        unsigned int i = row * iwidth + col;
        smoothed[i] = temp[col];
    }
}

// Stage 2b, the column pass of a level, on column `col`: `smoothed` holds the rows smoothed by
// smoothRow(), and becomes the image smoothed at this level (filtered by h along the columns too), and
// `image` becomes the detail coefficients of the level, image - smoothed (it can be rebuilt as their
// sum). Returns the sum of the squares of these coefficients (temp: a buffer of iheight floats).
static inline double
smoothColumnAndExtractDetail(float* image,
                             float* smoothed,
                             float* temp,
                             unsigned int iwidth,
                             unsigned int iheight,
                             unsigned int col,
                             bool b3,
                             int sc)
{
    hat_transform (temp, smoothed + col, iwidth, iheight, b3, sc);
    double sumsq = 0.;
    for (unsigned int row = 0; row < iheight; ++row) {
        unsigned int i = row * iwidth + col;
        smoothed[i] = temp[row];
        // compute band-pass image as: (smoothed at this lev)-(smoothed at next lev)
        image[i] -= smoothed[i];
        sumsq += image[i] * image[i];
    }

    return sumsq;
}

// Stage 3, the noise thresholds of a level. The noise levels of the four frequency bands (high,
// medium, low, very low) are the standard deviations of independent noises, measured at full
// resolution: the noise of band f (0 to 3) appears in the detail coefficients of the levels f and
// above, scaled by the response noise[level] of the wavelet to a unit Gaussian noise. Returns the
// variance of the noise in the detail coefficients of `level` (a level at full resolution).
static double
noiseVarianceAtLevel(const double noiselevels[4],
                     int level,
                     bool b3)
{
    // The following corresponds to <https://jo.dreggn.org/home/2011_atrous.pdf>:
    //double sigma_n_i = ( noiselevel * noise[0] / ( 1 << (lev + startLevel) ) );
    // The following uses levels obtained by filtering an actual Gaussian noise:
    double sigma_n_i_sq = 0;
    // sum up the noise from different frequencies
    for (unsigned f = 0; f < 4; ++f) {
        if (level >= (int)f) {
            double k = b3 ? noise_b3[level] : noise[level];
            double sigma_n_i = noiselevels[f] * k;
            sigma_n_i_sq += sigma_n_i * sigma_n_i;
        }
    }

    return sigma_n_i_sq;
}

// The BayesShrink soft threshold (Chang, Yu and Vetterli, 2000) for a noise variance sigma_n^2 and a
// variance of the noisy detail coefficients sigma_y^2 (the mean of their squares):
// T = sigma_n^2 / sqrt(max(0, sigma_y^2 - sigma_n^2)), the noise variance over the estimated standard
// deviation of the signal (1e-30 instead of 0: where there is only noise, T is huge and removes it all).
static inline double
bayesShrinkThreshold(double noiseVariance,
                     double noisyVariance)
{
    return noiseVariance / std::sqrt( (std::max)(1e-30, noisyVariance - noiseVariance) );
}

// Stage 5, sharpening: the gain beta of the details of `level` (a level at full resolution), as in
// GIMP's wavelet sharpen, beta = amount * exp(-(level - radius)^2 / 1.5): largest at the level of the
// Sharpen Size (sharpen_radius), and 0 if the amount is not positive.
static inline double
sharpenWeight(double sharpen_amount,
              int level,
              double sharpen_radius)
{
    if ( !(sharpen_amount > 0.) ) {
        return 0.;
    }

    return sharpen_amount * exp (-( level - sharpen_radius ) * ( level - sharpen_radius ) / 1.5);
}

// Stage 4, shrinkage, and stage 6, reconstruction, for one detail coefficient detail[i]: soft
// thresholding (towards 0 by thold, partially if denoise_amount is below 1), then the shrunk coefficient
// plus beta times the strictly thresholded one (the sharpening) is added to `result`. The finest computed
// level has no `result`: its coefficients are shrunk and sharpened in place, in the image of the result.
static inline void
shrinkAndAddDetail(float* detail,
                   float* result,
                   unsigned int i,
                   float thold,
                   double denoise_amount,
                   double beta)
{
    float fimg_denoised = detail[i];

    // apply smooth threshold
    if (detail[i] < -thold) {
        detail[i] += thold * denoise_amount;
        fimg_denoised += thold;
    } else if (detail[i] >  thold) {
        detail[i] -= thold * denoise_amount;
        fimg_denoised -= thold;
    } else {
        detail[i] *= 1. - denoise_amount;
        fimg_denoised = 0.;
    }
    // add the denoised band to the final image, and its sharpening
    if (result) { // if (hpass != 0)
        result[i] += detail[i] + beta * fimg_denoised;
    } else {
        // the finest computed level is shrunk and sharpened in place, in the final image
        detail[i] += beta * fimg_denoised;
    }
}

// Stage 4, adaptive signal level (Adaptive Radius > 0): the detail coefficients have their own
// variance in a window around each pixel, computed in constant time from a summed-area table of their
// squares. The table is in double: its origin is the corner of the source window, which differs between
// a tile and the full render, and in float the large sums far from it lose the low bits that a window
// sum needs, so that a tile differed from the full render. First pass, on row `row`: the prefix sums of
// the squares along the row.
static inline void
sumSquaresAlongRow(const float* detail,
                   double* sat,
                   unsigned int iwidth,
                   unsigned int row)
{
    double prevsq = 0.;
    for (unsigned int col = 0; col < iwidth; ++col) {
        unsigned int i = row * iwidth + col;
        prevsq += static_cast<double>(detail[i]) * detail[i];
        sat[i] = prevsq;
    }
}

// Second pass, on column `col`: the prefix sums of the row sums along the column, which makes `sat` the
// summed-area table (the sum of the squares of the coefficients below and left of each pixel, included).
static inline void
sumAlongColumn(double* sat,
               unsigned int iwidth,
               unsigned int iheight,
               unsigned int col)
{
    double prev = 0.;
    for (unsigned int row = 0; row < iheight; ++row) {
        unsigned int i = row * iwidth + col;
        prev += sat[i];
        sat[i] = prev;
    }
}

// The mean of the squares of the detail coefficients in the square window of radius `radius` around
// pixel (col, row), clipped to the image, from the summed-area table `sat`.
static inline double
localMeanSquare(const double* sat,
                unsigned int iwidth,
                unsigned int iheight,
                int row,
                int col,
                int radius)
{
    // summed area table (sat) rows and columns: the window is (row_sat_up, row_sat_down] x (col_sat_left, col_sat_right]
    int row_sat_up = (std::max)(row - 1 - radius, -1);
    int row_sat_down = (std::min)(row + radius, (int)iheight - 1);
    int row_sat_size = row_sat_down - row_sat_up;
    int col_sat_left = (std::max)(col - 1 - radius, -1);
    int col_sat_right = (std::min)(col + radius, (int)iwidth - 1);
    int col_sat_size = col_sat_right - col_sat_left;
    double sumsq = ( sat[row_sat_down * iwidth + col_sat_right]
                     - (row_sat_up >= 0 ? sat[row_sat_up * iwidth + col_sat_right] : 0.)
                     - (col_sat_left >= 0 ? sat[row_sat_down * iwidth + col_sat_left] : 0.)
                     + ( (row_sat_up >= 0 && col_sat_left >= 0) ? sat[row_sat_up * iwidth + col_sat_left] : 0. ) );
    int sumsqsize = row_sat_size * col_sat_size;

    return sumsq / sumsqsize;
}

// Stage 4 with the adaptive signal level, on row `row`: each coefficient is shrunk with the BayesShrink
// threshold of the variance of the coefficients in its window (see shrinkAndAddDetail()).
static inline void
shrinkAndAddDetailsAdaptiveRow(float* detail,
                               float* result,
                               const double* sat,
                               unsigned int iwidth,
                               unsigned int iheight,
                               unsigned int row,
                               int adaptiveRadiusPixel,
                               double sigma_n_i_sq,
                               double denoise_amount,
                               double beta)
{
    for (unsigned int col = 0; col < iwidth; ++col) {
        unsigned int i = row * iwidth + col;
        float thold = bayesShrinkThreshold( sigma_n_i_sq, localMeanSquare(sat, iwidth, iheight, (int)row, (int)col, adaptiveRadiusPixel) );
        shrinkAndAddDetail(detail, result, i, thold, denoise_amount, beta);
    }
}

// Stage 8 of the analysis (Analyze Noise Levels): the MAD (median absolute deviation) estimator of the
// noise. The absolute values of the detail coefficients of the analyzed pixels (those of the
// AnalysisMask, if there is one) are copied to `work`, which is partially sorted so that work[n / 2]
// is their median. Returns their number n.
static unsigned int
absoluteDetailsMedian(const float* detail,
                      const bool* mask,
                      unsigned int size,
                      float* work)
{
    // take the absolute value to compute MAD, and extract points within the mask
    unsigned int n;
    if (mask) {
        n = 0;
        for (unsigned int i = 0; i < size; ++i) {
            if (mask[i]) {
                work[n] = std::abs(detail[i]);
                ++n;
            }
        }
    } else {
        for (unsigned int i = 0; i < size; ++i) {
            work[i] = std::abs(detail[i]);
        }
        n = size;
    }
    if (n != 0) {
        std::nth_element(&work[0], &work[n / 2], &work[n]);
    }

    return n;
}

// The standard deviation of a Gaussian noise from the median of the absolute values of its samples
// (absoluteDetailsMedian()): sigma = median / 0.6745.
static inline double
madSigma(const float* work,
         unsigned int n)
{
    return (n == 0) ? 0. : work[n / 2] / 0.6745;
}

// Check that the detail coefficients look like Gaussian noise (see kAnalysisDetailRatioMax): their
// 90% quantile is less than kAnalysisDetailRatioMax times their median. `work` is the output of
// absoluteDetailsMedian(): this only reorders the values above the median, and does not change the
// noise estimate.
static bool
detailsAreNotGaussian(float* work,
                      unsigned int n)
{
    const unsigned int median = n / 2;
    const unsigned int q = (unsigned int)(n * kAnalysisDetailQuantile);
    if ( (q > median) && (q < n) ) {
        std::nth_element(&work[median + 1], &work[q], &work[n]);
        const float q50 = work[median];
        const float qq = work[q];
        // q50 > 0: a zero noise estimate cannot be overestimated. No division (robust with -Ofast).
        return (q50 > 0.f) && (qq > kAnalysisDetailRatioMax * q50);
    }

    return false;
}

// The noise level of the frequency band of a level, from sigma_fullres, the noise of its detail
// coefficients brought to full resolution (madSigma() / noise[level]): the noises of the bands are
// independent, so the band adds sqrt(sigma_fullres^2 - cumulated^2) to the noise of the finer bands
// (cumulated), or nothing if sigma_fullres is not larger. Updates cumulated.
static double
bandNoiseLevel(double sigma_fullres,
               double& cumulated)
{
    if (cumulated <= 0.) {
        cumulated = sigma_fullres;

        return sigma_fullres;
    }
    if (sigma_fullres > cumulated) {
        // subtract the contribution from previous levels
        const double noiselevel = std::sqrt(sigma_fullres * sigma_fullres - cumulated * cumulated);
        cumulated = sigma_fullres;

        return noiselevel;
    }

    // cumulated noiselevel is unchanged
    return 0.;
}

#ifdef kUseMultithread

// The multithread-suite processors of the stages that run over a whole image (without OpenMP): each
// one calls the function of its stage on a range of rows, columns or pixels.
template<bool rows>
class ProcessRowsColsBase
    : public MultiThread::Processor
{
public:
    ProcessRowsColsBase(ImageEffect &instance,
                        float* fimg_hpass,
                        float* fimg_lpass,
                        unsigned int iwidth,
                        unsigned int iheight,
                        bool b3,
                        int sc) // 1 << lev
        : _effect(instance)
        , _fimg_hpass(fimg_hpass)
        , _fimg_lpass(fimg_lpass)
        , _iwidth(iwidth)
        , _iheight(iheight)
        , _b3(b3)
        , _sc(sc)
    {
        assert(_fimg_hpass && _fimg_lpass && _iwidth > 0 && _iheight > 0 && sc > 0);
    }

    /** @brief called to process everything */
    void process(void)
    {
        // make sure there are at least 4096 pixels per CPU and at least 1 line par CPU
        unsigned int nCPUs = ( (std::min)(rows ? _iwidth : _iheight, 4096u) * (rows ? _iheight : _iwidth) ) / 4096u;

        // make sure the number of CPUs is valid (and use at least 1 CPU)
        nCPUs = (std::max)( 1u, (std::min)( nCPUs, MultiThread::getNumCPUs() ) );

        // call the base multi threading code, should put a pre & post thread calls in too
        multiThread(nCPUs);
    }

protected:
    ImageEffect &_effect;      /**< @brief effect to render with */
    float * const _fimg_hpass;
    float * const _fimg_lpass;
    unsigned int const _iwidth;
    unsigned int const _iheight;
    bool const _b3;
    int const _sc;
};

// stage 2a on all rows (smoothRow)
class SmoothRows
    : public ProcessRowsColsBase<true>
{
public:
    SmoothRows(ImageEffect &instance,
               float* fimg_hpass,
               float* fimg_lpass,
               unsigned int iwidth,
               unsigned int iheight,
               bool b3,
               int sc) // 1 << lev
        : ProcessRowsColsBase<true>(instance, fimg_hpass, fimg_lpass, iwidth, iheight, b3, sc)
    {
    }

private:
    /** @brief function that will be called in each thread. ID is from 0..nThreads-1 nThreads are the number of threads it is being run over */
    virtual void multiThreadFunction(unsigned int threadID,
                                     unsigned int nThreads) OVERRIDE FINAL
    {
        int row_begin = 0;
        int row_end = 0;

        MultiThread::getThreadRange(threadID, nThreads, 0, _iheight, &row_begin, &row_end);
        if (row_end <= row_begin) {
            return;
        }
        std::vector<float> temp(_iwidth);
        for (int row = row_begin; row < row_end; ++row) {
            if ( _effect.abort() ) {
                return;
            }
            smoothRow(_fimg_hpass, _fimg_lpass, &temp[0], _iwidth, row, _b3, _sc);
        }
    }
};

// stage 2b on all columns (smoothColumnAndExtractDetail), with the sum of the squares of the details of
// each column in colSumsq[col]
class SmoothColumns
    : public ProcessRowsColsBase<false>
{
public:
    SmoothColumns(ImageEffect &instance,
                  float* fimg_hpass,
                  float* fimg_lpass,
                  unsigned int iwidth,
                  unsigned int iheight,
                  bool b3,
                  int sc, // 1 << lev
                  double* colSumsq)
        : ProcessRowsColsBase<false>(instance, fimg_hpass, fimg_lpass, iwidth, iheight, b3, sc)
        , _colSumsq(colSumsq)
    {
    }

private:
    /** @brief function that will be called in each thread. ID is from 0..nThreads-1 nThreads are the number of threads it is being run over */
    virtual void multiThreadFunction(unsigned int threadID,
                                     unsigned int nThreads) OVERRIDE FINAL
    {
        int col_begin = 0;
        int col_end = 0;

        MultiThread::getThreadRange(threadID, nThreads, 0, _iwidth, &col_begin, &col_end);
        if (col_end <= col_begin) {
            return;
        }
        std::vector<float> temp(_iheight);
        for (int col = col_begin; col < col_end; ++col) {
            if ( _effect.abort() ) {
                return;
            }
            _colSumsq[col] = smoothColumnAndExtractDetail(_fimg_hpass, _fimg_lpass, &temp[0], _iwidth, _iheight, col, _b3, _sc);
        }
    }

    double * const _colSumsq;
};

// stages 4 and 6 on all pixels, with a global threshold (shrinkAndAddDetail)
class ShrinkAndAddDetails
    : public MultiThread::Processor
{
public:
    ShrinkAndAddDetails(ImageEffect &instance,
                        float* fimg_hpass,
                        float* fimg_0,
                        unsigned int size,
                        float thold,
                        double denoise_amount,
                        double beta)
        : _effect(instance)
        , _fimg_hpass(fimg_hpass)
        , _fimg_0(fimg_0)
        , _size(size)
        , _thold(thold)
        , _denoise_amount(denoise_amount)
        , _beta(beta)
    {
        assert(_fimg_hpass && _size > 0);
    }

    /** @brief called to process everything */
    void process(void)
    {
        // make sure there are at least 4096 pixels per CPU
        unsigned int nCPUs = _size / 4096u;

        // make sure the number of CPUs is valid (and use at least 1 CPU)
        nCPUs = (std::max)( 1u, (std::min)( nCPUs, MultiThread::getNumCPUs() ) );

        // call the base multi threading code, should put a pre & post thread calls in too
        multiThread(nCPUs);
    }

private:
    /** @brief function that will be called in each thread. ID is from 0..nThreads-1 nThreads are the number of threads it is being run over */
    virtual void multiThreadFunction(unsigned int threadID,
                                     unsigned int nThreads) OVERRIDE FINAL
    {
        int i_begin = 0;
        int i_end = 0;

        MultiThread::getThreadRange(threadID, nThreads, 0, _size, &i_begin, &i_end);
        if (i_end <= i_begin) {
            return;
        }
        if ( _effect.abort() ) {
            return;
        }
        for (int i = i_begin; i < i_end; ++i) {
            shrinkAndAddDetail(_fimg_hpass, _fimg_0, i, _thold, _denoise_amount, _beta);
        }
    }

private:
    ImageEffect &_effect;      /**< @brief effect to render with */
    float * const _fimg_hpass;
    float * const _fimg_0;
    unsigned int const _size;
    float const _thold;
    double const _denoise_amount;
    double const _beta;
};

// stage 6, the end of the reconstruction: the last smoothed image is added to the result
class AddLowPass
    : public MultiThread::Processor
{
public:
    AddLowPass(ImageEffect &instance,
               float* fimg_0,
               float* fimg_lpass,
               unsigned int size)
        : _effect(instance)
        , _fimg_0(fimg_0)
        , _fimg_lpass(fimg_lpass)
        , _size(size)
    {
        assert(_fimg_0 && _fimg_lpass && _size > 0);
    }

    /** @brief called to process everything */
    void process(void)
    {
        // make sure there are at least 4096 pixels per CPU
        unsigned int nCPUs = _size / 4096u;

        // make sure the number of CPUs is valid (and use at least 1 CPU)
        nCPUs = (std::max)( 1u, (std::min)( nCPUs, MultiThread::getNumCPUs() ) );

        // call the base multi threading code, should put a pre & post thread calls in too
        multiThread(nCPUs);
    }

private:
    /** @brief function that will be called in each thread. ID is from 0..nThreads-1 nThreads are the number of threads it is being run over */
    virtual void multiThreadFunction(unsigned int threadID,
                                     unsigned int nThreads) OVERRIDE FINAL
    {
        int i_begin = 0;
        int i_end = 0;

        MultiThread::getThreadRange(threadID, nThreads, 0, _size, &i_begin, &i_end);
        if (i_end <= i_begin) {
            return;
        }
        if ( _effect.abort() ) {
            return;
        }
        for (int i = i_begin; i < i_end; ++i) {
            _fimg_0[i] += _fimg_lpass[i];
        }
    }

private:
    ImageEffect &_effect;      /**< @brief effect to render with */
    float * const _fimg_0;
    float * const _fimg_lpass;
    unsigned int const _size;
};

// stage 4 with the adaptive signal level, first pass of the summed-area table on all rows (sumSquaresAlongRow)
class SumSquaresAlongRows
    : public MultiThread::Processor
{
public:
    SumSquaresAlongRows(ImageEffect &instance,
                        float const* fimg, // img
                        double* fimgsumsqrow, // sum along rows
                        unsigned int iwidth,
                        unsigned int iheight) // 1 << lev
        : _effect(instance)
        , _fimg(fimg)
        , _fimgsumsqrow(fimgsumsqrow)
        , _iwidth(iwidth)
        , _iheight(iheight)
    {
        assert(_fimg && _fimgsumsqrow && _iwidth > 0 && _iheight > 0);
    }

    /** @brief called to process everything */
    void process(void)
    {
        // make sure there are at least 4096 pixels per CPU and at least 1 line par CPU
        unsigned int nCPUs = ( (std::min)(_iwidth, 4096u) * _iheight ) / 4096u;

        // make sure the number of CPUs is valid (and use at least 1 CPU)
        nCPUs = (std::max)( 1u, (std::min)( nCPUs, MultiThread::getNumCPUs() ) );

        // call the base multi threading code, should put a pre & post thread calls in too
        multiThread(nCPUs);
    }

private:
    /** @brief function that will be called in each thread. ID is from 0..nThreads-1 nThreads are the number of threads it is being run over */
    virtual void multiThreadFunction(unsigned int threadID,
                                     unsigned int nThreads) OVERRIDE FINAL
    {
        int row_begin = 0;
        int row_end = 0;

        MultiThread::getThreadRange(threadID, nThreads, 0, _iheight, &row_begin, &row_end);
        if (row_end <= row_begin) {
            return;
        }
        for (int row = row_begin; row < row_end; ++row) {
            if ( _effect.abort() ) {
                return;
            }
            sumSquaresAlongRow(_fimg, _fimgsumsqrow, _iwidth, row);
        }
    }

private:
    ImageEffect &_effect;      /**< @brief effect to render with */
    float const * const _fimg;
    double * const _fimgsumsqrow;
    unsigned int const _iwidth;
    unsigned int const _iheight;
};

// second pass of the summed-area table on all columns (sumAlongColumn), in place
class SumAlongColumns
    : public MultiThread::Processor
{
public:
    SumAlongColumns(ImageEffect &instance,
                    double* fimgsum, // sums along rows, then the summed-area table
                    unsigned int iwidth,
                    unsigned int iheight) // 1 << lev
        : _effect(instance)
        , _fimgsum(fimgsum)
        , _iwidth(iwidth)
        , _iheight(iheight)
    {
        assert(_fimgsum && _iwidth > 0 && _iheight > 0);
    }

    /** @brief called to process everything */
    void process(void)
    {
        // make sure there are at least 4096 pixels per CPU and at least 1 column per CPU
        unsigned int nCPUs = ( (std::min)(_iheight, 4096u) * _iwidth ) / 4096u;

        // make sure the number of CPUs is valid (and use at least 1 CPU)
        nCPUs = (std::max)( 1u, (std::min)( nCPUs, MultiThread::getNumCPUs() ) );

        // call the base multi threading code, should put a pre & post thread calls in too
        multiThread(nCPUs);
    }

private:
    /** @brief function that will be called in each thread. ID is from 0..nThreads-1 nThreads are the number of threads it is being run over */
    virtual void multiThreadFunction(unsigned int threadID,
                                     unsigned int nThreads) OVERRIDE FINAL
    {
        int col_begin = 0;
        int col_end = 0;

        MultiThread::getThreadRange(threadID, nThreads, 0, _iwidth, &col_begin, &col_end);
        if (col_end <= col_begin) {
            return;
        }
        for (int col = col_begin; col < col_end; ++col) {
            if ( _effect.abort() ) {
                return;
            }
            sumAlongColumn(_fimgsum, _iwidth, _iheight, col);
        }
    }

private:
    ImageEffect &_effect;      /**< @brief effect to render with */
    double * const _fimgsum;
    unsigned int const _iwidth;
    unsigned int const _iheight;
};

// stages 4 and 6 on all rows, with the adaptive signal level (shrinkAndAddDetailsAdaptiveRow)
class ShrinkAndAddDetailsAdaptive
    : public MultiThread::Processor
{
public:
    ShrinkAndAddDetailsAdaptive(ImageEffect &instance,
                                float* fimg_hpass,
                                float* fimg_0,
                                const double* fimg_sat, // summed area table of squared values
                                unsigned int iwidth,
                                unsigned int iheight,
                                int adaptiveRadiusPixel,
                                double sigma_n_i_sq,
                                double denoise_amount,
                                double beta)
        : _effect(instance)
        , _fimg_hpass(fimg_hpass)
        , _fimg_0(fimg_0)
        , _fimg_sat(fimg_sat)
        , _iwidth(iwidth)
        , _iheight(iheight)
        , _adaptiveRadiusPixel(adaptiveRadiusPixel)
        , _sigma_n_i_sq(sigma_n_i_sq)
        , _denoise_amount(denoise_amount)
        , _beta(beta)
    {
        assert(_fimg_hpass && _fimg_sat && _iwidth > 0 && _iheight > 0);
    }

    /** @brief called to process everything */
    void process(void)
    {
        // make sure there are at least 4096 pixels per CPU and at least 1 line par CPU
        unsigned int nCPUs = ( (std::min)(_iwidth, 4096u) * _iheight ) / 4096u;

        // make sure the number of CPUs is valid (and use at least 1 CPU)
        nCPUs = (std::max)( 1u, (std::min)( nCPUs, MultiThread::getNumCPUs() ) );

        // call the base multi threading code, should put a pre & post thread calls in too
        multiThread(nCPUs);
    }

private:
    /** @brief function that will be called in each thread. ID is from 0..nThreads-1 nThreads are the number of threads it is being run over */
    virtual void multiThreadFunction(unsigned int threadID,
                                     unsigned int nThreads) OVERRIDE FINAL
    {
        int row_begin = 0;
        int row_end = 0;

        MultiThread::getThreadRange(threadID, nThreads, 0, _iheight, &row_begin, &row_end);
        if (row_end <= row_begin) {
            return;
        }
        for (int row = row_begin; row < row_end; ++row) {
            if ( _effect.abort() ) {
                return;
            }
            shrinkAndAddDetailsAdaptiveRow(_fimg_hpass, _fimg_0, _fimg_sat, _iwidth, _iheight, row, _adaptiveRadiusPixel, _sigma_n_i_sq, _denoise_amount, _beta);
        }
    } // multiThreadFunction

private:
    ImageEffect &_effect;      /**< @brief effect to render with */
    float * const _fimg_hpass;
    float * const _fimg_0;
    const double * const _fimg_sat;
    unsigned int const _iwidth;
    unsigned int const _iheight;
    int _adaptiveRadiusPixel;
    double _sigma_n_i_sq;
    double const _denoise_amount;
    double const _beta;
};


#endif // ifdef kUseMultithread

// The stages that run over a whole image: with OpenMP, a parallel loop; else, a multithread-suite
// processor (above). Both call the same function of the stage.

// stage 2a, the row pass of level lev (scale sc = 2^lev): fimg_lpass is fimg_hpass smoothed along the rows
void
DenoiseSharpenPlugin::smoothRows(float* fimg_hpass,
                                 float* fimg_lpass,
                                 unsigned int iwidth,
                                 unsigned int iheight,
                                 bool b3,
                                 int sc)
{
#ifdef kUseMultithread
    SmoothRows processor(*this, fimg_hpass, fimg_lpass, iwidth, iheight, b3, sc);
    processor.process();
#else
#   ifdef _OPENMP
#   pragma omp parallel for
#   endif
    for (unsigned int row = 0; row < iheight; ++row) {
        abort_test_loop();
        std::vector<float> temp(iwidth);
        smoothRow(fimg_hpass, fimg_lpass, &temp[0], iwidth, row, b3, sc);
    }
#endif
}

// stage 2b, the column pass of level lev: fimg_lpass becomes the smoothed image, fimg_hpass the detail
// coefficients. Returns the sum of their squares, added up column after column, so that it does not
// depend on the order in which the threads finish.
double
DenoiseSharpenPlugin::smoothColumns(float* fimg_hpass,
                                    float* fimg_lpass,
                                    unsigned int iwidth,
                                    unsigned int iheight,
                                    bool b3,
                                    int sc)
{
    std::vector<double> colSumsq(iwidth, 0.);
#ifdef kUseMultithread
    SmoothColumns processor(*this, fimg_hpass, fimg_lpass, iwidth, iheight, b3, sc, &colSumsq[0]);
    processor.process();
#else
#   ifdef _OPENMP
#   pragma omp parallel for
#   endif
    for (unsigned int col = 0; col < iwidth; ++col) {
        abort_test_loop();
        std::vector<float> temp(iheight);
        colSumsq[col] = smoothColumnAndExtractDetail(fimg_hpass, fimg_lpass, &temp[0], iwidth, iheight, col, b3, sc);
    }
#endif
    double sumsq = 0.;
    for (unsigned int col = 0; col < iwidth; ++col) {
        sumsq += colSumsq[col];
    }

    return sumsq;
}

// stages 4 and 6 with a global threshold, on all the coefficients
void
DenoiseSharpenPlugin::shrinkAndAddDetails(float* fimg_hpass,
                                          float* fimg_0,
                                          unsigned int size,
                                          float thold,
                                          double denoise_amount,
                                          double beta)
{
#ifdef kUseMultithread
    ShrinkAndAddDetails processor(*this, fimg_hpass, fimg_0, size, thold, denoise_amount, beta);
    processor.process();
#else
#   ifdef _OPENMP
#   pragma omp parallel for
#   endif
    for (unsigned int i = 0; i < size; ++i) {
        shrinkAndAddDetail(fimg_hpass, fimg_0, i, thold, denoise_amount, beta);
    }
#endif
}

// stage 4 with the adaptive signal level: fimg_sat becomes the summed-area table of the squares of the
// coefficients of fimg_hpass
void
DenoiseSharpenPlugin::sumSquaresTable(const float* fimg_hpass,
                                      double* fimg_sat,
                                      unsigned int iwidth,
                                      unsigned int iheight)
{
#ifdef kUseMultithread
    {
        SumSquaresAlongRows processor(*this, fimg_hpass, fimg_sat, iwidth, iheight);
        processor.process();
    }
    {
        SumAlongColumns processor(*this, fimg_sat, iwidth, iheight);
        processor.process();
    }
#else
#   ifdef _OPENMP
#   pragma omp parallel for
#   endif
    for (unsigned int row = 0; row < iheight; ++row) {
        abort_test_loop();
        sumSquaresAlongRow(fimg_hpass, fimg_sat, iwidth, row);
    }
    abort_test();
#   ifdef _OPENMP
#   pragma omp parallel for
#   endif
    for (unsigned int col = 0; col < iwidth; ++col) {
        abort_test_loop();
        sumAlongColumn(fimg_sat, iwidth, iheight, col);
    }
#endif
}

// stages 4 and 6 with the adaptive signal level, on all the coefficients
void
DenoiseSharpenPlugin::shrinkAndAddDetailsAdaptive(float* fimg_hpass,
                                                  float* fimg_0,
                                                  const double* fimg_sat,
                                                  unsigned int iwidth,
                                                  unsigned int iheight,
                                                  int adaptiveRadiusPixel,
                                                  double sigma_n_i_sq,
                                                  double denoise_amount,
                                                  double beta)
{
#ifdef kUseMultithread
    ShrinkAndAddDetailsAdaptive processor(*this, fimg_hpass, fimg_0, fimg_sat, iwidth, iheight, adaptiveRadiusPixel, sigma_n_i_sq, denoise_amount, beta);
    processor.process();
#else
#   ifdef _OPENMP
#   pragma omp parallel for
#   endif
    for (unsigned int row = 0; row < iheight; ++row) {
        abort_test_loop();
        shrinkAndAddDetailsAdaptiveRow(fimg_hpass, fimg_0, fimg_sat, iwidth, iheight, row, adaptiveRadiusPixel, sigma_n_i_sq, denoise_amount, beta);
    }
#endif
}

// stage 6, the end of the reconstruction: the last smoothed image fimg_lpass is added to the result
void
DenoiseSharpenPlugin::addLowPass(float* fimg_0,
                                 float* fimg_lpass,
                                 unsigned int size)
{
#ifdef kUseMultithread
    AddLowPass processor(*this, fimg_0, fimg_lpass, size);
    processor.process();
#else
#   ifdef _OPENMP
#   pragma omp parallel for
#   endif
    for (unsigned int i = 0; i < size; ++i) {
        fimg_0[i] += fimg_lpass[i];
    }
#endif
}

// Stages 2 to 6 on one channel: "a trous" wavelet decomposition, BayesShrink soft thresholding,
// sharpening, and reconstruction. From dcraw/UFRaw/LibRaw, with enhancements from GIMP wavelet denoise
// (https://sourceforge.net/p/ufraw/mailman/message/24069162/), and BayesShrink (as described in
// <https://jo.dreggn.org/home/2011_atrous.pdf>): S. G. Chang, Bin Yu and M. Vetterli, "Adaptive wavelet
// thresholding for image denoising and compression," in IEEE Transactions on Image Processing, vol. 9,
// no. 9, pp. 1532-1546, Sep 2000. doi: 10.1109/83.862633
// http://www.csee.wvu.edu/~xinl/courses/ee565/TIP2000.pdf
//
// fimg[0] holds a channel of the image in the colour model; fimg[1] and fimg[2] are the smoothed
// images of two consecutive levels (they alternate), and sat the summed-area table of the adaptive
// signal level (adaptiveRadius > 0). At each level lev (from 0, the finest, to lastWaveletLevel()):
// 1. the current image fimg[hpass] (the channel itself at level 0) is smoothed into fimg[lpass], and
//    fimg[hpass] becomes the detail coefficients of the level (smoothRows(), smoothColumns());
// 2. the noise variance of the level is computed from the noise levels (noiseVarianceAtLevel()), and the
//    variance of the coefficients, over the whole image or in a window around each pixel (adaptive);
// 3. the coefficients are soft-thresholded with the BayesShrink threshold (bayesShrinkThreshold()), and
//    added to fimg[0] with their sharpening (shrinkAndAddDetail(), sharpenWeight()); at level 0, fimg[0]
//    is the detail image itself, shrunk and sharpened in place;
// 4. the smoothed image becomes the current image of the next level.
// Finally, the smoothed image of the last level is added to fimg[0] (addLowPass()).
void
DenoiseSharpenPlugin::wavelet_denoise(float *fimg[3], //!< fimg[0] is the channel to process with intensities between 0. and 1., of size iwidth*iheight, fimg[1] and fimg[2] are working space images of the same size
                                      double* sat, //!< a working image of the same size, the summed-area table used when adaptiveRadius > 0 (else NULL)
                                      unsigned int iwidth, //!< width of the image
                                      unsigned int iheight, //!< height of the image
                                      bool b3,
                                      const double noiselevels[4], //!< noise levels for high/medium/low/very low frequencies
                                      int adaptiveRadius,
                                      double denoise_amount, //!< amount parameter
                                      double sharpen_amount, //!< contrast boost amount
                                      double sharpen_radius, //!< contrast boost radius
                                      int startLevel,
                                      float a, // progress amount at start
                                      float b) // progress increment
{
    const int maxLevel = lastWaveletLevel(iwidth, iheight, b3, startLevel);

    if (maxLevel < 0) {
        return;
    }

    if ( ( ( (noiselevels[0] <= 0.) && (noiselevels[1] <= 0.) && (noiselevels[2] <= 0.) && (noiselevels[3] <= 0.) ) || (denoise_amount <= 0.) ) && (sharpen_amount <= 0.) ) {
        return;
    }

    const unsigned int size = iheight * iwidth;
    int hpass = 0;
    int lpass;
    for (int lev = 0; lev <= maxLevel; lev++) {
        abort_test();
        if (b != 0) {
            progressUpdateRender( a + b * lev / (maxLevel + 1.) );
        }
        lpass = ( (lev & 1) + 1 );
        const int sc = 1 << lev;

        // smooth fimg[hpass], result is in fimg[lpass]:
        // a- smooth rows, result is in fimg[lpass]
        smoothRows(fimg[hpass], fimg[lpass], iwidth, iheight, b3, sc);
        abort_test();
        if (b != 0) {
            progressUpdateRender( a + b * (lev + 0.25) / (maxLevel + 1.) );
        }

        // b- smooth cols, result is in fimg[lpass]
        // compute HHi + its variance
        const double sumsq = smoothColumns(fimg[hpass], fimg[lpass], iwidth, iheight, b3, sc);
        abort_test();
        if (b != 0) {
            progressUpdateRender( a + b * (lev + 0.5) / (maxLevel + 1.) );
        }

        // the level at full resolution
        const int level = lev + startLevel;
        const double sigma_n_i_sq = noiseVarianceAtLevel(noiselevels, level, b3);

        // uncomment to check the values of the noise[] array
        //printf("width=%u level=%u stdev=%g sigma_n_i=%g\n", iwidth, lev, std::sqrt(sumsq / size), std::sqrt(sigma_n_i_sq));

        const double beta = sharpenWeight(sharpen_amount, level, sharpen_radius);
        // the finest computed level is shrunk and sharpened in place, in fimg[0]
        float* result = hpass ? fimg[0] : NULL;

        if (adaptiveRadius <= 0) {
            // use the signal level computed from the whole image
            const float thold = bayesShrinkThreshold(sigma_n_i_sq, sumsq / size);
            shrinkAndAddDetails(fimg[hpass], result, size, thold, denoise_amount, beta);
        } else {
            // use the local image level, in a window that grows with the level
            assert(sat != NULL);
            const int adaptiveRadiusPixel = ( adaptiveRadius + (b3 ? 2 : 1) ) * (1 << lev);
            sumSquaresTable(fimg[hpass], sat, iwidth, iheight);
            abort_test();
            shrinkAndAddDetailsAdaptive(fimg[hpass], result, sat, iwidth, iheight, adaptiveRadiusPixel, sigma_n_i_sq, denoise_amount, beta);
        }
        hpass = lpass;
        abort_test();
    } // for(lev)

    // add the last smoothed image to the image
    addLowPass(fimg[0], fimg[lpass], size);
} // wavelet_denoise

// Stage 8, the noise analysis of one channel: the same wavelet decomposition (levels 0 to 3, at full
// resolution), and at each level the MAD estimate of the noise of its detail coefficients, which gives
// the noise level of its frequency band (bandNoiseLevel()), and the check that they look like noise.
void
DenoiseSharpenPlugin::sigma_mad(float *fimg[4], //!< fimg[0] is the channel to process with intensities between 0. and 1., of size iwidth*iheight, fimg[1-3] are working space images of the same size
                                bool *bimgmask,
                                unsigned int iwidth, //!< width of the image
                                unsigned int iheight, //!< height of the image
                                bool b3,
                                double noiselevels[4], //!< output: the sigma for each frequency
                                bool detail[4], //!< output: true if the detail coefficients of this level are not Gaussian (details or texture)
                                float a, // progress amount at start
                                float b) // progress increment
{
    // compute sigma_n using the MAD (median absolute deviation at the finest level:
    // sigma_n = median(|d_0|)/0.6745 (could be computed in an analysis step from the first detail subband)

    const unsigned int size = iheight * iwidth;
    const int maxLevel = 3;
    double noiselevel_prev_fullres = 0.;
    int hpass = 0;
    int lpass;

    for (int lev = 0; lev <= maxLevel; lev++) {
        abort_test();
        if (b != 0) {
            progressUpdateAnalysis( a + b * lev / (maxLevel + 1.) );
        }
        lpass = ( (lev & 1) + 1 );

        // smooth fimg[hpass], result is in fimg[lpass]:
        // a- smooth rows, result is in fimg[lpass]
        smoothRows(fimg[hpass], fimg[lpass], iwidth, iheight, b3, 1 << lev);
        abort_test();
        if (b != 0) {
            progressUpdateAnalysis( a + b * (lev + 0.25) / (maxLevel + 1.) );
        }

        // b- smooth cols, result is in fimg[lpass]
        // compute HHlev
        smoothColumns(fimg[hpass], fimg[lpass], iwidth, iheight, b3, 1 << lev);
        abort_test();
        if (b != 0) {
            progressUpdateAnalysis( a + b * (lev + 0.5) / (maxLevel + 1.) );
        }
        const unsigned int n = absoluteDetailsMedian(fimg[hpass], bimgmask, size, fimg[3]);
        abort_test();
        double sigma_this = madSigma(fimg[3], n);
        detail[lev] = (lev > 0) && detailsAreNotGaussian(fimg[3], n);
        // compute the sigma at image resolution
        double k = b3 ? noise_b3[lev] : noise[lev];
        double sigma_fullres = sigma_this / k;
        noiselevels[lev] = bandNoiseLevel(sigma_fullres, noiselevel_prev_fullres);
        hpass = lpass;
    }
} // DenoiseSharpenPlugin::sigma_mad

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from
// the overridden render function
void
DenoiseSharpenPlugin::render(const RenderArguments &args)
{
    // keep the OpenMP runtime loaded once the plug-in is unloaded (before the first parallel region)
    ofxsPinOpenMPRuntime();
#ifdef _OPENMP
    // set the number of OpenMP threads to a reasonable value
    // (but remember that the OpenMP threads are not counted my the multithread suite)
    //omp_set_num_threads( (std::max)(1u, MultiThread::getNumCPUs() ) );
#endif
    DBG(cout << "render! with " << MultiThread::getNumCPUs() << " CPUs\n");

    progressStartRender(kPluginName " (render)");

    // instantiate the render code based on the pixel depth of the dst clip
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert(dstComponents == ePixelComponentRGBA || dstComponents == ePixelComponentRGB /*|| dstComponents == ePixelComponentXY*/ || dstComponents == ePixelComponentAlpha);
    // do the rendering
    switch (dstComponents) {
    case ePixelComponentRGBA:
        renderForComponents<4>(args);
        break;
    case ePixelComponentRGB:
        renderForComponents<3>(args);
        break;
#ifdef OFX_EXTENSIONS_NATRON
    //case ePixelComponentXY:
    //    renderForComponents<2>(args);
    //    break;
#endif
    case ePixelComponentAlpha:
        renderForComponents<1>(args);
        break;
    default:
        DBG(std::cout << "components usupported\n");
        throwSuiteStatusException(kOfxStatErrUnsupported);
        break;
    } // switch
    progressEndRender();

    DBG(cout << "render! OK\n");
}

template<int nComponents>
void
DenoiseSharpenPlugin::renderForComponents(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();

    switch (dstBitDepth) {
    case eBitDepthUByte:
        renderForBitDepth<unsigned char, nComponents, 255>(args);
        break;

    case eBitDepthUShort:
        renderForBitDepth<unsigned short, nComponents, 65535>(args);
        break;

    case eBitDepthFloat:
        renderForBitDepth<float, nComponents, 1>(args);
        break;
    default:
        DBG(cout << "depth usupported\n");
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

static int
borderSize(int adaptiveRadius,
           bool b3,
           int nlevels)
{
    // The filter of level l reaches q * 2^l pixels (q = 2 for the B3 spline, 1 for the linear filter),
    // so the coefficients of the coarsest level L = nlevels - 1 depend on the source within
    // q * (2^(L+1) - 1) pixels; the adaptive window of level L, (adaptiveRadius + q) * 2^L pixels,
    // adds to it. This border, (adaptiveRadius + q) * 2^(L+1) - 1, covers both, except with the B3
    // spline and an Adaptive Radius of 1, which needs 2^L - 1 more pixels.
    const int q = b3 ? 2 : 1;
    const int reach = q * ( (1 << nlevels) - 1 ) + ( adaptiveRadius > 0 ? (adaptiveRadius + q) * ( 1 << (nlevels - 1) ) : 0 );

    return (std::max)( (adaptiveRadius + q) * (1 << nlevels) - 1, reach );
}

// The number of pixels around the render window that the render reads from the source: the support of
// the filters of all the levels, plus the window of the adaptive signal level at the coarsest level.
// Used by setup() and getRegionsOfInterest(), which must agree.
static int
renderBorder(const OfxPointD& renderScale,
             int adaptiveRadius,
             bool b3)
{
    // compute the number of levels (max is 4, which adds 1<<4 = 16 pixels on each side)
    int maxLev = (std::max)( 0, kLevelMax - startLevelFromRenderScale(renderScale) );

    return borderSize(adaptiveRadius, b3, maxLev + 1);
}

// Stage 3, the thresholds of each channel and frequency, before the wavelet scaling: the noise level
// of the channel and frequency times the channel gain, the frequency gain (0 if the frequency is not
// enabled) and the global Noise Level Gain; the denoise amount of each channel (the global amount times
// the channel amount, 0 with the Sharpen output), and the sharpening amount and radius.
void
DenoiseSharpenPlugin::fetchThresholdsAndAmounts(double time,
                                                Params& p)
{
    double noiseLevelGain = _noiseLevelGain->getValueAtTime(time);
    double gainFreq[4];
    for (unsigned int f = 0; f < 4; ++f) {
        if ( _enableFreq[f]->getValueAtTime(time) ) {
            gainFreq[f] = noiseLevelGain * _gainFreq[f]->getValueAtTime(time);
        } else {
            gainFreq[f] = 0;
        }
    }

    double denoiseAmount = _denoiseAmount->getValueAtTime(time);
    for (unsigned int c = 0; c < 4; ++c) {
        double channelGain = _channelGain[c]->getValueAtTime(time);
        for (unsigned int f = 0; f < 4; ++f) {
            p.noiseLevel[c][f] = channelGain * gainFreq[f] * _noiseLevel[c][f]->getValueAtTime(time);
        }
        p.denoise_amount[c] = (p.outputMode == eOutputModeSharpen) ? 0. : denoiseAmount * _amount[c]->getValueAtTime(time);
    }
    p.sharpen_amount[0] = (p.outputMode == eOutputModeNoise) ? 0. : _sharpenAmount->getValueAtTime(time);
    double sharpenSize = _sharpenSize->getValueAtTime(time);
    // The GIMP's wavelet sharpen uses a sharpen radius parameter which is counter-intuitive
    // and points to a level number. We convert from the Sharpen Size (simililar to the size in the
    // Laplacian or Sharpen plugins) to the radius using the following heuristic formula (radius=0 seems to correspond to size=8)
    // Sharpen Size may be 0 (its range is [0,DBL_MAX]): log(0) = -inf would be fed to exp() in wavelet_denoise.
    // The sharpen weight exp(-(level - radius)^2 / 1.5) is 0 for sizes up to 1e-30 (radius < -100) anyway.
    p.sharpen_radius = std::log( (std::max)(1e-30, sharpenSize) ) / OFXS_LN2 - 3.; // log(8)/log(2) = 3.
    bool sharpenLuminance = _sharpenLuminance->getValueAtTime(time);

    if (!sharpenLuminance) {
        p.sharpen_amount[1] = p.sharpen_amount[2] = p.sharpen_amount[3] = p.sharpen_amount[0];
    } else if ( isRGBColorModel(p.colorModel) ) {
        p.sharpen_amount[1] = p.sharpen_amount[2] = p.sharpen_amount[0]; // cannot sharpen luminance only
    }
}

// The channels that the render processes: the checked ones that change (Params::changesChannel()). In
// Y'CbCr and L*a*b*, the three colour channels are processed together, if any of them changes, and
// the unchecked ones are restored from the source on output.
void
DenoiseSharpenPlugin::selectProcessedChannels(Params& p)
{
    if ( isRGBColorModel(p.colorModel) ) {
        for (int c = 0; c < 3; ++c) {
            p.process[c] = p.process[c] && p.changesChannel(c);
        }
    } else {
        bool processcolor = false;
        for (int c = 0; c < 3; ++c) {
            processcolor = processcolor || p.changesChannel(c);
        }
        for (int c = 0; c < 3; ++c) {
            p.process[c] = p.process[c] && processcolor;
        }
    }
    p.process[3] = p.process[3] && p.changesChannel(3);
}

void
DenoiseSharpenPlugin::setup(const RenderArguments &args,
                            auto_ptr<const Image>& src,
                            auto_ptr<Image>& dst,
                            auto_ptr<const Image>& mask,
                            Params& p)
{
    const double time = args.time;

    dst.reset( _dstClip->fetchImage(time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth    = dst->getPixelDepth();
    PixelComponentEnum dstComponents  = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    src.reset( ( _srcClip && _srcClip->isConnected() ) ?
               _srcClip->fetchImage(time) : 0 );
    if ( !src.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    p.doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    mask.reset(p.doMasking ? _maskClip->fetchImage(time) : 0);
    if ( mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
        // the render reads the Mask with the Output's pixel type (getClipPreferences() maps it to the Output's depth)
        if (mask->getPixelDepth() != dstBitDepth) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    clearPersistentMessage();

    p.maskInvert = false;
    if (p.doMasking) {
        _maskInvert->getValueAtTime(time, p.maskInvert);
        p.maskFringe = (_maskFringe && _maskFringe->getValueAtTime(time));
    }
    p.maskClamp = _maskClamp;

    // fetch parameter values
    p.analysisLock = _analysisLock->getValueAtTime(time);
    if ( !p.analysisLock ) {
        // all we have to do is copy pixels
        DBG(cout << "render called although analysis not locked and isidentity=true\n");
        copyPixels(*this,
                   args.renderWindow,
                   args.renderScale,
                   src.get(),
                   dst.get());
        return;

    }
    p.premult = _premult ? _premult->getValueAtTime(time) : false;
    p.premultChannel = (p.premult && _premultChannel) ? _premultChannel->getValueAtTime(time) : 3;
    p.premultInvert = p.premult && (_premultInvert && _premultInvert->getValueAtTime(time));
    p.premultRule = _premultRule;
    p.mix = _mix->getValueAtTime(time);

    p.process[0] = _processR->getValueAtTime(time);
    p.process[1] = _processG->getValueAtTime(time);
    p.process[2] = _processB->getValueAtTime(time);
    // with the reference rule and (Un)premult on, the alpha is left unchanged, whatever A says
    p.process[3] = _processA->getValueAtTime(time) && !ofxsPremultAlphaLeftOut(_premult, _premultRule, time);

    p.outputMode = (OutputModeEnum)_outputMode->getValueAtTime(time);
    p.colorModel = (ColorModelEnum)_colorModel->getValueAtTime(time);
    p.b3 = _b3->getValueAtTime(time);
    p.startLevel = startLevelFromRenderScale(args.renderScale);
    p.adaptiveRadius = _adaptiveRadius->getValueAtTime(time);

    fetchThresholdsAndAmounts(time, p);
    selectProcessedChannels(p);

    // Note: the following must be consistent with DenoiseSharpenPlugin::getRegionsOfInterest()
    int border = renderBorder(args.renderScale, p.adaptiveRadius, p.b3);
    p.srcWindow.x1 = args.renderWindow.x1 - border;
    p.srcWindow.y1 = args.renderWindow.y1 - border;
    p.srcWindow.x2 = args.renderWindow.x2 + border;
    p.srcWindow.y2 = args.renderWindow.y2 + border;

    // intersect with srcBounds
    bool nonempty = Coords::rectIntersection(p.srcWindow, src->getBounds(), &p.srcWindow);
    unused(nonempty);
} // DenoiseSharpenPlugin::setup

// Stage 1, colour model conversion, on the whole source window: each pixel is unpremultiplied (if
// Premultiplied is checked), and its colour converted to the colour model (toColorModel()); the
// processed channels go to fimgcolor (in R'G'B' and RGB, only the checked ones), alpha to fimgalpha.
template <class PIX, int nComponents, int maxValue>
void
DenoiseSharpenPlugin::extractChannels(const Image& src,
                                      const Params& p,
                                      float* const fimgcolor[3],
                                      float* fimgalpha,
                                      unsigned int iwidth)
{
    // - extract the color components and convert them to the appropriate color model
    //
#ifdef _OPENMP
#pragma omp parallel for
#endif
    for (int y = p.srcWindow.y1; y < p.srcWindow.y2; y++) {
        abort_test_loop();

        for (int x = p.srcWindow.x1; x < p.srcWindow.x2; x++) {
            const PIX *srcPix = (const PIX *)src.getPixelAddress(x, y);
            float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
            ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, p.premult, p.premultChannel, p.premultInvert, p.premultRule);
            unsigned int pix = (x - p.srcWindow.x1) + (y - p.srcWindow.y1) * iwidth;
            // convert to the appropriate color model and store in tmpPixelData
            if ( (nComponents != 1) && (p.process[0] || p.process[1] || p.process[2]) ) {
                toColorModel(_lut, p.colorModel, sizeof(PIX) == 1, unpPix);
                // store in tmpPixelData
                for (int c = 0; c < 3; ++c) {
                    if ( !isRGBColorModel(p.colorModel) || p.process[c] ) {
                        if (fimgcolor[c]) {
                            fimgcolor[c][pix] = unpPix[c];
                        }
                    }
                }
            }
            if (nComponents != 3) {
                assert(fimgalpha);
                fimgalpha[pix] = unpPix[3];
            }
        }
    }
}

// The Noise and Sharpen outputs in 8-bit and 16-bit images, which cannot hold a negative value (issue
// #635): the difference between the masked and mixed result, as ofxsMaskMixPix() computes it before
// rounding and clamping, and the source sample, offset by half the range (0.5 means no difference) and
// then clamped and rounded to the sample range, so that it never wraps.
template <class PIX, int maxValue>
static inline PIX
offsetDifferenceSample(float result, //!< the premultiplied result, scaled to [0, maxValue] but not clamped
                       PIX source,
                       float weight) //!< ofxsMaskMixWeight()
{
    const float src = static_cast<float>(source);
    float d = 0.f;
    if (weight == 1.f) {
        d = result - src;
    } else if (weight != 0.f) {
        d = ofxsMixValue(result, src, weight) - src;
    }

    return ofxsClampIfInt<PIX, maxValue>(d + 0.5f * maxValue, 0, maxValue);
}

// Stage 7, the output, on the render window: the processed channels are converted back from the colour
// model (fromColorModel()), premultiplied, masked and mixed with the source (ofxsPremultMaskMixPix());
// the unprocessed channels are those of the source. The Noise and Sharpen outputs are the difference
// between this result and the source: in float, the plain difference, 0 in the unprocessed channels; in
// 8-bit and 16-bit images, offset by half the range and clamped, so 0.5 where there is no difference,
// unprocessed channels included (offsetDifferenceSample()).
template <class PIX, int nComponents, int maxValue>
void
DenoiseSharpenPlugin::writeOutput(const OfxRectI& procWindow,
                                  const Image& src,
                                  Image& dst,
                                  const Image* mask,
                                  const Params& p,
                                  float* const fimgcolor[3],
                                  const float* fimgalpha,
                                  unsigned int iwidth)
{
#ifdef _OPENMP
#pragma omp parallel for
#endif
    for (int y = procWindow.y1; y < procWindow.y2; y++) {
        abort_test_loop();

        PIX *dstPix = (PIX *) dst.getPixelAddress(procWindow.x1, y);
        for (int x = procWindow.x1; x < procWindow.x2; x++) {
            const PIX *srcPix = (const PIX *)src.getPixelAddress(x, y);
            float tmpPix[4] = {0., 0., 0., 1.};
            if (!srcPix) {
                // Ne should never reach this point, because srcWindow should always
                // contain procWindow.
                // see DenoiseSharphenPlugin::getRegionsOfInterest() and DenoiseSharphenPlugin::setup()
                // In release mode, don't crash, just add black pixels.
                assert(false);
            } else {
                assert(p.srcWindow.x1 <= x && x < p.srcWindow.x2 && p.srcWindow.y1 <= y && y < p.srcWindow.y2);
                unsigned int pix = (x - p.srcWindow.x1) + (y - p.srcWindow.y1) * iwidth;
                // get values from tmpPixelData
                if (nComponents != 3) {
                    assert(fimgalpha);
                    tmpPix[3] = fimgalpha[pix];
                }
                if (nComponents != 1) {
                    // store in tmpPixelData
                    for (int c = 0; c < 3; ++c) {
                        if (fimgcolor[c]) {
                            tmpPix[c] = fimgcolor[c][pix];
                        }
                    }
                    fromColorModel(_lut, p.colorModel, sizeof(PIX) == 1, tmpPix);
                }
            }

            const bool difference = (p.outputMode == eOutputModeNoise) || (p.outputMode == eOutputModeSharpen);
            if ( difference && (maxValue != 1) && srcPix ) {
                // 8-bit and 16-bit Noise and Sharpen outputs: subtract the source from the unrounded
                // result, then offset and clamp. An unchecked channel has no difference (the only channel
                // of an Alpha image is A), so it gets the value of no difference, half the range.
                float resultPix[nComponents];
                ofxsPremultByInput<PIX, nComponents, maxValue>(tmpPix, resultPix, p.premult, p.premultChannel, p.premultInvert, p.premultRule, srcPix);
                const float weight = OFX::ofxsMaskMixWeight<PIX, maxValue>(x, y, p.doMasking, mask, p.mix, p.maskInvert, p.maskFringe,
                                                                                  p.maskClamp);
                for (int c = 0; c < nComponents; ++c) {
                    dstPix[c] = offsetDifferenceSample<PIX, maxValue>(resultPix[c], srcPix[c],
                                                                      p.process[nComponents == 1 ? 3 : c] ? weight : 0.f);
                }
                dstPix += nComponents;
                continue;
            }
            ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, p.premult, p.premultChannel, p.premultInvert, x, y, srcPix, p.doMasking, mask, p.mix, p.maskInvert, dstPix, p.maskFringe,
                                                                    p.maskClamp, MixClampEnum::eMixClamp, p.premultRule);
            if (difference) {
                // float Noise and Sharpen outputs: the plain difference, 0 in the unchecked channels (the
                // only channel of an Alpha image is A)
                if (srcPix) {
                    for (int c = 0; c < nComponents; ++c) {
                        dstPix[c] = p.process[nComponents == 1 ? 3 : c] ? static_cast<PIX>(dstPix[c] - srcPix[c]) : PIX();
                    }
                }
            } else {
                // copy back original values from unprocessed channels
                if (nComponents == 1) {
                    if (!p.process[3]) {
                        dstPix[0] = srcPix ? srcPix[0] : PIX();
                    }
                } else if ( (nComponents == 3) || (nComponents == 4) ) {
                    for (int c = 0; c < 3; ++c) {
                        if (!p.process[c]) {
                            dstPix[c] = srcPix ? srcPix[c] : PIX();
                        }
                    }
                    if ( !p.process[3] && (nComponents == 4) ) {
                        dstPix[3] = srcPix ? srcPix[3] : PIX();
                    }
                }
            }
            // increment the dst pixel
            dstPix += nComponents;
        }
    }
}

// The render: the parameters (setup()), stage 1 (extractChannels()), stages 2 to 6 on each processed
// channel (wavelet_denoise()), and the output (writeOutput()).
template <class PIX, int nComponents, int maxValue>
void
DenoiseSharpenPlugin::renderForBitDepth(const RenderArguments &args)
{
    auto_ptr<const Image> src;
    auto_ptr<Image> dst;
    auto_ptr<const Image> mask;
    Params p;

    setup(args, src, dst, mask, p);
    if ( !p.analysisLock ) {
        // we copied pixels to dst already
        return;
    }

    const OfxRectI& procWindow = args.renderWindow;
    if (p.srcWindow.x1 > procWindow.x1 || p.srcWindow.x2 < procWindow.x2 ||
        p.srcWindow.y1 > procWindow.y1 || p.srcWindow.y2 < procWindow.y2) {
        // Impossible to render, since we do not have the src window
        // that corresponds to the render window.
        // This is most probably a host bug.
        // Check the previous call to DenoiseSharpenPlugin::getRegionsOfInterest(),
        // it should set the right window.
        DBG_(printf("DenoiseSharpen: Error: host did not give the right region of the source image.\n"));
        throwSuiteStatusException(kOfxStatErrBadIndex);
    }
    // temporary buffers: one for each channel plus 2 for processing
    unsigned int iwidth = p.srcWindow.x2 - p.srcWindow.x1;
    unsigned int iheight = p.srcWindow.y2 - p.srcWindow.y1;
    unsigned int isize = iwidth * iheight;
    auto_ptr<ImageMemory> tmpData( new ImageMemory(sizeof(float) * isize * (nComponents + 2), this) );
    float* tmpPixelData = tmpData.get() ? (float*)tmpData->lock() : NULL;
    if (!tmpPixelData) {
        throwSuiteStatusException(kOfxStatErrMemory);
    }
    // the summed-area table of the adaptive signal level, in double (see sumSquaresAlongRow())
    auto_ptr<ImageMemory> satData( (p.adaptiveRadius > 0) ? new ImageMemory(sizeof(double) * isize, this) : NULL );
    double* sat = satData.get() ? (double*)satData->lock() : NULL;
    if ( (p.adaptiveRadius > 0) && !sat ) {
        throwSuiteStatusException(kOfxStatErrMemory);
    }
    float* fimgcolor[3] = { NULL, NULL, NULL };
    float* fimgalpha = NULL;
    float *fimgtmp[2] = { NULL, NULL };
    fimgcolor[0] = (nComponents != 1 && tmpPixelData) ? tmpPixelData : NULL;
    fimgcolor[1] = (nComponents != 1 && tmpPixelData) ? tmpPixelData + isize : NULL;
    fimgcolor[2] = (nComponents != 1 && tmpPixelData) ? tmpPixelData + 2 * isize : NULL;
    fimgalpha = (nComponents == 1 && tmpPixelData) ? tmpPixelData : ( (nComponents == 4 && tmpPixelData) ? tmpPixelData + 3 * isize : NULL );
    fimgtmp[0] = tmpPixelData ? tmpPixelData + nComponents * isize : NULL;
    fimgtmp[1] = tmpPixelData ? tmpPixelData + (nComponents + 1) * isize : NULL;

    extractChannels<PIX, nComponents, maxValue>(*src, p, fimgcolor, fimgalpha, iwidth);
    abort_test();

    // denoise

    if ( (nComponents != 1) && (p.process[0] || p.process[1] || p.process[2]) ) {
        // process color channels
        for (int c = 0; c < 3; ++c) {
            if ( !isRGBColorModel(p.colorModel) || p.process[c] ) {
                assert(fimgcolor[c]);
                float* fimg[3] = { fimgcolor[c], fimgtmp[0], fimgtmp[1] };
                wavelet_denoise(fimg, sat, iwidth, iheight, p.b3, p.noiseLevel[c], p.adaptiveRadius, p.denoise_amount[c], p.sharpen_amount[c], p.sharpen_radius, p.startLevel, (float)c / nComponents, 1.f / nComponents);
                abort_test();
            }
        }
    }
    if ( (nComponents != 3) && p.process[3] ) {
        assert(fimgalpha);
        // process alpha
        float* fimg[3] = { fimgalpha, fimgtmp[0], fimgtmp[1] };
        wavelet_denoise(fimg, sat, iwidth, iheight, p.b3, p.noiseLevel[3], p.adaptiveRadius, p.denoise_amount[3], p.sharpen_amount[3], p.sharpen_radius, p.startLevel, (float)(nComponents - 1) / nComponents, 1.f / nComponents);
        abort_test();
    }

    // store back into the result
    writeOutput<PIX, nComponents, maxValue>(procWindow, *src, *dst, mask.get(), p, fimgcolor, fimgalpha, iwidth);
} // DenoiseSharpenPlugin::renderForBitDepth

// The depth of a clip as the plug-in reads it: its own, or float for one that it doesn't read (half).
static BitDepthEnum
readDepth(const Clip& clip)
{
    const BitDepthEnum depth = clip.getUnmappedPixelDepth();

    return ( (depth == eBitDepthUByte) || (depth == eBitDepthUShort) ) ? depth : eBitDepthFloat;
}

// On a host that supports multiple clip depths and pixel aspect ratios, the Output has Source's components, depth,
// pixel aspect ratio and premultiplication, so that connecting AnalysisSource or AnalysisMask, which only the analysis
// reads, never changes the output's format (only the noise levels that the analysis measures on them), and these two
// keep their own depth, components and pixel aspect ratio, so that the host doesn't resample or requantize what the
// analysis measures (analyzeNoiseLevelsForBitDepth() reads them as they are). The Mask, which the render reads with
// the Output's pixel type on the Output's pixel grid, is mapped to the Output's depth and pixel aspect ratio. On
// another host, the spec's single depth and pixel aspect ratio mapping applies, but the components and the
// premultiplication are still set.
// https://openfx.readthedocs.io/en/main/Reference/ofxClipPreferences.html: with
// kOfxImageEffectPropSupportsMultipleClipDepths 0, "the host will transparently map all of an effect's input and
// output clips to a single depth", "the deepest depth of any input clip", and likewise for the pixel aspect ratios
// ("the smallest on all the inputs"); "If *both* the plugin and host set this to 1, then the plugin can [...] specify
// how the host is to map each clip, including the output clip". In the general context, "The output clip has its
// default components set to be: RGBA if any of the inputs is RGBA", but "all input clips may be remapped, as can the
// output clip"; in the other contexts, "mandated input clips cannot have their component types remapped, nor can the
// output". The plug-in sets the premultiplication of the output, since the host's default comes from all the inputs.
// In the paint context (https://openfx.readthedocs.io/en/main/Reference/ofxImageEffectContexts.html), "a plugin cannot
// change any of the pixel preferences of any of the clips": nothing is set there.
void
DenoiseSharpenPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    if (getContext() == eContextPaint) {
        return;
    }
    const ImageEffectHostDescription& host = *getImageEffectHostDescription();
    if (host.supportsMultipleClipDepths) {
        if ( _analysisSrcClip && _analysisSrcClip->isConnected() ) {
            clipPreferences.setClipBitDepth( *_analysisSrcClip, readDepth(*_analysisSrcClip) );
        }
        if ( _analysisMaskClip && _analysisMaskClip->isConnected() ) {
            clipPreferences.setClipBitDepth( *_analysisMaskClip, readDepth(*_analysisMaskClip) );
        }
    }
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    // Source's own components (it takes RGB, RGBA and Alpha), or RGBA, to which the host maps the others: the
    // Output's, set in the general context (in the other contexts, the Output has Source's components already)
    PixelComponentEnum comps = _srcClip->getUnmappedPixelComponents();
    if ( (comps != ePixelComponentRGB) && (comps != ePixelComponentAlpha) ) {
        comps = ePixelComponentRGBA;
    }
    if (getContext() == eContextGeneral) {
        clipPreferences.setClipComponents(*_srcClip, comps);
        clipPreferences.setClipComponents(*_dstClip, comps);
    }
    // Source's premultiplication: an RGB output is opaque
    clipPreferences.setOutputPremultiplication( (comps == ePixelComponentRGB) ? eImageOpaque : _srcClip->getPreMultiplication() );
    if (host.supportsMultipleClipDepths) {
        const BitDepthEnum depth = readDepth(*_srcClip);
        clipPreferences.setClipBitDepth(*_srcClip, depth);
        clipPreferences.setClipBitDepth(*_dstClip, depth);
        if ( _maskClip && _maskClip->isConnected() ) {
            clipPreferences.setClipBitDepth(*_maskClip, depth);
        }
    }
    if (host.supportsMultipleClipPARs) {
        const double par = _srcClip->getPixelAspectRatio();
        clipPreferences.setPixelAspectRatio(*_dstClip, par);
        if ( _maskClip && _maskClip->isConnected() ) {
            clipPreferences.setPixelAspectRatio(*_maskClip, par);
        }
    }
}

// override the roi call
// Required if the plugin requires a region from the inputs which is different from the rendered region of the output.
// (this is the case here)
void
DenoiseSharpenPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                           RegionOfInterestSetter &rois)
{
    const double time = args.time;

    if (!_srcClip || !_srcClip->isConnected()) {
        return;
    }
    const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    if ( Coords::rectIsEmpty(srcRod) || Coords::rectIsEmpty(args.regionOfInterest) ) {
        return;
    }

    int adaptiveRadius = _adaptiveRadius->getValueAtTime(time);
    bool supportsTiles = getSupportsTiles();
    if ( supportsTiles != (adaptiveRadius>0) ) {
        // This warning probably corresponds to a host bug
        DBG_(printf("DenoiseSharpen: Warning: effect should support tiles (adaptiveRadius>0) but getSupportsTiles returns false (host issue).\n"));
    }
    if (adaptiveRadius <= 0 || !supportsTiles) {
        // requires the full image to compute standard deviation of the signal
        rois.setRegionOfInterest(*_srcClip, srcRod);

        return;
    }
    bool b3 = _b3->getValueAtTime(time);
    double par = _srcClip->getPixelAspectRatio();
    OfxRectI roiPixel;
    Coords::toPixelEnclosing(args.regionOfInterest, args.renderScale, par, &roiPixel);
    //DBG_(printf("render canonical ROI %g,%g - %g,%g\n", args.regionOfInterest.x1, args.regionOfInterest.y1, args.regionOfInterest.x2, args.regionOfInterest.y2));
    //DBG_(printf("render scale %g,%g\n", args.renderScale.x, args.renderScale.y));
    //DBG_(printf("render pixel ROI %d,%d - %d,%d\n", roiPixel.x1, roiPixel.y1, roiPixel.x2, roiPixel.y2));

    // Note: the following must be consistent with the end of DenoiseSharpenPlugin::setup()
    int border = renderBorder(args.renderScale, adaptiveRadius, b3);
    roiPixel.x1 -= border;
    roiPixel.x2 += border;
    roiPixel.y1 -= border;
    roiPixel.y2 += border;
#ifndef NDEBUG
    int maxLev = (std::max)( 0, kLevelMax - startLevelFromRenderScale(args.renderScale) );
    int sc = 1 << (maxLev + 1);
    if (b3) {
        assert( (2 * sc - 1 + 2 * sc) < (roiPixel.x2 - roiPixel.x1) );
        assert( (2 * sc - 1 + 2 * sc) < (roiPixel.y2 - roiPixel.y1) );
    } else {
        assert( sc - 1 + sc < (roiPixel.x2 - roiPixel.x1) );
        assert( sc - 1 + sc < (roiPixel.y2 - roiPixel.y1) );
    }
#endif
    OfxRectD roi;
    //DBG_(printf("border size %d\n", border));
    //DBG_(printf("src pixel ROI %d,%d - %d,%d\n", roiPixel.x1, roiPixel.y1, roiPixel.x2, roiPixel.y2));
    Coords::toCanonical(roiPixel, args.renderScale, par, &roi);
    //DBG_(printf("src canonical ROI %g,%g - %g,%g\n", roi.x1, roi.y1, roi.x2, roi.y2));

    Coords::rectIntersection<OfxRectD>(roi, srcRod, &roi);
    //DBG_(printf("src canonical ROI (cropped) %g,%g - %g,%g\n", roi.x1, roi.y1, roi.x2, roi.y2));
    rois.setRegionOfInterest(*_srcClip, roi);

    // if analysis is locked, we do not need the analysis inputs
    if ( _analysisLock->getValueAtTime(time) ) {
        OfxRectD emptyRoi = {0., 0., 0., 0.};
        rois.setRegionOfInterest(*_analysisSrcClip, emptyRoi);
        rois.setRegionOfInterest(*_analysisMaskClip, emptyRoi);
    }
}

bool
DenoiseSharpenPlugin::isIdentity(const IsIdentityArguments &args,
                                 Clip * &identityClip,
                                 double & /*identityTime*/
                                 , int& /*view*/, std::string& /*plane*/)
{
    DBG(cout << "isIdentity!\n");

    const double time = args.time;

    if (kLevelMax - startLevelFromRenderScale(args.renderScale) < 0) {
        // renderScale is too low for denoising
        identityClip = _srcClip;

        return true;
    }

    if ( !_analysisLock->getValue() ) {
        // analysis not locked, always return source image
        identityClip = _srcClip;

        return true;
    }

    double mix = _mix->getValueAtTime(time);

    if (ofxsMixClamped(mix, MixClampEnum::eMixClamp) == 0. /*|| (!processR && !processG && !processB && !processA)*/) {
        identityClip = _srcClip;

        return true;
    }

    bool processR = _processR->getValueAtTime(time);
    bool processG = _processG->getValueAtTime(time);
    bool processB = _processB->getValueAtTime(time);
    // with the reference rule and (Un)premult on, the alpha is left unchanged, whatever A says
    bool processA = _processA->getValueAtTime(time) && !ofxsPremultAlphaLeftOut(_premult, _premultRule, time);
    if (!processR && !processG && !processB && !processA) {
        identityClip = _srcClip;

        return true;
    }

    // which plugin parameter values give identity?

    if ( ( (OutputModeEnum)_outputMode->getValueAtTime(time) == eOutputModeNoise ) ||
         ( (OutputModeEnum)_outputMode->getValueAtTime(time) == eOutputModeSharpen ) ) {
        return false;
    }

    if ( processA && !( (_noiseLevel[3][0]->getValueAtTime(time) <= 0.) &&
                        ( _noiseLevel[3][1]->getValueAtTime(time) <= 0.) &&
                        ( _noiseLevel[3][2]->getValueAtTime(time) <= 0.) &&
                        ( _noiseLevel[3][3]->getValueAtTime(time) <= 0.) ) ) {
        return false;
    }

    ColorModelEnum colorModel = (ColorModelEnum)_colorModel->getValueAtTime(time);
    double noiseLevelGain = _noiseLevelGain->getValueAtTime(time);
    double gainFreq[4];;
    for (unsigned int f = 0; f < 4; ++f) {
        if ( _enableFreq[f]->getValueAtTime(time) ) {
            gainFreq[f] = noiseLevelGain * _gainFreq[f]->getValueAtTime(time);
        } else {
            gainFreq[f] = 0;
        }
    }
    double denoiseAmount = _denoiseAmount->getValueAtTime(time);
    bool denoise[4];
    for (unsigned int c = 0; c < 4; ++c) {
        denoise[c] = false;
        double denoise_amount = _amount[c]->getValueAtTime(time) * denoiseAmount;
        for (unsigned int f = 0; f < 4; ++f) {
            double noiseLevel = gainFreq[f] * _noiseLevel[c][f]->getValueAtTime(time);
            denoise[c] |= (noiseLevel > 0. && denoise_amount > 0.);
        }
    }
    double sharpenAmount = _sharpenAmount->getValueAtTime(time);
    if ( (noiseLevelGain <= 0.) &&
         (sharpenAmount <= 0.) ) {
        identityClip = _srcClip;

        return true;
    } else if ( isRGBColorModel(colorModel) &&
                (!processR || !denoise[0]) &&
                (!processG || !denoise[1]) &&
                (!processB || !denoise[2]) &&
                (!processA || !denoise[3]) &&
                (sharpenAmount <= 0.) ) {
        identityClip = _srcClip;

        return true;
    } else if ( ( (!processR && !processG && !processB) ||
                  ( !denoise[0] &&
                    !denoise[1] &&
                    !denoise[2] ) ) &&
                (!processA || !denoise[3]) &&
                (sharpenAmount <= 0.) ) {
        identityClip = _srcClip;

        return true;
    }

    // effect is identity if the renderWindow doesn't intersect the mask RoD
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    DBG(cout << "isIdentity! false\n");

    return false;
} // DenoiseSharpenPlugin::isIdentity

void
DenoiseSharpenPlugin::changedClip(const InstanceChangedArgs &args,
                                  const std::string &clipName)
{
    DBG(cout << "changedClip!\n");

    // version 2 (the reference rule): connecting a premultiplied Source no longer checks (Un)premult, as in the
    // other spatial filters (SupportExt #414)
    if ( (_premultRule == PremultRuleEnum::ePremultRuleLegacy) &&
         (clipName == kOfxImageEffectSimpleSourceClipName) &&
         _srcClip && _srcClip->isConnected() &&
         !_premultChanged->getValue() &&
         ( args.reason == eChangeUserEdit) ) {
        if (_srcClip->getPixelComponents() != ePixelComponentRGBA) {
            _premult->setValue(false);
        } else {
            switch ( _srcClip->getPreMultiplication() ) {
            case eImageOpaque:
                _premult->setValue(false);
                break;
            case eImagePreMultiplied:
                _premult->setValue(true);
                break;
            case eImageUnPreMultiplied:
                _premult->setValue(false);
                break;
            }
        }
    }
    DBG(cout << "changedClip OK!\n");
}

void
DenoiseSharpenPlugin::changedParam(const InstanceChangedArgs &args,
                                   const std::string &paramName)
{
    const double time = args.time;

    if ( ( (paramName == kParamProcessR) ||
           ( paramName == kParamProcessG) ||
           ( paramName == kParamProcessB) ||
           ( paramName == kParamProcessA) ) && (args.reason == eChangeUserEdit) ) {
        updateSecret();
    } else if (paramName == kParamPremult) {
        if (args.reason == eChangeUserEdit) {
            _premultChanged->setValue(true);
        }
        // with the reference rule, (Un)premult leaves the alpha out: A and the alpha params follow it
        ofxsPremultUpdateProcessAEnabled(_processA, _premult, _premultRule);
        updateSecret();
    } else if ( (paramName == kParamAnalysisWarning) && _analysisWarning ) {
        // after an undo, a paste, a reset to the default, or a script (setIsSecret is a property change, so this
        // does not call changedParam again)
        syncAnalysisWarningVisibility();
    } else if ( (paramName == kParamColorModel) || (paramName == kParamB3) ) {
        updateLabels();
        if (args.reason == eChangeUserEdit) {
            EditBlock eb(*this, kParamColorModel);
            for (unsigned int c = 0; c < 4; ++c) {
                for (unsigned int f = 0; f < 4; ++f) {
                    _noiseLevel[c][f]->setValue(0.);
                }
            }
            // the warning was about the noise levels that were reset
            setAnalysisWarning( std::string() );
        }
    } else if (paramName == kParamAnalysisLock) {
        analysisLock();
    } else if (paramName == kParamAnalyzeNoiseLevels) {
        analyzeNoiseLevels(args);
    } else if (paramName == kParamAdaptiveRadius) {
        // if adaptiveRadius <= 0, we need to render the whole image anyway, so disable tiles support
        int adaptiveRadius = _adaptiveRadius->getValueAtTime(time);
        setSupportsTiles(adaptiveRadius > 0);
    }
}

// Show the warning about the analysis region (issue #142) in the analysisWarning param only: no modal dialog
// (sendMessage), which would interrupt the user at each analysis. A persistent message
// (OfxMessageSuiteV2::setPersistentMessage) would not stay either: the render action clears the persistent
// messages, and the analysis triggers a render (it sets the noise levels and the analysis lock).
// An empty warning clears and hides the param.
void
DenoiseSharpenPlugin::setAnalysisWarning(const std::string& warning)
{
    if (_analysisWarning) {
        std::string previous;
        _analysisWarning->getValue(previous);
        if (previous != warning) {
            _analysisWarning->setValue(warning);
        }
        syncAnalysisWarningVisibility(warning);
    }
}

// The Analysis Warning param is hidden when it is empty (the secret state is not saved by all hosts).
void
DenoiseSharpenPlugin::syncAnalysisWarningVisibility(const std::string& warning)
{
    if (_analysisWarning) {
        _analysisWarning->setIsSecret( warning.empty() );
    }
}

// The same, for the current value of the param.
void
DenoiseSharpenPlugin::syncAnalysisWarningVisibility()
{
    if (_analysisWarning) {
        std::string warning;
        _analysisWarning->getValue(warning);
        syncAnalysisWarningVisibility(warning);
    }
}

void
DenoiseSharpenPlugin::analyzeNoiseLevels(const InstanceChangedArgs &args)
{
    // the analysis also runs parallel regions (from changedParam): see render()
    ofxsPinOpenMPRuntime();
    DBG(cout << "analysis!\n");

    assert(args.renderScale.x == 1. && args.renderScale.y == 1.);

    // the progress and the analysis end on return and if the analysis fails (issue #237)
    InAnalysisScope inAnalysis(*this);
#ifdef kProgressAnalysis
    ProgressScope progress(*this, kPluginName " (noise analysis)");
#endif
    EditBlock eb(*this, kParamAnalyzeNoiseLevels);

    // clear the previous warning first: it described another region (or other inputs), and a failed or aborted
    // analysis (no source, window too small, out of memory, abort) must not leave it
    setAnalysisWarning( std::string() );

    // instantiate the render code based on the pixel depth of the dst clip
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( !_analysisLock->getValue() );

#ifdef _OPENMP
    // set the number of OpenMP threads to a reasonable value
    // (but remember that the OpenMP threads are not counted my the multithread suite)
    omp_set_num_threads( (std::max)(1u, MultiThread::getNumCPUs() ) );
#endif

    assert(dstComponents == ePixelComponentRGBA || dstComponents == ePixelComponentRGB /*|| dstComponents == ePixelComponentXY*/ || dstComponents == ePixelComponentAlpha);
    // do the rendering
    switch (dstComponents) {
    case ePixelComponentRGBA:
        analyzeNoiseLevelsForComponents<4>(args);
        break;
    case ePixelComponentRGB:
        analyzeNoiseLevelsForComponents<3>(args);
        break;
#ifdef OFX_EXTENSIONS_NATRON
    //case ePixelComponentXY:
    //    renderForComponents<2>(args);
    //    break;
#endif
    case ePixelComponentAlpha:
        analyzeNoiseLevelsForComponents<1>(args);
        break;
    default:
#ifdef DEBUG_STDOUT
        std::cout << "components usupported\n";
#endif
        throwSuiteStatusException(kOfxStatErrUnsupported);
        break;
    } // switch
    _analysisFrame->setValue( (int)args.time );

    // lock values
    _analysisLock->setValue(true);

    DBG(cout << "analysis! OK\n");
}

template<int nComponents>
void
DenoiseSharpenPlugin::analyzeNoiseLevelsForComponents(const InstanceChangedArgs &args)
{
    // the analysed image's depth: the AnalysisSource keeps its own (getClipPreferences())
    Clip* analysed = ( _analysisSrcClip && _analysisSrcClip->isConnected() ) ? _analysisSrcClip : _srcClip;
    BitDepthEnum bitDepth = ( analysed && analysed->isConnected() ) ? analysed->getPixelDepth() : _dstClip->getPixelDepth();

    switch (bitDepth) {
    case eBitDepthUByte:
        analyzeNoiseLevelsForBitDepth<unsigned char, nComponents, 255>(args);
        break;

    case eBitDepthUShort:
        analyzeNoiseLevelsForBitDepth<unsigned short, nComponents, 65535>(args);
        break;

    case eBitDepthFloat:
        analyzeNoiseLevelsForBitDepth<float, nComponents, 1>(args);
        break;
    default:
#ifdef DEBUG_STDOUT
        std::cout << "depth usupported\n";
#endif
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// The unpremultiplied pixel (x, y) of an analysed image (the AnalysisSource, or the Source), as ofxsUnPremult
// reads an image of the Output's nComponents. The AnalysisSource keeps its own components (getClipPreferences()):
// they are read as a host's mapping to the Output's would give them, an RGB image with alpha 1, the color of an
// RGBA image for an RGB Output without unpremultiplying it (an RGB Source is never unpremultiplied), an Alpha image
// with color 0.
template <class PIX, int nComponents, int maxValue>
static void
analysedPixel(const Image* img,
              int imgComponents,
              int x,
              int y,
              float unpPix[4],
              bool premult,
              int premultChannel,
              bool premultInvert,
              PremultRuleEnum premultRule)
{
    const PIX *pix = static_cast<const PIX *>( img ? img->getPixelAddress(x, y) : NULL );
    if ( !pix || (imgComponents == nComponents) ) {
        ofxsUnPremult<PIX, nComponents, maxValue>(pix, unpPix, premult, premultChannel, premultInvert, premultRule);

        return;
    }
    switch (imgComponents) {
    case 1:
        ofxsUnPremult<PIX, 1, maxValue>(pix, unpPix, premult, premultChannel, premultInvert, premultRule);
        break;
    case 3:
        ofxsUnPremult<PIX, 3, maxValue>(pix, unpPix, premult, premultChannel, premultInvert, premultRule);
        break;
    default:
        // an RGBA image read for an RGB or Alpha Output is not unpremultiplied, as a host's mapping of RGBA to RGB
        // or Alpha
        ofxsUnPremult<PIX, 4, maxValue>(pix, unpPix, false, premultChannel, premultInvert);
        break;
    }
}

// Whether the AnalysisMask is non-zero at the analysed pixel (x, y). The mask keeps its own depth and pixel aspect
// ratio (getClipPreferences()): it is read at its own depth, at the pixel that contains the canonical position of the
// centre of (x, y), parRatio being the analysed image's pixel aspect ratio divided by the mask's (1: the same pixel).
// A non-finite float sample is made finite (NaN gives 0, outside the mask, +-inf gives +-FLT_MAX, as in
// ofxsMaskMixPix) (issue #220). The caller checked the depth (this runs in parallel regions: no exception).
static bool
analysisMaskAt(const Image& mask,
               int x,
               int y,
               double parRatio)
{
    const int mx = (parRatio == 1.) ? x : static_cast<int>( std::floor( (x + 0.5) * parRatio ) );
    const void* p = mask.getPixelAddress(mx, y);
    if (!p) {
        return false;
    }
    switch ( mask.getPixelDepth() ) {
    case eBitDepthUByte:
        return finiteSampleToFloat<unsigned char, 255>( *static_cast<const unsigned char*>(p) ) != 0.f;
    case eBitDepthUShort:
        return finiteSampleToFloat<unsigned short, 65535>( *static_cast<const unsigned short*>(p) ) != 0.f;
    case eBitDepthFloat:
        return finiteSampleToFloat<float, 1>( *static_cast<const float*>(p) ) != 0.f;
    default:
        return false;
    }
}

// One line per color channel of src that has too many clipped values in the analysis window (see
// kAnalysisClipFractionMax), before the color model conversion, or an empty string. bimgmask (NULL if no
// AnalysisMask) selects the nSamples > 0 analyzed pixels. Alpha is not checked: a constant 0 or 1 alpha is normal.
template <class PIX, int nComponents, int maxValue>
std::string
DenoiseSharpenPlugin::clippedChannelsReport(const Image& src,
                                            int srcComponents,
                                            const OfxRectI& srcWindow,
                                            const bool* bimgmask,
                                            bool premult,
                                            int premultChannel,
                                            bool premultInvert,
                                            unsigned int nSamples)
{
    const unsigned int iwidth = srcWindow.x2 - srcWindow.x1;
    std::ostringstream report;
    float vmin[3] = { FLT_MAX, FLT_MAX, FLT_MAX };
    float vmax[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
    unsigned int nmin[3] = { 0, 0, 0 };
    unsigned int nmax[3] = { 0, 0, 0 };
    // two passes: the extremal values, then the number of values equal to them
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = srcWindow.y1; y < srcWindow.y2; y++) {
            for (int x = srcWindow.x1; x < srcWindow.x2; x++) {
                unsigned int pix = (x - srcWindow.x1) + (y - srcWindow.y1) * iwidth;
                if ( bimgmask && !bimgmask[pix] ) {
                    continue;
                }
                float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
                analysedPixel<PIX, nComponents, maxValue>(&src, srcComponents, x, y, unpPix, premult, premultChannel, premultInvert, _premultRule);
                for (int c = 0; c < 3; ++c) {
                    const float v = unpPix[c];
                    if (pass == 0) {
                        vmin[c] = (std::min)(vmin[c], v);
                        vmax[c] = (std::max)(vmax[c], v);
                    } else {
                        nmin[c] += (v == vmin[c]);
                        nmax[c] += (v == vmax[c]);
                    }
                }
            }
        }
        abort_test();
    }
    static const char* const rgbName[3] = { "R", "G", "B" };
    for (int c = 0; c < 3; ++c) {
        // vmin <= 0 and vmax >= 1 cannot be the same value, so no value is counted twice
        const bool lowClipped = (vmin[c] <= 0.f) && (nmin[c] > 0);
        const bool highClipped = (vmax[c] >= 1.f) && (nmax[c] > 0);
        const unsigned int nclip = (lowClipped ? nmin[c] : 0) + (highClipped ? nmax[c] : 0);
        // nSamples > 0 here, so the percentage below has no division by zero
        if (nclip > kAnalysisClipFractionMax * nSamples) {
            report << "- " << (int)(100. * nclip / nSamples + 0.5) << " percent of the " << rgbName[c]
                   << " values are clipped (at ";
            if (lowClipped) {
                report << (vmin[c] == 0.f ? 0.f : vmin[c]) << (highClipped ? " and " : ""); // no "-0"
            }
            if (highClipped) {
                report << vmax[c];
            }
            report << ")";
            if (premult && lowClipped && (vmin[c] == 0.f)) {
                // with Premultiplied checked, transparent pixels (alpha = 0) are unpremultiplied to 0
                report << " or transparent";
            }
            report << "\n";
        }
    }

    return report.str();
}

template <class PIX, int nComponents, int maxValue>
void
DenoiseSharpenPlugin::analyzeNoiseLevelsForBitDepth(const InstanceChangedArgs &args)
{
    assert(args.renderScale.x == 1. && args.renderScale.y == 1.);
    const double time = args.time;

    OfxRectD cropRect;
    _btmLeft->getValueAtTime(time, cropRect.x1, cropRect.y1);
    double w, h;
    _size->getValueAtTime(time, w, h);
    cropRect.x2 = cropRect.x1 + w;
    cropRect.y2 = cropRect.y1 + h;

    auto_ptr<const Image> src;
    auto_ptr<const Image> mask;
    const BitDepthEnum analysisDepth = (maxValue == 255) ? eBitDepthUByte : ( (maxValue == 65535) ? eBitDepthUShort : eBitDepthFloat );

    if ( _analysisSrcClip && _analysisSrcClip->isConnected() ) {
        src.reset( _analysisSrcClip->fetchImage(time, cropRect) );
    } else {
        src.reset( ( _srcClip && _srcClip->isConnected() ) ?
                   _srcClip->fetchImage(time, cropRect) : 0 );
    }
    if ( src.get() ) {
        checkBadRenderScale(src, args);
        if (src->getPixelDepth() != analysisDepth) {
            setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth");
            throwSuiteStatusException(kOfxStatFailed);
        }
    }
    bool doMasking = _analysisMaskClip && _analysisMaskClip->isConnected();
    mask.reset(doMasking ? _analysisMaskClip->fetchImage(time, cropRect) : 0);
    if ( mask.get() ) {
        checkBadRenderScale(mask, args);
    }
    if ( !src.get() ) {
        setPersistentMessage(Message::eMessageError, "", "No Source image to analyze");
        throwSuiteStatusException(kOfxStatFailed);
    }

    // the AnalysisMask has its own Invert: the Mask's Invert only applies to the render (issue #638)
    bool maskInvert = doMasking ? _analysisMaskInvert->getValueAtTime(time) : false;
    bool premult = _premult ? _premult->getValueAtTime(time) : false;
    int premultChannel = (premult && _premultChannel) ? _premultChannel->getValueAtTime(time) : 3;
    const bool premultInvert = premult && (_premultInvert && _premultInvert->getValueAtTime(time));
    ColorModelEnum colorModel = (ColorModelEnum)_colorModel->getValueAtTime(time);
    bool b3 = _b3->getValueAtTime(time);

    // the rectangle is in canonical coordinates: the pixels entirely inside it, at the analysed image's
    // pixel aspect ratio (render scale 1)
    const double srcPar = (src->getPixelAspectRatio() > 0.) ? src->getPixelAspectRatio() : 1.;
    OfxRectI cropRectI;
    cropRectI.x1 = int(std::ceil(cropRect.x1 / srcPar));
    cropRectI.x2 = int(std::floor(cropRect.x2 / srcPar));
    cropRectI.y1 = int(std::ceil(cropRect.y1));
    cropRectI.y2 = int(std::floor(cropRect.y2));
    // the AnalysisMask's pixels per analysed pixel, along x
    const double maskPar = ( mask.get() && (mask->getPixelAspectRatio() > 0.) ) ? mask->getPixelAspectRatio() : srcPar;
    const double maskParRatio = (maskPar == srcPar) ? 1. : srcPar / maskPar;
    const int srcComponents = src->getPixelComponentCount();
    const Image* maskImg = mask.get();
    if ( maskImg && (maskImg->getPixelDepth() != eBitDepthUByte) && (maskImg->getPixelDepth() != eBitDepthUShort) &&
         (maskImg->getPixelDepth() != eBitDepthFloat) ) {
        throwSuiteStatusException(kOfxStatErrImageFormat);
    }

    OfxRectI srcWindow;
    bool intersect = Coords::rectIntersection(src->getBounds(), cropRectI, &srcWindow);
    if ( !intersect || ( (srcWindow.x2 - srcWindow.x1) < kAnalysisMinSize ) || ( (srcWindow.y2 - srcWindow.y1) < kAnalysisMinSize ) ) {
        setPersistentMessage(Message::eMessageError, "", "The analysis window must be at least " + std::to_string(kAnalysisMinSize) + 'x' +
                             std::to_string(kAnalysisMinSize) + " pixels.");
        throwSuiteStatusException(kOfxStatFailed);
    }
    clearPersistentMessage();

    // temporary buffers: one for each channel plus 2 for processing
    unsigned int iwidth = srcWindow.x2 - srcWindow.x1;
    unsigned int iheight = srcWindow.y2 - srcWindow.y1;
    unsigned int isize = iwidth * iheight;
    auto_ptr<ImageMemory> tmpData( new ImageMemory(sizeof(float) * isize * (nComponents + 3), this) );
    float* tmpPixelData = tmpData.get() ? (float*)tmpData->lock() : NULL;
    if (!tmpPixelData) {
        throwSuiteStatusException(kOfxStatErrMemory);
    }
    float* fimgcolor[3] = { NULL, NULL, NULL };
    float* fimgalpha = NULL;
    float *fimgtmp[3] = { NULL, NULL, NULL };
    fimgcolor[0] = (nComponents != 1) ? tmpPixelData : NULL;
    fimgcolor[1] = (nComponents != 1) ? tmpPixelData + isize : NULL;
    fimgcolor[2] = (nComponents != 1) ? tmpPixelData + 2 * isize : NULL;
    fimgalpha = (nComponents == 1) ? tmpPixelData : ( (nComponents == 4) ? tmpPixelData + 3 * isize : NULL );
    fimgtmp[0] = tmpPixelData + nComponents * isize;
    fimgtmp[1] = tmpPixelData + (nComponents + 1) * isize;
    fimgtmp[2] = tmpPixelData + (nComponents + 2) * isize;
    auto_ptr<ImageMemory> maskData( doMasking ? new ImageMemory(sizeof(bool) * isize, this) : NULL );
    bool* bimgmask = doMasking ? (bool*)maskData->lock() : NULL;
    if (doMasking && !bimgmask) {
        throwSuiteStatusException(kOfxStatErrMemory);
    }


    // - extract the color components and convert them to the appropriate color model
    //
#ifdef _OPENMP
#pragma omp parallel for
#endif
    for (int y = srcWindow.y1; y < srcWindow.y2; y++) {
        abort_test_loop();

        for (int x = srcWindow.x1; x < srcWindow.x2; x++) {
            float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
            analysedPixel<PIX, nComponents, maxValue>(src.get(), srcComponents, x, y, unpPix, premult, premultChannel, premultInvert, _premultRule);
            unsigned int pix = (x - srcWindow.x1) + (y - srcWindow.y1) * iwidth;
            // convert to the appropriate color model and store in tmpPixelData
            if (nComponents != 1) {
                toColorModel(_lut, colorModel, sizeof(PIX) == 1, unpPix);
                // store in tmpPixelData
                for (int c = 0; c < 3; ++c) {
                    fimgcolor[c][pix] = unpPix[c];
                }
            }
            if (nComponents != 3) {
                assert(fimgalpha);
                fimgalpha[pix] = unpPix[3];
            }
            if (doMasking) {
                assert(bimgmask);
                const bool mask = maskImg ? analysisMaskAt(*maskImg, x, y, maskParRatio) : false;
                bimgmask[pix] = maskInvert ? !mask : mask;
            }
        }
    }

    abort_test();

    // checks of the analysis region (issue #142): they only produce a warning, and do not change the analysis
    std::ostringstream problems; // one line per problem

    // the number of analyzed pixels
    unsigned int nSamples = isize;
    if (doMasking) {
        nSamples = 0;
        for (unsigned int i = 0; i < isize; ++i) {
            if (bimgmask[i]) {
                ++nSamples;
            }
        }
        if (nSamples < kAnalysisMinSamples) {
            problems << "- only " << nSamples << " pixels of the analysis region are in the AnalysisMask (at least "
                     << kAnalysisMinSamples << " are recommended)\n";
        }
    }

    if ( (nComponents != 1) && (nSamples > 0) ) {
        problems << clippedChannelsReport<PIX, nComponents, maxValue>(*src, srcComponents, srcWindow, doMasking ? bimgmask : NULL, premult, premultChannel, premultInvert, nSamples);
    }

    // set noise levels

    // the channels that contain details or texture, at which frequencies (see kAnalysisDetailRatioMax).
    // Only the processed channels are checked (as in updateSecret: in YCbCr and Lab, the three color channels are
    // processed if any of R, G, B is): e.g. a soft alpha edge does not matter if alpha is not processed.
    bool processDetail[4] = { _processR->getValueAtTime(time), _processG->getValueAtTime(time),
                              _processB->getValueAtTime(time),
                              _processA->getValueAtTime(time) && !ofxsPremultAlphaLeftOut(_premult, _premultRule, time) };
    if ( (colorModel == eColorModelYCbCr) || (colorModel == eColorModelLab) ) {
        const bool processColor = processDetail[0] || processDetail[1] || processDetail[2];
        processDetail[0] = processDetail[1] = processDetail[2] = processColor;
    }
    std::ostringstream detailChannels;
    if (nComponents != 1) {
        // process color channels
        for (int c = 0; c < 3; ++c) {
            assert(fimgcolor[c]);
            float* fimg[4] = { fimgcolor[c], fimgtmp[0], fimgtmp[1], fimgtmp[2] };
            double sigma_n[4];
            bool detail[4];
            sigma_mad(fimg, bimgmask, iwidth, iheight, b3, sigma_n, detail, (float)c / nComponents, 1.f / nComponents);
            abort_test();
            for (unsigned f = 0; f < 4; ++f) {
                _noiseLevel[c][f]->setValue(sigma_n[f]);
            }
            if (processDetail[c]) {
                appendDetailChannel(detailChannels, analysisChannelName(colorModel, c), detail);
            }
        }
    }
    if (nComponents != 3) {
        assert(fimgalpha);
        // process alpha
        float* fimg[4] = { fimgalpha, fimgtmp[0], fimgtmp[1], fimgtmp[2] };
        double sigma_n[4];
        bool detail[4];
        sigma_mad(fimg, bimgmask, iwidth, iheight, b3, sigma_n, detail, (float)(nComponents - 1) / nComponents, 1.f / nComponents);
        abort_test();
        for (unsigned f = 0; f < 4; ++f) {
            _noiseLevel[3][f]->setValue(sigma_n[f]);
        }
        if (processDetail[3]) {
            appendDetailChannel(detailChannels, analysisChannelName(colorModel, 3), detail);
        }
    }
    if ( !detailChannels.str().empty() ) {
        problems << "- the region contains details or texture in " << detailChannels.str() << "\n";
    }

    std::string warning;
    if ( !problems.str().empty() ) {
        warning = "The noise analysis region may give wrong noise levels:\n" + problems.str() +
                  "Choose a flat area, free from details, shadows, highlights and clipped values, or use the AnalysisMask or AnalysisSource inputs.";
    }
    setAnalysisWarning(warning);
} // DenoiseSharpenPlugin::analyzeNoiseLevelsForBitDepth

void
DenoiseSharpenPlugin::updateLabels()
{
    ColorModelEnum colorModel = (ColorModelEnum)_colorModel->getValue();

    for (unsigned c = 0; c < 4; ++c) {
        for (unsigned f = 0; f < 4; ++f) {
            _noiseLevel[c][f]->setLabel( channelLabel(colorModel, c, f) );
        }
        _channelGain[c]->setLabel( channelGainLabel(colorModel, c) );
        _amount[c]->setLabel( amountLabel(colorModel, c) );
    }
}

void
DenoiseSharpenPlugin::updateSecret()
{
    bool process[4];

    process[0] = _processR->getValue();
    process[1] = _processG->getValue();
    process[2] = _processB->getValue();
    // with the reference rule and (Un)premult on, the alpha is left unchanged: its params are hidden
    process[3] = _processA->getValue() &&
                 !( (_premultRule == PremultRuleEnum::ePremultRuleReference) && _premult->getValue() );

    ColorModelEnum colorModel = (ColorModelEnum)_colorModel->getValue();
    if ( (colorModel == eColorModelYCbCr) || (colorModel == eColorModelLab) ) {
        bool processColor = process[0] || process[1] || process[2];
        process[0] = process[1] = process[2] = processColor;
    }
    for (unsigned c = 0; c < 4; ++c) {
        for (unsigned f = 0; f < 4; ++f) {
            _noiseLevel[c][f]->setIsSecretAndDisabled(!process[c]);
        }
        _channelGain[c]->setIsSecretAndDisabled(!process[c]);
        _amount[c]->setIsSecretAndDisabled(!process[c]);
    }
}

class DenoiseSharpenOverlayDescriptor
    : public DefaultEffectOverlayDescriptorV2<DenoiseSharpenOverlayDescriptor, RectangleInteract>
{
};

mDeclarePluginFactoryVersioned(DenoiseSharpenPluginFactory, { lutManagerLoad(); ofxsThreadSuiteCheck(); }, { lutManagerUnload(); });

template<unsigned int majorVersion>
void
DenoiseSharpenPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    DBG(cout << "describe!\n");

    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }

    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);
    desc.setDescriptionIsMarkdown(true);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    // For hosts that don't support setting kSupportsTiles on the plugin instance (it appeared
    // in OFX 1.4, see <https://groups.google.com/d/msg/ofxa-members/MgvKUWlMljg/LoJeGgWZRDcJ>),
    // the plugin descriptor has this property set to false.
    desc.setSupportsTiles(false);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    ofxsSetOverlayInteractDescriptorV2(desc, new DenoiseSharpenOverlayDescriptor);

#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
    DBG(cout << "describe! OK\n");
}

template<unsigned int majorVersion>
void
DenoiseSharpenPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                               ContextEnum context)
{
    DBG(cout << "describeInContext!\n");

    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->setHint(kClipSourceHint);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->setHint(kClipMaskHint);
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    ClipDescriptor *analysisSrcClip = desc.defineClip(kClipAnalysisSource);
    analysisSrcClip->setHint(kClipAnalysisSourceHint);
    analysisSrcClip->addSupportedComponent(ePixelComponentRGBA);
    analysisSrcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //analysisSrcClip->addSupportedComponent(ePixelComponentXY);
#endif
    analysisSrcClip->addSupportedComponent(ePixelComponentAlpha);
    analysisSrcClip->setTemporalClipAccess(false);
    analysisSrcClip->setOptional(true);
    analysisSrcClip->setSupportsTiles(kSupportsTiles);
    analysisSrcClip->setIsMask(false);

    ClipDescriptor *analysisMaskClip = desc.defineClip(kClipAnalysisMask);
    analysisMaskClip->setHint(kClipAnalysisMaskHint);
    analysisMaskClip->addSupportedComponent(ePixelComponentAlpha);
    analysisMaskClip->setTemporalClipAccess(false);
    analysisMaskClip->setOptional(true);
    analysisMaskClip->setSupportsTiles(kSupportsTiles);
    analysisMaskClip->setIsMask(true);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");
    const GroupParamDescriptor* group = NULL;

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessR);
        param->setLabel(kParamProcessRLabel);
        param->setHint(kParamProcessRHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessG);
        param->setLabel(kParamProcessGLabel);
        param->setHint(kParamProcessGHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessB);
        param->setLabel(kParamProcessBLabel);
        param->setHint(kParamProcessBHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessA);
        param->setLabel(kParamProcessALabel);
        param->setHint(kParamProcessAHint);
        param->setDefault(false);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // describe plugin params
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamOutputMode);
        param->setLabel(kParamOutputModeLabel);
        param->setHint(kParamOutputModeHint);
        param->setAnimates(false);
        assert(param->getNOptions() == (int)eOutputModeResult);
        param->appendOption(kParamOutputModeOptionResult);
        assert(param->getNOptions() == (int)eOutputModeNoise);
        param->appendOption(kParamOutputModeOptionNoise);
        assert(param->getNOptions() == (int)eOutputModeSharpen);
        param->appendOption(kParamOutputModeOptionSharpen);
        param->setDefault( (int)eOutputModeResult );
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamColorModel);
        param->setLabel(kParamColorModelLabel);
        param->setHint(kParamColorModelHint);
        param->setAnimates(false);
        assert(param->getNOptions() == (int)eColorModelYCbCr);
        param->appendOption(kParamColorModelOptionYCbCr);
        assert(param->getNOptions() == (int)eColorModelLab);
        param->appendOption(kParamColorModelOptionLab);
        assert(param->getNOptions() == (int)eColorModelRGB);
        param->appendOption(kParamColorModelOptionRGB);
        assert(param->getNOptions() == (int)eColorModelLinearRGB);
        param->appendOption(kParamColorModelOptionLinearRGB);
        param->setDefault( (int)eColorModelYCbCr );
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }


    {
        GroupParamDescriptor* group = desc.defineGroupParam(kGroupAnalysis);
        if (group) {
            group->setLabel(kGroupAnalysisLabel);
            //group->setHint(kGroupAnalysisHint);
            group->setEnabled(true);
            if (page) {
                page->addChild(*group);
            }
        }


        // analysisLock
        {
            BooleanParamDescriptor* param = desc.defineBooleanParam(kParamAnalysisLock);
            param->setLabel(kParamAnalysisLockLabel);
            param->setHint(kParamAnalysisLockHint);
            param->setDefault(false);
            param->setEvaluateOnChange(true); // changes the output mode
            param->setAnimates(false);
#     ifdef kOfxParamPropPluginMayWrite // removed from OFX 1.4
            param->getPropertySet().propSetInt(kOfxParamPropPluginMayWrite, 1, false);
#     endif
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        // btmLeft
        {
            Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractBtmLeft);
            param->setLabel(kParamRectangleInteractBtmLeftLabel);
            param->setDoubleType(eDoubleTypeXYAbsolute);
            if ( param->supportsDefaultCoordinateSystem() ) {
                param->setDefaultCoordinateSystem(eCoordinatesNormalised); // no need of kParamDefaultsNormalised
            } else {
                gHostSupportsDefaultCoordinateSystem = false; // no multithread here, see kParamDefaultsNormalised
            }
            param->setDefault(0.1, 0.1);
            param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
            param->setIncrement(1.);
            param->setHint("Coordinates of the bottom left corner of the analysis rectangle. This rectangle is intersected with the AnalysisMask input, if connected.");
            param->setDigits(0);
            param->setEvaluateOnChange(false);
            param->setAnimates(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }

        // size
        {
            Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractSize);
            param->setLabel(kParamRectangleInteractSizeLabel);
            param->setDoubleType(eDoubleTypeXY);
            if ( param->supportsDefaultCoordinateSystem() ) {
                param->setDefaultCoordinateSystem(eCoordinatesNormalised); // no need of kParamDefaultsNormalised
            } else {
                gHostSupportsDefaultCoordinateSystem = false; // no multithread here, see kParamDefaultsNormalised
            }
            param->setDefault(0.8, 0.8);
            param->setRange(0., 0., DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0, 0, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
            param->setIncrement(1.);
            param->setDimensionLabels(kParamRectangleInteractSizeDim1, kParamRectangleInteractSizeDim2);
            param->setHint("Width and height of the analysis rectangle. This rectangle is intersected with the AnalysisMask input, if connected.");
            param->setIncrement(1.);
            param->setDigits(0);
            param->setEvaluateOnChange(false);
            param->setAnimates(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }

        // HiDPI
        hiDPIDescribeParams(desc, group, page);

        {
            BooleanParamDescriptor* param = desc.defineBooleanParam(kParamB3);
            param->setLabel(kParamB3Label);
            param->setHint(kParamB3Hint);
            param->setDefault(true);
            param->setAnimates(false);
            if (group) {
                // coverity[dead_error_line]
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            IntParamDescriptor* param = desc.defineIntParam(kParamAnalysisFrame);
            param->setLabel(kParamAnalysisFrameLabel);
            param->setHint(kParamAnalysisFrameHint);
            param->setEnabled(false);
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
#     ifdef kOfxParamPropPluginMayWrite // removed from OFX 1.4
            param->getPropertySet().propSetInt(kOfxParamPropPluginMayWrite, 1, false);
#     endif
            param->setDefault(-1);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }

        {
            // the AnalysisMask's own Invert (issue #638)
            BooleanParamDescriptor* param = desc.defineBooleanParam(kParamAnalysisMaskInvert);
            param->setLabel(kParamAnalysisMaskInvertLabel);
            param->setHint(kParamAnalysisMaskInvertHint);
            param->setDefault(false);
            param->setAnimates(false);
            param->setEvaluateOnChange(false); // only used by the analysis
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamAnalyzeNoiseLevels);
            param->setLabel(kParamAnalyzeNoiseLevelsLabel);
            param->setHint(kParamAnalyzeNoiseLevelsHint);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            // a status shown as a label: set by the analysis, saved with the project, no effect on the render
            StringParamDescriptor* param = desc.defineStringParam(kParamAnalysisWarning);
            param->setLabel(kParamAnalysisWarningLabel);
            param->setHint(kParamAnalysisWarningHint);
            param->setStringType(eStringTypeLabel);
            param->setDefault("");
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
            param->setIsSecret(true); // shown when not empty
#     ifdef kOfxParamPropPluginMayWrite // removed from OFX 1.4
            param->getPropertySet().propSetInt(kOfxParamPropPluginMayWrite, 1, false);
#     endif
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }

    {
        GroupParamDescriptor* group = desc.defineGroupParam(kGroupNoiseLevels);
        if (group) {
            group->setLabel(kGroupNoiseLevelsLabel);
            //group->setHint(kGroupNoiseLevelsHint);
            group->setOpen(false);
            group->setEnabled(true);
            if (page) {
                page->addChild(*group);
            }
        }

        for (unsigned f = 0; f < 4; ++f) {
            for (unsigned c = 0; c < 4; ++c) {
                DoubleParamDescriptor* param = desc.defineDoubleParam( channelParam(c, f) );
                param->setLabel( channelLabel(eColorModelAny, c, f) );
                param->setHint(kParamNoiseLevelHint);
                param->setRange(0, DBL_MAX);
                param->setDisplayRange(0, kParamNoiseLevelMax);
                param->setAnimates(true);
#     ifdef kOfxParamPropPluginMayWrite // removed from OFX 1.4
                param->getPropertySet().propSetInt(kOfxParamPropPluginMayWrite, 1, false);
#     endif
                if (group) {
                    param->setParent(*group);
                }
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamNoiseLevelGain);
        param->setLabel(kParamNoiseLevelGainLabel);
        param->setHint(kParamNoiseLevelGainHint);
        param->setRange(0, DBL_MAX);
        param->setDisplayRange(0, 2.);
        param->setDefault(1.);
        param->setAnimates(true);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamDenoiseAmount);
        param->setLabel(kParamDenoiseAmountLabel);
        param->setHint(kParamDenoiseAmountHint);
        param->setRange(0, 1.);
        param->setDisplayRange(0, 1.);
        param->setDefault(1.);
        param->setAnimates(true);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        GroupParamDescriptor* group = desc.defineGroupParam(kGroupTuning);
        if (group) {
            group->setLabel(kGroupTuningLabel);
            //group->setHint(kGroupTuningHint);
            group->setOpen(false);
            group->setEnabled(true);
            if (page) {
                page->addChild(*group);
            }
        }

        for (unsigned int f = 0; f < 4; ++f) {
            {
                BooleanParamDescriptor* param = desc.defineBooleanParam( enableParam(f) );
                param->setLabel( f == 0 ? kParamEnableHighLabel :
                                 ( f == 1 ? kParamEnableMediumLabel :
                                   (f == 2 ? kParamEnableLowLabel :
                                    kParamEnableVeryLowLabel) ) );
                param->setHint( f == 0 ? kParamEnableHighHint :
                                ( f == 1 ? kParamEnableMediumHint :
                                  (f == 2 ? kParamEnableLowHint :
                                   kParamEnableVeryLowHint) ) );
                param->setDefault(true);
                param->setAnimates(false);
                if (group) {
                    param->setParent(*group);
                }
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                DoubleParamDescriptor* param = desc.defineDoubleParam( gainParam(f) );
                param->setLabel( f == 0 ? kParamGainHighLabel :
                                 ( f == 1 ? kParamGainMediumLabel :
                                   (f == 2 ? kParamGainLowLabel :
                                    kParamGainVeryLowLabel) ) );
                param->setHint( f == 0 ? kParamGainHighHint :
                                ( f == 1 ? kParamGainMediumHint :
                                  (f == 2 ? kParamGainLowHint :
                                   kParamGainVeryLowHint) ) );
                param->setRange(0, DBL_MAX);
                param->setDisplayRange(0, 10.);
                param->setDefault(1.);
                param->setAnimates(true);
                if (group) {
                    param->setParent(*group);
                }
                if (page) {
                    page->addChild(*param);
                }
            }
        }
        {
            IntParamDescriptor* param = desc.defineIntParam(kParamAdaptiveRadius);
            param->setLabel(kParamAdaptiveRadiusLabel);
            param->setHint(kParamAdaptiveRadiusHint);
            param->setRange(0, 10);
            param->setDisplayRange(0, 10);
            param->setDefault(kParamAdaptiveRadiusDefault);
            param->setAnimates(false);
            if (group) {
                // coverity[dead_error_line]
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
    {
        GroupParamDescriptor* group = desc.defineGroupParam(kGroupChannelTuning);
        if (group) {
            group->setLabel(kGroupChannelTuningLabel);
            //group->setHint(kGroupChannelTuningHint);
            group->setOpen(false);
            group->setEnabled(true);
            if (page) {
                page->addChild(*group);
            }
        }

        for (unsigned c = 0; c < 4; ++c) {
            {
                DoubleParamDescriptor* param = desc.defineDoubleParam( c == 0 ? kParamYLRGain :
                                                                       ( c == 1 ? kParamCbAGGain :
                                                                         (c == 2 ? kParamCrBBGain :
                                                                          kParamAlphaGain) ) );
                param->setLabel( channelGainLabel(eColorModelAny, c) );
                param->setHint(kParamChannelGainHint);
                param->setRange(0, DBL_MAX);
                param->setDisplayRange(0, 10.);
                param->setDefault(1.);
                param->setAnimates(true);
                if (group) {
                    param->setParent(*group);
                }
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                DoubleParamDescriptor* param = desc.defineDoubleParam( c == 0 ? kParamYLRAmount :
                                                                       ( c == 1 ? kParamCbAGAmount :
                                                                         (c == 2 ? kParamCrBBAmount :
                                                                          kParamAlphaAmount) ) );
                param->setLabel( amountLabel(eColorModelAny, c) );
                param->setHint(kParamAmountHint);
                param->setRange(0, 1.);
                param->setDisplayRange(0, 1.);
                param->setDefault(1.);
                param->setAnimates(true);
                if (group) {
                    param->setParent(*group);
                }
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }

    {
        GroupParamDescriptor* group = desc.defineGroupParam(kGroupSharpen);
        if (group) {
            group->setLabel(kGroupSharpenLabel);
            //group->setHint(kGroupSettingsHint);
            group->setEnabled(true);
            group->setOpen(false);
            if (page) {
                page->addChild(*group);
            }
        }


        {
            DoubleParamDescriptor* param = desc.defineDoubleParam(kParamSharpenAmount);
            param->setLabel(kParamSharpenAmountLabel);
            param->setHint(kParamSharpenAmountHint);
            param->setRange(0, DBL_MAX);
            param->setDisplayRange(0, 10);
            param->setDefault(0.);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }

        {
            DoubleParamDescriptor* param = desc.defineDoubleParam(kParamSharpenSize);
            param->setLabel(kParamSharpenSizeLabel);
            param->setHint(kParamSharpenSizeHint);
            param->setRange(0, DBL_MAX);
            param->setDisplayRange(8, 32.);
            param->setDefault(10.);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }

        {
            BooleanParamDescriptor* param = desc.defineBooleanParam(kParamSharpenLuminance);
            param->setLabel(kParamSharpenLuminanceLabel);
            param->setHint(kParamSharpenLuminanceHint);
            param->setDefault(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams( desc, page, /*premultInvert=*/ true, ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
    ofxsMixDescribeParams(desc, page);

    {
        BooleanParamDescriptor* param = ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
    }

    // Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
    if (!gHostSupportsDefaultCoordinateSystem) {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamDefaultsNormalised);
        param->setDefault(true);
        param->setEvaluateOnChange(false);
        param->setIsSecretAndDisabled(true);
        param->setIsPersistent(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    DBG(cout << "describeInContext! OK\n");
} // DenoiseSharpenPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
DenoiseSharpenPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                          ContextEnum /*context*/)
{
    return new DenoiseSharpenPlugin(handle, majorVersion);
}

// version 1 is kept for backward compatibility (the raw mask weight)
static DenoiseSharpenPluginFactory<1> p1(kPluginIdentifier, kPluginVersionMinorV1);
static DenoiseSharpenPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p1)
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
