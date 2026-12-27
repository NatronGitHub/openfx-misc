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
 * OFX Dither plugin: add uniform random noise to hide color quantization.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <algorithm>
#include <stdint.h> // uint32_t

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsNoise.h" // OFX::Noise::hash32
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "DitherOFX"
#define kPluginGrouping "Draw"
#define kPluginDescription \
    "Adds a little random noise, so that quantizing the image, for example to 8 bits, does not show bands " \
    "in smooth gradients.\n\n" \
    "Each selected channel x becomes x + Amount (u - 1/2) (1 + 2 sqrt(x)), where u is a pseudo-random " \
    "number, uniform in [0, 1), drawn for each pixel and each channel (sqrt(x) is 0 where x is not " \
    "positive): the noise grows with the value, from half of Amount above and below black to 1.5 Amount " \
    "above and below white. " \
    "In floating point, the mean of the image is unchanged; the noise has no spatial correlation. With Mono " \
    "Dither, the channels of a pixel share the same number. A negative Amount flips the noise.\n\n" \
    "The pattern depends on the pixel position and on Seed. Unless Static Seed is checked, the frame number " \
    "is added to Seed, so that each frame gets its own pattern (frame f with Seed s has the pattern of " \
    "Static Seed with Seed s + f); two seeds give unrelated patterns.\n\n" \
    "(Un)premult is off by default, and it is not checked when a premultiplied input is connected. When it " \
    "is on, the noise is added to the unpremultiplied values, which are then multiplied again by the input " \
    "alpha, and the alpha is left as it is: A is not processed, and its checkbox is disabled."
#define kPluginIdentifier "net.sf.openfx.Dither"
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

#define kParamAmount "amount"
#define kParamAmountLabel "Amount"
#define kParamAmountHint "The amplitude of the noise: up to half of it above and below black, growing to 1.5 " \
    "times it at white."

#define kParamMonoDither "monoDither"
#define kParamMonoDitherLabel "Mono Dither"
#define kParamMonoDitherHint "One random number per pixel, shared by all the channels, instead of one per channel."

#define kParamSeed "seed"
#define kParamSeedLabel "Seed"
#define kParamSeedHint "Seed of the random pattern: give each Dither its own value, so that their noises differ."

#define kParamStaticSeed "staticSeed"
#define kParamStaticSeedLabel "Static Seed"
#define kParamStaticSeedHint "Normally, the pattern changes with every frame (the frame number is added to Seed). " \
    "Checked: every frame gets the same pattern."

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

// The seed of the pattern: Seed, plus the frame number unless the seed is static (a frame beyond the range of
// int, or NaN, counts as 0), hashed, so that the patterns of two seeds are unrelated; the sum wraps around (the
// pattern repeats only after 2^32 seeds).
static uint32_t
ditherSeed(int seed,
           bool staticSeed,
           double time)
{
    const double f = std::floor(time);
    uint32_t result = (uint32_t)seed;
    if ( !staticSeed && (std::fabs(f) < (double)INT_MAX) ) {
        result += (uint32_t)(int64_t)f;
    }

    return OFX::Noise::hash32(result);
}

class DitherProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    OfxsProcessChannels _process;
    double _amount;
    bool _mono;
    uint32_t _seedHash;
    bool _premult;
    int _premultChannel;
    bool _premultInvert;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe;

public:
    DitherProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _amount(0.)
        , _mono(false)
        , _seedHash(0)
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
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v, bool maskInvert, bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const OfxsProcessChannels& process,
                   double amount,
                   bool mono,
                   uint32_t seedHash,
                   bool premult,
                   int premultChannel,
                   bool premultInvert,
                   double mix)
    {
        _process = process;
        // a NaN Amount (from an expression) adds no noise, as Amount 0 does
        _amount = (amount == amount) ? amount : 0.;
        _mono = mono;
        _seedHash = seedHash;
        _premult = premult;
        _premultChannel = premultChannel;
        _premultInvert = premultInvert;
        _mix = mix;
    }

protected:
    // the number u - 1/2 of pixel (x, y) and channel c, u uniform in [0, 1): the chained hash of the seed, the
    // coordinates and the channel, whose top 24 bits make a float in [0, 1) exactly
    float offset(int x,
                 int y,
                 int c) const
    {
        const uint32_t h = OFX::Noise::hash32( (uint32_t)c, OFX::Noise::hash32( (uint32_t)y, OFX::Noise::hash32( (uint32_t)x, _seedHash ) ) );

        return (float)(h >> 8) * (1.f / 16777216.f) - 0.5f;
    }

    // the noise grows with the value: Amount (u - 1/2) times 1 + 2 sqrt(v) at v >= 0, times 1 below
    static float noiseScale(float v)
    {
        return v > 0.f ? 1.f + 2.f * std::sqrt(v) : 1.f;
    }
};

