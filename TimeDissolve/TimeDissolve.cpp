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
 * OFX TimeDissolve plugin.
 */

#include <cmath>
#include <algorithm>

#include "ofxsImageEffect.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"

#include "ofxsProcessing.H"
#include "ofxsImageBlender.H"
#include "ofxsCopier.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsTime.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "TimeDissolveOFX"
#define kPluginGrouping "Merge"
#define kPluginDescription "Cross-fades from input A to input B over the frames from In to Out.\n" \
    "The In and Out frames are part of the dissolve: the frame before In shows only A, and the frame after Out shows only B. " \
    "For example, with In 1 and Out 10, frame 0 is A, frames 1 to 10 mix A and B, and frame 11 is B.\n" \
    "The Curve parameter shapes the dissolve on hosts that support parametric parameters (elsewhere, the dissolve is a smoothstep)."

#define kPluginIdentifier "net.sf.openfx.TimeDissolvePlugin"
// History:
// version 1.0: initial version
// version 1.1: a NULL Source image (disconnected input; render is called although isIdentity returned true,
//              e.g. by hostDemo) renders black instead of crashing (SupportExt copyPixels); in the general context,
//              the time domain is the union of the frame ranges of the connected inputs, the spec's rule applied to
//              them (a host that follows the OFX spec made it infinite, both inputs being optional), and the host
//              decides with no input connected (Natron#3010)
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamIn "dissolveIn"
#define kParamInLabel "In"
#define kParamInHint "First frame of the dissolve: the frame before it shows only A, and with the default curve this frame already shows some of B."

#define kParamOut "dissolveOut"
#define kParamOutLabel "Out"
#define kParamOutHint "Last frame of the dissolve: with the default curve this frame still shows some of A, and the frame after it shows only B."

#define kParamCurve "dissolveCurve"
#define kParamCurveLabel "Curve"
#define kParamCurveHint "Shape of the dissolve: the amount of B (vertical, clamped to [0, 1]) as a function of time (horizontal, from 0 at the frame before In to 1 at the frame after Out). For a dissolve that starts on A and ends on B, the curve goes from 0 at 0 to 1 at 1."

#define kClipA "A"
#define kClipAHint "The clip shown before the dissolve, up to the frame before In."
#define kClipB "B"
#define kClipBHint "The clip shown after the dissolve, from the frame after Out."
// in the filter context, B is the mandated Source clip (ofxImageEffectContexts.rst, The Filter Context)
inline const char*
clipBName(ContextEnum context)
{
    return (context == eContextFilter) ? kOfxImageEffectSimpleSourceClipName : kClipB;
}

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class TimeDissolvePlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    TimeDissolvePlugin(OfxImageEffectHandle handle,
                       bool supportsParametricParameter)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClipA(NULL)
        , _srcClipB(NULL)
        , _dissolveIn(NULL)
        , _dissolveOut(NULL)
        , _dissolveCurve(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || OFX_COMPONENTS_OK(_dstClip->getPixelComponents())) );

        _srcClipA = fetchClip(kClipA);
        assert( _srcClipA && (!_srcClipA->isConnected() || OFX_COMPONENTS_OK(_srcClipA->getPixelComponents())) );

        _srcClipB = fetchClip( clipBName( getContext() ) );
        assert( _srcClipB && (!_srcClipB->isConnected() || OFX_COMPONENTS_OK(_srcClipB->getPixelComponents())) );

        _dissolveIn = fetchIntParam(kParamIn);
        _dissolveOut = fetchIntParam(kParamOut);
        assert(_dissolveIn && _dissolveOut);
        if (supportsParametricParameter) {
            _dissolveCurve = fetchParametricParam(kParamCurve);
        }
    }

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* override is identity */
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    // override the roi call
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /* the union of the connected inputs' frame ranges, in the general context */
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;

    /** @brief get the clip preferences */
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    //virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(ImageBlenderBase &, const RenderArguments &args);

