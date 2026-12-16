/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2026 The Natron Developers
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
 * OFX Grain plugin: synthetic film grain from fractal gradient noise.
 *
 * Each of red, green and blue gets its own signed fractal noise F (SupportExt's ofxsNoise.h fbm, two
 * octaves, lacunarity 2, gain 0.5, with the Nyquist limit) on a plane through the 3D lattice, and the
 * output is max(minimum, c + F (c intensity + black)), mixed with the input by its alpha (optional).
 *
 * The lattice is ofxsNoise's periodic z lattice (NoisePeriod (0, 0, 16)), whose statistics are those
 * of the reference host's Noise (measured, ofxsNoise.h). The plane of channel k (1, 2, 3 for red,
 * green, blue) is the one that the reference's Grain2 gizmo (a script that ships with it) gives its
 * Noise nodes: (x / size_x, y / size_y, frame + k seed + irregularity / 2), with X and Y Rotate
 * 45 irregularity degrees. The gizmo also gives the two octaves, gamma 1 and the merge expression.
 * Grain applies X and Y Rotate as NoiseOFX does (Noise/Noise.cpp): about Y, then about X, by minus
 * the angle. The "Noise slide" cases (tests/nuke/cases/Noise.py) check that sign and that order on
 * NoiseOFX against the reference's Noise; for Grain, the order agrees with the "irregularity 2,
 * size 4, lags" case (the grain repeats along y and not along x), and the statistics that its cases
 * compare can't show the sign. The 16-cell z period is measured (ofxsNoise.h).
 * Maintainer decision (2026-12-14), an exception to the rule that the plug-ins copy the reference
 * host's features but never its defects, for this plug-in only: Grain follows the Grain2 gizmo,
 * including the consequences of putting the frame and the seed on the 16-cell z period (only the
 * statistics and the repeats match, not the pixels: the noise's hash differs): at irregularity 0
 * the grain repeats every 16 frames and every 16 seeds, and consecutive frames anticorrelate; at
 * irregularity 2 it repeats every 16 sizes along y. The parity tests check
 * these behaviours (tests/nuke/cases/Grain.py: "irregularity 0, frames 1, 2, 17", "irregularity 0,
 * seeds 7, 23, 1000" and "irregularity 2, size 4, lags").
 */

#include <algorithm>
#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX

#include "ofxsImageEffect.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsMatrix2D.h" // ofxsSinCosDegrees
#include "ofxsMaskMix.h" // ofxsClampIfInt
#include "ofxsNoise.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "GrainOFX"
#define kPluginGrouping "Draw"
#define kPluginDescription \
    "Adds synthetic film grain.\n" \
    "Each of red, green and blue gets its own fractal noise F, a signed value whose standard deviation is about 0.26 " \
    "(two octaves of gradient noise; one octave for a size of 2 pixels or less, about 0.23), and the output is " \
    "max(Minimum, c + F (c Intensity + Black)), where c is the input value: Intensity adds grain in proportion to " \
    "the brightness, and Black adds the same grain everywhere.\n" \
    "Push Presets to get predefined types of grain: they are the correct size for 2K scans.\n" \
    "You can also adjust the parameters to match a sample of grain. Find a sample with a rather constant " \
    "background, blur it to remove the grain, and use it as the input. View with a wipe in the viewer to make a " \
    "match: it helps to view and match each of red, green and blue separately.\n" \
    "The grain of a channel is a plane through a 3D noise lattice that repeats every 16 cells along its z axis. " \
    "The frame and the seed move the plane along z (the green plane by twice the seed, the blue one by three " \
    "times), and Irregularity tilts it. So at Irregularity 0 the grain repeats every 16 frames, seeds 16 apart " \
    "give the same grain, and the grain of a frame is partly the negative of the previous frame's; at " \
    "Irregularity 2 the grain repeats every 16 sizes vertically. The other irregularities hide the repeats."
#define kPluginIdentifier "net.sf.openfx.GrainPlugin"
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamSeed "seed"
#define kParamSeedLabel "Seed"
#define kParamSeedHint "Change this value to make different instances produce different grain. It moves the noise " \
    "plane of red along z by the seed, green by twice the seed, and blue by three times: at Irregularity 0, seeds " \
    "16 apart give the same grain."
#define kParamSeedDefault 134

#define kParamPresets "presets"
#define kParamPresetsLabel "Presets"
#define kParamPresetsHint "Predefined types of grain, the correct size for 2K scans. Choosing one sets the sizes, " \
    "irregularities and intensities of red, green and blue, and Black to 0. Other changes nothing. To apply " \
    "the selected preset again (after changing its values), choose Other, then the preset."
#define kParamPresetsOptionOther "Other", "Change nothing.", "other"

#define kParamSizeHint "The size of the grain: the lattice cell of the first octave of the noise, in pixels at full " \
    "resolution (canonical: the width counts the pixel aspect ratio), along x and along y. At 2 pixels or less, " \
    "one octave is computed (the second would be past the Nyquist limit). 0 gives no grain, and a negative size " \
    "mirrors the grain."
#define kParamIrregularityHint "How irregular the grain is: the noise plane is tilted about the X and Y axes of the " \
    "noise by 45 degrees per unit, and moved along z by half the value. 0 and 2 align the plane with the lattice, " \
    "which shows its structure and its repeats (see the description)."
#define kParamIntensityHint "Amount of grain to add to a white pixel: the grain is F (c Intensity + Black) for an " \
    "input value c, so its standard deviation at white is about a quarter of Intensity + Black."

#define kParamRedSize "redSize"
#define kParamRedSizeLabel "Red Size"
#define kParamGreenSize "greenSize"
#define kParamGreenSizeLabel "Green Size"
#define kParamBlueSize "blueSize"
#define kParamBlueSizeLabel "Blue Size"
#define kParamRedIrregularity "redIrregularity"
#define kParamRedIrregularityLabel "Red Irregularity"
#define kParamGreenIrregularity "greenIrregularity"
#define kParamGreenIrregularityLabel "Green Irregularity"
#define kParamBlueIrregularity "blueIrregularity"
#define kParamBlueIrregularityLabel "Blue Irregularity"
#define kParamRedIntensity "redIntensity"
#define kParamRedIntensityLabel "Red Intensity"
#define kParamGreenIntensity "greenIntensity"
#define kParamGreenIntensityLabel "Green Intensity"
#define kParamBlueIntensity "blueIntensity"
#define kParamBlueIntensityLabel "Blue Intensity"

#define kParamBlack "black"
#define kParamBlackLabel "Black"
#define kParamBlackHint "Amount of grain to add everywhere, also on black: the same noise as Intensity's, times Black."

#define kParamMinimum "minimum"
#define kParamMinimumLabel "Minimum"
#define kParamMinimumHint "Minimum black level: the output is at least this, also where the input is below it."

#define kParamAlphaMask "maskGrain"
#define kParamAlphaMaskLabel "Apply Only Through Alpha"
#define kParamAlphaMaskHint "The grain is mixed with the input by the input's alpha, clamped to [0, 1]: none where " \
    "alpha is 0. The render fails if the input has no alpha. Off, the grain is applied everywhere."

#define kParamAlphaInvert "maskInvert"
#define kParamAlphaInvertLabel "Invert Alpha"
#define kParamAlphaInvertHint "With Apply Only Through Alpha, mix by 1 - alpha instead of alpha."

// The defaults are the reference's knob defaults: those of the Kodak 5248 preset, but for red's
// intensity (0.416 against the preset's 0.42).
static const double kSizeDefault[3] = { 3.3, 2.9, 2.5 };
static const double kIrregularityDefault[3] = { 0.6, 0.6, 0.6 };
static const double kIntensityDefault[3] = { 0.416, 0.46, 0.85 };

struct GrainPreset
{
    const char* label;
    const char* id;
    double size[3];
    double irregularity[3];
    double intensity[3];
};

static const GrainPreset kPresets[] = {
    { "Kodak 5248", "kodak5248", { 3.30, 2.90, 2.5 }, { 0.60, 0.60, 0.60 }, { 0.42, 0.46, 0.85 } },
    { "Kodak 5279", "kodak5279", { 2.70, 2.60, 2.40 }, { 1.00, 0.76, 0.65 }, { 0.37, 0.60, 1.65 } },
    { "Kodak FX214", "kodakFX214", { 1.87, 2.60, 2.44 }, { 1, 0.76, 0.79 }, { 0.41, 0.60, 1.80 } },
    { "Kodak GT5274", "kodakGT5274", { 0.04, 0.10, 0.90 }, { 0.90, 0.76, 0.81 }, { 0.49, 0.50, 1.55 } },
    { "Kodak 5217", "kodak5217", { 0.23, 1.20, 1.40 }, { 0.60, 0.86, 0.60 }, { 0.48, 0.42, 0.87 } },
    { "Kodak 5218", "kodak5218", { 0.10, 1.60, 1.91 }, { 0.60, 0.86, 0.73 }, { 0.38, 0.17, 0.87 } },
};
static const int kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);

// The noise of one channel: the lattice point of the pixel (x, y) is origin + x dx + y dy.
struct GrainChannel
{
    double origin[3] = {};
    double dx[3] = {};
    double dy[3] = {};
    bool none = true; // a zero size: no grain (F is 0)
    int octaves = 0;
    double intensity = 0.;
    double black = 0.;
    double minimum = 0.;
};

// a * b, but 0 if either is 0 (so that 0 times an infinite value is 0, not NaN)
inline double
mul0(double a,
     double b)
{
    return (a == 0. || b == 0.) ? 0. : a * b;
}

class GrainProcessorBase
    : public ImageProcessor
{
protected:
    const Image* _srcImg = NULL;
    GrainChannel _channels[3];
    bool _maskGrain = true;
    bool _maskInvert = false;

public:
    explicit GrainProcessorBase(ImageEffect& instance)
        : ImageProcessor(instance)
    {
    }

    void setSrcImg(const Image* v) { _srcImg = v; }

    void setValues(const GrainChannel channels[3],
                   bool maskGrain,
                   bool maskInvert)
    {
        for (int k = 0; k < 3; ++k) {
            _channels[k] = channels[k];
        }
        _maskGrain = maskGrain;
        _maskInvert = maskInvert;
    }
};

// The grained value of the input value c of a channel (before the alpha mix).
inline double
grainValue(const GrainChannel& ch,
           double c,
           double x,
           double y)
{
    if ( OFX::IsNaN(c) ) {
        return c; // a NaN input stays NaN
    }
    double f = 0.;
    if (!ch.none) {
        const double p[3] = {
            ch.origin[0] + x * ch.dx[0] + y * ch.dy[0],
            ch.origin[1] + x * ch.dx[1] + y * ch.dy[1],
            ch.origin[2] + x * ch.dx[2] + y * ch.dy[2],
        };
        OFX::Noise::NoisePeriod period;
        period.cells[2] = 16;
        OFX::Noise::fbm<3, 1>(p, &f, ch.octaves, 2., 0.5, 0, period);
    }
    // c + f (c intensity + black), written so that an infinite c with a zero factor gives no NaN
    const double v = mul0(c, 1. + f * ch.intensity) + f * ch.black;

    return (v < ch.minimum) ? ch.minimum : v;
}

template <class PIX, int nComponents, int maxValue>
class GrainProcessor
    : public GrainProcessorBase
{
public:
    explicit GrainProcessor(ImageEffect& instance)
        : GrainProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow,
                                  const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }
            PIX* dstPix = (PIX*) _dstImg->getPixelAddress(procWindow.x1, y);
            assert(dstPix);
            if (!dstPix) {
                continue;
            }
            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                const PIX* srcPix = (const PIX*) (_srcImg ? _srcImg->getPixelAddress(x, y) : NULL);
                double in[4] = { 0., 0., 0., 0. };
                if (srcPix) {
                    for (int c = 0; c < nComponents; ++c) {
                        in[c] = srcPix[c] / (double)maxValue;
                    }
                }
                // the mix by alpha, clamped to [0, 1] (NaN: 0)
                double alpha = 1.;
                if (_maskGrain) {
                    alpha = (nComponents == 4 && in[3] > 0.) ? (std::min)(in[3], 1.) : 0.;
                    if (_maskInvert) {
                        alpha = 1. - alpha;
                    }
                }
                for (int c = 0; c < 3; ++c) {
                    double v = in[c];
                    if (alpha > 0.) {
                        const double g = grainValue(_channels[c], in[c], x, y);
                        v = (alpha >= 1.) ? g : ( mul0(in[c], 1. - alpha) + mul0(g, alpha) );
                    }
                    dstPix[c] = ofxsClampIfInt<PIX, maxValue>( (float)(v * maxValue), 0, maxValue );
                }
                if (nComponents == 4) {
                    dstPix[3] = srcPix ? srcPix[3] : PIX(0);
                }
            }
        }
    }
};

