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
#include "ofxsParamHelpers.h"
#include "ofxsThreadSuite.h" // ofxsPinOpenMPRuntime
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

#include "CImgFilter.h" // CImg.h, with the abort mechanism used by all CImg plugins
#include "CImgAperture.h" // the apertures, the Source loading and the output mix, shared with DefocusCImg

using namespace OFX;
using namespace cimg_library;
using namespace CImgAperture;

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
//              the Disc filter is an exact 2D kernel, antialiased by area (not row-separable);
//              the defaults are Far = 0, Size 5, Maximum Size 10 and the Disc filter;
//              the blur radii go in kernel levels, one slice per level (no Focus Slices parameter);
//              the reference node's parameters: Math (8 options), Output (setup views), Show Image,
//              Fill Foreground, Automatic Layer Spacing, Depth Layers, Layer Curve, Filter Type,
//              Filter Shape, Aspect Ratio, Gamma Correction, Bloom, the channels, Mask and Mix;
//              the Bladed filter and its controls (Blades to Catadioptric);
//              the Image filter's controls (Filter Channel to Clamp Image Filter); its kernel is the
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

#define kClipFilterHint "Filter kernel (bokeh), used if 'Filter Type' is 'Image', for example made with the DiscBlades generator. The kernel is the Filter Channel (or each channel, with Use Input Channels) within the Filter's region of definition, centered on its center (unlike ConvolveCImg, which centers the kernel on the Filter format center by default). If not connected or empty, the Disc filter is used."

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
#define kParamMathOptionNegDirect "-Direct", "Like Direct, but larger values are nearer (in front of the focus plane).", "negdirect"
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
#define kParamOutputOptionFilterShape "Filter Shape Setup", "The filter shape (the kernel of the largest blur), in a 255x255 image, normalized to a peak of 1 in all channels (for the Bladed filter, its values with the edge at 1, divided by the larger of 1 and the magnitude of Inner Brightness, so at most 1 in magnitude: a negative Inner Brightness shows as negative values).", "filtershape"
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
#define kParamDepthOfFocusHint "Width of the in-focus (unblurred) zone around the focus plane. For the depth and disparity maths, it is in units of the normalized defocus |1 - C/Z| (|Z/C - 1|): the blur radius is Size*max(0, |1 - C/Z| - dof/2). For 'Direct' and '-Direct', it is in the units of the Depth input. It is a dead zone: it never adds blur (a negative value is 0)."

#define kParamSize "size"
#define kParamSizeLabel "Size"
#define kParamSizeHint "Blur radius (in canonical coordinates: pixels at full resolution along the vertical axis, divided by the pixel aspect ratio along the horizontal axis) of objects at infinity, if 'Depth of Field' is 0 (the depth of field reduces all the blur radii). Size is a radius, the distance from the center of a point's blur to its edge, as for the radius of a circle of confusion; the kernel diameter is twice the Size. For 'Direct', Size is the blur radius for |Z - C| = 1. A negative Size is 0 (no blur)."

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
#define kParamLayerCurveHint "With the automatic layer spacing off, the spacing of the depth layers: 0 spaces them evenly in blur radius; positive values concentrate them near the focus plane (1 spaces them evenly in the square root of the blur radius, as the automatic spacing); negative values concentrate them far from the focal plane, near Maximum Size (-1 spaces them evenly in the square of the blur radius). Above 1, the spacing of 1; below -1, that of -1."

#define kParamBlurInside "blurInside"
#define kParamBlurInsideLabel "Blur Inside"
#define kParamBlurInsideHint "Slightly blur the pixels that the defocus does not blur (those in focus, within the Depth of Field or exactly at the focus plane, and those too close to the focus to be blurred), with the 3x3 separable binomial kernel [1/8, 3/4, 1/8] of variance 1/4 (a standard deviation of 0.5 pixel), the smallest blur that softens one-pixel edges. They are blurred among themselves: a pixel takes in only the unblurred pixels around it, so that the outline of an in-focus object stays as it is against a blurred background, and a bright background does not glow into its edge."

#define kParamBokehFilter "filterType"
#define kParamBokehFilterLabel "Filter Type"
#define kParamBokehFilterHint "The aperture (the blur kernel, or bokeh). Draft renders and renders at a reduced scale (proxy) always use the Gaussian (a Disc of Filter Shape 0)."
#define kParamBokehFilterOptionDisc "Disc", "A disc, or a Gaussian, or a blend of both (see 'Filter Shape').", "disc"
#define kParamBokehFilterOptionBladed "Bladed", "A polygonal iris, as the blades of a camera diaphragm make (see 'Blades' to 'Catadioptric'). The radius of its corners is the blur radius plus one pixel.", "bladed"
#define kParamBokehFilterOptionImage "Image", "The kernel given by the Filter input (see 'Filter Channel' to 'Clamp Image Filter'). Large kernels use the FFT, which is slower than Disc. If the Filter input is not connected or empty, or its Filter Channel is zero everywhere (such as the alpha of an RGB Filter), Disc is used.", "image"
enum FilterTypeEnum
{
    eFilterTypeDisc = 0,
    eFilterTypeBladed,
    eFilterTypeImage,
};

#define kParamUseInputChannelsHint "Blur each channel of the Source with the same channel of the Filter (R with R, G with G, and so on), for a colored bokeh. The slices of the depth layers are still blurred with 'Filter Channel'."

