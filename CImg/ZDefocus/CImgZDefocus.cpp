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
 * OFX ZDefocusCImg plugin.
 *
 * Depth-dependent defocus: the image is split into focus slices according
 * to a depth (or disparity) map, each slice is blurred with its own blur size,
 * and the blurred slices are merged "over" each other from far to near so that
 * occlusions are handled correctly.
 * The model, the algorithm and its limitations are described in ZDefocus.md.
 */

#include <cmath>
#include <cassert>
#include <cfloat> // DBL_MAX
#include <algorithm>
#include <utility> // std::move
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsCopier.h" // fillBlack
#include "ofxsFilter.h" // the resize filters of the Image filter
#include "ofxsMaskMix.h"
#include "ofxsNormalisedDefaults.h"
#include "ofxsOpenMP.h" // ofxsPinOpenMPRuntime
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

#include "CImgFilter.h" // CImg.h, with the abort mechanism used by all CImg plugins
#include "CImgFFTConvolve.h" // FFT convolution, shared with ConvolveCImg

using namespace OFX;
using namespace cimg_library;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "ZDefocusCImg"
#define kPluginGrouping      "Filter"
#define kPluginDescription \
"Depth-dependent defocus (depth of field) effect.\n" \
"The Source image is split into focus slices according to the Depth input (a depth map, a disparity map or a blur size map, see 'Math'). " \
"Each slice is blurred with its own blur size and merged over the farther ones, so that blurred foreground objects occlude the background. " \
"The blur radii go in steps: each slice (a depth layer) has one blur radius, and the steps are finer for small blurs than for large ones (see 'Automatic Layer Spacing'). " \
"The background hidden by a blurred foreground is filled from the pixels around it ('Fill Foreground').\n" \
"As for a thin lens, the blur size is proportional to the difference of inverse depth (or disparity) between a pixel and the focus plane. " \
"'Size' is the blur radius at infinity (with no Depth of Field), and 'Maximum Size' the largest blur radius, in canonical coordinates (pixels at full resolution, along the vertical axis): on non-square pixels, the blur is a circle on the displayed image, an ellipse in pixels whose horizontal radius is the vertical one divided by the pixel aspect ratio. " \
"The focus plane is in the units of the Depth input. The setup outputs show the blur of each pixel, its depth layer, and the filter shape.\n" \
"The filter (the bokeh shape) may be a Gaussian, an antialiased disc, a blend of both, a polygonal iris with rounded sides, an inner polygon and a catadioptric hole, or a kernel given by the Filter input (for example made with the DiscBlades generator, one channel or each channel), with an aspect ratio. The highlights may be enhanced by a gamma correction and a bloom before the blur.\n" \
"Draft renders and renders at a reduced scale (proxy) always use the Gaussian filter.\n" \
"The Source image is processed as premultiplied, and its edge pixels are repeated outside of it (with their depth), so that the image edges are not darkened.\n" \
"Uses the 'convolve' and 'FFT' functions from the CImg library.\n" \
"CImg is a free, open-source library distributed under the CeCILL-C " \
"(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
"It can be used in commercial applications (see http://cimg.eu)."

#define kPluginIdentifier    "net.sf.cimg.CImgZDefocus"
// History:
// version 1.0: initial version (#266); unreleased, so these changes are in place:
//              edge-repeat boundary conditions instead of a normalized convolution;
//              Size and Maximum Size in canonical coordinates (an ellipse on non-square pixels);
//              the Disc filter is an exact 2D kernel with a smooth edge (not row-separable);
//              the defaults are Far = 0, Size 5, Maximum Size 10 and the Disc filter;
//              the Blur Inside kernel is [0.126653, 0.746694, 0.126653] (it was [0.125, 0.75, 0.125]);
//              the blur radii go in kernel levels, one slice per level (no Focus Slices parameter);
//              the reference node's parameters: Math (8 options), Output (setup views), Show Image,
//              Fill Foreground, Automatic Layer Spacing, Depth Layers, Layer Curve, Filter Type,
//              Filter Shape, Aspect Ratio, Gamma Correction, Bloom, the channels, Mask and Mix;
//              the Bladed filter and its controls (Blades to Catadioptric);
//              the Image filter's controls (Legacy Resize Mode to Filter Bounds); its kernel is the
//              Filter within its region of definition (not the bounding box of its significant pixels)
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe
#if cimg_use_openmp!=0
#define kHostFrameThreading false
#else
#define kHostFrameThreading true
#endif

#define kClipDepth "Depth"
#define kClipDepthHint "Depth or disparity map. The channel used is given by the 'Depth Channel' parameter. If not connected, the effect does nothing."

#define kClipFilter "Filter"
#define kClipMask "Mask"

#define kClipFilterHint "Filter kernel (bokeh), used if 'Filter Type' is 'Image', for example made with the DiscBlades generator. The kernel is the Filter Channel (or each channel, with Use Input Channels) within the Filter's region of definition (or its format, see 'Filter Bounds'), centered on its center (unlike ConvolveCImg, which centers the kernel on the Filter format center by default). If not connected or empty, the Disc filter is used."

#define kParamDepthChannel "depthChannel"
#define kParamDepthChannelLabel "Depth Channel"
#define kParamDepthChannelHint "Channel of the Depth input that contains the depth or disparity. If the Depth input has a single channel, it is always used. Channels that it does not have read as 0, and the luminance of a two-channel input is its first channel."
#define kParamDepthChannelOptionR "R", "Red channel.", "r"
#define kParamDepthChannelOptionG "G", "Green channel.", "g"
#define kParamDepthChannelOptionB "B", "Blue channel.", "b"
#define kParamDepthChannelOptionA "A", "Alpha channel.", "a"
#define kParamDepthChannelOptionLuminance "Luminance", "Rec.709 luminance of the RGB channels.", "luminance"
// The options are in the order of CImgKernelChannelEnum: the Depth pixels are read by
// cimgKernelValue().

#define kParamMath "depthType"
#define kParamMathLabel "Math"
#define kParamMathHint "How the Depth input gives the distance between the camera and each pixel, and so its blur radius and whether it is in front of the focus plane (nearer) or behind it. The focus plane is 'Focus Plane (C)', in the units of the Depth input."
#define kParamMathOptionDirect "Direct", "The input directly controls the blur: the blur radius is Size*|Z - C|, and larger values are farther (behind the focus plane). The depth of field is a dead zone of the same units around C.", "direct"
#define kParamMathOptionDepth "Depth", "Z is the distance in front of the camera: the blur radius is Size*|1 - C/Z|. Values less than or equal to zero, and NaN values, are at infinity.", "depth"
#define kParamMathOptionFar0 "Far = 0", "Z is 1/distance (a disparity, 0 at infinity): the blur radius is Size*|Z/C - 1|. Values less than or equal to zero, and NaN values, are at infinity.", "far0"
#define kParamMathOptionFar1 "Far = 1", "Z is 0 at the near plane and 1 at the far plane (as a normalized depth buffer), which is at infinity: 1 - Z is a disparity, and the blur radius is Size*|(1 - Z)/(1 - C) - 1|. Values greater than or equal to 1 are at infinity.", "far1"
#define kParamMathOptionNegDirect "-Direct", "Same as Direct, with the occlusion reversed: larger values are nearer (in front of the focus plane).", "negdirect"
#define kParamMathOptionNegDepth "-Depth", "Z is minus the distance in front of the camera, and |C| is the distance in focus: the blur radius is Size*|1 - |C|/(-Z)|. Values greater than or equal to zero are at infinity.", "negdepth"
#define kParamMathOptionFarNeg0 "Far = -0", "Z is -1/distance, and |C| is the value of |Z| in focus: the blur radius is Size*|(-Z)/|C| - 1|. Values greater than or equal to zero are at infinity.", "farneg0"
#define kParamMathOptionFarNeg1 "Far = -1", "Z is 0 at the near plane and -1 at the far plane, which is at infinity, and |C| is the value of |Z| in focus: 1 + Z is a disparity, and the blur radius is Size*|(1 + Z)/(1 - |C|) - 1|. Values less than or equal to -1 are at infinity.", "farneg1"
enum MathEnum
{
    eMathDirect = 0,
    eMathDepth,
    eMathFar0,
    eMathFar1,
    eMathNegDirect,
    eMathDepthNeg,
    eMathFarNeg0,
    eMathFarNeg1,
};

#define kParamOutput "output"
#define kParamOutputLabel "Output"
#define kParamOutputHint "What to output: the result, or a view to set up the effect."
#define kParamOutputOptionResult "Result", "The defocused image.", "result"
#define kParamOutputOptionFocalPlane "Focal Plane Setup", "The blur of each pixel, before the depth layers, divided by Size (and at most Maximum Size/Size): red for the pixels in front of the focus plane (nearer), green for the pixels in focus (1), and blue for the pixels behind it. The alpha is 0. With 'Show Image', the input image, at half its intensity, is shown under these colors (red, green or blue, at half intensity), with its alpha.", "focalplane"
#define kParamOutputOptionLayer "Layer Setup", "As Focal Plane Setup (without the image), after the blur radii are divided into depth layers: the pixels of a layer get the same blur.", "layer"
#define kParamOutputOptionFilterShape "Filter Shape Setup", "The filter shape (the kernel of the largest blur), in a 255x255 image, normalized to a peak of 1 in all channels.", "filtershape"
enum OutputEnum
{
    eOutputResult = 0,
    eOutputFocalPlane,
    eOutputLayer,
    eOutputFilterShape,
};

// The size of the Filter Shape Setup output, in pixels.
constexpr int kFilterShapeSize = 255;

#define kParamShowImage "showImage"
#define kParamShowImageLabel "Show Image"
#define kParamShowImageHint "With the Focal Plane Setup output, show the input image under the setup colors."

#define kParamFillForeground "fillForeground"
#define kParamFillForegroundLabel "Fill Foreground"
#define kParamFillForegroundHint "Fill the background hidden by each layer in front of the focal plane with the farther pixels around it, so that a blurred foreground object becomes transparent near its edges and shows the background behind it, instead of having a hard inner edge. The filled background may show smeared detail. Slower."

#define kParamUseFocusPoint "useFocusPoint"
#define kParamUseFocusPointLabel "Use Focus Point"
#define kParamUseFocusPointHint "If checked, the focus plane is the value of the Depth input at the Focus Point (or 'Focus Plane (C)', if that value is NaN or not available). Else, 'Focus Plane (C)' is used."

#define kParamFocusPoint "focusPoint"
#define kParamFocusPointLabel "Focal Point"
#define kParamFocusPointHint "Point in the image that is in focus, with 'Use Focus Point'. The depth is read from the Depth input at this point, at render time."

#define kParamFocus "focus"
#define kParamFocusLabel "Focus Plane (C)"
#define kParamFocusHint "The value of the Depth input that is in focus (see 'Math'). Used if 'Use Focus Point' is not checked, or if the depth at the focus point is not available or NaN. With a focus plane of 0, 'Depth' blurs every pixel by Size, and 'Far = 0' blurs every pixel with a value above 0 by Maximum Size and the sky by Size."

#define kParamDepthOfFocus "depthOfFocus"
#define kParamDepthOfFocusLabel "Depth of Field"
#define kParamDepthOfFocusHint "Width of the region around the focus plane that is in focus (not blurred). For the depth and disparity maths, it is in units of the normalized defocus |1 - C/Z| (|Z/C - 1|): the blur radius is Size*max(0, |1 - C/Z| - dof/2). For 'Direct' and '-Direct', it is in the units of the Depth input. It is a dead zone: it never adds blur."

#define kParamSize "size"
#define kParamSizeLabel "Size"
#define kParamSizeHint "Blur radius (in canonical coordinates: pixels at full resolution along the vertical axis, divided by the pixel aspect ratio along the horizontal axis) of objects at infinity, if 'Depth of Field' is 0 (the depth of field reduces all the blur radii). Size is a radius, the distance from the center of a point's blur to its edge, as for the radius of a circle of confusion; the kernel diameter is twice the Size. For 'Direct', Size is the blur radius for |Z - C| = 1."

#define kParamMaxSize "maxSize"
#define kParamMaxSizeLabel "Maximum Size"
#define kParamMaxSizeHint "Maximum blur radius (in canonical coordinates, as Size). The blur radii between 0 and this size go in steps, the depth layers (see 'Automatic Layer Spacing'). The blur radius of the pixels at Maximum Size is somewhat less than Maximum Size (about Maximum Size minus 0.87 with the automatic layer spacing). Larger values are slower to render and use more memory, because more of the input around each rendered tile is needed (about (width + 2*Maximum Size)*(height + 2*Maximum Size) pixels per tile, for each buffer)."

#define kParamAutoLayerSpacing "autoLayerSpacing"
#define kParamAutoLayerSpacingLabel "Automatic Layer Spacing"
#define kParamAutoLayerSpacingHint "If checked, the number of depth layers on each side of the focus plane is 2*Maximum Size, rounded up (at most 50), and they are evenly spaced in the square root of the blur radius, so that small blurs have finer steps. Uncheck to set them with 'Depth Layers' and 'Layer Curve'."

#define kParamLayers "layers"
#define kParamLayersLabel "Depth Layers"
#define kParamLayersHint "With the automatic layer spacing off, the number of depth layers (blur steps) on each side of the focus plane. Fewer layers render faster."

#define kParamLayerCurve "layerCurve"
#define kParamLayerCurveLabel "Layer Curve"
#define kParamLayerCurveHint "With the automatic layer spacing off, the spacing of the depth layers: 0 spaces them evenly in blur radius; positive values concentrate them near the focus plane (1 spaces them evenly in the square root of the blur radius, as the automatic spacing); negative values concentrate them far from the focal plane, near Maximum Size (-1 spaces them evenly in the square of the blur radius)."

#define kParamBlurInside "blurInside"
#define kParamBlurInsideLabel "Blur Inside"
#define kParamBlurInsideHint "Slightly blur the pixels that the defocus does not blur (those in focus, within the Depth of Field or exactly at the focus plane, and those too close to the focus to be blurred), with a 3x3 separable kernel [0.1267, 0.7467, 0.1267] of variance 0.2533 (a standard deviation of about 0.5 pixel), the smallest blur that softens one-pixel edges."

#define kParamBokehFilter "filterType"
#define kParamBokehFilterLabel "Filter Type"
#define kParamBokehFilterHint "The aperture (the blur kernel, or bokeh). Draft renders and renders at a reduced scale (proxy) always use the Gaussian (a Disc of Filter Shape 0)."
#define kParamBokehFilterOptionDisc "Disc", "A disc, or a Gaussian, or a blend of both (see 'Filter Shape').", "disc"
#define kParamBokehFilterOptionBladed "Bladed", "A polygonal iris, as the blades of a camera diaphragm make (see 'Blades' to 'Catadioptric'). The radius of its corners is the blur radius plus one pixel.", "bladed"
#define kParamBokehFilterOptionImage "Image", "The kernel given by the Filter input (see 'Legacy Resize Mode' to 'Filter Bounds'). Large kernels use the FFT, which is slower than Disc. If the Filter input is not connected or empty, or its Filter Channel is zero everywhere (such as the alpha of an RGB Filter), Disc is used.", "image"
enum FilterTypeEnum
{
    eFilterTypeDisc = 0,
    eFilterTypeBladed,
    eFilterTypeImage,
};

#define kParamLegacyResizeMode "legacyResizeMode"
#define kParamLegacyResizeModeLabel "Legacy Resize Mode"
#define kParamLegacyResizeModeHint "How the Image filter is resized to the blur size. Unchecked: the Filter's region of definition is scaled so that its larger dimension is twice the blur radius, and resampled with 'Image Filter'. Checked: the kernel is 2*ceil(r) + 1 pixels wide along each axis (r is the smallest blur radius of the depth layer, along that axis), so that its size goes in steps of one pixel, and the 'Filter Bounds' fill it, resampled by area."

#define kParamFilterChannel "filterChannel"
#define kParamFilterChannelLabel "Filter Channel"
#define kParamFilterChannelHint "The channel of the Filter input used as the kernel of the Image filter (unless 'Use Input Channels' is checked)."

#define kParamUseInputChannels "useInputChannels"
#define kParamUseInputChannelsLabel "Use Input Channels"
#define kParamUseInputChannelsHint "Blur each channel of the Source with the same channel of the Filter (R with R, G with G, and so on), for a colored bokeh. The slices of the depth layers are still blurred with 'Filter Channel'."

#define kParamImageFilter "imageFilter"
#define kParamImageFilterLabel "Image Filter"
#define kParamImageFilterHint "Without Legacy Resize Mode, the filter that resamples the Filter image to the kernel size; when the kernel is smaller than the Filter image, the filter is widened by the ratio, so that every Filter pixel counts. The filters marked (*) have negative lobes (see 'Clamp Image Filter')."
// the options of kParamImageFilter, in the order of the reference (SupportExt's Box is not one of them)
constexpr FilterEnum kImageFilters[] = { eFilterImpulse, eFilterBilinear, eFilterCubic, eFilterKeys, eFilterSimon, eFilterRifman,
                                         eFilterMitchell, eFilterParzen, eFilterNotch, eFilterLanczos4, eFilterLanczos6, eFilterSinc4 };
constexpr int kImageFilterDefault = 2; // Cubic

