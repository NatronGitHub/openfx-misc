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
 *
 * Analyze Sample fits the sizes, intensities and blacks to a grainy plate, the Sample input, through
 * SupportExt's OFX::GrainFit::analyzeSample() (ofxsGrainAnalyze.h): its model is this plug-in's noise on
 * each channel's plane, in noise units, with the frame lag 1 (measured, not fitted), no mix and no blur, and
 * the inputs, params, defaults, options and messages of SeGrain's Analyze Sample (openfx-io).
 * The renders don't read the Sample and SampleClean inputs (their regions of interest are empty).
 */

#include <algorithm>
#include <array>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <cmath> // std::ceil, std::floor, std::isfinite
#include <cstdio> // std::snprintf
#include <limits> // std::numeric_limits
#include <new> // std::bad_alloc
#include <stdexcept> // std::invalid_argument
#include <string>

#include "ofxsImageEffect.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsAnalysisScope.h" // InAnalysisScope, ProgressScope
#include "ofxsGrainAnalyze.h" // OFX::GrainFit::analyzeSample()
#include "ofxsMacros.h"
#include "ofxsMatrix2D.h" // Matrix3x3, ofxsMatScale
#include "ofxsMaskMix.h" // ofxsClampIfInt
#include "ofxsNoise.h" // fbm, NoisePlane, noisePlane()
#include "ofxsNonFinite.h" // mul0
#include "ofxsRectangleInteract.h" // the sample rectangle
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
    "The Presets menu sets the grain of several film stocks, sized for 2K scans.\n" \
    "To match the grain of a plate by hand, take a flat, evenly lit patch of it, remove its grain with a blur, " \
    "and connect that as the input. Compare the result with the original patch (a wipe in the viewer works " \
    "well) and tune red, green and blue one at a time, since film grain differs from channel to channel.\n" \
    "The grain of a channel is a plane through a 3D noise lattice that repeats every 16 cells along its z axis. " \
    "The frame and the seed move the plane along z (the green plane by twice the seed, the blue one by three " \
    "times), and Irregularity tilts it. So at Irregularity 0 the grain repeats every 16 frames, seeds 16 apart " \
    "give the same grain, and the grain of a frame is partly the negative of the previous frame's; at " \
    "Irregularity 2 the grain repeats every 16 sizes vertically. The other irregularities hide the repeats.\n" \
    "Analyze Sample sets the sizes, intensities and Black from a sample of grain: connect the plate to " \
    "the Sample input (and, if there is one, its clean, degrained version to Sample Clean), place the sample " \
    "rectangle on a part of it without detail or clipping, choose the frames, and press Analyze Sample. The " \
    "irregularities, the seed and Minimum are kept: the fit uses the current irregularities."
#define kPluginIdentifier "net.sf.openfx.GrainPlugin"
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
// the Output follows Source, whatever Sample and SampleClean are, and these keep their own depth and PAR (getClipPreferences())
#define kSupportsMultipleClipPARs true
#define kSupportsMultipleClipDepths true
#define kRenderThreadSafety eRenderFullySafe

#define kParamSeed "seed"
#define kParamSeedLabel "Seed"
#define kParamSeedHint "Seed of the noise: Grain nodes with different seeds give different grain. It moves the noise " \
    "plane of red along z by the seed, green by twice the seed, and blue by three times: at Irregularity 0, seeds " \
    "16 apart give the same grain."
#define kParamSeedDefault 134

#define kParamPresets "presets"
#define kParamPresetsLabel "Presets"
#define kParamPresetsHint "Grain settings of film stocks, sized for 2K scans. Choosing one sets the sizes, " \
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
#define kParamIntensityHint "Grain strength at an input value of 1: the grain is F (c Intensity + Black) for an " \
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
#define kParamBlackHint "Grain added at every input value, black included: the same noise as Intensity's, times Black."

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

