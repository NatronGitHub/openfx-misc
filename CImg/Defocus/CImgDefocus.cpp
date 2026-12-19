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
 * OFX DefocusCImg plugin.
 *
 * A lens blur of the whole image: the image is convolved with one aperture (the Disc, a
 * Gaussian, the Bladed filter or a kernel image), the same everywhere. The apertures are those of
 * ZDefocusCImg (CImgAperture.h), which blurs each depth layer with its own size.
 */

#include <cmath>
#include <cassert>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <algorithm>

#include "ofxsImageEffect.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsCopier.h" // fillBlack
#include "ofxsMaskMix.h"
#include "ofxsThreadSuite.h" // ofxsPinOpenMPRuntime
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

#include "CImgFilter.h" // CImg.h, with the abort mechanism used by all CImg plugins
#include "CImgFFTConvolve.h" // FFT convolution, shared with ConvolveCImg
#include "CImgAperture.h" // the apertures, shared with ZDefocusCImg

using namespace OFX;
using namespace cimg_library;
using namespace CImgAperture;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "DefocusCImg"
#define kPluginGrouping      "Filter"
#define kPluginDescription \
    "Blur the image with the aperture of an out-of-focus lens (the bokeh): a disc, a Gaussian, a polygonal iris " \
    "(Bladed), or a kernel image given by the Filter input (for example made with the DiscBlades generator).\n" \
    "The blur is the same over the whole image. ZDefocusCImg, which has the same apertures (with another Disc), " \
    "blurs each pixel by its distance to the focus plane, from a depth map.\n" \
    "The image is blurred premultiplied (an unpremultiplied RGBA input is premultiplied before the blur and " \
    "unpremultiplied after it), and its edge pixels are repeated outside of it. The region of definition grows by " \
    "the blur radius, but its sides that are within the format stay within it.\n" \
    "Uses the 'convolve' function from the CImg library, and pocketfft (or FFTW) for the large kernels.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginIdentifier    "net.sf.cimg.CImgDefocus"
// History:
// version 1.0: initial version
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

// The largest blur radii: canonical (as ZDefocusCImg's Maximum Size), and in pixels (whatever
// the pixel aspect ratio and the render scale, so that the kernel and the padded render window
// sizes stay within an int).
constexpr double kMaxRadius = 1000.;
constexpr double kMaxPixelRadius = 100000.;

#define kClipFilter "Filter"
#define kClipFilterHint "Filter kernel (bokeh), used if 'Filter Type' is 'Image', for example made with the DiscBlades generator. The kernel is the Filter Channel (or each channel, with Use Input Channels) within the Filter's region of definition, centered on its center. If not connected or empty, the Disc filter is used."
#define kClipMask "Mask"

#define kParamDefocus "defocus"
#define kParamDefocusLabel "Defocus"
#define kParamDefocusHint "The blur radius, in canonical coordinates: pixels at full resolution along the vertical axis (along the horizontal axis, the radius in pixels is divided by the pixel aspect ratio, so that the blur is round on the displayed image). It is the distance from the center of a point's blur to its edge: the Disc of radius r is 2*ceil(r) + 1 pixels wide, and the Disc of radius 1 is a 3x3 box. A negative Defocus is its magnitude. The radii (with Aspect Ratio and Scaling) are at most 1000."

#define kParamAspectRatio "ratio"
#define kParamAspectRatioLabel "Aspect Ratio"
#define kParamAspectRatioHint "Width over height of the filter: the horizontal radius is Defocus times Aspect Ratio (above 1, the filter is wider; below 1, narrower), and the vertical radius is Defocus. 0 or less gives a vertical line."

#define kParamScale "scale"
#define kParamScaleLabel "Scaling"
#define kParamScaleHint "A multiplier of the horizontal and vertical radii, on top of Defocus and Aspect Ratio; a negative value is its magnitude. The radii are at most 1000."

#define kParamQuality "quality"
#define kParamQualityLabel "Quality"
#define kParamQualityHint "The rows of the Source that the Disc filter at Filter Shape 1 uses: below twice Quality (the vertical radius, in pixels), every row; from twice Quality on, one row in n = floor(radius/Quality), whose blur is weighted so that a constant image stays constant. Lower values are faster, and leave horizontal bands on the small details. Below 1, Quality is 1. The other filters (the Gaussian and the blends of Filter Shape below 1, Bladed and Image) use every row."

