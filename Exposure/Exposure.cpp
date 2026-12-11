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
 * OFX Exposure plugin.
 */

#include <cassert>
#include <cmath>
#include <cfloat> // DBL_MAX

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "ExposureOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Adjust the exposure of an image, in photographic stops, printer lights, film densities or Cineon code values.\n" \
    "\n" \
    "Red, Green and Blue are the exposure change of each channel, in the unit selected by Adjust In. Every unit " \
    "is an offset of Cineon 10-bit log data, whose code values are 0.002 density apart:\n" \
    "- one stop is 90 code values (a factor 2 of light on a negative film of gamma 0.6 is 0.6 x log10(2) / 0.002 " \
    "= 90.3 code values, rounded to 90);\n" \
    "- one printer light is 12.5 code values (0.025 density);\n" \
    "- one density is 500 code values;\n" \
    "- Cineon is one code value.\n" \
    "So one stop is 7.2 printer lights, or 0.18 density.\n" \
    "\n" \
    "In the Linear colorspace, each channel is multiplied by m = 2^(code values / 90), i.e. 2^stops. With a Black " \
    "Point b, the light is scaled as though its zero were at the value -b / (1 - b):\n" \
    "output = m * input + (m - 1) * b / (1 - b)\n" \
    "This is the exposure change of the light before a log-to-linear conversion whose black offset is b.\n" \
    "\n" \
    "In the Cineon colorspace, the input is Cineon log data (the code values divided by 1023), and the exposure " \
    "change is added to it:\n" \
    "output = input + code values / 1023\n" \
    "Converted to linear with a gamma of 0.6, the result is close to the Linear result (90 code values are a factor " \
    "10^(90 x 0.002 / 0.6) = 1.995 instead of 2). Black Point is not used.\n" \
    "\n" \
    "Alpha is left unchanged."

#define kPluginIdentifier "net.sf.openfx.ExposurePlugin"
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

#define kParamColorspace "colorspace"
#define kParamColorspaceLabel "Colorspace"
#define kParamColorspaceHint "The colorspace of the input image."
#define kParamColorspaceOptionLinear "Linear", "Linear data: the exposure change is a multiplication.", "linear"
#define kParamColorspaceOptionCineon "Cineon", "Cineon log data (code values / 1023): the exposure change is an addition.", "cineon"
enum ColorspaceEnum
{
    eColorspaceLinear = 0,
    eColorspaceCineon,
};

#define kParamBlackPoint "blackPoint"
#define kParamBlackPointLabel "Black Point"
#define kParamBlackPointHint \
    "In the Linear colorspace, the light is scaled as though its zero were at the value " \
    "-Black Point / (1 - Black Point). Set it to the black offset of the log-to-linear conversion that the image " \
    "went through, e.g. 0.0108 for a Cineon conversion with black point 95, white point 685 and gamma 0.6 " \
    "(10^((95 - 685) x 0.002 / 0.6)), so that the exposure change matches the one made on the Cineon data. " \
    "Not used in the Cineon colorspace."

#define kParamMode "mode"
#define kParamModeLabel "Adjust In"
#define kParamModeHint "The unit of Red, Green and Blue (one stop is 7.2 printer lights, 0.18 density or 90 Cineon code values)."
#define kParamModeOptionStops "Stops", "Powers of 2.", "stops"
#define kParamModeOptionLights "Lights", "Printer lights (0.025 density, 12.5 Cineon code values).", "lights"
#define kParamModeOptionDensities "Densities", "Densities of a negative film of gamma 0.6 (500 Cineon code values).", "densities"
#define kParamModeOptionCineon "Cineon", "Offsets of Cineon 10-bit log data, in code values.", "cineon"
enum ModeEnum
{
    eModeStops = 0,
    eModeLights,
    eModeDensities,
    eModeCineon,
};

#define kParamGang "gang"
#define kParamGangLabel "Gang"
#define kParamGangHint "When checked, changing Red, Green or Blue sets the other two to the same value."

#define kParamRed "red"
#define kParamRedLabel "Red"
#define kParamRedHint "The exposure change of the red channel, in the unit selected by Adjust In."

#define kParamGreen "green"
#define kParamGreenLabel "Green"
#define kParamGreenHint "The exposure change of the green channel, in the unit selected by Adjust In."

