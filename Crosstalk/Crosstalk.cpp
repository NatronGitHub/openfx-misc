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
 * OFX Crosstalk plugin: add or remove the bleeding of each color channel into the others, with curves.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <vector>
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "CrosstalkOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Mixes the color channels into each other through curves, to add or remove the leak of one channel into " \
    "another (crosstalk).\n\n" \
    "Each output channel adds up three curves, one per input channel, each read at that channel's value: " \
    "R' = red(R) + G->R(G) + B->R(B), G' = R->G(R) + green(G) + B->G(B), B' = R->B(R) + G->B(G) + blue(B). " \
    "The red, green and blue curves are the identity by default, and the six crossover curves are 0, so " \
    "the default leaves the image unchanged; with straight-line curves, Crosstalk is a color matrix (see " \
    "ColorMatrix; affine when the minimum of Range is not 0) for the values between the curves' first and last " \
    "control points. A curve is read at the input value (mapped by Range, below): below its first control " \
    "point it keeps the value of that point, above its last one the value of the last one, except that a red, " \
    "green or blue curve left at its default is the identity for every value. Alpha is left unchanged.\n\n" \
    "The curves are drawn on [0, 1]. Range sets the values that this [0, 1] stands for, on both axes: with " \
    "a Range of [0, 4], for example, the curves' control points span the input values from 0 to 4, so that " \
    "scene-linear values above 1 can be shaped too. The default Range, [0, 1], reads the curves at the input " \
    "values.\n\n" \
    "This plug-in needs a host that supports parametric parameters (curves)."
#define kPluginIdentifier "net.sf.openfx.Crosstalk"
// History:
// version 1.0: initial version, with the (Un)premult rule of the reference host (PremultRuleEnum::ePremultRuleReference,
//              SupportExt #414): the colour is multiplied back by the input alpha, black where it is 0 or less,
//              processed as it is where it is 1 or more
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

// the components of the clips (RGB and RGBA only)
#define OFX_COMPONENTS_OK(c) ((c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)

#define kParamCrossover "crossover"
#define kParamCrossoverLabel "Crossover"
#define kParamCrossoverHint \
    "The curves: red, green and blue map each channel to itself; a crossover curve such as R->G is read at " \
    "the red input and added to the green output."

// the curves, in the order of the parametric param's dimensions
enum CurveEnum
{
    eCurveRed = 0,
    eCurveGreen,
    eCurveBlue,
    eCurveRG,
    eCurveRB,
    eCurveGR,
    eCurveGB,
    eCurveBR,
    eCurveBG,
    eCurveCount
};

static const char* const kCurveNames[eCurveCount] = { "red", "green", "blue", "R->G", "R->B", "G->R", "G->B", "B->R", "B->G" };
// the input channel that each curve reads, and the output channel that it adds to
static const int kCurveInput[eCurveCount] = { 0, 1, 2, 0, 0, 1, 1, 2, 2 };
static const int kCurveOutput[eCurveCount] = { 0, 1, 2, 1, 2, 0, 2, 0, 1 };

#define kParamRange "range"
#define kParamRangeLabel "Range"
#define kParamRangeHint \
    "The values that the curves' [0, 1] stands for, on both axes. Each input channel is mapped from Range to " \
    "[0, 1], the curves are read and summed there, and the sum is mapped back from [0, 1] to Range, so that " \
    "the default curves leave the image unchanged for any Range. Widen it, for example to [0, 4], so that " \
    "the control points of the curves span scene-linear values above 1. The default, [0, 1], reads the " \
    "curves at the input values. Unlike the Range of ColorLookup, which only bounds its lookup table, this " \
    "Range remaps both the domain and the output of the curves."

#define kCurveLutSize 1024 // the intervals of the table of a curve between its first and last control points

// A curve, sampled from the host between its first and last control points, constant outside them.
struct CurveLut
{
    enum KindEnum { eIdentity, eZero, eTable } kind;
    double x0;
    double scale; // kCurveLutSize / (x1 - x0), 0 for a single point
    std::vector<float> v;

    CurveLut() : kind(eIdentity), x0(0.), scale(0.) {}

    float eval(float x) const
    {
        switch (kind) {
        case eIdentity:
            return x;
        case eZero:
            return 0.f;
        case eTable:
            break;
        }
        if ( std::isnan(x) ) {
            return x;
        }
        if (scale == 0.) { // a single control point: a constant (and (x - x0) * 0 is NaN for an infinite x)
            return v[0];
        }
        const double p = (std::min)( (std::max)( (x - x0) * scale, 0. ), (double)kCurveLutSize );
        const int i = (std::min)( (int)p, kCurveLutSize - 1 );
        const double f = p - i;

        return (float)( v[i] + f * (v[i + 1] - v[i]) );
    }
};

class CrosstalkProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    const CurveLut* _curves;
    bool _premult;
    int _premultChannel;
    bool _premultInvert;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe;
    double _rangeMin; // the input value read on the curves at 0
    double _rangeWidth; // the width of Range, > 0

public:
    CrosstalkProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _curves(NULL)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _rangeMin(0.)
        , _rangeWidth(1.)
    {
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v, bool maskInvert, bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const CurveLut* curves, double rangeMin, double rangeWidth, bool premult, int premultChannel,
                   bool premultInvert, double mix)
    {
        _curves = curves;
        _rangeMin = rangeMin;
        _rangeWidth = rangeWidth;
        _premult = premult;
        _premultChannel = premultChannel;
        _premultInvert = premultInvert;
        _mix = mix;
    }
};

template <class PIX, int nComponents, int maxValue>
class CrosstalkProcessor
    : public CrosstalkProcessorBase
{
public:
    CrosstalkProcessor(ImageEffect &instance)
        : CrosstalkProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(nComponents == 3 || nComponents == 4);
        assert(_dstImg && _curves);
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
                // the curves work on the values mapped from Range to [0, 1] (an exact no-op for [0, 1])
                float normPix[3];
                for (int c = 0; c < 3; ++c) {
                    normPix[c] = (float)( (unpPix[c] - _rangeMin) / _rangeWidth );
                }
                double sum[3] = {0., 0., 0.};
                for (int k = 0; k < eCurveCount; ++k) {
                    sum[kCurveOutput[k]] += _curves[k].eval(normPix[kCurveInput[k]]);
                }
                for (int c = 0; c < 3; ++c) {
                    tmpPix[c] = (float)(_rangeMin + _rangeWidth * sum[c]);
                }
                tmpPix[3] = unpPix[3];
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        MaskClampEnum::eMaskClampWeight, // the weight mask x Mix is clamped to [0, 1]
                                                                        MixClampEnum::eMixClamp, PremultRuleEnum::ePremultRuleReference);
                if ( (nComponents == 4) && srcPix ) {
                    dstPix[3] = srcPix[3]; // alpha is left unchanged
                }
                dstPix += nComponents;
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class CrosstalkPlugin
    : public ImageEffect
{
public:
    CrosstalkPlugin(OfxImageEffectHandle handle)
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
        _crossover = fetchParametricParam(kParamCrossover);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = fetchBooleanParam(kParamPremultInvert);
        _mix = fetchDoubleParam(kParamMix);
        _range = fetchDouble2DParam(kParamRange);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_crossover && _range && _premultChanged && _premult && _premultChannel && _premultInvert && _mix && _maskInvert && _maskFringe);
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(CrosstalkProcessorBase &, const RenderArguments &args);

    // whether curve k is at its default at time (the identity or 0), and its first and last control points
    bool curveIsDefault(int k, double time, double* x0, double* x1) const;

    // whether every curve is at its default at time (the image is unchanged), without sampling them
    bool curvesAreDefault(double time) const;

    // the curves at time; returns true if they leave the image unchanged
    bool getCurves(double time, CurveLut curves[eCurveCount]) const;

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL
    {
        ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
    }

    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL
    {
        if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
            _premultChanged->setValue(true);
        } else if ( (paramName == kParamRange) && (args.reason == eChangeUserEdit) ) {
            // as ColorLookup's Range: min and max are swapped if the user sets them in the wrong order
            double rmin, rmax;
            _range->getValueAtTime(args.time, rmin, rmax);
            if (rmax < rmin) {
                _range->setValue(rmax, rmin);
            }
        }
    }

private:
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    ParametricParam* _crossover;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert;
    DoubleParam* _mix;
    Double2DParam* _range;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
    BooleanParam* _premultChanged; // set when the user edits premult
};

void
CrosstalkPlugin::setupAndProcess(CrosstalkProcessorBase &processor,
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

    CurveLut curves[eCurveCount];
    getCurves(time, curves);
    double rmin, rmax;
    _range->getValueAtTime(time, rmin, rmax);
    double rangeMin = (std::min)(rmin, rmax);
    double rangeWidth = (std::max)(rmin, rmax) - rangeMin;
    if ( !std::isfinite(rangeMin) ) {
        rangeMin = 0.;
    }
    if ( !(rangeWidth > 0.) || !std::isfinite(rangeWidth) ) {
        // an empty or overflowing Range: a width of 1 (as ColorLookup's Range, which avoids the division by zero)
        rangeWidth = 1.;
    }
    const bool premult = _premult->getValueAtTime(time);
    processor.setValues(curves, rangeMin, rangeWidth, premult, premult ? _premultChannel->getValueAtTime(time) : 3,
                        _premultInvert->getValueAtTime(time), _mix->getValueAtTime(time));
    processor.process();
}