#define kParamFilterShape "filterShape"
#define kParamFilterShapeLabel "Filter Shape"
#define kParamFilterShapeHint "Shape of the Disc filter: 0 is a Gaussian of standard deviation radius/sqrt(8), truncated at the blur radius horizontally and vertically (at the radius, this Gaussian is exp(-4) = 1.8 percent of its peak); 1 is a disc of radius r - 0.5 pixel, antialiased (each pixel weighs the fraction of its area inside the disc), so that along its larger axis the kernel pixels are those whose centers are within the blur radius r; in between, the kernel is flat up to Filter Shape times the radius, and falls off as the Gaussian beyond it."

#define kParamAspectRatio "aspectRatio"
#define kParamAspectRatioLabel "Aspect Ratio"
#define kParamAspectRatioHint "Width over height of the filter (of the Disc and Bladed filters). The larger dimension is twice the blur radius: above 1, the filter is shorter, below 1, narrower. It ranges from 0.01 to 100 (beyond, the nearest limit: 0 or less gives a vertical line); NaN is a round filter, as 1."
#define kAspectRatioMin 0.01

#define kParamBloomGamma "bloomGamma"
#define kParamBloomGammaLabel "Gamma Correction"
#define kParamBloomGammaHint "Blur the image in a linear light space, to enhance the highlights: before the blur, the RGB values between 0 and 1 are raised to the power 2.2 and the negative values are set to 0; after it, the values between 0 and 1 are raised to the power 1/2.2 (the other values are unchanged)."

#define kParamBloom "bloom"
#define kParamBloomLabel "Bloom"
#define kParamBloomHint "Brightens the highlights before the blur, so that the shape of the aperture shows more in the bokeh: the out-of-focus pixels whose luminance (Rec. 709: 0.2126 R + 0.7152 G + 0.0722 B, after the gamma correction, as the Luminance of Depth Channel and Filter Channel) is above 'Bloom Threshold' are boosted before the blur (see 'Bloom Gain'). The pixels that the defocus does not blur (in focus, or too close to the focus) are unchanged."

#define kParamBloomThreshold "bloomThreshold"
#define kParamBloomThresholdLabel "Bloom Threshold"
#define kParamBloomThresholdHint "With Bloom, the luminance above which the out-of-focus pixels are boosted."

#define kParamBloomGain "bloomGain"
#define kParamBloomGainLabel "Bloom Gain"
#define kParamBloomGainHint "With Bloom, the boost of the highlights above 'Bloom Threshold', which grows with the blur: a highlight is multiplied by 1 + (Bloom Gain - 1)*R/'Maximum Size', with R the blur radius of its depth layer, so that the boost grows with the blur, nearly to the full Bloom Gain for the most blurred highlights at a large 'Maximum Size', and is none for those that are not blurred. A Bloom Gain below 1 darkens the highlights the same way (below 0, they become negative)."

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

// The kernel levels: the blur radii between 0 and Maximum Size go in steps, and all the pixels of
// a step (a level) get the same kernel, as in the reference's renders. With m = Maximum Size,
// r0 = kLevelMinRadius, M = m - r0, N levels on each side of the focus and the layer curve c in
// [-1, 1], the radius at the position u in [0, 1] is
//   R(u) = (1 - c)*M*u + c*(r0 + M*max(0, u - r0/M)^2)    for c >= 0,
//   R(u) = (1 + c)*M*u - c*(r0 + M*sqrt(max(0, u - r0/M))) for c < 0,
// the level of a blur radius r (clamped to m) is the number of step boundaries R(k/(N + 1/2)),
// k = 1..N, that are at most r, and the kernel of level k < N is the one of the middle of its
// step, (R(k/(N + 1/2)) + R((k + 1)/(N + 1/2)))/2, and the kernel of level N is R(1) (a fit to the
// reference's renders). With the automatic spacing,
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

// Level 0 is not blurred, whatever the filter, when its radius is at most kLevel0MaxRadius (in
// canonical units, whatever the pixel aspect ratio and the render scale), and Blur Inside then
// softens all of it. A kernel of radius at most 1 pixel covers only the pixel itself: the Disc's
// edge r - 0.5 stays within the pixel, and the Gaussian is truncated at floor(r) = 0 (at r = 1, its
// tail beyond the pixel is exp(-4) = 1.8 percent of its peak). (With non-square pixels, an Aspect
// Ratio or a reduced render scale, the radius in pixels differs a little; the Bladed and Image
// kernels of such a radius are at most 3x3 pixels, about the size of the Blur Inside kernel.)
// Blurring such a level would leave its pixels sharp, without Blur Inside, next to the softened
// in-focus pixels. With the automatic spacing, level 0 has a radius of about kLevelMinRadius (0.62
// at the largest Maximum Size, 1000); a level 0 above 1 (with few layers, or a Layer Curve below 1)
// is blurred.
constexpr double kLevel0MaxRadius = 1.;

// The blur radius (canonical) of the kernel of slice k: the radius of level |k|, or 0 if it is
// not blurred.
double
levelBlurRadius(const KernelLevels& levels,
                int k)
{
    const double r = levels.radius( std::abs(k) );

    return ( (k == 0) && (r <= kLevel0MaxRadius) ) ? 0. : r;
}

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

// The Blur Inside kernel: the separable binomial [a, b, a] with b = 1 - 2a, whatever the aperture:
// a variance of 2a. In the default build, a = 1/8 and b = 3/4: a variance of 1/4 (a standard
// deviation of 0.5 pixel).
#ifdef ZDEFOCUS_NK_COMPAT
// ZDefocus-compat.md, section 2.2: the reference's weight a = 0.126653 (a variance of 0.253306),
// measured on its render of an in-focus impulse, within 1e-5.
// The default build keeps the binomial, the exact discrete kernel of a standard deviation of half
// a pixel.
constexpr float kInsideSide = 0.126653f;
#else
constexpr float kInsideSide = 0.125f;
#endif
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

