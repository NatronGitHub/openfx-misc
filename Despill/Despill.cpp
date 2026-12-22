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
 * OFX Despill plugin.
 */

#include <cmath>
#include <algorithm>

#include "ofxsImageEffect.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsCopier.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsNonFinite.h" // clampToFloatRange, finiteSample, sampleToFloat
#include "ofxsParamHelpers.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif
using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "Despill"
#define kPluginGrouping "Keyer"
#define kPluginDescription "Remove the unwanted color contamination of the foreground (spill) " \
    "caused by the reflected color of the bluescreen/greenscreen.\n" \
    "While a despill operation often only removes green (for greenscreens) this despill also enables adding red and blue to the spill area. " \
    "A lot of Keyers already have implemented their own despill methods. " \
    "However, in a lot of cases it is useful to separate the keying process in 2 tasks to get more control over the final result. " \
    "Normally these tasks are the generation of the alpha mask and the spill correction. " \
    "The generated alpha Mask (Key) is then used to merge the despilled forground over the new background.\n" \
    "This effect is based on the unspill operations described in section 4.5 of \"Digital Compositing for Film and Video\" by Steve Wright (Focal Press)."

#define kPluginIdentifier "net.sf.openfx.Despill"
// history:
// 1.0 initial version
// 1.1 in the filter context, Source is RGBA and the Output components are those of Source, as the OpenFX
//     spec mandates (issue #190; "Spillmap to Alpha" remapped Source and Output to RGBA). The general
//     context, which Natron uses, is unchanged.
//     Non-finite input samples give a finite output (issue #213): a NaN sample is despilled as 0,
//     +-inf as +-FLT_MAX (std::max(NaN, 0.) gave a NaN spill map, and a NaN alpha with Output
//     Spill Map; Mix and the mask also mixed with the non-finite source), and the results computed
//     in double are kept in the float range. The output for finite inputs is unchanged.
//     XY and Alpha Output images (never declared, so never given by a conforming host) are refused
//     with kOfxStatErrFormat (issue #226): they were processed as if they had 3 or 4
//     components (a Debug assert; in Release, a read past the source pixel). RGBA and RGB output
//     is unchanged.
//     A Screen Type value that is not an option (a corrupt project) fails the render with an error (#506).
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// 2.0 (#557): the weight of the mask (after Invert Mask and Fringe) times Mix is clamped to [0, 1], as in the
//     reference host: a mask outside [0, 1] no longer extrapolates the effect (version 1 is kept, with the raw mask)
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 2 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamScreenType "screenType"
#define kParamScreenTypeLabel "Screen Type"
#define kParamScreenTypeHint "Select the screen type according to your footage"
#define kParamScreenTypeOptionGreen "Greenscreen", "The background screen has a green tint.", "green"
#define kParamScreenTypeOptionBlue "Bluescreen", "The background screen has a blue tint.", "blue"
enum ScreenTypeEnum
{
    eScreenTypeGreenScreen,
    eScreenTypeBlueScreen
};

#define kParamSpillMapMix "spillmapMix"
#define kParamSpillMapMixLabel "Spillmap Mix"
#define kParamSpillMapMixHint "This value controls the generation of the spillmap.\n" \
    "The spillmap decides in which areas the spill will be removed.\n" \
    "To calculate this map the two none screen colors are combined according to this value and then subtracted from the screen color.\n" \
    "Greenscreen:\n" \
    "0: limit green by blue\n" \
    "0,5: limit green by the average of red and blue\n" \
    "1:  limit green by red\n" \
    "Bluescreen:\n" \
    "0: limit blue by green\n" \
    "0,5: limit blue by the average of red and green\n" \
    "1:  limit blue by red\n" \

#define kParamExpandSpillMap "expandSpillmap"
#define kParamExpandSpillMapLabel "Expand Spillmap"
#define kParamExpandSpillMapHint "This will expand the spillmap to get rid of still remaining spill.\n" \
    "It works by lowering the values that will be subtracted from green or blue."

#define kParamOutputSpillMap "outputSpillMap"
#define kParamOutputSpillMapLabel "Spillmap to Alpha"
#define kParamOutputSpillMapHint "If checked, this will output the spillmap in the alpha channel."

#define kParamScaleRed "scaleRed"
#define kParamScaleRedLabel "Red Scale"
#define kParamScaleRedHint "Controls the amount of Red in the spill area"