bool
CrosstalkPlugin::curveIsDefault(int k,
                                double time,
                                double* x0,
                                double* x1) const
{
    const int n = _crossover->getNControlPoints(k, time);
    *x0 = *x1 = 0.;
    if (n == 0) {
        return true;
    }
    const std::pair<double, double> first = _crossover->getNthControlPoint(k, time, 0);
    const std::pair<double, double> last = _crossover->getNthControlPoint(k, time, n - 1);
    *x0 = first.first;
    *x1 = last.first;

    // the default curve: (0, 0) and (1, 1) for red, green and blue, (0, 0) and (1, 0) for the others
    return (n == 2) && (first.first == 0.) && (first.second == 0.) && (last.first == 1.) &&
           ( last.second == ( (k < eCurveRG) ? 1. : 0. ) );
}

bool
CrosstalkPlugin::curvesAreDefault(double time) const
{
    for (int k = 0; k < eCurveCount; ++k) {
        double x0, x1;
        if ( !curveIsDefault(k, time, &x0, &x1) ) {
            return false;
        }
    }

    return true;
}

bool
CrosstalkPlugin::getCurves(double time,
                           CurveLut curves[eCurveCount]) const
{
    bool identity = true;

    for (int k = 0; k < eCurveCount; ++k) {
        CurveLut &lut = curves[k];
        double x0, x1;
        if ( curveIsDefault(k, time, &x0, &x1) ) {
            lut.kind = (k < eCurveRG) ? CurveLut::eIdentity : CurveLut::eZero;
            continue;
        }
        identity = false;
        lut.kind = CurveLut::eTable;
        lut.x0 = x0;
        lut.scale = (x1 > x0) ? kCurveLutSize / (x1 - x0) : 0.;
        lut.v.resize(kCurveLutSize + 1);
        for (int i = 0; i <= kCurveLutSize; ++i) {
            const double x = (x1 > x0) ? ( x0 + (x1 - x0) * i / kCurveLutSize ) : x0;
            lut.v[i] = (float)_crossover->getValue(k, time, x);
        }
    }

    return identity;
}

template <int nComponents>
void
CrosstalkPlugin::renderInternal(const RenderArguments &args,
                           BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        CrosstalkProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        CrosstalkProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        CrosstalkProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
CrosstalkPlugin::render(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(OFX_COMPONENTS_OK(dstComponents));
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else {
        assert(dstComponents == ePixelComponentRGB);
        renderInternal<3>(args, dstBitDepth);
    }
}

bool
CrosstalkPlugin::isIdentity(const IsIdentityArguments &args,
                       Clip * &identityClip,
                       double & /*identityTime*/
                       , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;

    if ( (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) || curvesAreDefault(time) ||
         ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

mDeclarePluginFactory(CrosstalkPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
CrosstalkPluginFactory::describe(ImageEffectDescriptor &desc)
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
CrosstalkPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                     ContextEnum context)
{
    // false on the hosts without the suite, and on those whose parametric suite is broken (README-hosts.txt;
    // Support, NatronGitHub/openfx#351)
    if (!getImageEffectHostDescription()->supportsParametricParameter) {
        throwHostMissingSuiteException(kOfxParametricParameterSuite);
    }

    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);

    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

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

    PageParamDescriptor *page = desc.definePageParam("Controls");

    {
        // just before the curves, as ColorLookup's Range (the reference node has no Range: its curves are on
        // [0, 1])
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamRange);
        param->setLabel(kParamRangeLabel);
        param->setDimensionLabels("min", "max");
        param->setHint(kParamRangeHint);
        param->setDefault(0., 1.);
        param->setDoubleType(eDoubleTypePlain);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0., 0., 1., 1.);
        param->setUseHostNativeOverlayHandle(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ParametricParamDescriptor* param = desc.defineParametricParam(kParamCrossover);
        param->setLabel(kParamCrossoverLabel);
        param->setHint(kParamCrossoverHint);
        param->setDimension(eCurveCount);
        // the colours of the curves: the output channel's (the magic colours of ColorLookup, which have the same
        // Rec. 709 luminance)
        const OfxRGBColourD colours[3] = {
            {0.711519527404004, 0.164533420851110, 0.164533420851110},
            {0., 0.546986106552894, 0.},
            {0.288480472595996, 0.288480472595996, 0.835466579148890},
        };
        for (int k = 0; k < eCurveCount; ++k) {
            param->setDimensionLabel(kCurveNames[k], k);
            param->setUIColour( k, colours[kCurveOutput[k]] );
            param->setDimensionDisplayRange(k < eCurveRG ? 0. : -0.5, k < eCurveRG ? 1. : 0.5, k);
            param->addControlPoint(k, 0., 0., 0., false);
            param->addControlPoint(k, 0., 1., k < eCurveRG ? 1. : 0., false);
        }
        param->setRange(0., 1.);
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
CrosstalkPluginFactory::createInstance(OfxImageEffectHandle handle,
                                  ContextEnum /*context*/)
{
    return new CrosstalkPlugin(handle);
}

static CrosstalkPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
