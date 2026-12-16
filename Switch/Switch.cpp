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
 * OFX Switch plugin.
 * Switch between inputs.
 */

#include <string>
#include <algorithm>

#include "ofxsMacros.h"
#include "ofxsCopier.h"
#include "ofxsCoords.h"
#include "ofxsTime.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif
#ifdef OFX_EXTENSIONS_NUKE
#include "nuke/fnOfxExtensions.h"
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "SwitchOFX"
#define kPluginGrouping "Merge"
#define kPluginDescription \
    "Lets you switch between any number of inputs.\n" \
    "The selected input number may be manually selected using the \"which\" parameter, or " \
    "selected automatically if \"automatic\" is checked.\n" \
    "Automatic selection works by selecting, at any given time, the first input which is " \
    "connected and has a non-empty region of definition.\n" \
    "A typical use case is a graph where an edited movie is used as input, then split into " \
    "shots using one FrameRange plugin per shot (with \"before\" and \"after\" set to \"Black\"), " \
    "followed by a different processing for each shot (e.g. stabilization, color correction, cropping), " \
    "and all outputs are gathered into an edited movie using a single \"Switch\" plug-in in " \
    "automatic mode. In this graph, no plug-in shifts time, and thus there is no risk of " \
    "desynchronization, whereas using \"AppendClip\" instead of \"Switch\" may shift time if there is an " \
    "error in one of the FrameRange ranges (a typical error is to use the same frame number as the " \
    "last frame of shot n and the first frame of shot n+1).\n" \
    "This plugin concatenates transforms."

#define kPluginIdentifier "net.sf.openfx.switchPlugin"
// version 1.1: works on hosts other than Natron (it fetched 16 clips but defined only 2);
//              render and getRegionsOfInterest no longer assert in debug builds: the spec says that the
//              host should not call render after isIdentity returns true, but some hosts (e.g. hostDemo)
//              do; render copies the selected input, and checks the image formats in debug builds too;
//              a disconnected selected input renders black instead of crashing (SupportExt copyPixels);
//              in the general context, the time domain is the union of the frame ranges of the connected inputs
//              (the spec's rule applied to them; a host that follows the OFX spec made it infinite, every input being
//              optional), and the host decides with no input connected (Natron#3010)
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs true
#define kSupportsMultipleClipDepths true
#define kRenderThreadSafety eRenderFullySafe

#define kParamWhich "which"
#define kParamWhichLabel "Which"
#define kParamWhichHint \
    "The input to display. Each input is displayed at the value corresponding to the number of the input. For example, setting which to 4 displays the image from input 4."

#define kParamAutomatic "automatic"
#define kParamAutomaticLabel "Automatic"
#define kParamAutomaticHint \
    "When checked, automatically switch to the first connected input with a non-empty region of definition. This can be used to recompose a single clip from effects applied to different frame ranges."

#define kClipSourceCount 2 // the clips defined on hosts other than Natron >= 2 ("0" or Source, and "1")
#define kClipSourceCountNumerous 128

static
std::string
unsignedToString(unsigned i)
{
    if (i == 0) {
        return "0";
    }
    std::string nb;
    for (unsigned j = i; j != 0; j /= 10) {
        nb = (char)( '0' + (j % 10) ) + nb;
    }

    return nb;
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class SwitchPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    SwitchPlugin(OfxImageEffectHandle handle, bool numerousInputs);

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* override is identity */
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    // override the roi call
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /* the union of the connected inputs' frame ranges, in the general context */
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;

#ifdef OFX_EXTENSIONS_NUKE
    /** @brief recover a transform matrix from an effect */
    virtual bool getTransform(const TransformArguments & args, Clip * &transformClip, double transformMatrix[9]) OVERRIDE FINAL;
#endif

    /** @brief get the clip preferences */
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        updateRange();
        _which->setEnabled( !_automatic->getValue() );
    }

