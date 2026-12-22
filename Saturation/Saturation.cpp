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
 * OFX Saturation plugin.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsMerging.h" // MergeImages2D::MergeLimit
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsLut.h"
#include "ofxsMacros.h"
#include "ofxsParamHelpers.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "SaturationOFX"
#define kPluginGrouping "Color"
#define kPluginDescription "Modify the color saturation of an image.\n" \
    "The luminance is computed with the Luminance Math formula; the default, Rec. 709, is 0.2125 R + 0.7154 G + 0.0721 B."
#define kPluginDescriptionV2 "Modify the color saturation of an image.\n" \
    "The luminance is computed with the Luminance Math formula; the default, Rec. 709, is 0.2126729 R + 0.7151522 G + 0.0721750 B."

#define kPluginIdentifier "net.sf.openfx.SaturationPlugin"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: NaN/inf-safe premultiply (SupportExt #73, #79);
//              the mask-RoD identity test is skipped on hosts without multi-resolution, and premult defaults to
//              false for a non-RGBA source (#240); the saturation can be negative (complementary colours) (#292)
// version 3.0: fix ACES AP1 luminance math (version 2 used CCIR 601); Clamp Black is off by default, so that
//              the default node keeps negative values (#272); the Rec. 709 luminance math has the weights 0.2125,
//              0.7154 and 0.0721 (see kVersionReferenceRec709); as 2.1 otherwise. Version 2.1 is kept, obsolete.
//              The (Un)premult rule of the reference host (SupportExt #414): with (Un)premult on, alpha is left
//              unprocessed even if A is checked (A is then disabled), and the colour is multiplied back by the input
//              alpha: black where it is 0 or less, processed as it is where it is 1 or more.
// versions 2.1 and 3.0: an infinite input gives no NaN (0 inf with Saturation 1, or inf - inf, also in the
//              luminance): the result is the limit of the formula, an infinity of the larger weight, or the finite
//              rest where the infinities cancel (Saturation 1 keeps the input)
// versions 2.1 and 3.0: a Luminance Math value that is not an option (a corrupt project) fails the render with an
//              error (#506)
// versions 2.1 and 3.0: the luminance is SupportExt's OFX::luminance(), whose CCIR 601 coefficients are floats:
//              the CCIR 601 luminance (and version 2's ACES AP1) differs from 2.0's by float rounding only; version
//              3's Rec. 709 is Color::rec709Luminance() instead (ofxsLut.h, see kVersionReferenceRec709)
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult (off by default)
//      divides and re-multiplies by 1 - alpha
// in version 3.0 (not released yet, #557): the weight of the mask (after Invert Mask and Fringe) times Mix is
//      clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the effect
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 1 // the minor version of the obsolete version 2

// the first major version whose Clamp Black is off by default (issue #272)
static constexpr unsigned kVersionClampBlackOff = 3;
// the first major version whose ACES AP1 luminance math is not CCIR 601
static constexpr unsigned kVersionAcesAp1Fixed = 3;
// the first major version whose Rec. 709 luminance has the weights of the tests/nuke reference (0.2125, 0.7154 and
// 0.0721, which round the ITU-R BT.709 weights differently; version 2: 0.2126729, 0.7151522 and 0.0721750)
static constexpr unsigned kVersionReferenceRec709 = 3;
// the first major version with PremultRuleEnum::ePremultRuleReference
static constexpr unsigned kVersionPremultReference = 3;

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

#define kParamSaturation "saturation"
#define kParamSaturationLabel "Saturation"
#define kParamSaturationHint "Color saturation factor to apply. 0 produces grayscale, and a negative value gives the complementary colors."

#define kParamLuminanceMathHint "Formula used to compute luminance from RGB values."

#define kParamClampBlack "clampBlack"
#define kParamClampBlackLabel "Clamp Black"
#define kParamClampBlackHint "All colors below 0 on output are set to 0."

#define kParamClampWhite "clampWhite"
#define kParamClampWhiteLabel "Clamp White"
#define kParamClampWhiteHint "All colors above 1 on output are set to 1."


class SaturationProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _premult;
    int _premultChannel;
    bool _premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
    PremultRuleEnum _premultRule; // the (un)premult rule (ofxsMaskMix.h)
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)
    bool _processR, _processG, _processB, _processA;