#define kParamBlue "blue"
#define kParamBlueLabel "Blue"
#define kParamBlueHint "The exposure change of the blue channel, in the unit selected by Adjust In."

// One stop in Cineon 10-bit code values (0.002 density each): a stop on a negative film of gamma 0.6 is
// 0.6 * log10(2) / 0.002 = 90.3, rounded to 90. In the Linear colorspace, the factor is 2^(code values / 90).
constexpr double kCodeValuesPerStop = 90.;
// The code values of one unit of each mode (ModeEnum): a stop, a printer light of 0.025 density, a density,
// and a code value.
constexpr double kCodeValuesPerUnit[4] = { kCodeValuesPerStop, 12.5, 500., 1. };
// The Cineon colorspace holds the code values divided by 1023.
constexpr double kCineonCodeMax = 1023.;

#define OFX_COMPONENTS_OK(c) ( (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA )

/** @brief The output of each channel is scale * input + offset (exposureCoefficients). */
struct ExposureCoefficients
{
    double scale[3];
    double offset[3];
};

/** @brief The coefficients of the R, G and B outputs.

   @param colorspace the colorspace of the data (ColorspaceEnum)
   @param mode the unit of the exposure changes (ModeEnum)
   @param change the exposure changes of R, G and B, in that unit
   @param blackPoint the black points of R, G and B (Linear colorspace only)
 */
static ExposureCoefficients
exposureCoefficients(ColorspaceEnum colorspace,
                     ModeEnum mode,
                     const double change[3],
                     const double blackPoint[3])
{
    assert(mode >= eModeStops && mode <= eModeCineon);
    ExposureCoefficients e;

    for (int c = 0; c < 3; ++c) {
        const double codeValues = change[c] * kCodeValuesPerUnit[mode];
        if (colorspace == eColorspaceCineon) {
            e.scale[c] = 1.;
            e.offset[c] = codeValues / kCineonCodeMax;
        } else {
            const double m = std::pow(2., codeValues / kCodeValuesPerStop);
            e.scale[c] = m;
            // no change (m = 1) is an identity, whatever the black point (even 1, where b / (1 - b) is infinite)
            e.offset[c] = (m == 1.) ? 0. : (m - 1.) * blackPoint[c] / (1. - blackPoint[c]);
        }
    }

    return e;
}

class ExposureProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _processR;
    bool _processG;
    bool _processB;
    ExposureCoefficients _coeffs;
    bool _premult;
    int _premultChannel;
    bool _premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)

public:

    ExposureProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _processR(true)
        , _processG(true)
        , _processB(true)
        , _coeffs()
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
    {
    }

    void setSrcImg(const Image *v) {_srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) {_doMasking = v; }

    void setValues(bool processR,
                   bool processG,
                   bool processB,
                   const ExposureCoefficients& coeffs,
                   bool premult,
                   int premultChannel,
                   bool premultInvert,
                   double mix)
    {
        _processR = processR;
        _processG = processG;
        _processB = processB;
        _coeffs = coeffs;
        _premult = premult;
        _premultChannel = premultChannel;
        _premultInvert = premultInvert;
        _mix = mix;
    }
};


template <class PIX, int nComponents, int maxValue>
class ExposureProcessor
    : public ExposureProcessorBase
{
public:
    ExposureProcessor(ImageEffect &instance)
        : ExposureProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        ofxsProcessRGB<nComponents>(*this, _processR, _processG, _processB, procWindow, rs);
    }