// The channels of a slice layer (see setSliceLayer()): the premultiplied slice image [0, nComps),
// the slice mask, and, with the background fill, the premultiplied background behind the slice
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

// Blur Inside on a layer of unblurred pixels (the premultiplied image and its mask, see
// LayerChannels): a normalized convolution by the Blur Inside kernel (see insideBlur()). The
// colours are blurred with the mask and divided by the blurred mask, and each pixel keeps its own
// mask: a pixel takes in only the colours of the unblurred pixels around it, and the edge of the
// unblurred region keeps its coverage, so that a bright background behind it does not glow into
// its edge pixels, and its edge pixels do not spill onto the background. Within the region, where
// the blurred mask is 1, this is the plain Blur Inside kernel. A pixel outside the region gets
// nothing, not even the 0 times infinity of an infinite neighbour (a NaN).
void
insideBlurWithinMask(CImg<cimgpix_t>& layer,
                     const LayerChannels& ch,
                     const OfxPointD& renderScale,
                     const ImageEffect& effect)
{
    const CImg<cimgpix_t> mask = layer.get_channel( ch.mask() );
    insideBlur(layer, renderScale, effect);
    if ( effect.abort() ) {
        return;
    }
    cimg_forXY(layer, x, y) {
        const float m = mask(x, y);
        const float blurred = layer(x, y, 0, ch.mask());
        const float gain = ( (m > 0.f) && (blurred > 0.f) ) ? m / blurred : 0.f;
        for (int c = 0; c < ch.nComps; ++c) {
            layer(x, y, 0, c) = (gain > 0.f) ? layer(x, y, 0, c) * gain : 0.f;
        }
        layer(x, y, 0, ch.mask()) = m;
    }
}

// Before merging the blurred slice layer over result (see mergeOver()), fill the background that
// the slice hides: where the slice covers result (its blurred mask a is above minMask), the part
// of result that is not covered yet (1 - coverage: the holes of the farther slices, behind the
// slice and the nearer ones) gets the blurred background behind the slice, normalized by its
// blurred weight (the layer channels after the slice mask, see setSliceLayer()). The fill is
// partial where the background around is only partly known: its fraction is the blurred
// background weight over 1 - a, the part of the kernel that is not the slice. This fraction also
// keeps the estimate bounded where its weight is small (e.g. FFT rounding).
// Without the fill, the final division by the coverage would show the slice color alone where its
// blurred mask is partial: a hard inner edge on a blurred foreground over a sharp background
// (ZDefocus.md, section 8.5).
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