private:

    template<int nComponents>
    void renderForComponents(const RenderArguments &args);

    template <class PIX, int nComponents, int maxValue>
    void renderForBitDepth(const RenderArguments &args);

    double getTransition(double time);

    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClipA;
    Clip *_srcClipB;
    IntParam* _dissolveIn;
    IntParam* _dissolveOut;
    ParametricParam* _dissolveCurve;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

// make sure components are sane
static void
checkComponents(const Image &src,
                BitDepthEnum dstBitDepth,
                PixelComponentEnum dstComponents)
{
    BitDepthEnum srcBitDepth     = src.getPixelDepth();
    PixelComponentEnum srcComponents  = src.getPixelComponents();

    // see if they have the same depths and bytes and all
    if ( ( srcBitDepth != dstBitDepth) || ( srcComponents != dstComponents) ) {
        throwSuiteStatusException(kOfxStatErrImageFormat);
    }
}

double
TimeDissolvePlugin::getTransition(double time)
{
    int dissolveIn, dissolveOut;

    // The In and Out frames are part of the dissolve: the curve abscissa is 0 at the frame
    // before In and 1 at the frame after Out (kParamCurveHint, kParamInHint, kParamOutHint),
    // so that, with the default curve, the In frame already shows some of B, and the Out frame
    // still shows some of A.
    _dissolveIn->getValueAtTime(time, dissolveIn);
    --dissolveIn;
    _dissolveOut->getValueAtTime(time, dissolveOut);
    ++dissolveOut;
    if (dissolveOut < dissolveIn) {
        dissolveOut = dissolveIn;
    }
    double which;
    if (time <= dissolveIn) {
        which = 0.;
    } else if (time >= dissolveOut) {
        which = 1.;
    } else {
        which = (std::max)( 0., (std::min)( (time - dissolveIn) / (dissolveOut - dissolveIn), 1. ) );
        if (_dissolveCurve) {
            which = (std::max)( 0., (std::min)(_dissolveCurve->getValue(0, time, which), 1.) );
        } else {
            // no curve (OFX host does not support it), default to traditional smoothstep
            which = which * which * (3 - 2 * which);
        }
    }

    return which;
}

/* set up and run a processor */
void
TimeDissolvePlugin::setupAndProcess(ImageBlenderBase &processor,
                                    const RenderArguments &args)
{
    const double time = args.time;

    // get a dst image
    auto_ptr<Image>  dst( _dstClip->fetchImage(time) );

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

    // get the transition value
    double which = getTransition(time);

    if ( (which == 0.) || (which == 1.) ) {
        auto_ptr<const Image> src( ( which == 0. && _srcClipA && _srcClipA->isConnected() ) ?
                                        _srcClipA->fetchImage(time) :
                                        ( which == 1. && _srcClipB && _srcClipB->isConnected() ) ?
                                        _srcClipB->fetchImage(time) : 0 );
        if ( src.get() ) {
#     ifndef NDEBUG
            checkBadRenderScaleOrField(src, args);
#     endif
            BitDepthEnum srcBitDepth      = src->getPixelDepth();
            PixelComponentEnum srcComponents = src->getPixelComponents();
            if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
        copyPixels( *this, args.renderWindow, args.renderScale, src.get(), dst.get() );

        return;
    }

    // fetch the two source images
    auto_ptr<const Image> fromImg( ( _srcClipA && _srcClipA->isConnected() ) ?
                                        _srcClipA->fetchImage(time) : 0 );
    auto_ptr<const Image> toImg( ( _srcClipB && _srcClipB->isConnected() ) ?
                                      _srcClipB->fetchImage(time) : 0 );

    // make sure bit depths are sane
    if ( fromImg.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(fromImg, args);
# endif
        checkComponents(*fromImg, dstBitDepth, dstComponents);
    }
    if ( toImg.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(toImg, args);
# endif
        checkComponents(*toImg, dstBitDepth, dstComponents);
    }

    // set the images
    processor.setDstImg( dst.get() );
    processor.setFromImg( fromImg.get() );
    processor.setToImg( toImg.get() );

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    // set the scales
    processor.setBlend(which);

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // TimeDissolvePlugin::setupAndProcess

// the overridden render function
void
TimeDissolvePlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || ( (!_srcClipA->isConnected() || _srcClipA->getPixelAspectRatio() == _dstClip->getPixelAspectRatio()) && (!_srcClipB->isConnected() || _srcClipB->getPixelAspectRatio() == _dstClip->getPixelAspectRatio()) ) );
    assert( kSupportsMultipleClipDepths || ( (!_srcClipA->isConnected() || _srcClipA->getPixelDepth()       == _dstClip->getPixelDepth())       && (!_srcClipB->isConnected() || _srcClipB->getPixelDepth()       == _dstClip->getPixelDepth()) ) );

    // do the rendering
    if (dstComponents == ePixelComponentRGBA) {
        renderForComponents<4>(args);
    } else if (dstComponents == ePixelComponentRGB) {
        renderForComponents<3>(args);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderForComponents<2>(args);
#endif
    }  else {
        assert(dstComponents == ePixelComponentAlpha);
        renderForComponents<1>(args);
    } // switch
} // render