#define kParamClampImageFilter "clampImageFilter"
#define kParamClampImageFilterLabel "Clamp Image Filter"
#define kParamClampImageFilterHint "Without Legacy Resize Mode, set the negative values of the resampled kernel to 0, which removes the ringing of the image filters that have negative lobes."

#define kParamFilterBounds "filterBounds"
#define kParamFilterBoundsLabel "Filter Bounds"
#define kParamFilterBoundsHint "With Legacy Resize Mode, the part of the Filter image that fills the kernel. Without it, the Filter's region of definition is used."
#define kParamFilterBoundsOptionShape "Shape", "The Filter's region of definition (its bounding box): the center of the kernel is its center.", "shape"
#define kParamFilterBoundsOptionFormat "Format", "The Filter's format (or the project window if the host has no formats), so that the kernel can be off its center.", "format"
enum FilterBoundsEnum
{
    eFilterBoundsShape = 0,
    eFilterBoundsFormat,
};

#define kParamFilterShape "filterShape"
#define kParamFilterShapeLabel "Filter Shape"
#define kParamFilterShapeHint "Shape of the Disc filter: 0 is a Gaussian of standard deviation radius/sqrt(8), truncated at the blur radius horizontally and vertically (at the radius, this Gaussian is exp(-4) = 1.8 percent of its peak); 1 is a disc with an antialiased edge, about half a pixel inside the blur radius; in between, the kernel is flat up to Filter Shape times the radius, and falls off as the Gaussian beyond it."

#define kParamAspectRatio "aspectRatio"
#define kParamAspectRatioLabel "Aspect Ratio"
#define kParamAspectRatioHint "Width over height of the filter (of the Disc and Bladed filters). The larger dimension is twice the blur radius: above 1, the filter is shorter, below 1, narrower."

#define kParamBlades "blades"
#define kParamBladesLabel "Blades"
#define kParamBladesHint "The number of iris blades of the Bladed filter: 2 gives a lens (a line at Roundness 0), 3 a triangle, 4 a square, 5 a pentagon, 6 a hexagon, and so on."

#define kParamRoundness "roundness"
#define kParamRoundnessLabel "Roundness"
#define kParamRoundnessHint "The rounding of the sides of the Bladed filter: 0 gives straight sides, 1 a circle, and negative values curve the sides inwards (each side is the blend of the straight side and of the arc of the circle through its ends, with the weight Roundness). The sides curve inwards at most until they meet the corners along the radius: at 3 blades, Roundness stops at -0.705; at 2 blades, a negative Roundness gives the same lens as a positive one."

#define kParamRotation "rotation"
#define kParamRotationLabel "Rotation"
#define kParamRotationHint "The rotation of the Bladed filter, in degrees, counter-clockwise. At 0, a corner points to the right."

#define kParamInnerSize "innerSize"
#define kParamInnerSizeLabel "Inner Size"
#define kParamInnerSizeHint "The size of the inner polygon of the Bladed filter, as a fraction of the outer polygon. The filter has the Inner Brightness up to the smaller of Inner Size and Inner Feather, the brightness 1 beyond the larger one, and goes linearly from one to the other in between."

#define kParamInnerFeather "innerFeather"
#define kParamInnerFeatherLabel "Inner Feather"
#define kParamInnerFeatherHint "The other end of the feather of the inner polygon of the Bladed filter, as a fraction of the outer polygon (see 'Inner Size'): above Inner Size, the feather goes outwards, below it, inwards; at Inner Size, there is no feather."

#define kParamInnerBrightness "innerBrightness"
#define kParamInnerBrightnessLabel "Inner Brightness"
#define kParamInnerBrightnessHint "The brightness of the inner polygon of the Bladed filter, relative to its edge (0 is black, 1 is as bright as the edge)."

#define kParamCatadioptricSize "catadioptricSize"
#define kParamCatadioptricSizeLabel "Catadioptric Size"
#define kParamCatadioptricSizeHint "With Catadioptric, the radius of the hole in the center of the Bladed filter, as a fraction of the radius of its corners. A hole that covers the whole filter leaves the tips of its corners, half a pixel deep."

#define kParamCatadioptric "catadioptric"
#define kParamCatadioptricLabel "Catadioptric"
#define kParamCatadioptricHint "Simulate a catadioptric (mirror) lens with the Bladed filter: the filter has a round hole in its center (see 'Catadioptric Size'), which gives ring-shaped bokeh."

#define kParamBloomGamma "bloomGamma"
#define kParamBloomGammaLabel "Gamma Correction"
#define kParamBloomGammaHint "Blur the image in a linear light space, to enhance the highlights: before the blur, the RGB values between 0 and 1 are raised to the power 2.2 and the negative values are set to 0; after it, the values between 0 and 1 are raised to the power 1/2.2 (the other values are unchanged)."

#define kParamBloom "bloom"
#define kParamBloomLabel "Bloom"
#define kParamBloomHint "Boost the highlights, to make the lens shape effects more visible: the out-of-focus pixels whose luma (Rec. 601: 0.299 R + 0.587 G + 0.114 B, after the gamma correction) is above 'Bloom Threshold' are boosted before the blur (see 'Bloom Gain'), even those too close to the focus to be blurred. The in-focus pixels (a blur of 0) are unchanged."

#define kParamBloomThreshold "bloomThreshold"
#define kParamBloomThresholdLabel "Bloom Threshold"
#define kParamBloomThresholdHint "With Bloom, the luma above which the out-of-focus pixels are boosted."

#define kParamBloomGain "bloomGain"
#define kParamBloomGainLabel "Bloom Gain"
#define kParamBloomGainHint "With Bloom, the boost of the highlights above 'Bloom Threshold', which grows with the blur: a highlight is multiplied by 1 + (Bloom Gain - 1)*R/(Maximum Size), with R the radius of its kernel level (the largest is about Maximum Size - 0.87)."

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

// The Disc filter (see kParamFilterShapeHint): a Gaussian at Filter Shape 0, the antialiased disc
// at 1, and a blend in between.
enum ApertureEnum
{
    eApertureGaussian = 0,
    eApertureDisc,
    eApertureBlend,
    eApertureBladed,
    eApertureImage,
};

// Below this, a blurred weight (the coverage, 1 - a slice mask) is 0.
constexpr float kMinWeight = 1e-6f;

// The background hidden by a slice is filled where its blurred mask is above this fraction of
// the mask of a single pixel, 1/(kernel area) (see fillHiddenBackground())
constexpr double kFillMinPixelMask = 0.1;

// The kernel levels (see KernelLevels), with the automatic layer spacing: the blur radii up to
// kLevelMinRadius (canonical) are not blurred, and there are kLevelsPerRadius levels per unit of
// Maximum Size on each side of the focus (rounded up), at most kMaxLevels. These values match the step boundaries of the
// reference's renders with its automatic layer spacing (its default) within 3e-5 pixel, probed
// with the Disc at Maximum Size 1.3 to 160 (over the whole range of blur radii at Maximum Size
// 10, 20 and 40). With the automatic spacing off, Depth Layers sets the number of levels
// instead (kMaxLayers at most), with the same formula at Layer Curve 1.
constexpr double kLevelMinRadius = 10. / 23.;
constexpr double kLevelsPerRadius = 2.;
constexpr double kMaxLevels = 50.;
constexpr int kMaxLayers = 256;

// The cost of an FFT convolution, in direct convolution taps per pixel of the padded FFT image
// (see convolutionCost())
constexpr double kFFTCost = 100.; // measured with pocketfft on 1920x1080 frames

// The standard deviation of the Gaussian aperture of blur radius r is r/sqrt(8), and the kernel
// is truncated to |dx|, |dy| <= r.
constexpr double kGaussianSigmaPerRadius = 0.35355339059327376; // 1/sqrt(8)

// Number of pixels read on each side of a pixel to blur it with a kernel of radius radiusPixels,
// for all the apertures. Used for the render window padding, which must be the same in render()
// and getRegionsOfInterest(), and for the slice bounding boxes.
int
blurPadding(double radiusPixels)
{
    return static_cast<int>( std::ceil(radiusPixels) ) + 1;
}

// Whether the render scale is reduced (proxy). These renders, as the draft renders, use the
// Gaussian filter whatever the Filter Shape.
bool
isProxyScale(const OfxPointD& renderScale)
{
    return (renderScale.x < 1.) || (renderScale.y < 1.);
}

// The blur radii in pixels at the render scale of a canonical blur radius (see kParamSizeHint):
// the horizontal radius is the vertical one divided by the pixel aspect ratio par, so that the
// blur is a circle on the displayed image.
OfxPointD
pixelRadius(double radius,
            const OfxPointD& renderScale,
            double par)
{
    return { radius * renderScale.x / par, radius * renderScale.y };
}

// The render window padding, in pixels at the render scale, for the maximum blur radius (Maximum
// Size), on pixels of aspect ratio par. render() and getRegionsOfInterest() must use the same
// padding. Along x, it covers the radius in pixels of the Image filter too (which ignores par).
OfxPointI
renderPadding(double maxRadius,
              const OfxPointD& renderScale,
              double par)
{
    const OfxPointD radius = pixelRadius( (std::max)(0., maxRadius), renderScale, (std::min)(par, 1.) );

    return { blurPadding(radius.x), blurPadding(radius.y) };
}

// Pixel aspect ratio of a clip, falling back to 1 if the host returns an invalid value.
double
clipPAR(const Clip* clip)
{
    return Coords::parOrOne( clip ? clip->getPixelAspectRatio() : 1. );
}

// The kernel levels: the blur radii between 0 and Maximum Size go in steps, and all the pixels of
// a step (a level) get the same kernel, as in the reference's renders. With m = Maximum Size,
// r0 = kLevelMinRadius, M = m - r0, N levels on each side of the focus and the layer curve c in
// [-1, 1], the radius at the position u in [0, 1] is
//   R(u) = (1 - c)*M*u + c*(r0 + M*max(0, u - r0/M)^2)    for c >= 0,
//   R(u) = (1 + c)*M*u - c*(r0 + M*sqrt(max(0, u - r0/M))) for c < 0,
// the level of a blur radius r (clamped to m) is the number of step boundaries R(k/(N + 1/2)),
// k = 1..N, that are at most r, and the kernel of level k < N is the one of the middle of its
// step, (R(k/(N + 1/2)) + R((k + 1)/(N + 1/2)))/2, and the kernel of level N is R(1) (a fit, see
// kDiscEdgeInset). With the automatic spacing,
// N = min(ceil(kLevelsPerRadius*m), kMaxLevels) and c = 1: the step boundaries are evenly spaced
// in sqrt(r - r0), the radii up to r0 are not blurred, and level N, which is reached at m, has
// the radius r0 + (M - r0)^2/M, about m - 0.87. With c = 0, the steps are evenly spaced in r, and
// with c = -1 evenly spaced in (r - r0)^2, which concentrates them near Maximum Size. The levels
// that the reference's Layer Setup shows at curves -1 to 1 (10 layers, Maximum Size 20) are these
// radii within 0.01 pixel, and its curves above 1 (below -1) give the levels of 1 (of -1).
class KernelLevels
{
public:
    // the automatic spacing
    explicit KernelLevels(double maxRadius)
        : KernelLevels( maxRadius, static_cast<int>( (std::min)(std::ceil(kLevelsPerRadius * (std::max)(0., maxRadius)), kMaxLevels) ), 1. )
    {
    }

    // n levels on each side of the focus, with the layer curve c
    KernelLevels(double maxRadius,
                 int n,
                 double curve)
        : _n( (std::max)(1, n) )
        , _curve( (std::max)( -1., (std::min)(curve, 1.) ) ) // NaN gives -1
        , _maxRadius(maxRadius)
        , _range(maxRadius - kLevelMinRadius)
    {
        if ( !(_range > 0.) ) {
            return;
        }
        _bounds.resize(_n);
        for (int k = 1; k <= _n; ++k) {
            _bounds[k - 1] = position(k / (_n + 0.5));
        }
    }

    // the number of levels with a blur on each side of the focus (0 if every radius is level 0)
    int count() const
    {
        return (_range > 0.) ? _n : 0;
    }

    // the level of a blur radius r >= 0
    int level(double r) const
    {
        if ( !(r > 0.) || !(_range > 0.) ) {
            return 0; // also NaN
        }
        const double rc = (std::min)(r, _maxRadius);

        // the number of boundaries <= rc (they are increasing)
        return static_cast<int>( std::upper_bound(_bounds.begin(), _bounds.end(), rc) - _bounds.begin() );
    }

    // the smallest blur radius of level k in [0, count()], the lower end of its step (the Image
    // filter's legacy resize mode sizes its kernel with it, as the reference does)
    double lowerRadius(int k) const
    {
        if ( (k < 0) || !(_range > 0.) ) {
            return 0.;
        }

        return position( (std::min)(k, _n) / (_n + 0.5) );
    }

    // the blur radius of the kernel of level k in [0, count()]
    double radius(int k) const
    {
        if ( (k < 0) || !(_range > 0.) ) {
            return 0.;
        }
        if (k >= _n) {
            return position(1.);
        }

        return 0.5 * ( position( k / (_n + 0.5) ) + position( (k + 1) / (_n + 0.5) ) );
    }

private:
    // R(u), see above
    double position(double u) const
    {
        const double s = (std::max)(0., u - kLevelMinRadius / _range);
        if (_curve < 0.) {
            return (1. + _curve) * _range * u - _curve * ( kLevelMinRadius + _range * std::sqrt(s) );
        }

        return (1. - _curve) * _range * u + _curve * (kLevelMinRadius + _range * s * s);
    }

    int _n; // N
    double _curve; // c
    double _maxRadius; // m
    double _range; // M
    std::vector<double> _bounds; // R(k/(N + 1/2)), k = 1..N
};

// The slice coordinate of a pixel (see sliceWeight()), as a function of its Depth value v: the
// kernel level of its blur radius (see KernelLevels; slice k has the kernel of level |k|), negative
// behind the focus, positive in front of it. It is 0 for the pixels in focus (a blur of 0), and
// +-0.5 for the other pixels of level 0 (see isInFocus()): the slice of a pixel is the integer part
// of its coordinate (see sliceOf()).
// Each Math (see kParamMathHint) is a depth map (Depth, -Depth), a disparity map (the Far maths)
// or a direct blur (Direct, -Direct). The negated maths are the map of a transformed value w of v,
// with the focus |C| (the value of |Z| in focus); Far = 1 and Far = -1 are the disparity maps
// w = 1 - v (focus 1 - C) and w = 1 + v (focus 1 - |C|). In front of the focus plane is always
// nearer, as the hints say. (The reference's -Depth, Far = 1, Far = -0 and Far = -1 put the
// farther pixels in front, and its -Depth gives the wrong blur for C > 0: these defects are not
// copied, see tests/nuke.)
// For depth and disparity maps, the blur radius is Size*max(0, |s| - dof/2), with the signed
// normalized defocus s = focus/w - 1 (depth) or w/focus - 1 (disparity): the depth of field is
// a dead zone, which never adds blur, and Size is the blur at infinity with no depth of field,
// whatever the focus. The ratio focus/w (w/focus) is 0 when it is not positive or is NaN: a depth
// <= 0, a disparity <= 0, and NaN values are at infinity. So with a focus of 0, a depth map is
// blurred by Size everywhere, and a disparity map by Maximum Size (the ratio is infinite), except
// at a disparity of 0 (0/0: Size).
// For Direct, the blur is Size*max(0, |v - C| - dof/2), larger values farther (-Direct: nearer).
// A NaN value is then in focus.
class BlurModel
{
public:
    BlurModel(MathEnum math,
              double focus,
              double depthOfFocus,
              double radius,
              KernelLevels levels)
        : _kind(eKindDirect)
        , _scale(1.)
        , _offset(0.)
        , _focus(focus)
        , _halfDoF(depthOfFocus / 2)
        , _radius(radius)
        , _levels( std::move(levels) )
    {
        switch (math) {
        case eMathDirect:
            _scale = -1.; // s = C - v: larger values are farther
            _offset = focus;
            break;
        case eMathNegDirect:
            _offset = -focus; // s = v - C
            break;
        case eMathDepth:
            _kind = eKindDepth;
            break;
        case eMathDepthNeg:
            _kind = eKindDepth;
            _scale = -1.;
            _focus = std::abs(focus);
            break;
        case eMathFar0:
            _kind = eKindDisparity;
            break;
        case eMathFar1:
            _kind = eKindDisparity;
            _scale = -1.;
            _offset = 1.;
            _focus = 1. - focus;
            break;
        case eMathFarNeg0:
            _kind = eKindDisparity;
            _scale = -1.;
            _focus = std::abs(focus);
            break;
        case eMathFarNeg1:
            _kind = eKindDisparity;
            _offset = 1.;
            _focus = 1. - std::abs(focus);
            break;
        }
    }

    float sliceCoordinate(double v) const
    {
        const double blur = blurRadius(v);
        if ( std::isnan(blur) || (blur == 0.) ) {
            return 0.f; // in focus
        }
        // level 0, but out of focus (see isInFocus())
        const float k = (std::max)( 0.5f, static_cast<float>( _levels.level( std::abs(blur) ) ) );

        return (blur < 0.) ? -k : k;
    }