// Merge the blurred slice layer (the premultiplied slice color and the slice mask, see
// setSliceLayer()) over result, at the offset (crop.x1, crop.y1). Where the slice is opaque, it
// hides result, even a NaN or infinite value there (0 times it would be NaN).
void
mergeOver(CImg<cimgpix_t>& result,
          const CImg<cimgpix_t>& layer,
          const OfxRectI& crop,
          const LayerChannels& ch)
{
    cimg_forXY(layer, x, y) {
        // clamp the mask: it may have small negative values (ringing) after the FFT
        const float a = (std::max)( 0.f, (std::min)(1.f, layer(x, y, 0, ch.mask())) );
        const float behind = 1.f - a; // the part of result that the slice does not hide
        for (int c = 0; c < ch.nComps; ++c) {
            float& r = result(crop.x1 + x, crop.y1 + y, 0, c);
            r = ( (behind == 0.f) && !std::isfinite(r) ) ? layer(x, y, 0, c) : layer(x, y, 0, c) + behind * r;
        }
        float& coverage = result(crop.x1 + x, crop.y1 + y, 0, ch.nComps);
        coverage = a + behind * coverage;
    }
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

// The Bloom factor of each kernel level k in [0, levels.count()]: 1 + (gain - 1)*R(k)/m, with
// R(k) the blur radius of level k (levelBlurRadius()) and m = Maximum Size, as in the reference's
// renders, so that the boost grows with the blur and is 1 on an unblurred level 0. The last level
// (R about m - 0.87 at a large Maximum Size with the automatic spacing, 9.150 at m = 10, see
// KernelLevels) gets less than the full gain. The factors are 1 if Maximum Size is not positive.
std::vector<double>
bloomFactors(const KernelLevels& levels,
             double maxSize,
             double gain)
{
    std::vector<double> factor(levels.count() + 1, 1.);
    if (maxSize > 0.) {
        for (std::size_t k = 0; k < factor.size(); ++k) {
            factor[k] = 1. + (gain - 1.) * levelBlurRadius( levels, static_cast<int>(k) ) / maxSize;
        }
    }

    return factor;
}

// The Gamma Correction of the RGB channels of the premultiplied image img, in place, before the
// blur (see kParamBloomGammaHint): the values in (0, 1) are raised to the power kBloomGamma, and
// the negative values, which have no light, are 0 in this linear space. writeOutput() inverts it.
void
applyGammaCorrection(CImg<cimgpix_t>& img)
{
    if ( !hasRGB( img.spectrum() ) ) {
        return;
    }
    for (int c = 0; c < 3; ++c) {
        cimg_forXY(img, x, y) {
            const float v = img(x, y, 0, c);
            img(x, y, 0, c) = (v <= 0.f) ? 0.f : gammaCorrect(v, kBloomGamma);
        }
    }
}

// The Bloom of the RGB channels of the premultiplied image img, in place, before the blur (see
// kParamBloomHint): the out-of-focus pixels (not isInFocus() of their slice coordinate in
// sliceCoord) whose Rec. 709 luminance (as the Luminance options of Depth Channel and Filter
// Channel) is above threshold are multiplied by the factor of their kernel level (see
// bloomFactors()).
void
applyBloom(CImg<cimgpix_t>& img,
           const CImg<float>& sliceCoord,
           const std::vector<double>& factor,
           double threshold)
{
    if ( !hasRGB( img.spectrum() ) ) {
        return;
    }
    cimg_forXY(img, x, y) {
        const float q = sliceCoord(x, y);
        if ( isInFocus(q) ) {
            continue;
        }
        float rgb[3];
        for (int c = 0; c < 3; ++c) {
            rgb[c] = img(x, y, 0, c);
        }
        if ( !(cimgKernelValue(rgb, 3, eCImgKernelLuminance) > threshold) ) {
            continue;
        }
        const std::size_t k = (std::min)( static_cast<std::size_t>( std::abs( sliceOf(q) ) ), factor.size() - 1 );
        for (int c = 0; c < 3; ++c) {
            img(x, y, 0, c) = static_cast<float>(rgb[c] * factor[k]);
        }
    }
}

// What the blurs of the slices of a render share (see renderResult() and defocusSlices()).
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

// The box b grown by (hx, hy) on each side, within the processed region.
OfxRectI
growWithinProcessed(const OfxRectI& b,
                    int hx,
                    int hy,
                    const SliceContext& ctx)
{
    OfxRectI crop = {b.x1 - hx, b.y1 - hy, b.x2 + hx, b.y2 + hy};
    Coords::rectIntersection(crop, ctx.procBox, &crop);

    return crop;
}

// Merge the pixels of img within crop that the defocus does not blur, those of weight
// weight(q) > 0 (q is the slice coordinate of the pixel), over result: they get the Blur Inside
// kernel within their mask with Blur Inside (see insideBlurWithinMask()), and are left as they
// are without it. layer is a work buffer.
template <class WeightFunction>
void
mergeUnblurredPixels(const SliceContext& ctx,
                     const OfxRectI& crop,
                     WeightFunction weight,
                     CImg<cimgpix_t>& layer,
                     CImg<cimgpix_t>& result,
                     const ImageEffect& effect)
{
    layer.assign(crop.x2 - crop.x1, crop.y2 - crop.y1, 1, ctx.channels.sliceCount(), 0.f);
    setWeightedImage(layer, 0, ctx.img, ctx.sliceCoord, crop, weight);
    if (ctx.blurInside) {
        insideBlurWithinMask(layer, ctx.channels, ctx.renderScale, effect);
    }
    mergeOver(result, layer, crop, ctx.channels);
}

// Fill the layer of slice k within crop (see LayerChannels): the premultiplied slice image and
// its mask, and, with the background fill, the premultiplied background behind the slice and its
// mask, so that they are blurred together. The in-focus pixels are left out of slice 0 (see
// blurAndMergeSlice()).
void
setSliceLayer(const SliceContext& ctx,
              int k,
              const OfxRectI& crop,
              bool fill,
              CImg<cimgpix_t>& layer)
{
    const LayerChannels& channels = ctx.channels;
    const bool focus = (k == 0);
    layer.assign(crop.x2 - crop.x1, crop.y2 - crop.y1, 1, fill ? channels.fillCount() : channels.sliceCount(), 0.f);
    setWeightedImage(layer, 0, ctx.img, ctx.sliceCoord, crop,
                     [k, focus](float q) { return (focus && isInFocus(q)) ? 0.f : sliceWeight(q, k); });
    if (fill) {
        setWeightedImage(layer, channels.behind(), ctx.img, ctx.sliceCoord, crop, [k](float q) { return behindWeight(q, k); });
    }
}

// Blur slice k, whose pixels are within box, with the blur radii (in pixels) radius, and merge it
// over result (see defocusSlices()). layer is a work buffer. Returns false if the effect was
// aborted.
bool
blurAndMergeSlice(const SliceContext& ctx,
                  int k,
                  const OfxPointD& radius,
                  const OfxRectI& box,
                  CImg<cimgpix_t>& layer,
                  CImg<cimgpix_t>& result,
                  const ImageEffect& effect)
{
    // The pixels that the defocus does not blur: all of slice 0 when level 0 is not blurred (a
    // radius of 0), within the reach of the Blur Inside kernel.
    if ( (k == 0) && (radius.x <= 0.) && (radius.y <= 0.) ) {
        mergeUnblurredPixels(ctx, growWithinProcessed(box, 1, 1, ctx), [](float q) { return sliceWeight(q, 0); },
                             layer, result, effect);

        return true;
    }
    // Only process the slice bounding box, grown by the kernel radius (where the blurred slice is
    // non-zero), so that small slices are cheap. The background behind the slice is used there
    // too, and is blurred from the pixels around: with the fill, grow the box by the kernel
    // radius again.
    const bool fill = ctx.fillBackground && (k > 0);
    const int grow = fill ? 2 : 1;
#ifdef ZDEFOCUS_NK_COMPAT
    // the soft edge of a thin Disc reaches past the blur padding (see discPadding())
    const OfxPointI pad = (ctx.aperture == eApertureDisc) ? discPadding(radius) : OfxPointI{ blurPadding(radius.x), blurPadding(radius.y) };
#else
    const OfxPointI pad = { blurPadding(radius.x), blurPadding(radius.y) };
#endif
    const OfxRectI crop = growWithinProcessed(box, grow * pad.x, grow * pad.y, ctx);
    setSliceLayer(ctx, k, crop, fill, layer);
    if ( !apertureBlur(layer, ctx.aperture, ctx.image, ctx.shape, ctx.bladed, radius.x, radius.y, effect) ) {
        return false;
    }
    if (fill) {
        // a fraction of the mask of a single pixel, whose blurred mask is 1/(kernel area)
        const double kernelArea = (std::max)(1., OFXS_PI * radius.x * radius.y);
        fillHiddenBackground( result, layer, crop, ctx.channels,
                              static_cast<float>(kFillMinPixelMask / kernelArea) );
    }
    mergeOver(result, layer, crop, ctx.channels);
    // The in-focus pixels (isInFocus()) are in slice 0 but never get its kernel: merge them over
    // the blurred slice 0.
    if (k == 0) {
        mergeUnblurredPixels(ctx, crop, [](float q) { return isInFocus(q) ? 1.f : 0.f; }, layer, result, effect);
    }

    return true;
}

// The aperture of a render (see ZDefocusPlugin::getAperture()), and the Image filter that
// eApertureImage uses.
struct ApertureChoice
{
    ApertureEnum aperture;
    ImageFilter image;
};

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
        , _filterChannel( fetchChoiceParam(kParamFilterChannel) )
        , _useInputChannels( fetchBooleanParam(kParamUseInputChannels) )
        , _imageFilter( fetchChoiceParam(kParamImageFilter) )
        , _clampImageFilter( fetchBooleanParam(kParamClampImageFilter) )
        , _filterShape( fetchDoubleParam(kParamFilterShape) )
        , _aspectRatio( fetchDoubleParam(kParamAspectRatio) )
        , _bladed(*this)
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
               _maxSize && _autoLayerSpacing && _layers && _layerCurve && _filterType && _filterChannel &&
               _useInputChannels && _imageFilter && _clampImageFilter && _filterShape && _aspectRatio &&
               _bloomGamma && _bloom && _bloomThreshold && _bloomGain && _maskInvert && _maskFringe && _mix);

        updateGUI();
        // Hosts that ignore normalised defaults (OFX 1.1 hosts such as VEGAS, and Resolve) give the
        // normalised value as is: convert it if it is still the default (#66, see
        // ofxsParamHelpers.h). Last, since setValue() may call changedParam().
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
    double filterShapeAt(double time) const;
    BladedFilter getBladedFilter(double time) const;

    // the kernel levels at the given time (see KernelLevels)
    KernelLevels getLevels(double time) const;

    // the Size at the given time: a negative Size (or NaN) is 0, no blur
    double sizeAt(double time) const;

    // the blur model at the given time, with the kernel levels levels (see BlurModel)
    BlurModel getBlurModel(double time, const OfxPointD& renderScale, const Image* depth, CImgKernelChannelEnum depthChannel,
                           const KernelLevels& levels) const;

    // the Disc filter of the Filter Shape shape
    static ApertureEnum discAperture(double shape);

    // the aperture of the Result output (nComps Source channels)
    ApertureChoice getAperture(const RenderArguments &args, int nComps);

    // the mix of the output with the Source, with the Mask image mask (nullptr if not applied)
    OutputMix getOutputMix(double time, const Image* mask) const;

    // the Result output: the defocused image
    void renderResult(const RenderArguments &args, const Image& src, const Image* depth, Image& dst);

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
    ChoiceParam* _filterChannel;
    BooleanParam* _useInputChannels;
    ChoiceParam* _imageFilter;
    BooleanParam* _clampImageFilter;
    DoubleParam* _filterShape;
    DoubleParam* _aspectRatio;
    BladedParams _bladed;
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
    const double time = args.time;

    return fetchImageFilter( *this, _filterClip, args, nComps, _filterChannel->getValueAtTime(time),
                             _useInputChannels->getValueAtTime(time), _imageFilter->getValueAtTime(time),
                             _clampImageFilter->getValueAtTime(time) );
}

