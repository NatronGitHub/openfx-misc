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
 * OFX MixViews plugin.
 * Mix two views together.
 */

#include <climits>

#include "ofxsProcessing.H"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiView.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "MixViewsOFX"
#define kPluginGrouping "Views/Stereo"
#define kPluginDescription "Mix two views together: by default the first two views."
#define kPluginIdentifier "net.sf.openfx.mixViewsPlugin"
// version 1.1: works on hosts without the multiview suites (OFX 1.4): it then has one view; the
// output is the RoD of the left view;
// Views chooses the two views (by default views 0 and 1, as in version 1.0): the host's view pair
// param where it has one, else two view indices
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
#define kParamViewsHint "The left view (given by Mix 0) and the right view (given by Mix 1). As view indices, the first view of the project is 0."

#define kParamMix "mix"
#define kParamMixLabel "Mix"
#define kParamMixHint "Mix factor for the right view: 0 gives the left view, 1 the right view."


// Base class for the RGBA and the Alpha processor
class MixViewsBase
    : public ImageProcessor
{
protected:
    const Image *_srcLeftImg;
    const Image *_srcRightImg;
    float _mix;

public:
    /** @brief no arg ctor */
    MixViewsBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcLeftImg(NULL)
        , _srcRightImg(NULL)
        , _mix(0.f)
    {
    }

    /** @brief set the left src image */
    void setSrcLeftImg(const Image *v) {_srcLeftImg = v; }

    /** @brief set the right src image */
    void setSrcRightImg(const Image *v) {_srcRightImg = v; }

    /** @brief set the mix factor of right view */
    void setMix(float v) {_mix = v; }
};

// template to do the RGBA processing
template <class PIX, int nComponents, int max>
class ViewMixer
    : public MixViewsBase
{
public:
    // ctor
    ViewMixer(ImageEffect &instance)
        : MixViewsBase(instance)
    {
    }

private:
    // and do some processing
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcLeftPix = (const PIX *)(_srcLeftImg ? _srcLeftImg->getPixelAddress(x, y) : 0);
                const PIX *srcRightPix = (const PIX *)(_srcRightImg ? _srcRightImg->getPixelAddress(x, y) : 0);

                // outside the left view (the RoD), black, whatever the host renders
                for (int c = 0; c < nComponents; c++) {
                    dstPix[c] = srcLeftPix ? (PIX)(srcLeftPix[c] * (1 - _mix) + ( srcRightPix ? srcRightPix[c] : PIX() ) * _mix) : PIX();
                }

                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    }
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class MixViewsPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    MixViewsPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _views(NULL)
        , _mix(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentAlpha ||
                             _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentAlpha ||
                               _srcClip->getPixelComponents() == ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );
#ifdef OFX_EXTENSIONS_NUKE
        _views = (getParamType(kParamViews) == eViewPairParam) ? fetchViewPairParam(kParamViews) : fetchInt2DParam(kParamViews);
#else
        _views = fetchInt2DParam(kParamViews);
#endif
        _mix  = fetchDoubleParam(kParamMix);
        assert(_views && _mix);
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(MixViewsBase &, const RenderArguments &args);

    /** @brief get the frame/views needed for input clips*/
    virtual void getFrameViewsNeeded(const FrameViewsNeededArguments& args, FrameViewsNeededSetter& frameViews) OVERRIDE FINAL;

    // the RoD of the left view
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    // the left and right views at time
    void getViews(double time, int* left, int* right) const;

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Int2DParam *_views;
    DoubleParam *_mix;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from


