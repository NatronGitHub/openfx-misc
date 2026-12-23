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
 * OFX Anaglyph plugin.
 * Combines two views into one anaglyph image.
 */

#include <algorithm>
#include <cfloat> // DBL_MAX
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#include <windows.h>
#endif
#include <cmath>

#include "ofxsProcessing.H"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiView.h"
#include "ofxsLut.h" // Color::rec709Luminance

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "AnaglyphOFX"
#define kPluginGrouping "Views/Stereo"
#define kPluginDescription "Combines two views of the input into one anaglyph image, by default the first two."
#define kPluginIdentifier "net.sf.openfx.anaglyphPlugin"
// version 1.1: works on hosts without the multiview suites (OFX 1.4): it then has one view;
// Views chooses the two views (by default views 0 and 1, as in version 1.0): the host's view pair
// param where it has one, else two view indices; the luminance uses the reference host's weights (0.2125,
// 0.7154, 0.0721; they were 0.2126, 0.7152, 0.0722: the output changes by less than 0.05%); Colour Amount has no
// hard minimum (a negative amount is used), and its hard maximum stays 1, as in the reference host
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamViews "views"
#define kParamViewsLabel "Views"
#define kParamViewsHint "The views used as the left eye (red, unless swapped) and the right eye (cyan, unless swapped). As view indices, the first view of the project is 0."

#define kParamAmtColour "amtcolor"
#define kParamAmtColourLabel "Color Amount"
#define kParamAmtColourHint "Amount of colour in the anaglyph: 0 = grayscale anaglyph, 1 = full-color anaglyph. Fusion is more difficult with full-color anaglyphs."

#define kParamSwap "swap"
#define kParamSwapLabel "(right=red)"
#define kParamSwapHint "Swap left and right views"

#define kParamOffset "offset"
#define kParamOffsetLabel "Horizontal Offset"
#define kParamOffsetHint "Horizontal offset. " \
    "The red view is shifted to the left by half this amount, " \
    "and the cyan view is shifted to the right by half this amount (in pixels)." // rounded up // rounded down

// Base class for the RGBA and the Alpha processor
class AnaglyphBase
    : public ImageProcessor
{
protected:
    const Image *_srcLeftImg;
    const Image *_srcRightImg;
    double _amtcolour;
    bool _swap;
    int _offset;

public:
    /** @brief no arg ctor */
    AnaglyphBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcLeftImg(NULL)
        , _srcRightImg(NULL)
        , _amtcolour(0.)
        , _swap(false)
        , _offset(0)
    {
    }

    /** @brief set the left src image */
    void setSrcLeftImg(const Image *v) {_srcLeftImg = v; }

    /** @brief set the right src image */
    void setSrcRightImg(const Image *v) {_srcRightImg = v; }

    /** @brief set the amount of colour */
    void setAmtColour(double v) {_amtcolour = v; }

    /** @brief set view swap */
    void setSwap(bool v) {_swap = v; }

    /** @brief set view offset */
    void setOffset(int v) {_offset = v; }
};

// template to do the RGBA processing
template <class PIX, int max>
class ImageAnaglypher
    : public AnaglyphBase
{
public:
    // ctor
    ImageAnaglypher(ImageEffect &instance)
        : AnaglyphBase(instance)
    {}

private:
    // and do some processing
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        const Image *srcRedImg = _srcLeftImg;
        const Image *srcCyanImg = _srcRightImg;

        if (_swap) {
            std::swap(srcRedImg, srcCyanImg);
        }
        // one of the views may be missing (e.g. not rendered by the host): its pixels are then black
        const OfxRectI emptyBounds = {0, 0, 0, 0};
        const OfxRectI srcRedBounds = srcRedImg ? srcRedImg->getBounds() : emptyBounds;
        const OfxRectI srcCyanBounds = srcCyanImg ? srcCyanImg->getBounds() : emptyBounds;


        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                // clamp x to avoid black borders
                int xRed = (std::min)((std::max)(srcRedBounds.x1, x + (_offset + 1) / 2), srcRedBounds.x2 - 1);
                int xCyan = (std::min)((std::max)(srcCyanBounds.x1, x - _offset / 2), srcCyanBounds.x2 - 1);
                const PIX *srcRedPix = (const PIX *)(srcRedImg ? srcRedImg->getPixelAddress(xRed, y) : 0);
                const PIX *srcCyanPix = (const PIX *)(srcCyanImg ? srcCyanImg->getPixelAddress(xCyan, y) : 0);

                dstPix[3] = 0; // start with transparent
                if (srcRedPix) {
                    PIX srcLuminance = luminance(srcRedPix[0], srcRedPix[1], srcRedPix[2]);
                    dstPix[0] = (PIX)mixColour(srcLuminance, srcRedPix, 0, (float)_amtcolour);
                    dstPix[3] += (PIX)(0.5f * srcRedPix[3]);
                } else {
                    // no src pixel here, be black and transparent
                    dstPix[0] = 0;
                }
                if (srcCyanPix) {
                    PIX srcLuminance = luminance(srcCyanPix[0], srcCyanPix[1], srcCyanPix[2]);
                    dstPix[1] = (PIX)mixColour(srcLuminance, srcCyanPix, 1, (float)_amtcolour);
                    dstPix[2] = (PIX)mixColour(srcLuminance, srcCyanPix, 2, (float)_amtcolour);
                    dstPix[3] += (PIX)(0.5f * srcCyanPix[3]);
                } else {
                    // no src pixel here, be black and transparent
                    dstPix[1] = 0;
                    dstPix[2] = 0;
                }

                // increment the dst pixel
                dstPix += 4;
            }
        }
    } // multiThreadProcessImages

