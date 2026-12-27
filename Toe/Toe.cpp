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
 * OFX Toe plugin: lift the blacks with a rolloff that leaves the whites unchanged.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "ToeOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Raises the black level, like the lift of other color correctors, but its effect fades out and stops at " \
    "twice the Lift, so that brighter values, white included, stay as they are.\n\n" \
    "Each selected channel x becomes f(x) = x + L (1 - x / (2 L))^2 for x from 0 up to 2 L, where L is " \
    "the Lift of that channel, and is left unchanged from 2 L up: black (0) becomes L, and the curve joins " \
    "the identity smoothly (with the same slope) at 2 L. Values below 0 become L, the value at 0, so that " \
    "the curve stays continuous (a Lift of 0 leaves the non-negative values unchanged and sends the " \
    "negative ones to 0); a negative Lift counts as 0."
#define kPluginIdentifier "net.sf.openfx.Toe"
// History:
// version 1.0: initial version, with the (Un)premult rule of the reference host (PremultRuleEnum::ePremultRuleReference,
//              SupportExt #414): with (Un)premult on, alpha is left unprocessed even if A is checked (A is then
//              disabled), and the colour is multiplied back by the input alpha: black where it is 0 or less,
//              processed as it is where it is 1 or more
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamLift "lift"
#define kParamLiftLabel "Lift"
#define kParamLiftHint "The output value for an input of 0, per channel. The curve rolls off to the identity at twice this value."

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

class ToeProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    OfxsProcessChannels _process;
    float _lift[4];
    bool _premult;
    int _premultChannel;
    bool _premultInvert;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe;

public:
    ToeProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
    {
        OfxsProcessChannels all = { true, true, true, true };
        _process = all;
        std::fill(_lift, _lift + 4, 0.f);
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v, bool maskInvert, bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const OfxsProcessChannels& process,
                   const double lift[4],
                   bool premult,
                   int premultChannel,
                   bool premultInvert,
                   double mix)
    {
        _process = process;
        for (int c = 0; c < 4; ++c) {
            // the hard minimum of Lift (0), for hosts that don't enforce it: a negative value renders as 0
            _lift[c] = (float)(std::max)(0., lift[c]);
        }
        _premult = premult;
        _premultChannel = premultChannel;
        _premultInvert = premultInvert;
        _mix = mix;
    }
};

template <class PIX, int nComponents, int maxValue>
class ToeProcessor
    : public ToeProcessorBase
{
public:
    ToeProcessor(ImageEffect &instance)
        : ToeProcessorBase(instance)
    {
    }

private:
    // the toe curve of one channel: L below 0 (its value at 0, and its slope there is 0), x + L (1 - x / (2 L))^2
    // from 0 to 2 L, x above
    static float toe(float x, float lift)
    {
        if (x < 0.f) {
            return lift; // lift >= 0: negative Lifts are clamped to 0 in the setup
        }
        if ( !(lift > 0.f) || !(x < 2.f * lift) ) { // a NaN x is left as it is
            return x;
        }
        const float t = 1.f - x / (2.f * lift);

        return x + lift * t * t;
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        ofxsProcessRGBA<nComponents>(*this, _process.r, _process.g, _process.b, _process.a, procWindow, rs);
    }

public:
    // the template below would hide ImageProcessor::process() (-Woverloaded-virtual)
    using ImageProcessor::process;

    // called by ofxsProcessRGBA()
    template<bool processR, bool processG, bool processB, bool processA>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        assert(_dstImg);
        const bool process[4] = { processR, processG, processB, processA };
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert,
                                                          PremultRuleEnum::ePremultRuleReference);
                for (int c = 0; c < 4; ++c) {
                    tmpPix[c] = process[c] ? toe(unpPix[c], _lift[c]) : unpPix[c];
                }
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        MaskClampEnum::eMaskClampWeight, // the weight mask x Mix is clamped to [0, 1]
                                                                        MixClampEnum::eMixClamp, PremultRuleEnum::ePremultRuleReference);
                ofxsCopyBackUnprocessedChannels<PIX, nComponents, processR, processG, processB, processA>(srcPix, dstPix);
                dstPix += nComponents;
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ToePlugin
    : public ImageEffect
{
public:
    ToePlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _premultChanged(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || OFX_COMPONENTS_OK(_dstClip->getPixelComponents())) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents())) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _process = ofxsProcessFetchParams(*this);
        _lift = fetchRGBAParam(kParamLift);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = fetchBooleanParam(kParamPremultInvert);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_lift && _premultChanged && _premult && _premultChannel && _premultInvert && _mix && _maskInvert && _maskFringe);
        updateProcessAEnabled();
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(ToeProcessorBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    // the channels to process at time: with (Un)premult on, alpha is not processed (PremultRuleEnum::ePremultRuleReference)
    OfxsProcessChannels processedChannels(double time) const
    {
        OfxsProcessChannels process = _process.atTime(time);
        process.a = process.a && !ofxsPremultAlphaLeftOut(_premult, PremultRuleEnum::ePremultRuleReference, time);

        return process;
    }

    // A is disabled while (Un)premult is on
    void updateProcessAEnabled()
    {
        ofxsPremultUpdateProcessAEnabled(_process.a, _premult, PremultRuleEnum::ePremultRuleReference);
    }

    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL
    {
        ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
    }

    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL
    {
        if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
            _premultChanged->setValue(true);
        }
        if (paramName == kParamPremult) {
            updateProcessAEnabled();
        }
    }

