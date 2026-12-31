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
 * OFX AddMix plugin: A and B weighted by two curves of the alpha of A, and added.
 */

#include <cassert>
#include <cmath>
#include <cfloat>
#include <algorithm>
#include <vector>
#include <initializer_list>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"
#include "ofxsTime.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

#include "ofxsMerging.h" // MergeComponents

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "AddMixOFX"
#define kPluginGrouping "Merge"
#define kPluginDescription \
    "Add A and B, each multiplied by a curve of the alpha of A: A x lutA(a) + B x lutB(a), where a is the " \
    "alpha of A clamped to [0, 1].\n" \
    "With the default curves (lutA(a) = a, lutB(a) = 1 - a), this is A over B for an unpremultiplied A, or " \
    "the over of a premultiplied A with Premultiplied checked, which then adds A where its alpha is 0: " \
    "shaping the two curves gives softer or more glowing edges than over.\n" \
    "The output alpha is 1 - lutB(a) x (1 - alpha of B): the alpha of over with the default curves.\n" \
    "A channel that is not selected in A or B is 0 there; the channels that are not written to the output " \
    "are those of B. Mix and the Mask blend the result with B.\n" \
    "The output is RGBA; an RGB input is opaque (its alpha is 1), and an Alpha input has colors 0.\n" \
    "On a host without parametric parameters, the curves are the default ones."

#define kPluginIdentifier "net.sf.openfx.AddMix"
// History:
// version 1.0: initial version (not released yet, #557: with a mask, the weight of the mask (after Invert Mask and
//              Fringe) times Mix is clamped to [0, 1], so a mask outside [0, 1] does not extrapolate the result,
//              and with a mask, a Mix above 1 no longer extrapolates either; without a mask it still does)
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kClipA "A"
#define kClipAHint "The image added to B, weighted by the A curve of its alpha."
#define kClipB "B"
#define kClipBHint "The main input, weighted by the B curve of the alpha of A. This input is passed through when the node is disabled."

// the channel checkboxes: A, B and Output, each with R, G, B and A (all on by default)
#define kParamAChannels "AChannels"
#define kParamAChannelsLabel "A Channels"
#define kParamAChannelsHint "Channels to use from input A (the other channels are 0)."
#define kParamBChannels "BChannels"
#define kParamBChannelsLabel "B Channels"
#define kParamBChannelsHint "Channels to use from input B (the other channels are 0)."
#define kParamOutputChannels "OutputChannels"
#define kParamOutputChannelsLabel "Output"
#define kParamOutputChannelsHint "Channels of the result to write to the output (the other channels are those of B)."

#define kParamPremultiplied "premultiplied"
#define kParamPremultipliedLabel "Premultiplied"
#ifdef ADDMIX_NK_COMPAT
#define kParamPremultipliedHint \
    "Compensate for input A being premultiplied: the colors of A are divided by its alpha before they are " \
    "multiplied by the A curve (with the default curve, A is then added as it is): A is multiplied by " \
    "A curve / alpha, read at 129 alphas from 0 to 1 in steps of 1/128 and interpolated linearly between " \
    "them; below 1/128, it is its value at 1/128. With Nonlinear, the positive colors of A give " \
    "that weight x alpha x A / (alpha + A), so 0 where the alpha of A is 0."
#else
#define kParamPremultipliedHint \
    "Compensate for input A being premultiplied: the colors of A are divided by its alpha before they are " \
    "multiplied by the A curve (with the default curve, A is then added as it is). Where the alpha of A is " \
    "below 1/1024, A is divided by 1/1024 and the curve read there, except for the positive colors of A with " \
    "Nonlinear: they give A curve x A / (alpha + A), so 0 where the alpha of A is 0."
#endif