#define kParamScaleGreen "scaleGreen"
#define kParamScaleGreenLabel "Green Scale"
#define kParamScaleGreenHint "Controls the amount of Green in the spill area.\n This value should be negative for greenscreen footage."

#define kParamScaleBlue "scaleBlue"
#define kParamScaleBlueLabel "Blue Scale"
#define kParamScaleBlueHint "Controls the amount of Blue in the spill area.\n This value should be negative for bluescreen footage."

#define kParamBrightness "brightness"
#define kParamBrightnessLabel "Brightness"
#define kParamBrightnessHint "Controls the brightness of the spill while trying to preserve the colors."

#define kParamClampBlack "clampBlack"
#define kParamClampBlackLabel "Clamp Black"
#define kParamClampBlackHint "All colors below 0 on output are set to 0."

#define kParamClampWhite "clampWhite"
#define kParamClampWhiteLabel "Clamp White"
#define kParamClampWhiteHint "All colors above 1 on output are set to 1."

class DespillProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)
    bool _outputToAlpha;
    double _spillMix;
    double _spillExpand;
    double _redScale, _greenScale, _blueScale;
    double _brightness;
    bool _clampBlack;
    bool _clampWhite;
    float _mix;

public:

    DespillProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _maskInvert(false)
        , _maskFringe(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
        , _outputToAlpha(false)
        , _spillMix(0.)
        , _spillExpand(0.)
        , _redScale(0.)
        , _greenScale(0.)
        , _blueScale(0.)
        , _brightness(0.)
        , _clampBlack(true)
        , _clampWhite(false)
        , _mix(1.f)
    {
    }

    void setMaskImg(const Image* m,
                    bool maskInvert,
                    bool maskFringe)
    {
        _maskImg = m;
        _maskInvert = maskInvert;
        _maskFringe = maskFringe;
    }

    void setMaskClamp(MaskClampEnum v) { _maskClamp = v; }

    void setSrcImg(const Image *v)
    {
        _srcImg = v;
    }

    void setValues(double spillMix,
                   double spillExpand,
                   double red,
                   double green,
                   double blue,
                   double brightness,
                   bool clampBlack,
                   bool clampWhite,
                   float mix,
                   bool outputToAlpha)
    {
        _spillMix = spillMix;
        _spillExpand = spillExpand;
        _redScale = red;
        _greenScale = green;
        _blueScale = blue;
        _brightness = brightness;
        _clampBlack = clampBlack;
        _clampWhite = clampWhite;
        _mix = mix;
        _outputToAlpha = outputToAlpha;
    }

protected:
    // clamp for integer PIX types
    template<class PIX>
    double clamp(double value,
                 int maxValue) const
    {
        return (std::max)( 0., (std::min)( value, double(maxValue) ) );
    }

private:
};

// floats don't clamp except if _clampBlack or _clampWhite
template<>
double
DespillProcessorBase::clamp<float>(double value,
                                   int maxValue) const
{
    assert(maxValue == 1.);
    unused(maxValue);
    if ( _clampBlack && (value < 0.) ) {
        value = 0.f;
    } else if ( _clampWhite && (value > 1.0) ) {
        value = 1.0f;
    }

    return value;
}