#define kParamMethod "method"
#define kParamMethodLabel "Method"
#define kParamMethodHint "How large filters are computed."
#define kParamMethodOptionAccelerated "Accelerated", "Large filters use the FFT, which is faster, but its rounding leaves tiny values (of the order of 1e-7 times the image values) where the blur is zero, which matter only to comparisons such as 'red == 0'.", "accelerated"
#define kParamMethodOptionFullPrecision "Full Precision", "No FFT: exact zeros, slower with large filters.", "fullprecision"
enum MethodEnum
{
    eMethodAccelerated = 0,
    eMethodFullPrecision,
};

#define kParamBokehFilter "filterType"
#define kParamBokehFilterLabel "Filter Type"
#define kParamBokehFilterHint "The aperture (the blur kernel, or bokeh)."
#define kParamBokehFilterOptionDisc "Disc", "A disc, or a Gaussian, or a blend of both (see 'Filter Shape').", "disc"
#define kParamBokehFilterOptionBladed "Bladed", "A polygonal iris, as the blades of a camera diaphragm make (see 'Blades' to 'Catadioptric'). The radius of its corners is the blur radius plus one pixel.", "bladed"
#define kParamBokehFilterOptionImage "Image", "The kernel given by the Filter input (see 'Filter Channel' to 'Clamp Image Filter'), resized so that its larger dimension is twice the blur radius (Aspect Ratio and Scaling stretch it, but not the pixel aspect ratio: the Filter has the pixels of the Source). Large kernels use the FFT, which is slower than Disc. If the Filter input is not connected or empty, or its Filter Channel is zero everywhere (such as the alpha of an RGB Filter), Disc is used.", "image"
enum FilterTypeEnum
{
    eFilterTypeDisc = 0,
    eFilterTypeBladed,
    eFilterTypeImage,
};

#define kParamFilterShape "filterShape"
#define kParamFilterShapeLabel "Filter Shape"
#define kParamFilterShapeHint "Shape of the Disc filter: 1 is a flat disc whose rows end with a partially covered pixel; its four quarters are one pixel apart, so that the disc of radius r is 2*ceil(r) + 1 pixels wide. 0 is a Gaussian of standard deviation radius/sqrt(8), truncated at the radius horizontally and vertically (at the radius, this Gaussian is exp(-4) = 1.8 percent of its peak). In between, the kernel is flat up to Filter Shape times the radius, and falls off as the Gaussian beyond it."

#define kParamUseInputChannelsHint "Blur each channel of the Source with the same channel of the Filter (R with R, G with G, and so on), for a colored bokeh."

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

// The aperture of the Disc filter of Filter Shape shape: the span disc at 1, the Gaussian at 0,
// and their blend in between.
ApertureEnum
discAperture(double shape)
{
    if ( !(shape > 0.) ) {
        return eApertureGaussian;
    }

    return (shape < 1.) ? eApertureBlend : eApertureSpanDisc;
}

// The number of pixels of the output beyond the Source, on each side, for the blur radii r (in
// pixels) of the aperture: the half-width of its kernel (the Image filter's is at most its padding).
OfxPointI
kernelReach(ApertureEnum aperture,
            const OfxPointD& r)
{
    switch (aperture) {
    case eApertureSpanDisc:
        return { static_cast<int>( std::ceil(r.x) ), static_cast<int>( std::ceil(r.y) ) };
    case eApertureGaussian:
    case eApertureBlend:
        return { static_cast<int>( std::floor(r.x) ), static_cast<int>( std::floor(r.y) ) };
    case eApertureBladed: // the corners are at r + 1 (see bladedBlur())
        return { static_cast<int>( std::ceil(r.x + 0.5) ), static_cast<int>( std::ceil(r.y + 0.5) ) };
    case eApertureDisc:
    case eApertureImage:
        break;
    }

    return { blurPadding(r.x), blurPadding(r.y) };
}

