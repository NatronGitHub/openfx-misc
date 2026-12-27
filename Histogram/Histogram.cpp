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
 * OFX Histogram plugin: input and output ranges (levels), with a gamma.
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

#define kPluginName "HistogramOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Adjust the tonal range of an image: its input range from Black to White becomes the output range, with " \
    "a Gamma in between.\n\n" \
    "Each selected channel x becomes outBlack + r^Gamma (outWhite - outBlack), where r = (x - inBlack) / " \
    "(inWhite - inBlack) is clamped to [0, 1]: the values below the input Black become the output Black, and " \
    "those above the input White the output White, so that the defaults clamp the superblacks and " \
    "superwhites of floating-point images to [0, 1] and change nothing else. A Gamma below 1 brightens the " \
    "midtones, above 1 it darkens them; a negative Gamma gives values beyond the output White, and an infinite " \
    "value at the input Black. An input White below Black inverts the image, and an input White equal to Black " \
    "is a step at Black.\n\n" \
    "To see the histogram of an image, use the host's histogram viewer."
#define kPluginIdentifier "net.sf.openfx.Histogram"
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

#define kParamInputRange "inputRange"
#define kParamInputRangeLabel "Input Range"
#define kParamInputRangeHint "The input values that become the output Black (black) and White (white), and the " \
    "power applied in between (gamma)."

#define kParamOutputRange "outputRange"
#define kParamOutputRangeLabel "Output Range"
#define kParamOutputRangeHint "The output values of the input Black (black) and White (white)."

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

// The levels of the input and output ranges: the input from Black to White, clamped to [0, 1], to the power
// Gamma, then from the output Black to White.
class Levels
{
public:
    Levels(double inBlack,
           double inGamma,
           double inWhite,
           double outBlack,
           double outWhite)
        : _inBlack(inBlack)
        , _inGamma(inGamma)
        , _inWhite(inWhite)
        , _outBlack(outBlack)
        , _outWhite(outWhite)
    {
    }

    float eval(float x) const
    {
        if (x != x) {
            return x; // NaN stays NaN
        }
        double r;
        if (_inWhite == _inBlack) {
            r = (x < _inBlack) ? 0. : 1.; // a step at Black
        } else {
            r = (x - _inBlack) / (_inWhite - _inBlack);
            r = (std::min)( (std::max)(r, 0.), 1. );
        }
        if (_inGamma != 1.) {
            // r^Gamma, as the Gamma plug-in computes it (std::pow): a Gamma of 0 makes 1 everywhere, and a negative
            // Gamma gives values above 1, and +inf at r = 0
            r = std::pow(r, _inGamma);
        }
        if (_outWhite == _outBlack) {
            return (float)_outBlack; // also where r is infinite (inf 0 would be NaN)
        }

        return (float)(_outBlack + r * (_outWhite - _outBlack));
    }

private:
    double _inBlack, _inGamma, _inWhite, _outBlack, _outWhite;
};

class HistogramProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    OfxsProcessChannels _process;
    const Levels *_levels;
    bool _premult;
    int _premultChannel;
    bool _premultInvert;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe;

public:
    HistogramProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _levels(NULL)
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
                   const Levels *levels,
                   bool premult,
                   int premultChannel,
                   bool premultInvert,
                   double mix)
    {
        _process = process;
        _levels = levels;
        _premult = premult;
        _premultChannel = premultChannel;
        _premultInvert = premultInvert;
        _mix = mix;
    }
};

template <class PIX, int nComponents, int maxValue>
class HistogramProcessor
    : public HistogramProcessorBase
{
public:
    HistogramProcessor(ImageEffect &instance)
        : HistogramProcessorBase(instance)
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
        assert(_dstImg && _levels);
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
                    tmpPix[c] = process[c] ? _levels->eval(unpPix[c]) : unpPix[c];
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
class HistogramPlugin
    : public ImageEffect
{
public:
    HistogramPlugin(OfxImageEffectHandle handle)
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
        _inputRange = fetchDouble3DParam(kParamInputRange);
        _outputRange = fetchDouble2DParam(kParamOutputRange);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = fetchBooleanParam(kParamPremultInvert);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_inputRange && _outputRange && _premultChanged && _premult && _premultChannel && _premultInvert && _mix &&
               _maskInvert && _maskFringe);
        updateProcessAEnabled();
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(HistogramProcessorBase &, const RenderArguments &args);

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
    Double3DParam *_inputRange;
    Double2DParam *_outputRange;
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
HistogramPlugin::setupAndProcess(HistogramProcessorBase &processor,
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

    double inBlack, inGamma, inWhite, outBlack, outWhite;
    _inputRange->getValueAtTime(time, inBlack, inGamma, inWhite);
    _outputRange->getValueAtTime(time, outBlack, outWhite);
    const Levels levels(inBlack, inGamma, inWhite, outBlack, outWhite);
    const bool premult = _premult->getValueAtTime(time);
    processor.setValues(processedChannels(time), &levels, premult, premult ? _premultChannel->getValueAtTime(time) : 3,
                        _premultInvert->getValueAtTime(time), _mix->getValueAtTime(time));
    processor.process();
}

template <int nComponents>
void
HistogramPlugin::renderInternal(const RenderArguments &args,
                                      BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        HistogramProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        HistogramProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        HistogramProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
HistogramPlugin::render(const RenderArguments &args)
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
HistogramPlugin::isIdentity(const IsIdentityArguments &args,
                                  Clip * &identityClip,
                                  double & /*identityTime*/
                                  , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    // the defaults are the identity on [0, 1], and integer images have no values outside it
    double inBlack, inGamma, inWhite, outBlack, outWhite;
    _inputRange->getValueAtTime(time, inBlack, inGamma, inWhite);
    _outputRange->getValueAtTime(time, outBlack, outWhite);
    const bool clampOnly = (inBlack == 0.) && (inGamma == 1.) && (inWhite == 1.) && (outBlack == 0.) && (outWhite == 1.);
    const bool canBeOutside = _srcClip && _srcClip->isConnected() && (_srcClip->getPixelDepth() == eBitDepthFloat);

    if ( (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) ||
         (clampOnly && !canBeOutside) ||
         ( _srcClip && _srcClip->isConnected() &&
           ofxsProcessChannelsNone( processedChannels(time), (int)_srcClip->getPixelComponentCount() ) ) ||
         ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

mDeclarePluginFactory(HistogramPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
HistogramPluginFactory::describe(ImageEffectDescriptor &desc)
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
HistogramPluginFactory::describeInContext(ImageEffectDescriptor &desc,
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

    // the colour channels by default
    ofxsProcessDescribeParams(desc, page, ProcessAlphaEnum::eProcessAlphaUnchecked);
    {
        Double3DParamDescriptor *param = desc.defineDouble3DParam(kParamInputRange);
        param->setLabel(kParamInputRangeLabel);
        param->setHint(kParamInputRangeHint);
        param->setDimensionLabels("black", "gamma", "white");
        param->setDoubleType(eDoubleTypePlain);
        param->setDefault(0., 1., 1.);
        // Resolve requires range and display range or values are clamped to (-1,1)
        param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 0., 1., 1., 1.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamOutputRange);
        param->setLabel(kParamOutputRangeLabel);
        param->setHint(kParamOutputRangeHint);
        param->setDimensionLabels("black", "white");
        param->setDoubleType(eDoubleTypePlain);
        param->setDefault(0., 1.);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 1., 1.);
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
HistogramPluginFactory::createInstance(OfxImageEffectHandle handle,
                                             ContextEnum /*context*/)
{
    return new HistogramPlugin(handle);
}

static HistogramPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