public:
    // called by ofxsProcessRGB()
    template<bool processR, bool processG, bool processB>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        assert(nComponents == 3 || nComponents == 4);
        assert(_dstImg);
        const bool process[3] = { processR, processG, processB };
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert);
                for (int c = 0; c < 3; ++c) {
                    tmpPix[c] = process[c] ? (float)(_coeffs.scale[c] * unpPix[c] + _coeffs.offset[c]) : unpPix[c];
                }
                tmpPix[3] = unpPix[3];
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe);
                // copy back original values from unprocessed channels (and alpha)
                ofxsCopyBackUnprocessedChannels<PIX, nComponents, processR, processG, processB, false>(srcPix, dstPix);
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // process
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ExposurePlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    ExposurePlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _process()
        , _colorspace(NULL)
        , _blackPoint(NULL)
        , _mode(NULL)
        , _gang(NULL)
        , _red(NULL)
        , _green(NULL)
        , _blue(NULL)
        , _premult(NULL)
        , _premultChannel(NULL)
        , _premultInvert(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _maskFringe(NULL)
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
        assert(_process.r && _process.g && _process.b && !_process.a);
        _colorspace = fetchChoiceParam(kParamColorspace);
        _blackPoint = fetchRGBParam(kParamBlackPoint);
        _mode = fetchChoiceParam(kParamMode);
        _gang = fetchBooleanParam(kParamGang);
        _red = fetchDoubleParam(kParamRed);
        _green = fetchDoubleParam(kParamGreen);
        _blue = fetchDoubleParam(kParamBlue);
        assert(_colorspace && _blackPoint && _mode && _gang && _red && _green && _blue);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = fetchBooleanParam(kParamPremultInvert);
        assert(_premult && _premultChannel && _premultInvert);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        assert(_mix && _maskInvert && _maskFringe);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(ExposureProcessorBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief The coefficients of the R, G and B outputs at time. */
    ExposureCoefficients getCoefficients(double time) const;

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    OfxsProcessParams _process; // R, G and B (no A: alpha is left unchanged)
    ChoiceParam* _colorspace;
    RGBParam* _blackPoint;
    ChoiceParam* _mode;
    BooleanParam* _gang;
    DoubleParam* _red;
    DoubleParam* _green;
    DoubleParam* _blue;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
    BooleanParam* _premultChanged; // set to true the first time the user connects src
};


ExposureCoefficients
ExposurePlugin::getCoefficients(double time) const
{
    const ColorspaceEnum colorspace = static_cast<ColorspaceEnum>( _colorspace->getValueAtTime(time) );
    const ModeEnum mode = static_cast<ModeEnum>( _mode->getValueAtTime(time) );
    const double change[3] = {
        _red->getValueAtTime(time), _green->getValueAtTime(time), _blue->getValueAtTime(time)
    };
    double blackPoint[3];

    _blackPoint->getValueAtTime(time, blackPoint[0], blackPoint[1], blackPoint[2]);

    return exposureCoefficients(colorspace, mode, change, blackPoint);
}

/* set up and run a processor */
void
ExposurePlugin::setupAndProcess(ExposureProcessorBase &processor,
                                const RenderArguments &args)
{
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );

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
                               _srcClip->fetchImage(args.time) : 0 );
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
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(args.time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(args.time) : 0);
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(args.time), _maskFringe->getValueAtTime(args.time) );
    }

    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    const OfxsProcessChannels process = _process.atTime(args.time);
    processor.setValues(process.r, process.g, process.b,
                        getCoefficients(args.time),
                        _premult->getValueAtTime(args.time),
                        _premultChannel->getValueAtTime(args.time),
                        _premultInvert->getValueAtTime(args.time),
                        _mix->getValueAtTime(args.time));

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // ExposurePlugin::setupAndProcess