private:

    void updateRange()
    {
        int maxconnected = 1;

        for (unsigned i = 2; i < _srcClip.size(); ++i) {
            if ( _srcClip[i] && _srcClip[i]->isConnected() ) {
                maxconnected = i;
            }
        }
        _which->setDisplayRange(0, maxconnected);
    }

    // return the first connected input with a non-empty RoD
    int getInputAutomatic(double time)
    {
        unsigned i;

        for (i = 0; i < _srcClip.size(); ++i) {
            if ( _srcClip[i] && _srcClip[i]->isConnected() ) {
                OfxRectD rod = _srcClip[i]->getRegionOfDefinition(time);
                if ( !Coords::rectIsEmpty(rod) ) {
                    return (int)i;
                }
            }
        }

        return 0; // no input
    }

    // return the selected input (automatic, or the clamped "which" value)
    int getInput(double time)
    {
        if ( _automatic->getValueAtTime(time) ) {
            return getInputAutomatic(time);
        }
        int input = _which->getValueAtTime(time);

        return (std::max)( 0, (std::min)(input, (int)_srcClip.size() - 1) );
    }

    // do not need to delete these, the ImageEffect is managing them for us
    Clip* _dstClip;
    std::vector<Clip *> _srcClip;
    IntParam *_which;
    BooleanParam* _automatic;
};

SwitchPlugin::SwitchPlugin(OfxImageEffectHandle handle,
                           bool numerousInputs)
    : ImageEffect(handle)
    , _dstClip(NULL)
    , _srcClip(numerousInputs ? kClipSourceCountNumerous : kClipSourceCount)
    , _which(NULL)
    , _automatic(NULL)
{
    _dstClip = fetchClip(kOfxImageEffectOutputClipName);
    assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentAlpha || _dstClip->getPixelComponents() == ePixelComponentRGB || _dstClip->getPixelComponents() == ePixelComponentRGBA) );
    for (unsigned i = 0; i < _srcClip.size(); ++i) {
        if ( (getContext() == eContextFilter) && (i == 0) ) {
            _srcClip[i] = fetchClip(kOfxImageEffectSimpleSourceClipName);
        } else {
            _srcClip[i] = fetchClip( unsignedToString(i) );
        }
        assert(_srcClip[i]);
    }
    _which  = fetchIntParam(kParamWhich);
    _automatic = fetchBooleanParam(kParamAutomatic);
    assert(_which && _automatic);

    // finally
    syncPrivateData();
}

void
SwitchPlugin::render(const RenderArguments &args)
{
    // Switch is always an identity, and the spec says that the host should not call render after
    // isIdentity returns true, but some hosts (e.g. hostDemo) do: copy the identity result (the
    // selected input), for robustness
    const double time = args.time;

    // copy input to output
    int input = getInput(time);
    Clip *srcClip = _srcClip[input];
    assert( kSupportsMultipleClipPARs   || !srcClip || !srcClip->isConnected() || srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !srcClip || !srcClip->isConnected() || srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    // do the rendering
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    auto_ptr<const Image> src( ( srcClip && srcClip->isConnected() ) ?
                                    srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
        checkBadRenderScaleOrField(src, args);
        BitDepthEnum dstBitDepth       = dst->getPixelDepth();
        PixelComponentEnum dstComponents  = dst->getPixelComponents();
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    copyPixels( *this, args.renderWindow, args.renderScale, src.get(), dst.get() );
}

// overridden is identity
bool
SwitchPlugin::isIdentity(const IsIdentityArguments &args,
                         Clip * &identityClip,
                         double & /*identityTime*/
                         , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    int input = getInput(time);

    identityClip = _srcClip[input];

    return true;
}

// override the roi call
// Required if the plugin requires a region from the inputs which is different from the rendered region of the output.
// (this is the case here)
void
SwitchPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                   RegionOfInterestSetter &rois)
{
    // Switch is always an identity, but a host may ask for the RoIs before calling isIdentity, or
    // render anyway (e.g. hostDemo): the selected input is needed on the rendered region, the
    // others not at all
    const double time = args.time;
    int input = getInput(time);
    const OfxRectD emptyRoI = {0., 0., 0., 0.};
    for (unsigned i = 0; i < _srcClip.size(); ++i) {
        if (!_srcClip[i]) {
            continue;
        }
        rois.setRegionOfInterest(*_srcClip[i], (i == (unsigned)input) ? args.regionOfInterest : emptyRoI);
    }
}

// The OFX spec only calls kOfxImageEffectActionGetTimeDomain in the general context, where every input is optional (its
// default would be infinite): the spec's rule applied to the connected inputs, their union (whichever input Which
// selects: Which may animate, and the time domain does not depend on time)
bool
SwitchPlugin::getTimeDomain(OfxRangeD &range)
{
    if (getContext() != eContextGeneral) {
        return false;
    }

    return ofxsTimeDomainUnionOfConnectedClips(_srcClip.begin(), _srcClip.end(), range);
}

bool
SwitchPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                    OfxRectD &rod)
{
    const double time = args.time;
    int input = getInput(time);

    if ( _srcClip[input] && _srcClip[input]->isConnected() ) {
        rod = _srcClip[input]->getRegionOfDefinition(args.time);

        return true;
    }

    return false;
}