// Analyze Sample: the inputs, the rectangle (RectangleInteract's params), the frames and the button
// Analyze Sample: its inputs, params, defaults, fit options and messages are SeGrain's (openfx-io), with Grain's
// params (SeGrain's Correlation and Size > All have no counterpart here)
#define kClipSample "Sample"
#define kClipSampleHint "The plate whose grain Analyze Sample measures (RGB or RGBA). Its pixels with an alpha below 1, and those with a channel at 0 or at the largest value of an 8-bit or 16-bit image (clipped), are left out. It isn't rendered: only Analyze Sample reads it."
#define kClipSampleClean "SampleClean"
#define kClipSampleCleanLabel "Sample Clean"
#define kClipSampleCleanHint "Optional: the Sample without its grain (degrained, or the clean plate that the grain was added to), read at each frame analyzed. Without it, the level of each pixel is estimated by a local mean, which makes the fitted sizes and intensities approximate (the sizes come out smaller), and the rectangle must then cover flat areas only: a local mean across an edge takes the edge for grain."

#define kParamGroupAnalyze "analyzeGroup"
#define kParamGroupAnalyzeLabel "Analyze"
#define kParamGroupAnalyzeHint "Fit the grain's parameters to a sample of grain."

#define kParamSampleBtmLeftHint "The bottom left corner of the sample rectangle, in the Sample's coordinates. Its overlay is shown when the Sample input is connected."
#define kParamSampleSizeHint "The width and height of the sample rectangle: at least 16 pixels each, the larger the better (256 x 256 or more). It should hold no detail, no edge and no clipped pixel; several flat areas of different brightness let the fit tell Intensity from Black."
#define kParamSampleSizeDefault OFX::GrainFit::kDefaultSampleSide // (256, setSampleDefaults()'s)

#define kParamSampleFrameRange "sampleFrameRange"
#define kParamSampleFrameRangeLabel "Frame Range"
#define kParamSampleFrameRangeHint "The first and last frames analyzed (both included, within the Sample's frame range). When the Sample input is connected while this is 1-1 (its default), it is set to the Sample's whole frame range; a range of more than 65536 frames gets 65536 of them, from the current frame. The analysis reads one frame at a time, so a longer range takes more time but no more memory, and it can be cancelled. A host that can't fetch other frames than the current one gives only the current frame."

#define kParamAnalyzeSample "analyzeSample"
#define kParamAnalyzeSampleLabel "Analyze Sample"
#define kParamAnalyzeSampleHint "Measure the grain of the Sample in the sample rectangle over the frame range, and set the sizes (width and height), the intensities and Black to the values that give the same grain with the current irregularities; Presets is set to Other. Run it at full resolution (render scale 1) for the best fit. A message tells what was measured and what the sample could not tell (grain finer than the sample can resolve; Black with a single brightness level; a black sample, without signal; a grain whose amplitude (Intensity times the level, plus Black) would be negative at the darkest or the brightest level, which is then kept at 0 or above there; a channel without grain, which keeps its Size). A grain that comes out coarser than any real grain (image detail in the rectangle, or a Sample Clean that doesn't match the Sample) sets nothing."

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

// The signed fractal noise F at the lattice point p: octaves of ofxsNoise.h's fbm, lacunarity 2, gain 0.5,
// on the lattice that repeats every 16 cells along z.
inline double
grainNoise(const double p[3],
           int octaves)
{
    OFX::Noise::NoisePeriod period;
    period.cells[2] = 16;
    double f;
    OFX::Noise::fbm<3, 1>(p, &f, octaves, 2., 0.5, 0, period);

    return f;
}

// The z of the noise plane of channel k (k + 1 = 1, 2, 3 for red, green, blue).
inline double
channelZ(double time,
         int k,
         double seed,
         double irregularity)
{
    return time + (k + 1) * seed + irregularity / 2.;
}

// The noise plane of a channel: the output pixel (x, y) at renderScale is the lattice point
// Rx(-a) Ry(-a) (x par / (renderScale.x size_x), y / (renderScale.y size_y), z), with a = 45 irregularity
// degrees (pixel indices, without the half-pixel offset); a zero size gives the plane of the lattice's
// origin (no grain). SupportExt's noisePlane(), as NoiseOFX's: about Y by -a, then about X by -a.
inline OFX::Noise::NoisePlane
channelPlane(const OfxPointD& size,
             double irregularity,
             double z,
             const OfxPointD& renderScale,
             double par)
{
    const bool none = (size.x == 0.) || (size.y == 0.);
    const Matrix3x3 m = ofxsMatScale(none ? 0. : par / (renderScale.x * size.x),
                                     none ? 0. : 1. / (renderScale.y * size.y));

    return OFX::Noise::noisePlane(m, z, 45. * irregularity, 45. * irregularity);
}