    // the signed blur radius of a Depth value v: positive in front of the focus plane, negative
    // behind it, 0 (or NaN) in focus
    double blurRadius(double v) const
    {
        const double w = _scale * v + _offset;
        double s = w; // the signed defocus, before the depth of field
        if (_kind != eKindDirect) {
            const double ratio = (_kind == eKindDepth) ? ( (w > 0.) ? _focus / w : 0. ) : w / _focus;
            s = ( (ratio > 0.) ? ratio : 0. ) - 1.; // NaN or <= 0: at infinity
        }
        const double d = (std::max)(0., std::abs(s) - _halfDoF);

        return _radius * ( (s < 0.) ? -d : d );
    }

    const KernelLevels& levels() const { return _levels; }

private:
    enum KindEnum
    {
        eKindDirect, // s = w
        eKindDepth, // s = focus/w - 1
        eKindDisparity, // s = w/focus - 1
    };

    KindEnum _kind;
    double _scale; // w = scale*v + offset
    double _offset;
    double _focus;
    double _halfDoF;
    double _radius;
    KernelLevels _levels;
};

// Whether a pixel with the slice coordinate q is in focus (its blur is 0, see BlurModel). These
// pixels never get the level-0 kernel; Blur Inside blurs them, and also the other pixels of an
// unblurred level 0 (see blurAndMergeSlice()).
bool
isInFocus(float q)
{
    return q == 0.f;
}

// The slice of a pixel with the slice coordinate q (see BlurModel): its kernel level, signed.
int
sliceOf(float q)
{
    return static_cast<int>(q); // rounded toward 0
}

// The weight in slice k of a pixel with the slice coordinate q: a pixel is in one slice.
float
sliceWeight(float q,
            int k)
{
    return (sliceOf(q) == k) ? 1.f : 0.f;
}

// The weight of a pixel with the slice coordinate q in the estimate of the background hidden by
// slice k (k > 0): 1 if the pixel is behind slice k and not blurrier than it, else 0. The
// blurrier pixels are left out, since the estimate is blurred with the kernel of slice k: they
// would show as sharp texture around a blurred foreground. Their part of the hidden background
// is left to the final normalization by the coverage, as without the fill.
float
behindWeight(float q,
             int k)
{
    const int j = sliceOf(q);

    return ( (j < k) && (std::abs(j) <= k) ) ? 1.f : 0.f;
}

// Set the channels [first, first + nComps] of layer (which covers crop) to the premultiplied
// image img times the weight of each pixel, weight(q) (q is the slice coordinate of the pixel),
// followed by the weight itself.
template <class WeightFunction>
void
setWeightedImage(CImg<cimgpix_t>& layer,
                 int first,
                 const CImg<cimgpix_t>& img,
                 const CImg<float>& sliceCoord,
                 const OfxRectI& crop,
                 WeightFunction weight)
{
    const int nComps = img.spectrum();

    cimg_forXY(layer, x, y) {
        const float w = weight( sliceCoord(crop.x1 + x, crop.y1 + y) );
        if (w > 0.f) {
            for (int c = 0; c < nComps; ++c) {
                layer(x, y, 0, first + c) = w * img(crop.x1 + x, crop.y1 + y, 0, c);
            }
            layer(x, y, 0, first + nComps) = w;
        }
    }
}

// The 1D Gaussian kernel of standard deviation sigma, truncated to |x| <= half, normalized.
CImg<cimgpix_t>
truncatedGaussianKernel(double sigma,
                        int half)
{
    CImg<cimgpix_t> k(2 * half + 1, 1, 1, 1, 0.f);
    cimg_forX(k, x) {
        const double d = x - half;
        k(x) = static_cast<cimgpix_t>( std::exp( -d * d / (2 * sigma * sigma) ) );
    }
    k /= static_cast<cimgpix_t>( k.sum() );

    return k;
}

// The costs, in direct convolution taps, of convolving img by a kernel directly, at directTaps
// taps per pixel, and with the FFT of the image zero-padded to (at least) paddedW x paddedH
// pixels, at kFFTCost taps per pixel of the FFT image (see cimgFFTSize()).
struct ConvolutionCost
{
    double direct;
    double fft;
};

ConvolutionCost
convolutionCost(const CImg<cimgpix_t>& img,
                double directTaps,
                int paddedW,
                int paddedH)
{
    const double fftArea = static_cast<double>( cimgFFTSize( static_cast<unsigned int>(paddedW) ) ) *
                           cimgFFTSize( static_cast<unsigned int>(paddedH) );

    return { directTaps * img.width() * img.height(), kFFTCost * fftArea };
}

// In-place convolution of all channels of img by the centered kernel k times scale, with the FFT.
void
convolveAllChannelsFFT(CImg<cimgpix_t>& img,
                       const CImg<cimgpix_t>& k,
                       double scale,
                       const ImageEffect& effect)
{
    std::vector<int> chans( img.spectrum() );
    for (int c = 0; c < img.spectrum(); ++c) {
        chans[c] = c;
    }
    cimgConvolveFFT( img, chans, k, scale, -(k.width() / 2), -(k.height() / 2), effect );
}

// In-place separable Gaussian blur of all channels of img, of standard deviations (sigmaX,
// sigmaY), truncated to |dx| <= halfX and |dy| <= halfY, with zero boundary conditions (as the
// other apertures). Large kernels use the FFT, whose cost does not depend on the kernel size,
// with the same (separable) kernel; small ones a direct convolution along each axis.
void
truncatedGaussianBlur(CImg<cimgpix_t>& img,
                      double sigmaX,
                      double sigmaY,
                      int halfX,
                      int halfY,
                      const ImageEffect& effect)
{
    const bool blurX = (halfX > 0) && (sigmaX > 0.);
    const bool blurY = (halfY > 0) && (sigmaY > 0.);
    if (!blurX && !blurY) {
        return;
    }
    const CImg<cimgpix_t> kx = blurX ? truncatedGaussianKernel(sigmaX, halfX) : CImg<cimgpix_t>(1, 1, 1, 1, 1.f);
    const CImg<cimgpix_t> ky = blurY ? truncatedGaussianKernel(sigmaY, halfY).get_transpose() : CImg<cimgpix_t>(1, 1, 1, 1, 1.f);
    // the direct convolution costs one tap per pixel and kernel pixel along each axis
    const ConvolutionCost cost = convolutionCost( img, kx.width() + ky.height(),
                                                  img.width() + kx.width() - 1, img.height() + ky.height() - 1 );
    if (cost.direct > cost.fft) {
        CImg<cimgpix_t> k( kx.width(), ky.height() );
        cimg_forXY(k, x, y) {
            k(x, y) = kx(x) * ky(0, y);
        }
        convolveAllChannelsFFT(img, k, 1., effect);

        return;
    }
    for (int c = 0; c < img.spectrum() && !effect.abort(); ++c) {
        CImg<cimgpix_t> channel = img.get_shared_channel(c);
        if (blurX) {
            channel.convolve(kx, 0);
        }
        if (blurY) {
            channel.convolve(ky, 0);
        }
    }
}

// In-place Gaussian blur of all channels of img for the blur radii (rx, ry) (see
// kGaussianSigmaPerRadius).
void
gaussianBlur(CImg<cimgpix_t>& img,
             double rx,
             double ry,
             const ImageEffect& effect)
{
    truncatedGaussianBlur( img, rx * kGaussianSigmaPerRadius, ry * kGaussianSigmaPerRadius,
                           static_cast<int>( std::floor(rx) ), static_cast<int>( std::floor(ry) ), effect );
}

// The antialiased edge of the Disc aperture: a step at kDiscEdgeInset pixel inside the blur
// radius, smoothed by a Gaussian of standard deviation kDiscEdgeSigma pixel (see discWeight()).
// The values are a fit, with the kernel of each level at the middle of its step (see
// KernelLevels): the disc matches the reference's renders of an impulse and a ramp at Sizes 20,
// 10 and 8 and Maximum Size 40, and of an impulse at Maximum Size 10 (tests/nuke), within 9e-4.
// A single fit for all radii: the difference on an impulse grows as the kernel radius shrinks,
// 1.4e-4 at a radius of 9.9, 8.9e-4 at 3.9, 1.0e-3 at 3.5 and 2.3e-3 at 2.9. The Gaussian
// aperture, with the same levels, differs from the reference's by up to 1.6e-3 at a radius of 4,
// and by at most 3.4e-4 from a radius of 8 on.
constexpr double kDiscEdgeInset = 0.57;
constexpr double kDiscEdgeSigma = 0.23;

// The pixels farther than this from the edge of the disc, in pixels, have a weight below 1e-6:
// they are left out of the kernel.
constexpr double kDiscEdgeSupport = 1.1;

// The weight of the kernel pixel (dx, dy) of the Disc aperture whose edge is the ellipse of radii
// ex, ey (in pixels): the step at the ellipse, smoothed by a Gaussian of standard deviation
// kDiscEdgeSigma across it, 0.5*erfc((d - ey)/(sigma*sqrt(2))), with d the distance to the center
// of the pixel center in the metric where the ellipse is the circle of radius ey.
double
discWeight(int dx,
           int dy,
           double ex,
           double ey)
{
    const double d = std::hypot(dx * ey / ex, static_cast<double>(dy));

    return 0.5 * std::erfc( (d - ey) / (kDiscEdgeSigma * std::sqrt(2.)) );
}

// Below this, the difference between the weights of two kernel pixels is a rounding error.
constexpr double kWeightEpsilon = 1e-9;

// In-place disc blur of all channels of a planar image, by the disc whose antialiased edge is the
// ellipse of radii ex, ey (in pixels): each kernel pixel has the weight discWeight(), normalized.
// Pixels outside of the image are zero, as with the other apertures (see render()).
// Each kernel row is symmetric and its weights decrease away from its center, so it is a sum of
// nested centered boxes: a box of half-width j with the weight w(j) - w(j + 1). A box costs one
// prefix-sum difference, and the inside of the ellipse is a single box per row, so a pixel costs
// about one lookup per row and per edge pixel of the ellipse: O(width*height*(ex + ey)) per
// channel. Large discs use the FFT of the same kernel, whose cost does not depend on its size.
void
discBlur(CImg<cimgpix_t>& img,
         double ex,
         double ey,
         const ImageEffect& effect)
{
    const int W = img.width();
    const int H = img.height();
    if ( (W <= 0) || (H <= 0) || !(ex > 0.) || !(ey > 0.) ) {
        return;
    }
    // the kernel rows |dy| <= Ry and columns |dx| <= Rx: the pixels within kDiscEdgeSupport of
    // the ellipse (along each axis)
    const int Ry = static_cast<int>( std::floor(ey + kDiscEdgeSupport) );
    const int Rx = static_cast<int>( std::floor( ex * (ey + kDiscEdgeSupport) / ey ) );
    struct Box { int half; double weight; }; // the pixels |dx| <= half, with this weight
    std::vector<std::vector<Box> > rows(2 * Ry + 1);
    CImg<double> half(Rx + 1, 2 * Ry + 1); // the weights of the pixels dx >= 0, computed once
    double total = 0.; // sum of the kernel weights
    for (int dy = -Ry; dy <= Ry; ++dy) {
        std::vector<Box>& boxes = rows[dy + Ry];
        double next = 0.; // the weight of pixel j + 1: the sum of the boxes so far
        for (int j = Rx; j >= 0; --j) {
            const double w = discWeight(j, dy, ex, ey);
            half(j, dy + Ry) = w;
            total += (j == 0) ? w : 2 * w;
            // the pixels well inside the ellipse have the weight 1 up to rounding errors: one box
            if (w - next > kWeightEpsilon) {
                boxes.push_back( {j, w - next} );
                next = w;
            }
        }
    }
    if ( !(total > 0.) ) {
        return;
    }
    const double norm = 1. / total;
    // the direct convolution costs about one tap per box and pixel, the FFT the same whatever
    // the kernel size: use the FFT of the same kernel for large discs
    double boxes = 0.;
    for (const std::vector<Box>& r : rows) {
        boxes += r.size();
    }
    const ConvolutionCost cost = convolutionCost(img, boxes, W + 2 * Rx, H + 2 * Ry);
    if (cost.direct > cost.fft) {
        CImg<cimgpix_t> k(2 * Rx + 1, 2 * Ry + 1);
        cimg_forXY(k, x, y) {
            k(x, y) = static_cast<cimgpix_t>( half(std::abs(x - Rx), y) );
        }
        convolveAllChannelsFFT(img, k, norm, effect);

        return;
    }
    CImg<double> prefix(W + 1, H);
    CImg<cimgpix_t> res(W, H);
    for (int c = 0; c < img.spectrum(); ++c) {
        if ( effect.abort() ) {
            return;
        }
        cimg_forY(img, y) {
            double sum = 0.;
            prefix(0, y) = 0.;
            for (int x = 0; x < W; ++x) {
                sum += img(x, y, 0, c);
                prefix(x + 1, y) = sum;
            }
        }
        cimg_forXY(res, x, y) {
            double sum = 0.;
            for (int dy = -Ry; dy <= Ry; ++dy) {
                const int yy = y + dy;
                if ( (yy < 0) || (yy >= H) ) {
                    continue;
                }
                for (const Box& b : rows[dy + Ry]) {
                    sum += b.weight * ( prefix( (std::min)(x + b.half + 1, W), yy ) - prefix( (std::max)(x - b.half, 0), yy ) );
                }
            }
            res(x, y) = static_cast<cimgpix_t>(sum * norm);
        }
        img.get_shared_channel(c) = res;
    }
} // discBlur

// In-place blur of all channels of img by the centered kernel k (of odd sizes), normalized. Pixels
// outside of the image are zero.
void
kernelBlur(CImg<cimgpix_t>& img,
           const CImg<cimgpix_t>& k,
           const ImageEffect& effect)
{
    const double sum = k.sum();
    if ( !(sum > 0.) ) {
        return;
    }
    // the direct convolution costs one tap per pixel and kernel pixel
    const ConvolutionCost cost = convolutionCost( img, static_cast<double>( k.size() ),
                                                  img.width() + k.width() - 1, img.height() + k.height() - 1 );
    if (cost.direct < cost.fft) {
        const CImg<cimgpix_t> kn = k / static_cast<cimgpix_t>(sum);
        for (int c = 0; c < img.spectrum() && !effect.abort(); ++c) {
            img.get_shared_channel(c).convolve(kn, 0); // zero boundary conditions, centered kernel
        }

        return;
    }
    convolveAllChannelsFFT(img, k, 1. / sum, effect);
}

// The Image filter (see kParamBokehFilterOptionImage): the kernel images (the Filter channel, and with
// Use Input Channels one per Source channel), within the filter bounds, and how they are resized.
struct ImageFilter
{
    std::vector<CImg<cimgpix_t> > kernels; // [0]: the Filter Channel; then the kernel of each Source channel, if any
    int nComps = 0; // the number of Source channels (the layer channels, see LayerChannels)
    bool perChannel = false; // Use Input Channels: the color channel c of a layer uses kernels[1 + c]
    bool legacy = false;
    FilterEnum filter = eFilterCubic;
    bool clamp = false;

    bool empty() const { return kernels.empty() || kernels[0].is_empty(); }
};

// The resampling weights from the n pixels of a Filter image to the 2h + 1 kernel pixels at the
// offsets -h..h from the kernel center (rows: kernel pixels, columns: Filter pixels), for the scale
// s (kernel pixels per Filter pixel): the Filter's center is the kernel center (the center of
// the pixel at offset 0). With area, each
// kernel pixel is the average of the Filter over its footprint; otherwise the filter samples it
// at the footprint's center, widened by 1/s when s < 1 (impulse: the nearest Filter pixel).
CImg<double>
resampleWeights(int n,
                int h,
                double s,
                bool area,
                FilterEnum filter)
{
    CImg<double> w(n, 2 * h + 1, 1, 1, 0.);
    const double widen = (std::max)(1., 1. / s);
    const double radius = ofxsFilterRadius(filter) * widen;
    for (int o = -h; o <= h; ++o) {
        const double u = 0.5 * n + o / s; // in Filter pixels, the pixel i spanning [i, i + 1]
        double* row = w.data(0, o + h);
        if (area) {
            const double u1 = u - 0.5 / s;
            const double u2 = u + 0.5 / s;
            for (int i = (std::max)( 0, static_cast<int>( std::floor(u1) ) ); i < n && i < u2; ++i) {
                row[i] = (std::max)( 0., (std::min)(u2, i + 1.) - (std::max)(u1, static_cast<double>(i)) );
            }
        } else if (filter == eFilterImpulse) {
            const int i = static_cast<int>( std::floor(u) );
            if ( (i >= 0) && (i < n) ) {
                row[i] = 1.;
            }
        } else {
            const int i1 = (std::max)( 0, static_cast<int>( std::floor(u - radius) ) );
            const int i2 = (std::min)( n - 1, static_cast<int>( std::ceil(u + radius) ) );
            for (int i = i1; i <= i2; ++i) {
                row[i] = ofxsFilterKernel( filter, (i + 0.5 - u) / widen ) / widen;
            }
        }
    }

    return w;
}