public:

    SaturationProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
        , _processR(false)
        , _processG(false)
        , _processB(false)
        , _processA(false)
        , _saturation(0.)
        , _luminanceMath(eLuminanceMathRec709)
        , _rec709Reference(true)
        , _clampBlack(true)
        , _clampWhite(true)
    {
    }

    void setSrcImg(const Image *v)
    {
        _srcImg = v;
    }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe)
    {
        _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe;
    }


    void setPremultInvert(bool v) { _premultInvert = v; }

    void setPremultRule(PremultRuleEnum v) { _premultRule = v; }

    void setMaskClamp(MaskClampEnum v) { _maskClamp = v; }

    void doMasking(bool v)
    {
        _doMasking = v;
    }

    void setValues(double saturation,
                   LuminanceMathEnum luminanceMath,
                   bool rec709Reference,
                   bool clampBlack,
                   bool clampWhite,
                   bool premult,
                   int premultChannel,
                   double mix,
                   bool processR,
                   bool processG,
                   bool processB,
                   bool processA)
    {
        _saturation = saturation;
        _luminanceMath = luminanceMath;
        _rec709Reference = rec709Reference;
        _clampBlack = clampBlack;
        _clampWhite = clampWhite;
        _premult = premult;
        _premultChannel = premultChannel;
        _mix = mix;
        _processR = processR;
        _processG = processG;
        _processB = processB;
        _processA = processA;
    }

    // The luminance of (r, g, b) on T: double, or MergeLimit (the limit where every infinite input is the same
    // huge value, see saturate()). Maximum on a MergeLimit is the larger limit (its operator<).
    template<typename T>
    T luminanceOf(const T& r,
                  const T& g,
                  const T& b) const
    {
        if (_rec709Reference && (_luminanceMath == eLuminanceMathRec709)) {
            return Color::rec709Luminance(r, g, b);
        }

        return OFX::luminance(r, g, b, _luminanceMath);
    }

    // (1 - s) l + s v, the saturated value v of luminance l. An infinite input is kept: only where this makes a
    // NaN from inputs that are not NaN ((1 - s) inf with s = 1, or inf - inf, also in the luminance) is it the
    // limit of the formula, every infinite input (r0, g0, b0) being the same huge value (MergeLimit): a weight 0
    // ignores its term, and opposite infinities of the same weight cancel.
    double saturated(double result,
                     double v,
                     double r0,
                     double g0,
                     double b0) const
    {
        if ( !MergeImages2D::mergeMadeNaN(result, r0, g0, b0, _saturation) ) {
            return result;
        }
        using MergeImages2D::MergeLimit;
        const MergeLimit L = luminanceOf<MergeLimit>(r0, g0, b0);

        return ( (1. - _saturation) * L + _saturation * MergeLimit(v) ).value();
    }

    template<bool processR, bool processG, bool processB, bool processA>
    void saturate(double *r,
                  double *g,
                  double *b,
                  double *a)
    {
        const double r0 = *r;
        const double g0 = *g;
        const double b0 = *b;
        const double l = luminanceOf<double>(r0, g0, b0);
        if (processR) {
            *r = saturated( (1. - _saturation) * l + _saturation * r0, r0, r0, g0, b0 );
        }
        if (processG) {
            *g = saturated( (1. - _saturation) * l + _saturation * g0, g0, r0, g0, b0 );
        }
        if (processB) {
            *b = saturated( (1. - _saturation) * l + _saturation * b0, b0, r0, g0, b0 );
        }
        if (_clampBlack) {
            if (processR) {
                *r = (std::max)(0., *r);
            }
            if (processG) {
                *g = (std::max)(0., *g);
            }
            if (processB) {
                *b = (std::max)(0., *b);
            }
            if (processA) {
                *a = (std::max)(0., *a);
            }
        }
        if (_clampWhite) {
            if (processR) {
                *r = (std::min)(1., *r);
            }
            if (processG) {
                *g = (std::min)(1., *g);
            }
            if (processB) {
                *b = (std::min)(1., *b);
            }
            if (processA) {
                *a = (std::min)(1., *a);
            }
        }
    } // saturate

private:
    double _saturation;
    LuminanceMathEnum _luminanceMath;
    bool _rec709Reference; // version 3: the weights of kVersionReferenceRec709
    bool _clampBlack;
    bool _clampWhite;
};