template <class PIX, int nComponents, int maxValue, ScreenTypeEnum screen>
class DespillProcessor
    : public DespillProcessorBase
{
public:
    DespillProcessor(ImageEffect &instance)
        : DespillProcessorBase(instance)
    {
    }

private:

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};

        assert(nComponents == 3 || nComponents == 4);
        assert(_dstImg);
        if (!_dstImg) {
            return;
        }
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            assert(dstPix);
            if (!dstPix) {
                continue;
            }
            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                const PIX *srcPixRaw = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                // NaN rule (issue #213, see ofxsNonFinite.h): the source, with non-finite float samples
                // made finite (NaN gives 0, +-inf gives +-FLT_MAX), also used for Mix and the mask.
                // With samples in the float range and the parameters in their (bounded) ranges, the
                // spill map and the despilled color, computed in double, are finite.
                PIX srcPixFinite[nComponents];
                const PIX *srcPix = NULL;
                if (srcPixRaw) {
                    for (int c = 0; c < nComponents; ++c) {
                        srcPixFinite[c] = finiteSample<PIX, maxValue>(srcPixRaw[c]);
                    }
                    srcPix = srcPixFinite;
                }
                double spillmap;
                if (srcPix) {
                    tmpPix[0] = sampleToFloat<PIX, maxValue>(srcPix[0]);
                    tmpPix[1] = sampleToFloat<PIX, maxValue>(srcPix[1]);
                    tmpPix[2] = sampleToFloat<PIX, maxValue>(srcPix[2]);
                    if (nComponents == 4) {
                        tmpPix[3] = sampleToFloat<PIX, maxValue>(srcPix[3]);
                    } else {
                        tmpPix[3] = 0.;
                    }
                    if (screen == eScreenTypeGreenScreen) {
                        spillmap = (std::max)(tmpPix[1] - ( tmpPix[0] * _spillMix + tmpPix[2] * (1 - _spillMix) ) * (1 - _spillExpand), 0.);
                    } else {
                        spillmap = (std::max)(tmpPix[2] - ( tmpPix[0] * _spillMix + tmpPix[1] * (1 - _spillMix) ) * (1 - _spillExpand), 0.);
                    }

                    // (in the float range before the conversion to float)
                    tmpPix[0] = clampToFloatRange( clamp<float>(tmpPix[0] + spillmap * _redScale   + _brightness * spillmap, 1.) );
                    tmpPix[1] = clampToFloatRange( clamp<float>(tmpPix[1] + spillmap * _greenScale + _brightness * spillmap, 1.) );
                    tmpPix[2] = clampToFloatRange( clamp<float>(tmpPix[2] + spillmap * _blueScale  + _brightness * spillmap, 1.) );
                } else {
                    tmpPix[0] = tmpPix[1] = tmpPix[2] = tmpPix[3] = 0.;
                    spillmap = 0.;
                }

                // ofxsMaskMixPix takes denormalized input
                for (int c = 0; c < 4; ++c) {
                    tmpPix[c] *= maxValue;
                }
                ofxsMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, x, y, srcPix, _maskImg != 0, _maskImg, _mix, _maskInvert, dstPix, _maskFringe,
                                                                 _maskClamp);

                if (_outputToAlpha) {
                    assert(nComponents == 4);
                    // (in the float range before the conversion to float)
                    dstPix[3] = ofxsClampIfInt<PIX, maxValue>(clampToFloatRange(spillmap * maxValue), 0, maxValue);
                }

                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // multiThreadProcessImages
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class DespillPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    DespillPlugin(OfxImageEffectHandle handle,
                  int majorVersion)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _screenType(NULL)
        , _spillMix(NULL)
        , _expandSpill(NULL)
        , _outputToAlpha(NULL)
        , _redScale(NULL)
        , _greenScale(NULL)
        , _blueScale(NULL)
        , _brightness(NULL)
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

        _screenType = fetchChoiceParam(kParamScreenType);
        _spillMix = fetchDoubleParam(kParamSpillMapMix);
        _expandSpill = fetchDoubleParam(kParamExpandSpillMap);
        _outputToAlpha = fetchBooleanParam(kParamOutputSpillMap),
        _redScale = fetchDoubleParam(kParamScaleRed);
        _greenScale = fetchDoubleParam(kParamScaleGreen);
        _blueScale = fetchDoubleParam(kParamScaleBlue);
        _brightness = fetchDoubleParam(kParamBrightness);
        _clampBlack = fetchBooleanParam(kParamClampBlack);
        _clampWhite = fetchBooleanParam(kParamClampWhite);
        assert(_clampBlack && _clampWhite);

        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = ( paramExists(kParamMaskFringe) ? fetchBooleanParam(kParamMaskFringe) : NULL );
        assert(_mix && _maskInvert);
    }

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /** @brief clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h) */
    virtual void changedParam(const InstanceChangedArgs & /*args*/,
                              const std::string & /*paramName*/) OVERRIDE FINAL
    {
        clearPersistentMessage();
    }

    /** @brief get the clip preferences */
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(DespillProcessorBase &, const RenderArguments &args);