// The [first, last + 1) span of the non-zero weights of each row of w (see resampleWeights()).
std::vector<std::pair<int, int> >
weightSpans(const CImg<double>& w)
{
    std::vector<std::pair<int, int> > spans( w.height(), std::make_pair(0, 0) );
    cimg_forY(w, y) {
        int i1 = 0;
        while ( (i1 < w.width()) && (w(i1, y) == 0.) ) {
            ++i1;
        }
        int i2 = w.width();
        while ( (i2 > i1) && (w(i2 - 1, y) == 0.) ) {
            --i2;
        }
        spans[y] = std::make_pair(i1, i2);
    }

    return spans;
}

// The size of the kernel of a Filter dimension of n pixels, for the blur radius r in pixels along
// it, when the larger Filter dimension has m pixels (without Legacy Resize Mode): the larger
// dimension is 2*floor(r) pixels, and the other one in proportion, rounded to an even number. As
// the reference's renders (an even number of pixels).
int
imageKernelSize(int n,
                int m,
                double r)
{
    return 2 * static_cast<int>( std::floor(std::floor(r) * n / m + 0.5) );
}

// The kernel of the Filter image k for the blur radii (rx, ry) in pixels (see
// kParamLegacyResizeModeHint). In legacy mode, the kernel is (2*ceil(rx') + 1) x (2*ceil(ry') + 1)
// pixels, (rx', ry') the radii of k's two dimensions (its larger one has the blur radius), and k
// fills it, resampled by area. Otherwise the kernel has imageKernelSize() pixels, the centers of
// the first and last pixels of k are those of the kernel, and k is resampled with the filter.
// The reference's non-legacy kernels have the same size and, having an even number of pixels, are
// off by half a pixel to the bottom left of the blurred pixel (a reference defect): they are
// centered here, so these kernels are the reference's shifted by half a pixel. In legacy mode,
// (rx, ry) are the smallest radii of the level (see KernelLevels::lowerRadius()), which give the
// reference's kernel sizes.
CImg<cimgpix_t>
resizeImageKernel(const CImg<cimgpix_t>& k,
                  double rx,
                  double ry,
                  const ImageFilter& f)
{
    const int kw = k.width();
    const int kh = k.height();
    const double m = (std::max)(kw, kh);
    // the radii of the two dimensions of k, in kernel pixels
    int hx, hy;
    double sx, sy;
    if (f.legacy) {
        const double ax = rx * kw / m;
        const double ay = ry * kh / m;
        hx = static_cast<int>( std::ceil(ax) );
        hy = static_cast<int>( std::ceil(ay) );
        sx = (2 * hx + 1) / static_cast<double>(kw);
        sy = (2 * hy + 1) / static_cast<double>(kh);
    } else {
        const int nx = imageKernelSize(kw, static_cast<int>(m), rx);
        const int ny = imageKernelSize(kh, static_cast<int>(m), ry);
        if ( (nx < 2) && (ny < 2) ) {
            return CImg<cimgpix_t>(1, 1, 1, 1, 1); // less than a pixel: no blur
        }
        // the first and last pixel centers of k on those of the kernel
        sx = ( (nx >= 2) && (kw >= 2) ) ? (nx - 1.) / (kw - 1.) : 1. / kw;
        sy = ( (ny >= 2) && (kh >= 2) ) ? (ny - 1.) / (kh - 1.) : 1. / kh;
        // up to the reach of the filter, but within the blur padding (see blurPadding())
        const double reach = ofxsFilterRadius(f.filter);
        hx = (std::min)( static_cast<int>( std::ceil( (std::max)(0, nx - 1) / 2. + reach * (std::max)(1., sx) ) ), blurPadding(rx) );
        hy = (std::min)( static_cast<int>( std::ceil( (std::max)(0, ny - 1) / 2. + reach * (std::max)(1., sy) ) ), blurPadding(ry) );
    }
    if ( !(sx > 0.) || !(sy > 0.) ) {
        return CImg<cimgpix_t>();
    }
    const CImg<double> wx = resampleWeights(kw, hx, sx, f.legacy, f.filter);
    const CImg<double> wy = resampleWeights(kh, hy, sy, f.legacy, f.filter);
    // out = wy * k * wx^T, in two passes, over the few non-zero weights of each row
    const std::vector<std::pair<int, int> > spanY = weightSpans(wy);
    const std::vector<std::pair<int, int> > spanX = weightSpans(wx);
    CImg<double> tmp(kw, 2 * hy + 1, 1, 1, 0.);
    cimg_forXY(tmp, x, y) {
        double v = 0.;
        for (int j = spanY[y].first; j < spanY[y].second; ++j) {
            v += wy(j, y) * k(x, j);
        }
        tmp(x, y) = v;
    }
    CImg<cimgpix_t> out(2 * hx + 1, 2 * hy + 1, 1, 1, 0);
    cimg_forXY(out, x, y) {
        double v = 0.;
        for (int i = spanX[x].first; i < spanX[x].second; ++i) {
            v += wx(i, x) * tmp(i, y);
        }
        out(x, y) = static_cast<cimgpix_t>( (f.clamp && !f.legacy) ? (std::max)(0., v) : v );
    }

    return out;
}

// In-place blur of all channels of a planar image of LayerChannels layout by the Image filter, with
// the blur radii (rx, ry) in pixels. Pixels outside of the image are zero.
void
imageBlur(CImg<cimgpix_t>& img,
          const ImageFilter& f,
          double rx,
          double ry,
          const ImageEffect& effect)
{
    if ( f.empty() || !(rx > 0.) || !(ry > 0.) ) {
        return;
    }
    const CImg<cimgpix_t> k0 = resizeImageKernel(f.kernels[0], rx, ry, f);
    if ( !f.perChannel || (f.nComps <= 0) ) {
        kernelBlur(img, k0, effect);

        return;
    }
    std::vector<CImg<cimgpix_t> > kc;
    for (int c = 0; c < f.nComps; ++c) {
        kc.push_back( resizeImageKernel(f.kernels[1 + c], rx, ry, f) );
    }
    for (int c = 0; c < img.spectrum() && !effect.abort(); ++c) {
        const int comp = c % (f.nComps + 1); // nComps is the mask (see LayerChannels)
        CImg<cimgpix_t> channel = img.get_shared_channel(c);
        kernelBlur(channel, (comp < f.nComps) ? kc[comp] : k0, effect);
    }
} // imageBlur

// The weight of the Disc filter of Filter Shape shape in (0, 1) at the normalized distance d from
// its center (d = 1 at the blur radius, see kParamFilterShapeHint): 1 up to shape, then the
// Gaussian exp(-4*t^2) of the distance t = (d - shape)/(1 - shape) beyond it, which is the
// Gaussian aperture at shape 0 (standard deviation radius/sqrt(8)). The reference's filter shape
// setup matches this profile within 0.005 at Filter Shape 0.5.
double
blendWeight(double d,
            double shape)
{
    const double t = (d - shape) / (1. - shape);

    return (t > 0.) ? std::exp(-4. * t * t) : 1.;
}

// In-place blur of all channels of img by the Disc filter of Filter Shape shape in (0, 1), with
// the blur radii (rx, ry) in pixels, truncated to |dx| <= rx and |dy| <= ry as the Gaussian.
void
blendBlur(CImg<cimgpix_t>& img,
          double rx,
          double ry,
          double shape,
          const ImageEffect& effect)
{
    const int hx = static_cast<int>( std::floor(rx) );
    const int hy = static_cast<int>( std::floor(ry) );
    if ( (hx <= 0) && (hy <= 0) ) {
        return;
    }
    CImg<cimgpix_t> k(2 * hx + 1, 2 * hy + 1);
    cimg_forXY(k, x, y) {
        const double dx = (hx > 0) ? (x - hx) / rx : 0.;
        const double dy = (hy > 0) ? (y - hy) / ry : 0.;
        k(x, y) = static_cast<cimgpix_t>( blendWeight(std::hypot(dx, dy), shape) );
    }
    kernelBlur(img, k, effect);
}

// The Bladed filter (see kParamBokehFilterOptionBladed), in coordinates where the radius of its
// corners is 1: n corners on the unit circle, the first one at the angle Rotation; each side is
// (1 - Roundness)*(the straight side) + Roundness*(the arc of the unit circle between its ends),
// both parametrized evenly between the corners. Along each ray from the center, at the fraction p
// of the distance to the edge, the filter is Inner Brightness up to the smaller of Inner Size and
// Inner Feather, 1 beyond the larger one, and linear in between; with Catadioptric, it is 0
// within Catadioptric Size of the center. These fit the reference's filter shape setup and its
// renders of an impulse within about 0.5 pixel for Roundness from -0.5 to 1 (up to 2.5 pixels
// at Roundness -1, where the sides are the most concave).
class BladedFilter
{
public:
    BladedFilter(int blades,
                 double roundness,
                 double rotationDegrees,
                 double innerSize,
                 double innerFeather,
                 double innerBrightness,
                 bool catadioptric,
                 double catadioptricSize)
        : _blades( (std::max)(2, blades) )
        , _rotation(rotationDegrees * OFXS_PI / 180.)
        , _rampStart( (std::min)(innerSize, innerFeather) )
        , _rampEnd( (std::max)(innerSize, innerFeather) )
        , _innerBrightness(innerBrightness)
        , _hole(catadioptric ? catadioptricSize : 0.)
    {
        if ( !(std::isfinite(_rotation)) ) {
            _rotation = 0.;
        }
        double rho = std::isfinite(roundness) ? (std::max)( -1., (std::min)(roundness, 1.) ) : 0.;
        if (_blades == 2) {
            // the two sides bound the same lens whichever way they curve
            rho = std::abs(rho);
        } else {
            // the sides curve inwards at most until they leave the corners along the radius, so
            // that the edge stays star-shaped (this limits Roundness to -0.705 at 3 blades)
            const double side = 2. * OFXS_PI / _blades;
            rho = (std::max)( rho, -std::sin(side) / ( side - std::sin(side) ) );
        }
        setSides(rho);
    }

    // The kernel of (2*hx + 1) x (2*hy + 1) pixels, with the radii of the corners (rx, ry) in
    // pixels along x and y: each pixel is the average of the filter over its area (the pixels near
    // the edges are supersampled). A filter with no area (2 blades of Roundness 0, or a hole that
    // covers it) keeps some area: a lens of half-width half a pixel (a line up to one pixel thick),
    // or the tips of its corners, half a pixel deep.
    CImg<cimgpix_t> kernel(int hx,
                           int hy,
                           double rx,
                           double ry) const
    {
        CImg<cimgpix_t> k(2 * hx + 1, 2 * hy + 1, 1, 1, 0);
        if ( !(rx > 0.) || !(ry > 0.) ) {
            return k;
        }
        const double onePixel = 1. / (std::min)(rx, ry); // about one pixel, in filter units
        if ( (_blades == 2) && (_roundness < 0.5 * onePixel) ) {
            // the half width of the lens is its roundness
            BladedFilter thick(*this);
            thick.setSides(0.5 * onePixel);

            return thick.kernel(hx, hy, rx, ry);
        }
        const double hole = (std::min)(_hole, _maxEdge - 0.5 * onePixel);
        // the step at the inner polygon, if its feather is shorter than a pixel
        const bool innerStep = (_innerBrightness != 1.) && (_rampEnd - _rampStart < onePixel);
        cimg_forXY(k, x, y) {
            const double u = (x - hx) / rx;
            const double v = (y - hy) / ry;
            const double r = std::hypot(u, v);
            const double edge = edgeRadius( std::atan2(v, u) );
            const bool smooth = (std::abs(r - edge) > onePixel) && ( (hole <= 0.) || (std::abs(r - hole) > onePixel) ) &&
                                ( !innerStep || (std::abs(r - _rampStart * edge) > onePixel) );
            if (smooth) {
                k(x, y) = static_cast<cimgpix_t>( value(u, v, hole) );
                continue;
            }
            double sum = 0.;
            for (int j = 0; j < kSuperSampling; ++j) {
                for (int i = 0; i < kSuperSampling; ++i) {
                    sum += value( (x - hx + (i + 0.5) / kSuperSampling - 0.5) / rx,
                                  (y - hy + (j + 0.5) / kSuperSampling - 0.5) / ry, hole );
                }
            }
            k(x, y) = static_cast<cimgpix_t>( sum / (kSuperSampling * kSuperSampling) );
        }

        return k;
    }

private:
    // Tabulate the edge radius as a function of the angle within a side, of roundness rho: each
    // side is (1 - rho)*(the straight side) + rho*(the arc between its ends).
    void setSides(double rho)
    {
        _roundness = rho;
        const double side = 2. * OFXS_PI / _blades;
        _angles.resize(kSideSamples + 1);
        _radii.resize(kSideSamples + 1);
        for (int i = 0; i <= kSideSamples; ++i) {
            const double t = static_cast<double>(i) / kSideSamples;
            const double x = (1. - rho) * ( 1. + t * (std::cos(side) - 1.) ) + rho * std::cos(t * side);
            const double y = (1. - rho) * t * std::sin(side) + rho * std::sin(t * side);
            _angles[i] = std::atan2(y, x);
            _radii[i] = std::hypot(x, y);
        }
        // edgeRadius() searches the angles
        assert( std::is_sorted( _angles.begin(), _angles.end() ) );
        _maxEdge = *std::max_element( _radii.begin(), _radii.end() );
    }

    // the filter at (x, y), in units of the radius of the corners, before antialiasing, with a
    // hole of that radius
    double value(double x,
                 double y,
                 double hole) const
    {
        const double r = std::hypot(x, y);
        if (r < hole) {
            return 0.;
        }
        const double edge = edgeRadius( std::atan2(y, x) );
        if ( !(r <= edge) ) {
            return 0.;
        }
        const double p = r / edge;
        if (p <= _rampStart) {
            return _innerBrightness;
        }
        if ( (p >= _rampEnd) || !(_rampEnd > _rampStart) ) {
            return 1.;
        }

        return _innerBrightness + (1. - _innerBrightness) * (p - _rampStart) / (_rampEnd - _rampStart);
    }

    // the radius of the edge in the direction theta
    double edgeRadius(double theta) const
    {
        const double side = 2. * OFXS_PI / _blades;
        double a = std::fmod(theta - _rotation, side);
        if (a < 0.) {
            a += side;
        }
        // _angles is sorted (from 0 to side)
        const std::vector<double>::const_iterator it = std::upper_bound(_angles.begin(), _angles.end(), a);
        if ( it == _angles.begin() ) {
            return _radii.front();
        }
        if ( it == _angles.end() ) {
            return _radii.back();
        }
        const size_t i = static_cast<size_t>( it - _angles.begin() );
        const double t = (a - _angles[i - 1]) / (_angles[i] - _angles[i - 1]);

        return _radii[i - 1] + t * (_radii[i] - _radii[i - 1]);
    }

    static constexpr int kSideSamples = 1024;
    static constexpr int kSuperSampling = 8;
    int _blades;
    double _rotation; // radians
    double _rampStart;
    double _rampEnd;
    double _innerBrightness;
    double _hole; // the radius of the catadioptric hole (0 if none)
    double _roundness = 0.; // after the limits of the constructor
    double _maxEdge = 1.; // the largest edge radius
    std::vector<double> _angles; // the angle of the edge at kSideSamples + 1 even steps along a side
    std::vector<double> _radii; // the radius of the edge there
};

// In-place blur of all channels of img by the Bladed filter, with the blur radii (rx, ry) in
// pixels. The radius of its corners is r + 1 along each axis, so that its size follows the blur
// radius continuously. (The reference's corners are at ceil(r) + 1/2, so its size goes in steps of
// one pixel; r + 1 is the middle of these steps, within half a pixel of them.)
void
bladedBlur(CImg<cimgpix_t>& img,
           const BladedFilter& filter,
           double rx,
           double ry,
           const ImageEffect& effect)
{
    if ( !(rx > 0.) || !(ry > 0.) ) {
        return;
    }
    const double cx = rx + 1.;
    const double cy = ry + 1.;
    // the box of the pixels that the filter covers, even partially
    const int hx = static_cast<int>( std::ceil(cx - 0.5) );
    const int hy = static_cast<int>( std::ceil(cy - 0.5) );
    kernelBlur(img, filter.kernel(hx, hy, cx, cy), effect);
}

// The Blur Inside kernel: a separable [a, b, a] with a = 0.126653 and b = 1 - 2a, whatever the
// aperture: a variance of 2a = 0.253306 (a standard deviation of 0.5033 pixel). It matches the
// reference's renders of an in-focus impulse (0.557553, 0.094571 and 0.016041).
constexpr float kInsideSide = 0.126653f;
constexpr float kInsideCenter = 1.f - 2 * kInsideSide;

// In-place "blur inside" of all channels of img (see kInsideCenter), at the render scale: a
// Gaussian with the same standard deviation at a reduced scale.
void
insideBlur(CImg<cimgpix_t>& img,
           const OfxPointD& renderScale,
           const ImageEffect& effect)
{
    if ( isProxyScale(renderScale) ) {
        const double sigma = std::sqrt(2. * kInsideSide);
        truncatedGaussianBlur(img, sigma * renderScale.x, sigma * renderScale.y, 1, 1, effect);
        return;
    }
    const CImg<cimgpix_t> kx(3, 1, 1, 1, kInsideSide, kInsideCenter, kInsideSide);
    const CImg<cimgpix_t> ky(1, 3, 1, 1, kInsideSide, kInsideCenter, kInsideSide);
    for (int c = 0; c < img.spectrum() && !effect.abort(); ++c) {
        img.get_shared_channel(c).convolve(kx, 0).convolve(ky, 0); // zero boundary conditions
    }
}