class GrainPlugin
    : public ImageEffect
{
public:
    explicit GrainPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() == ePixelComponentRGB ||
                             _srcClip->getPixelComponents() == ePixelComponentRGBA) );
        _seed = fetchIntParam(kParamSeed);
        _presets = fetchChoiceParam(kParamPresets);
        const char* sizes[3] = { kParamRedSize, kParamGreenSize, kParamBlueSize };
        const char* irregularities[3] = { kParamRedIrregularity, kParamGreenIrregularity, kParamBlueIrregularity };
        const char* intensities[3] = { kParamRedIntensity, kParamGreenIntensity, kParamBlueIntensity };
        for (int k = 0; k < 3; ++k) {
            _size[k] = fetchDouble2DParam(sizes[k]);
            _irregularity[k] = fetchDoubleParam(irregularities[k]);
            _intensity[k] = fetchDoubleParam(intensities[k]);
            assert(_size[k] && _irregularity[k] && _intensity[k]);
        }
        _black = fetchRGBParam(kParamBlack);
        _minimum = fetchRGBParam(kParamMinimum);
        _maskGrain = fetchBooleanParam(kParamAlphaMask);
        _maskInvert = fetchBooleanParam(kParamAlphaInvert);
        assert(_seed && _presets && _black && _minimum && _maskGrain && _maskInvert);