#define kParamNonlinear "nonlinear"
#define kParamNonlinearLabel "Nonlinear"
#define kParamNonlinearHint \
    "Perform the merge in a nonlinear space, where 0 to infinity is compressed into 0 to 1 by x / (1 + x) " \
    "(negative values are left as they are), and expand the result back: this may give better results " \
    "when B has a high dynamic range. Alpha is not compressed. Where the sum reaches 1 (with curves that add " \
    "up to more than 1), the result is the largest float, or infinity if A or B is infinite."

#define kParamLut "lut"
#define kParamLutLabel "Lookup Curves"
#define kParamLutHint \
    "The A and B curves, of the alpha of A (clamped to [0, 1]): the colors of A are multiplied by the A " \
    "curve, those of B by the B curve, and they are added. The output alpha is 1 - B curve x (1 - alpha " \
    "of B)."
#define kParamLutA "A"
#define kParamLutB "B"

// the resolution of the curves (they are read in a table of kLutSize + 1 values from 0 to 1)
static constexpr int kLutSize = 1024;

#ifdef ADDMIX_NK_COMPAT
// The compatibility build: ADDMIX_NK_COMPAT is not defined by default, and no build option or parameter defines it
// (set it by hand, -DADDMIX_NK_COMPAT). With Premultiplied, it reads the weight of A, lutA(a) / a, in a table of
// kPremultLutSize + 1 values, at a = i / kPremultLutSize, interpolated linearly, the first one being the value at
// 1 / kPremultLutSize; with Nonlinear, a positive A gives that weight x a x A / (a + A). That is what the reference
// host's renders show (with lutA(0) != 0, #628). The default build computes lutA(d) / d, d = max(a, 1 / kLutSize),
// and lutA(a) A / (a + A). kLutSize is a multiple of kPremultLutSize, so the table's values are those of the curve.
static constexpr int kPremultLutSize = 128;
static_assert(kLutSize % kPremultLutSize == 0, "the premultiplied weights are read at points of the curve table");
#endif

static const char* const kChannelSuffix[4] = { "R", "G", "B", "A" };

// x / (1 + x) for x > 0 (1 for +inf), x otherwise
inline double
compress(double x)
{
    if (x <= 0.) {
        return x;
    }

    return std::isinf(x) ? 1. : x / (1. + x);
}

// the inverse of compress: u / (1 - u) for 0 < u < 1. A sum u >= 1 is +inf where an input is infinite, else
// (curves that add up to more than 1) the largest float: finite inputs give a finite result. NaN stays NaN.
inline double
expand(double u,
       bool infiniteInput)
{
    if (u >= 1.) {
        return infiniteInput ? HUGE_VAL : (double)FLT_MAX;
    }

    return (u > 0.) ? u / (1. - u) : u;
}

// v as a float: a finite v beyond the float range (FLT_MAX times an integer depth's maximum) gives +-FLT_MAX, an
// infinite v stays infinite, and NaN stays NaN
inline float
toFloat(double v)
{
    return ( std::isfinite(v) && (std::fabs(v) > FLT_MAX) ) ? (float)std::copysign( (double)FLT_MAX, v ) : (float)v;
}

// w * v, but 0 where the weight is 0 (also for an infinite v)
inline double
weighted(double w,
         double v)
{
    return (w == 0.) ? 0. : w * v;
}

// a curve, read from its table at c in [0, 1] by linear interpolation
inline double
lutValue(const std::vector<double>& lut,
         double c)
{
    const int size = (int)lut.size() - 1;
#ifdef ADDMIX_NK_COMPAT
    assert(size == kLutSize || size == kPremultLutSize);
#else
    assert(size == kLutSize);
#endif
    const double p = c * size;
    const int i = (std::min)( (int)p, size - 1 );
    const double f = p - i;

    return lut[i] + f * (lut[i + 1] - lut[i]);
}

#ifdef ADDMIX_NK_COMPAT
// the weight of a premultiplied A, lutA(a) / a, at a = i / kPremultLutSize (i from 1; at i = 0 that of i = 1)
inline std::vector<double>
premultWeights(const std::vector<double>& lutA)
{
    assert(lutA.size() == kLutSize + 1);
    std::vector<double> w(kPremultLutSize + 1);
    for (int i = 1; i <= kPremultLutSize; ++i) {
        w[i] = lutA[i * (kLutSize / kPremultLutSize)] * kPremultLutSize / i;
    }
    w[0] = w[1];

    return w;
}
#endif

class AddMixProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImgA;
    const Image *_srcImgB;
    // the component counts of the images of _srcImgA and _srcImgB (0 without an image)
    int _srcNCompsA;
    int _srcNCompsB;
    const Image *_maskImg;
    bool _doMasking;
    bool _maskInvert;
    bool _maskFringe;
    double _mix;
    bool _premultiplied;
    bool _nonlinear;
    bool _aChannels[4];
    bool _bChannels[4];
    bool _outputChannels[4];
    std::vector<double> _lutA;
    std::vector<double> _lutB;
#ifdef ADDMIX_NK_COMPAT
    std::vector<double> _premultWeightA; // premultWeights(_lutA)
#endif

public:
    AddMixProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImgA(NULL)
        , _srcImgB(NULL)
        , _srcNCompsA(0)
        , _srcNCompsB(0)
        , _maskImg(NULL)
        , _doMasking(false)
        , _maskInvert(false)
        , _maskFringe(false)
        , _mix(1.)
        , _premultiplied(false)
        , _nonlinear(false)
        , _aChannels()
        , _bChannels()
        , _outputChannels()
    {
    }

    void setSrcImg(const Image *A,
                   const Image *B)
    {
        _srcImgA = A;
        _srcImgB = B;
        _srcNCompsA = A ? A->getPixelComponentCount() : 0;
        _srcNCompsB = B ? B->getPixelComponentCount() : 0;
    }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe)
    {
        _doMasking = true;
        _maskImg = v;
        _maskInvert = maskInvert;
        _maskFringe = maskFringe;
    }

    void setValues(double mix,
                   bool premultiplied,
                   bool nonlinear,
                   const bool aChannels[4],
                   const bool bChannels[4],
                   const bool outputChannels[4],
                   const std::vector<double>& lutA,
                   const std::vector<double>& lutB)
    {
        _mix = mix;
        _premultiplied = premultiplied;
        _nonlinear = nonlinear;
        std::copy(aChannels, aChannels + 4, _aChannels);
        std::copy(bChannels, bChannels + 4, _bChannels);
        std::copy(outputChannels, outputChannels + 4, _outputChannels);
        _lutA = lutA;
        _lutB = lutB;
#ifdef ADDMIX_NK_COMPAT
        _premultWeightA = premultWeights(lutA);
#endif
    }
};


