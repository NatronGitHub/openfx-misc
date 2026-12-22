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
 * OFX Gamma plugin.
 */

#include <cmath>
#include <cstring>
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

#define kPluginName "GammaOFX"
#define kPluginGrouping "Color/Math"
#define kPluginDescription "Apply gamma function to the selected channels. The actual function is pow(x,1/max(1e-8,value)). Alpha is left unchanged unless A is checked."
#define kPluginIdentifier "net.sf.openfx.GammaPlugin"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: NaN/inf-safe premultiply (SupportExt #73, #79)
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult (off by default)
//      divides and re-multiplies by 1 - alpha
// version 3.0: the (Un)premult rule of the reference host (SupportExt #414): with (Un)premult on, alpha is left
//      unprocessed even if A is checked (A is then disabled), and the colour is multiplied back by the input alpha:
//      black where it is 0 or less, processed as it is where it is 1 or more
// in version 3.0 (not released yet, #557): the weight of the mask (after Invert Mask and Fringe) times Mix is
//      clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the effect
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 1 // the minor version of version 2
#define kVersionPremultReference 3 // the first major version with PremultRuleEnum::ePremultRuleReference

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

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

#define kParamValue  "value"
#define kParamValueLabel "Value"
#define kParamValueHint  "Gamma value to apply to the selected channels."

#define kParamInvert  "invert"
#define kParamInvertLabel "Invert"
#define kParamInvertHint  "Invert the gamma transform."

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

struct RGBAValues
{
    double r, g, b, a;
    RGBAValues(double v) : r(v), g(v), b(v), a(v) {}

    RGBAValues() : r(0), g(0), b(0), a(0) {}
};

class GammaProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _processR;
    bool _processG;
    bool _processB;
    bool _processA;
    RGBAValues _value;
    bool _premult;
    int _premultChannel;
    bool _premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
    PremultRuleEnum _premultRule; // the (un)premult rule (ofxsMaskMix.h)
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)

public:

    GammaProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _processR(true)
        , _processG(true)
        , _processB(true)
        , _processA(false)
        , _value()
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
    {
    }

    void setSrcImg(const Image *v) {_srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }


    void setPremultInvert(bool v) { _premultInvert = v; }

    void setPremultRule(PremultRuleEnum v) { _premultRule = v; }

    void setMaskClamp(MaskClampEnum v) { _maskClamp = v; }

    void doMasking(bool v) {_doMasking = v; }

    void setValues(bool processR,
                   bool processG,
                   bool processB,
                   bool processA,
                   const RGBAValues& value,
                   bool invert,
                   bool premult,
                   int premultChannel,
                   double mix)
    {
        _processR = processR;
        _processG = processG;
        _processB = processB;
        _processA = processA;
        // the hard minimum of Value (0), for hosts that don't enforce it: a negative value renders as 0
        _value.r = invert ? (std::max)(0., value.r) : ( 1. / (std::max)(1e-8, value.r) );
        _value.g = invert ? (std::max)(0., value.g) : ( 1. / (std::max)(1e-8, value.g) );
        _value.b = invert ? (std::max)(0., value.b) : ( 1. / (std::max)(1e-8, value.b) );
        _value.a = invert ? (std::max)(0., value.a) : ( 1. / (std::max)(1e-8, value.a) );
        _premult = premult;
        _premultChannel = premultChannel;
        _mix = mix;
    }

private:
};


template <class PIX, int nComponents, int maxValue>
class GammaProcessor
    : public GammaProcessorBase
{
public:
    GammaProcessor(ImageEffect &instance)
        : GammaProcessorBase(instance)
    {
    }

private:

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        ofxsProcessRGBA<nComponents>(*this, _processR, _processG, _processB, _processA, procWindow, rs);
    } // multiThreadProcessImages