#ifdef OFX_EXTENSIONS_NATRON
        if ( paramExists(kNatronOfxParamStringSublabelName) ) {
            _sublabel = fetchStringParam(kNatronOfxParamStringSublabelName);
        }
#endif
        updateSublabel();
    }

private:
    void render(const RenderArguments& args) OVERRIDE FINAL;
    void getClipPreferences(ClipPreferencesSetter& clipPreferences) OVERRIDE FINAL;
    void changedParam(const InstanceChangedArgs& args, const std::string& paramName) OVERRIDE FINAL;
    void changedClip(const InstanceChangedArgs& args, const std::string& clipName) OVERRIDE FINAL;

    template <int nComponents>
    void renderForComponents(const RenderArguments& args);
    void setupAndProcess(GrainProcessorBase& processor, const RenderArguments& args);
    void getChannels(double time, const OfxPointD& renderScale, double par, GrainChannel channels[3]);
    void updateSublabel();

    Clip* _dstClip = NULL;
    Clip* _srcClip = NULL;
    IntParam* _seed = NULL;
    ChoiceParam* _presets = NULL;
    Double2DParam* _size[3] = { NULL, NULL, NULL };
    DoubleParam* _irregularity[3] = { NULL, NULL, NULL };
    DoubleParam* _intensity[3] = { NULL, NULL, NULL };
    RGBParam* _black = NULL;
    RGBParam* _minimum = NULL;
    BooleanParam* _maskGrain = NULL;
    BooleanParam* _maskInvert = NULL;
    StringParam* _sublabel = NULL;
};

