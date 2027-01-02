/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2026 The Natron Developers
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
 * OFX Noise plugin: fractal (fBm) and turbulence gradient noise.
 */

#include <algorithm> // std::min, std::max
#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MIN, INT_MAX

#include "ofxsThreadSuite.h"
#include "ofxsProcessing.H"
#include "ofxsMacros.h"
#include "ofxsGenerator.h"
#include "ofxsMaskMix.h" // ofxsClampIfInt, kParamMaskApply, kParamMaskInvert
#include "ofxsMatrix2D.h"
#include "ofxsTransformInteract.h"
#include "ofxsTransform3x3.h" // kParamTransform3x3InvertLabel, kParamTransform3x3InvertHint
#include "ofxsCoords.h"
#include "ofxsNoise.h" // fbm, turbulence, NoisePlane, noisePlane()
#include "ofxsRamp.h" // RampInteractHelper
#include "ofxsMultiPlane.h"
#include "ofxsMaskFromInput.h"
#include "ofxsInjectProcessor.h"
#include "ofxsNonFinite.h" // clampToFloatRange, roundFromDouble, mul0
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

using namespace OFX;
using MultiPlane::getColorPlaneString;
using MultiPlane::getInjectPlaneString;
// The channel of Mask Channel or Mask Channel from Source.
using MaskChannel = MultiPlane::InputChannel;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "NoiseOFX"
#define kPluginGrouping "Draw"
#define kPluginDescription \
    "Generate a fractal noise: the sum of several octaves of gradient noise, each one finer and fainter than the previous one.\n" \
    "\n" \
    "The lattice noise is Ken Perlin's gradient noise (\"An image synthesizer\", SIGGRAPH 1985, and \"Improving noise\", SIGGRAPH 2002), with a cubic fade curve and a public 32-bit hash (lowbias32) for the gradients. The noise is a 3D function: the image is a plane through it, given by Z, X Rotate and Y Rotate, so animating Z makes the pattern evolve.\n" \
    "\n" \
    "fBm (fractional Brownian motion) sums the octaves, and maps the sum around 0.5: 0.5 + 0.5 * sum. Turbulence sums the absolute values of the octaves (always positive, with sharp creases). Octave i has the frequency lacunarity^i and the amplitude gain^i. The result is then raised to the power 1/gamma (negative values are left as they are).\n" \
    "\n" \
    "The noise is computed in canonical coordinates: x/y Size, Translate and Center are in the host's coordinates (pixels times the pixel aspect ratio horizontally), so the noise keeps its shape on an anamorphic project.\n" \
    "\n" \
    "The noise is drawn over Source in the Output channels: with a noise value v (after Invert, times Opacity and the mask, the mask clamped to [0, 1] after Invert Mask), each channel is v * color + Source * (1 - v), where 1 - v is taken as 0 for v above 1. The channels in Premult, and with Replace all the Output channels, are v * color, without Source. The color is Color, or with Ramp a gradient from Color 0 at Point 0 to Color at Point 1. The other channels are Source's.\n" \
    "\n" \
    "In the general context, when From Source is checked (it is checked by default), Frame Range takes the frame range of Source, or 1-1 without a connected Source; when it is unchecked, Frame Range sets the frame range."
#define kPluginIdentifier "net.sf.openfx.NoisePlugin"
// history:
// 1.0 initial version (not released yet, #557: the mask, after Invert Mask, is clamped to [0, 1], as in every
//     masked plug-in)
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

// The default of From Source, next to Frame Range (general context): checked, the frame range is Source's, 1-1 without
// it (ofxsGenerator.h); version 1 is the first one, so it is checked
constexpr GeneratorFrameRangeEnum kFrameRangeDefault = GeneratorFrameRangeEnum::eGeneratorFrameRangeFromSource;

#define kSupportsByte true
#define kSupportsUShort true
#define kSupportsHalf false
#define kSupportsFloat true

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif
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
#define kParamProcessRHint  "Draw the noise in the red channel."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G"
#define kParamProcessGHint  "Draw the noise in the green channel."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B"
#define kParamProcessBHint  "Draw the noise in the blue channel."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A"
#define kParamProcessAHint  "Draw the noise in the alpha channel."
#endif

#define kParamPremultR "premultR"
#define kParamPremultRLabel "Premult R"
#define kParamPremultRHint "Red is the noise times the color, without Source (as if Source were multiplied by 1 - v before the noise is added)."
#define kParamPremultG "premultG"
#define kParamPremultGLabel "G"
#define kParamPremultGHint "Green is the noise times the color, without Source."
#define kParamPremultB "premultB"
#define kParamPremultBLabel "B"
#define kParamPremultBHint "Blue is the noise times the color, without Source."
#define kParamPremultA "premultA"
#define kParamPremultALabel "A"
#define kParamPremultAHint "Alpha is the noise times the color, without Source."

#define kParamClipType "cliptype"
#define kParamClipTypeLabel "Clip To"
#define kParamClipTypeHint "With Extent Default and Source connected, the region of definition of the output: the noise is drawn over that region only."
#define kParamClipTypeOptionNone "None", "The union of Source's format and region of definition (as Union).", "none"
#define kParamClipTypeOptionBBox "BBox", "Source's region of definition.", "bbox"
#define kParamClipTypeOptionFormat "Format", "Source's format (the project's on a host that has no input format).", "format"
#define kParamClipTypeOptionUnion "Union", "The union of Source's format and region of definition.", "union"
#define kParamClipTypeOptionIntersect "Intersect", "The intersection of Source's format and region of definition.", "intersect"
enum ClipTypeEnum
{
    eClipTypeNone = 0,
    eClipTypeBBox,
    eClipTypeFormat,
    eClipTypeUnion,
    eClipTypeIntersect,
};

#define kParamReplace "replace"
#define kParamReplaceLabel "Replace"
#define kParamReplaceHint "Every Output channel is the noise times the color, without Source (as in Premult)."

#define kParamInvert "invert"
#define kParamInvertLabel "Invert"
#define kParamInvertHint "Draw 1 - v instead of the noise value v (the colors are not swapped)."

#define kParamOpacity "opacity"
#define kParamOpacityLabel "Opacity"
#define kParamOpacityHint "The noise value is multiplied by Opacity, from 0 to 1."

#define kParamMaskChannelMask "maskChannelMask"
#define kParamMaskChannelMaskLabel "Mask Channel"
#define kParamMaskChannelMaskHint "The channel of the Mask input that the noise value is multiplied by, where Mask is connected and Mask Channel from Source is None: any layer of the input on hosts with multiple layers, else the color layer. The render fails if the Mask image lacks that channel (A of an RGB image)."
#define kParamMaskChannelInput "maskChannelInput"
#define kParamMaskChannelInputLabel "Mask Channel from Source"
#define kParamMaskChannelInputHint "If not None, the channel of Source that the noise value is multiplied by (the Mask input is then not used): any layer of Source on hosts with multiple layers, else the color layer. The render fails if Source lacks that channel (A of an RGB image, B and A of an XY image, whose R and G are X and Y)."
#define kParamMaskChannelMaskDefault 4 // A: the channel options of every menu are None, then R, G, B, A
#ifdef OFX_EXTENSIONS_NUKE
// The host has the multiplane suite V2: the layers of the inputs in the mask menus, and Inject.
bool gIsMultiPlanarV2 = false;
#endif
// The options of the mask menus: the fixed list without the multiplane suite V2; with it, the inputs' layers
// (getClipPreferences()) on hosts with dynamic choices, else the hard-coded layers, as HueShift's.
MultiPlane::InputChannelMenu gMaskChannelMenu = MultiPlane::InputChannelMenu::eFixed;

#define kParamMaskInvertHintNoise "Use 1 - m instead of the mask value m."

#define kParamType "type"
#define kParamTypeLabel "Type"
#define kParamTypeHint "The kind of fractal noise."
#define kParamTypeOptionFBm "fBm", "Fractional Brownian motion: 0.5 + 0.5 * the sum of the octaves.", "fbm"
#define kParamTypeOptionTurbulence "turbulence", "The sum of the absolute values of the octaves.", "turbulence"
enum NoiseTypeEnum
{
    eNoiseTypeFBm = 0,
    eNoiseTypeTurbulence,
};

