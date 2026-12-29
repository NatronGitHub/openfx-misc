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
 * OFX ColorTransfer plugin: match the colour statistics of B to those of A.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsClipPreferences.h"
#include "ofxsCoords.h"
#include "ofxsParamHelpers.h"
#include "ofxsRectangleInteract.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "ColorTransferOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Match the colours of B to those of A: each channel of B is shifted and scaled so that its mean and " \
    "standard deviation over the whole of B become those of the same channel of A inside the region of " \
    "interest (Bottom Left and Size).\n\n" \
    "Each channel x of B becomes mean(A) + (x - mean(B)) stddev(A) / stddev(B), where the standard " \
    "deviations are those of a sample (divided by the pixel count minus 1). A channel that is constant in " \
    "B is only shifted, by mean(A) - mean(B). The channels that A lacks (e.g. the alpha of an RGB image) " \
    "are left unchanged, and the NaN and infinite values are left out of the statistics.\n\n" \
    "To match a shot to a reference frame, connect the shot to B and the reference to A, and place the " \
    "region of interest on the part of A whose colours B should have. MatchGrade matches the colours " \
    "with a 3D grade instead."
#define kPluginIdentifier "net.sf.openfx.ColorTransfer"
// History:
// version 1.0: initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 0 // the statistics are those of whole images
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs true // the Output follows B (ofxsOutputFollowsClip), A keeps its own
#define kSupportsMultipleClipDepths true // A is read at the depth of B
#define kRenderThreadSafety eRenderFullySafe

#define kClipA "A"
#define kClipAHint "The image whose colours B gets: its statistics are measured inside the region of interest."
#define kClipB "B"
#define kClipBHint "The image whose colours are changed: its statistics are measured over the whole image."

#define kParamRectangleInteractBtmLeftHintROI "The bottom left corner of the region of interest of A, whose colours B gets."
#define kParamRectangleInteractSizeHintROI "The width and height of the region of interest of A."

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

// The statistics of the four channels (R, G, B, A) of an image: valid[c] is false for a channel that the
// image lacks, or that has no finite value.
struct ChannelStats
{
    bool valid[4];
    double mean[4];
    double sd[4]; // the sample standard deviation (0 for fewer than two values)
};

// The RGBA channel of component c of an image of nComponents (an alpha image's only component is A).
inline int
rgbaChannel(int nComponents,
            int c)
{
    return (nComponents == 1) ? 3 : c;
}

// The statistics of img inside window (clipped to its bounds), in two passes (the mean, then the squared
// deviations from it), so that they stay accurate for values far from 0.
template <class PIX, int nComponents, int maxValue>
void
imageStats(const Image& img,
           const OfxRectI& window,
           ChannelStats* s)
{
    double sum[4] = {0., 0., 0., 0.};
    double count[4] = {0., 0., 0., 0.};
    OfxRectI w;

    for (int c = 0; c < 4; ++c) {
        s->valid[c] = false;
        s->mean[c] = 0.;
        s->sd[c] = 0.;
    }
    if ( !Coords::rectIntersection(window, img.getBounds(), &w) ) {
        return;
    }
    for (int y = w.y1; y < w.y2; ++y) {
        const PIX* pix = (const PIX*)img.getPixelAddress(w.x1, y);
        if (!pix) {
            continue;
        }
        for (int x = w.x1; x < w.x2; ++x, pix += nComponents) {
            for (int c = 0; c < nComponents; ++c) {
                const double v = pix[c] / (double)maxValue;
                if ( std::isfinite(v) ) { // NaN and infinite values are left out
                    sum[c] += v;
                    count[c] += 1.;
                }
            }
        }
    }
    double mean[4] = {0., 0., 0., 0.};
    for (int c = 0; c < nComponents; ++c) {
        if (count[c] > 0.) {
            mean[c] = sum[c] / count[c];
        }
    }
    double sq[4] = {0., 0., 0., 0.};
    for (int y = w.y1; y < w.y2; ++y) {
        const PIX* pix = (const PIX*)img.getPixelAddress(w.x1, y);
        if (!pix) {
            continue;
        }
        for (int x = w.x1; x < w.x2; ++x, pix += nComponents) {
            for (int c = 0; c < nComponents; ++c) {
                const double v = pix[c] / (double)maxValue;
                if ( std::isfinite(v) ) {
                    sq[c] += (v - mean[c]) * (v - mean[c]);
                }
            }
        }
    }
    for (int c = 0; c < nComponents; ++c) {
        const int ch = rgbaChannel(nComponents, c);
        s->valid[ch] = (count[c] > 0.);
        s->mean[ch] = mean[c];
        s->sd[ch] = (count[c] > 1.) ? std::sqrt(sq[c] / (count[c] - 1.) ) : 0.;
    }
}