template<int nComponents>
void
TimeDissolvePlugin::renderForComponents(const RenderArguments &args)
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
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

template <class PIX, int nComponents, int maxValue>
void
TimeDissolvePlugin::renderForBitDepth(const RenderArguments &args)
{
    ImageBlender<PIX, nComponents> fred(*this);

    setupAndProcess(fred, args);
}

// overridden is identity
bool
TimeDissolvePlugin::isIdentity(const IsIdentityArguments &args,
                               Clip * &identityClip,
                               double &identityTime
                               , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    // get the transition value
    double which = getTransition(time);

    identityTime = time;

    // at the start?
    if (which <= 0.) {
        identityClip = _srcClipA;
        identityTime = time;

        return true;
    }

    if (which >= 1.) {
        identityClip = _srcClipB;
        identityTime = time;

        return true;
    }

    // nope, identity we isnt
    return false;
}

// override the roi call
// Required if the plugin requires a region from the inputs which is different from the rendered region of the output.
// (this is the case here)
void
TimeDissolvePlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                         RegionOfInterestSetter &rois)
{
    const double time = args.time;
    double which = getTransition(time);
    const OfxRectD emptyRoI = {0., 0., 0., 0.};

    if (which <= 0.) {
        rois.setRegionOfInterest(*_srcClipB, emptyRoI);
    } else if (which >= 1.) {
        rois.setRegionOfInterest(*_srcClipA, emptyRoI);
    }
}

// The OFX spec only calls kOfxImageEffectActionGetTimeDomain in the general context, where both inputs are optional (its
// default would be infinite): the spec's rule applied to the connected inputs, their union
bool
TimeDissolvePlugin::getTimeDomain(OfxRangeD &range)
{
    if (getContext() != eContextGeneral) {
        return false;
    }

    return ofxsTimeDomainUnionOfConnectedClips({ _srcClipB, _srcClipA }, range);
}

bool
TimeDissolvePlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                          OfxRectD &rod)
{
    const double time = args.time;
    // get the transition value
    double which = getTransition(time);

    // at the start?
    if ( (which <= 0.0) && _srcClipA ) {
        rod = _srcClipA->getRegionOfDefinition(time);

        return true;
    }

    // at the end?
    if ( (which >= 1.0) && _srcClipB ) {
        rod = _srcClipB->getRegionOfDefinition(time);

        return true;
    }

    if (_srcClipA && _srcClipB) {
        OfxRectD fromRoD = _srcClipA->getRegionOfDefinition(time);
        OfxRectD toRoD = _srcClipB->getRegionOfDefinition(time);
        Coords::rectBoundingBox(fromRoD, toRoD, &rod);

        return true;
    }

    return false;
}