#define kParamSize "noiseSize"
#define kParamSizeLabel "x/y Size"
#define kParamSizeHint "The size of the first octave's lattice cells, in canonical coordinates (pixels times the pixel aspect ratio horizontally), along x and y."
#define kParamSizeDefault 350.

#define kParamZ "zoffset"
#define kParamZLabel "Z"
#define kParamZHint "The position of the image plane in the 3D noise, in lattice cells: animate it to make the noise evolve."

#define kParamPeriod "period"
#define kParamPeriodLabel "Period"
#define kParamPeriodHint "The period of the noise along the x, y and z axes of its 3D lattice, in lattice cells: with a period P along an axis, the noise repeats every P cells along it (and the octaves loop with it only with an integer Lacunarity). 0 is aperiodic. The period is along the lattice's axes, after X Rotate and Y Rotate, which mix them and so hide it: with both at 0, a z period of P makes an animated Z loop every P. A z period that is a multiple of 16 uses another lattice along z: the noise then also repeats every 16 cells along z, and the gradients of neighbouring z cells are anticorrelated, which gives it about 10 percent less contrast than with other periods."

#define kParamOctaves "octaves"
#define kParamOctavesLabel "Octaves"
#define kParamOctavesHint "The number of octaves: 0 gives one octave, as 1, and a negative number none (the noise is then 0); at most 100 are computed."
#define kParamOctavesDefault 10

#define kParamNyquist "nyquist"
#define kParamNyquistLabel "Clip at Nyquist Limit"
#define kParamNyquistHint "Stop adding octaves at the first one whose previous octave is finer than half a lattice cell per pixel, as they would only add aliasing. The first octave is always computed. The cells per pixel are counted along the pixel axis on which they are the fewest, after the transform."

#define kParamLacunarity "lacunarity"
#define kParamLacunarityLabel "Lacunarity"
#define kParamLacunarityHint "The frequency ratio between successive octaves."
#define kParamLacunarityDefault 2.

#define kParamGain "gain"
#define kParamGainLabel "Gain"
#define kParamGainHint "The amplitude ratio between successive octaves."
#define kParamGainDefault 0.5

#define kParamGamma "gamma"
#define kParamGammaLabel "Gamma"
#define kParamGammaHint "The output is the noise raised to the power 1/gamma. Values that are not positive are left as they are. A gamma of 0 makes the output 1 where the noise is at least 1, and 0 elsewhere."
#define kParamGammaDefault 0.5

// the transform's Invert (the compositing Invert is kParamInvert)
#define kParamInvertMatrix "invertMatrix"

#define kParamXRotate "xrotate"
#define kParamXRotateLabel "X Rotate"
#define kParamXRotateHint "Rotation of the image plane in the 3D noise about the X axis, in degrees (applied after Y Rotate). With X and Y Rotate both 0, the image plane is a lattice plane, and the noise changes with Z."
#define kParamXRotateDefault 30.

#define kParamYRotate "yrotate"
#define kParamYRotateLabel "Y Rotate"
#define kParamYRotateHint "Rotation of the image plane in the 3D noise about the Y axis, in degrees."
#define kParamYRotateDefault 30.

// the color: a page (a tab) in Natron, a group in the other hosts
#define kPageColor "colorPage"
#define kPageColorHint "The color of the noise, or its gradient between two points."
#define kParamColorGroup "colorGroup"
#define kParamColorGroupLabel "Color"

#define kParamRamp "ramp"
#define kParamRampLabel "Ramp"
#define kParamRampHint "The color of the noise: Color, or a gradient from Color 0 at Point 0 to Color at Point 1, along the line through them (constant beyond the points)."
#define kParamRampOptionNone "None", "Color everywhere.", "none"
#define kParamRampOptionLinear "Linear", "The gradient is t, from 0 at Point 0 to 1 at Point 1.", "linear"
#define kParamRampOptionSmooth0 "Smooth0", "t^2: smooth at Point 0.", "smooth0"
#define kParamRampOptionSmooth1 "Smooth1", "1 - (1 - t)^2: smooth at Point 1.", "smooth1"
#define kParamRampOptionSmooth "Smooth", "t^2 (3 - 2t): smooth at both points.", "smooth"
enum RampEnum
{
    eRampNone = 0,
    eRampLinear,
    eRampSmooth0,
    eRampSmooth1,
    eRampSmooth,
};

#define kParamColor "color"
#define kParamColorLabel "Color"
#define kParamColorHint "The color of the noise, or with Ramp its color at Point 1. It is not clamped."

#define kParamPoint1 "p1"
#define kParamPoint1Label "Point 1"
#define kParamPoint1Hint "With Ramp, the point where the color is Color (canonical coordinates). If it is Point 0, the color is Color above it and Color 0 elsewhere."
#define kParamPoint1Default 100., 400.

#define kParamColor0 "color0"
#define kParamColor0Label "Color 0"
#define kParamColor0Hint "With Ramp, the color of the noise at Point 0. It is not clamped."

#define kParamPoint0 "p0"
#define kParamPoint0Label "Point 0"
#define kParamPoint0Hint "With Ramp, the point where the color is Color 0 (canonical coordinates)."
#define kParamPoint0Default 100., 100.


constexpr int kMaxOctaves = 100; // the most octaves computed (kParamOctavesHint)

// The noise parameters of a render: the lattice point of pixel (x, y) is plane.point(x, y).
struct NoiseValues
{
    OFX::Noise::NoisePlane plane;
    bool degenerate; // a zero size or scale: every octave is 0
    bool turbulence;
    int octaves; // the octaves computed, after the Nyquist limit (0: none)
    OFX::Noise::NoisePeriod period; // in lattice cells along x, y and z (w unused), 0: aperiodic
    double lacunarity;
    double gain;
    double gamma;
};

// The noise value before the output conversion.
static double
noiseValue(const NoiseValues& nv,
           double x,
           double y)
{
    double sum = 0.;
    if ( !nv.degenerate && (nv.octaves > 0) ) {
        double p[3];
        nv.plane.point(x, y, p);
        if (nv.turbulence) {
            OFX::Noise::turbulence<3, 1>(p, &sum, nv.octaves, nv.lacunarity, nv.gain, 0, nv.period);
        } else {
            OFX::Noise::fbm<3, 1>(p, &sum, nv.octaves, nv.lacunarity, nv.gain, 0, nv.period);
        }
        // never NaN (ofxsNoise.h fbm and turbulence): with a huge Gain, an octave of 0 (at a lattice point) adds
        // nothing even at an infinite amplitude, and a sum of infinite octaves of opposite signs is 0
    }
    double v = nv.turbulence ? sum : (0.5 + 0.5 * sum);
    if ( !(nv.gamma > 0.) ) {
        v = (v >= 1.) ? 1. : 0.;
    } else if ( (nv.gamma != 1.) && (v > 0.) ) {
        v = std::pow(v, 1. / nv.gamma);
    }

    return v;
}

// A color param value.
struct RGBAValues
{
    double r, g, b, a;
};

// How the noise is drawn over Source in a render.
struct DrawValues
{
    bool process[4]; // the Output channels (RGBA)
    bool noSource[4]; // the Output channels drawn without Source (Premult, or all with Replace)
    bool invert;
    float opacity; // clamped to [0, 1]
    double color[4]; // Color (at Point 1 with a ramp)
    double color0[4]; // Color 0, at Point 0
    RampEnum ramp;
    double toCanonical[2]; // pixel (x, y) at the render scale -> canonical (x * toCanonical[0], y * toCanonical[1])
    double p0[2]; // Point 0 (canonical)
    double d[2]; // Point 1 - Point 0 (canonical)
    double d2; // |d|^2
    bool masked; // a mask channel is selected (the mask image of the processor, 0 where there is none)
    bool maskInvert;
};