template <class PIX, int nComponents, int maxValue>
class DitherProcessor
    : public DitherProcessorBase
{
public:
    DitherProcessor(ImageEffect &instance)
        : DitherProcessorBase(instance)
    {
    }

private:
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
                const float monoOffset = _mono ? offset(x, y, 0) : 0.f;
                for (int c = 0; c < 4; ++c) {
                    // NaN and the infinities are left as they are (an infinite noise would make NaN); with
                    // (Un)premult, alpha is not processed (processedChannels())
                    if ( process[c] && (std::fabs(unpPix[c]) <= FLT_MAX) ) {
                        // in double, clamped to the float range: a huge Amount stays finite (inf 0 would be NaN)
                        const double v = unpPix[c] + _amount * (_mono ? monoOffset : offset(x, y, c)) * noiseScale(unpPix[c]);
                        tmpPix[c] = (float)(std::min)( (std::max)(v, -(double)FLT_MAX), (double)FLT_MAX );
                    } else {
                        tmpPix[c] = unpPix[c];
                    }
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
class DitherPlugin
    : public ImageEffect
{
public:
    DitherPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || OFX_COMPONENTS_OK(_dstClip->getPixelComponents())) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents())) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _process = ofxsProcessFetchParams(*this);
        _amount = fetchDoubleParam(kParamAmount);
        _mono = fetchBooleanParam(kParamMonoDither);
        _seed = fetchIntParam(kParamSeed);
        _staticSeed = fetchBooleanParam(kParamStaticSeed);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = fetchBooleanParam(kParamPremultInvert);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        assert(_amount && _mono && _seed && _staticSeed && _premult && _premultChannel && _premultInvert && _mix && _maskInvert && _maskFringe);
        updateProcessAEnabled();
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(DitherProcessorBase &, const RenderArguments &args);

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

    virtual void changedParam(const InstanceChangedArgs & /*args*/, const std::string &paramName) OVERRIDE FINAL
    {
        if (paramName == kParamPremult) {
            updateProcessAEnabled();
        }
    }

private:
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    OfxsProcessParams _process;
    DoubleParam *_amount;
    BooleanParam *_mono;
    IntParam *_seed;
    BooleanParam *_staticSeed;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
};

void
DitherPlugin::setupAndProcess(DitherProcessorBase &processor,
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

    const bool premult = _premult->getValueAtTime(time);
    processor.setValues(processedChannels(time), _amount->getValueAtTime(time), _mono->getValueAtTime(time),
                        ditherSeed( _seed->getValueAtTime(time), _staticSeed->getValueAtTime(time), time ),
                        premult, premult ? _premultChannel->getValueAtTime(time) : 3,
                        _premultInvert->getValueAtTime(time), _mix->getValueAtTime(time));
    processor.process();
}

template <int nComponents>
void
DitherPlugin::renderInternal(const RenderArguments &args,
                             BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        DitherProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        DitherProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        DitherProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
DitherPlugin::render(const RenderArguments &args)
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
DitherPlugin::isIdentity(const IsIdentityArguments &args,
                         Clip * &identityClip,
                         double & /*identityTime*/
                         , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    const double amount = _amount->getValueAtTime(time);

    if ( (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) ||
         (amount == 0.) || (amount != amount) || // a NaN Amount adds no noise either
         ( _srcClip && _srcClip->isConnected() &&
           ofxsProcessChannelsNone( processedChannels(time), (int)_srcClip->getPixelComponentCount() ) ) ||
         ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

mDeclarePluginFactory(DitherPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
DitherPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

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
DitherPluginFactory::describeInContext(ImageEffectDescriptor &desc,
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

    // all the channels by default
    ofxsProcessDescribeParams(desc, page, ProcessAlphaEnum::eProcessAlphaChecked);
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamAmount);
        param->setLabel(kParamAmountLabel);
        param->setHint(kParamAmountHint);
        param->setDefault(0.1);
        param->setRange(-DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0.0001, 1.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamMonoDither);
        param->setLabel(kParamMonoDitherLabel);
        param->setHint(kParamMonoDitherHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamSeed);
        param->setLabel(kParamSeedLabel);
        param->setHint(kParamSeedHint);
        param->setDefault(1);
        param->setRange(INT_MIN, INT_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0, 1);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamStaticSeed);
        param->setLabel(kParamStaticSeedLabel);
        param->setHint(kParamStaticSeedHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams(desc, page, /*premultInvert=*/ true, PremultRuleEnum::ePremultRuleReference);
    ofxsMixDescribeParams(desc, page);
}

ImageEffect*
DitherPluginFactory::createInstance(OfxImageEffectHandle handle,
                                    ContextEnum /*context*/)
{
    return new DitherPlugin(handle);
}

static DitherPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