// In-place blur of all channels of img by the aperture, with the blur radii (rx, ry) in pixels.
// The Image filter is only used by eApertureImage, the Filter Shape shape by eApertureBlend,
// and the bladed filter by eApertureBladed.
// Returns false if the effect was aborted.
bool
apertureBlur(CImg<cimgpix_t>& img,
             ApertureEnum aperture,
             const ImageFilter& image,
             double shape,
             const BladedFilter* bladed,
             double rx,
             double ry,
             const ImageEffect& effect)
{
    switch (aperture) {
    case eApertureImage:
        imageBlur(img, image, rx, ry, effect);
        break;
    case eApertureDisc: {
        // the edge is the ellipse of radii (rx, ry) shrunk by kDiscEdgeInset along its larger
        // axis (and by the same factor along the other one), so that the antialiased edge ends
        // near the blur radius
        const double e = (std::max)(rx, ry);
        if (e > kDiscEdgeInset) {
            const double f = (e - kDiscEdgeInset) / e;
            discBlur(img, rx * f, ry * f, effect);
        }
        break;
    }
    case eApertureGaussian:
        gaussianBlur(img, rx, ry, effect);
        break;
    case eApertureBlend:
        blendBlur(img, rx, ry, shape, effect);
        break;
    case eApertureBladed:
        if (bladed) {
            bladedBlur(img, *bladed, rx, ry, effect);
        }
        break;
    }

    return !effect.abort();
}

// A rectangle that bounds nothing, in a W x H image (see addPixel()).
OfxRectI
emptyRect(int W,
          int H)
{
    return {W, H, 0, 0};
}

// Grow b so that it contains the pixel (x, y).
void
addPixel(OfxRectI& b,
         int x,
         int y)
{
    b.x1 = (std::min)(b.x1, x);
    b.x2 = (std::max)(b.x2, x + 1);
    b.y1 = (std::min)(b.y1, y);
    b.y2 = (std::max)(b.y2, y + 1);
}

// The channels of a slice layer (see render()): the premultiplied slice image [0, nComps), the
// slice mask, and, with the background fill, the premultiplied background behind the slice
// [behind(), behind() + nComps) and its mask.
struct LayerChannels
{
    int nComps;

    int mask() const { return nComps; }
    int behind() const { return nComps + 1; }
    int behindMask() const { return behind() + nComps; }
    int sliceCount() const { return mask() + 1; } // without the background fill
    int fillCount() const { return behindMask() + 1; } // with the background fill
};

// Before merging the blurred slice layer over result (see mergeOver()), fill the background that
// the slice hides: where the slice covers result (its blurred mask a is above minMask), the part
// of result that is not covered yet (1 - coverage: the holes of the farther slices, behind the
// slice and the nearer ones) gets the blurred background behind the slice, normalized by its
// blurred weight (the layer channels after the slice mask, see render()). The fill is partial
// where the background around is only partly known: its fraction is the blurred background
// weight over 1 - a, the part of the kernel that is not the slice. This fraction also keeps the
// estimate bounded where its weight is small (e.g. FFT rounding).
// Without the fill, the final division by the coverage would show the slice color alone where its
// blurred mask is partial: a hard inner edge on a blurred foreground over a sharp background
// (ZDefocus.md, "Partial occlusion").
void
fillHiddenBackground(CImg<cimgpix_t>& result,
                     const CImg<cimgpix_t>& layer,
                     const OfxRectI& crop,
                     const LayerChannels& ch,
                     float minMask)
{
    cimg_forXY(layer, x, y) {
        float& coverage = result(crop.x1 + x, crop.y1 + y, 0, ch.nComps);
        if ( !(coverage < 1.f) ) {
            continue;
        }
        const float a = layer(x, y, 0, ch.mask());
        const float open = 1.f - a; // the part of the kernel that is not the slice
        const float known = layer(x, y, 0, ch.behindMask()); // the part that is background
        if ( !(a > minMask) || !(open > kMinWeight) || !(known > 0.f) ) {
            continue;
        }
        const float hidden = 1.f - coverage;
        // fraction filled: min(1, known/open); the estimate: background color / known
        const float scale = hidden / (std::max)(known, open);
        for (int c = 0; c < ch.nComps; ++c) {
            result(crop.x1 + x, crop.y1 + y, 0, c) += scale * layer(x, y, 0, ch.behind() + c);
        }
        coverage += hidden * (std::min)(1.f, known / open);
    }
}

// Merge the blurred slice layer (the premultiplied slice color and the slice mask, see render())
// over result, at the offset (crop.x1, crop.y1).
void
mergeOver(CImg<cimgpix_t>& result,
          const CImg<cimgpix_t>& layer,
          const OfxRectI& crop,
          const LayerChannels& ch)
{
    cimg_forXY(layer, x, y) {
        // clamp the mask: it may have small negative values (ringing) after the FFT
        const float a = (std::max)( 0.f, (std::min)(1.f, layer(x, y, 0, ch.mask())) );
        for (int c = 0; c < ch.nComps; ++c) {
            float& r = result(crop.x1 + x, crop.y1 + y, 0, c);
            r = layer(x, y, 0, c) + (1.f - a) * r;
        }
        float& coverage = result(crop.x1 + x, crop.y1 + y, 0, ch.nComps);
        coverage = a + (1.f - a) * coverage;
    }
}

// Whether an image with these premultiplication and components has unpremultiplied colors.
bool
isUnpremultipliedRGBA(PreMultiplicationEnum premult,
                      int nComps)
{
    return (nComps == 4) && (premult == eImageUnPreMultiplied);
}

// The pixel of the (non-empty) rectangle bounds nearest to (x, y): outside of the Source bounds,
// the edge pixels are repeated.
OfxPointI
clampToBounds(int x,
              int y,
              const OfxRectI& bounds)
{
    return { (std::max)( bounds.x1, (std::min)(x, bounds.x2 - 1) ), (std::max)( bounds.y1, (std::min)(y, bounds.y2 - 1) ) };
}

// The rectangle whose edge pixels are repeated outside of the Source: its region of definition
// (the bounds of its addressable pixels may be smaller, if the host gives less than the region of
// interest), or its bounds if the region of definition is empty.
OfxRectI
sourceEdges(const Image& src)
{
    const OfxRectI& rod = src.getRegionOfDefinition();

    return (rod.x1 < rod.x2 && rod.y1 < rod.y2) ? rod : src.getBounds();
}

// The Source image within rect, premultiplied, with the edge pixels of edges repeated outside of
// it. The pixels that the host did not give are zero.
CImg<cimgpix_t>
loadPremultiplied(const Image& src,
                  const OfxRectI& rect,
                  const OfxRectI& edges)
{
    const int nComps = src.getPixelComponentCount();
    const bool unpremultiplied = isUnpremultipliedRGBA(src.getPreMultiplication(), nComps);
    CImg<cimgpix_t> img(rect.x2 - rect.x1, rect.y2 - rect.y1, 1, nComps, 0.f);

    cimg_forXY(img, x, y) {
        const OfxPointI p = clampToBounds(rect.x1 + x, rect.y1 + y, edges);
        const float* s = static_cast<const float*>( src.getPixelAddress(p.x, p.y) );
        if (s) {
            const float a = unpremultiplied ? s[3] : 1.f;
            for (int c = 0; c < nComps; ++c) {
                img(x, y, 0, c) = (unpremultiplied && c < 3) ? s[c] * a : s[c];
            }
        }
    }

    return img;
}

// The slice coordinate (see BlurModel) of each pixel of rect, from the Depth image. Outside of
// the Source edges srcEdges (see sourceEdges()), a pixel has the depth of the Source edge pixel
// that is repeated there (see loadPremultiplied()). A pixel without depth has the value 0: at
// infinity for the depth and disparity maths, and a value of 0 for Direct and -Direct.
CImg<float>
sliceCoordinates(const Image* depth,
                 const OfxRectI& rect,
                 const OfxRectI& srcEdges,
                 CImgKernelChannelEnum depthChannel,
                 const BlurModel& blurModel)
{
    CImg<float> sliceCoord(rect.x2 - rect.x1, rect.y2 - rect.y1, 1, 1, 0.f);
    const int depthComps = depth ? depth->getPixelComponentCount() : 0;

    cimg_forXY(sliceCoord, x, y) {
        const OfxPointI p = clampToBounds(rect.x1 + x, rect.y1 + y, srcEdges);
        const float* dp = depth ? static_cast<const float*>( depth->getPixelAddress(p.x, p.y) ) : nullptr;
        sliceCoord(x, y) = blurModel.sliceCoordinate( dp ? cimgKernelValue(dp, depthComps, depthChannel) : 0. );
    }

    return sliceCoord;
}

// The bounding box of the pixels of each slice k in [-slices, slices] (at index k + slices),
// empty (x1 >= x2) if the slice has no pixels.
std::vector<OfxRectI>
sliceBoxes(const CImg<float>& sliceCoord,
           int slices)
{
    std::vector<OfxRectI> sliceBox( 2 * slices + 1, emptyRect( sliceCoord.width(), sliceCoord.height() ) );

    cimg_forXY(sliceCoord, x, y) {
        addPixel(sliceBox[sliceOf( sliceCoord(x, y) ) + slices], x, y);
    }

    return sliceBox;
}

// The exponent of the Gamma Correction (see kParamBloomGammaHint).
constexpr double kBloomGamma = 2.2;

// Whether the components of an image of nComps components include RGB.
bool
hasRGB(int nComps)
{
    return nComps >= 3;
}

// The Gamma Correction of a value v, or its inverse: v^gamma for v in (0, 1), else v.
float
gammaCorrect(float v,
             double gamma)
{
    return ( (v > 0.f) && (v < 1.f) ) ? static_cast<float>( std::pow(static_cast<double>(v), gamma) ) : v;
}

// The Gamma Correction and the Bloom of the RGB channels of the premultiplied image img, in place,
// before the blur (see kParamBloomGammaHint and kParamBloomHint). The Bloom boosts only the
// out-of-focus pixels (not isInFocus() of their slice coordinate in sliceCoord), also those of
// level 0, which are not blurred, by 1 + (gain - 1)*R/maxRadius, with R the radius of the pixel's
// kernel level in levels and maxRadius the Maximum Size, as in the reference's renders: a boost
// that grows with the blur (the last level's radius is about Maximum Size - 0.87).
void
gammaAndBloom(CImg<cimgpix_t>& img,
              const CImg<float>& sliceCoord,
              const KernelLevels& levels,
              double maxRadius,
              bool gamma,
              bool bloom,
              double threshold,
              double gain)
{
    if ( !hasRGB( img.spectrum() ) || (!gamma && !bloom) ) {
        return;
    }
    // the factor of each kernel level
    std::vector<double> factor(levels.count() + 1, 1.);
    if (maxRadius > 0.) {
        for (std::size_t k = 0; k < factor.size(); ++k) {
            factor[k] = 1. + (gain - 1.) * levels.radius( static_cast<int>(k) ) / maxRadius;
        }
    }
    cimg_forXY(img, x, y) {
        float rgb[3];
        for (int c = 0; c < 3; ++c) {
            const float v = img(x, y, 0, c);
            // the negative values have no light: 0 in the linear space
            rgb[c] = gamma ? ( (v <= 0.f) ? 0.f : gammaCorrect(v, kBloomGamma) ) : v;
        }
        // the Rec. 601 luma, as in the reference's renders
        const float q = sliceCoord(x, y);
        if ( bloom && !isInFocus(q) && (0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2] > threshold) ) {
            const std::size_t k = (std::min)( static_cast<std::size_t>( std::abs( sliceOf(q) ) ), factor.size() - 1 );
            for (int c = 0; c < 3; ++c) {
                rgb[c] = static_cast<float>(rgb[c] * factor[k]);
            }
        }
        for (int c = 0; c < 3; ++c) {
            img(x, y, 0, c) = rgb[c];
        }
    }
}

// How the output is mixed with the Source: Mix, the Mask input, and the channels to process.
struct OutputMix
{
    double mix;
    const Image* mask; // nullptr if the mask is not applied
    bool maskInvert;
    bool maskFringe;
    bool process[4]; // R, G, B, A

    // the weight of the effect at the pixel (x, y)
    float weight(int x,
                 int y) const
    {
        float m = 1.f;
        if (mask) {
            const float* p = static_cast<const float*>( mask->getPixelAddress(x, y) );
            const float v = p ? clampToFloatRange(*p) : 0.f;
            m = maskFringe ? ofxsMaskFringe(v, maskInvert) : (maskInvert ? 1.f - v : v);
        }

        return static_cast<float>(mix) * m;
    }

    // whether component c of an image of nComps components is processed
    bool processed(int c,
                   int nComps) const
    {
        return (nComps == 1) ? process[3] : process[c];
    }
};

// Mix the output pixel d (of nComps components) at (x, y) with the Source pixel s, in place.
void
mixPixel(float* d,
         const float* s,
         int x,
         int y,
         int nComps,
         const OutputMix& mix)
{
    const float alpha = mix.weight(x, y);
    for (int c = 0; c < nComps; ++c) {
        const float sv = s ? s[c] : 0.f;
        d[c] = mix.processed(c, nComps) ? ofxsMixValue(d[c], sv, alpha) : sv;
    }
}

// Write the merged result (which covers procRect, see render()), divided by its coverage, with
// the inverse of the Gamma Correction, and unpremultiplied if the Source is (srcPremult), to dst
// within outRect, mixed with the Source src. An unpremultiplied pixel whose alpha is below
// kMinWeight has no colour.
void
writeOutput(const CImg<cimgpix_t>& result,
            const OfxRectI& procRect,
            const OfxRectI& outRect,
            PreMultiplicationEnum srcPremult,
            bool gamma,
            const Image& src,
            const OutputMix& mix,
            Image& dst)
{
    const int nComps = result.spectrum() - 1;
    const bool unpremultiplied = isUnpremultipliedRGBA(srcPremult, nComps);
    const bool ungamma = gamma && hasRGB(nComps);

    for (int y = outRect.y1; y < outRect.y2; ++y) {
        float* d = static_cast<float*>( dst.getPixelAddress(outRect.x1, y) );
        if (!d) {
            continue;
        }
        for (int x = outRect.x1; x < outRect.x2; ++x, d += nComps) {
            const int ix = x - procRect.x1;
            const int iy = y - procRect.y1;
            const float coverage = result(ix, iy, 0, nComps);
            const float norm = (coverage > kMinWeight) ? (1.f / coverage) : 0.f;
            for (int c = 0; c < nComps; ++c) {
                d[c] = result(ix, iy, 0, c) * norm;
            }
            if (ungamma) {
                for (int c = 0; c < 3; ++c) {
                    d[c] = gammaCorrect(d[c], 1. / kBloomGamma);
                }
            }
            if (unpremultiplied) {
                // below kMinWeight, the alpha cannot be told from the FFT's round-off (which
                // scales with the image values), and neither can the colours: dividing them would
                // give arbitrary colours, so they are set to 0 (also for a real alpha below it, as
                // a very bright pixel blurred over a large disc)
                const float a = d[3];
                for (int c = 0; c < 3; ++c) {
                    d[c] = (a > kMinWeight) ? (d[c] / a) : 0.f;
                }
            }
            mixPixel( d, static_cast<const float*>( src.getPixelAddress(x, y) ), x, y, nComps, mix );
        }
    }
}

// What the blurs of the slices of a render share (see render()).
struct SliceContext
{
    const CImg<cimgpix_t>& img; // the premultiplied Source, within the processed region
    const CImg<float>& sliceCoord; // the slice coordinate of each pixel of img
    OfxRectI procBox; // the processed region, in img coordinates: {0, 0, width, height}
    LayerChannels channels;
    ApertureEnum aperture;
    const ImageFilter& image; // the Image filter of eApertureImage
    double shape; // the Filter Shape of eApertureBlend
    const BladedFilter* bladed; // the filter of eApertureBladed
    OfxPointD renderScale;
    bool fillBackground;
    bool blurInside;
};

