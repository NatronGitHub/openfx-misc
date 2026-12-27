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
 * OFX SoftClip plugin: compress high-dynamic-range colors into the 0-1 range.
 */

#include <array>
#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

#include "ofxsLut.h" // Color::rec709Luminance

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "SoftClipOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Compresses bright values smoothly, from Softclip Min up, so that values above 1 end up under 1 instead of being clipped. Compressing each channel alone shifts the " \
    "apparent hue, saturation and contrast of bright colors, so Conversion can first bring them under " \
    "Softclip Max while preserving their hue.\n\n" \
    "The R, G and B channels are processed; alpha is left unchanged. With m = Softclip Min, M = " \
    "Softclip Max, and max the largest of R, G and B:\n" \
    "- Conversion (only where max > M): Preserve Hue and Brightness mixes the color with its " \
    "luminance Y = 0.2125 R + 0.7154 G + 0.0721 B, keeping Y, so that the largest channel becomes M " \
    "(a color whose Y is M or more becomes the grey M); Preserve Hue and Saturation scales the color by " \
    "M / max. None and Logarithmic Compress convert nothing.\n" \
    "- Compression of each channel x above m, with t = (x - m) / (1 - m): for None and the two Preserve " \
    "modes, x becomes m + (1 - m) t / (1 + t), which tends to 1 for large values and joins the identity " \
    "smoothly at m (it is applied only when M is above 1, and only when m is below 1); for Logarithmic " \
    "Compress, with t = (x - m) / |1 - m| instead, x becomes m + (1 - m) (1 - exp(-t^M))^(1/M), which " \
    "reaches 1 faster for a larger M (with M = 1: 1 - (1 - m) exp(-t); M = 0 gives m, and a negative M " \
    "pushes them above 1); a Softclip Min of 1 clips at 1, and above 1 the values above it go down towards 1.\n" \
    "- Reverse applies the compression first and the conversion afterwards.\n\n" \
    "Negative values are below m (unless m is negative) and are only affected by the conversion."
#define kPluginIdentifier "net.sf.openfx.SoftClip"
// History:
// version 1.0: initial version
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

#define kParamConversion "conversion"
#define kParamConversionLabel "Conversion"
#define kParamConversionHint "How colors brighter than Softclip Max are brought under it before (or, with Reverse, after) the compression."
#define kParamConversionOptionNone "None", "No conversion: each channel is only compressed.", "none"
#define kParamConversionOptionBrightness "Preserve Hue and Brightness", "Colors whose largest channel is above Softclip Max are desaturated towards their luminance, keeping it, until their largest channel is Softclip Max.", "brightness"
#define kParamConversionOptionSaturation "Preserve Hue and Saturation", "Colors whose largest channel is above Softclip Max are darkened (scaled) until their largest channel is Softclip Max.", "saturation"
#define kParamConversionOptionLog "Logarithmic Compress", "Each channel above Softclip Min is compressed exponentially towards 1: faster for a larger Softclip Max.", "log"

enum ConversionEnum
{
    eConversionNone = 0,
    eConversionBrightness,
    eConversionSaturation,
    eConversionLog,
};

#define kParamSoftclipMin "softclipMin"
#define kParamSoftclipMinLabel "Softclip Min"
#define kParamSoftclipMinHint "Values above this are compressed towards 1. With Logarithmic Compress, 0 or 1 give the smoothest curves."

#define kParamSoftclipMax "softclipMax"
#define kParamSoftclipMaxLabel "Softclip Max"
#define kParamSoftclipMaxHint "The limit of the conversion: colors whose largest channel is above it are brought to it. Without conversion and in the Preserve modes, the compression is applied only when this is above 1; with Logarithmic Compress, it sets the sharpness of the curve."

#define kParamReverse "reverse"
#define kParamReverseLabel "Reverse"
#define kParamReverseHint "Compress first, then convert, instead of converting first."

class SoftClipProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    ConversionEnum _conversion;
    double _min;
    double _max;
    bool _reverse;
    bool _compress;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe;