// The noise of one channel: the lattice point of the pixel (x, y) is plane.point(x, y).
struct GrainChannel
{
    OFX::Noise::NoisePlane plane;
    bool none = true; // a zero size: no grain (F is 0)
    int octaves = 0;
    double intensity = 0.;
    double black = 0.;
    double minimum = 0.;
};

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
        double p[3];
        ch.plane.point(x, y, p);
        f = grainNoise(p, ch.octaves);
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
        _sampleClip = fetchClip(kClipSample);
        _sampleCleanClip = fetchClip(kClipSampleClean);
        _sampleBtmLeft = fetchDouble2DParam(kParamRectangleInteractBtmLeft);
        _sampleSize = fetchDouble2DParam(kParamRectangleInteractSize);
        _sampleFrameRange = fetchInt2DParam(kParamSampleFrameRange);
        assert(_sampleClip && _sampleCleanClip && _sampleBtmLeft && _sampleSize && _sampleFrameRange);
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
    void getRegionsOfInterest(const RegionsOfInterestArguments& args, RegionOfInterestSetter& rois) OVERRIDE FINAL;

    template <int nComponents>
    void renderForComponents(const RenderArguments& args);
    void setupAndProcess(GrainProcessorBase& processor, const RenderArguments& args);
    void getChannels(double time, const OfxPointD& renderScale, double par, GrainChannel channels[3]);
    void updateSublabel();
    void analyzeSample(const InstanceChangedArgs& args);
    void setFit(double time, const OFX::GrainFit::Fit& fit);

    Clip* _dstClip = NULL;
    Clip* _srcClip = NULL;
    Clip* _sampleClip = nullptr;
    Clip* _sampleCleanClip = nullptr;
    IntParam* _seed = NULL;
    ChoiceParam* _presets = NULL;
    Double2DParam* _size[3] = { NULL, NULL, NULL };
    DoubleParam* _irregularity[3] = { NULL, NULL, NULL };
    DoubleParam* _intensity[3] = { NULL, NULL, NULL };
    RGBParam* _black = NULL;
    RGBParam* _minimum = NULL;
    BooleanParam* _maskGrain = NULL;
    BooleanParam* _maskInvert = NULL;
    Double2DParam* _sampleBtmLeft = nullptr;
    Double2DParam* _sampleSize = nullptr;
    Int2DParam* _sampleFrameRange = nullptr;
    StringParam* _sublabel = NULL;
};