/** @brief The plugin that does our work */
class DefocusPlugin
    : public ImageEffect
{
public:
    explicit DefocusPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip( fetchClip(kOfxImageEffectOutputClipName) )
        , _srcClip( fetchClip(kOfxImageEffectSimpleSourceClipName) )
        , _filterClip( fetchClip(kClipFilter) )
        , _maskClip( fetchClip(kClipMask) )
        , _processR( fetchBooleanParam(kParamProcessR) )
        , _processG( fetchBooleanParam(kParamProcessG) )
        , _processB( fetchBooleanParam(kParamProcessB) )
        , _processA( fetchBooleanParam(kParamProcessA) )
        , _defocus( fetchDoubleParam(kParamDefocus) )
        , _aspectRatio( fetchDoubleParam(kParamAspectRatio) )
        , _scale( fetchDouble2DParam(kParamScale) )
        , _quality( fetchIntParam(kParamQuality) )
        , _method( fetchChoiceParam(kParamMethod) )
        , _filterType( fetchChoiceParam(kParamBokehFilter) )
        , _filterShape( fetchDoubleParam(kParamFilterShape) )
        , _filterChannel( fetchChoiceParam(kParamFilterChannel) )
        , _useInputChannels( fetchBooleanParam(kParamUseInputChannels) )
        , _imageFilter( fetchChoiceParam(kParamImageFilter) )
        , _clampImageFilter( fetchBooleanParam(kParamClampImageFilter) )
        , _bladed(*this)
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
        assert(_filterClip && _maskClip);
        assert(_processR && _processG && _processB && _processA && _defocus && _aspectRatio && _scale && _quality && _method && _filterType &&
               _filterShape && _filterChannel && _useInputChannels && _imageFilter && _clampImageFilter && _maskInvert &&
               _maskFringe && _mix);

        updateGUI();
    }

private:
    void render(const RenderArguments &args) OVERRIDE FINAL;
    bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    void updateGUI();

    // the blur radii, in pixels at the render scale renderScale, of the Source pixels of aspect
    // ratio par (the Image filter ignores par: imageFilter)
    OfxPointD blurRadius(double time, const OfxPointD& renderScale, double par, bool imageFilter) const;

    // the aperture of the Disc and Bladed filters at the given time (the Image filter, if it is
    // used, is known at render time)
    ApertureEnum aperture(double time) const;

    // the ImageEffect owns these
    Clip* _dstClip;
    Clip* _srcClip;
    Clip* _filterClip;
    Clip* _maskClip;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    DoubleParam* _defocus;
    DoubleParam* _aspectRatio;
    Double2DParam* _scale;
    IntParam* _quality;
    ChoiceParam* _method;
    ChoiceParam* _filterType;
    DoubleParam* _filterShape;
    ChoiceParam* _filterChannel;
    BooleanParam* _useInputChannels;
    ChoiceParam* _imageFilter;
    BooleanParam* _clampImageFilter;
    BladedParams _bladed;
    BooleanParam* _maskApply; // only on hosts where the Mask input always looks connected
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
    DoubleParam* _mix;
};


// v within [0, maxRadius] (NaN gives 0)
inline double
clampRadius(double v,
            double maxRadius = DBL_MAX)
{
    return (v > 0.) ? (std::min)(v, maxRadius) : 0.;
}

OfxPointD
DefocusPlugin::blurRadius(double time,
                          const OfxPointD& renderScale,
                          double par,
                          bool imageFilter) const
{
    // the params have no hard range, as the reference's knobs: a negative Defocus or Scaling is its magnitude, as
    // in the reference's render, and an Aspect Ratio of 0 or less is 0 (a vertical line)
    const double defocus = clampRadius( std::fabs( _defocus->getValueAtTime(time) ) );
    const double aspect = clampRadius( _aspectRatio->getValueAtTime(time) );
    const OfxPointD scale = _scale->getValueAtTime(time);
    // the canonical radii, then the radii in pixels, which also keeps them within an int
    const double rx = clampRadius(defocus * aspect * clampRadius( std::fabs(scale.x) ), kMaxRadius);
    const double ry = clampRadius(defocus * clampRadius( std::fabs(scale.y) ), kMaxRadius);
    const OfxPointD r = pixelRadius(1., renderScale, imageFilter ? 1. : par);

    return { clampRadius(rx * r.x, kMaxPixelRadius), clampRadius(ry * r.y, kMaxPixelRadius) };
}