// Blur slice k, whose pixels are within box, with the blur radii (in pixels) radius, and merge
// it over result (see render()). layer is a work buffer. Returns false if the effect was aborted.
bool
blurAndMergeSlice(const SliceContext& ctx,
                  int k,
                  const OfxPointD& radius,
                  const OfxRectI& box,
                  CImg<cimgpix_t>& layer,
                  CImg<cimgpix_t>& result,
                  const ImageEffect& effect)
{
    const LayerChannels& channels = ctx.channels;
    const bool fill = ctx.fillBackground && (k > 0);
    // The pixels that the defocus does not blur get the inside kernel with Blur Inside, and are
    // left as they are without it: the in-focus pixels (isInFocus()), which are in slice 0 but
    // never get its kernel, and all of slice 0 when level 0 is not blurred (a radius of 0).
    if ( (k == 0) && (radius.x <= 0.) && (radius.y <= 0.) ) {
        OfxRectI crop = {box.x1 - 1, box.y1 - 1, box.x2 + 1, box.y2 + 1};
        Coords::rectIntersection(crop, ctx.procBox, &crop);
        layer.assign(crop.x2 - crop.x1, crop.y2 - crop.y1, 1, channels.sliceCount(), 0.f);
        setWeightedImage(layer, 0, ctx.img, ctx.sliceCoord, crop, [](float q) { return sliceWeight(q, 0); });
        if (ctx.blurInside) {
            insideBlur(layer, ctx.renderScale, effect);
        }
        mergeOver(result, layer, crop, channels);

        return true;
    }
    const bool focus = (k == 0);
    // Only process the slice bounding box, grown by the kernel radius (where the blurred slice is
    // non-zero), so that small slices are cheap. The background behind the slice is used there
    // too, and is blurred from the pixels around: with the fill, grow the box by the kernel
    // radius again.
    const int grow = fill ? 2 : 1;
    const int hx = grow * blurPadding(radius.x);
    const int hy = grow * blurPadding(radius.y);
    OfxRectI crop = {box.x1 - hx, box.y1 - hy, box.x2 + hx, box.y2 + hy};
    Coords::rectIntersection(crop, ctx.procBox, &crop);
    // The layer channels: the premultiplied slice image, the slice mask, and, to fill the
    // background hidden by the slices in front of the focal plane, the premultiplied background
    // behind the slice and its mask. They are blurred together.
    // The in-focus pixels are left out of slice 0, and merged below.
    layer.assign(crop.x2 - crop.x1, crop.y2 - crop.y1, 1, fill ? channels.fillCount() : channels.sliceCount(), 0.f);
    setWeightedImage(layer, 0, ctx.img, ctx.sliceCoord, crop,
                     [k, focus](float q) { return (focus && isInFocus(q)) ? 0.f : sliceWeight(q, k); });
    if (fill) {
        setWeightedImage(layer, channels.behind(), ctx.img, ctx.sliceCoord, crop, [k](float q) { return behindWeight(q, k); });
    }
    if ( !apertureBlur(layer, ctx.aperture, ctx.image, ctx.shape, ctx.bladed, radius.x, radius.y, effect) ) {
        return false;
    }
    if (fill) {
        // a fraction of the mask of a single pixel, whose blurred mask is 1/(kernel area)
        const double kernelArea = (std::max)(1., OFXS_PI * radius.x * radius.y);
        fillHiddenBackground( result, layer, crop, channels, static_cast<float>(kFillMinPixelMask / kernelArea) );
    }
    mergeOver(result, layer, crop, channels);
    if (focus) {
        layer.assign(crop.x2 - crop.x1, crop.y2 - crop.y1, 1, channels.sliceCount(), 0.f);
        setWeightedImage(layer, 0, ctx.img, ctx.sliceCoord, crop, [](float q) { return isInFocus(q) ? 1.f : 0.f; });
        if (ctx.blurInside) {
            insideBlur(layer, ctx.renderScale, effect);
        }
        mergeOver(result, layer, crop, channels);
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ZDefocusPlugin
    : public ImageEffect
{
public:
    explicit ZDefocusPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip( fetchClip(kOfxImageEffectOutputClipName) )
        , _srcClip( fetchClip(kOfxImageEffectSimpleSourceClipName) )
        , _depthClip( fetchClip(kClipDepth) )
        , _filterClip( fetchClip(kClipFilter) )
        , _maskClip( fetchClip(kClipMask) )
        , _processR( fetchBooleanParam(kParamProcessR) )
        , _processG( fetchBooleanParam(kParamProcessG) )
        , _processB( fetchBooleanParam(kParamProcessB) )
        , _processA( fetchBooleanParam(kParamProcessA) )
        , _depthChannel( fetchChoiceParam(kParamDepthChannel) )
        , _math( fetchChoiceParam(kParamMath) )
        , _output( fetchChoiceParam(kParamOutput) )
        , _showImage( fetchBooleanParam(kParamShowImage) )
        , _fillForeground( fetchBooleanParam(kParamFillForeground) )
        , _focus( fetchDoubleParam(kParamFocus) )
        , _useFocusPoint( fetchBooleanParam(kParamUseFocusPoint) )
        , _focusPoint( fetchDouble2DParam(kParamFocusPoint) )
        , _depthOfFocus( fetchDoubleParam(kParamDepthOfFocus) )
        , _blurInside( fetchBooleanParam(kParamBlurInside) )
        , _size( fetchDoubleParam(kParamSize) )
        , _maxSize( fetchDoubleParam(kParamMaxSize) )
        , _autoLayerSpacing( fetchBooleanParam(kParamAutoLayerSpacing) )
        , _layers( fetchIntParam(kParamLayers) )
        , _layerCurve( fetchDoubleParam(kParamLayerCurve) )
        , _filterType( fetchChoiceParam(kParamBokehFilter) )
        , _legacyResizeMode( fetchBooleanParam(kParamLegacyResizeMode) )
        , _filterChannel( fetchChoiceParam(kParamFilterChannel) )
        , _useInputChannels( fetchBooleanParam(kParamUseInputChannels) )
        , _imageFilter( fetchChoiceParam(kParamImageFilter) )
        , _clampImageFilter( fetchBooleanParam(kParamClampImageFilter) )
        , _filterBounds( fetchChoiceParam(kParamFilterBounds) )
        , _filterShape( fetchDoubleParam(kParamFilterShape) )
        , _aspectRatio( fetchDoubleParam(kParamAspectRatio) )
        , _blades( fetchIntParam(kParamBlades) )
        , _roundness( fetchDoubleParam(kParamRoundness) )
        , _rotation( fetchDoubleParam(kParamRotation) )
        , _innerSize( fetchDoubleParam(kParamInnerSize) )
        , _innerFeather( fetchDoubleParam(kParamInnerFeather) )
        , _innerBrightness( fetchDoubleParam(kParamInnerBrightness) )
        , _catadioptricSize( fetchDoubleParam(kParamCatadioptricSize) )
        , _catadioptric( fetchBooleanParam(kParamCatadioptric) )
        , _bloomGamma( fetchBooleanParam(kParamBloomGamma) )
        , _bloom( fetchBooleanParam(kParamBloom) )
        , _bloomThreshold( fetchDoubleParam(kParamBloomThreshold) )
        , _bloomGain( fetchDoubleParam(kParamBloomGain) )
        , _maskApply( paramExists(kParamMaskApply) ? fetchBooleanParam(kParamMaskApply) : nullptr )
        , _maskInvert( fetchBooleanParam(kParamMaskInvert) )
        , _maskFringe( fetchBooleanParam(kParamMaskFringe) )
        , _mix( fetchDoubleParam(kParamMix) )
    {
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGBA ||
                             _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentAlpha) );
        assert( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() == ePixelComponentRGBA ||
                             _srcClip->getPixelComponents() == ePixelComponentRGB ||
                             _srcClip->getPixelComponents() == ePixelComponentAlpha) );
        assert(_depthClip && _filterClip && _maskClip);
        assert(_processR && _processG && _processB && _processA && _depthChannel && _math && _output && _showImage &&
               _fillForeground && _focus && _useFocusPoint && _focusPoint && _depthOfFocus && _blurInside && _size &&
               _maxSize && _autoLayerSpacing && _layers && _layerCurve && _filterType && _legacyResizeMode && _filterChannel &&
               _useInputChannels && _imageFilter && _clampImageFilter && _filterBounds && _filterShape && _aspectRatio &&
               _blades && _roundness && _rotation && _innerSize && _innerFeather && _innerBrightness && _catadioptricSize &&
               _catadioptric &&
               _bloomGamma && _bloom && _bloomThreshold && _bloomGain && _maskInvert && _maskFringe && _mix);

        updateGUI();
        // Hosts that ignore normalised defaults (OFX 1.1 hosts such as VEGAS, and Resolve) give the
        // normalised value as is: convert it if it is still the default (#66, see
        // ofxsNormalisedDefaults.h). Last, since setValue() may call changedParam().
        ofxsDenormaliseUntouchedDefault(*this, *_focusPoint, /*isPosition=*/true);
    }

private:
    void render(const RenderArguments &args) OVERRIDE FINAL;
    bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    void updateGUI();

    // the focus value at the given time, read from the depth at the focus point if necessary
    double getFocusValue(double time, const OfxPointD& renderScale, const Image* depth, CImgKernelChannelEnum depthChannel) const;

    // the Image filter from the Filter input (nComps Source channels); empty if it is not available
    ImageFilter getImageFilter(const RenderArguments &args, int nComps);
    BladedFilter getBladedFilter(double time) const;

    // the kernel levels at the given time (see KernelLevels)
    KernelLevels getLevels(double time) const;

    // the Disc filter of the Filter Shape shape
    static ApertureEnum discAperture(double shape);

    // the Focal Plane Setup and Layer Setup outputs
    void renderSetup(const RenderArguments &args, OutputEnum output, const Image& src, const Image* depth, Image& dst);

    // the Filter Shape Setup output
    void renderFilterShape(const RenderArguments &args, Image& dst);

    // the ImageEffect owns these
    Clip* _dstClip;
    Clip* _srcClip;
    Clip* _depthClip;
    Clip* _filterClip;
    Clip* _maskClip;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    ChoiceParam* _depthChannel;
    ChoiceParam* _math;
    ChoiceParam* _output;
    BooleanParam* _showImage;
    BooleanParam* _fillForeground;
    DoubleParam* _focus;
    BooleanParam* _useFocusPoint;
    Double2DParam* _focusPoint;
    DoubleParam* _depthOfFocus;
    BooleanParam* _blurInside;
    DoubleParam* _size;
    DoubleParam* _maxSize;
    BooleanParam* _autoLayerSpacing;
    IntParam* _layers;
    DoubleParam* _layerCurve;
    ChoiceParam* _filterType;
    BooleanParam* _legacyResizeMode;
    ChoiceParam* _filterChannel;
    BooleanParam* _useInputChannels;
    ChoiceParam* _imageFilter;
    BooleanParam* _clampImageFilter;
    ChoiceParam* _filterBounds;
    DoubleParam* _filterShape;
    DoubleParam* _aspectRatio;
    IntParam* _blades;
    DoubleParam* _roundness;
    DoubleParam* _rotation;
    DoubleParam* _innerSize;
    DoubleParam* _innerFeather;
    DoubleParam* _innerBrightness;
    DoubleParam* _catadioptricSize;
    BooleanParam* _catadioptric;
    BooleanParam* _bloomGamma;
    BooleanParam* _bloom;
    DoubleParam* _bloomThreshold;
    DoubleParam* _bloomGain;
    BooleanParam* _maskApply; // only on hosts where the Mask input always looks connected
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
    DoubleParam* _mix;
};


////////////////////////////////////////////////////////////////////////////////
double
ZDefocusPlugin::getFocusValue(double time,
                              const OfxPointD& renderScale,
                              const Image* depth,
                              CImgKernelChannelEnum depthChannel) const
{
    const double focus = _focus->getValueAtTime(time);

    if ( !_useFocusPoint->getValueAtTime(time) || !depth ) {
        return focus;
    }
    OfxPointI pix;
    Coords::toPixel(_focusPoint->getValueAtTime(time), renderScale, clipPAR(_depthClip), &pix);
    const float* pixel = static_cast<const float*>( depth->getPixelAddress(pix.x, pix.y) );

    if (!pixel) {
        return focus; // depth not available at the focus point (e.g. outside of the Depth RoD)
    }
    const double v = cimgKernelValue(pixel, depth->getPixelComponentCount(), depthChannel);

    return std::isnan(v) ? focus : v; // a NaN depth is not a usable focus
}

ImageFilter
ZDefocusPlugin::getImageFilter(const RenderArguments &args,
                               int nComps)
{
    ImageFilter f;
    const double time = args.time;

    if ( !_filterClip->isConnected() ) {
        return f;
    }
    auto_ptr<const Image> filter( _filterClip->fetchImage(time) );
    if ( !filter.get() ) {
        return f;
    }
    checkBadRenderScaleOrField(filter, args);
    if (filter->getPixelDepth() != eBitDepthFloat) {
        cimgThrowBitDepthUnsupported(*this);
    }
    f.nComps = nComps;
    f.perChannel = _useInputChannels->getValueAtTime(time);
    f.legacy = _legacyResizeMode->getValueAtTime(time);
    const int imageFilter = _imageFilter->getValueAtTime(time);
    f.filter = kImageFilters[ ( (imageFilter >= 0) && ( imageFilter < static_cast<int>(sizeof(kImageFilters) / sizeof(kImageFilters[0]) ) ) ) ?
                              imageFilter : kImageFilterDefault ];
    f.clamp = _clampImageFilter->getValueAtTime(time);
    // the kernel is the Filter image within its (finite) RoD, or in legacy mode its format
    OfxRectD rod;
    OfxPointD formatCenter;
    cimgGetFilterRoD(*this, _filterClip, time, &rod, &formatCenter);
    if ( f.legacy && (static_cast<FilterBoundsEnum>( _filterBounds->getValueAtTime(time) ) == eFilterBoundsFormat) ) {
        const OfxPointD size = getProjectSize();
        const OfxPointD offset = getProjectOffset();
        rod = {offset.x, offset.y, offset.x + size.x, offset.y + size.y};
#ifdef OFX_EXTENSIONS_NATRON
        OfxRectI format;
        _filterClip->getFormat(format);
        if ( !Coords::rectIsEmpty(format) ) {
            const OfxPointD rs1 = {1., 1.};
            Coords::toCanonical(format, rs1, _filterClip->getPixelAspectRatio(), &rod);
        }
#endif
    }
    OfxRectI kernelRect;
    Coords::toPixelEnclosing(rod, args.renderScale, _filterClip->getPixelAspectRatio(), &kernelRect);
    if ( Coords::rectIsEmpty(kernelRect) ) {
        return f;
    }
    // the Filter Channel, and with Use Input Channels the channels of the Source (pixels outside of
    // the Filter image are 0)
    f.kernels.resize(1);
    cimgExtractKernel(*filter, kernelRect, _filterChannel->getValueAtTime(time), &f.kernels[0]);
    if (f.perChannel) {
        static const int rgba[4] = {eCImgKernelR, eCImgKernelG, eCImgKernelB, eCImgKernelA};
        for (int c = 0; c < nComps; ++c) {
            f.kernels.emplace_back();
            cimgExtractKernel(*filter, kernelRect, (nComps == 1) ? eCImgKernelA : rgba[c], &f.kernels.back());
        }
    }
    if ( !(f.kernels[0].sum() > 0.) ) {
        f.kernels.clear(); // no kernel: the Disc filter
    }

    return f;
}

BladedFilter
ZDefocusPlugin::getBladedFilter(double time) const
{
    return BladedFilter( _blades->getValueAtTime(time), _roundness->getValueAtTime(time), _rotation->getValueAtTime(time),
                         _innerSize->getValueAtTime(time), _innerFeather->getValueAtTime(time),
                         _innerBrightness->getValueAtTime(time), _catadioptric->getValueAtTime(time),
                         _catadioptricSize->getValueAtTime(time) );
}

KernelLevels
ZDefocusPlugin::getLevels(double time) const
{
    const double maxRadius = _maxSize->getValueAtTime(time);
    if ( _autoLayerSpacing->getValueAtTime(time) ) {
        return KernelLevels(maxRadius);
    }

    return KernelLevels( maxRadius, (std::max)( 1, (std::min)(_layers->getValueAtTime(time), kMaxLayers) ),
                         _layerCurve->getValueAtTime(time) );
}

ApertureEnum
ZDefocusPlugin::discAperture(double shape)
{
    if ( !(shape > 0.) ) {
        return eApertureGaussian; // also NaN
    }

    return (shape < 1.) ? eApertureBlend : eApertureDisc;
}

// The blur radii (rx, ry) of a filter of aspect ratio (width over height) aspect, whose larger
// dimension is the blur radius r (see kParamAspectRatioHint).
OfxPointD
aspectRadius(const OfxPointD& r,
             double aspect)
{
    if ( !(aspect > 0.) ) {
        return r;
    }

    return { r.x * (std::min)(1., aspect), r.y * (std::min)(1., 1. / aspect) };
}