template <class PIX, int nComponents, int maxValue>
class AddMixProcessor
    : public AddMixProcessorBase
{
public:
    AddMixProcessor(ImageEffect &instance)
        : AddMixProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(nComponents == 3 || nComponents == 4);
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        PIX bufA[4]; // an A or B pixel as RGBA (pixelInComponents: an RGB pixel is opaque, an Alpha pixel (0, 0, 0, a))
        PIX bufB[4];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPixA = MergeComponents::pixelInComponents<PIX, 4, maxValue>( (const PIX *) (_srcImgA ? _srcImgA->getPixelAddress(x, y) : 0), _srcNCompsA, bufA );
                // as RGBA, so also in the Output's components (RGB or RGBA) for the channels of B and the mix
                const PIX *srcPixB = MergeComponents::pixelInComponents<PIX, 4, maxValue>( (const PIX *) (_srcImgB ? _srcImgB->getPixelAddress(x, y) : 0), _srcNCompsB, bufB );
                double a[4] = {0., 0., 0., 0.};
                double b[4] = {0., 0., 0., 0.};
                for (int c = 0; c < 4; ++c) {
                    a[c] = (srcPixA && _aChannels[c]) ? srcPixA[c] / (double)maxValue : 0.;
                    b[c] = (srcPixB && _bChannels[c]) ? srcPixB[c] / (double)maxValue : 0.;
                }
                // the curves at the alpha of A, clamped to [0, 1] (also NaN gives 0)
                const double alpha = (a[3] > 0.) ? (std::min)(a[3], 1.) : 0.;
                const double wA = lutValue(_lutA, alpha);
                const double wB = lutValue(_lutB, alpha);
#ifdef ADDMIX_NK_COMPAT
                // with Premultiplied: the weight of A, lutA(alpha) / alpha read in _premultWeightA, and with
                // Nonlinear, for a positive A, that weight times alpha in place of lutA(alpha)
                const double wAPremult = lutValue(_premultWeightA, alpha);
                const double wANonlinear = wAPremult * alpha;
#else
                // with Premultiplied: the weight of A is lutA(d) / d, d = max(alpha, 1 / kLutSize), and with
                // Nonlinear, for a positive A, lutA(alpha)
                const double d = (std::max)(alpha, 1. / kLutSize);
                const double wAPremult = lutValue(_lutA, d) / d;
                const double wANonlinear = wA;
#endif
                for (int c = 0; c < 3; ++c) {
                    double termA;
                    if (!_premultiplied) {
                        termA = weighted(wA, _nonlinear ? compress(a[c]) : a[c]);
                    } else if ( _nonlinear && (a[c] > 0.) ) {
                        // wANonlinear * compress(A / alpha) = wANonlinear * A / (alpha + A)
                        termA = std::isinf(a[c]) ? wANonlinear : weighted( wANonlinear, a[c] / (alpha + a[c]) );
                    } else {
                        termA = weighted(wAPremult, a[c]);
                    }
                    const double termB = weighted(wB, _nonlinear ? compress(b[c]) : b[c]);
                    const double v = _nonlinear ? expand( termA + termB, std::isinf(a[c]) || std::isinf(b[c]) ) : (termA + termB);
                    tmpPix[c] = _outputChannels[c] ? toFloat(v * maxValue) : (srcPixB ? (float)srcPixB[c] : 0.f);
                }
                if (nComponents == 4) {
                    const double v = 1. - weighted(wB, 1. - b[3]);
                    tmpPix[3] = _outputChannels[3] ? toFloat(v * maxValue) : (srcPixB ? (float)srcPixB[3] : 0.f);
                }
                // without a mask, as the reference host, Mix extrapolates on both sides of [0, 1]; with a mask, the
                // weight of the mask times Mix is clamped to [0, 1], a Mix above 1 included (#557)
                ofxsMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, x, y, srcPixB, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                 MaskClampEnum::eMaskClampWeight, MixClampEnum::eMixClampNone);
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // multiThreadProcessImages
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class AddMixPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    AddMixPlugin(OfxImageEffectHandle handle,
                 bool supportsParametricParameter)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClipA(NULL)
        , _srcClipB(NULL)
        , _maskClip(NULL)
        , _aChannels()
        , _bChannels()
        , _outputChannels()
        , _premultiplied(NULL)
        , _nonlinear(NULL)
        , _lut(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _maskFringe(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClipA = fetchClip(kClipA);
        assert( _srcClipA && (!_srcClipA->isConnected() || _srcClipA->getPixelComponents() == ePixelComponentRGB ||
                              _srcClipA->getPixelComponents() == ePixelComponentRGBA ||
                              _srcClipA->getPixelComponents() == ePixelComponentAlpha) );
        _srcClipB = fetchClip(kClipB);
        assert( _srcClipB && (!_srcClipB->isConnected() || _srcClipB->getPixelComponents() == ePixelComponentRGB ||
                              _srcClipB->getPixelComponents() == ePixelComponentRGBA ||
                              _srcClipB->getPixelComponents() == ePixelComponentAlpha) );
        _maskClip = fetchClip("Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        for (int c = 0; c < 4; ++c) {
            _aChannels[c] = fetchBooleanParam(std::string(kParamAChannels) + kChannelSuffix[c]);
            _bChannels[c] = fetchBooleanParam(std::string(kParamBChannels) + kChannelSuffix[c]);
            _outputChannels[c] = fetchBooleanParam(std::string(kParamOutputChannels) + kChannelSuffix[c]);
            assert(_aChannels[c] && _bChannels[c] && _outputChannels[c]);
        }
        _premultiplied = fetchBooleanParam(kParamPremultiplied);
        _nonlinear = fetchBooleanParam(kParamNonlinear);
        assert(_premultiplied && _nonlinear);
        if (supportsParametricParameter) {
            _lut = fetchParametricParam(kParamLut);
        }
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        assert(_mix && _maskInvert && _maskFringe);
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(AddMixProcessorBase &, const RenderArguments &args);

    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /* the union of the connected inputs' frame ranges, in the general context */
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /* the table of a curve at time t: the default curve if the host has no parametric parameters */
    std::vector<double> lutAtTime(int curve, double time) const
    {
        std::vector<double> lut(kLutSize + 1);
        for (int i = 0; i <= kLutSize; ++i) {
            const double p = double(i) / kLutSize;
            lut[i] = _lut ? _lut->getValue(curve, time, p) : ( (curve == 0) ? p : 1. - p );
        }

        return lut;
    }

    /* is the output B everywhere at time t (Mix 0, or no channel written)? */
    bool outputIsB(double time) const
    {
        if (_mix->getValueAtTime(time) == 0.) {
            return true;
        }
        for (int c = 0; c < 4; ++c) {
            if ( _outputChannels[c]->getValueAtTime(time) ) {
                return false;
            }
        }

        return true;
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClipA;
    Clip *_srcClipB;
    Clip *_maskClip;
    BooleanParam* _aChannels[4];
    BooleanParam* _bChannels[4];
    BooleanParam* _outputChannels[4];
    BooleanParam* _premultiplied;
    BooleanParam* _nonlinear;
    ParametricParam* _lut; // NULL on hosts without parametric parameters
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
};


/* set up and run a processor */
void
AddMixPlugin::setupAndProcess(AddMixProcessorBase &processor,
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
    auto_ptr<const Image> srcA( _srcClipA->isConnected() ? _srcClipA->fetchImage(time) : 0 );
    auto_ptr<const Image> srcB( _srcClipB->isConnected() ? _srcClipB->fetchImage(time) : 0 );
    for (const Image* src : { srcA.get(), srcB.get() }) {
        if (src) {
# ifndef NDEBUG
            checkBadRenderScaleOrField(src, args);
# endif
            // an input with other components is read as RGBA (pixelInComponents), like in Merge (issue #487)
            const int srcNComps = src->getPixelComponentCount();
            if ( (src->getPixelDepth() != dstBitDepth) || ( (srcNComps != 1) && (srcNComps != 3) && (srcNComps != 4) ) ) {
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
    }

    const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time) );
    }

    bool aChannels[4], bChannels[4], outputChannels[4];
    for (int c = 0; c < 4; ++c) {
        aChannels[c] = _aChannels[c]->getValueAtTime(time);
        bChannels[c] = _bChannels[c]->getValueAtTime(time);
        outputChannels[c] = _outputChannels[c]->getValueAtTime(time);
    }
    processor.setValues( _mix->getValueAtTime(time), _premultiplied->getValueAtTime(time),
                         _nonlinear->getValueAtTime(time), aChannels, bChannels, outputChannels,
                         lutAtTime(0, time), lutAtTime(1, time) );
    processor.setDstImg( dst.get() );
    processor.setSrcImg( srcA.get(), srcB.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // AddMixPlugin::setupAndProcess

// the overridden render function
void
AddMixPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClipA->isConnected() || _srcClipA->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClipA->isConnected() || _srcClipA->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert( kSupportsMultipleClipPARs   || !_srcClipB->isConnected() || _srcClipB->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClipB->isConnected() || _srcClipB->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(dstComponents == ePixelComponentRGB || dstComponents == ePixelComponentRGBA);
    if (dstComponents == ePixelComponentRGBA) {
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            AddMixProcessor<unsigned char, 4, 255> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            AddMixProcessor<unsigned short, 4, 65535> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            AddMixProcessor<float, 4, 1> fred(*this);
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
            AddMixProcessor<unsigned char, 3, 255> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            AddMixProcessor<unsigned short, 3, 65535> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            AddMixProcessor<float, 3, 1> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // AddMixPlugin::render

// The OFX spec only calls kOfxImageEffectActionGetTimeDomain in the general context (AddMix's only one), and its default
// counts only the non-optional inputs: B and A are optional, so it would be infinite (Natron#3010). The Mask never
// counts.
bool
AddMixPlugin::getTimeDomain(OfxRangeD &range)
{
    if (getContext() != eContextGeneral) {
        return false;
    }

    return ofxsTimeDomainUnionOfConnectedClips({ _srcClipB, _srcClipA }, range);
}

// the union of the RoDs of A and B (B's where the output is B)
bool
AddMixPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                    OfxRectD &rod)
{
    const double time = args.time;
    const bool a = _srcClipA->isConnected() && !outputIsB(time);
    const bool b = _srcClipB->isConnected();

    if (!a && !b) {
        return false;
    }
    if (b) {
        rod = _srcClipB->getRegionOfDefinition(time);
    }
    if (a) {
        const OfxRectD rodA = _srcClipA->getRegionOfDefinition(time);
        if (b) {
            Coords::rectBoundingBox(rod, rodA, &rod);
        } else {
            rod = rodA;
        }
    }

    return true;
}

bool
AddMixPlugin::isIdentity(const IsIdentityArguments &args,
                         Clip * &identityClip,
                         double & /*identityTime*/
                         , int& /*view*/, std::string& /*plane*/)
{
    // A B with other components than the Output (an Alpha or RGB B) is rendered, not passed through: the host would
    // convert it to the Output's RGBA itself, which may give an Alpha B (b, b, b, b) (hostDemo, and Natron 2.5 or a
    // Natron 2.6 project with its Natron 2.5 alpha-to-colour option; Natron 2.6 gives (0, 0, 0, a) by default,
    // Natron's Engine/ImageConvert.cpp), where render() reads it in its own components (pixelInComponents) and gives
    // (0, 0, 0, b) (MergeComponents::inputComponentsDifferFromOutput(), ofxsMerging.h).
    if ( MergeComponents::inputComponentsDifferFromOutput(*_srcClipB, *_dstClip) ) {
        return false;
    }
    // outside the mask RoD, the mask is 0 and render() gives B
    if ( outputIsB(args.time) || ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClipB;

        return true;
    }

    return false;
}

void
AddMixPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // General context: "all input clips may be remapped, as can the output clip" (ofxClipPreferences.rst).
    // The output is RGBA, as in Merge. A and B keep their own components: each is read in them (pixelInComponents), so
    // that an RGB input is opaque and an Alpha input (0, 0, 0, a) whatever the other input is. They are set
    // explicitly: by default, the host maps optional inputs to the most components of the inputs (HostSupport's
    // setDefaultClipPreferences), and the colours of an Alpha input would then be the host's conversion
    // ((a, a, a, a) on hostDemo).
    clipPreferences.setClipComponents(*_dstClip, ePixelComponentRGBA);
    for (Clip* clip : { _srcClipA, _srcClipB }) {
        MergeComponents::setClipOwnComponents(clipPreferences, *clip);
    }
#ifdef OFX_EXTENSIONS_NATRON
    // the output format is the format of the B clip if it is connected
    if ( _srcClipB->isConnected() ) {
        OfxRectI format;
        _srcClipB->getFormat(format);
        clipPreferences.setOutputFormat(format);
    }
#endif
}

mDeclarePluginFactory(AddMixPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
AddMixPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextGeneral);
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
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selectors
#endif
}

// the R, G, B and A checkboxes of a channel selector, all on
static void
defineChannels(ImageEffectDescriptor &desc,
               PageParamDescriptor *page,
               const char* name,
               const char* label,
               const char* hint)
{
    for (int c = 0; c < 4; ++c) {
        BooleanParamDescriptor* param = desc.defineBooleanParam(std::string(name) + kChannelSuffix[c]);
        param->setLabel( (c == 0) ? std::string(label) + " " + kChannelSuffix[c] : std::string(kChannelSuffix[c]) );
        param->setHint(hint);
        param->setDefault(true);
        if (c < 3) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

void
AddMixPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                       ContextEnum /*context*/)
{
    ClipDescriptor* srcClipB = desc.defineClip(kClipB);
    srcClipB->setHint(kClipBHint);
    srcClipB->addSupportedComponent(ePixelComponentRGBA);
    srcClipB->addSupportedComponent(ePixelComponentRGB);
    srcClipB->addSupportedComponent(ePixelComponentAlpha);
    srcClipB->setTemporalClipAccess(false);
    srcClipB->setSupportsTiles(kSupportsTiles);
    srcClipB->setOptional(true);

    ClipDescriptor* srcClipA = desc.defineClip(kClipA);
    srcClipA->setHint(kClipAHint);
    srcClipA->addSupportedComponent(ePixelComponentRGBA);
    srcClipA->addSupportedComponent(ePixelComponentRGB);
    srcClipA->addSupportedComponent(ePixelComponentAlpha);
    srcClipA->setTemporalClipAccess(false);
    srcClipA->setSupportsTiles(kSupportsTiles);
    srcClipA->setOptional(true);

    ClipDescriptor *maskClip = desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    maskClip->setOptional(true);
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    defineChannels(desc, page, kParamAChannels, kParamAChannelsLabel, kParamAChannelsHint);
    defineChannels(desc, page, kParamBChannels, kParamBChannelsLabel, kParamBChannelsHint);
    defineChannels(desc, page, kParamOutputChannels, kParamOutputChannelsLabel, kParamOutputChannelsHint);
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamPremultiplied);
        param->setLabel(kParamPremultipliedLabel);
        param->setHint(kParamPremultipliedHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamNonlinear);
        param->setLabel(kParamNonlinearLabel);
        param->setHint(kParamNonlinearHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
    // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
    if (getImageEffectHostDescription()->supportsParametricParameter) {
        ParametricParamDescriptor* param = desc.defineParametricParam(kParamLut);
        assert(param);
        param->setLabel(kParamLutLabel);
        param->setHint(kParamLutHint);
        param->setDimension(2);
        param->setDimensionLabel(kParamLutA, 0);
        param->setDimensionLabel(kParamLutB, 1);
        const OfxRGBColourD colourA = {0.9, 0.6, 0.3};
        const OfxRGBColourD colourB = {0.3, 0.6, 0.9};
        param->setUIColour(0, colourA);
        param->setUIColour(1, colourB);
        // the alpha of A, from 0 to 1
        param->setRange(0., 1.);
        param->setDimensionDisplayRange(0., 1., 0);
        param->setDimensionDisplayRange(0., 1., 1);
        // A: a, B: 1 - a (time 0, not keyed)
        param->addControlPoint(0, 0., 0., 0., false);
        param->addControlPoint(0, 0., 1., 1., false);
        param->addControlPoint(1, 0., 0., 1., false);
        param->addControlPoint(1, 0., 1., 0., false);
        if (page) {
            page->addChild(*param);
        }
    }

    // Mix extrapolates (eMixClampNone in the render): no hard range
    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/ true, MixClampEnum::eMixClampNone);
} // AddMixPluginFactory::describeInContext

ImageEffect*
AddMixPluginFactory::createInstance(OfxImageEffectHandle handle,
                                    ContextEnum /*context*/)
{
    // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
    return new AddMixPlugin(handle, getImageEffectHostDescription()->supportsParametricParameter);
}

static AddMixPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