template <class PIX, int nComponents, int maxValue>
class SaturationProcessor
    : public SaturationProcessorBase
{
public:
    SaturationProcessor(ImageEffect &instance)
        : SaturationProcessorBase(instance)
    {
    }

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
        assert( (!processR && !processG && !processB) || (nComponents == 3 || nComponents == 4) );
        assert( !processA || (nComponents == 1 || nComponents == 4) );
        assert(nComponents == 3 || nComponents == 4);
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
                double t_r = unpPix[0];
                double t_g = unpPix[1];
                double t_b = unpPix[2];
                double t_a = unpPix[3];
                saturate<processR, processG, processB, processA>(&t_r, &t_g, &t_b, &t_a);
                tmpPix[0] = (float)t_r;
                tmpPix[1] = (float)t_g;
                tmpPix[2] = (float)t_b;
                tmpPix[3] = (float)t_a;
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
class SaturationPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    SaturationPlugin(OfxImageEffectHandle handle,
                     unsigned int majorVersion)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _processR(NULL)
        , _processG(NULL)
        , _processB(NULL)
        , _processA(NULL)
        , _saturation(NULL)
        , _luminanceMath(NULL)
        , _clampBlack(NULL)
        , _clampWhite(NULL)
        , _premult(NULL)
        , _premultChannel(NULL)
        , _premultInvert(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _maskFringe(NULL)
        , _premultChanged(NULL)
        , _legacyAcesAp1(majorVersion < kVersionAcesAp1Fixed)
        , _rec709Reference(majorVersion >= kVersionReferenceRec709)
        , _premultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) )
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) )
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _saturation = fetchDoubleParam(kParamSaturation);
        _luminanceMath = fetchChoiceParam(kParamLuminanceMath);
        _clampBlack = fetchBooleanParam(kParamClampBlack);
        _clampWhite = fetchBooleanParam(kParamClampWhite);
        assert(_saturation && _luminanceMath && _clampBlack && _clampWhite);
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

        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        updateProcessAEnabled();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(SaturationProcessorBase &, const RenderArguments &args);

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
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    DoubleParam* _saturation;
    ChoiceParam* _luminanceMath;
    BooleanParam* _clampBlack;
    BooleanParam* _clampWhite;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert; // NULL if there is none (kParamPremultInvert is opt-in)
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    BooleanParam* _premultChanged; // set to true the first time the user connects src
    bool _legacyAcesAp1; // versions 1 and 2 computed "ACES AP1" luminance as CCIR 601, keep it so that old projects render the same
    bool _rec709Reference; // see kVersionReferenceRec709
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
SaturationPlugin::setupAndProcess(SaturationProcessorBase &processor,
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
    if (doMasking) {
        checkBadRenderScaleOrField(mask, args);
        bool maskInvert = _maskInvert->getValueAtTime(time);
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)) );
    }

    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setPremultInvert( (_premultInvert && _premultInvert->getValueAtTime(args.time)) );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    double saturation = _saturation->getValueAtTime(time);
    // not an option (a corrupt project, a buggy host): fail, rather than use an uninitialised luminance (#506)
    LuminanceMathEnum luminanceMath = ofxsChoiceToEnumForRender(*this, _luminanceMath->getValueAtTime(time), eLuminanceMathMaximum, "Unknown luminance math");
    if ( _legacyAcesAp1 && (luminanceMath == eLuminanceMathACESAP1) ) {
        // Before version 3, ACES AP1 fell through to CCIR 601 (missing break)
        luminanceMath = eLuminanceMathCcir601;
    }
    bool clampBlack = _clampBlack->getValueAtTime(time);
    bool clampWhite = _clampWhite->getValueAtTime(time);
    bool premult = _premult ? _premult->getValueAtTime(time) : false;
    int premultChannel = (premult && _premultChannel) ? _premultChannel->getValueAtTime(time) : 3;
    double mix = _mix->getValueAtTime(time);
    bool processR = _processR->getValueAtTime(time);
    bool processG = _processG->getValueAtTime(time);
    bool processB = _processB->getValueAtTime(time);
    const bool processA = _processA->getValueAtTime(time) && !alphaLeftOut(time);
    processor.setPremultRule(_premultRule);
    processor.setMaskClamp(_maskClamp);

    processor.setValues(saturation, luminanceMath, _rec709Reference,
                        clampBlack, clampWhite, premult, premultChannel, mix,
                        processR, processG, processB, processA);
    processor.process();
} // SaturationPlugin::setupAndProcess