/* Override the clip preferences, we need to say we are setting the frame varying flag */
void
TimeDissolvePlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    clipPreferences.setOutputFrameVarying(true);
    clipPreferences.setOutputHasContinuousSamples(true);
}

mDeclarePluginFactory(TimeDissolvePluginFactory, {ofxsThreadSuiteCheck();}, {});
void
TimeDissolvePluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    // Add supported pixel depths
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
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
TimeDissolvePluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                             ContextEnum context)
{
    {
        ClipDescriptor *srcClip;
        srcClip = desc.defineClip( clipBName(context) );
        srcClip->setHint(kClipBHint);
        srcClip->setOptional(true);
        srcClip->addSupportedComponent(ePixelComponentNone);
        srcClip->addSupportedComponent(ePixelComponentRGBA);
        srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
        srcClip->addSupportedComponent(ePixelComponentXY);
#endif
        srcClip->addSupportedComponent(ePixelComponentAlpha);
        srcClip->setTemporalClipAccess(false);
        srcClip->setSupportsTiles(kSupportsTiles);
        srcClip->setIsMask(false);
    }
    {
        ClipDescriptor *srcClip;
        srcClip = desc.defineClip(kClipA);
        srcClip->setHint(kClipAHint);
        srcClip->setOptional(true);
        srcClip->addSupportedComponent(ePixelComponentNone);
        srcClip->addSupportedComponent(ePixelComponentRGBA);
        srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
        srcClip->addSupportedComponent(ePixelComponentXY);
#endif
        srcClip->addSupportedComponent(ePixelComponentAlpha);
        srcClip->setTemporalClipAccess(false);
        srcClip->setSupportsTiles(kSupportsTiles);
        srcClip->setIsMask(false);
    }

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

    {
        IntParamDescriptor *param = desc.defineIntParam(kParamIn);
        param->setLabel(kParamInLabel);
        param->setHint(kParamInHint);
        param->setDefault(1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamOut);
        param->setLabel(kParamOutLabel);
        param->setHint(kParamOutHint);
        param->setDefault(10);
        if (page) {
            page->addChild(*param);
        }
    }
    // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
    const bool supportsParametricParameter = getImageEffectHostDescription()->supportsParametricParameter;
    if (supportsParametricParameter) {
        ParametricParamDescriptor* param = desc.defineParametricParam(kParamCurve);
        assert(param);
        param->setLabel(kParamCurveLabel);
        param->setHint(kParamCurveHint);

        // define it as two dimensional
        param->setDimension(1);
        param->setDimensionLabel(kParamCurveLabel, 0);

        // set the UI colour for each dimension
        const OfxRGBColourD shadow   = {0.93, 0.24, 0.71};
        param->setUIColour( 0, shadow );

        // set the min/max parametric range to 0..1
        param->setRange(0.0, 1.0);
        // set the default Y range to 0..1 for all dimensions
        param->setDimensionDisplayRange(0., 1., 0);

        param->addControlPoint(0, // curve to set
                               0.0,   // time, ignored in this case, as we are not adding a key
                               0.0,   // parametric position, zero
                               0.0,   // value to be, 0
                               false);   // don't add a key
        param->addControlPoint(0, 0.0, 1.0, 1.0, false);
        if (page) {
            page->addChild(*param);
        }
    }
} // TimeDissolvePluginFactory::describeInContext

ImageEffect*
TimeDissolvePluginFactory::createInstance(OfxImageEffectHandle handle,
                                          ContextEnum /*context*/)
{
    // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
    const bool supportsParametricParameter = getImageEffectHostDescription()->supportsParametricParameter;

    return new TimeDissolvePlugin(handle, supportsParametricParameter);
}

static TimeDissolvePluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