ApertureEnum
DefocusPlugin::aperture(double time) const
{
    switch ( static_cast<FilterTypeEnum>( _filterType->getValueAtTime(time) ) ) {
    case eFilterTypeBladed:
        return eApertureBladed;
    case eFilterTypeImage:
        return eApertureImage;
    case eFilterTypeDisc:
        break;
    }

    return discAperture( _filterShape->getValueAtTime(time) );
}

void
DefocusPlugin::render(const RenderArguments &args)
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
    // the images are float: clear the message of cimgThrowBitDepthUnsupported() if a previous
    // render posted it (the Filter image is checked below, in fetchImageFilter())
    clearPersistentMessage();

    fillBlack(*this, renderWindow, args.renderScale, dst.get());
    if ( !src.get() ) {
        return;
    }

    // the aperture and its radii in pixels
    ApertureEnum aperture = this->aperture(time);
    ImageFilter image;
    if (aperture == eApertureImage) {
        image = fetchImageFilter( *this, _filterClip, args, nComps, _filterChannel->getValueAtTime(time),
                                  _useInputChannels->getValueAtTime(time), _imageFilter->getValueAtTime(time),
                                  _clampImageFilter->getValueAtTime(time) );
        if ( image.empty() ) {
            aperture = discAperture( _filterShape->getValueAtTime(time) );
        }
    }
    const BladedFilter bladed = _bladed.filter(time);
    const double par = clipPAR(_srcClip);
    const OfxPointD radius = blurRadius(time, args.renderScale, par, aperture == eApertureImage);

    // the mask and the mix
    auto_ptr<const Image> mask( ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip->isConnected() ) ?
                                _maskClip->fetchImage(time) : nullptr );
    if ( mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
    }
    const OutputMix mix{ _mix->getValueAtTime(time), mask.get(), _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time),
                         { _processR->getValueAtTime(time), _processG->getValueAtTime(time), _processB->getValueAtTime(time),
                           _processA->getValueAtTime(time) } };

    // The region to process: the render window (the RoD is the Source's grown by the blur, see
    // getRegionOfDefinition()), padded by the blur radius, so that it contains the kernel of
    // every rendered pixel. Outside of the Source, its edge pixels are repeated: the image edges
    // are neither darkened nor brightened. The last channel is the coverage, 1 everywhere before
    // the blur (writeOutput() divides by it, see LayerChannels).
    const OfxRectI& outRect = renderWindow;
    const OfxRectI procRect = { outRect.x1 - blurPadding(radius.x), outRect.y1 - blurPadding(radius.y),
                                outRect.x2 + blurPadding(radius.x), outRect.y2 + blurPadding(radius.y) };
    CImg<cimgpix_t> img = loadPremultiplied( *src, procRect, sourceEdges(*src) );
    img.channels(0, nComps);
    img.get_shared_channel(nComps).fill(1.f);
    // Quality, for the span Disc only (after the Image filter's fallback, above): from twice
    // Quality on, only the rows y of the Source where y is a multiple of rowStep, all channels and
    // the coverage (so that writeOutput() normalizes each pixel by the weights of the rows it
    // uses). The other apertures blur every row: their kernels would not skip the others, and
    // with Use Input Channels the coverage (the Filter Channel's kernel) would not weigh the
    // sampled rows as each channel's kernel does.
    const int quality = (std::max)( 1, _quality->getValueAtTime(time) );
    const int rowStep = (aperture == eApertureSpanDisc) ?
                        (std::max)( 1, static_cast<int>( std::floor(radius.y / quality) ) ) : 1;
    if (rowStep > 1) {
        cimg_forY(img, y) {
            if ( (procRect.y1 + y) % rowStep != 0 ) {
                cimg_forXC(img, x, c) {
                    img(x, y, 0, c) = 0.f;
                }
            }
        }
    }
    const bool allowFFT = ( _method->getValueAtTime(time) == eMethodAccelerated );
    try {
        // Register this effect so that CImg's abort test (cimg_abort_test, see CImgFilter.h)
        // can stop the long convolutions when the host aborts the render. This plugin has two
        // inputs and its own render loop, so it cannot use CImgFilterPluginHelper, which does the
        // same thing around its render() call. The scope ends with the try block, also on any
        // exception.
        const CImgAbortScope abortScope(this);
        if ( !apertureBlur(img, aperture, image, _filterShape->getValueAtTime(time), &bladed, radius.x, radius.y, *this,
                           allowFFT, rowStep, procRect.y1) ) {
            return;
        }
    } catch (CImgAbortException&) {
        return;
    }

    writeOutput(img, procRect, outRect, src->getPreMultiplication(), /*gamma=*/false, *src, mix, *dst);
} // DefocusPlugin::render