// the Filter Shape at a time, in [0, 1]: the hard range starts at 0, and a value above 1, which the
// hard range allows, renders as 1 (#756)
double
ZDefocusPlugin::filterShapeAt(double time) const
{
    return clampTo( _filterShape->getValueAtTime(time), 0., 1. );
}

BladedFilter
ZDefocusPlugin::getBladedFilter(double time) const
{
    return _bladed.filter(time);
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

double
ZDefocusPlugin::sizeAt(double time) const
{
    const double size = _size->getValueAtTime(time);

    return (size > 0.) ? size : 0.; // NaN too
}

BlurModel
ZDefocusPlugin::getBlurModel(double time,
                             const OfxPointD& renderScale,
                             const Image* depth,
                             CImgKernelChannelEnum depthChannel,
                             const KernelLevels& levels) const
{
    return BlurModel( static_cast<MathEnum>( _math->getValueAtTime(time) ),
                      getFocusValue(time, renderScale, depth, depthChannel),
                      (std::max)( 0., _depthOfFocus->getValueAtTime(time) ),
                      sizeAt(time),
                      levels );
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
// dimension is the blur radius r (see kParamAspectRatioHint): the aspect ratio is clamped to
// [kAspectRatioMin, 1/kAspectRatioMin] (0 or less is a vertical line, as in DefocusCImg), and NaN
// is 1.
OfxPointD
aspectRadius(const OfxPointD& r,
             double aspect)
{
    if ( std::isnan(aspect) ) {
        return r;
    }
    aspect = (std::max)( kAspectRatioMin, (std::min)(aspect, 1. / kAspectRatioMin) );

    return { r.x * (std::min)(1., aspect), r.y * (std::min)(1., 1. / aspect) };
}

// The render window padding, in pixels at the render scale, for the maximum blur radius maxRadius
// (Maximum Size), on pixels of aspect ratio par, for a filter of aspect ratio aspect (see
// renderPadding()). The render and getRegionsOfInterest() use it both. With ZDEFOCUS_NK_COMPAT, it
// also covers the Disc kernel of that radius, whose soft edge reaches past the blur padding along
// the larger axis of a filter of large Aspect Ratio (see discPadding()).
OfxPointI
zdefocusPadding(double maxRadius,
                const OfxPointD& renderScale,
                double par,
                double aspect)
{
    const OfxPointI pad = renderPadding(maxRadius, renderScale, par);
#ifdef ZDEFOCUS_NK_COMPAT
    const OfxPointI disc = discPadding( aspectRadius(pixelRadius( (std::max)(0., maxRadius), renderScale, par ), aspect) );

    return { (std::max)(pad.x, disc.x), (std::max)(pad.y, disc.y) };
#else
    (void)aspect;

    return pad;
#endif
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
    const double size = sizeAt(time);
    const double maxRadius = _maxSize->getValueAtTime(time);
    const KernelLevels levels = getLevels(time);
    const BlurModel blurModel = getBlurModel(time, args.renderScale, depth, depthChannel, levels);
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
    const double shape = filterShapeAt(time);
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
    // the Gaussian and the blend are truncated at the radius
    const bool disc = (aperture != eApertureGaussian) && (aperture != eApertureBlend);
#ifdef ZDEFOCUS_NK_COMPAT
    // the reference's soft edge, at the pixel centers (in pixels at full resolution), reaches past
    // the radius, farther along the larger axis of a thin disc (see discReach())
    const OfxPointD reach = discBlurReach(radius.x, radius.y);
    const OfxPointD margin = disc ? OfxPointD{ (std::max)(0., reach.x - radius.x), (std::max)(0., reach.y - radius.y) } : OfxPointD{0., 0.};
#else
    // the Disc's coverage reaches up to half an output pixel beyond the radius along the smaller
    // axis (see kDiscEdgeInset)
    const double reach = 0.5;
    const OfxPointD margin = disc ? OfxPointD{reach / args.renderScale.x, reach / args.renderScale.y} : OfxPointD{0., 0.};
#endif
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
            } else if ( ( std::abs(px) <= radius.x + margin.x ) && ( std::abs(py) <= radius.y + margin.y ) ) {
                const double dist = std::hypot(px / radius.x, py / radius.y); // 1 at the radius
                switch (aperture) {
                case eApertureGaussian:
                    w = std::exp(-4. * dist * dist);
                    break;
                case eApertureBlend:
                    w = blendWeight(dist, shape);
                    break;
                default: { // the disc, with its edge kDiscEdgeInset inside the radius (see apertureBlur())
                    // the coverage of the output pixel, of half sizes (hx, hy) at full resolution
                    const double f = ( (std::max)(radius.x, radius.y) - kDiscEdgeInset ) / (std::max)(radius.x, radius.y);
#ifdef ZDEFOCUS_NK_COMPAT
                    // the reference's soft edge, at the pixel center (ZDefocus-compat.md, section 2.1)
                    w = discEdgeWeight(px, py, radius.x * f, radius.y * f);
#else
                    const double hx = 0.5 / args.renderScale.x;
                    const double hy = 0.5 / args.renderScale.y;
                    w = ellipseCoverage(px - hx, px + hx, py - hy, py + hy, radius.x * f, radius.y * f) / (4. * hx * hy);
#endif
                    break;
                }
                }
            }
            for (int c = 0; c < nComps; ++c) {
                d[c] = static_cast<float>(w);
            }
        }
    }
}