private:
    /** @brief luminance from linear RGB with the reference host's Rec. 709 weights (0.2125, 0.7154,
       0.0721, which round the weights of ITU-R BT.709 differently: 0.2126, 0.7152, 0.0722). */
    static PIX luminance(PIX red,
                         PIX green,
                         PIX blue)
    {
        return PIX( Color::rec709Luminance(red, green, blue) );
    }

    /** @brief the luminance l of the pixel p mixed with its channel c by the amount of colour a, l (1 - a) + p[c] a,
       or, where an infinite channel would make it NaN (inf * 0, inf - inf), the limit of that formula on p
       (ofxsNonFinite.h): a zero weight leaves out its value. The limit recomputes the luminance from p, so l must be
       p's luminance, as it is for every caller. */
    static float mixColour(PIX l,
                           const PIX* p,
                           int c,
                           float a)
    {
        const float v = l * (1.f - a) + p[c] * a;
        if ( UNLIKELY( std::isnan(v) ) ) {
            return Color::detail::formulaLimit<float>(v, [a, c](auto r, auto g, auto b) {
                const auto x = (c == 0) ? r : (c == 1) ? g : b;

                return Color::Rec709Luminance()(r, g, b) * (1.f - a) + x * a;
            }, static_cast<double>(p[0]), static_cast<double>(p[1]), static_cast<double>(p[2]));
        }

        return v;
    }
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class AnaglyphPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    AnaglyphPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _views(NULL)
        , _amtcolour(NULL)
        , _swap(NULL)
        , _offset(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _views = fetchViewsParam(*this, kParamViews);
        _amtcolour  = fetchDoubleParam(kParamAmtColour);
        _swap = fetchBooleanParam(kParamSwap);
        _offset = fetchIntParam(kParamOffset);
        assert(_views && _amtcolour && _swap && _offset);
    }

private:
    // the left and right views at time
    void getViews(double time, int* left, int* right) const;

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(AnaglyphBase &, const RenderArguments &args);

    virtual void getFrameViewsNeeded(const FrameViewsNeededArguments& args, FrameViewsNeededSetter& frameViews) OVERRIDE FINAL;

    // the bounding box of the RoDs of the two views used
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    // override the roi call
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Int2DParam   *_views;
    DoubleParam  *_amtcolour;
    BooleanParam *_swap;
    IntParam     *_offset;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from