// The color of the noise at pixel (x, y) (pixel indices, without the half-pixel offset): the ramp is
// computed in canonical coordinates, so that it is perpendicular to Point 1 - Point 0 on an anamorphic
// image.
static void
noiseColor(const DrawValues& dv,
           double x,
           double y,
           double color[4])
{
    if (dv.ramp == eRampNone) {
        for (int c = 0; c < 4; ++c) {
            color[c] = dv.color[c];
        }

        return;
    }
    const double X = x * dv.toCanonical[0];
    const double Y = y * dv.toCanonical[1];
    double t;
    if (dv.d2 > 0.) {
        t = ( (X - dv.p0[0]) * dv.d[0] + (Y - dv.p0[1]) * dv.d[1] ) / dv.d2;
        t = (t < 0.) ? 0. : ( (t > 1.) ? 1. : t );
    } else {
        t = (Y > dv.p0[1]) ? 1. : 0.; // Point 0 = Point 1
    }
    // the curves of the ramp options: smooth0 and smooth1 are t^2 and 1 - (1 - t)^2 here, not the
    // Catmull-Rom curves of ofxsCurves.h (the Ramp plug-in's Ease-in and Ease-out), so they are not
    // ofxsCurve()'s
    double f;
    switch (dv.ramp) {
    case eRampSmooth0:
        f = t * t;
        break;
    case eRampSmooth1:
        f = 1. - (1. - t) * (1. - t);
        break;
    case eRampSmooth:
        f = t * t * (3. - 2. * t);
        break;
    case eRampLinear:
    default:
        f = t;
        break;
    }
    for (int c = 0; c < 4; ++c) {
        color[c] = dv.color0[c] + f * (dv.color[c] - dv.color0[c]);
    }
}

// The RGBA index of each channel of an image with n components (1: A, 2: RG, 3: RGB, 4: RGBA).
static int
rgbaIndex(int n,
          int c)
{
    return (n == 1) ? 3 : c;
}

// The normalized RGBA pixel (x, y) of img, whose components are n: 0 outside its bounds, and for the
// channels it does not have.
template <class PIX, int maxValue>
static void
readRGBA(const Image* img,
         int n,
         int x,
         int y,
         float rgba[4])
{
    for (int c = 0; c < 4; ++c) {
        rgba[c] = 0.f;
    }
    const PIX* pix = img ? (const PIX*)img->getPixelAddress(x, y) : NULL;
    if (!pix) {
        return;
    }
    for (int c = 0; c < n; ++c) {
        rgba[rgbaIndex(n, c)] = pix[c] / (float)maxValue;
    }
}

////////////////////////////////////////////////////////////////////////////////
// the processor

class NoiseProcessorBase
    : public ImageProcessor
{
protected:
    NoiseValues _values;
    DrawValues _draw;
    const Image* _srcImg;
    int _srcComponents;
    const Image* _maskImg;
    int _maskIndex; // the component index of the mask channel in _maskImg

public:
    NoiseProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _values()
        , _draw()
        , _srcImg(NULL)
        , _srcComponents(0)
        , _maskImg(NULL)
        , _maskIndex(0)
    {
    }

    void setValues(const NoiseValues& values,
                   const DrawValues& draw)
    {
        _values = values;
        _draw = draw;
    }

    void setSrcImg(const Image* img)
    {
        _srcImg = img;
        _srcComponents = img ? img->getPixelComponentCount() : 0;
    }

    // the mask channel: component index of img (Source, one of its layers, or the Mask input)
    void setMaskImg(const Image* img,
                    int index)
    {
        assert( !img || ( (0 <= index) && ( index < img->getPixelComponentCount() ) ) );
        _maskImg = img;
        _maskIndex = index;
    }
};

template <class PIX, int nComponents, int maxValue>
class NoiseProcessor
    : public NoiseProcessorBase
{
public:
    NoiseProcessor(ImageEffect &instance)
        : NoiseProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        const DrawValues& dv = _draw;
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            assert(dstPix);
            if (!dstPix) {
                continue; // outside the image bounds (the render window should be inside them)
            }
            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                float src[4];
                readRGBA<PIX, maxValue>(_srcImg, _srcComponents, x, y, src);
                double v = noiseValue(_values, x, y);
                if (dv.invert) {
                    v = 1. - v;
                }
                // the drawing is in double (v may be beyond the float range, or infinite), and each
                // product with a zero factor is 0 (mul0)
                double w = mul0(v, dv.opacity);
                if (dv.masked) {
                    // 0 where there is no mask pixel; a NaN mask sample is 0 and +-inf is +-FLT_MAX, as in
                    // ofxsMaskMixWeight(), so that it makes no NaN weight
                    const PIX* maskPix = _maskImg ? (const PIX*)_maskImg->getPixelAddress(x, y) : NULL;
                    const float m = maskPix ? clampToFloatRange(maskPix[_maskIndex] / (float)maxValue) : 0.f;
                    // the mask (after Invert Mask) is clamped to [0, 1], as in every masked plug-in (#557): a
                    // mask outside [0, 1] does not extrapolate the noise over the Source
                    const double mi = dv.maskInvert ? (1. - m) : m;
                    w = mul0( w, (std::max)( 0., (std::min)(mi, 1.) ) );
                }
                double color[4];
                noiseColor(dv, x, y, color);
                // the weight of Source: 1 - w, and 0 where w is above 1
                const double srcWeight = (std::max)(0., 1. - w);
                for (int k = 0; k < nComponents; ++k) {
                    const int c = rgbaIndex(nComponents, k);
                    double out;
                    if (!dv.process[c]) {
                        out = src[c];
                    } else {
                        out = mul0(w, color[c]);
                        // a zero weight gives no Source, also for an infinite or NaN Source
                        if ( !dv.noSource[c] && (srcWeight > 0.) ) {
                            out += mul0(src[c], srcWeight);
                        }
                        if ( OFX::IsNaN(out) && !OFX::IsNaN(src[c]) ) {
                            // opposite infinities (an infinite w and an infinite Source term): no value,
                            // 0 as for an overflowing octave sum
                            out = 0.;
                        }
                    }
                    // the float range at the store (converting a double beyond it to float is undefined)
                    dstPix[k] = ofxsClampIfInt<PIX, maxValue>(roundFromDouble<float>(out * maxValue), 0, maxValue);
                }
                dstPix += nComponents;
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class NoisePlugin
    : public GeneratorPlugin
{
public:
    NoisePlugin(OfxImageEffectHandle handle)
        : GeneratorPlugin(handle, true, kSupportsByte, kSupportsUShort, kSupportsHalf, kSupportsFloat)
    {
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents())) );
        _maskClip = fetchClip("Mask");
        assert(_maskClip);
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        _premultR = fetchBooleanParam(kParamPremultR);
        _premultG = fetchBooleanParam(kParamPremultG);
        _premultB = fetchBooleanParam(kParamPremultB);
        _premultA = fetchBooleanParam(kParamPremultA);
        _clipType = fetchChoiceParam(kParamClipType);
        _replace = fetchBooleanParam(kParamReplace);
        _invert = fetchBooleanParam(kParamInvert);
        _opacity = fetchDoubleParam(kParamOpacity);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : NULL;
        _maskChannelMask = fetchChoiceParam(kParamMaskChannelMask);
        _maskChannelInput = fetchChoiceParam(kParamMaskChannelInput);
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        assert(_processR && _processG && _processB && _processA && _premultR && _premultG && _premultB && _premultA && _clipType && _replace && _invert && _opacity);
        assert(_maskChannelMask && _maskChannelInput && _maskInvert);
        if ( paramExists(kMultiPlaneParamInject) ) {
            _inject = fetchBooleanParam(kMultiPlaneParamInject);
        }
        _type = fetchChoiceParam(kParamType);
        _noiseSize = fetchDouble2DParam(kParamSize);
        _z = fetchDoubleParam(kParamZ);
        _period = fetchInt3DParam(kParamPeriod);
        _octaves = fetchIntParam(kParamOctaves);
        _nyquist = fetchBooleanParam(kParamNyquist);
        _lacunarity = fetchDoubleParam(kParamLacunarity);
        _gain = fetchDoubleParam(kParamGain);
        _gamma = fetchDoubleParam(kParamGamma);
        _translate = fetchDouble2DParam(kParamTransformTranslate);
        _rotate = fetchDoubleParam(kParamTransformRotate);
        _scale = fetchDouble2DParam(kParamTransformScale);
        _scaleUniform = fetchBooleanParam(kParamTransformScaleUniform);
        _skewX = fetchDoubleParam(kParamTransformSkewX);
        _skewY = fetchDoubleParam(kParamTransformSkewY);
        _skewOrder = fetchChoiceParam(kParamTransformSkewOrder);
        _center = fetchDouble2DParam(kParamTransformCenter);
        _invertMatrix = fetchBooleanParam(kParamInvertMatrix);
        _xRotate = fetchDoubleParam(kParamXRotate);
        _yRotate = fetchDoubleParam(kParamYRotate);
        assert(_type && _noiseSize && _z && _period && _octaves && _nyquist && _lacunarity && _gain && _gamma);
        assert(_translate && _rotate && _scale && _scaleUniform && _skewX && _skewY && _skewOrder && _center && _invertMatrix);
        assert(_xRotate && _yRotate);
        _ramp = fetchChoiceParam(kParamRamp);
        _color = fetchRGBAParam(kParamColor);
        _point1 = fetchDouble2DParam(kParamPoint1);
        _color0 = fetchRGBAParam(kParamColor0);
        _point0 = fetchDouble2DParam(kParamPoint0);
        assert(_ramp && _color && _point1 && _color0 && _point0);
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

    virtual Clip* getSrcClip() const OVERRIDE FINAL
    {
        return _srcClip;
    }