public:
    SoftClipProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _conversion(eConversionNone)
        , _min(0.8)
        , _max(1.)
        , _reverse(false)
        , _compress(false)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
    {
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v, bool maskInvert, bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(ConversionEnum conversion, double min, double max, bool reverse, double mix)
    {
        _conversion = conversion;
        _min = min;
        _max = max;
        _reverse = reverse;
        // the compression is applied with Logarithmic Compress, else only for a Softclip Max above 1 and a
        // Softclip Min below 1
        _compress = (conversion == eConversionLog) || ( (max > 1.) && (min < 1.) );
        _mix = mix;
    }

protected:
    // bring a color whose largest channel is above Softclip Max under it
    void convert(double rgb[3]) const
    {
        const double m = (std::max)( (std::max)(rgb[0], rgb[1]), rgb[2] );
        if ( !(m > _max) ) {
            return;
        }
        if (_conversion == eConversionBrightness) {
            const double y = Color::rec709Luminance(rgb[0], rgb[1], rgb[2]);
            if ( !(y < _max) ) {
                rgb[0] = rgb[1] = rgb[2] = _max;

                return;
            }
            if ( std::isinf(y) ) {
                // y is -inf (a channel is -inf, and the infinite channels don't cancel in Y): the limit of the
                // formula below, every infinite channel being +-K for a huge K. With a() the coefficient of K in a
                // value (the sign of an infinite channel, 0 for a finite one) and r = (a(c) - a(y)) / (a(m) - a(y))
                // the limit of (c - y) / (m - y), a channel with the coefficient of the largest one becomes M plus
                // its finite difference with it (M where both are infinite), any other one the infinity of
                // a(y) (1 - r)
                const double am = std::isinf(m) ? 1. : 0.;
                std::array<double, 3> a;
                for (int c = 0; c < 3; ++c) {
                    a[c] = std::isinf(rgb[c]) ? std::copysign(1., rgb[c]) : 0.;
                }
                const double ay = Color::rec709Luminance(a[0], a[1], a[2]);
                for (int c = 0; c < 3; ++c) {
                    if (a[c] == am) {
                        rgb[c] = std::isinf(rgb[c]) ? _max : _max + (rgb[c] - m);
                    } else {
                        const double r = (a[c] - ay) / (am - ay);
                        rgb[c] = std::copysign(HUGE_VAL, ay * (1. - r));
                    }
                }

                return;
            }
            const double s = (_max - y) / (m - y);
            for (int c = 0; c < 3; ++c) {
                rgb[c] = y + s * (rgb[c] - y);
            }
        } else if (_conversion == eConversionSaturation) {
            if ( std::isinf(m) ) {
                // the limit of c M / max: the infinite channels become M (-M for -inf), the finite ones 0
                // (M / max is 0, and inf x 0 would be NaN)
                for (int c = 0; c < 3; ++c) {
                    rgb[c] = std::isinf(rgb[c]) ? std::copysign(_max, rgb[c]) : 0. * rgb[c];
                }

                return;
            }
            const double s = _max / m;
            for (int c = 0; c < 3; ++c) {
                rgb[c] *= s;
            }
        }
    }

    // compress one channel above Softclip Min
    double compress(double x) const
    {
        if ( !(x > _min) ) {
            return x;
        }
        const double a = 1. - _min;
        if (_conversion == eConversionLog) {
            // m + (1 - m) (1 - exp(-t^M))^(1/M), with t = |x - m| / |1 - m| (a Softclip Min of 1 clips at 1;
            // above 1, the curve goes down towards 1). A Softclip Max of 0 gives m (the limit of the formula); a
            // negative one pushes the values above m away from it, to m + (1 - m) and beyond
            if ( (a == 0.) || (_max == 0.) ) {
                return _min;
            }
            const double t = (x - _min) / std::fabs(a);

            return _min + a * std::pow(1. - std::exp( -std::pow(t, _max) ), 1. / _max);
        }
        if ( !(a > 0.) ) {
            return x;
        }
        const double t = (x - _min) / a;

        // m + a t / (1 + t), written so that an infinite x gives its limit, 1 (inf / inf would be NaN)
        return _min + a - a / (1. + t);
    }

    void processPixel(const float src[3], float dst[3]) const
    {
        double rgb[3] = { src[0], src[1], src[2] };
        if (!_reverse) {
            convert(rgb);
        }
        if (_compress) {
            for (int c = 0; c < 3; ++c) {
                rgb[c] = compress(rgb[c]);
            }
        }
        if (_reverse) {
            convert(rgb);
        }
        for (int c = 0; c < 3; ++c) {
            dst[c] = (float)rgb[c];
        }
    }
};