bool
DefocusPlugin::isIdentity(const IsIdentityArguments &args,
                          Clip * &identityClip,
                          double & /*identityTime*/,
                          int& /*view*/,
                          std::string& /*plane*/)
{
    const double time = args.time;
    const OfxPointD radius = blurRadius(time, args.renderScale, clipPAR(_srcClip), false);
    const bool noBlur = !(radius.x > 0.) && !(radius.y > 0.);
    const bool noProcess = !_processR->getValueAtTime(time) && !_processG->getValueAtTime(time) &&
                           !_processB->getValueAtTime(time) && !_processA->getValueAtTime(time);
    if ( noBlur || noProcess || !(_mix->getValueAtTime(time) > 0.) ) { // NaN too, as OutputMix
        identityClip = _srcClip;

        return true;
    }

    return false;
}

bool
DefocusPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                     OfxRectD &rod)
{
    if ( !_srcClip->isConnected() ) {
        return false;
    }
    // the Source RoD, grown by the half-width of the kernel (in pixels at full resolution); an
    // infinite side stays infinite
    const double time = args.time;
    const double par = clipPAR(_srcClip);
    const ApertureEnum aperture = this->aperture(time);
    const OfxPointD one = {1., 1.};
    OfxPointI reach = kernelReach( aperture, blurRadius(time, one, par, aperture == eApertureImage) );
    if (aperture == eApertureImage) {
        // render() falls back to the Disc if the Filter is not connected, empty or zero, and the
        // Disc's horizontal radius depends on the pixel aspect ratio, unlike the Image filter's
        const OfxPointI disc = kernelReach( discAperture( _filterShape->getValueAtTime(time) ), blurRadius(time, one, par, false) );
        reach = { (std::max)(reach.x, disc.x), (std::max)(reach.y, disc.y) };
    }
    const double dx = reach.x * par;
    const double dy = reach.y;
    const OfxRectD srcRoD = _srcClip->getRegionOfDefinition(time);
    rod = srcRoD;
    if (rod.x1 > kOfxFlagInfiniteMin) {
        rod.x1 -= dx;
    }
    if (rod.x2 < kOfxFlagInfiniteMax) {
        rod.x2 += dx;
    }
    if (rod.y1 > kOfxFlagInfiniteMin) {
        rod.y1 -= dy;
    }
    if (rod.y2 < kOfxFlagInfiniteMax) {
        rod.y2 += dy;
    }
#ifdef OFX_EXTENSIONS_NATRON
    // The sides of the Source RoD that are within the Source format (if the host gives one) stay
    // within it: the blur does not spread beyond the format, unless the Source already does.
    OfxRectI format;
    _srcClip->getFormat(format);
    if ( !Coords::rectIsEmpty(format) ) {
        OfxRectD f;
        Coords::toCanonical(format, one, par, &f);
        if (srcRoD.x1 >= f.x1) {
            rod.x1 = (std::max)(rod.x1, f.x1);
        }
        if (srcRoD.x2 <= f.x2) {
            rod.x2 = (std::min)(rod.x2, f.x2);
        }
        if (srcRoD.y1 >= f.y1) {
            rod.y1 = (std::max)(rod.y1, f.y1);
        }
        if (srcRoD.y2 <= f.y2) {
            rod.y2 = (std::min)(rod.y2, f.y2);
        }
    }
#endif

    return true;
}