public:
    // called by ofxsProcessRGBA()
    template<bool processR, bool processG, bool processB, bool processA>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        assert(nComponents >= 1 && nComponents <= 4); // XY (2 components) is supported too
        assert(_dstImg);
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert, _premultRule);
                for (int c = 0; c < 4; ++c) {
                    if (unpPix[c] <= 0.) {
                        // gamma function is not defined for negative values
                        tmpPix[c] = unpPix[c]; // pow would produce NaNs in that case (in Nuke, negative values produce v on output in Grade and Gamma)
                    } else if ( processR && (c == 0) ) {
                        tmpPix[0] = (_value.r != 1.) ? std::pow(unpPix[0], (float)_value.r) : unpPix[0];
                    } else if ( processG && (c == 1) ) {
                        tmpPix[1] = (_value.g != 1.) ? std::pow(unpPix[1], (float)_value.g) : unpPix[1];
                    } else if ( processB && (c == 2) ) {
                        tmpPix[2] = (_value.b != 1.) ? std::pow(unpPix[2], (float)_value.b) : unpPix[2];
                    } else if ( processA && (c == 3) ) {
                        tmpPix[3] = (_value.a != 1.) ? std::pow(unpPix[3], (float)_value.a) : unpPix[3];
                    } else {
                        tmpPix[c] = unpPix[c];
                    }
                }
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        _maskClamp, MixClampEnum::eMixClamp, _premultRule);
                // copy back original values from unprocessed channels
                ofxsCopyBackUnprocessedChannels<PIX, nComponents, processR, processG, processB, processA>(srcPix, dstPix);
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // process
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class GammaPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    GammaPlugin(OfxImageEffectHandle handle,
                unsigned int majorVersion)
        : ImageEffect(handle)
        , _premultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) )
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) )
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _premultChanged(0)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || OFX_COMPONENTS_OK(_dstClip->getPixelComponents())) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents())) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        _value = fetchRGBAParam(kParamValue);
        _invert = fetchBooleanParam(kParamInvert);
        assert(_value);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = ( paramExists(kParamPremultInvert) ? fetchBooleanParam(kParamPremultInvert) : NULL );
        assert(_premult && _premultChannel);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = ( paramExists(kParamMaskFringe) ? fetchBooleanParam(kParamMaskFringe) : NULL );
        assert(_mix && _maskInvert);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);
        updateProcessAEnabled();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(GammaProcessorBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    // with ePremultRuleReference and (Un)premult on, alpha is not processed: A is disabled
    bool alphaLeftOut(double time) const
    {
        return (_premultRule == PremultRuleEnum::ePremultRuleReference) && _premult->getValueAtTime(time);
    }

    void updateProcessAEnabled()
    {
        if (_premultRule == PremultRuleEnum::ePremultRuleReference) {
            _processA->setEnabled( !_premult->getValue() );
        }
    }

private:
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    RGBAParam *_value;
    BooleanParam* _invert;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert; // NULL if there is none (kParamPremultInvert is opt-in)
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    BooleanParam* _premultChanged; // set when the user edits premult
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
GammaPlugin::setupAndProcess(GammaProcessorBase &processor,
                             const RenderArguments &args)
{
    const double time = args.time;

    auto_ptr<Image> dst( _dstClip->fetchImage(time) );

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
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                    _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    // do we do masking
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        bool maskInvert = _maskInvert->getValueAtTime(time);
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)) );
    }

    // set the images
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    // set the render window
    processor.setPremultInvert( (_premultInvert && _premultInvert->getValueAtTime(args.time)) );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    bool processR = _processR->getValueAtTime(time);
    bool processG = _processG->getValueAtTime(time);
    bool processB = _processB->getValueAtTime(time);
    bool processA = _processA->getValueAtTime(time);
    if ( alphaLeftOut(time) ) {
        processA = false;
    }
    RGBAValues value;
    _value->getValueAtTime(time, value.r, value.g, value.b, value.a);
    bool premult = _premult ? _premult->getValueAtTime(time) : false;
    int premultChannel = (premult && _premultChannel) ? _premultChannel->getValueAtTime(time) : 3;
    double mix = _mix->getValueAtTime(time);
    bool invert = _invert->getValueAtTime(time);
    processor.setValues(processR, processG, processB, processA,
                        value, invert, premult, premultChannel, mix);

    processor.setPremultRule(_premultRule);

    processor.setMaskClamp(_maskClamp);
    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // GammaPlugin::setupAndProcess