void
ZDefocusPlugin::renderSetup(const RenderArguments &args,
                            OutputEnum output,
                            const Image& src,
                            const Image* depth,
                            Image& dst)
{
    const double time = args.time;
    const CImgKernelChannelEnum depthChannel = static_cast<CImgKernelChannelEnum>( _depthChannel->getValueAtTime(time) );
    const double size = _size->getValueAtTime(time);
    const double maxRadius = _maxSize->getValueAtTime(time);
    const KernelLevels levels = getLevels(time);
    const BlurModel blurModel( static_cast<MathEnum>( _math->getValueAtTime(time) ),
                               getFocusValue(time, args.renderScale, depth, depthChannel),
                               (std::max)( 0., _depthOfFocus->getValueAtTime(time) ),
                               size,
                               levels );
    const bool showImage = (output == eOutputFocalPlane) && _showImage->getValueAtTime(time);
    const int nComps = dst.getPixelComponentCount();
    const OfxRectI srcEdges = sourceEdges(src);
    OfxRectI outRect;
    if ( !Coords::rectIntersection(args.renderWindow, src.getBounds(), &outRect) ) {
        return;
    }
    for (int y = outRect.y1; y < outRect.y2; ++y) {
        float* d = static_cast<float*>( dst.getPixelAddress(outRect.x1, y) );
        if (!d) {
            continue;
        }
        for (int x = outRect.x1; x < outRect.x2; ++x, d += nComps) {
            const OfxPointI p = clampToBounds(x, y, srcEdges);
            const float* dp = depth ? static_cast<const float*>( depth->getPixelAddress(p.x, p.y) ) : nullptr;
            const double r = blurModel.blurRadius( dp ? cimgKernelValue(dp, depth->getPixelComponentCount(), depthChannel) : 0. );
            // the blur over Size: red in front, green in focus, blue behind
            float rgb[3] = {0.f, 0.f, 0.f};
            const bool inFocus = (r == 0.) || std::isnan(r);
            if (inFocus) {
                rgb[1] = 1.f;
            } else {
                const double a = std::abs(r);
                double v = (std::min)(a, maxRadius);
                if (output == eOutputLayer) {
                    const int k = levels.level(a);
                    if ( k < levels.count() ) {
                        v = levels.radius(k);
                    }
                }
                rgb[(r > 0.) ? 0 : 2] = static_cast<float>(v / size);
            }
            const float* s = static_cast<const float*>( src.getPixelAddress(x, y) );
            if (showImage) {
                // the image at half intensity, under the colors (1 where set) at half intensity
                for (int c = 0; c < 3; ++c) {
                    rgb[c] = 0.5f * ( (rgb[c] != 0.f) ? 1.f : 0.f ) + ( (s && hasRGB(nComps)) ? 0.5f * s[c] : 0.f );
                }
            }
            if ( hasRGB(nComps) ) {
                for (int c = 0; c < 3; ++c) {
                    d[c] = rgb[c];
                }
            }
            if (nComps != 3) {
                // the alpha is 0, or the image alpha with Show Image
                d[nComps - 1] = (showImage && s) ? s[nComps - 1] : 0.f;
            }
        }
    }
}

void
ZDefocusPlugin::renderFilterShape(const RenderArguments &args,
                                  Image& dst)
{
    const double time = args.time;
    const FilterTypeEnum filterType = static_cast<FilterTypeEnum>( _filterType->getValueAtTime(time) );
    const double shape = _filterShape->getValueAtTime(time);
    const double aspect = _aspectRatio->getValueAtTime(time);
    const ApertureEnum aperture = discAperture(shape);
    CImg<cimgpix_t> kernel;
    if (filterType == eFilterTypeImage) {
        ImageFilter image = getImageFilter(args, 1);
        if ( !image.empty() ) {
            kernel = std::move(image.kernels[0]);
        }
    }
    // the filter at the radius R, at the center of the kFilterShapeSize x kFilterShapeSize image (in
    // pixels at full resolution)
    const double R = kFilterShapeSize / 2.;
    const OfxPointD radius = (filterType == eFilterTypeImage) ? OfxPointD{R, R} : aspectRadius({R, R}, aspect);
    // the Bladed filter, antialiased, at full resolution: it fills the image (its corners are at
    // the radius R, along the larger dimension)
    CImg<cimgpix_t> bladed;
    if (filterType == eFilterTypeBladed) {
        const int h = kFilterShapeSize / 2;
        bladed = getBladedFilter(time).kernel(h, h, radius.x, radius.y);
    }
    const double kernelScale = kernel.is_empty() ? 1. : kFilterShapeSize / static_cast<double>( (std::max)( kernel.width(), kernel.height() ) );
    const double kernelMax = kernel.is_empty() ? 1. : kernel.max();
    const int nComps = dst.getPixelComponentCount();
    const OfxRectI& window = args.renderWindow;
    for (int y = window.y1; y < window.y2; ++y) {
        float* d = static_cast<float*>( dst.getPixelAddress(window.x1, y) );
        if (!d) {
            continue;
        }
        for (int x = window.x1; x < window.x2; ++x, d += nComps) {
            const double px = (x + 0.5) / args.renderScale.x - R;
            const double py = (y + 0.5) / args.renderScale.y - R;
            double w = 0.;
            if ( !bladed.is_empty() ) {
                const int bx = static_cast<int>( std::floor(px + R) );
                const int by = static_cast<int>( std::floor(py + R) );
                if ( (bx >= 0) && (by >= 0) && ( bx < bladed.width() ) && ( by < bladed.height() ) ) {
                    w = bladed(bx, by);
                }
            } else if ( !kernel.is_empty() ) {
                // the kernel, scaled to the image size and by the aspect ratio, centered
                const double u = px / ( kernelScale * radius.x / R ) + kernel.width() / 2.;
                const double v = py / ( kernelScale * radius.y / R ) + kernel.height() / 2.;
                if ( (u >= 0.) && (v >= 0.) && ( u < kernel.width() ) && ( v < kernel.height() ) ) {
                    w = kernel.linear_atXY(static_cast<float>(u - 0.5), static_cast<float>(v - 0.5), 0, 0) / kernelMax;
                }
            } else if ( ( std::abs(px) <= radius.x ) && ( std::abs(py) <= radius.y ) ) {
                const double dist = std::hypot(px / radius.x, py / radius.y); // 1 at the radius
                switch (aperture) {
                case eApertureGaussian:
                    w = std::exp(-4. * dist * dist);
                    break;
                case eApertureBlend:
                    w = blendWeight(dist, shape);
                    break;
                default: // the disc, with its edge kDiscEdgeInset inside the radius (see apertureBlur())
                    w = 0.5 * std::erfc( (dist * R - (R - kDiscEdgeInset)) / (kDiscEdgeSigma * std::sqrt(2.)) );
                    break;
                }
            }
            for (int c = 0; c < nComps; ++c) {
                d[c] = static_cast<float>(w);
            }
        }
    }
}

void
ZDefocusPlugin::render(const RenderArguments &args)
{
    // keep the OpenMP runtime of CImg's parallel regions loaded once the plug-in is unloaded
    // (not a CImgFilterPluginHelper, whose render() does it)
    ofxsPinOpenMPRuntime();
    const double time = args.time;
    const OfxRectI& renderWindow = args.renderWindow;

    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    const int nComps = dst->getPixelComponentCount();
    if (dst->getPixelDepth() != eBitDepthFloat) {
        cimgThrowBitDepthUnsupported(*this);
    }
    const OutputEnum output = static_cast<OutputEnum>( _output->getValueAtTime(time) );
    if (output == eOutputFilterShape) {
        fillBlack(*this, renderWindow, args.renderScale, dst.get());
        renderFilterShape(args, *dst);

        return;
    }

    auto_ptr<const Image> src( _srcClip->isConnected() ?
                               _srcClip->fetchImage(time) : nullptr );
    if ( src.get() ) {
        if (src->getPixelDepth() != eBitDepthFloat) {
            cimgThrowBitDepthUnsupported(*this);
        }
        if (src->getPixelComponentCount() != nComps) {
            setPersistentMessage(Message::eMessageError, "", "The Source and Output images have different numbers of components.");
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
        checkBadRenderScaleOrField(src, args);
    }
    auto_ptr<const Image> depth( _depthClip->isConnected() ?
                                 _depthClip->fetchImage(time) : nullptr );
    if ( depth.get() && (depth->getPixelDepth() != eBitDepthFloat) ) {
        cimgThrowBitDepthUnsupported(*this);
    }
    // all the images are float: clear the message of cimgThrowBitDepthUnsupported() if a previous
    // render posted it (the Filter image is checked below, in getImageFilter())
    clearPersistentMessage();

    // the pixels that are not rendered below (outside of the Source) are black
    fillBlack(*this, renderWindow, args.renderScale, dst.get());
    if ( !src.get() ) {
        return;
    }
    if (output != eOutputResult) {
        renderSetup(args, output, *src, depth.get(), *dst);

        return;
    }

    // get the parameters
    const CImgKernelChannelEnum depthChannel = static_cast<CImgKernelChannelEnum>( _depthChannel->getValueAtTime(time) );
    const MathEnum math = static_cast<MathEnum>( _math->getValueAtTime(time) );
    const double maxRadius = _maxSize->getValueAtTime(time);
    const KernelLevels levels = getLevels(time);
    const int slices = levels.count();
    const bool fillForeground = _fillForeground->getValueAtTime(time);
    const bool blurInside = _blurInside->getValueAtTime(time);
    const FilterTypeEnum filterType = static_cast<FilterTypeEnum>( _filterType->getValueAtTime(time) );
    const double shape = _filterShape->getValueAtTime(time);
    const double aspect = _aspectRatio->getValueAtTime(time);
    const bool gamma = _bloomGamma->getValueAtTime(time);
    // in draft mode or proxy mode, always use the Gaussian aperture
    const bool draft = args.renderQualityDraft || isProxyScale(args.renderScale);
    ApertureEnum aperture = draft ? eApertureGaussian : discAperture(shape);
    ImageFilter image;
    if ( !draft && (filterType == eFilterTypeImage) ) {
        image = getImageFilter(args, nComps);
        if ( !image.empty() ) {
            aperture = eApertureImage;
        }
    }
    const BladedFilter bladed = getBladedFilter(time);
    if ( !draft && (filterType == eFilterTypeBladed) ) {
        aperture = eApertureBladed;
    }
    const BlurModel blurModel( math,
                               getFocusValue(time, args.renderScale, depth.get(), depthChannel),
                               (std::max)( 0., _depthOfFocus->getValueAtTime(time) ),
                               _size->getValueAtTime(time),
                               levels );
    // the mask and the mix
    auto_ptr<const Image> mask( ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip->isConnected() ) ?
                                _maskClip->fetchImage(time) : nullptr );
    if ( mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
    }
    OutputMix mix{ _mix->getValueAtTime(time), mask.get(), _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time),
                   { _processR->getValueAtTime(time), _processG->getValueAtTime(time), _processB->getValueAtTime(time),
                     _processA->getValueAtTime(time) } };

    // the rendered pixels: the render window within the Source (outside of it, black)
    const OfxRectI& srcBounds = src->getBounds();
    OfxRectI outRect;
    if ( !Coords::rectIntersection(renderWindow, srcBounds, &outRect) ) {
        return;
    }
    // The region to process: the rendered pixels, padded by the maximum blur size, so that it
    // contains the kernel of every rendered pixel. Outside of the Source, its edge pixels are
    // repeated, with their depth (edge-repeat boundary conditions): the image edges are neither
    // darkened nor brightened, and the masks of the near slices do not fall below 1 there (the
    // far slices would show through).
    const double par = clipPAR(_srcClip);
    const OfxPointI pad = renderPadding(maxRadius, args.renderScale, par);
    const OfxRectI procRect = { outRect.x1 - pad.x, outRect.y1 - pad.y, outRect.x2 + pad.x, outRect.y2 + pad.y };
    const int W = procRect.x2 - procRect.x1;
    const int H = procRect.y2 - procRect.y1;

    const OfxRectI srcEdges = sourceEdges(*src);
    CImg<cimgpix_t> img = loadPremultiplied(*src, procRect, srcEdges);
    const CImg<float> sliceCoord = sliceCoordinates(depth.get(), procRect, srcEdges, depthChannel, blurModel);
    gammaAndBloom( img, sliceCoord, levels, maxRadius, gamma, _bloom->getValueAtTime(time), _bloomThreshold->getValueAtTime(time), _bloomGain->getValueAtTime(time) );
    const std::vector<OfxRectI> sliceBox = sliceBoxes(sliceCoord, slices);

    // Blur each slice and merge it over the result, from far (most negative) to near.
    // The last channel of result accumulates the slice masks (merged over), and is used to
    // normalize the result: this fills the holes left in the far slices by the near slices,
    // which would otherwise produce dark halos around in-focus foreground objects.
    // Pixels outside of the processed region are zero for all apertures: only the processed
    // pixels that are not rendered read them.
    const SliceContext context{ img, sliceCoord, {0, 0, W, H}, LayerChannels{nComps}, aperture, image, shape,
                                &bladed, args.renderScale, fillForeground, blurInside };
    CImg<cimgpix_t> result(W, H, 1, nComps + 1, 0.f);
    CImg<cimgpix_t> layer;
    try {
        // Register this effect so that CImg's abort test (cimg_abort_test, see CImgFilter.h)
        // can stop the long convolutions when the host aborts the render.
        // This plugin has two inputs and its own render loop, so it cannot use CImgFilterPluginHelper,
        // which does the same thing around its render() call. The scope ends with the try block,
        // also on any exception.
        const CImgAbortScope abortScope(this);
        for (int k = -slices; k <= slices; ++k) {
            const OfxRectI& box = sliceBox[k + slices];
            if (box.x1 >= box.x2) {
                continue; // empty slice
            }
            if ( abort() ) {
                return;
            }
            // the Image filter keeps the shape of the Filter in pixels (which have the same aspect
            // ratio as the Source's), so its radius is the same number of pixels along x and y
            // (its legacy resize mode sizes the kernel with the smallest radius of the level)
            const double r = ( (aperture == eApertureImage) && image.legacy ) ? levels.lowerRadius( std::abs(k) ) :
                             levels.radius( std::abs(k) );
            // level 0 is not blurred, whatever the filter, when its radius is within the Disc's
            // edge inset (as with the automatic spacing, where it is kLevelMinRadius), as in the
            // reference's renders; a larger level 0 (from a negative Layer Curve) is blurred. This
            // is decided in canonical units, whatever the pixel aspect ratio and the render scale.
            const double rk = ( (k == 0) && (r <= kDiscEdgeInset) ) ? 0. : r;
            const OfxPointD radius = (aperture == eApertureImage) ? pixelRadius(rk, args.renderScale, 1.) :
                                     aspectRadius(pixelRadius(rk, args.renderScale, par), aspect);
            if ( !blurAndMergeSlice(context, k, radius, box, layer, result, *this) ) {
                return;
            }
        }
    } catch (CImgAbortException&) {
        return;
    }

    writeOutput(result, procRect, outRect, src->getPreMultiplication(), gamma, *src, mix, *dst);
} // ZDefocusPlugin::render

bool
ZDefocusPlugin::isIdentity(const IsIdentityArguments &args,
                           Clip * &identityClip,
                           double & /*identityTime*/,
                           int& /*view*/,
                           std::string& /*plane*/)
{
    const double time = args.time;

    if (static_cast<OutputEnum>( _output->getValueAtTime(time) ) != eOutputResult) {
        return false;
    }
    // with no blur (every blur is at level 0 at Maximum Size kLevelMinRadius or less), Blur Inside
    // still blurs every pixel; the Gamma Correction (which sets negative values to 0) and
    // the Bloom change the image
    const bool noBlur = (_size->getValueAtTime(time) <= 0.) ||
                        (_maxSize->getValueAtTime(time) <= kLevelMinRadius);
    const bool noChange = noBlur && !_blurInside->getValueAtTime(time) && !_bloom->getValueAtTime(time) &&
                          !_bloomGamma->getValueAtTime(time);
    const bool noProcess = !_processR->getValueAtTime(time) && !_processG->getValueAtTime(time) &&
                           !_processB->getValueAtTime(time) && !_processA->getValueAtTime(time);
    if ( !_depthClip->isConnected() || noChange || noProcess || (_mix->getValueAtTime(time) <= 0.) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

bool
ZDefocusPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                      OfxRectD &rod)
{
    if (static_cast<OutputEnum>( _output->getValueAtTime(args.time) ) == eOutputFilterShape) {
        // kFilterShapeSize pixels (at full resolution) on each side
        const double par = Coords::parOrOne( _dstClip->getPixelAspectRatio() );
        rod = {0., 0., kFilterShapeSize * par, static_cast<double>(kFilterShapeSize)};

        return true;
    }
    if ( !_srcClip->isConnected() ) {
        return false;
    }
    // the RoD is the source RoD
    rod = _srcClip->getRegionOfDefinition(args.time);

    return true;
}

void
ZDefocusPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                     RegionOfInterestSetter &rois)
{
    const double time = args.time;
    const OutputEnum output = static_cast<OutputEnum>( _output->getValueAtTime(time) );
    const bool image = static_cast<FilterTypeEnum>( _filterType->getValueAtTime(time) ) == eFilterTypeImage;
    // the setup outputs read the pixel itself; the result reads the blur padding around it, the
    // same padding as in render(), converted from pixels to canonical coordinates
    const double par = clipPAR(_srcClip);
    const OfxPointI pad = (output == eOutputResult) ? renderPadding(_maxSize->getValueAtTime(time), args.renderScale, par) : OfxPointI{0, 0};
    const double padX = pad.x * par / args.renderScale.x;
    const double padY = pad.y / args.renderScale.y;
    OfxRectD roi = args.regionOfInterest;
    roi.x1 -= padX;
    roi.x2 += padX;
    roi.y1 -= padY;
    roi.y2 += padY;
    if (output == eOutputFilterShape) {
        roi = {0., 0., 0., 0.}; // the Source and the Depth are not read
    }
    rois.setRegionOfInterest(*_srcClip, roi);
    // the Depth RoI also contains the focus point pixel, which is read at render time
    OfxRectD depthRoI = roi;
    if ( (output != eOutputFilterShape) && _useFocusPoint->getValueAtTime(time) ) {
        const double depthPar = clipPAR(_depthClip);
        OfxPointI pix;
        Coords::toPixel(_focusPoint->getValueAtTime(time), args.renderScale, depthPar, &pix);
        OfxRectI pixRect = {pix.x, pix.y, pix.x + 1, pix.y + 1};
        OfxRectD pixRectD;
        Coords::toCanonical(pixRect, args.renderScale, depthPar, &pixRectD);
        Coords::rectBoundingBox(depthRoI, pixRectD, &depthRoI);
    }
    rois.setRegionOfInterest(*_depthClip, depthRoI);
    // The Image filter needs the whole Filter image (in the result and the filter shape setup).
    // Else, the Filter is not used: set an empty RoI, since the default RoI is the output RoI
    // ("The default RoI is simply the value passed in on the kOfxImageEffectPropRegionOfInterest
    // inArgs property set"), so that the host does not render the kernel generator for nothing. At
    // a reduced render scale (proxy), the result uses the Gaussian. Draft mode is only known at
    // render time ("Property Set - render calls" for kOfxImageEffectPropRenderQualityDraft), so a
    // draft render may ask for the Filter for nothing.
    OfxRectD filterRoI = {0., 0., 0., 0.};
    const bool needsFilter = (output == eOutputFilterShape) || ( (output == eOutputResult) && !isProxyScale(args.renderScale) );
    if ( image && needsFilter && _filterClip->isConnected() ) {
        OfxPointD formatCenter;
        cimgGetFilterRoD(*this, _filterClip, time, &filterRoI, &formatCenter);
    }
    rois.setRegionOfInterest(*_filterClip, filterRoI);
}