#ifdef OFX_EXTENSIONS_NUKE
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
#endif

    /* render the color layer, or the mask layer (Inject) */
    void renderColor(const RenderArguments &args, Image* dst);
    template <class PIX>
    void renderInject(const RenderArguments &args, Image* dst);

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth, Image* dst);

    void setupAndProcess(NoiseProcessorBase &, const RenderArguments &args, Image* dst);

    /* the mask channel at time, and in *clip the input it is read from: Mask Channel from Source where it
       is not None, else Mask Channel of the Mask input where it is connected and applied (eKindNone: no
       mask) */
    MaskChannel maskChannel(double time, Clip** clip) const;

    /* the render fails on a mask channel that its input lacks */
    void checkMaskChannel(const MaskChannel& c, const Clip* clip);

    /* the image of the mask channel c of clip (src where it is Source's color layer, else fetched into
       *owned), and the component index of c in it in *index; NULL where there is no image. Its render
       scale, field, depth and components are checked */
    const Image* fetchMaskImage(const RenderArguments &args, const MaskChannel& c, Clip* clip, const Image* src,
                                auto_ptr<const Image>* owned, int* index);

    /* does Inject write the mask layer? Only with a mask */
    bool injects(double time) const
    {
        Clip* clip = NULL;

        return _inject && _inject->getValueAtTime(time) && (maskChannel(time, &clip).kind != MaskChannel::eKindNone);
    }

    void getNoiseValues(double time, const OfxPointD& renderScale, double par, NoiseValues* nv);
    void getDrawValues(double time, const OfxPointD& renderScale, double par, DrawValues* dv);
    OfxRectD clipToRoD(double time);

    Clip* _srcClip = NULL;
    Clip* _maskClip = NULL;
    BooleanParam* _processR = NULL;
    BooleanParam* _processG = NULL;
    BooleanParam* _processB = NULL;
    BooleanParam* _processA = NULL;
    BooleanParam* _premultR = NULL;
    BooleanParam* _premultG = NULL;
    BooleanParam* _premultB = NULL;
    BooleanParam* _premultA = NULL;
    ChoiceParam* _clipType = NULL;
    BooleanParam* _replace = NULL;
    BooleanParam* _invert = NULL;
    DoubleParam* _opacity = NULL;
    BooleanParam* _maskApply = NULL; // NULL if the host has no Apply Mask
    ChoiceParam* _maskChannelMask = NULL;
    ChoiceParam* _maskChannelInput = NULL;
    BooleanParam* _maskInvert = NULL;
    BooleanParam* _inject = NULL; // NULL if the host has no custom layers
    ChoiceParam* _type = NULL;
    Double2DParam* _noiseSize = NULL;
    DoubleParam* _z = NULL;
    Int3DParam* _period = NULL;
    IntParam* _octaves = NULL;
    BooleanParam* _nyquist = NULL;
    DoubleParam* _lacunarity = NULL;
    DoubleParam* _gain = NULL;
    DoubleParam* _gamma = NULL;
    Double2DParam* _translate = NULL;
    DoubleParam* _rotate = NULL;
    Double2DParam* _scale = NULL;
    BooleanParam* _scaleUniform = NULL;
    DoubleParam* _skewX = NULL;
    DoubleParam* _skewY = NULL;
    ChoiceParam* _skewOrder = NULL;
    Double2DParam* _center = NULL;
    TransformGroupFolds _transformGroupFolds{*this};
    BooleanParam* _invertMatrix = NULL;
    DoubleParam* _xRotate = NULL;
    DoubleParam* _yRotate = NULL;
    ChoiceParam* _ramp = NULL;
    RGBAParam* _color = NULL;
    Double2DParam* _point1 = NULL;
    RGBAParam* _color0 = NULL;
    Double2DParam* _point0 = NULL;
};

// The lattice point of the output pixel (x, y) at render scale renderScale is
// Rx(-xrotate) Ry(-yrotate) (x'/size_x, y'/size_y, z), where (x', y') is the canonical point
// (x * par / renderScale.x, y / renderScale.y) (pixel indices, without the half-pixel offset)
// mapped through the inverse of the 2D transform (the transform itself with Invert).
void
NoisePlugin::getNoiseValues(double time,
                            const OfxPointD& renderScale,
                            double par,
                            NoiseValues* nv)
{
    nv->turbulence = (_type->getValueAtTime(time) == (int)eNoiseTypeTurbulence);
    nv->lacunarity = _lacunarity->getValueAtTime(time);
    nv->gain = _gain->getValueAtTime(time);
    nv->gamma = _gamma->getValueAtTime(time);
    const OfxPointD size = _noiseSize->getValueAtTime(time);
    const double z = _z->getValueAtTime(time);
    {
        int px, py, pz;
        _period->getValueAtTime(time, px, py, pz);
        // (the param's range is [0, INT_MAX]: a negative value from a host that ignores it is 0)
        nv->period.cells[0] = (std::max)(px, 0);
        nv->period.cells[1] = (std::max)(py, 0);
        nv->period.cells[2] = (std::max)(pz, 0);
        nv->period.cells[3] = 0;
    }

    // the 2D transform (canonical)
    const OfxPointD translate = _translate->getValueAtTime(time);
    const OfxPointD center = _center->getValueAtTime(time);
    OfxPointD scale = _scale->getValueAtTime(time);
    if ( _scaleUniform->getValueAtTime(time) ) {
        scale.y = scale.x;
    }
    const double rads = ofxsToRadians( _rotate->getValueAtTime(time) );
    const double skewX = _skewX->getValueAtTime(time);
    const double skewY = _skewY->getValueAtTime(time);
    const bool skewOrderYX = (_skewOrder->getValueAtTime(time) == 1);
    const bool invert = _invertMatrix->getValueAtTime(time);
    nv->degenerate = (size.x == 0.) || (size.y == 0.) || (scale.x == 0.) || (scale.y == 0.);
    // the noise is in canonical coordinates (the full-size pixel x times the PAR), so it is not
    // stretched on an anamorphic project
    const double parOk = Coords::parOrOne(par);
    // the noise space -> lattice (x, y) before the 3D rotation
    Matrix3x3 m = invert ?
                  ofxsMatTransformCanonical(translate.x, translate.y, scale.x, scale.y, skewX, skewY, skewOrderYX, rads, center.x, center.y) :
                  ofxsMatInverseTransformCanonical(translate.x, translate.y, scale.x, scale.y, skewX, skewY, skewOrderYX, rads, center.x, center.y);
    if (!nv->degenerate) {
        m = ofxsMatScale(1. / size.x, 1. / size.y) * m * ofxsMatScale(parOk / renderScale.x, 1. / renderScale.y);
    }
    // the 3D rotation (SupportExt's noisePlane()): about Y by -yrotate, then about X by -xrotate
    nv->plane = OFX::Noise::noisePlane( m, z, _xRotate->getValueAtTime(time), _yRotate->getValueAtTime(time) );

    // the octaves: a negative number is none, 0 is 1, and at most kMaxOctaves; with the Nyquist
    // limit, octave i > 0 is computed only if octave i - 1 has fewer than 0.5 lattice cells per pixel
    // along the pixel axis where they are the fewest
    const int octaves = (std::min)(_octaves->getValueAtTime(time), kMaxOctaves);
    nv->octaves = (octaves < 0) ? 0 : (std::max)(octaves, 1);
    if ( (nv->octaves > 1) && _nyquist->getValueAtTime(time) && !nv->degenerate ) {
        nv->octaves = OFX::Noise::nyquistOctaves( nv->octaves, nv->lacunarity, nv->plane.cellsPerPixel() );
    }
} // NoisePlugin::getNoiseValues