/* set up and run a processor */
void
MixViewsPlugin::setupAndProcess(MixViewsBase &processor,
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
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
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
    auto_ptr<const Image> srcRight( ( _srcClip && _srcClip->isConnected() ) ?
                                         fetchViewImage(_srcClip, args.time, rightView) : 0 );

    // make sure bit depths are sane
    if ( srcLeft.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(srcLeft, args);
# endif
        BitDepthEnum srcBitDepth      = srcLeft->getPixelDepth();
        PixelComponentEnum srcComponents = srcLeft->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    if ( srcRight.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(srcRight, args);
# endif
        BitDepthEnum srcBitDepth      = srcRight->getPixelDepth();
        PixelComponentEnum srcComponents = srcRight->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    double mix = _mix->getValueAtTime(args.time);

    // set the images
    processor.setDstImg( dst.get() );
    processor.setSrcLeftImg( srcLeft.get() );
    processor.setSrcRightImg( srcRight.get() );

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    // set the parameters
    processor.setMix( (float)mix );

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // MixViewsPlugin::setupAndProcess

void
MixViewsPlugin::getFrameViewsNeeded(const FrameViewsNeededArguments& args,
                                    FrameViewsNeededSetter& frameViews)
{
    OfxRangeD range;

    range.min = range.max = args.time;

    int leftView, rightView;
    getViews(args.time, &leftView, &rightView);
    frameViews.addFrameViewsNeeded(*_srcClip, range, leftView);
    frameViews.addFrameViewsNeeded(*_srcClip, range, rightView);
}

// the output, the same in every view, is the RoD of the left view (Mix 0), as the tests/nuke
// reference, whatever the mix
bool
MixViewsPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                      OfxRectD &rod)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return false;
    }
    int leftView, rightView;
    getViews(args.time, &leftView, &rightView);
    rod = _srcClip->getRegionOfDefinition(args.time, leftView);

    return true;
}

// the views at time: Views, clamped to the host's views
void
MixViewsPlugin::getViews(double time,
                         int* left,
                         int* right) const
{
    _views->getValueAtTime(time, *left, *right);
    *left = clampView(*this, *left);
    *right = clampView(*this, *right);
}

// the internal render function
template <int nComponents>
void
MixViewsPlugin::renderInternal(const RenderArguments &args,
                               BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        ViewMixer<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        ViewMixer<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        ViewMixer<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
MixViewsPlugin::render(const RenderArguments &args)
{
    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    // do the rendering
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        renderInternal<1>(args, dstBitDepth);
    }
}

mDeclarePluginFactory(MixViewsPluginFactory, {ofxsThreadSuiteCheck();}, {});
#if 0
void
MixViewsPluginFactory::load()
{
    // we can't be used on hosts that don't support the stereoscopic suite
    // returning an error here causes a blank menu entry in Nuke
    //if (!fetchSuite(kOfxVegasStereoscopicImageEffectSuite, 1, true)) {
    //    throwHostMissingSuiteException(kOfxVegasStereoscopicImageEffectSuite);
    //}
}
#endif

void
MixViewsPluginFactory::describe(ImageEffectDescriptor &desc)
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

    // We're using the view calls (i.e: getFrameViewsNeeded)
    desc.setIsViewAware(true);

    // We render the same thing on all views
    desc.setIsViewInvariant(eViewInvarianceAllViewsInvariant);

    // returning an error here crashes Nuke
    //if (!fetchSuite(kOfxVegasStereoscopicImageEffectSuite, 1, true)) {
    //  throwHostMissingSuiteException(kOfxVegasStereoscopicImageEffectSuite);
    //}
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
MixViewsPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum /*context*/)
{
    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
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
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the views: the host's view menus, else view indices (hidden on hosts that have a single view)
    // (kFnOfxParamTypeViewPair in nuke/fnOfxExtensions.h: "2D int param", a pair of views)
    {
        Int2DParamDescriptor *param = NULL;
#ifdef OFX_EXTENSIONS_NUKE
        param = desc.defineViewPairParam(kParamViews); // NULL if the host has no view pair params
#endif
        if (!param) {
            param = desc.defineInt2DParam(kParamViews);
            param->setDimensionLabels("left", "right");
            param->setRange(0, 0, INT_MAX, INT_MAX);
            param->setDisplayRange(0, 0, 1, 1);
        }
        param->setLabel(kParamViewsLabel);
        param->setHint(kParamViewsHint);
        param->setDefault(0, 1);
        param->setAnimates(false);
        param->setIsSecretAndDisabled( !hostHasViews() );
        if (page) {
            page->addChild(*param);
        }
    }

    // mix
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamMix);
        param->setLabel(kParamMixLabel);
        param->setHint(kParamMixHint);
        param->setDefault(0.);
        param->setIncrement(0.01);
        param->setRange(0., 1.);
        param->setDisplayRange(0., 1.);
        param->setDoubleType(eDoubleTypeScale);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
}

ImageEffect*
MixViewsPluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new MixViewsPlugin(handle);
}

static MixViewsPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