void
ZDefocusPlugin::updateGUI()
{
    const bool useFocusPoint = _useFocusPoint->getValue();
    const bool autoSpacing = _autoLayerSpacing->getValue();
    const bool bloom = _bloom->getValue();

    _focusPoint->setEnabled(useFocusPoint);
    _focus->setEnabled(!useFocusPoint);
    _showImage->setEnabled(static_cast<OutputEnum>( _output->getValue() ) == eOutputFocalPlane);
    _layers->setEnabled(!autoSpacing);
    _layerCurve->setEnabled(!autoSpacing);
    const FilterTypeEnum filterType = static_cast<FilterTypeEnum>( _filterType->getValue() );
    const bool bladed = (filterType == eFilterTypeBladed);
    const bool image = (filterType == eFilterTypeImage);
    const bool legacy = _legacyResizeMode->getValue();
    _legacyResizeMode->setEnabled(image);
    _filterChannel->setEnabled( image && !_useInputChannels->getValue() );
    _useInputChannels->setEnabled(image);
    _imageFilter->setEnabled(image && !legacy);
    _clampImageFilter->setEnabled(image && !legacy);
    _filterBounds->setEnabled(image && legacy);
    _filterShape->setEnabled(filterType == eFilterTypeDisc);
    _aspectRatio->setEnabled(filterType != eFilterTypeImage);
    _blades->setEnabled(bladed);
    _roundness->setEnabled(bladed);
    _rotation->setEnabled(bladed);
    _innerSize->setEnabled(bladed);
    _innerFeather->setEnabled(bladed);
    _innerBrightness->setEnabled(bladed);
    _catadioptricSize->setEnabled( bladed && _catadioptric->getValue() );
    _catadioptric->setEnabled(bladed);
    _bloomThreshold->setEnabled(bloom);
    _bloomGain->setEnabled(bloom);
}

void
ZDefocusPlugin::changedParam(const InstanceChangedArgs & /*args*/,
                             const std::string &paramName)
{
    if ( (paramName == kParamUseFocusPoint) || (paramName == kParamOutput) || (paramName == kParamAutoLayerSpacing) ||
         (paramName == kParamBokehFilter) || (paramName == kParamCatadioptric) || (paramName == kParamLegacyResizeMode) ||
         (paramName == kParamUseInputChannels) || (paramName == kParamBloom) ) {
        updateGUI();
    }
}

mDeclarePluginFactory(ZDefocusPluginFactory, {ofxsThreadSuiteCheck(); cimgFFTLoad();}, {});

void
ZDefocusPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(kHostFrameThreading);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    desc.setSupportsRenderQuality(true);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

// Add a param to the page, if any.
void
addToPage(PageParamDescriptor* page,
          ParamDescriptor* param)
{
    if (page) {
        page->addChild(*param);
    }
}

// Define a boolean param.
BooleanParamDescriptor*
defineBoolean(ImageEffectDescriptor &desc,
              PageParamDescriptor* page,
              const char* name,
              const char* label,
              const char* hint,
              bool def)
{
    BooleanParamDescriptor* param = desc.defineBooleanParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    addToPage(page, param);

    return param;
}

// Define a double param.
DoubleParamDescriptor*
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint,
             double def,
             double min,
             double max,
             double displayMin,
             double displayMax)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setRange(min, max);
    param->setDisplayRange(displayMin, displayMax);
    param->setDefault(def);
    addToPage(page, param);

    return param;
}

void
ZDefocusPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum /*context*/)
{
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *depthClip = desc.defineClip(kClipDepth);
    depthClip->setHint(kClipDepthHint);
    depthClip->addSupportedComponent(ePixelComponentRGBA);
    depthClip->addSupportedComponent(ePixelComponentRGB);
    depthClip->addSupportedComponent(ePixelComponentAlpha);
#ifdef OFX_EXTENSIONS_NATRON
    depthClip->addSupportedComponent(ePixelComponentXY);
#endif
    depthClip->setTemporalClipAccess(false);
    depthClip->setOptional(true);
    depthClip->setSupportsTiles(kSupportsTiles);
    depthClip->setIsMask(false);

    ClipDescriptor *filterClip = desc.defineClip(kClipFilter);
    filterClip->setHint(kClipFilterHint);
    filterClip->addSupportedComponent(ePixelComponentRGBA);
    filterClip->addSupportedComponent(ePixelComponentRGB);
    filterClip->addSupportedComponent(ePixelComponentAlpha);
    filterClip->setTemporalClipAccess(false);
    filterClip->setOptional(true);
    filterClip->setSupportsTiles(kSupportsTiles);
    filterClip->setIsMask(false);

    ClipDescriptor *maskClip = desc.defineClip(kClipMask);
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    maskClip->setOptional(true);
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    // the params, in the order of the reference node's knobs (tests/nuke/test_param_order.py)
    PageParamDescriptor *page = desc.definePageParam("Controls");
    {
        const char* names[4] = {kParamProcessR, kParamProcessG, kParamProcessB, kParamProcessA};
        const char* labels[4] = {kParamProcessRLabel, kParamProcessGLabel, kParamProcessBLabel, kParamProcessALabel};
        const char* hints[4] = {kParamProcessRHint, kParamProcessGHint, kParamProcessBHint, kParamProcessAHint};
        for (int c = 0; c < 4; ++c) {
            BooleanParamDescriptor* param = defineBoolean(desc, page, names[c], labels[c], hints[c], true);
            if (c < 3) {
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
            }
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamDepthChannel);
        param->setLabel(kParamDepthChannelLabel);
        param->setHint(kParamDepthChannelHint);
        assert(param->getNOptions() == eCImgKernelR);
        param->appendOption(kParamDepthChannelOptionR);
        assert(param->getNOptions() == eCImgKernelG);
        param->appendOption(kParamDepthChannelOptionG);
        assert(param->getNOptions() == eCImgKernelB);
        param->appendOption(kParamDepthChannelOptionB);
        assert(param->getNOptions() == eCImgKernelA);
        param->appendOption(kParamDepthChannelOptionA);
        assert(param->getNOptions() == eCImgKernelLuminance);
        param->appendOption(kParamDepthChannelOptionLuminance);
        param->setDefault( static_cast<int>(eCImgKernelR) );
        addToPage(page, param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamMath);
        param->setLabel(kParamMathLabel);
        param->setHint(kParamMathHint);
        assert(param->getNOptions() == eMathDirect);
        param->appendOption(kParamMathOptionDirect);
        assert(param->getNOptions() == eMathDepth);
        param->appendOption(kParamMathOptionDepth);
        assert(param->getNOptions() == eMathFar0);
        param->appendOption(kParamMathOptionFar0);
        assert(param->getNOptions() == eMathFar1);
        param->appendOption(kParamMathOptionFar1);
        assert(param->getNOptions() == eMathNegDirect);
        param->appendOption(kParamMathOptionNegDirect);
        assert(param->getNOptions() == eMathDepthNeg);
        param->appendOption(kParamMathOptionNegDepth);
        assert(param->getNOptions() == eMathFarNeg0);
        param->appendOption(kParamMathOptionFarNeg0);
        assert(param->getNOptions() == eMathFarNeg1);
        param->appendOption(kParamMathOptionFarNeg1);
        param->setDefault( static_cast<int>(eMathFar0) );
        addToPage(page, param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamOutput);
        param->setLabel(kParamOutputLabel);
        param->setHint(kParamOutputHint);
        assert(param->getNOptions() == eOutputResult);
        param->appendOption(kParamOutputOptionResult);
        assert(param->getNOptions() == eOutputFocalPlane);
        param->appendOption(kParamOutputOptionFocalPlane);
        assert(param->getNOptions() == eOutputLayer);
        param->appendOption(kParamOutputOptionLayer);
        assert(param->getNOptions() == eOutputFilterShape);
        param->appendOption(kParamOutputOptionFilterShape);
        param->setDefault( static_cast<int>(eOutputResult) );
        addToPage(page, param);
    }
    defineBoolean(desc, page, kParamShowImage, kParamShowImageLabel, kParamShowImageHint, true);
    defineBoolean(desc, page, kParamFillForeground, kParamFillForegroundLabel, kParamFillForegroundHint, true);
    {
        DoubleParamDescriptor* param = defineDouble(desc, page, kParamFocus, kParamFocusLabel, kParamFocusHint, 0., -DBL_MAX, DBL_MAX, 0., 100.);
        param->setIncrement(0.1);
    }
    defineBoolean(desc, page, kParamUseFocusPoint, kParamUseFocusPointLabel, kParamUseFocusPointHint, false);
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamFocusPoint);
        param->setLabel(kParamFocusPointLabel);
        param->setHint(kParamFocusPointHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        ofxsSetDefaultCoordinateSystemNormalised(*param); // see ofxsNormalisedDefaults.h (#66)
        param->setDefault(0.5, 0.5);
        param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
        if ( param->getHostHasNativeOverlayHandle() ) {
            param->setUseHostNativeOverlayHandle(true);
        }
        addToPage(page, param);
    }
    defineDouble(desc, page, kParamDepthOfFocus, kParamDepthOfFocusLabel, kParamDepthOfFocusHint, 0., 0., DBL_MAX, 0., 1.);
    defineBoolean(desc, page, kParamBlurInside, kParamBlurInsideLabel, kParamBlurInsideHint, true);
    defineDouble(desc, page, kParamSize, kParamSizeLabel, kParamSizeHint, 5., 0., DBL_MAX, 1., 100.);
    defineDouble(desc, page, kParamMaxSize, kParamMaxSizeLabel, kParamMaxSizeHint, 10., 0., 1000., 1., 100.);
    defineBoolean(desc, page, kParamAutoLayerSpacing, kParamAutoLayerSpacingLabel, kParamAutoLayerSpacingHint, true);
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamLayers);
        param->setLabel(kParamLayersLabel);
        param->setHint(kParamLayersHint);
        param->setRange(1, kMaxLayers);
        param->setDisplayRange(1, kMaxLayers);
        param->setDefault(50);
        addToPage(page, param);
    }
    defineDouble(desc, page, kParamLayerCurve, kParamLayerCurveLabel, kParamLayerCurveHint, 1., -1., 1., -1., 1.);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamBokehFilter);
        param->setLabel(kParamBokehFilterLabel);
        param->setHint(kParamBokehFilterHint);
        assert(param->getNOptions() == eFilterTypeDisc);
        param->appendOption(kParamBokehFilterOptionDisc);
        assert(param->getNOptions() == eFilterTypeBladed);
        param->appendOption(kParamBokehFilterOptionBladed);
        assert(param->getNOptions() == eFilterTypeImage);
        param->appendOption(kParamBokehFilterOptionImage);
        param->setDefault( static_cast<int>(eFilterTypeDisc) );
        addToPage(page, param);
    }
    // on, as on the reference's new nodes (also those its createNode() makes)
    defineBoolean(desc, page, kParamLegacyResizeMode, kParamLegacyResizeModeLabel, kParamLegacyResizeModeHint, true);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamFilterChannel);
        param->setLabel(kParamFilterChannelLabel);
        param->setHint(kParamFilterChannelHint);
        assert(param->getNOptions() == eCImgKernelR);
        param->appendOption(kParamDepthChannelOptionR);
        assert(param->getNOptions() == eCImgKernelG);
        param->appendOption(kParamDepthChannelOptionG);
        assert(param->getNOptions() == eCImgKernelB);
        param->appendOption(kParamDepthChannelOptionB);
        assert(param->getNOptions() == eCImgKernelA);
        param->appendOption(kParamDepthChannelOptionA);
        assert(param->getNOptions() == eCImgKernelLuminance);
        param->appendOption(kParamDepthChannelOptionLuminance);
        param->setDefault( static_cast<int>(eCImgKernelA) );
        addToPage(page, param);
    }
    defineBoolean(desc, page, kParamUseInputChannels, kParamUseInputChannelsLabel, kParamUseInputChannelsHint, false);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamImageFilter);
        param->setLabel(kParamImageFilterLabel);
        param->setHint(kParamImageFilterHint);
        param->appendOption(kFilterImpulse);
        param->appendOption(kFilterBilinear);
        param->appendOption(kFilterCubic);
        param->appendOption(kFilterKeys);
        param->appendOption(kFilterSimon);
        param->appendOption(kFilterRifman);
        param->appendOption(kFilterMitchell);
        param->appendOption(kFilterParzen);
        param->appendOption(kFilterNotch);
        param->appendOption(kFilterLanczos4);
        param->appendOption(kFilterLanczos6);
        param->appendOption(kFilterSinc4);
        assert( param->getNOptions() == static_cast<int>( sizeof(kImageFilters) / sizeof(kImageFilters[0]) ) );
        param->setDefault(kImageFilterDefault);
        addToPage(page, param);
    }
    defineBoolean(desc, page, kParamClampImageFilter, kParamClampImageFilterLabel, kParamClampImageFilterHint, false);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamFilterBounds);
        param->setLabel(kParamFilterBoundsLabel);
        param->setHint(kParamFilterBoundsHint);
        assert(param->getNOptions() == eFilterBoundsShape);
        param->appendOption(kParamFilterBoundsOptionShape);
        assert(param->getNOptions() == eFilterBoundsFormat);
        param->appendOption(kParamFilterBoundsOptionFormat);
        param->setDefault( static_cast<int>(eFilterBoundsShape) );
        addToPage(page, param);
    }
    defineDouble(desc, page, kParamFilterShape, kParamFilterShapeLabel, kParamFilterShapeHint, 1., 0., 1., 0., 1.);
    defineDouble(desc, page, kParamAspectRatio, kParamAspectRatioLabel, kParamAspectRatioHint, 1., 0.01, 100., 0.5, 2.);
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamBlades);
        param->setLabel(kParamBladesLabel);
        param->setHint(kParamBladesHint);
        param->setRange(2, 360);
        param->setDisplayRange(2, 360);
        param->setDefault(5);
        addToPage(page, param);
    }
    defineDouble(desc, page, kParamRoundness, kParamRoundnessLabel, kParamRoundnessHint, 0.2, -1., 1., -1., 1.);
    {
        DoubleParamDescriptor* param = defineDouble(desc, page, kParamRotation, kParamRotationLabel, kParamRotationHint, 0., -DBL_MAX, DBL_MAX, 0., 360.);
        param->setDoubleType(eDoubleTypeAngle);
    }
    defineDouble(desc, page, kParamInnerSize, kParamInnerSizeLabel, kParamInnerSizeHint, 0.8, 0., 1., 0., 1.);
    defineDouble(desc, page, kParamInnerFeather, kParamInnerFeatherLabel, kParamInnerFeatherHint, 1., 0., 1., 0., 1.);
    defineDouble(desc, page, kParamInnerBrightness, kParamInnerBrightnessLabel, kParamInnerBrightnessHint, 0.8, 0., 1., 0., 1.);
    defineDouble(desc, page, kParamCatadioptricSize, kParamCatadioptricSizeLabel, kParamCatadioptricSizeHint, 0.3, 0., 1., 0., 1.);
    defineBoolean(desc, page, kParamCatadioptric, kParamCatadioptricLabel, kParamCatadioptricHint, false);
    defineBoolean(desc, page, kParamBloomGamma, kParamBloomGammaLabel, kParamBloomGammaHint, false);
    defineBoolean(desc, page, kParamBloom, kParamBloomLabel, kParamBloomHint, false);
    defineDouble(desc, page, kParamBloomThreshold, kParamBloomThresholdLabel, kParamBloomThresholdHint, 0.8, -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamBloomGain, kParamBloomGainLabel, kParamBloomGainHint, 2., 0., DBL_MAX, 1., 4.);
    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/true);
} // ZDefocusPluginFactory::describeInContext

ImageEffect*
ZDefocusPluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new ZDefocusPlugin(handle);
}

static ZDefocusPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