// The blur radii (in pixels) of the kernel of slice k (see levelBlurRadius()), with the aperture
// aperture, on pixels of aspect ratio par, for a filter of aspect ratio aspect (see
// aspectRadius()). The Image filter keeps the shape of the Filter in pixels (which have the same
// aspect ratio as the Source's), so its radius is the same number of pixels along x and y.
OfxPointD
slicePixelRadius(const KernelLevels& levels,
                 int k,
                 ApertureEnum aperture,
                 const OfxPointD& renderScale,
                 double par,
                 double aspect)
{
    const double rk = levelBlurRadius(levels, k);

    return (aperture == eApertureImage) ? pixelRadius(rk, renderScale, 1.) : aspectRadius(pixelRadius(rk, renderScale, par), aspect);
}

// Blur each non-empty slice (sliceBox, see sliceBoxes()) and merge it over result, from far (most
// negative) to near, so that the nearer slices occlude the farther ones. The last channel of
// result accumulates the slice masks (merged over), which writeOutput() divides by: this fills
// the holes left in the far slices by the near slices, which would otherwise produce dark halos
// around in-focus foreground objects. Returns false if the effect was aborted.
bool
defocusSlices(const SliceContext& ctx,
              const KernelLevels& levels,
              const std::vector<OfxRectI>& sliceBox,
              double par,
              double aspect,
              CImg<cimgpix_t>& result,
              const ImageEffect& effect)
{
    const int slices = levels.count();
    CImg<cimgpix_t> layer; // the work buffer of the slices
    for (int k = -slices; k <= slices; ++k) {
        const OfxRectI& box = sliceBox[k + slices];
        if (box.x1 >= box.x2) {
            continue; // empty slice
        }
        if ( effect.abort() ) {
            return false;
        }
        const OfxPointD radius = slicePixelRadius(levels, k, ctx.aperture, ctx.renderScale, par, aspect);
        if ( !blurAndMergeSlice(ctx, k, radius, box, layer, result, effect) ) {
            return false;
        }
    }

    return true;
}