void
NoisePlugin::getDrawValues(double time,
                           const OfxPointD& renderScale,
                           double par,
                           DrawValues* dv)
{
    dv->process[0] = _processR->getValueAtTime(time);
    dv->process[1] = _processG->getValueAtTime(time);
    dv->process[2] = _processB->getValueAtTime(time);
    dv->process[3] = _processA->getValueAtTime(time);
    const bool replace = _replace->getValueAtTime(time);
    const bool premult[4] = {
        _premultR->getValueAtTime(time), _premultG->getValueAtTime(time), _premultB->getValueAtTime(time), _premultA->getValueAtTime(time),
    };
    for (int c = 0; c < 4; ++c) {
        dv->noSource[c] = replace || premult[c];
    }
    dv->invert = _invert->getValueAtTime(time);
    const double opacity = _opacity->getValueAtTime(time);
    dv->opacity = (float)( (opacity > 0.) ? (std::min)(opacity, 1.) : 0. ); // also NaN gives 0
    RGBAValues color, color0;
    _color->getValueAtTime(time, color.r, color.g, color.b, color.a);
    _color0->getValueAtTime(time, color0.r, color0.g, color0.b, color0.a);
    const double c1[4] = { color.r, color.g, color.b, color.a };
    const double c0[4] = { color0.r, color0.g, color0.b, color0.a };
    for (int c = 0; c < 4; ++c) {
        dv->color[c] = c1[c];
        dv->color0[c] = c0[c];
    }
    const int ramp = _ramp->getValueAtTime(time);
    dv->ramp = ( (ramp >= (int)eRampNone) && (ramp <= (int)eRampSmooth) ) ? (RampEnum)ramp : eRampNone;
    // the points (canonical)
    dv->toCanonical[0] = Coords::parOrOne(par) / renderScale.x;
    dv->toCanonical[1] = 1. / renderScale.y;
    const OfxPointD p0 = _point0->getValueAtTime(time);
    const OfxPointD p1 = _point1->getValueAtTime(time);
    dv->p0[0] = p0.x;
    dv->p0[1] = p0.y;
    dv->d[0] = p1.x - p0.x;
    dv->d[1] = p1.y - p0.y;
    dv->d2 = dv->d[0] * dv->d[0] + dv->d[1] * dv->d[1];
    // the mask (maskChannel())
    dv->maskInvert = _maskInvert->getValueAtTime(time);
    Clip* maskClip = NULL;
    dv->masked = (maskChannel(time, &maskClip).kind != MaskChannel::eKindNone);
} // NoisePlugin::getDrawValues

MaskChannel
NoisePlugin::maskChannel(double time,
                         Clip** clip) const
{
    // a disconnected Source gives a mask of 0 (getInputChannel())
    const MaskChannel fromSource = MultiPlane::getInputChannel(*_maskChannelInput, time, gMaskChannelMenu, _srcClip);
    if (fromSource.kind != MaskChannel::eKindNone) {
        *clip = _srcClip;

        return fromSource;
    }
    *clip = _maskClip;
    if ( ( _maskApply && !_maskApply->getValueAtTime(time) ) || !_maskClip->isConnected() ) {
        return MaskChannel(); // no mask
    }

    return MultiPlane::getInputChannel(*_maskChannelMask, time, gMaskChannelMenu, _maskClip);
}

void
NoisePlugin::checkMaskChannel(const MaskChannel& c,
                              const Clip* clip)
{
    // a color channel is also checked in the unmapped components: the host may give an RGB input as RGBA,
    // with an alpha of 1, which is not a mask
    if ( (c.kind == MaskChannel::eKindMissing) ||
         ( (c.kind == MaskChannel::eKindChannel) && (c.plane == getColorPlaneString()) && clip->isConnected() &&
           (MultiPlane::getColorChannelComponentIndex(clip->getUnmappedPixelComponents(), c.index) < 0) ) ) {
        setPersistentMessage(Message::eMessageError, "", "The mask channel is not in the mask image");
        throwSuiteStatusException(kOfxStatFailed);
    }
}

const Image*
NoisePlugin::fetchMaskImage(const RenderArguments &args,
                            const MaskChannel& c,
                            Clip* clip,
                            const Image* src,
                            auto_ptr<const Image>* owned,
                            int* index)
{
    assert(c.kind == MaskChannel::eKindChannel);
    const bool color = (c.plane == getColorPlaneString());
    const Image* img = NULL;
    if ( color && (clip == _srcClip) && src ) {
        img = src;
    } else if ( clip->isConnected() ) {
#ifdef OFX_EXTENSIONS_NUKE
        if (gIsMultiPlanarV2 && !color) {
            owned->reset( clip->fetchImagePlane( args.time, args.renderView, c.plane.c_str() ) );
        } else
#endif
        owned->reset( clip->fetchImage(args.time) );
        img = owned->get();
        if (img) {
# ifndef NDEBUG
            checkBadRenderScaleOrField(img, args);
# endif
            if ( img->getPixelDepth() != _dstClip->getPixelDepth() ) {
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
    }
    *index = 0;
    if (img) {
        *index = color ? MultiPlane::getColorChannelComponentIndex(img->getPixelComponents(), c.index) : c.index;
        if ( (*index < 0) || ( *index >= img->getPixelComponentCount() ) ) {
            setPersistentMessage(Message::eMessageError, "", "The mask channel is not in the mask image");
            throwSuiteStatusException(kOfxStatFailed);
        }
    }

    return img;
} // NoisePlugin::fetchMaskImage

void
NoisePlugin::setupAndProcess(NoiseProcessorBase &processor,
                             const RenderArguments &args,
                             Image* dst)
{
    const double time = args.time;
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
    // Source and Mask may have other components than the output (readRGBA() reads any), not another depth
    auto_ptr<const Image> src( _srcClip->isConnected() ? _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        if (src->getPixelDepth() != dstBitDepth) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    Clip* maskClip = NULL;
    const MaskChannel maskCh = maskChannel(time, &maskClip);
    checkMaskChannel(maskCh, maskClip);
    auto_ptr<const Image> maskOwned;
    int maskIndex = 0;
    const Image* mask = (maskCh.kind == MaskChannel::eKindChannel) ?
                        fetchMaskImage(args, maskCh, maskClip, src.get(), &maskOwned, &maskIndex) : NULL;
    processor.setDstImg(dst);
    processor.setSrcImg( src.get() );
    processor.setMaskImg(mask, maskIndex);
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    const double par = dst->getPixelAspectRatio();
    NoiseValues nv{};
    getNoiseValues(time, args.renderScale, par, &nv);
    DrawValues dv{};
    getDrawValues(time, args.renderScale, par, &dv);
    processor.setValues(nv, dv);
    processor.process();
}

template <int nComponents>
void
NoisePlugin::renderInternal(const RenderArguments &args,
                            BitDepthEnum dstBitDepth,
                            Image* dst)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        NoiseProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args, dst);
        break;
    }
    case eBitDepthUShort: {
        NoiseProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args, dst);
        break;
    }
    case eBitDepthFloat: {
        NoiseProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args, dst);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// render the color layer into dst
void
NoisePlugin::renderColor(const RenderArguments &args,
                         Image* dst)
{
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( OFX_COMPONENTS_OK(dstComponents) );

    checkComponents(dstBitDepth, dstComponents);

    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth, dst);
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, dstBitDepth, dst);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, dstBitDepth, dst);
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        renderInternal<1>(args, dstBitDepth, dst);
    }
}

// render the mask layer (Inject) into dst: the mask channel as it is (0 without its image)
template <class PIX>
void
NoisePlugin::renderInject(const RenderArguments &args,
                          Image* dst)
{
    Clip* maskClip = NULL;
    const MaskChannel maskCh = maskChannel(args.time, &maskClip);
    checkMaskChannel(maskCh, maskClip);
    auto_ptr<const Image> maskOwned;
    int maskIndex = 0;
    const Image* mask = (maskCh.kind == MaskChannel::eKindChannel) ?
                        fetchMaskImage(args, maskCh, maskClip, NULL, &maskOwned, &maskIndex) : NULL;
    MultiPlane::InjectProcessor<PIX> processor(*this, mask, maskIndex);
    processor.setDstImg(dst);
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    processor.process();
}