// the internal render function
template <int nComponents>
void
ExposurePlugin::renderInternal(const RenderArguments &args,
                               BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        ExposureProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        ExposureProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        ExposureProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
ExposurePlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, _dstClip->getPixelDepth());
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, _dstClip->getPixelDepth());
    } else {
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

bool
ExposurePlugin::isIdentity(const IsIdentityArguments &args,
                           Clip * &identityClip,
                           double & /*identityTime*/
                           , int& /*view*/, std::string& /*plane*/)
{
    const OfxsProcessChannels process = _process.atTime(args.time);
    const ExposureCoefficients e = getCoefficients(args.time);
    const bool processed[3] = { process.r, process.g, process.b };
    bool changes = false;

    for (int c = 0; c < 3; ++c) {
        changes = changes || ( processed[c] && ( (e.scale[c] != 1.) || (e.offset[c] != 0.) ) );
    }
    if ( !changes || (_mix->getValueAtTime(args.time) == 0.) ||
         ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

void
ExposurePlugin::changedClip(const InstanceChangedArgs &args,
                            const std::string &clipName)
{
    ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
}

/** @brief Set a param of the gang to value: at time if it or the edited param is animated (so that the
   gang keeps the same values at every keyed time), else its constant value. */
static void
setGanged(DoubleParam* param,
          double time,
          double value,
          bool editedIsAnimated)
{
    if ( editedIsAnimated || (param->getNumKeys() > 0) ) {
        param->setValueAtTime(time, value);
    } else {
        param->setValue(value);
    }
}

void
ExposurePlugin::changedParam(const InstanceChangedArgs &args,
                             const std::string &paramName)
{
    if (args.reason != eChangeUserEdit) {
        // the ganged params set below (eChangePluginEdit) don't come back here
        return;
    }
    if (paramName == kParamPremult) {
        _premultChanged->setValue(true);
    } else if ( ( (paramName == kParamRed) || (paramName == kParamGreen) || (paramName == kParamBlue) ) &&
                _gang->getValueAtTime(args.time) ) {
        DoubleParam* const params[3] = { _red, _green, _blue };
        DoubleParam* const edited = (paramName == kParamRed) ? _red : (paramName == kParamGreen) ? _green : _blue;
        const double value = edited->getValueAtTime(args.time);
        const bool editedIsAnimated = edited->getNumKeys() > 0;
        for (int c = 0; c < 3; ++c) {
            if (params[c] != edited) {
                setGanged(params[c], args.time, value, editedIsAnimated);
            }
        }
    }
}

mDeclarePluginFactory(ExposurePluginFactory, {ofxsThreadSuiteCheck();}, {});
void
ExposurePluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription kParamPremultAutoDescription);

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

/** @brief Define one of the Red, Green and Blue params. */
static void
defineChange(ImageEffectDescriptor &desc,
             PageParamDescriptor *page,
             const char* name,
             const char* label,
             const char* hint)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(0.);
    param->setRange(-DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
    param->setDisplayRange(-2.046, 2.046);
    param->setIncrement(0.01);
    param->setAnimates(true);
    if (page) {
        page->addChild(*param);
    }
}

void
ExposurePluginFactory::describeInContext(ImageEffectDescriptor &desc,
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

    ofxsProcessDescribeParams(desc, page, /*alpha=*/ false);

    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamColorspace);
        param->setLabel(kParamColorspaceLabel);
        param->setHint(kParamColorspaceHint);
        assert(param->getNOptions() == eColorspaceLinear);
        param->appendOption(kParamColorspaceOptionLinear);
        assert(param->getNOptions() == eColorspaceCineon);
        param->appendOption(kParamColorspaceOptionCineon);
        param->setDefault( (int)eColorspaceLinear );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        RGBParamDescriptor* param = desc.defineRGBParam(kParamBlackPoint);
        param->setLabel(kParamBlackPointLabel);
        param->setHint(kParamBlackPointHint);
        param->setDefault(0., 0., 0.);
        param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(-1., -1., -1., 1., 1., 1.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamMode);
        param->setLabel(kParamModeLabel);
        param->setHint(kParamModeHint);
        assert(param->getNOptions() == eModeStops);
        param->appendOption(kParamModeOptionStops);
        assert(param->getNOptions() == eModeLights);
        param->appendOption(kParamModeOptionLights);
        assert(param->getNOptions() == eModeDensities);
        param->appendOption(kParamModeOptionDensities);
        assert(param->getNOptions() == eModeCineon);
        param->appendOption(kParamModeOptionCineon);
        param->setDefault( (int)eModeDensities );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamGang);
        param->setLabel(kParamGangLabel);
        param->setHint(kParamGangHint);
        param->setDefault(true);
        param->setAnimates(false);
        param->setEvaluateOnChange(false); // only links the params, doesn't change the render
        if (page) {
            page->addChild(*param);
        }
    }
    defineChange(desc, page, kParamRed, kParamRedLabel, kParamRedHint);
    defineChange(desc, page, kParamGreen, kParamGreenLabel, kParamGreenHint);
    defineChange(desc, page, kParamBlue, kParamBlueLabel, kParamBlueHint);

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams(desc, page, /*premultInvert=*/ true);
    ofxsMixDescribeParams(desc, page);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // ExposurePluginFactory::describeInContext

ImageEffect*
ExposurePluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new ExposurePlugin(handle);
}

static ExposurePluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