ApertureChoice
ZDefocusPlugin::getAperture(const RenderArguments &args,
                            int nComps)
{
    const double time = args.time;
    // in draft mode or proxy mode, always use the Gaussian aperture
    const bool draft = args.renderQualityDraft || isProxyScale(args.renderScale);
    ApertureChoice choice{ draft ? eApertureGaussian : discAperture( filterShapeAt(time) ), ImageFilter() };

    if (draft) {
        return choice;
    }
    const FilterTypeEnum filterType = static_cast<FilterTypeEnum>( _filterType->getValueAtTime(time) );
    if (filterType == eFilterTypeImage) {
        // without a usable Filter image, the Disc filter
        choice.image = getImageFilter(args, nComps);
        if ( !choice.image.empty() ) {
            choice.aperture = eApertureImage;
        }
    } else if (filterType == eFilterTypeBladed) {
        choice.aperture = eApertureBladed;
    }

    return choice;
}

OutputMix
ZDefocusPlugin::getOutputMix(double time,
                             const Image* mask) const
{
    return OutputMix{ _mix->getValueAtTime(time), mask, _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time),
                      { _processR->getValueAtTime(time), _processG->getValueAtTime(time), _processB->getValueAtTime(time),
                        _processA->getValueAtTime(time) } };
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
    if (output == eOutputResult) {
        renderResult(args, *src, depth.get(), *dst);
    } else {
        renderSetup(args, output, *src, depth.get(), *dst);
    }
} // ZDefocusPlugin::render

// The stages of the Result output (ZDefocus.md describes each one): load the Source, give each
// pixel its slice coordinate from the Depth, apply the Gamma Correction and the Bloom, blur and
// merge the slices from far to near, and write the merged result, normalized by its coverage.
void
ZDefocusPlugin::renderResult(const RenderArguments &args,
                             const Image& src,
                             const Image* depth,
                             Image& dst)
{
    const double time = args.time;
    const int nComps = dst.getPixelComponentCount();
    const CImgKernelChannelEnum depthChannel = static_cast<CImgKernelChannelEnum>( _depthChannel->getValueAtTime(time) );
    const KernelLevels levels = getLevels(time);
    const ApertureChoice aperture = getAperture(args, nComps);
    const BladedFilter bladed = getBladedFilter(time);
    const BlurModel blurModel = getBlurModel(time, args.renderScale, depth, depthChannel, levels);
    auto_ptr<const Image> mask( ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip->isConnected() ) ?
                                _maskClip->fetchImage(time) : nullptr );
    if ( mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
    }
    const OutputMix mix = getOutputMix( time, mask.get() );

    // the rendered pixels: the render window within the Source (outside of it, black)
    OfxRectI outRect;
    if ( !Coords::rectIntersection(args.renderWindow, src.getBounds(), &outRect) ) {
        return;
    }
    // The region to process: the rendered pixels, padded by the maximum blur size, so that it
    // contains the kernel of every rendered pixel. Outside of the Source, its edge pixels are
    // repeated, with their depth (edge-repeat boundary conditions): the image edges are neither
    // darkened nor brightened, and the masks of the near slices do not fall below 1 there (the
    // far slices would show through).
    const double par = clipPAR(_srcClip);
    const OfxPointI pad = zdefocusPadding(_maxSize->getValueAtTime(time), args.renderScale, par, _aspectRatio->getValueAtTime(time));
    const OfxRectI procRect = { outRect.x1 - pad.x, outRect.y1 - pad.y, outRect.x2 + pad.x, outRect.y2 + pad.y };
    const int W = procRect.x2 - procRect.x1;
    const int H = procRect.y2 - procRect.y1;

    // 1. the premultiplied Source and the slice coordinate of each pixel
    const OfxRectI srcEdges = sourceEdges(src);
    CImg<cimgpix_t> img = loadPremultiplied(src, procRect, srcEdges);
    const CImg<float> sliceCoord = sliceCoordinates(depth, procRect, srcEdges, depthChannel, blurModel);
    // 2. the Gamma Correction and the Bloom, before the blur
    const bool gamma = _bloomGamma->getValueAtTime(time);
    if (gamma) {
        applyGammaCorrection(img);
    }
    if ( _bloom->getValueAtTime(time) ) {
        applyBloom( img, sliceCoord, bloomFactors( levels, _maxSize->getValueAtTime(time), _bloomGain->getValueAtTime(time) ),
                    _bloomThreshold->getValueAtTime(time) );
    }
    // 3. blur and merge the slices. Pixels outside of the processed region are zero for all
    // apertures: only the processed pixels that are not rendered read them.
    const SliceContext context{ img, sliceCoord, {0, 0, W, H}, LayerChannels{nComps}, aperture.aperture, aperture.image,
                                filterShapeAt(time), &bladed, args.renderScale,
                                _fillForeground->getValueAtTime(time), _blurInside->getValueAtTime(time) };
    CImg<cimgpix_t> result(W, H, 1, nComps + 1, 0.f);
    try {
        // Register this effect so that CImg's abort test (cimg_abort_test, see CImgFilter.h)
        // can stop the long convolutions when the host aborts the render.
        // This plugin has two inputs and its own render loop, so it cannot use CImgFilterPluginHelper,
        // which does the same thing around its render() call. The scope ends with the try block,
        // also on any exception.
        const CImgAbortScope abortScope(this);
        if ( !defocusSlices(context, levels, sliceBoxes( sliceCoord, levels.count() ), par, _aspectRatio->getValueAtTime(time),
                            result, *this) ) {
            return;
        }
    } catch (CImgAbortException&) {
        return;
    }
    // 4. the output, normalized by the coverage
    writeOutput(result, procRect, outRect, src.getPreMultiplication(), gamma, src, mix, dst);
} // ZDefocusPlugin::renderResult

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
    const bool noBlur = (sizeAt(time) == 0.) ||
                        (_maxSize->getValueAtTime(time) <= kLevelMinRadius);
    const bool noChange = noBlur && !_blurInside->getValueAtTime(time) && !_bloom->getValueAtTime(time) &&
                          !_bloomGamma->getValueAtTime(time);
    const bool noProcess = !_processR->getValueAtTime(time) && !_processG->getValueAtTime(time) &&
                           !_processB->getValueAtTime(time) && !_processA->getValueAtTime(time);
    if ( !_depthClip->isConnected() || noChange || noProcess || !(_mix->getValueAtTime(time) > 0.) ) { // NaN too, as OutputMix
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
    // same padding as in renderResult(), converted from pixels to canonical coordinates
    const double par = clipPAR(_srcClip);
    const OfxPointI pad = (output == eOutputResult) ? zdefocusPadding(_maxSize->getValueAtTime(time), args.renderScale, par, _aspectRatio->getValueAtTime(time)) : OfxPointI{0, 0};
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
    _filterChannel->setEnabled( image && !_useInputChannels->getValue() );
    _useInputChannels->setEnabled(image);
    _imageFilter->setEnabled(image);
    _clampImageFilter->setEnabled(image);
    _filterShape->setEnabled(filterType == eFilterTypeDisc);
    _aspectRatio->setEnabled(filterType != eFilterTypeImage);
    _bladed.setEnabled(bladed);
    _bloomThreshold->setEnabled(bloom);
    _bloomGain->setEnabled(bloom);
}