void
NoisePlugin::render(const RenderArguments &args)
{
    const double time = args.time;
    std::vector<std::string> planes;
#ifdef OFX_EXTENSIONS_NUKE
    if (gIsMultiPlanarV2) {
        planes.assign( args.planes.begin(), args.planes.end() );
    }
#endif
    if ( planes.empty() ) {
        planes.push_back( getColorPlaneString() );
    }
    for (const std::string& requested : planes) {
        // the color layer is "Color" in the render arguments, kFnOfxImagePlaneColour in the plane strings
        const bool isColor = MultiPlane::ImagePlaneDesc::isColorPlane(requested) || (requested == getColorPlaneString());
        if ( !isColor && ( (requested != getInjectPlaneString()) || !injects(time) ) ) {
            continue; // the other layers are passed through
        }
        auto_ptr<Image> dst;
#ifdef OFX_EXTENSIONS_NUKE
        if (gIsMultiPlanarV2) {
            dst.reset( _dstClip->fetchImagePlane( time, args.renderView, (isColor ? getColorPlaneString() : requested).c_str() ) );
        } else
#endif
        dst.reset( _dstClip->fetchImage(time) );
        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        if (isColor) {
            renderColor( args, dst.get() );
            continue;
        }
        checkBadRenderScaleOrField(dst, args);
        switch ( dst->getPixelDepth() ) {
        case eBitDepthUByte:
            renderInject<unsigned char>( args, dst.get() );
            break;
        case eBitDepthUShort:
            renderInject<unsigned short>( args, dst.get() );
            break;
        case eBitDepthFloat:
            renderInject<float>( args, dst.get() );
            break;
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // NoisePlugin::render

#ifdef OFX_EXTENSIONS_NUKE
OfxStatus
NoisePlugin::getClipComponents(const ClipComponentsArguments& args,
                               ClipComponentsSetter& clipComponents)
{
    if (!gIsMultiPlanarV2) {
        return kOfxStatReplyDefault;
    }
    // Source passes its other layers through; Inject adds the mask layer to the output
    clipComponents.addClipPlane(*_dstClip, getColorPlaneString());
    if ( _srcClip->isConnected() ) {
        clipComponents.addClipPlane(*_srcClip, getColorPlaneString());
    }
    if ( _maskClip->isConnected() ) {
        clipComponents.addClipPlane(*_maskClip, getColorPlaneString());
    }
    // the layer of the mask channel
    Clip* maskClip = NULL;
    const MaskChannel c = maskChannel(args.time, &maskClip);
    if ( (c.kind == MaskChannel::eKindChannel) && (c.plane != getColorPlaneString()) && maskClip->isConnected() ) {
        clipComponents.addClipPlane(*maskClip, c.plane);
    }
    if ( injects(args.time) ) {
        clipComponents.addClipPlane(*_dstClip, getInjectPlaneString());
    }
    clipComponents.setPassThroughClip(_srcClip->isConnected() ? _srcClip : NULL, args.time, args.view);

    return kOfxStatOK;
}
#endif

// Clip To with Source connected: from Source's format (the project on a host that gives no input
// format, see Coords::clipFormatCanonical()) and its region of definition.
OfxRectD
NoisePlugin::clipToRoD(double time)
{
    const OfxRectD bbox = _srcClip->getRegionOfDefinition(time);
    const OfxRectD format = Coords::clipFormatCanonical(_srcClip, *this);
    OfxRectD rod;
    // the option as an int: a value that is not one (a corrupt project or a script) is Format
    switch ( _clipType->getValueAtTime(time) ) {
    case (int)eClipTypeBBox:
        rod = bbox;
        break;
    case (int)eClipTypeIntersect:
        Coords::rectIntersection(format, bbox, &rod);
        break;
    case (int)eClipTypeNone:
    case (int)eClipTypeUnion:
        Coords::rectBoundingBox(format, bbox, &rod);
        break;
    case (int)eClipTypeFormat:
    default:
        rod = format;
        break;
    }

    return rod;
}

// Extent Default with Source connected: Clip To (clipToRoD()).
bool
NoisePlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                   OfxRectD &rod)
{
    if ( GeneratorPlugin::getRegionOfDefinition(args.time, rod) ) {
        return true;
    }
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false; // the host's default: the project
    }
    rod = clipToRoD(args.time);

    return true;
}

// With Source and Extent Default, the output is Source when nothing is drawn (no Output channel, or
// Opacity 0 in the Output channels that are drawn over Source: the Premult or Replace ones are then
// 0) and Clip To keeps Source's region of definition. Otherwise Clip To crops or extends Source, or
// sets the channels to 0, so the render runs.
bool
NoisePlugin::isIdentity(const IsIdentityArguments &args,
                        Clip * &identityClip,
                        double & /*identityTime*/,
                        int& /*view*/,
                        std::string& /*plane*/)
{
    if ( !_srcClip->isConnected() || (_extent->getValueAtTime(args.time) != (int)eGeneratorExtentDefault) ) {
        return false;
    }
    const double time = args.time;
    if ( injects(time) ) {
        return false; // the mask layer is written whatever the other params
    }
    DrawValues dv{};
    getDrawValues(time, args.renderScale, _srcClip->getPixelAspectRatio(), &dv);
    bool drawn = false;
    for (int c = 0; c < 4; ++c) {
        drawn |= dv.process[c] && ( (dv.opacity > 0.f) || dv.noSource[c] );
    }
    if (drawn) {
        return false;
    }
    const OfxRectD rod = clipToRoD(time);
    const OfxRectD bbox = _srcClip->getRegionOfDefinition(time);
    if ( (rod.x1 != bbox.x1) || (rod.y1 != bbox.y1) || (rod.x2 != bbox.x2) || (rod.y2 != bbox.y2) ) {
        return false;
    }
    identityClip = _srcClip;

    return true;
}

void
NoisePlugin::changedParam(const InstanceChangedArgs &args,
                          const std::string &paramName)
{
    // a missing mask channel (setupAndProcess) may be fixed, but not by a change that renders nothing: a tab or a group that
    // opens or closes, or the handles shown or hidden
    const ParamTypeEnum type = getParamType(paramName);
    if ( (type != ePageParam) && (type != eGroupParam) && (paramName != kParamTransformInteractOpen) ) {
        clearPersistentMessage();
    }
    if (paramName == kParamTransformResetCenter) {
        _center->setValue(0., 0.);
    } else if ( !_transformGroupFolds.changedParam(args, paramName) ) {
        GeneratorPlugin::changedParam(args, paramName);
    }
}

void
NoisePlugin::changedClip(const InstanceChangedArgs &args,
                         const std::string &clipName)
{
    clearPersistentMessage(); // a missing mask channel (setupAndProcess) may be fixed
    GeneratorPlugin::changedClip(args, clipName); // From Source: Frame Range follows Source
}

void
NoisePlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // the inputs' components may have changed upstream: a missing mask channel (setupAndProcess) is
    // checked again at the next render
    clearPersistentMessage();
    if ( !_srcClip->isConnected() ) {
        clipPreferences.setOutputHasContinuousSamples(true);
    }
    GeneratorPlugin::getClipPreferences(clipPreferences);
    clipPreferences.setOutputPremultiplication(eImagePreMultiplied);
    // the mask menus follow the inputs' layers (multiplane suite V2 with dynamic choices)
    MultiPlane::updateInputChannelMenu(*_maskChannelMask, gMaskChannelMenu, _maskClip, /*inputName=*/ "Mask");
    MultiPlane::updateInputChannelMenu(*_maskChannelInput, gMaskChannelMenu, _srcClip, /*inputName=*/ "Source");
}

// The overlay: the area's handles, the transform's, and Point 0 and Point 1 with a ramp (OpenGL for
// V1, the DrawSuite for V2, from the same code).
class NoiseRampInteractHelper
    : public RampInteractHelper
{
public:
    static RampInteractParams rampParams()
    {
        RampInteractParams params;
        params.point0 = kParamPoint0;
        params.point1 = kParamPoint1;
        params.type = kParamRamp;
        params.typeNone = (int)eRampNone;
        params.interactOpen = NULL; // always shown with a ramp
        params.interactive = NULL; // the points are set during the drag

        return params;
    }

    NoiseRampInteractHelper(ImageEffect* effect,
                            Interact* interact)
        : RampInteractHelper( effect, interact, rampParams() )
    {
    }
};