#ifdef OFX_EXTENSIONS_NUKE
// overridden getTransform
bool
SwitchPlugin::getTransform(const TransformArguments &args,
                           Clip * &transformClip,
                           double transformMatrix[9])
{
    const double time = args.time;
    int input = getInput(time);

    transformClip = _srcClip[input];

    transformMatrix[0] = 1.;
    transformMatrix[1] = 0.;
    transformMatrix[2] = 0.;
    transformMatrix[3] = 0.;
    transformMatrix[4] = 1.;
    transformMatrix[5] = 0.;
    transformMatrix[6] = 0.;
    transformMatrix[7] = 0.;
    transformMatrix[8] = 1.;

    return true;
}

#endif

/* Override the clip preferences */
void
SwitchPlugin::getClipPreferences(ClipPreferencesSetter & clipPreferences)
{
    updateRange();
    // note: the inputs may have different components and depths: a host that uses the identity
    // (isIdentity is always true) passes the selected input through as it is, but render (for the
    // hosts that call it anyway) only copies an input with the output's components and depth, and
    // fails with kOfxStatErrImageFormat otherwise (the clip preferences don't change them)

    // if which param is not animated, set the output format from the selected input, else
    // use the default.
    if (_which->getNumKeys() == 0) {
        int input = _which->getValue();
        input = (std::max)( 0, (std::min)(input, (int)_srcClip.size() - 1) );
        if ( _srcClip[input] && _srcClip[input]->isConnected() ) {
            OfxRectI format;
            double par;
            _srcClip[input]->getFormat(format);
            par = _srcClip[input]->getPixelAspectRatio();
            clipPreferences.setOutputFormat(format);
            // only on hosts with multiple clip PARs ("it will allow the plugin to explicitly set the
            // output clip's aspect ratio", ofxImageEffect.h)
            if (getImageEffectHostDescription()->supportsMultipleClipPARs) {
                clipPreferences.setPixelAspectRatio(*_dstClip, par);
            }
        }
    }
}

void
SwitchPlugin::changedClip(const InstanceChangedArgs & /*args*/,
                          const std::string & /*clipName*/)
{
    updateRange();
}

void
SwitchPlugin::changedParam(const InstanceChangedArgs &args,
                           const std::string &paramName)
{
    if ( (paramName == kParamAutomatic) && (args.reason == eChangeUserEdit) ) {
        _which->setEnabled( !_automatic->getValueAtTime(args.time) );
    }
}