void
ZDefocusPlugin::changedParam(const InstanceChangedArgs & /*args*/,
                             const std::string &paramName)
{
    if ( (paramName == kParamUseFocusPoint) || (paramName == kParamOutput) || (paramName == kParamAutoLayerSpacing) ||
         (paramName == kParamBokehFilter) || (paramName == kParamCatadioptric) ||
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
        DoubleParamDescriptor* param = defineDouble(desc, page, kParamFocus, kParamFocusLabel, kParamFocusHint, 0., -DBL_MAX, DBL_MAX, 0., 1.);
        param->setIncrement(0.1);
    }
    defineBoolean(desc, page, kParamUseFocusPoint, kParamUseFocusPointLabel, kParamUseFocusPointHint, false);
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamFocusPoint);
        param->setLabel(kParamFocusPointLabel);
        param->setHint(kParamFocusPointHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        ofxsSetDefaultCoordinateSystemNormalised(*param); // see ofxsParamHelpers.h (#66)
        param->setDefault(0.5, 0.5);
        param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
        if ( param->getHostHasNativeOverlayHandle() ) {
            param->setUseHostNativeOverlayHandle(true);
        }
        addToPage(page, param);
    }
    defineDouble(desc, page, kParamDepthOfFocus, kParamDepthOfFocusLabel, kParamDepthOfFocusHint, 0., -DBL_MAX, DBL_MAX, 0., 1.);
    defineBoolean(desc, page, kParamBlurInside, kParamBlurInsideLabel, kParamBlurInsideHint, true);
    defineDouble(desc, page, kParamSize, kParamSizeLabel, kParamSizeHint, 5., -DBL_MAX, DBL_MAX, 1., 100.);
    defineDouble(desc, page, kParamMaxSize, kParamMaxSizeLabel, kParamMaxSizeHint, 10., 1., 1000., 1., 100.);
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
    defineDouble(desc, page, kParamLayerCurve, kParamLayerCurveLabel, kParamLayerCurveHint, 1., -DBL_MAX, DBL_MAX, 0., 5.);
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
    defineImageFilterParams(desc, page, kParamUseInputChannelsHint);
    defineDouble(desc, page, kParamFilterShape, kParamFilterShapeLabel, kParamFilterShapeHint, 1., 0., DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamAspectRatio, kParamAspectRatioLabel, kParamAspectRatioHint, 1., -DBL_MAX, DBL_MAX, 0.5, 2.);
    defineBladedParams(desc, page);
    defineBoolean(desc, page, kParamBloomGamma, kParamBloomGammaLabel, kParamBloomGammaHint, false);
    defineBoolean(desc, page, kParamBloom, kParamBloomLabel, kParamBloomHint, false);
    defineDouble(desc, page, kParamBloomThreshold, kParamBloomThresholdLabel, kParamBloomThresholdHint, 0.8, -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamBloomGain, kParamBloomGainLabel, kParamBloomGainHint, 2., -DBL_MAX, DBL_MAX, 1., 4.);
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