template <class PIX, int maxValue>
void
imageStatsDepth(const Image& img,
                const OfxRectI& window,
                ChannelStats* s)
{
    switch ( img.getPixelComponentCount() ) {
    case 4:
        imageStats<PIX, 4, maxValue>(img, window, s);
        break;
    case 3:
        imageStats<PIX, 3, maxValue>(img, window, s);
        break;
    case 2:
        imageStats<PIX, 2, maxValue>(img, window, s);
        break;
    default:
        imageStats<PIX, 1, maxValue>(img, window, s);
        break;
    }
}

// false if the image's depth is not supported
bool
imageStats(const Image& img,
           const OfxRectI& window,
           ChannelStats* s)
{
    switch ( img.getPixelDepth() ) {
    case eBitDepthUByte:
        imageStatsDepth<unsigned char, 255>(img, window, s);
        break;
    case eBitDepthUShort:
        imageStatsDepth<unsigned short, 65535>(img, window, s);
        break;
    case eBitDepthFloat:
        imageStatsDepth<float, 1>(img, window, s);
        break;
    default:

        return false;
    }

    return true;
}

class ColorTransferProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    double _scale[4]; // each channel x becomes x _scale + _offset, in values normalized to [0, 1]
    double _offset[4];

public:
    ColorTransferProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
    {
        for (int c = 0; c < 4; ++c) {
            _scale[c] = 1.;
            _offset[c] = 0.;
        }
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setValues(const double scale[4],
                   const double offset[4])
    {
        for (int c = 0; c < 4; ++c) {
            _scale[c] = scale[c];
            _offset[c] = offset[c];
        }
    }
};

template <class PIX, int nComponents, int maxValue>
class ColorTransferProcessor
    : public ColorTransferProcessorBase
{
public:
    ColorTransferProcessor(ImageEffect &instance)
        : ColorTransferProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(_dstImg);
        double scale[nComponents], offset[nComponents];
        for (int c = 0; c < nComponents; ++c) {
            scale[c] = _scale[rgbaChannel(nComponents, c)];
            offset[c] = _offset[rgbaChannel(nComponents, c)];
        }
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                if (!srcPix) {
                    std::fill(dstPix, dstPix + nComponents, PIX());
                    continue;
                }
                for (int c = 0; c < nComponents; ++c) {
                    const double x = srcPix[c] / (double)maxValue;
                    // a scale of 0 (A constant) gives the offset, also for an infinite x (inf * 0 would make
                    // a NaN); a NaN stays a NaN
                    const double v = (scale[c] == 0. && !std::isnan(x)) ? offset[c] : x * scale[c] + offset[c];
                    if (maxValue == 1) {
                        dstPix[c] = (PIX)v;
                    } else {
                        // integer depths: clamped to [0, 1], rounded
                        dstPix[c] = (PIX)( (std::min)( (std::max)(v, 0.), 1. ) * maxValue + 0.5 );
                    }
                }
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ColorTransferPlugin
    : public ImageEffect
{
public:
    ColorTransferPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClipB(NULL)
        , _srcClipA(NULL)
        , _btmLeft(NULL)
        , _size(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || OFX_COMPONENTS_OK(_dstClip->getPixelComponents())) );
        _srcClipB = fetchClip(kClipB);
        assert( _srcClipB && (!_srcClipB->isConnected() || OFX_COMPONENTS_OK(_srcClipB->getPixelComponents())) );
        _srcClipA = fetchClip(kClipA);
        assert( _srcClipA && (!_srcClipA->isConnected() || OFX_COMPONENTS_OK(_srcClipA->getPixelComponents())) );
        _btmLeft = fetchDouble2DParam(kParamRectangleInteractBtmLeft);
        _size = fetchDouble2DParam(kParamRectangleInteractSize);
        assert(_btmLeft && _size);

        // Hosts that ignore normalised defaults (e.g. Resolve) give the normalised values as is: convert
        // the ones that still equal their default (#236, see ofxsParamHelpers.h). Last, since
        // setValue() may call changedParam().
        if ( ofxsDenormaliseUntouchedDefault(*this, *_btmLeft, /*isPosition=*/true) ) {
            ofxsDenormaliseUntouchedDefault(*this, *_size, /*isPosition=*/false);
        }
    }

private:
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(ColorTransferProcessorBase &, const RenderArguments &args);

    // the region of interest of A, in canonical coordinates
    void getRectangleCanonical(double time, OfxRectD* rect) const;