// The noise of each channel k at time: channelPlane() at z = channelZ(), two octaves, one if the second
// is past the Nyquist limit.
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
        ch.plane = channelPlane( size, irregularity, channelZ(time, k, seed, irregularity), renderScale, parOk );
        // two octaves, one if the second is past the Nyquist limit (along the pixel axis where the
        // cells per pixel are the fewest)
        ch.octaves = 2;
        if (!ch.none) {
            ch.octaves = OFX::Noise::nyquistOctaves( 2, 2., ch.plane.cellsPerPixel() );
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
    assert( !_srcClip || !_srcClip->isConnected() ||
            _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() ); // getClipPreferences()
    const PixelComponentEnum components = _dstClip->getPixelComponents();
    if (components == ePixelComponentRGBA) {
        renderForComponents<4>(args);
    } else if (components == ePixelComponentRGB) {
        renderForComponents<3>(args);
    } else {
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// The depth of a clip as Grain reads it: its own, or float for one that it doesn't read (half).
static BitDepthEnum
readDepth(const Clip& clip)
{
    const BitDepthEnum depth = clip.getUnmappedPixelDepth();

    return ( (depth == eBitDepthUByte) || (depth == eBitDepthUShort) ) ? depth : eBitDepthFloat;
}

// The grain moves along z with the frame, continuously.
// On a host that supports multiple clip depths and pixel aspect ratios, the Output has Source's
// components, depth, pixel aspect ratio and premultiplication, so that connecting Sample or SampleClean,
// which only the analysis reads, never changes the render, and these two keep their own depth (float for
// half, which the analysis doesn't read) and pixel aspect ratio, so that the host doesn't resample or
// requantize what the analysis measures; the plug-in sets no components for them, and they are read in the
// RGB or RGBA that the host gives ("Optional input clips can always have their component types remapped";
// OFX::GrainFit::analyzeSample() reads 8-bit, 16-bit and float, RGB and RGBA). On another host, the spec's
// single depth and pixel aspect ratio mapping applies, and a Sample may change them, but the components and the
// premultiplication are still set.
// https://openfx.readthedocs.io/en/main/Reference/ofxClipPreferences.html: with
// kOfxImageEffectPropSupportsMultipleClipDepths 0, "the host will transparently map all of an effect's
// input and output clips to a single depth", "the deepest depth of any input clip", and likewise for the
// pixel aspect ratios ("the smallest on all the inputs"); "If *both* the plugin and host set this to 1,
// then the plugin can [...] specify how the host is to map each clip, including the output clip". In the
// general context, "The output clip has its default components set to be: RGBA if any of the inputs is
// RGBA", but "all input clips may be remapped, as can the output clip"; in the other contexts, "mandated
// input clips cannot have their component types remapped, nor can the output". The plug-in sets the
// premultiplication of the output, since the host's default comes from all the inputs. Grain has no paint
// context, where "a plugin cannot change any of the pixel preferences of any of the clips".
void
GrainPlugin::getClipPreferences(ClipPreferencesSetter& clipPreferences)
{
    clipPreferences.setOutputFrameVarying(true);
    clipPreferences.setOutputHasContinuousSamples(true);
    const ImageEffectHostDescription& host = *getImageEffectHostDescription();
    if (host.supportsMultipleClipDepths) {
        if ( _sampleClip->isConnected() ) {
            clipPreferences.setClipBitDepth( *_sampleClip, readDepth(*_sampleClip) );
        }
        if ( _sampleCleanClip->isConnected() ) {
            clipPreferences.setClipBitDepth( *_sampleCleanClip, readDepth(*_sampleCleanClip) );
        }
    }
    if ( !_srcClip->isConnected() ) {
        return;
    }
    // Source's own components, or RGBA, to which the host maps the others (Source takes RGB and RGBA): the
    // Output's, set in the general context (in the filter context, the Output has Source's components already)
    const PixelComponentEnum comps = (_srcClip->getUnmappedPixelComponents() == ePixelComponentRGB) ?
                                     ePixelComponentRGB : ePixelComponentRGBA;
    if (getContext() == eContextGeneral) {
        clipPreferences.setClipComponents(*_srcClip, comps);
        clipPreferences.setClipComponents(*_dstClip, comps);
    }
    // Source's premultiplication: an RGB output is opaque
    clipPreferences.setOutputPremultiplication( (comps == ePixelComponentRGB) ? eImageOpaque : _srcClip->getPreMultiplication() );
    if (host.supportsMultipleClipDepths) {
        const BitDepthEnum depth = readDepth(*_srcClip);
        clipPreferences.setClipBitDepth(*_srcClip, depth);
        clipPreferences.setClipBitDepth(*_dstClip, depth);
    }
    if (host.supportsMultipleClipPARs) {
        clipPreferences.setPixelAspectRatio( *_dstClip, _srcClip->getPixelAspectRatio() );
    }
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
    if (paramName == kParamAnalyzeSample) {
        // ofxImageClip.rst: images may be fetched "in the kOfxActionInstanceChanged and
        // kOfxActionEndInstanceChanged actions with a kOfxPropChangeReason of kOfxChangeUserEdited"
        if (args.reason == eChangeUserEdit) {
            analyzeSample(args);
        }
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

// The fit's model of channel k's noise, in noise units (a size of 1 at render scale 1): its plane at
// channelZ(), with octaves octaves. planeStats() samples it on 2048 x 2048 points (about 0.2 s).
static OFX::GrainFit::PlaneStats
modelPlane(double z,
           double irregularity,
           int octaves)
{
    const OfxPointD one = { 1., 1. };
    const OFX::Noise::NoisePlane plane = channelPlane(one, irregularity, z, one, 1.);

    return OFX::GrainFit::planeStats([&plane, octaves](double X, double Y) {
        double p[3];
        plane.point(X, Y, p);

        return grainNoise(p, octaves);
    });
}

// The octaves that render() draws for channel k of fit, at render scale 1 on an output of pixel aspect
// ratio par (getChannels()), and the cells per pixel that decide it.
static int
renderedOctaves(const OFX::GrainFit::Fit& fit,
                int k,
                double irregularity,
                double par,
                double* cellsPerPixel)
{
    const OfxPointD size = { fit.sizeX[k], fit.sizeY[k] };
    const OfxPointD one = { 1., 1. };
    *cellsPerPixel = channelPlane(size, irregularity, 0., one, par).cellsPerPixel();

    return OFX::Noise::nyquistOctaves(2, 2., *cellsPerPixel);
}

// How far from the one-octave limit (0.5 cells per pixel) a two-octave fit is also tried with one octave: the
// two-octave model reads one-octave grain about 11 % coarse, and the one-octave model two-octave grain about
// as fine (Grain/tests/hostdemo_analyze.py, "sizes near 2 pixels").
static const double kOctaveMargin = 1.25;

// Fits again, with one octave, each channel of fit (the two-octave fit of model to stats) whose size is
// near the size where render() draws one octave, and keeps for each channel the fit whose size render()
// draws with that fit's octaves; if both or neither, the one with the smaller residual. A channel without grain
// (Fit::noGrain) has no size to refit. Without a mix, the channels are independent: changing one channel's plane
// changes only its own sizes, intensity, black and part of the residual.
static OFX::GrainFit::Fit
fitOctaves(const OFX::GrainFit::SampleStats& stats,
           OFX::GrainFit::Model model,
           const OFX::GrainFit::Fit& fit,
           const OFX::GrainFit::FitOptions& options,
           const double irregularity[3],
           const double z[3],
           double par)
{
    OFX::GrainFit::Fit best = fit;
    for (int k = 0; k < 3; ++k) {
        if (best.noGrain[k]) {
            continue;
        }
        double cellsPerPixel;
        const bool twoConsistent = (renderedOctaves(best, k, irregularity[k], par, &cellsPerPixel) == 2);
        if (twoConsistent && (cellsPerPixel * kOctaveMargin < 0.5) ) {
            continue; // far from the limit
        }
        OFX::GrainFit::Model one = model;
        one.planes[k] = modelPlane(z[k], irregularity[k], 1);
        const OFX::GrainFit::Fit f = OFX::GrainFit::fit(stats, one, options);
        OFX::GrainFit::checkFiniteFit(f); // (as analyzeSample() checks its fit)
        const bool oneConsistent = (renderedOctaves(f, k, irregularity[k], par, &cellsPerPixel) == 1);
        if ( (oneConsistent && !twoConsistent) || ( (oneConsistent == twoConsistent) && (f.residual < best.residual) ) ) {
            model = one;
            best = f;
        }
    }

    return best;
}

// The sizes, the intensities and Black of fit, at time (GrainFit::setAnalyzedValue()), and Presets at Other, in one undo
// step. A channel without grain (Fit::noGrain) keeps its Size. Each size keeps the sign of the old Size along its
// axis, sign(old) |fitted| (positive where the old Size is 0): Grain's render mirrors the grain for a negative
// Size, which the fit can't tell (ofxsGrainFit.h), so the sign is the user's. (SeGrain writes positive sizes:
// its render clamps a negative Size.) GrainOFX's own rule, not a SupportExt helper.
void
GrainPlugin::setFit(double time,
                    const OFX::GrainFit::Fit& fit)
{
    EditBlock eb(*this, "Analyze Sample");
    OFX::GrainFit::setAnalyzedValue(*_presets, time, kPresetCount); // Other (and the sublabel, changedParam())
    for (int k = 0; k < 3; ++k) {
        if (!fit.noGrain[k]) {
            const OfxPointD old = _size[k]->getValueAtTime(time);
            OFX::GrainFit::setAnalyzedValue(*_size[k], time, (old.x < 0. ? -1. : 1.) * std::fabs(fit.sizeX[k]),
                                             (old.y < 0. ? -1. : 1.) * std::fabs(fit.sizeY[k]));
        }
        OFX::GrainFit::setAnalyzedValue(*_intensity[k], time, fit.intensity[k]);
    }
    OFX::GrainFit::setAnalyzedValue(*_black, time, fit.black[0], fit.black[1], fit.black[2]);
}

// Analyze Sample, as SeGrain's (openfx-io): fits the sizes, intensities and blacks to the grain of the Sample
// input (ofxsGrainAnalyze.h), and sets them at args.time (setFit()). The model is the noise of each channel on
// its plane at args.time (the irregularities and the seed), with two octaves, and with one where render()
// would draw one (fitOctaves()). Every outcome but a cancel and a caller error (a bug of this plug-in, which
// propagates: the action fails, and nothing is set) gives the user one message.
void
GrainPlugin::analyzeSample(const InstanceChangedArgs& args)
{
    namespace GF = OFX::GrainFit;
    const double time = args.time;
    if ( !_sampleClip->isConnected() ) {
        sendMessage(Message::eMessageError, "", "Analyze Sample: connect the Sample input to the plate whose grain is to be matched.");

        return;
    }
    GF::SampleRequest request;
    const OfxPointD btmLeft = _sampleBtmLeft->getValueAtTime(time);
    const OfxPointD size = _sampleSize->getValueAtTime(time);
    request.rect = { btmLeft.x, btmLeft.y, btmLeft.x + size.x, btmLeft.y + size.y };
    request.time = time;
    request.renderScale = args.renderScale; // the action's (ofxsGrainAnalyze.h)
    _sampleFrameRange->getValueAtTime(time, request.firstFrame, request.lastFrame);

    GF::MeasureOptions measureOptions;
    measureOptions.frameLags = { 1 }; // measured and reported, not fitted (as SeGrain's)
    double minimum[3];
    _minimum->getValueAtTime(time, minimum[0], minimum[1], minimum[2]);
    measureOptions.minimum = { { minimum[0], minimum[1], minimum[2] } }; // the pixels at the clamp are left out
    GF::FitOptions fitOptions;
    fitOptions.identifyBlur = false; // render() has no blur
    // render() draws the amplitude c Intensity + Black with either sign, and Intensity and Black accept negative
    // values: the line is fitted per channel without a sign constraint, and bounded at 0 only where it would be
    // negative at the darkest or the brightest sampled level (describeFit() says so)
    fitOptions.nonNegativeAmplitude = true;
    for (int k = 0; k < 3; ++k) {
        // a channel without grain keeps its Size (setFit()); without a mix, this only sets the size the fit reports
        const OfxPointD s = _size[k]->getValueAtTime(time);
        const double sx = std::isfinite(s.x) ? std::fabs(s.x) : 0.;
        const double sy = std::isfinite(s.y) ? std::fabs(s.y) : 0.;
        fitOptions.noGrainSize[k] = std::array<double, 2>{ { sx, sy } };
    }

    const auto fail = [this](const std::string& message) {
        sendMessage(Message::eMessageError, "", "Analyze Sample: " + message + ".");
    };

    // the checks that fetch no image, before the model (about 0.6 s)
    try {
        GF::checkSampleRequest(*_sampleClip, request);
    } catch (const GF::SampleError& e) {
        fail( e.what() );

        return;
    }

    const double seed = _seed->getValueAtTime(time);
    double irregularity[3], z[3];
    for (int k = 0; k < 3; ++k) {
        irregularity[k] = _irregularity[k]->getValueAtTime(time);
        z[k] = channelZ(time, k, seed, irregularity[k]);
    }

    GF::SampleResult r;
    GF::Fit fit;
    std::string error;
    bool cancelled = false;
    {
        // the "in analysis" property and the progress, until the analysis ends, is cancelled or throws
        InAnalysisScope inAnalysis(*this);
        ProgressScope progress(*this, "Analyzing the grain sample...");
        // the user's cancel: before each plane of the model (which can't be cancelled within a plane), then
        // after each frame fetched
        request.progress = [this](double fraction) { return progressUpdate(fraction) && !abort(); };
        GF::Model model;
        model.hasMix = false;
        model.pixelsPerSize = 1.;
        try {
            for (int k = 0; k < 3 && !cancelled; ++k) {
                cancelled = !request.progress(0.);
                if (!cancelled) {
                    model.planes[k] = modelPlane(z[k], irregularity[k], 2);
                }
            }
        } catch (const std::invalid_argument&) {
            error = "Grain's noise can't be modelled at these irregularities: choose other irregularities";
        } catch (const std::bad_alloc&) {
            // (the planes are GrainOFX's, outside analyzeSample(): a message, as analyzeSample()'s own; the action's
            // kOfxStatErrMemory isn't a documented return of kOfxActionInstanceChanged, ofxCore.h)
            error = GF::kOutOfMemory;
        }
        if (!cancelled && error.empty()) {
            r = GF::analyzeSample(*_sampleClip, _sampleCleanClip->isConnected() ? _sampleCleanClip : nullptr, request,
                                  model, measureOptions, fitOptions);
            cancelled = r.cancelled;
            error = r.error; // for the user, as it is: a SampleError, no memory, a fit not finite (ofxsGrainAnalyze.h)
            if (r.ok) {
                try {
                    // with the options of analyzeSample()'s fit (the sizes in canonical units along x); render()
                    // decides its octaves at the Output's pixel aspect ratio (getChannels())
                    fit = fitOctaves(r.stats, model, r.fit, r.fitOptions, irregularity, z,
                                     Coords::parOrOne( _dstClip->getPixelAspectRatio() ) );
                } catch (const GF::SampleError& e) {
                    // the sample's errors, for the user; the other errors are caller errors (this plug-in's
                    // bugs), and propagate
                    error = e.what();
                } catch (const std::bad_alloc&) {
                    error = GF::kOutOfMemory; // (its one-octave planes, as the model's above)
                }
            }
        }
    }
    if (cancelled) {
        return; // a cancel is not an error
    }
    if ( !error.empty() || !r.ok ) {
        fail(error);

        return;
    }
    GF::DescribeOptions describe;
    describe.mix.clear(); // (no mix: no Correlation)
    if (fit.aboveLimit[0] || fit.aboveLimit[1] || fit.aboveLimit[2]) {
        // image detail, or a Sample Clean that doesn't match the Sample: nothing is set (describeCoarseFit())
        sendMessage( Message::eMessageWarning, "", GF::describeCoarseFit(fit, describe) );

        return;
    }
    setFit(time, fit);
    sendMessage( Message::eMessageMessage, "", GF::describeFit(fit, r, describe) );
} // GrainPlugin::analyzeSample

// A new Source may have alpha: clear the "needs alpha" error (render sets it again if it still holds).
// A Sample connected by the user gets the default rectangle and frame range, if they are still untouched.
void
GrainPlugin::changedClip(const InstanceChangedArgs& args,
                         const std::string& clipName)
{
    if (clipName == kOfxImageEffectSimpleSourceClipName) {
        clearPersistentMessage();
    } else if (clipName == kClipSample) {
        // (only on the user's connection: GrainFit::setSampleDefaults())
        OFX::GrainFit::setSampleDefaults(*this, args, *_sampleClip, *_sampleBtmLeft, *_sampleSize, *_sampleFrameRange);
    }
}

// The renders read only Source: "The default RoI is simply the value passed in on the
// kOfxImageEffectPropRegionOfInterest inArgs property set" (ofxImageEffect.h), so the analysis inputs get
// an empty one, and a host need not render them.
void
GrainPlugin::getRegionsOfInterest(const RegionsOfInterestArguments& /*args*/,
                                  RegionOfInterestSetter& rois)
{
    const OfxRectD empty = { 0., 0., 0., 0. };
    rois.setRegionOfInterest(*_sampleClip, empty);
    rois.setRegionOfInterest(*_sampleCleanClip, empty);
}

// The sample rectangle, shown and edited only while the Sample input is connected.
class GrainInteract
    : public RectangleInteract
{
public:
    GrainInteract(OfxInteractHandle handle,
                  ImageEffect* effect)
        : RectangleInteract(handle, effect)
        , _sampleClip( effect->fetchClip(kClipSample) )
    {
        assert(_sampleClip);
    }

private:
    bool draw(const DrawArgs& args) OVERRIDE FINAL
    {
        return _sampleClip->isConnected() ? RectangleInteract::draw(args) : false;
    }

    bool penMotion(const PenArgs& args) OVERRIDE FINAL
    {
        if ( _sampleClip->isConnected() ) {
            return RectangleInteract::penMotion(args);
        }
        releaseCursor(); // a resize cursor could stick

        return false;
    }

    bool penDown(const PenArgs& args) OVERRIDE FINAL
    {
        return _sampleClip->isConnected() ? RectangleInteract::penDown(args) : false;
    }

    bool penUp(const PenArgs& args) OVERRIDE FINAL
    {
        if ( _sampleClip->isConnected() ) {
            return RectangleInteract::penUp(args);
        }
        abandonDrag(); // the Sample was disconnected during a drag

        return false;
    }

    Clip* _sampleClip;
};

// OpenGL through the V1 entry, the DrawSuite through V2 (ofxsOverlayDraw.h)
class GrainOverlayDescriptor
    : public DefaultEffectOverlayDescriptorV2<GrainOverlayDescriptor, GrainInteract>
{
};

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
    // Analyze Sample fetches the Sample and SampleClean inputs over a frame range: ofxImageClip.rst, "it is
    // an error for a plugin to attempt random temporal image access if the host does not support it", so
    // it is flagged only where the host supports it (and on those two inputs only)
    desc.setTemporalClipAccess(getImageEffectHostDescription()->temporalClipAccess);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // red, green and blue always
#endif
    ofxsSetOverlayInteractDescriptorV2(desc, new GrainOverlayDescriptor);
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
// irregularities and the intensities of red, green and blue, black, minimum, and the alpha mix; then
// the Analyze group.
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

    // the inputs of Analyze Sample, optional (as the filter context requires of other inputs than Source)
    ClipDescriptor* sampleClip = desc.defineClip(kClipSample);
    sampleClip->setHint(kClipSampleHint);
    ClipDescriptor* sampleCleanClip = desc.defineClip(kClipSampleClean);
    sampleCleanClip->setLabel(kClipSampleCleanLabel);
    sampleCleanClip->setHint(kClipSampleCleanHint);
    for (ClipDescriptor* clip : { sampleClip, sampleCleanClip }) {
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->addSupportedComponent(ePixelComponentRGB);
        clip->setTemporalClipAccess(getImageEffectHostDescription()->temporalClipAccess); // see describe()
        clip->setSupportsTiles(kSupportsTiles);
        clip->setIsMask(false);
        clip->setOptional(true);
    }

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
    {
        GroupParamDescriptor* group = desc.defineGroupParam(kParamGroupAnalyze);
        group->setLabel(kParamGroupAnalyzeLabel);
        group->setHint(kParamGroupAnalyzeHint);
        group->setOpen(false);
        if (page) {
            page->addChild(*group);
        }
        // the sample rectangle: RectangleInteract's params (canonical, which evaluate nothing)
        {
            Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractBtmLeft);
            param->setLabel(kParamRectangleInteractBtmLeftLabel);
            param->setHint(kParamSampleBtmLeftHint);
            param->setDoubleType(eDoubleTypeXYAbsolute);
            param->setDefault(0., 0.);
            param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
            param->setDisplayRange(-10000., -10000., 10000., 10000.); // Resolve clamps to (-1, 1) without it
            param->setIncrement(1.);
            param->setDigits(0);
            param->setEvaluateOnChange(false); // (the render doesn't use it)
            param->setAnimates(false);
            param->setParent(*group);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractSize);
            param->setLabel(kParamRectangleInteractSizeLabel);
            param->setHint(kParamSampleSizeHint);
            param->setDoubleType(eDoubleTypeXY);
            param->setDefault(kParamSampleSizeDefault, kParamSampleSizeDefault);
            param->setRange(0., 0., DBL_MAX, DBL_MAX);
            param->setDisplayRange(0., 0., 10000., 10000.);
            param->setIncrement(1.);
            param->setDimensionLabels(kParamRectangleInteractSizeDim1, kParamRectangleInteractSizeDim2);
            param->setDigits(0);
            param->setEvaluateOnChange(false); // (the render doesn't use it)
            param->setAnimates(false);
            param->setParent(*group);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            Int2DParamDescriptor* param = desc.defineInt2DParam(kParamSampleFrameRange);
            param->setLabel(kParamSampleFrameRangeLabel);
            param->setHint(kParamSampleFrameRangeHint);
            param->setDimensionLabels("first", "last");
            param->setDefault(1, 1);
            param->setRange(INT_MIN, INT_MIN, INT_MAX, INT_MAX);
            param->setDisplayRange(1, 1, 100, 100);
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
            param->setParent(*group);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamAnalyzeSample);
            param->setLabel(kParamAnalyzeSampleLabel);
            param->setHint(kParamAnalyzeSampleHint);
            param->setParent(*group);
            if (page) {
                page->addChild(*param);
            }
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