// the overridden render function
void
SaturationPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(dstComponents == ePixelComponentRGB || dstComponents == ePixelComponentRGBA);
    if (dstComponents == ePixelComponentRGBA) {
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            SaturationProcessor<unsigned char, 4, 255> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            SaturationProcessor<unsigned short, 4, 65535> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            SaturationProcessor<float, 4, 1> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    } else {
        assert(dstComponents == ePixelComponentRGB);
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            SaturationProcessor<unsigned char, 3, 255> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            SaturationProcessor<unsigned short, 3, 65535> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            SaturationProcessor<float, 3, 1> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // SaturationPlugin::render

bool
SaturationPlugin::isIdentity(const IsIdentityArguments &args,
                             Clip * &identityClip,
                             double & /*identityTime*/
                             , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    double mix = _mix->getValueAtTime(time);

    if (ofxsMixClamped(mix, MixClampEnum::eMixClamp) == 0.) {
        identityClip = _srcClip;

        return true;
    }

    {
        bool processR = _processR->getValueAtTime(time);
        bool processG = _processG->getValueAtTime(time);
        bool processB = _processB->getValueAtTime(time);
        const bool processA = _processA->getValueAtTime(time) && !alphaLeftOut(time);
        if (!processR && !processG && !processB && !processA) {
            identityClip = _srcClip;

            return true;
        }
    }

    bool clampBlack = _clampBlack->getValueAtTime(time);
    bool clampWhite = _clampWhite->getValueAtTime(time);
    if (clampBlack || clampWhite) {
        return false;
    }

    double saturation = _saturation->getValueAtTime(time);
    if (saturation == 1) {
        identityClip = _srcClip;

        return true;
    }

    // the shared helper also skips this test on hosts without multi-resolution (#240)
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
} // SaturationPlugin::isIdentity

void
SaturationPlugin::changedClip(const InstanceChangedArgs &args,
                              const std::string &clipName)
{
    // the shared helper also sets premult to false for non-RGBA sources (#240)
    ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
}

void
SaturationPlugin::changedParam(const InstanceChangedArgs &args,
                               const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        _premultChanged->setValue(true);
    }
    if (paramName == kParamPremult) {
        updateProcessAEnabled();
    }
}

mDeclarePluginFactoryVersioned(SaturationPluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
SaturationPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription( (majorVersion >= kVersionReferenceRec709) ? kPluginDescription kParamPremultAutoDescription :
                               kPluginDescriptionV2 kParamPremultAutoDescription );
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
SaturationPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                           ContextEnum context)
{
    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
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
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamSaturation);
        param->setLabel(kParamSaturationLabel);
        param->setHint(kParamSaturationHint);
        param->setDisplayRange(0., 4.);
        param->setDefault(1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamLuminanceMath);
        param->setLabel(kParamLuminanceMathLabel);
        param->setHint(kParamLuminanceMathHint);
        assert(param->getNOptions() == eLuminanceMathRec709);
        if (majorVersion >= kVersionReferenceRec709) {
            param->appendOption(kParamLuminanceMathOptionRec709Weights);
        } else {
            param->appendOption(kParamLuminanceMathOptionRec709);
        }
        assert(param->getNOptions() == eLuminanceMathRec2020);
        param->appendOption(kParamLuminanceMathOptionRec2020);
        assert(param->getNOptions() == eLuminanceMathACESAP0);
        param->appendOption(kParamLuminanceMathOptionACESAP0);
        assert(param->getNOptions() == eLuminanceMathACESAP1);
        param->appendOption(kParamLuminanceMathOptionACESAP1);
        assert(param->getNOptions() == eLuminanceMathCcir601);
        param->appendOption(kParamLuminanceMathOptionCcir601);
        assert(param->getNOptions() == eLuminanceMathAverage);
        param->appendOption(kParamLuminanceMathOptionAverage);
        assert(param->getNOptions() == eLuminanceMathMaximum);
        param->appendOption(kParamLuminanceMathOptionMaximum);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampBlack);
        param->setLabel(kParamClampBlackLabel);
        param->setHint(kParamClampBlackHint);
        param->setDefault(majorVersion < kVersionClampBlackOff);
        param->setAnimates(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 0);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampWhite);
        param->setLabel(kParamClampWhiteLabel);
        param->setHint(kParamClampWhiteHint);
        param->setDefault(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams( desc, page, /*premultInvert=*/ true, ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
    ofxsMixDescribeParams(desc, page);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // SaturationPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
SaturationPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                        ContextEnum /*context*/)
{
    return new SaturationPlugin(handle, majorVersion);
}

static SaturationPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
// version 2: "ACES AP1" luminance math is computed as CCIR 601
static SaturationPluginFactory<2> p_v2(kPluginIdentifier, kPluginVersionMinorV2);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p_v2)

OFXS_NAMESPACE_ANONYMOUS_EXIT