private:
    Clip *_dstClip;
    Clip *_srcClipB;
    Clip *_srcClipA;
    Double2DParam* _btmLeft;
    Double2DParam* _size;
};

void
ColorTransferPlugin::getRectangleCanonical(double time,
                                           OfxRectD* rect) const
{
    _btmLeft->getValueAtTime(time, rect->x1, rect->y1);
    double w, h;
    _size->getValueAtTime(time, w, h);
    rect->x2 = rect->x1 + w;
    rect->y2 = rect->y1 + h;
}

void
ColorTransferPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                          RegionOfInterestSetter &rois)
{
    // the whole of B, and the region of interest of A
    rois.setRegionOfInterest( *_srcClipB, _srcClipB->getRegionOfDefinition(args.time) );
    OfxRectD rect;
    getRectangleCanonical(args.time, &rect);
    if ( !Coords::rectIntersection( rect, _srcClipA->getRegionOfDefinition(args.time), &rect ) ) {
        rect.x1 = rect.y1 = rect.x2 = rect.y2 = 0.; // nothing from A
    }
    rois.setRegionOfInterest(*_srcClipA, rect);
}

bool
ColorTransferPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                           OfxRectD &rod)
{
    // that of B (in the general context, the host's default would be the union of B and A); empty without B
    if ( !_srcClipB->isConnected() ) {
        rod.x1 = rod.y1 = rod.x2 = rod.y2 = 0.;
    } else {
        rod = _srcClipB->getRegionOfDefinition(args.time);
    }

    return true;
}

void
ColorTransferPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // In the general context, "all input clips may be remapped, as can the output clip"
    // (ofxClipPreferences.rst): the Output and B get B's own components, and A keeps its own, so that the
    // channels that A lacks are left unchanged instead of being matched to a constant that the host makes up.
    ofxsOutputFollowsClip( *this, clipPreferences, *_srcClipB, *_dstClip,
                           { ePixelComponentAlpha, ePixelComponentRGB, ePixelComponentRGBA
#ifdef OFX_EXTENSIONS_NATRON
                             , ePixelComponentXY
#endif
                           } );
    if ( _srcClipA->isConnected() ) {
        PixelComponentEnum compsA = _srcClipA->getUnmappedPixelComponents();
        if ( !OFX_COMPONENTS_OK(compsA) ) {
            compsA = ePixelComponentRGBA;
        }
        clipPreferences.setClipComponents(*_srcClipA, compsA);
        if ( _srcClipB->isConnected() && getImageEffectHostDescription()->supportsMultipleClipDepths ) {
            // A is read with the depth of B (and of the Output)
            clipPreferences.setClipBitDepth( *_srcClipA, ofxsReadDepth(*_srcClipB) );
        }
    }
}