private:


    template<int nComponents>
    void renderForComponents(const RenderArguments &args);

    template <class PIX, int nComponents, int maxValue>
    void renderForBitDepth(const RenderArguments &args);

    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    ChoiceParam* _screenType;
    DoubleParam* _spillMix;
    DoubleParam* _expandSpill;
    BooleanParam* _outputToAlpha;
    DoubleParam* _redScale;
    DoubleParam* _greenScale;
    DoubleParam* _blueScale;
    DoubleParam* _brightness;
    BooleanParam* _clampBlack;
    BooleanParam* _clampWhite;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
DespillPlugin::setupAndProcess(DespillProcessorBase &processor,
                               const RenderArguments &args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );

    if ( !dst.get() ) {
        setPersistentMessage(Message::eMessageError, "", "Failed to fetch output image");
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
#     ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
#     endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents  = src->getPixelComponents();
        //PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) { // Keyer outputs RGBA but may have RGB input
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    } else {
        setPersistentMessage(Message::eMessageError, "", "Failed to fetch source image");
        throwSuiteStatusException(kOfxStatFailed);
    }


    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if ( mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
    }


    // set the images
    if (doMasking) {
        bool maskInvert;
        _maskInvert->getValueAtTime(time, maskInvert);
        processor.setMaskImg( mask.get(), maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)) );
    }

    processor.setMaskClamp(_maskClamp);
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );


    double spillMix;
    _spillMix->getValue(spillMix);
    double spillExpand;
    _expandSpill->getValue(spillExpand);
    bool outputAlpha;
    _outputToAlpha->getValue(outputAlpha);

    double redScale, greenScale, blueScale, brightNess, mix;
    _redScale->getValue(redScale);
    _greenScale->getValue(greenScale);
    _blueScale->getValue(blueScale);
    _brightness->getValue(brightNess);
    bool clampBlack = _clampBlack->getValueAtTime(time);
    bool clampWhite = _clampWhite->getValueAtTime(time);
    _mix->getValue(mix);


    // the processor writes alpha when outputAlpha is set: refuse a non-RGBA output
    // (a host may ignore the RGBA clip preference) instead of writing out of bounds
    if ( outputAlpha && (dst->getPixelComponentCount() != 4) ) {
        setPersistentMessage(Message::eMessageError, "", "\"" kParamOutputSpillMapLabel "\" requires an RGBA output image");
        throwSuiteStatusException(kOfxStatFailed);
    }


    processor.setValues(spillMix, spillExpand, redScale, greenScale, blueScale, brightNess, clampBlack, clampWhite, (float)mix, outputAlpha);

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // DespillPlugin::setupAndProcess

// the overridden render function
void
DespillPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    // do the rendering
    // Output only supports RGBA and RGB (see describeInContext), and the despill needs R, G and B
    // (issue #226): anything else is refused.
    if (dstComponents == ePixelComponentRGBA) {
        renderForComponents<4>(args);
    } else if (dstComponents == ePixelComponentRGB) {
        renderForComponents<3>(args);
    } else {
        throwSuiteStatusException(kOfxStatErrFormat);
    }
} // render