// the internal render function
template <int nComponents>
void
GammaPlugin::renderInternal(const RenderArguments &args,
                            BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        GammaProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        GammaProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        GammaProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
GammaPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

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
} // GammaPlugin::render

bool
GammaPlugin::isIdentity(const IsIdentityArguments &args,
                        Clip * &identityClip,
                        double & /*identityTime*/
                        , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    double mix = _mix->getValueAtTime(time);

    if (ofxsMixClamped(mix, MixClampEnum::eMixClamp) == 0. /*|| (!processR && !processG && !processB && !processA)*/) {
        identityClip = _srcClip;

        return true;
    }

    {
        bool processR = _processR->getValueAtTime(time);
        bool processG = _processG->getValueAtTime(time);
        bool processB = _processB->getValueAtTime(time);
        bool processA = _processA->getValueAtTime(time);
        if ( alphaLeftOut(time) ) {
            processA = false;
        }
        RGBAValues value;
        _value->getValueAtTime(time, value.r, value.g, value.b, value.a);
        if ( ( !processR || (value.r == 1.) ) &&
             ( !processG || ( value.g == 1.) ) &&
             ( !processB || ( value.b == 1.) ) &&
             ( !processA || ( value.a == 1.) ) ) {
            identityClip = _srcClip;

            return true;
        }
    }

    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
} // GammaPlugin::isIdentity

void
GammaPlugin::changedClip(const InstanceChangedArgs &args,
                         const std::string &clipName)
{
    ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
}

void
GammaPlugin::changedParam(const InstanceChangedArgs &args,
                          const std::string &paramName)
{
    if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        _premultChanged->setValue(true);
    }
    if (paramName == kParamPremult) {
        updateProcessAEnabled();
    }
}

mDeclarePluginFactoryVersioned(GammaPluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
GammaPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription kParamPremultAutoDescription);
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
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
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

template<unsigned int majorVersion>
void
GammaPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                   ContextEnum context)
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

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessR);
        param->setLabel(kParamProcessRLabel);
        param->setHint(kParamProcessRHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessG);
        param->setLabel(kParamProcessGLabel);
        param->setHint(kParamProcessGHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessB);
        param->setLabel(kParamProcessBLabel);
        param->setHint(kParamProcessBHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessA);
        param->setLabel(kParamProcessALabel);
        param->setHint(kParamProcessAHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        RGBAParamDescriptor *param = desc.defineRGBAParam(kParamValue);
        param->setLabel(kParamValueLabel);
        param->setHint(kParamValueHint);
        param->setDefault(1.0, 1.0, 1.0, 1.0);
        param->setRange(0., 0., 0., 0., DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0, 0, 0, 0, 4, 4, 4, 4);
        param->setAnimates(true); // can animate
        if (page) {
            page->addChild(*param);
        }
    }

    // invert
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamInvert);
        param->setLabel(kParamInvertLabel);
        param->setHint(kParamInvertHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams( desc, page, /*premultInvert=*/ true, ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
    ofxsMixDescribeParams(desc, page);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // GammaPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
GammaPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                ContextEnum /*context*/)
{
    return new GammaPlugin(handle, majorVersion);
}

static GammaPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
// version 2: the former (un)premult rule (PremultRuleEnum::ePremultRuleLegacy)
static GammaPluginFactory<2> p_v2(kPluginIdentifier, kPluginVersionMinorV2);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p_v2)

OFXS_NAMESPACE_ANONYMOUS_EXIT