void
ColorTransferPlugin::setupAndProcess(ColorTransferProcessorBase &processor,
                                     const RenderArguments &args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth = dst->getPixelDepth();
    PixelComponentEnum dstComponents = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    auto_ptr<const Image> srcB( _srcClipB->isConnected() ? _srcClipB->fetchImage(time) : 0 );
    if ( srcB.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(srcB, args);
# endif
        if ( (srcB->getPixelDepth() != dstBitDepth) || (srcB->getPixelComponents() != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    double scale[4] = {1., 1., 1., 1.};
    double offset[4] = {0., 0., 0., 0.};
    auto_ptr<const Image> srcA( ( srcB.get() && _srcClipA->isConnected() ) ? _srcClipA->fetchImage(time) : 0 );
    if ( srcA.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(srcA, args);
# endif
        if (srcA->getPixelDepth() != dstBitDepth) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
        // B over its whole RoD, A over the region of interest within its RoD, at the render scale: a host
        // may pad the images outside their RoDs
        OfxRectI windowB, windowA;
        Coords::toPixelEnclosing(_srcClipB->getRegionOfDefinition(time), args.renderScale, srcB->getPixelAspectRatio(), &windowB);
        OfxRectD rect;
        getRectangleCanonical(time, &rect);
        // the pixels whose centres are inside the rectangle
        Coords::toPixelNearest(rect, args.renderScale, srcA->getPixelAspectRatio(), &windowA);
        OfxRectI rodA;
        Coords::toPixelEnclosing(_srcClipA->getRegionOfDefinition(time), args.renderScale, srcA->getPixelAspectRatio(), &rodA);
        ChannelStats statsA, statsB;
        if ( Coords::rectIntersection(windowA, rodA, &windowA) &&
             imageStats(*srcA, windowA, &statsA) && imageStats(*srcB, windowB, &statsB) ) {
            for (int c = 0; c < 4; ++c) {
                if (!statsA.valid[c] || !statsB.valid[c]) {
                    continue; // a channel that A lacks, or without a finite value: unchanged
                }
                if (statsB.sd[c] > 0.) {
                    scale[c] = statsA.sd[c] / statsB.sd[c];
                }
                offset[c] = statsA.mean[c] - statsB.mean[c] * scale[c];
            }
        }
    }
    processor.setDstImg( dst.get() );
    processor.setSrcImg( srcB.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    processor.setValues(scale, offset);
    processor.process();
}

template <int nComponents>
void
ColorTransferPlugin::renderInternal(const RenderArguments &args,
                                    BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        ColorTransferProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        ColorTransferProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        ColorTransferProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
ColorTransferPlugin::render(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    assert(OFX_COMPONENTS_OK(dstComponents));
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentAlpha) {
        renderInternal<1>(args, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentRGB);
        renderInternal<3>(args, dstBitDepth);
    }
}

bool
ColorTransferPlugin::isIdentity(const IsIdentityArguments &args,
                                Clip * &identityClip,
                                double & /*identityTime*/
                                , int& /*view*/, std::string& /*plane*/)
{
    unused(args);
    // without A, B is unchanged
    if ( !_srcClipA->isConnected() ) {
        identityClip = _srcClipB;

        return true;
    }

    return false;
}

mDeclarePluginFactory(ColorTransferPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
ColorTransferPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    ofxsSetOverlayInteractDescriptorV2(desc, new RectangleOverlayDescriptorV2);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
ColorTransferPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                              ContextEnum /*context*/)
{
    // B first: it is the main input, and the first one of the reference host's node
    ClipDescriptor *srcClipB = desc.defineClip(kClipB);
    srcClipB->setHint(kClipBHint);
    srcClipB->addSupportedComponent(ePixelComponentRGBA);
    srcClipB->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClipB->addSupportedComponent(ePixelComponentXY);
#endif
    srcClipB->addSupportedComponent(ePixelComponentAlpha);
    srcClipB->setTemporalClipAccess(false);
    srcClipB->setSupportsTiles(kSupportsTiles);
    srcClipB->setIsMask(false);

    ClipDescriptor *srcClipA = desc.defineClip(kClipA);
    srcClipA->setHint(kClipAHint);
    srcClipA->addSupportedComponent(ePixelComponentRGBA);
    srcClipA->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClipA->addSupportedComponent(ePixelComponentXY);
#endif
    srcClipA->addSupportedComponent(ePixelComponentAlpha);
    srcClipA->setTemporalClipAccess(false);
    srcClipA->setSupportsTiles(kSupportsTiles);
    srcClipA->setOptional(true);
    srcClipA->setIsMask(false);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the region of interest of A: the middle half of the project, as the reference's node made by its menu
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractBtmLeft);
        param->setLabel(kParamRectangleInteractBtmLeftLabel);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        ofxsSetDefaultCoordinateSystemNormalised(*param); // see ofxsParamHelpers.h (#236)
        param->setDefault(0.25, 0.25);
        param->setDisplayRange(-10000., -10000., 10000., 10000.); // Resolve requires display range or values are clamped to (-1,1)
        param->setIncrement(1.);
        param->setHint(kParamRectangleInteractBtmLeftHintROI);
        param->setDigits(0);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractSize);
        param->setLabel(kParamRectangleInteractSizeLabel);
        param->setDoubleType(eDoubleTypeXY);
        ofxsSetDefaultCoordinateSystemNormalised(*param); // see ofxsParamHelpers.h (#236)
        param->setDefault(0.5, 0.5);
        param->setRange(0., 0., DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0., 0., 10000., 10000.); // Resolve requires display range or values are clamped to (-1,1)
        param->setDimensionLabels(kParamRectangleInteractSizeDim1, kParamRectangleInteractSizeDim2);
        param->setHint(kParamRectangleInteractSizeHintROI);
        param->setIncrement(1.);
        param->setDigits(0);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamRectangleInteractInteractive);
        param->setLabel(kParamRectangleInteractInteractiveLabel);
        param->setHint(kParamRectangleInteractInteractiveHint);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    hiDPIDescribeParams(desc, NULL, page);
}

ImageEffect*
ColorTransferPluginFactory::createInstance(OfxImageEffectHandle handle,
                                           ContextEnum /*context*/)
{
    return new ColorTransferPlugin(handle);
}

static ColorTransferPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