private:
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    OfxsProcessParams _process;
    RGBAParam *_lift;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
    BooleanParam* _premultChanged; // set when the user edits premult
};

void
ToePlugin::setupAndProcess(ToeProcessorBase &processor,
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
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                               _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        if ( (src->getPixelDepth() != dstBitDepth) || (src->getPixelComponents() != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time) );
    }
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    double lift[4];
    _lift->getValueAtTime(time, lift[0], lift[1], lift[2], lift[3]);
    const bool premult = _premult->getValueAtTime(time);
    processor.setValues(processedChannels(time), lift, premult, premult ? _premultChannel->getValueAtTime(time) : 3,
                        _premultInvert->getValueAtTime(time), _mix->getValueAtTime(time));
    processor.process();
}

template <int nComponents>
void
ToePlugin::renderInternal(const RenderArguments &args,
                           BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        ToeProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        ToeProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        ToeProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
ToePlugin::render(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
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
ToePlugin::isIdentity(const IsIdentityArguments &args,
                       Clip * &identityClip,
                       double & /*identityTime*/
                       , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;

    double lift[4];
    _lift->getValueAtTime(time, lift[0], lift[1], lift[2], lift[3]);
    const OfxsProcessChannels process = processedChannels(time);
    // a channel with a Lift of 0 or less changes only where it is negative, which only a float image can be
    const bool canBeNegative = _srcClip && _srcClip->isConnected() && (_srcClip->getPixelDepth() == eBitDepthFloat);
    const OfxsProcessChannels lifted = {
        process.r && (canBeNegative || lift[0] > 0.), process.g && (canBeNegative || lift[1] > 0.),
        process.b && (canBeNegative || lift[2] > 0.), process.a && (canBeNegative || lift[3] > 0.)
    };
    if ( (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) ||
         ( _srcClip && _srcClip->isConnected() &&
           ofxsProcessChannelsNone( lifted, (int)_srcClip->getPixelComponentCount() ) ) ||
         ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

mDeclarePluginFactory(ToePluginFactory, {ofxsThreadSuiteCheck();}, {});
void
ToePluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription kParamPremultAutoDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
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
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

void
ToePluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                     ContextEnum context)
{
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

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // R, G and B by default
    ofxsProcessDescribeParams(desc, page, ProcessAlphaEnum::eProcessAlphaUnchecked);
    {
        RGBAParamDescriptor *param = desc.defineRGBAParam(kParamLift);
        param->setLabel(kParamLiftLabel);
        param->setHint(kParamLiftHint);
        param->setDefault(0., 0., 0., 0.);
        param->setRange(0., 0., 0., 0., DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0., 0., 0., 0., 1., 1., 1., 1.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams(desc, page, /*premultInvert=*/ true, PremultRuleEnum::ePremultRuleReference);
    ofxsMixDescribeParams(desc, page);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
}

ImageEffect*
ToePluginFactory::createInstance(OfxImageEffectHandle handle,
                                  ContextEnum /*context*/)
{
    return new ToePlugin(handle);
}

static ToePluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
