/*
 * OFX NoTimeBlur plugin.
 */

#include <cmath>

#include "ofxsProcessing.H"
#include "ofxsMacros.h"
#include "ofxsCopier.h"

#ifdef OFX_EXTENSIONS_NUKE
#include "nuke/fnOfxExtensions.h"
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "NoTimeBlurOFX"
#define kPluginGrouping "Time"
#define kPluginDescription "Rounds fractional frame numbers to integers. This can be used to avoid computing non-integer frame numbers, and to discretize motion (useful for animated objects). This plug-in is usually inserted upstream from TimeBlur."
#define kPluginIdentifier "net.sf.openfx.NoTimeBlurPlugin"
// History:
// version 1.0: initial version
// version 1.1: a NULL Source image (disconnected input; render is called although isIdentity returned true,
//              e.g. by hostDemo) renders black instead of crashing (SupportExt copyPixels);
//              rint rounds a half to the even frame (10.5 gives 10, as C's rint), not up (#598). This is a bug fix,
//              hence a minor version: the option is named after C's rint, which rounds halves to even, and 1.0
//              rounded them up (floor(t + 0.5)). A project saved with 1.0 that renders at a half frame with the
//              default rint now gets the even frame.
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths true
#define kRenderThreadSafety eRenderFullySafe

#define kParamRounding "rounding"
#define kParamRoundingLabel "Rounding"
#define kParamRoundingHint "How a fractional frame number is turned into a whole one."
#define kParamRoundingOptionRint "rint", "The nearest whole frame; a half goes to the even one (9.5 and 10.5 give 10), as C's rint does.", "rint"
#define kParamRoundingOptionFloor "floor", "The whole frame at or below it.", "floor"
#define kParamRoundingOptionCeil "ceil", "The whole frame at or above it.", "ceil"
#define kParamRoundingOptionNone "none", "Do not round.", "none"
#define kParamRoundingDefault eRoundingRint

enum RoundingEnum
{
    eRoundingRint = 0,
    eRoundingFloor,
    eRoundingCeil,
    eRoundingNone,
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class NoTimeBlurPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    NoTimeBlurPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _rounding(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        _rounding = fetchChoiceParam(kParamRounding);
        assert(_rounding);
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    double getSourceTime(double time);

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    ChoiceParam *_rounding;
};

// the source frame for the given output time, rounded as specified by the Rounding parameter
double
NoTimeBlurPlugin::getSourceTime(double time)
{
    RoundingEnum rounding = (RoundingEnum)_rounding->getValueAtTime(time);
    double srcTime = time;

    switch (rounding) {
    case eRoundingRint:
        // a half to the even frame (in the default floating-point rounding mode)
        srcTime = std::nearbyint(time);
        break;
    case eRoundingFloor:
        srcTime = std::floor(time);
        break;
    case eRoundingCeil:
        srcTime = std::ceil(time);
        break;
    case eRoundingNone:
        break;
    }

    return srcTime;
}


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from


// the overridden render function
void
NoTimeBlurPlugin::render(const RenderArguments &args)
{
    // always an identity (isIdentity()), but a host may render it anyway: copy the source frame
    const double time = args.time;

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    // do the rendering
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    double srcTime = getSourceTime(time);
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                    _srcClip->fetchImage(srcTime) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        BitDepthEnum dstBitDepth       = dst->getPixelDepth();
        PixelComponentEnum dstComponents  = dst->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    copyPixels( *this, args.renderWindow, args.renderScale, src.get(), dst.get() );
} // NoTimeBlurPlugin::render

bool
NoTimeBlurPlugin::isIdentity(const IsIdentityArguments &args,
                             Clip * &identityClip,
                             double &identityTime
                             , int& /*view*/, std::string& /*plane*/)
{
    double srcTime = getSourceTime(args.time);

    identityClip = _srcClip;
    identityTime = srcTime;

    return true;
}

bool
NoTimeBlurPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                        OfxRectD &rod)
{
    double srcTime = getSourceTime(args.time);

    rod = _srcClip->getRegionOfDefinition(srcTime);

    return true;
}

mDeclarePluginFactory(NoTimeBlurPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
NoTimeBlurPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // add the supported contexts, only filter at the moment
    desc.addSupportedContext(eContextFilter);

    // add supported pixel depths
    desc.addSupportedBitDepth(eBitDepthNone);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthHalf);
    desc.addSupportedBitDepth(eBitDepthFloat);
    desc.addSupportedBitDepth(eBitDepthCustom);
#ifdef OFX_EXTENSIONS_VEGAS
    desc.addSupportedBitDepth(eBitDepthUByteBGRA);
    desc.addSupportedBitDepth(eBitDepthUShortBGRA);
    desc.addSupportedBitDepth(eBitDepthFloatBGRA);
#endif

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
#ifdef OFX_EXTENSIONS_NUKE
    // ask the host to render all planes
    desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelRenderAllRequestedPlanes);
#endif
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
NoTimeBlurPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                           ContextEnum /*context*/)
{
    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentNone);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentNone);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // rounding
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamRounding);
        param->setLabel(kParamRoundingLabel);
        param->setHint(kParamRoundingHint);
        assert(param->getNOptions() == eRoundingRint);
        param->appendOption(kParamRoundingOptionRint);
        assert(param->getNOptions() == eRoundingFloor);
        param->appendOption(kParamRoundingOptionFloor);
        assert(param->getNOptions() == eRoundingCeil);
        param->appendOption(kParamRoundingOptionCeil);
        assert(param->getNOptions() == eRoundingNone);
        param->appendOption(kParamRoundingOptionNone);
        param->setDefault(kParamRoundingDefault);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
} // NoTimeBlurPluginFactory::describeInContext

ImageEffect*
NoTimeBlurPluginFactory::createInstance(OfxImageEffectHandle handle,
                                        ContextEnum /*context*/)
{
    return new NoTimeBlurPlugin(handle);
}

static NoTimeBlurPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