// The generator's area handles (with Extent Size), the transform's handles and the ramp points: each
// event goes to the ramp, then the transform, then the area; they are drawn in the reverse order.
// At the defaults the transform's Center, while its tab or group is open, sits on the area's Bottom Left
// and takes the click first, on purpose: the other order would hide the Center instead.
class NoiseInteract
    : public GeneratorInteract
{
public:
    NoiseInteract(OfxInteractHandle handle,
                  ImageEffect* effect)
        : GeneratorInteract(handle, effect)
        , _transform(effect, this)
        , _ramp(effect, this)
    {
        _transform.setDefaultColour({ 1., 1., 0. }); // light grey hardly shows on the noise
    }

private:
    virtual bool draw(const DrawArgs &args) OVERRIDE FINAL
    {
        const bool area = GeneratorInteract::draw(args);
        const bool transform = _transform.draw(args);
        const bool ramp = _ramp.draw(args);

        return area || transform || ramp;
    }

    virtual bool penMotion(const PenArgs &args) OVERRIDE FINAL
    {
        return _ramp.penMotion(args) || _transform.penMotion(args) || GeneratorInteract::penMotion(args);
    }

    virtual bool penDown(const PenArgs &args) OVERRIDE FINAL
    {
        return _ramp.penDown(args) || _transform.penDown(args) || GeneratorInteract::penDown(args);
    }

    virtual bool penUp(const PenArgs &args) OVERRIDE FINAL
    {
        return _ramp.penUp(args) || _transform.penUp(args) || GeneratorInteract::penUp(args);
    }

    virtual bool keyDown(const KeyArgs &args) OVERRIDE FINAL
    {
        return _ramp.keyDown(args) || _transform.keyDown(args) || GeneratorInteract::keyDown(args);
    }

    virtual bool keyUp(const KeyArgs &args) OVERRIDE FINAL
    {
        return _ramp.keyUp(args) || _transform.keyUp(args) || GeneratorInteract::keyUp(args);
    }

    virtual bool keyRepeat(const KeyArgs &args) OVERRIDE FINAL
    {
        return _ramp.keyRepeat(args) || _transform.keyRepeat(args) || GeneratorInteract::keyRepeat(args);
    }

    virtual void gainFocus(const FocusArgs &args) OVERRIDE FINAL
    {
        _ramp.gainFocus(args);
        _transform.gainFocus(args);
        GeneratorInteract::gainFocus(args);
    }

    virtual void loseFocus(const FocusArgs &args) OVERRIDE FINAL
    {
        _ramp.loseFocus(args);
        _transform.loseFocus(args);
        GeneratorInteract::loseFocus(args);
    }

    TransformInteractHelper _transform;
    NoiseRampInteractHelper _ramp;
};

class NoiseOverlayDescriptorV2
    : public DefaultEffectOverlayDescriptorV2<NoiseOverlayDescriptorV2, NoiseInteract>
{
};

mDeclarePluginFactory(NoisePluginFactory, {ofxsThreadSuiteCheck();}, {});
void
NoisePluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);
    desc.addSupportedContext(eContextGenerator);
    desc.addSupportedContext(eContextGeneral);
    if (kSupportsByte) {
        desc.addSupportedBitDepth(eBitDepthUByte);
    }
    if (kSupportsUShort) {
        desc.addSupportedBitDepth(eBitDepthUShort);
    }
    if (kSupportsFloat) {
        desc.addSupportedBitDepth(eBitDepthFloat);
    }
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
    desc.setChannelSelector(ePixelComponentNone); // the Output channels are the params below
#endif
#ifdef OFX_EXTENSIONS_NUKE
    // the inputs' layers in the mask menus, and Inject, which writes a custom layer: the multiplane suite V2
    // only (as HueShift); the other layers pass through
    gIsMultiPlanarV2 = MultiPlane::hostHasPlaneSuiteV2();
    if (gIsMultiPlanarV2) {
        gMaskChannelMenu = MultiPlane::hostHasDynamicChoices() ? MultiPlane::InputChannelMenu::eInputLayers :
                           MultiPlane::InputChannelMenu::eHardCodedLayers;
        desc.setIsMultiPlanar(true);
        desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelPassThroughNonRenderedPlanes);
    }
#endif

    // the area, transform and ramp overlay (V2: the DrawSuite, else OpenGL)
    ofxsSetOverlayInteractDescriptorV2(desc, new NoiseOverlayDescriptorV2);
}

static void
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor *page,
             GroupParamDescriptor *group,
             const char* name,
             const char* label,
             const char* hint,
             double def,
             double displayMin,
             double displayMax,
             double min = -DBL_MAX,
             double max = DBL_MAX)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setRange(min, max);
    param->setDisplayRange(displayMin, displayMax);
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }
}

static void
defineBoolean(ImageEffectDescriptor &desc,
              PageParamDescriptor *page,
              GroupParamDescriptor *group,
              const char* name,
              const char* label,
              const char* hint,
              bool def,
              bool noNewLine = false)
{
    BooleanParamDescriptor* param = desc.defineBooleanParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    if (noNewLine) {
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }
}

static void
definePoint(ImageEffectDescriptor &desc,
            PageParamDescriptor *page,
            GroupParamDescriptor *group,
            const char* name,
            const char* label,
            const char* hint,
            double defX,
            double defY)
{
    Double2DParamDescriptor* param = desc.defineDouble2DParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDoubleType(eDoubleTypeXYAbsolute);
    if ( param->supportsDefaultCoordinateSystem() ) {
        param->setDefaultCoordinateSystem(eCoordinatesCanonical);
    }
    param->setDefault(defX, defY);
    param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
    param->setUseHostNativeOverlayHandle(false); // the overlay draws the points
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }
}

static void
defineColor(ImageEffectDescriptor &desc,
            PageParamDescriptor *page,
            GroupParamDescriptor *group,
            const char* name,
            const char* label,
            const char* hint,
            double def)
{
    RGBAParamDescriptor* param = desc.defineRGBAParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def, def, def, def);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(0, 0, 0, 0, 1, 1, 1, 1);
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }
}

void
NoisePluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                      ContextEnum context)
{
    // there has to be an input clip, even for generators
    ClipDescriptor* srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setOptional(true);

    ClipDescriptor *maskClip = desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentRGBA);
    maskClip->addSupportedComponent(ePixelComponentRGB);
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    maskClip->setOptional(true);
    maskClip->setSupportsTiles(kSupportsTiles);
    // not IsMask: "only ever single channel alpha images fetched from it" (kOfxImageClipPropIsMask), and
    // Mask Channel selects any channel of it (a host gives a mask clip its own channel menu, Natron does)

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the format first, then the reference node's knob order: the drawing, the noise, the transform,
    // the area, then the color
    generatorDescribeFormat(page, desc, eGeneratorExtentDefault);
    generatorDescribeOutputComponents(page, desc, *dstClip, ePixelComponentRGBA);

    defineBoolean(desc, page, NULL, kParamProcessR, kParamProcessRLabel, kParamProcessRHint, true, true);
    defineBoolean(desc, page, NULL, kParamProcessG, kParamProcessGLabel, kParamProcessGHint, true, true);
    defineBoolean(desc, page, NULL, kParamProcessB, kParamProcessBLabel, kParamProcessBHint, true, true);
    defineBoolean(desc, page, NULL, kParamProcessA, kParamProcessALabel, kParamProcessAHint, true);
    defineBoolean(desc, page, NULL, kParamPremultR, kParamPremultRLabel, kParamPremultRHint, false, true);
    defineBoolean(desc, page, NULL, kParamPremultG, kParamPremultGLabel, kParamPremultGHint, false, true);
    defineBoolean(desc, page, NULL, kParamPremultB, kParamPremultBLabel, kParamPremultBHint, false, true);
    defineBoolean(desc, page, NULL, kParamPremultA, kParamPremultALabel, kParamPremultAHint, false);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamClipType);
        param->setLabel(kParamClipTypeLabel);
        param->setHint(kParamClipTypeHint);
        assert(param->getNOptions() == eClipTypeNone);
        param->appendOption(kParamClipTypeOptionNone);
        assert(param->getNOptions() == eClipTypeBBox);
        param->appendOption(kParamClipTypeOptionBBox);
        assert(param->getNOptions() == eClipTypeFormat);
        param->appendOption(kParamClipTypeOptionFormat);
        assert(param->getNOptions() == eClipTypeUnion);
        param->appendOption(kParamClipTypeOptionUnion);
        assert(param->getNOptions() == eClipTypeIntersect);
        param->appendOption(kParamClipTypeOptionIntersect);
        param->setDefault( (int)eClipTypeFormat );
        if (page) {
            page->addChild(*param);
        }
    }
    defineBoolean(desc, page, NULL, kParamReplace, kParamReplaceLabel, kParamReplaceHint, false, true);
    defineBoolean(desc, page, NULL, kParamInvert, kParamInvertLabel, kParamInvertHint, false);
    defineDouble(desc, page, NULL, kParamOpacity, kParamOpacityLabel, kParamOpacityHint, 1., 0., 1., 0., 1.);
    // the mask: Apply Mask (on hosts where the mask clip always looks connected), the channels, Invert Mask
    if ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) ) {
        defineBoolean(desc, page, NULL, kParamMaskApply, kParamMaskApplyLabel, kParamMaskApplyHint, false);
    }
    {
        ChoiceParamDescriptor* param =
            MultiPlane::Factory::describeInContextAddInputChannelChoice(desc, page, kParamMaskChannelMask, kParamMaskChannelMaskLabel,
                                                                        kParamMaskChannelMaskHint, /*inputName=*/ "Mask", gMaskChannelMenu);
        param->setDefault(kParamMaskChannelMaskDefault);
    }
    MultiPlane::Factory::describeInContextAddInputChannelChoice(desc, page, kParamMaskChannelInput, kParamMaskChannelInputLabel,
                                                                kParamMaskChannelInputHint, /*inputName=*/ "Source", gMaskChannelMenu);