void
DefocusPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                    RegionOfInterestSetter &rois)
{
    const double time = args.time;
    const bool image = (aperture(time) == eApertureImage);
    // the blur padding of render(), converted from pixels to canonical coordinates (the larger of
    // the Image filter's and the others', since the Image filter may fall back to the Disc)
    const double par = clipPAR(_srcClip);
    const OfxPointD r = blurRadius(time, args.renderScale, par, false);
    const OfxPointD ri = blurRadius(time, args.renderScale, par, true);
    const double padX = blurPadding( (std::max)(r.x, ri.x) ) * par / args.renderScale.x;
    const double padY = blurPadding( (std::max)(r.y, ri.y) ) / args.renderScale.y;
    OfxRectD roi = args.regionOfInterest;
    roi.x1 -= padX;
    roi.x2 += padX;
    roi.y1 -= padY;
    roi.y2 += padY;
    rois.setRegionOfInterest(*_srcClip, roi);
    // The Image filter needs the whole Filter image. Else, the Filter is not used: set an empty
    // RoI, since the default RoI is the output RoI ("The default RoI is simply the value passed in
    // on the kOfxImageEffectPropRegionOfInterest inArgs property set"), so that the host does not
    // render the kernel generator for nothing.
    OfxRectD filterRoI = {0., 0., 0., 0.};
    if ( image && _filterClip->isConnected() ) {
        OfxPointD formatCenter;
        cimgGetFilterRoD(*this, _filterClip, time, &filterRoI, &formatCenter);
    }
    rois.setRegionOfInterest(*_filterClip, filterRoI);
}

void
DefocusPlugin::updateGUI()
{
    const FilterTypeEnum filterType = static_cast<FilterTypeEnum>( _filterType->getValue() );
    const bool image = (filterType == eFilterTypeImage);

    _filterShape->setEnabled(filterType == eFilterTypeDisc);
    _filterChannel->setEnabled( image && !_useInputChannels->getValue() );
    _useInputChannels->setEnabled(image);
    _imageFilter->setEnabled(image);
    _clampImageFilter->setEnabled(image);
    _bladed.setEnabled(filterType == eFilterTypeBladed);
}

void
DefocusPlugin::changedParam(const InstanceChangedArgs & /*args*/,
                            const std::string &paramName)
{
    if ( (paramName == kParamBokehFilter) || (paramName == kParamCatadioptric) || (paramName == kParamUseInputChannels) ) {
        updateGUI();
    }
}

mDeclarePluginFactory(DefocusPluginFactory, {ofxsThreadSuiteCheck(); cimgFFTLoad();}, {});

void
DefocusPluginFactory::describe(ImageEffectDescriptor &desc)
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
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
DefocusPluginFactory::describeInContext(ImageEffectDescriptor &desc,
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

    // the params, in the order of the reference node's knobs (tests/nuke/test_param_order.py),
    // with the aperture params after its Method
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
    defineDouble(desc, page, kParamDefocus, kParamDefocusLabel, kParamDefocusHint, 1., -DBL_MAX, DBL_MAX, 0., 100.);
    defineDouble(desc, page, kParamAspectRatio, kParamAspectRatioLabel, kParamAspectRatioHint, 1., -DBL_MAX, DBL_MAX, 0., 5.);
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamScale);
        param->setLabel(kParamScaleLabel);
        param->setHint(kParamScaleHint);
        param->setDoubleType(eDoubleTypeScale);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(1., 1., 10., 10.);
        param->setDefault(1., 1.);
        addToPage(page, param);
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamQuality);
        param->setLabel(kParamQualityLabel);
        param->setHint(kParamQualityHint);
        param->setRange(INT_MIN, INT_MAX);
        param->setDisplayRange(0, 20);
        param->setDefault(20);
        addToPage(page, param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamMethod);
        param->setLabel(kParamMethodLabel);
        param->setHint(kParamMethodHint);
        assert(param->getNOptions() == eMethodAccelerated);
        param->appendOption(kParamMethodOptionAccelerated);
        assert(param->getNOptions() == eMethodFullPrecision);
        param->appendOption(kParamMethodOptionFullPrecision);
        param->setDefault(eMethodAccelerated);
        addToPage(page, param);
    }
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
    defineDouble(desc, page, kParamFilterShape, kParamFilterShapeLabel, kParamFilterShapeHint, 1., 0., 1., 0., 1.);
    defineImageFilterParams(desc, page, kParamUseInputChannelsHint);
    defineBladedParams(desc, page);
    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/true);
} // DefocusPluginFactory::describeInContext

ImageEffect*
DefocusPluginFactory::createInstance(OfxImageEffectHandle handle,
                                     ContextEnum /*context*/)
{
    return new DefocusPlugin(handle);
}

static DefocusPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