template <class PIX, int nComponents, int maxValue>
class SoftClipProcessor
    : public SoftClipProcessorBase
{
public:
    SoftClipProcessor(ImageEffect &instance)
        : SoftClipProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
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
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, false, 3);
                processPixel(unpPix, tmpPix);
                tmpPix[3] = unpPix[3];
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, false, 3, false, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        MaskClampEnum::eMaskClampWeight); // the weight mask x Mix is clamped to [0, 1]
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
class SoftClipPlugin
    : public ImageEffect
{
public:
    SoftClipPlugin(OfxImageEffectHandle handle)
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
        _conversion = fetchChoiceParam(kParamConversion);
        _min = fetchDoubleParam(kParamSoftclipMin);
        _max = fetchDoubleParam(kParamSoftclipMax);
        _reverse = fetchBooleanParam(kParamReverse);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        assert(_conversion && _min && _max && _reverse && _mix && _maskInvert && _maskFringe);
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(SoftClipProcessorBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

private:
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    ChoiceParam* _conversion;
    DoubleParam* _min;
    DoubleParam* _max;
    BooleanParam* _reverse;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
};

void
SoftClipPlugin::setupAndProcess(SoftClipProcessorBase &processor,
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

    processor.setValues( (ConversionEnum)_conversion->getValueAtTime(time), _min->getValueAtTime(time),
                         _max->getValueAtTime(time), _reverse->getValueAtTime(time), _mix->getValueAtTime(time) );
    processor.process();
}

template <int nComponents>
void
SoftClipPlugin::renderInternal(const RenderArguments &args,
                           BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        SoftClipProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        SoftClipProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        SoftClipProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
SoftClipPlugin::render(const RenderArguments &args)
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
SoftClipPlugin::isIdentity(const IsIdentityArguments &args,
                       Clip * &identityClip,
                       double & /*identityTime*/
                       , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;

    const ConversionEnum conversion = (ConversionEnum)_conversion->getValueAtTime(time);
    const double max = _max->getValueAtTime(time);
    const double min = _min->getValueAtTime(time);
    if ( (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) ||
         ( (conversion == eConversionNone) && ( !(max > 1.) || !(min < 1.) ) ) ||
         ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

mDeclarePluginFactory(SoftClipPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
SoftClipPluginFactory::describe(ImageEffectDescriptor &desc)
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
SoftClipPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                     ContextEnum context)
{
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
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamConversion);
        param->setLabel(kParamConversionLabel);
        param->setHint(kParamConversionHint);
        assert(param->getNOptions() == eConversionNone);
        param->appendOption(kParamConversionOptionNone);
        assert(param->getNOptions() == eConversionBrightness);
        param->appendOption(kParamConversionOptionBrightness);
        assert(param->getNOptions() == eConversionSaturation);
        param->appendOption(kParamConversionOptionSaturation);
        assert(param->getNOptions() == eConversionLog);
        param->appendOption(kParamConversionOptionLog);
        param->setDefault( (int)eConversionNone );
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamSoftclipMin);
        param->setLabel(kParamSoftclipMinLabel);
        param->setHint(kParamSoftclipMinHint);
        param->setDefault(0.8);
        param->setRange(-DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamSoftclipMax);
        param->setLabel(kParamSoftclipMaxLabel);
        param->setHint(kParamSoftclipMaxHint);
        param->setDefault(1.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(1., 16.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamReverse);
        param->setLabel(kParamReverseLabel);
        param->setHint(kParamReverseHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsMixDescribeParams(desc, page);
}

ImageEffect*
SoftClipPluginFactory::createInstance(OfxImageEffectHandle handle,
                                  ContextEnum /*context*/)
{
    return new SoftClipPlugin(handle);
}

static SoftClipPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