#ifdef OFX_EXTENSIONS_NUKE
    if (gIsMultiPlanarV2) {
        MultiPlane::Factory::describeInContextAddInjectParam(desc, page, kParamMaskChannelInputLabel, /*maskFringe=*/ false);
    }
#endif
    defineBoolean(desc, page, NULL, kParamMaskInvert, kParamMaskInvertLabel, kParamMaskInvertHintNoise, false);

    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamType);
        param->setLabel(kParamTypeLabel);
        param->setHint(kParamTypeHint);
        assert(param->getNOptions() == eNoiseTypeFBm);
        param->appendOption(kParamTypeOptionFBm);
        assert(param->getNOptions() == eNoiseTypeTurbulence);
        param->appendOption(kParamTypeOptionTurbulence);
        param->setDefault( (int)eNoiseTypeFBm );
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamSize);
        param->setLabel(kParamSizeLabel);
        param->setHint(kParamSizeHint);
        param->setDefault(kParamSizeDefault, kParamSizeDefault);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(1., 1., 1000., 1000.);
        param->setUseHostNativeOverlayHandle(false);
        if (page) {
            page->addChild(*param);
        }
    }
    defineDouble(desc, page, NULL, kParamZ, kParamZLabel, kParamZHint, 0., 0., 5.);
    {
        Int3DParamDescriptor* param = desc.defineInt3DParam(kParamPeriod);
        param->setLabel(kParamPeriodLabel);
        param->setHint(kParamPeriodHint);
        param->setDimensionLabels("x", "y", "z");
        param->setDefault(0, 0, 0);
        param->setRange(0, 0, 0, INT_MAX, INT_MAX, INT_MAX);
        param->setDisplayRange(0, 0, 0, 64, 64, 64); // covers 16, the converted graphs' z period
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamOctaves);
        param->setLabel(kParamOctavesLabel);
        param->setHint(kParamOctavesHint);
        param->setDefault(kParamOctavesDefault);
        param->setRange(INT_MIN, INT_MAX);
        param->setDisplayRange(1, 10);
        if (page) {
            page->addChild(*param);
        }
    }
    defineBoolean(desc, page, NULL, kParamNyquist, kParamNyquistLabel, kParamNyquistHint, true);
    defineDouble(desc, page, NULL, kParamLacunarity, kParamLacunarityLabel, kParamLacunarityHint, kParamLacunarityDefault, 1., 10.);
    defineDouble(desc, page, NULL, kParamGain, kParamGainLabel, kParamGainHint, kParamGainDefault, 0.1, 1.);
    defineDouble(desc, page, NULL, kParamGamma, kParamGammaLabel, kParamGammaHint, kParamGammaDefault, 0., 1., 0.);

    // the 2D transform, then the 3D rotation of the image plane
    const TransformPageDescriptor transform = ofxsTransformDescribePage(desc, page, /*oldParams=*/ false, /*hasAmount=*/ false, /*noTranslate=*/ false);
    {
        // the reference's center defaults to the origin (in canonical coordinates on every host),
        // not to the middle of the image
        Double2DParamDescriptor* param = dynamic_cast<Double2DParamDescriptor*>( desc.getParamDescriptor(kParamTransformCenter) );
        assert(param);
        if (param) {
            if ( param->supportsDefaultCoordinateSystem() ) {
                param->setDefaultCoordinateSystem(eCoordinatesCanonical);
            }
            param->setDefault(0., 0.);
        }
        // Reset Center sets the default, the origin (changedParam)
        ParamDescriptor* reset = desc.getParamDescriptor(kParamTransformResetCenter);
        if (reset) {
            reset->setHint("Reset the center to the origin, its default.");
        }
    }
    defineBoolean(desc, transform.page, transform.group, kParamInvertMatrix, kParamTransform3x3InvertLabel, kParamTransform3x3InvertHint, false);
    defineDouble(desc, transform.page, transform.group, kParamXRotate, kParamXRotateLabel, kParamXRotateHint, kParamXRotateDefault, 0., 90.);
    defineDouble(desc, transform.page, transform.group, kParamYRotate, kParamYRotateLabel, kParamYRotateHint, kParamYRotateDefault, 0., 90.);

    generatorDescribeArea(page, desc);

    // the color
    PageParamDescriptor* colorPage = page;
    GroupParamDescriptor* colorGroup = NULL;
    if (getImageEffectHostDescription()->isNatron) {
        colorPage = desc.definePageParam(kPageColor);
        colorPage->setLabel(kParamColorGroupLabel);
        colorPage->setHint(kPageColorHint);
    } else {
        colorGroup = desc.defineGroupParam(kParamColorGroup);
        colorGroup->setLabel(kParamColorGroupLabel);
        colorGroup->setOpen(true);
        if (page) {
            page->addChild(*colorGroup);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamRamp);
        param->setLabel(kParamRampLabel);
        param->setHint(kParamRampHint);
        assert(param->getNOptions() == eRampNone);
        param->appendOption(kParamRampOptionNone);
        assert(param->getNOptions() == eRampLinear);
        param->appendOption(kParamRampOptionLinear);
        assert(param->getNOptions() == eRampSmooth0);
        param->appendOption(kParamRampOptionSmooth0);
        assert(param->getNOptions() == eRampSmooth1);
        param->appendOption(kParamRampOptionSmooth1);
        assert(param->getNOptions() == eRampSmooth);
        param->appendOption(kParamRampOptionSmooth);
        param->setDefault( (int)eRampNone );
        if (colorGroup) {
            param->setParent(*colorGroup);
        }
        if (colorPage) {
            colorPage->addChild(*param);
        }
    }
    defineColor(desc, colorPage, colorGroup, kParamColor, kParamColorLabel, kParamColorHint, 1.);
    definePoint(desc, colorPage, colorGroup, kParamPoint1, kParamPoint1Label, kParamPoint1Hint, kParamPoint1Default);
    defineColor(desc, colorPage, colorGroup, kParamColor0, kParamColor0Label, kParamColor0Hint, 0.);
    definePoint(desc, colorPage, colorGroup, kParamPoint0, kParamPoint0Label, kParamPoint0Hint, kParamPoint0Default);

    generatorDescribeFrameRange(page, desc, context, kFrameRangeDefault);
    generatorDescribeEnd(page, desc);
} // NoisePluginFactory::describeInContext

ImageEffect*
NoisePluginFactory::createInstance(OfxImageEffectHandle handle,
                                   ContextEnum /*context*/)
{
    return new NoisePlugin(handle);
}

static NoisePluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