// The noise plane of each channel k (k + 1 = 1, 2, 3 for red, green, blue): the output pixel (x, y)
// at renderScale is the lattice point Rx(-a) Ry(-a) (x par / (renderScale.x size_x),
// y / (renderScale.y size_y), z), with a = 45 irregularity degrees and
// z = time + (k + 1) seed + irregularity / 2 (pixel indices, without the half-pixel offset).
void
GrainPlugin::getChannels(double time,
                         const OfxPointD& renderScale,
                         double par,
                         GrainChannel channels[3])
{
    const double seed = _seed->getValueAtTime(time);
    double black[3], minimum[3];
    _black->getValueAtTime(time, black[0], black[1], black[2]);
    _minimum->getValueAtTime(time, minimum[0], minimum[1], minimum[2]);
    const double parOk = Coords::parOrOne(par);
    for (int k = 0; k < 3; ++k) {
        GrainChannel& ch = channels[k];
        const OfxPointD size = _size[k]->getValueAtTime(time);
        const double irregularity = _irregularity[k]->getValueAtTime(time);
        ch.intensity = _intensity[k]->getValueAtTime(time);
        ch.black = black[k];
        ch.minimum = minimum[k];
        ch.none = (size.x == 0.) || (size.y == 0.);
        const double z = time + (k + 1) * seed + irregularity / 2.;
        // the columns of the plane, before the 3D rotation
        const double col[3][3] = {
            { ch.none ? 0. : parOk / (renderScale.x * size.x), 0., 0. },
            { 0., ch.none ? 0. : 1. / (renderScale.y * size.y), 0. },
            { 0., 0., z },
        };
        // about Y by -a, then about X by -a
        // (the same angle for both)
        double s, c;
        ofxsSinCosDegrees(-45. * irregularity, &s, &c);
        double* out[3] = { ch.dx, ch.dy, ch.origin };
        for (int j = 0; j < 3; ++j) {
            const double X = col[j][0], Y = col[j][1], Z = col[j][2];
            const double X1 = c * X + s * Z;
            const double Z1 = -s * X + c * Z;
            out[j][0] = X1;
            out[j][1] = c * Y - s * Z1;
            out[j][2] = s * Y + c * Z1;
        }
        // two octaves, one if the second is past the Nyquist limit (along the pixel axis where the
        // cells per pixel are the fewest)
        ch.octaves = 2;
        if (!ch.none) {
            const double cellsPerPixel = (std::min)( std::sqrt(ch.dx[0] * ch.dx[0] + ch.dx[1] * ch.dx[1] + ch.dx[2] * ch.dx[2]),
                                                     std::sqrt(ch.dy[0] * ch.dy[0] + ch.dy[1] * ch.dy[1] + ch.dy[2] * ch.dy[2]) );
            ch.octaves = OFX::Noise::nyquistOctaves(2, 2., cellsPerPixel);
        }
    }
} // GrainPlugin::getChannels