/* set up and run a processor */
void
AnaglyphPlugin::setupAndProcess(AnaglyphBase &processor,
                                const RenderArguments &args)
{
    // get a dst image
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth    = dst->getPixelDepth();
    PixelComponentEnum dstComponents  = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( ( dstComponents != _dstClip->getPixelComponents() ) || (dstComponents != ePixelComponentRGBA) ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif

    int leftView, rightView;
    getViews(args.time, &leftView, &rightView);

    // fetch main input image
    auto_ptr<const Image> srcLeft( ( _srcClip && _srcClip->isConnected() ) ?
                                        fetchViewImage(_srcClip, args.time, leftView) : 0 );
    if ( srcLeft.get() ) {
        checkBadRenderScaleOrField(srcLeft, args);
    }
    auto_ptr<const Image> srcRight( ( _srcClip && _srcClip->isConnected() ) ?
                                         fetchViewImage(_srcClip, args.time, rightView) : 0 );
    if ( srcRight.get() ) {
        checkBadRenderScaleOrField(srcRight, args);
    }

    // make sure bit depths are sane
    if ( srcLeft.get() ) {
        BitDepthEnum srcBitDepth      = srcLeft->getPixelDepth();
        PixelComponentEnum srcComponents = srcLeft->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    if ( srcRight.get() ) {
        BitDepthEnum srcBitDepth      = srcRight->getPixelDepth();
        PixelComponentEnum srcComponents = srcRight->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    double amtcolour = _amtcolour->getValueAtTime(args.time);
    bool swap = _swap->getValueAtTime(args.time);
    int offset = _offset->getValueAtTime(args.time);

    // set the images
    processor.setDstImg( dst.get() );
    processor.setSrcLeftImg( srcLeft.get() );
    processor.setSrcRightImg( srcRight.get() );

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    // set the parameters
    processor.setAmtColour( (std::min)(amtcolour, 1.) ); // the hard maximum, for hosts that don't enforce it
    processor.setSwap(swap);
    processor.setOffset( (int)std::floor(offset * args.renderScale.x + 0.5) );

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // AnaglyphPlugin::setupAndProcess

void
AnaglyphPlugin::getFrameViewsNeeded(const FrameViewsNeededArguments& args,
                                    FrameViewsNeededSetter& frameViews)
{
    OfxRangeD range;

    range.min = range.max = args.time;

    int leftView, rightView;
    getViews(args.time, &leftView, &rightView);
    frameViews.addFrameViewsNeeded(*_srcClip, range, leftView);
    frameViews.addFrameViewsNeeded(*_srcClip, range, rightView);
}

// the output, the same in every view, covers the two views used
bool
AnaglyphPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                      OfxRectD &rod)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return false;
    }
    int leftView, rightView;
    getViews(args.time, &leftView, &rightView);
    // rectBoundingBox ignores an empty RoD
    Coords::rectBoundingBox(_srcClip->getRegionOfDefinition(args.time, leftView),
                            _srcClip->getRegionOfDefinition(args.time, rightView), &rod);

    return true;
}

// the views at time: Views, clamped to the host's views
void
AnaglyphPlugin::getViews(double time,
                         int* left,
                         int* right) const
{
    getViewsAtTime(*this, *_views, time, left, right);
}

// override the roi call
void
AnaglyphPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                     RegionOfInterestSetter &rois)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return;
    }
    // the views are shifted horizontally by up to (|offset|+1)/2 pixels (at render scale 1)
    int offset = _offset->getValueAtTime(args.time);
    double shift = ( (std::abs(offset) + 1) / 2 + 1 ) * _srcClip->getPixelAspectRatio();
    OfxRectD roi = args.regionOfInterest;
    roi.x1 -= shift;
    roi.x2 += shift;
    rois.setRegionOfInterest(*_srcClip, roi);
}

// the overridden render function
void
AnaglyphPlugin::render(const RenderArguments &args)
{
    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
#ifndef NDEBUG
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    // do the rendering
    assert(dstComponents == ePixelComponentRGBA);
#endif
    
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        ImageAnaglypher<unsigned char, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }

    case eBitDepthUShort: {
        ImageAnaglypher<unsigned short, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }

    case eBitDepthFloat: {
        ImageAnaglypher<float, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

mDeclarePluginFactory(AnaglyphPluginFactory, {ofxsThreadSuiteCheck();}, {});
#if 0
void
AnaglyphPluginFactory::load()
{
    // we can't be used on hosts that don't support the stereoscopic suite
    // returning an error here causes a blank menu entry in Nuke
    //if (!fetchSuite(kOfxVegasStereoscopicImageEffectSuite, 1, true)) {
    //    throwHostMissingSuiteException(kOfxVegasStereoscopicImageEffectSuite);
    //}
}
#endif

void
AnaglyphPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // add the supported contexts, only filter at the moment
    desc.addSupportedContext(eContextFilter);

    // add supported pixel depths
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    // returning an error here crashes Nuke
    //if (!fetchSuite(kOfxVegasStereoscopicImageEffectSuite, 1, true)) {
    //  throwHostMissingSuiteException(kOfxVegasStereoscopicImageEffectSuite);
    //}

    //We're using the view calls (i.e: getFrameViewsNeeded)
    desc.setIsViewAware(true);

    //We render the same thing on all views
    desc.setIsViewInvariant(eViewInvarianceAllViewsInvariant);

#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
AnaglyphPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum /*context*/)
{

    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the views: the host's view menus, else view indices (hidden on hosts that have a single view)
    // (kFnOfxParamTypeViewPair in nuke/fnOfxExtensions.h: "2D int param", a pair of views)
    defineViewsParam(desc, kParamViews, kParamViewsLabel, kParamViewsHint, page);
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamAmtColour);
        param->setLabel(kParamAmtColourLabel);
        param->setHint(kParamAmtColourHint);
        param->setDefault(0.);
        param->setRange(-DBL_MAX, 1.);
        param->setIncrement(0.01);
        param->setDisplayRange(0., 1.);
        param->setDoubleType(eDoubleTypeScale);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamSwap);
        param->setLabel(kParamSwapLabel);
        param->setDefault(false);
        param->setHint(kParamSwapHint);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamOffset);
        param->setLabel(kParamOffsetLabel);
        param->setHint(kParamOffsetHint);
        param->setDefault(0);
        param->setRange(-1000, 1000);
        param->setDisplayRange(-100, 100);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
} // AnaglyphPluginFactory::describeInContext

ImageEffect*
AnaglyphPluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new AnaglyphPlugin(handle);
}

static AnaglyphPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