template<int nComponents>
void
DespillPlugin::renderForComponents(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();

    switch (dstBitDepth) {
    case eBitDepthUByte:
        renderForBitDepth<unsigned char, nComponents, 255>(args);
        break;

    case eBitDepthUShort:
        renderForBitDepth<unsigned short, nComponents, 65535>(args);
        break;

    case eBitDepthFloat:
        renderForBitDepth<float, nComponents, 1>(args);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

template <class PIX, int nComponents, int maxValue>
void
DespillPlugin::renderForBitDepth(const RenderArguments &args)
{
    // not an option (a corrupt project, a buggy host): fail, rather than leave the output unwritten (#506)
    ScreenTypeEnum s = ofxsChoiceToEnumForRender(*this, _screenType->getValue(), eScreenTypeBlueScreen, "Unknown screen type");

    switch (s) {
    case eScreenTypeGreenScreen: {
        DespillProcessor<PIX, nComponents, maxValue, eScreenTypeGreenScreen> fred(*this);
        setupAndProcess(fred, args);
        break;
    }

    case eScreenTypeBlueScreen: {
        DespillProcessor<PIX, nComponents, maxValue, eScreenTypeBlueScreen> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    }
}

/* Override the clip preferences */
void
DespillPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    bool createAlpha;

    _outputToAlpha->getValue(createAlpha);
    if (getContext() != eContextGeneral) {
        // filter context: the clip components cannot be changed, Output has the components of
        // Source, which is RGBA (see describeInContext)
        return;
    }
    // Set input and output to the same components
    if (createAlpha) {
        clipPreferences.setClipComponents(*_dstClip, ePixelComponentRGBA);
        clipPreferences.setClipComponents(*_srcClip, ePixelComponentRGBA);
    } else {
        // an unconnected Source has no components (kOfxImageComponentNone): Output then keeps the host's
        PixelComponentEnum srcComps = _srcClip->getPixelComponents();
        if (srcComps != ePixelComponentNone) {
            clipPreferences.setClipComponents(*_dstClip, srcComps);
        }
    }
}

mDeclarePluginFactoryVersioned(DespillPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
DespillPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // Say we are a filter context
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    // Add supported pixel depths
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
    desc.setChannelSelector(ePixelComponentRGBA);
#endif
}

template<unsigned int majorVersion>
void
DespillPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                        ContextEnum context)
{
    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    if (context == eContextGeneral) {
        // The "Spillmap to Alpha" option needs an RGBA Output. In the filter context, "a plugin
        // cannot change the component type of the Output clip, it will always be the same as the
        // Source clip" (ofxImageEffectContexts.rst): Source is RGBA there, and the host maps an RGB
        // input to RGBA ("it must map the clip to RGBA in a manner that is transparent to the
        // plugin", ofxClipPreferences.rst).
        srcClip->addSupportedComponent(ePixelComponentRGB);
    }
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->setSupportsTiles(kSupportsTiles);


    ClipDescriptor *maskClip = desc.defineClip("Mask");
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
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamScreenType);
        param->setLabel(kParamScreenTypeLabel);
        param->setHint(kParamScreenTypeHint);
        assert(param->getNOptions() == eScreenTypeGreenScreen);
        param->appendOption(kParamScreenTypeOptionGreen);
        assert(param->getNOptions() == eScreenTypeBlueScreen);
        param->appendOption(kParamScreenTypeOptionBlue);
        param->setDefault( (int)eScreenTypeGreenScreen );
        if (page) {
            page->addChild(*param);
        }
    }

    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSpillMapMix);
        param->setLabel(kParamSpillMapMixLabel);
        param->setHint(kParamSpillMapMixHint);
        param->setRange(0., 1.);
        param->setDisplayRange(0., 1.);
        param->setDefault(0.5);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamExpandSpillMap);
        param->setLabel(kParamExpandSpillMapLabel);
        param->setHint(kParamExpandSpillMapHint);
        param->setRange(0., 1.);
        param->setDisplayRange(0., 1.);
        param->setDefault(0.);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamOutputSpillMap);
        param->setLabel(kParamOutputSpillMapLabel);
        param->setHint(kParamOutputSpillMapHint);
        param->setDefault(false);
        param->setLayoutHint(eLayoutHintDivider, 0);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamScaleRed);
        param->setLabel(kParamScaleRedLabel);
        param->setHint(kParamScaleRedHint);
        param->setRange(-100., 100.);
        param->setDisplayRange(-2., 2.);
        param->setDefault(0.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamScaleGreen);
        param->setLabel(kParamScaleGreenLabel);
        param->setHint(kParamScaleGreenHint);
        param->setRange(-100., 100.);
        param->setDisplayRange(-2., 2.);
        param->setDefault(-1.);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamScaleBlue);
        param->setLabel(kParamScaleBlueLabel);
        param->setHint(kParamScaleBlueHint);
        param->setRange(-100., 100.);
        param->setDisplayRange(-2., 2.);
        param->setDefault(0.);
        param->setLayoutHint(eLayoutHintDivider, 0);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamBrightness);
        param->setLabel(kParamBrightnessLabel);
        param->setHint(kParamBrightnessHint);
        param->setRange(-10., 10.);
        param->setDisplayRange(-1., 1.);
        param->setDefault(0.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampBlack);
        param->setLabel(kParamClampBlackLabel);
        param->setHint(kParamClampBlackHint);
        param->setDefault(true);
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

    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/ true);
} // DespillPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
DespillPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                   ContextEnum /*context*/)
{
    return new DespillPlugin(handle, majorVersion);
}

// version 1 is kept for backward compatibility (the raw mask weight)
static DespillPluginFactory<1> p1(kPluginIdentifier, kPluginVersionMinorV1);
static DespillPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p1)
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