void
GrainPlugin::setupAndProcess(GrainProcessorBase& processor,
                             const RenderArguments& args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    if ( (dst->getPixelDepth() != _dstClip->getPixelDepth()) ||
         (dst->getPixelComponents() != _dstClip->getPixelComponents()) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    auto_ptr<const Image> src( (_srcClip && _srcClip->isConnected()) ? _srcClip->fetchImage(time) : NULL );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        if ( (src->getPixelDepth() != dst->getPixelDepth()) ||
             (src->getPixelComponents() != dst->getPixelComponents()) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    const bool maskGrain = _maskGrain->getValueAtTime(time);
    if ( maskGrain && (dst->getPixelComponents() != ePixelComponentRGBA) ) {
        setPersistentMessage(Message::eMessageError, "", "Apply Only Through Alpha needs an input with alpha");
        throwSuiteStatusException(kOfxStatFailed);
    }
    clearPersistentMessage();

    GrainChannel channels[3];
    getChannels(time, args.renderScale, _dstClip->getPixelAspectRatio(), channels);
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    processor.setValues( channels, maskGrain, _maskInvert->getValueAtTime(time) );
    processor.process();
}

template <int nComponents>
void
GrainPlugin::renderForComponents(const RenderArguments& args)
{
    switch ( _dstClip->getPixelDepth() ) {
    case eBitDepthUByte: {
        GrainProcessor<unsigned char, nComponents, 255> processor(*this);
        setupAndProcess(processor, args);
        break;
    }
    case eBitDepthUShort: {
        GrainProcessor<unsigned short, nComponents, 65535> processor(*this);
        setupAndProcess(processor, args);
        break;
    }
    case eBitDepthFloat: {
        GrainProcessor<float, nComponents, 1> processor(*this);
        setupAndProcess(processor, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
GrainPlugin::render(const RenderArguments& args)
{
    assert( kSupportsMultipleClipPARs || !_srcClip || !_srcClip->isConnected() ||
            _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    const PixelComponentEnum components = _dstClip->getPixelComponents();
    if (components == ePixelComponentRGBA) {
        renderForComponents<4>(args);
    } else if (components == ePixelComponentRGB) {
        renderForComponents<3>(args);
    } else {
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// The grain moves along z with the frame, continuously.
void
GrainPlugin::getClipPreferences(ClipPreferencesSetter& clipPreferences)
{
    clipPreferences.setOutputFrameVarying(true);
    clipPreferences.setOutputHasContinuousSamples(true);
}

void
GrainPlugin::updateSublabel()
{
    if (!_sublabel) {
        return;
    }
    const int preset = _presets->getValue();
    _sublabel->setValue( (preset >= 0 && preset < kPresetCount) ? kPresets[preset].label : "" );
}

void
GrainPlugin::changedParam(const InstanceChangedArgs& args,
                          const std::string& paramName)
{
    if ( (paramName == kParamAlphaMask) || (paramName == kParamAlphaInvert) ) {
        // clear the "needs alpha" error: a host may not render again while it is up (render sets it again)
        clearPersistentMessage();
        return;
    }
    if (paramName != kParamPresets) {
        return;
    }
    updateSublabel(); // for any reason (undo, scripts)
    if (args.reason != eChangeUserEdit) {
        return; // apply the preset's values only on a user edit
    }
    const int preset = _presets->getValueAtTime(args.time);
    if ( (preset < 0) || (preset >= kPresetCount) ) {
        return; // Other
    }
    const GrainPreset& p = kPresets[preset];
    beginEditBlock(kParamPresets);
    for (int k = 0; k < 3; ++k) {
        _size[k]->setValue(p.size[k], p.size[k]);
        _irregularity[k]->setValue(p.irregularity[k]);
        _intensity[k]->setValue(p.intensity[k]);
    }
    _black->setValue(0., 0., 0.);
    endEditBlock();
}

// A new Source may have alpha: clear the "needs alpha" error (render sets it again if it still holds).
void
GrainPlugin::changedClip(const InstanceChangedArgs& /*args*/,
                         const std::string& clipName)
{
    if (clipName == kOfxImageEffectSimpleSourceClipName) {
        clearPersistentMessage();
    }
}

mDeclarePluginFactory(GrainPluginFactory, { ofxsThreadSuiteCheck(); }, {});

void
GrainPluginFactory::describe(ImageEffectDescriptor& desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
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
    desc.setChannelSelector(ePixelComponentNone); // red, green and blue always
#endif
}

static void
defineSize(ImageEffectDescriptor& desc,
           PageParamDescriptor* page,
           const char* name,
           const char* label,
           double def)
{
    Double2DParamDescriptor* param = desc.defineDouble2DParam(name);
    param->setLabel(label);
    param->setHint(kParamSizeHint);
    param->setDoubleType(eDoubleTypePlain);
    param->setDefault(def, def);
    param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(0., 0., 100., 100.);
    param->setDimensionLabels("w", "h");
    param->setUseHostNativeOverlayHandle(false);
    if (page) {
        page->addChild(*param);
    }
}

static void
defineDouble(ImageEffectDescriptor& desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint,
             double def)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setRange(-DBL_MAX, DBL_MAX);
    param->setDisplayRange(0., 1.);
    if (page) {
        page->addChild(*param);
    }
}

static void
defineRGB(ImageEffectDescriptor& desc,
          PageParamDescriptor* page,
          const char* name,
          const char* label,
          const char* hint,
          double displayMax)
{
    RGBParamDescriptor* param = desc.defineRGBParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(0., 0., 0.);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(0., 0., 0., displayMax, displayMax, displayMax);
    if (page) {
        page->addChild(*param);
    }
}

// The params are in the order of the reference's knobs: seed, presets, the sizes, the
// irregularities and the intensities of red, green and blue, black, minimum, and the alpha mix.
void
GrainPluginFactory::describeInContext(ImageEffectDescriptor& desc,
                                      ContextEnum /*context*/)
{
    ClipDescriptor* srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor* dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor* page = desc.definePageParam("Controls");

    {
        IntParamDescriptor* param = desc.defineIntParam(kParamSeed);
        param->setLabel(kParamSeedLabel);
        param->setHint(kParamSeedHint);
        param->setDefault(kParamSeedDefault);
        param->setRange(INT_MIN, INT_MAX);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamPresets);
        param->setLabel(kParamPresetsLabel);
        param->setHint(kParamPresetsHint);
        for (int i = 0; i < kPresetCount; ++i) {
            param->appendOption(kPresets[i].label, "", kPresets[i].id);
        }
        param->appendOption(kParamPresetsOptionOther);
        param->setDefault(0);
        param->setAnimates(false);
        param->setEvaluateOnChange(false); // it only sets other params
        if (page) {
            page->addChild(*param);
        }
    }
    defineSize(desc, page, kParamRedSize, kParamRedSizeLabel, kSizeDefault[0]);
    defineSize(desc, page, kParamGreenSize, kParamGreenSizeLabel, kSizeDefault[1]);
    defineSize(desc, page, kParamBlueSize, kParamBlueSizeLabel, kSizeDefault[2]);
    defineDouble(desc, page, kParamRedIrregularity, kParamRedIrregularityLabel, kParamIrregularityHint, kIrregularityDefault[0]);
    defineDouble(desc, page, kParamGreenIrregularity, kParamGreenIrregularityLabel, kParamIrregularityHint, kIrregularityDefault[1]);
    defineDouble(desc, page, kParamBlueIrregularity, kParamBlueIrregularityLabel, kParamIrregularityHint, kIrregularityDefault[2]);
    defineDouble(desc, page, kParamRedIntensity, kParamRedIntensityLabel, kParamIntensityHint, kIntensityDefault[0]);
    defineDouble(desc, page, kParamGreenIntensity, kParamGreenIntensityLabel, kParamIntensityHint, kIntensityDefault[1]);
    defineDouble(desc, page, kParamBlueIntensity, kParamBlueIntensityLabel, kParamIntensityHint, kIntensityDefault[2]);
    defineRGB(desc, page, kParamBlack, kParamBlackLabel, kParamBlackHint, 1.);
    defineRGB(desc, page, kParamMinimum, kParamMinimumLabel, kParamMinimumHint, 0.01);
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamAlphaMask);
        param->setLabel(kParamAlphaMaskLabel);
        param->setHint(kParamAlphaMaskHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamAlphaInvert);
        param->setLabel(kParamAlphaInvertLabel);
        param->setHint(kParamAlphaInvertHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
#ifdef OFX_EXTENSIONS_NATRON
    {
        // the name of the preset under the node's name (Natron)
        StringParamDescriptor* param = desc.defineStringParam(kNatronOfxParamStringSublabelName);
        param->setIsSecretAndDisabled(true);
        param->setIsPersistent(false);
        param->setEvaluateOnChange(false);
        param->setDefault(kPresets[0].label);
        if (page) {
            page->addChild(*param);
        }
    }
#endif
} // GrainPluginFactory::describeInContext

ImageEffect*
GrainPluginFactory::createInstance(OfxImageEffectHandle handle,
                                   ContextEnum /*context*/)
{
    return new GrainPlugin(handle);
}

static GrainPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