mDeclarePluginFactory(SwitchPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
SwitchPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // add the supported contexts
    desc.addSupportedContext(eContextGeneral);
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
#ifdef OFX_EXTENSIONS_NUKE
    // Enable transform by the host.
    // It is only possible for transforms which can be represented as a 3x3 matrix.
    desc.setCanTransform(true);
#endif
    desc.setRenderThreadSafety(kRenderThreadSafety);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
SwitchPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                       ContextEnum context)
{
    //Natron >= 2.0 allows multiple inputs to be folded like the viewer node, so use this to merge
    //more than 2 images
    bool numerousInputs =  (getImageEffectHostDescription()->isNatron &&
                            getImageEffectHostDescription()->versionMajor >= 2);
    unsigned clipSourceCount = numerousInputs ? kClipSourceCountNumerous : kClipSourceCount;

    // Source clip only in the filter context
    // create the mandated source clip
    {
        ClipDescriptor *srcClip;
        if (context == eContextFilter) {
            srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
        } else {
            srcClip = desc.defineClip("0");
            srcClip->setOptional(true);
        }
        srcClip->addSupportedComponent(ePixelComponentNone);
        srcClip->addSupportedComponent(ePixelComponentRGB);
        srcClip->addSupportedComponent(ePixelComponentRGBA);
        srcClip->addSupportedComponent(ePixelComponentAlpha);
        srcClip->setTemporalClipAccess(false);
        srcClip->setSupportsTiles(kSupportsTiles);
        srcClip->setIsMask(false);
    }
    {
        ClipDescriptor *srcClip;
        srcClip = desc.defineClip("1");
        srcClip->setOptional(true);
        srcClip->addSupportedComponent(ePixelComponentNone);
        srcClip->addSupportedComponent(ePixelComponentRGB);
        srcClip->addSupportedComponent(ePixelComponentRGBA);
        srcClip->addSupportedComponent(ePixelComponentAlpha);
        srcClip->setTemporalClipAccess(false);
        srcClip->setSupportsTiles(kSupportsTiles);
        srcClip->setIsMask(false);
    }

    if (numerousInputs) {
        for (unsigned i = 2; i < clipSourceCount; ++i) {
            ClipDescriptor *srcClip = desc.defineClip( unsignedToString(i) );
            srcClip->setOptional(true);
            srcClip->addSupportedComponent(ePixelComponentNone);
            srcClip->addSupportedComponent(ePixelComponentRGB);
            srcClip->addSupportedComponent(ePixelComponentRGBA);
            srcClip->addSupportedComponent(ePixelComponentAlpha);
            srcClip->setTemporalClipAccess(false);
            srcClip->setSupportsTiles(kSupportsTiles);
            srcClip->setIsMask(false);
        }
    }

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentNone);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // which
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamWhich);
        param->setLabel(kParamWhichLabel);
        param->setHint(kParamWhichHint);
        param->setDefault(0);
        param->setRange(0, clipSourceCount - 1);
        param->setDisplayRange(0, clipSourceCount - 1);
        desc.addClipPreferencesSlaveParam(*param); // setting the output format only works if not animated
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    // automatic
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamAutomatic);
        param->setLabel(kParamAutomaticLabel);
        param->setHint(kParamAutomaticHint);
        param->setDefault(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

#ifdef OFX_EXTENSIONS_NUKE
    // Enable transform by the host.
    // It is only possible for transforms which can be represented as a 3x3 matrix.
    desc.setCanTransform(true);
#endif
} // SwitchPluginFactory::describeInContext

ImageEffect*
SwitchPluginFactory::createInstance(OfxImageEffectHandle handle,
                                    ContextEnum /*context*/)
{
    //Natron >= 2.0 allows multiple inputs to be folded like the viewer node, so use this to merge
    //more than 2 images
    bool numerousInputs =  (getImageEffectHostDescription()->isNatron &&
                            getImageEffectHostDescription()->versionMajor >= 2);

    return new SwitchPlugin(handle, numerousInputs);
}

static SwitchPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
