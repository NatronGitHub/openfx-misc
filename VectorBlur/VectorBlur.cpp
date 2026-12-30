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
 * OFX VectorBlur plugin.
 */

#include <cmath>
#include <cfloat> // DBL_MAX, FLT_MAX
#include <cstdint>
#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsMultiPlane.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

// the error of a channel menu that names a layer or channel that the UV input lacks, posted by the render and by
// getClipComponents() as soon as the layer goes missing
const char kMessageMissingChannels[] = "Cannot find the channels of the vectors in the UV input";

#define kPluginName "VectorBlurOFX"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Blur each pixel along its motion vector, to give motion blur to a picture that was rendered without it.\n" \
    "The vectors are two channels of the UV input, in pixels (U: the horizontal move, V: the vertical move); " \
    "on hosts that support it, the motion layer of a render can be chosen directly. The blur of a pixel is a " \
    "segment as long as its vector times Motion Amount, placed by Shutter Offset (-0.5: centred on the pixel). " \
    "Motion Amount is 0 by default: set it (1 for vectors that are the move over one frame) to blur.\n" \
    "Each pixel of the Source is spread along its own vector, and each pixel of the output is the mean of what it " \
    "receives: a moving object blurs over a still background, and a still object stays sharp in front of a moving " \
    "background.\n" \
    "Along the axis that the vector follows most, each pixel that the segment crosses weighs by the length of the " \
    "segment in it, on the line of the vector, shared between the two nearest pixels of the other axis. Gaussian " \
    "multiplies the weights by a gaussian of the distance to the middle of the segment, of deviation Motion " \
    "Falloff times half the length of the segment.\n" \
    "With Normalize, a pixel that receives nothing (a hole, where the vectors point away from it) keeps the " \
    "Source. A pixel of the format outside the Source counts as a still black pixel. A segment that goes beyond an " \
    "edge of the format is cut at that edge, and its weights sum to 1 over what is left."

#define kPluginIdentifier "net.sf.openfx.VectorBlur"
// history:
// 1.0 initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths true // the UV input is asked as float, whatever the Source is
#define kRenderThreadSafety eRenderFullySafe

#define kClipUV "UV"
#define kClipUVHint "The motion vectors, in pixels. Without it, every pixel moves by UV Offset. An 8- or 16-bit " \
    "UV input (on hosts that give it the depth of the Source) holds vectors of 0 to 1 pixel only: use UV Offset " \
    "and Motion Amount to reach other values."

#define kParamChannelU "channelU"
#define kParamChannelULabel "U Channel"
#define kParamChannelUHint "The channel of the UV input that holds the horizontal move, in square pixels (on a " \
    "picture whose pixels are not square, it is divided by the pixel aspect ratio)."

#define kParamChannelV "channelV"
#define kParamChannelVLabel "V Channel"
#define kParamChannelVHint "The channel of the UV input that holds the vertical move, in pixels."

#define kParamPresets "mvPresets"
#define kParamPresetsLabel "MV Presets"
#define kParamPresetsHint "Set Blur UV, the UV Offset, Soft Lines, Normalize and Blur Inside to the conventions of " \
    "the vectors of a renderer, when a preset is picked (both values of the UV Offset); they can be changed " \
    "afterwards. A new node shows the first preset but keeps the defaults of the params: to apply the preset " \
    "shown, pick another one first (some hosts only report a change)."
#define kParamPresetsOptionScanline "Scanline Renderer", "Blur UV None, UV Offset 0, Soft Lines on, Normalize off.", "scanline"
#define kParamPresetsOptionPRMan "PRMan", "Blur UV Uniform, UV Offset 0, Soft Lines on, Normalize on.", "prman"
#define kParamPresetsOptionVRayClamped "V-Ray Velocity Clamped", "Blur UV Uniform, UV Offset -0.5, Soft Lines on, " \
    "Normalize on.", "vrayvelocityclamped"
#define kParamPresetsOptionVRay "V-Ray Velocity", "Blur UV None, UV Offset -0.5, Soft Lines on, Normalize off.", "vrayvelocity"
#define kParamPresetsOptionArnold "Arnold", "Blur UV Uniform, UV Offset 0, Soft Lines off, Normalize off.", "arnold"
#define kParamPresetsOptionModo "Modo", "Blur UV None, UV Offset 0, Soft Lines on, Normalize off.", "modo"
#define kParamPresetsOptionModoRemap "Modo Remap", "Blur UV Uniform, UV Offset -0.5, Soft Lines on, Normalize off.", \
    "modoremap"
#define kParamPresetsOptionMentalRay "MentalRay", "Blur UV None, UV Offset 0, Soft Lines on, Normalize off.", "mentalray"
enum PresetsEnum
{
    ePresetsScanline = 0,
    ePresetsPRMan,
    ePresetsVRayClamped,
    ePresetsVRay,
    ePresetsArnold,
    ePresetsModo,
    ePresetsModoRemap,
    ePresetsMentalRay,
};

#define kParamOutput "output"
#define kParamOutputLabel "Output"
#define kParamOutputHint "What the output shows."
#define kParamOutputOptionResult "Result", "The blurred Source.", "result"
#define kParamOutputOptionUVs "UVs", "The vectors the blur is made of, in pixels, before Motion Amount: U plus the " \
    "first UV Offset in red, V plus the second one in green (both divided by the UV Alpha, then blurred by Blur " \
    "UV), and 0 in blue and alpha.", "uvs"
enum OutputEnum
{
    eOutputResult = 0,
    eOutputUVs,
};

#define kParamBlurUV "blurUV"
#define kParamBlurUVLabel "Blur UV"
#define kParamBlurUVHint "Blur the vectors before they are used, to soften the blur between regions that move " \
    "differently: each pixel spreads its vector (plus UV Offset, divided by the UV Alpha) along itself (the " \
    "other way with Invert UV), whatever Motion Amount is, and each pixel gets the mean of what it receives. The " \
    "UVs output shows the blurred vectors."
#define kParamBlurUVOptionNone "None", "The vectors are used as they are.", "none"
#define kParamBlurUVOptionUniform "Uniform", "The same weight all along the vector, over the part of it that " \
    "Shutter Offset gives (centred on the pixel at -0.5).", "uniform"
#define kParamBlurUVOptionLinear "Linear", "Over the same part of the vector, a weight that falls from 1 at the " \
    "pixel to 0 at the far end (half the length of the vector at -0.5): a still pixel weighs as much as the " \
    "middle of a moving one.", "linear"
enum BlurUVEnum
{
    eBlurUVNone = 0,
    eBlurUVUniform,
    eBlurUVLinear,
};

#define kParamInvertUV "invertUV"
#define kParamInvertUVLabel "Invert UV"
#define kParamInvertUVHint "Blur UV spreads each vector the other way along itself, over the opposite of the part " \
    "that Shutter Offset gives; the vectors keep their values, so the blur keeps its direction. Only used when " \
    "Blur UV is not None. At the default Shutter Offset (-0.5), the segments are centred on their pixels, so the " \
    "result does not change."

#define kParamUVOffset "uvOffset"
#define kParamUVOffsetLabel "UV Offset"
#define kParamUVOffsetHint "A vector added to every vector of the UV input (before the UV Alpha and Motion Amount), " \
    "in square pixels; without a UV input, the vector of every pixel. The region of definition grows by it: by " \
    "half its length times Motion Amount on each side, moved along it by Shutter Offset (unless the Source covers " \
    "the format)."

#define kParamAlpha "alpha"
#define kParamAlphaLabel "UV Alpha"
#define kParamAlphaHint "The channel of the UV input that the vectors are premultiplied by. The vectors (plus UV " \
    "Offset) are divided by it, and a pixel where it is 0 or below does not move. It only unpremultiplies the " \
    "vectors: the colours are not weighed by it. Blur UV and the UVs output follow the same rule. The default, " \
    "the constant 1, changes nothing. Not used without a UV input."

#define kParamBlurType "blurType"
#define kParamBlurTypeLabel "Blur Type"
#define kParamBlurTypeHint "The weights along the segment."
#define kParamBlurTypeOptionUniform "Uniform", "The same weight all along the segment.", "uniform"
#define kParamBlurTypeOptionGaussian "Gaussian", "More weight in the middle of the segment (see Motion Falloff).", "gaussian"
enum BlurTypeEnum
{
    eBlurTypeUniform = 0,
    eBlurTypeGaussian,
};

#define kParamMotionAmount "motionAmount"
#define kParamMotionAmountLabel "Motion Amount"
#define kParamMotionAmountHint "The vectors are multiplied by this (U by the first value, V by the second): the " \
    "length of the blur, in vectors."

#define kParamMotionFalloff "motionFalloff"
#define kParamMotionFalloffLabel "Motion Falloff"
#define kParamMotionFalloffHint "Gaussian: the deviation of the gaussian, in half lengths of the segment (from 0.08, " \
    "a sharp fall-off, to 1, a shallow one). Below 0.08, the gaussian is so narrow that nearly all the weight " \
    "falls on the centre tap."

#define kParamShutterOffset "shutterOffset"
#define kParamShutterOffsetLabel "Shutter Offset"
#define kParamShutterOffsetHint "Where the blur is along the vector: -0.5 centres it on the pixel, 0 starts it at the " \
    "pixel (the pixel is where the move begins), -1 ends it at the pixel."

#define kParamGrowRoD "growBbox"
#define kParamGrowRoDLabel "Grow RoD"
#define kParamGrowRoDHint "The region of definition also grows by this, in square pixels, on each side (left and " \
    "right, bottom and top): set it when the vectors of the UV input move pixels out of the Source. A side of the " \
    "Source that is at or inside the format does not grow beyond the format. Without a UV input and with UV " \
    "Offset at zero, the Source is unchanged and nothing grows. A negative value shrinks it."

#define kParamSoftLines "softLines"
#define kParamSoftLinesLabel "Soft Lines"
#define kParamSoftLinesHint "Each pixel draws its segment three pixels wide (each pixel of the segment " \
    "spread over the 3 by 3 pixels around it), for a softer blur. Still pixels are spread too when Blur Inside is " \
    "checked (the default). The vectors of Blur UV are spread too, those of still pixels included."

#define kParamBlurInside "blurInside"
#define kParamBlurInsideLabel "Blur Inside"
#define kParamBlurInsideHint "With Soft Lines, also spread the pixels that do not move (zero motion) over the 3 " \
    "by 3 pixels around them, a small blur inside the still regions. Only used when Soft Lines is checked. It " \
    "applies to the colours: Blur UV spreads the vectors of the still pixels either way."

#define kParamNormalize "normalize"
#define kParamNormalizeLabel "Normalize"
#define kParamNormalizeHint "Divide each pixel by the weights it received. If unchecked, a pixel that " \
    "receives little gets darker, and one that receives a lot gets brighter."


static bool gIsMultiPlaneV1;
static bool gIsMultiPlaneV2;

// the longest segment, in pixels (for an infinite Source RoD)
constexpr double kMaxReachPixels = 1e5;

// a gaussian tap that weighs less than this (once the weights sum to 1) is left out
constexpr double kMinGaussianWeight = 1e-7;

// what each preset (PresetsEnum) sets: Blur UV, the UV Offset (both values), Soft Lines and Normalize (and Blur
// Inside on)
struct PresetValues
{
    BlurUVEnum blurUV;
    double offset;
    bool softLines;
    bool normalize;
};
static const PresetValues kPresetValues[] = {
    {eBlurUVNone, 0., true, false}, // Scanline Renderer
    {eBlurUVUniform, 0., true, true}, // PRMan
    {eBlurUVUniform, -0.5, true, true}, // V-Ray Velocity Clamped
    {eBlurUVNone, -0.5, true, false}, // V-Ray Velocity
    {eBlurUVUniform, 0., false, false}, // Arnold
    {eBlurUVNone, 0., true, false}, // Modo
    {eBlurUVUniform, -0.5, true, false}, // Modo Remap
    {eBlurUVNone, 0., true, false}, // MentalRay
};
constexpr int kNPresets = (int)( sizeof(kPresetValues) / sizeof(kPresetValues[0]) );
static_assert(kNPresets == (int)ePresetsMentalRay + 1, "one PresetValues per preset");

// a double clamped to the range of floats
static double
clampToFloatRange(double d)
{
    return (std::max)( (double)-FLT_MAX, (std::min)(d, (double)FLT_MAX) );
}

// a double as a float, clamped to the range of floats
static float
toFloat(double d)
{
    return (float)clampToFloatRange(d);
}

// one weighted pixel of the blur of a vector, relative to the pixel of the vector
struct VectorTap
{
    int dx, dy;
    double w;
};

// the settings shared by all pixels
struct VectorBlurSettings
{
    double scaleX, scaleY; // includes the render scale and the pixel aspect ratio
    double constantX, constantY;
    double offset;
    bool gaussian;
    double falloff;
    bool normalize;
    bool outputUVs; // the output is the vectors, not the blur
    double geomX, geomY; // Blur UV: a vector in pixels of the image being rendered (the render scale and the PAR)
    BlurUVEnum blurUV; // how the vectors are blurred before they are used
    bool invert; // Blur UV: each vector is spread the other way along itself (it keeps its value)
    bool softLines; // each segment is drawn three pixels wide
    bool blurInside; // Soft Lines: the still pixels are spread too
    int reach; // no tap is further than this along an axis

    // Soft Lines: is a pixel of vector (u, v) spread over the 3 by 3 pixels around it? (a still one only with Blur
    // Inside)
    bool spreads(double u,
                 double v) const
    {
        return softLines && ( blurInside || (u != 0.) || (v != 0.) );
    }

    VectorBlurSettings()
        : scaleX(1.), scaleY(1.), constantX(0.), constantY(0.), offset(-0.5), gaussian(false)
        , falloff(0.33), normalize(true), outputUVs(false), geomX(1.)
        , geomY(1.), blurUV(eBlurUVNone), invert(false), softLines(false), blurInside(true), reach(1)
    {
    }

    // The segment that a vector draws, along the axis the vector follows most: from the pixel, it covers m0 to m1
    // along that axis (m0 <= m1, both within the reach), and it moves by slope pixels along the other axis per pixel
    // along the main one (|slope| <= 1).
    struct Segment
    {
        bool alongX;
        double m0, m1;
        double slope;
    };

    // the segment of the vector (u, v) (already scaled) that starts at start (in vectors, from the pixel: Shutter
    // Offset) and is one vector long
    Segment segment(double u,
                    double v,
                    double start) const
    {
        Segment seg;
        seg.alongX = !(std::abs(u) < std::abs(v));
        const double along = seg.alongX ? u : v;
        const double e0 = start * along;
        const double e1 = (start + 1.) * along;
        seg.m0 = (std::max)( (std::min)(e0, e1), (double)-reach );
        seg.m1 = (std::min)( (std::max)(e0, e1), (double)reach );
        seg.slope = (along != 0.) ? (seg.alongX ? v : u) / along : 0.;

        return seg;
    }

    // the pixels of the segment of the vector (u, v) (already scaled), with weights that sum to 1
    void taps(double u,
              double v,
              std::vector<VectorTap>& out) const
    {
        tapsFrom(u, v, offset, gaussian, out);
    }

    // The same, for a segment that starts at start (in vectors, from the pixel), with gaussian weights or not.
    // Each pixel the segment crosses weighs by the length of the segment in it (see forEachCoveredPixel), times the
    // gaussian if there is one; the weights then sum to 1. A segment of no length is the pixel itself.
    void tapsFrom(double u,
                  double v,
                  double start,
                  bool gaussian,
                  std::vector<VectorTap>& out) const
    {
        out.clear();
        const Segment seg = segment(u, v, start);
        const double length = seg.m1 - seg.m0;
        if (length > 1e-9) {
            const double sigma = falloff * 0.5 * length * std::sqrt(1. + seg.slope * seg.slope);
            if ( gaussian && !(sigma > 1e-9) ) {
                // a gaussian of no width (a segment too short for its deviation to be above 1e-9 pixel): its
                // weight is all on one pixel
                out.push_back( middleTap(seg) );

                return;
            }
            forEachCoveredPixel(seg, [&out](int dx, int dy, double w) {
                if (w > 0.) {
                    const VectorTap t = {dx, dy, w};
                    out.push_back(t);
                }
            });
            if (gaussian) {
                weighByGaussian(seg, sigma, out);
            }
        }
        normalizeTaps(gaussian, out);
    }

    // Blur UV Linear: the pixels of the segment of the vector (u, v) (already scaled) that Shutter Offset gives
    // (centred on the pixel at -0.5), each weighing by its length in the pixel and its share on the other axis,
    // times 1 at the pixel down to 0 at the end of the segment furthest from it (half the length of the vector
    // at -0.5); the weights do not sum to 1. A segment shorter than one pixel covers its own pixel (one pixel
    // long). At Shutter Offset -0.5 the weights then change continuously from a still pixel (1 on its pixel) to a
    // moving one; at other offsets the pixel's own weight drops (to 0.5 at offset 0) when the segment reaches one
    // pixel.
    void linearTaps(double u,
                    double v,
                    std::vector<VectorTap>& out) const
    {
        out.clear();
        Segment seg = segment(u, v, offset);
        if (seg.m1 - seg.m0 < 1.) {
            seg.m0 = -0.5;
            seg.m1 = 0.5;
        }
        // the distance from the pixel to the far end of the segment
        const double reachEnd = (std::max)( std::abs(offset), std::abs(offset + 1.) ) * std::sqrt(u * u + v * v);
        if ( !(reachEnd > 1e-9) ) {
            const VectorTap t = {0, 0, 1.};
            out.push_back(t);

            return;
        }
        forEachCoveredPixel(seg, [&out, reachEnd](int dx, int dy, double w) {
            const double tent = 1. - std::sqrt( (double)dx * dx + (double)dy * dy ) / reachEnd;
            const double wTent = w * tent;
            if (wTent > 0.) {
                const VectorTap t = {dx, dy, wTent};
                out.push_back(t);
            }
        });
    }

private:
    // Calls tap(dx, dy, w) for the pixels that the segment crosses, in order along its main axis. In the pixel k of
    // that axis, the segment is cover long; on the other axis it is at slope * k, between two pixels, which share
    // cover by how close each is (w may be 0 for one of them).
    template <class TapFunction>
    static void forEachCoveredPixel(const Segment& seg,
                                    TapFunction tap)
    {
        const int k0 = (int)std::floor(seg.m0 + 0.5);
        const int k1 = (int)std::ceil(seg.m1 - 0.5);
        for (int k = k0; k <= k1; ++k) {
            const double cover = (std::min)(seg.m1, k + 0.5) - (std::max)(seg.m0, k - 0.5);
            if ( !(cover > 0.) ) {
                continue;
            }
            const double other = seg.slope * k;
            const double j0 = std::floor(other);
            const double f = other - j0;
            for (int i = 0; i < 2; ++i) {
                const int j = (int)j0 + i;
                tap(seg.alongX ? k : j, seg.alongX ? j : k, cover * (i == 0 ? 1. - f : f));
            }
        }
    }

    // a gaussian of no width: the pixel at the middle of the segment
    static VectorTap middleTap(const Segment& seg)
    {
        const double c = 0.5 * (seg.m0 + seg.m1);
        const int k = (int)std::floor(c + 0.5);
        const int j = (int)std::floor(seg.slope * k + 0.5);
        const VectorTap t = { seg.alongX ? k : j, seg.alongX ? j : k, 1. };

        return t;
    }

    // Motion Falloff: each tap is multiplied by a gaussian of standard deviation sigma (in pixels along the
    // segment) centred on the middle of the segment. The gaussian is taken relative to its largest value on the
    // taps, so that it does not underflow when the segment is short and far from the pixel.
    static void weighByGaussian(const Segment& seg,
                                double sigma,
                                std::vector<VectorTap>& taps)
    {
        const double c = 0.5 * (seg.m0 + seg.m1);
        const double cOther = seg.slope * c;
        const double g = -0.5 / (sigma * sigma);
        auto exponent = [&](const VectorTap& t) -> double {
            const double k = seg.alongX ? t.dx : t.dy;
            const double j = seg.alongX ? t.dy : t.dx;

            return g * ( (k - c) * (k - c) + (j - cOther) * (j - cOther) );
        };
        double top = -DBL_MAX;
        for (std::size_t i = 0; i < taps.size(); ++i) {
            top = (std::max)( top, exponent(taps[i]) );
        }
        for (std::size_t i = 0; i < taps.size(); ++i) {
            taps[i].w *= std::exp(exponent(taps[i]) - top);
        }
    }

    // The weights are divided by their sum, so that a moving pixel keeps its total weight 1; without any weight,
    // the pixel stays where it is. The far tails of a gaussian weigh nothing and are left out.
    static void normalizeTaps(bool gaussian,
                              std::vector<VectorTap>& taps)
    {
        double sum = 0.;
        for (std::size_t i = 0; i < taps.size(); ++i) {
            sum += taps[i].w;
        }
        if ( !(sum > 0.) ) {
            taps.clear();
            const VectorTap t = {0, 0, 1.};
            taps.push_back(t);

            return;
        }
        for (std::size_t i = 0; i < taps.size(); ++i) {
            taps[i].w /= sum;
        }
        if (gaussian) {
            taps.erase( std::remove_if( taps.begin(), taps.end(), [](const VectorTap& t) { return t.w < kMinGaussianWeight; } ),
                        taps.end() );
        }
    }
};

// one of the two channels of the vectors
struct VectorChannel
{
    const Image* img;
    int index;
    double constant; // without an image

    VectorChannel() : img(NULL), index(0), constant(0.) {}

    // the value at (x, y), at any depth (a host without multiple clip depths gives the UV input the depth
    // of the Source): integer depths are normalised to [0, 1], as OFX images are. Outside of the image, the
    // value of its nearest pixel: the edge is repeated
    double get(int x,
               int y) const
    {
        if (!img) {
            return constant;
        }
        const OfxRectI& b = img->getBounds();
        if ( (b.x2 <= b.x1) || (b.y2 <= b.y1) ) {
            return 0.;
        }
        x = (std::max)( b.x1, (std::min)(x, b.x2 - 1) );
        y = (std::max)( b.y1, (std::min)(y, b.y2 - 1) );
        const void* p = img->getPixelAddress(x, y);
        if (!p) {
            return 0.;
        }
        switch ( img->getPixelDepth() ) {
        case eBitDepthUByte:
            return ( (const unsigned char*)p )[index] / 255.;
        case eBitDepthUShort:
            return ( (const unsigned short*)p )[index] / 65535.;
        case eBitDepthFloat:
            return ( (const float*)p )[index];
        default:
            return 0.;
        }
    }
};

class VectorBlurProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask
    VectorChannel _u, _v, _alpha;
    VectorBlurSettings _s;
    bool _process[4];
    OfxRectI _scatterArea; // the Source within the format, in pixels: the pixels that move
    OfxRectI _format; // the format, in pixels, where the segments are cut at the edges
    int _reachDown, _reachUp; // the segments of the Source go from y + _reachDown to y + _reachUp at most
    // Blur UV: the blurred vectors (before Motion Amount) of the pixels of _fieldBounds, row by row
    OfxRectI _fieldBounds;
    std::vector<float> _fieldU, _fieldV;

public:
    VectorBlurProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _reachDown(0)
        , _reachUp(0)
    {
        _scatterArea.x1 = _scatterArea.y1 = _scatterArea.x2 = _scatterArea.y2 = 0;
        _format = _scatterArea;
        _fieldBounds = _scatterArea;
        _alpha.constant = 1.;
        std::fill(_process, _process + 4, true);
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const VectorChannel& u,
                   const VectorChannel& v,
                   const VectorChannel& alpha,
                   const VectorBlurSettings& s,
                   double mix)
    {
        _u = u;
        _v = v;
        _alpha = alpha;
        _s = s;
        _mix = mix;
    }

    void setProcess(bool r,
                    bool g,
                    bool b,
                    bool a)
    {
        _process[0] = r;
        _process[1] = g;
        _process[2] = b;
        _process[3] = a;
    }

    void setRoDs(const OfxRectI& scatterArea,
                 const OfxRectI& format)
    {
        _scatterArea = scatterArea;
        _format = format;
    }

protected:
    // Runs once per render call, before the threads: Blur UV blurs the vectors of the whole Source (each band of
    // rows needs the blurred vectors of rows that other bands own), and the blur measures how far up and down the
    // segments go.
    void preProcess() OVERRIDE FINAL
    {
        _reachDown = _reachUp = 0;
        _fieldU.clear();
        _fieldV.clear();
        _fieldBounds.x1 = _fieldBounds.y1 = _fieldBounds.x2 = _fieldBounds.y2 = 0;
        if (!_srcImg) {
            return;
        }
        const OfxRectI b = scatterBounds();
        if (_s.blurUV != eBlurUVNone) {
            blurVectors(b);
        }
        if (!_s.outputUVs) {
            measureRowReach(b);
        }
    }

    // How far a segment may reach beyond the pixels it covers: one pixel, because the other axis is shared
    // between two pixels, and one more for the 3 by 3 spread of Soft Lines.
    int reachMargin() const
    {
        return _s.softLines ? 3 : 2;
    }

    // how far up and down the segments of the pixels of b go, so that each band of rows (one per thread) only
    // reads the rows of the Source that may reach it
    void measureRowReach(const OfxRectI& b)
    {
        const double t0 = _s.offset;
        const double t1 = t0 + 1.;
        double lo = 0., hi = 0.;
        for (int y = b.y1; y < b.y2; ++y) {
            for (int x = b.x1; x < b.x2; ++x) {
                double u, v;
                splatVector(x, y, &u, &v);
                lo = (std::min)( lo, (std::min)(t0 * v, t1 * v) );
                hi = (std::max)( hi, (std::max)(t0 * v, t1 * v) );
            }
        }
        const int margin = reachMargin();
        _reachDown = (int)std::floor( (std::max)(lo, (double)-_s.reach) ) - margin;
        _reachUp = (int)std::ceil( (std::min)(hi, (double)_s.reach) ) + margin;
    }

    // the index of the pixel (x, y) in the row-by-row pixels of b
    static std::size_t indexIn(const OfxRectI& b,
                               int x,
                               int y)
    {
        return (std::size_t)(y - b.y1) * (std::size_t)(b.x2 - b.x1) + (std::size_t)(x - b.x1);
    }

    // The vector of the pixel (x, y) of the UV input, plus UV Offset, before Motion Amount, divided by its alpha
    // (UV Alpha: the vectors are premultiplied by it), or 0 where the alpha is 0 or below. Finite, and within the
    // range of floats.
    void rawVector(int x,
                   int y,
                   double* u,
                   double* v) const
    {
        const double a = _alpha.get(x, y);
        *u = _u.get(x, y) + _s.constantX;
        *v = _v.get(x, y) + _s.constantY;
        if (a > 0.) {
            *u /= a;
            *v /= a;
        } else {
            *u = *v = 0.;
        }
        if ( !std::isfinite(*u) || !std::isfinite(*v) ) {
            *u = *v = 0.;
        }
        *u = clampToFloatRange(*u);
        *v = clampToFloatRange(*v);
    }

    // the same, blurred by Blur UV within _fieldBounds
    void uvVector(int x,
                  int y,
                  double* u,
                  double* v) const
    {
        if ( !_fieldU.empty() && (_fieldBounds.x1 <= x) && (x < _fieldBounds.x2) && (_fieldBounds.y1 <= y) &&
             (y < _fieldBounds.y2) ) {
            const std::size_t i = indexIn(_fieldBounds, x, y);
            *u = _fieldU[i];
            *v = _fieldV[i];

            return;
        }
        rawVector(x, y, u, v);
    }

    // what the pixels of the field receive from the others while Blur UV spreads the vectors: the sums of the
    // weighted vectors, and of the weights
    struct FieldSums
    {
        std::vector<double> u, v, weight;
    };

    // Blur UV: each pixel of b spreads its vector along the shutter's part of itself, uniform weights that sum to
    // 1 or linear ones (see linearTaps); each pixel gets the mean of what it receives (its own vector if it
    // receives nothing). This runs in preProcess, on one thread, over the whole Source within the format, for
    // each render call: it keeps five doubles per pixel and costs the length of the vectors per pixel.
    void blurVectors(const OfxRectI& b)
    {
        const int width = b.x2 - b.x1;
        const int height = b.y2 - b.y1;
        if ( (width <= 0) || (height <= 0) ) {
            return;
        }
        const std::size_t n = (std::size_t)width * height;
        std::vector<double> u(n), v(n);
        for (int y = b.y1; y < b.y2; ++y) {
            for (int x = b.x1; x < b.x2; ++x) {
                const std::size_t i = indexIn(b, x, y);
                rawVector(x, y, &u[i], &v[i]);
            }
        }
        FieldSums sums;
        sums.u.assign(n, 0.);
        sums.v.assign(n, 0.);
        sums.weight.assign(n, 0.);
        std::vector<VectorTap> taps;
        for (int y = b.y1; y < b.y2; ++y) {
            if ( _effect.abort() ) {
                return;
            }
            for (int x = b.x1; x < b.x2; ++x) {
                const std::size_t i = indexIn(b, x, y);
                blurUVTaps(u[i], v[i], taps);
                spreadVector(b, x, y, u[i], v[i], taps, sums);
            }
        }
        _fieldU.resize(n);
        _fieldV.resize(n);
        // (means of values within the range of floats)
        for (std::size_t i = 0; i < n; ++i) {
            _fieldU[i] = toFloat( (sums.weight[i] > 0.) ? sums.u[i] / sums.weight[i] : u[i] );
            _fieldV[i] = toFloat( (sums.weight[i] > 0.) ? sums.v[i] / sums.weight[i] : v[i] );
        }
        _fieldBounds = b;
    }

    // Blur UV: the pixels over which the vector (u, v) (before Motion Amount) is spread, in pixels of the rendered
    // image, with U divided by the pixel aspect ratio as in the blur, so that the field follows the same geometry
    // for the result and the UVs output. Invert UV spreads it the other way along itself; the vector keeps its
    // value.
    void blurUVTaps(double u,
                    double v,
                    std::vector<VectorTap>& taps) const
    {
        const double su = u * _s.geomX;
        const double sv = v * _s.geomY;
        const double du = _s.invert ? -su : su;
        const double dv = _s.invert ? -sv : sv;
        if (_s.blurUV == eBlurUVLinear) {
            _s.linearTaps(du, dv, taps);
        } else {
            _s.tapsFrom(du, dv, _s.offset, false, taps);
        }
    }

    // Blur UV: the pixel (x, y) of b adds its vector (u, v) to the pixels of its taps. With Soft Lines, each tap is
    // spread over the 3 by 3 pixels around it, as in the blur, the still pixels too, whatever Blur Inside is: Blur
    // Inside applies to the colours only.
    void spreadVector(const OfxRectI& b,
                      int x,
                      int y,
                      double u,
                      double v,
                      const std::vector<VectorTap>& taps,
                      FieldSums& sums) const
    {
        const int soft = _s.softLines ? 1 : 0;
        for (std::size_t t = 0; t < taps.size(); ++t) {
            for (int oy = -soft; oy <= soft; ++oy) {
                for (int ox = -soft; ox <= soft; ++ox) {
                    const int tx = x + taps[t].dx + ox;
                    const int ty = y + taps[t].dy + oy;
                    if ( (tx < b.x1) || (b.x2 <= tx) || (ty < b.y1) || (b.y2 <= ty) ) {
                        continue;
                    }
                    const std::size_t j = indexIn(b, tx, ty);
                    sums.u[j] += taps[t].w * u;
                    sums.v[j] += taps[t].w * v;
                    sums.weight[j] += taps[t].w;
                }
            }
        }
    }

    // the pixels of the Source image that splat, those within the format
    OfxRectI scatterBounds() const
    {
        OfxRectI b = {0, 0, 0, 0};
        if ( !_srcImg || !Coords::rectIntersection(_srcImg->getBounds(), _scatterArea, &b) ) {
            b.x1 = b.y1 = b.x2 = b.y2 = 0;
        }

        return b;
    }

    // the vector the pixel (x, y) of the Source moves along (plus UV Offset, divided by its alpha, then times
    // Motion Amount). A pixel of alpha 0 or below does not move.
    void splatVector(int x,
                     int y,
                     double* u,
                     double* v) const
    {
        uvVector(x, y, u, v);
        *u *= _s.scaleX;
        *v *= _s.scaleY;
        if ( !std::isfinite(*u) || !std::isfinite(*v) ) {
            *u = *v = 0.;
        }
    }

    // how a segment is cut at the edges of the format
    struct EdgeCut
    {
        double factor; // the factor of the weights
        bool alongX; // the axis the segment follows most
        double m0, m1; // the segment along it, from the pixel
        double lo, hi; // the cut along it, from the pixel
        bool cut; // the segment goes beyond the cut

        // the part of the piece of the segment in the pixel k of the axis that is within the cut (0 to 1)
        double within(int k) const
        {
            const double p0 = (std::max)(k - 0.5, m0);
            const double p1 = (std::min)(k + 0.5, m1);
            if ( !(p1 > p0) ) {
                return 0.;
            }

            return (std::max)( 0., (std::min)(p1, hi) - (std::max)(p0, lo) ) / (p1 - p0);
        }
    };

    // A segment that goes beyond the format is cut at its edges, along both axes: its taps beyond the cut are
    // left out, and its weights are divided by what is left of them (each tap weighs by the part of its piece
    // of the segment within the format), so that they sum to 1 over the cut segment. The cut is an interval of
    // the axis the segment follows most: where the segment is within the format along that axis and along the
    // other one.
    EdgeCut edgeCut(int x,
                    int y,
                    double u,
                    double v,
                    const std::vector<VectorTap>& taps) const
    {
        EdgeCut e;
        e.factor = 1.;
        e.cut = false;
        const VectorBlurSettings::Segment seg = _s.segment(u, v, _s.offset);
        e.alongX = seg.alongX;
        e.m0 = seg.m0;
        e.m1 = seg.m1;
        e.lo = e.m0;
        e.hi = e.m1;
        if ( !(e.m1 - e.m0 > 1e-9) || taps.empty() ) {
            return e;
        }
        const int n = e.alongX ? (_format.x2 - _format.x1) : (_format.y2 - _format.y1);
        const double centre = 0.5 + (e.alongX ? (x - _format.x1) : (y - _format.y1));
        e.lo = -centre;
        e.hi = n - centre;
        // the other axis: the segment moves along it by slope per pixel of the main axis
        const double slope = seg.slope;
        const int nOther = e.alongX ? (_format.y2 - _format.y1) : (_format.x2 - _format.x1);
        const double centreOther = 0.5 + (e.alongX ? (y - _format.y1) : (x - _format.x1));
        const double loOther = -centreOther;
        const double hiOther = nOther - centreOther;
        // (only the pixels of the format splat, so the pixel itself is within the cut on both axes)
        if (slope != 0.) {
            const double a = loOther / slope;
            const double b = hiOther / slope;
            e.lo = (std::max)( e.lo, (std::min)(a, b) );
            e.hi = (std::min)( e.hi, (std::max)(a, b) );
        }
        e.cut = (e.m0 < e.lo) || (e.hi < e.m1);
        if (!e.cut) {
            return e;
        }
        double sum = 0., within = 0.;
        for (std::size_t i = 0; i < taps.size(); ++i) {
            const int k = e.alongX ? taps[i].dx : taps[i].dy;
            const double piece = (std::min)(k + 0.5, e.m1) - (std::max)(k - 0.5, e.m0);
            if ( !(piece > 0.) ) {
                continue;
            }
            sum += taps[i].w;
            within += taps[i].w * e.within(k);
        }
        if (within > 1e-12) {
            e.factor = sum / within;
        }

        return e;
    }
};

template <class PIX, int nComponents, int maxValue>
class VectorBlurProcessor
    : public VectorBlurProcessorBase
{
public:
    VectorBlurProcessor(ImageEffect &instance)
        : VectorBlurProcessorBase(instance)
    {
    }

private:
    // the components that are not processed are those of the Source (alpha is the only one of an Alpha image)
    void keepUnprocessed(int x,
                         int y,
                         PIX* dstPix) const
    {
        for (int c = 0; c < nComponents; ++c) {
            if (!_process[nComponents == 1 ? 3 : c]) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                dstPix[c] = srcPix ? srcPix[c] : PIX();
            }
        }
    }

    // One band of rows of the output: black without a Source, the vectors for the UVs output, else the blur.
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        OfxRectI bounds = {0, 0, 0, 0};
        if (_srcImg) {
            bounds = _srcImg->getBounds();
        }
        if ( !_srcImg || (bounds.x2 <= bounds.x1) || (bounds.y2 <= bounds.y1) ) {
            fillBlack(procWindow);

            return;
        }
        if (_s.outputUVs) {
            uvs(procWindow);
        } else {
            scatter( procWindow, scatterBounds() );
        }
    }

    // without a Source image: black, mixed with the (missing) Source and masked as usual
    void fillBlack(const OfxRectI& procWindow)
    {
        float black[nComponents];
        std::fill(black, black + nComponents, 0.f);
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                ofxsMaskMix<PIX, nComponents, maxValue, true>(black, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix,
                                                              _maskFringe, MaskClampEnum::eMaskClampWeight);
            }
        }
    }

    // the vectors (plus UV Offset, divided by the alpha above 0, else 0) in the first two components, 0 in the
    // others; Motion Amount does not apply
    void uvs(const OfxRectI& procWindow)
    {
        float tmpPix[nComponents];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                double u, v;
                uvVector(x, y, &u, &v);
                std::fill(tmpPix, tmpPix + nComponents, 0.f);
                if (nComponents >= 2) {
                    tmpPix[0] = toFloat(u);
                    tmpPix[1] = toFloat(v);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix,
                                                              _maskFringe, MaskClampEnum::eMaskClampWeight);
                keepUnprocessed(x, y, dstPix);
            }
        }
    }

    // The sums that the pixels of the window receive, row by row: nComponents weighted components, then the
    // sum of the weights.
    static constexpr int kAccStride = nComponents + 1;

    // The blur: every pixel of the Source (within the format) whose segment may reach the window adds its colour,
    // weighted, to the pixels of its segment there (splatPixel); then each pixel of the window is the weighted mean
    // of what it received (writeScatterResult). Only the rows of the Source that may reach the window are read (see
    // measureRowReach).
    void scatter(const OfxRectI& procWindow,
                 const OfxRectI& bounds)
    {
        const int width = procWindow.x2 - procWindow.x1;
        const int height = procWindow.y2 - procWindow.y1;
        std::vector<double> acc( (std::size_t)width * height * kAccStride, 0. );
        std::vector<VectorTap> taps;
        const int yStart = (std::max)(bounds.y1, procWindow.y1 - _reachUp);
        const int yEnd = (std::min)(bounds.y2, procWindow.y2 - _reachDown);
        for (int y = yStart; y < yEnd; y++) {
            if ( _effect.abort() ) {
                return;
            }
            const PIX *srcPix = (const PIX *)_srcImg->getPixelAddress(bounds.x1, y);
            if (!srcPix) {
                continue;
            }
            for (int x = bounds.x1; x < bounds.x2; x++, srcPix += nComponents) {
                double u, v;
                splatVector(x, y, &u, &v);
                if ( reachesWindow(x, y, u, v, procWindow) ) {
                    splatPixel(x, y, u, v, srcPix, procWindow, taps, acc);
                }
            }
        }
        writeScatterResult(procWindow, acc);
    }

    // may the segment of the pixel (x, y), of vector (u, v), reach the window? (with the margin of reachMargin)
    bool reachesWindow(int x,
                       int y,
                       double u,
                       double v,
                       const OfxRectI& procWindow) const
    {
        const double t0 = _s.offset;
        const double t1 = t0 + 1.;
        const double ax = (std::max)( (double)-_s.reach, (std::min)(t0 * u, t1 * u) );
        const double bx = (std::min)( (double)_s.reach, (std::max)(t0 * u, t1 * u) );
        const double ay = (std::max)( (double)-_s.reach, (std::min)(t0 * v, t1 * v) );
        const double by = (std::min)( (double)_s.reach, (std::max)(t0 * v, t1 * v) );
        const int margin = reachMargin();

        return !( (x + bx + margin < procWindow.x1) || (x + ax - margin >= procWindow.x2) ||
                  (y + by + margin < procWindow.y1) || (y + ay - margin >= procWindow.y2) );
    }

    // The pixel (x, y) of the Source, of colour srcPix and vector (u, v), adds its colour to the pixels of its
    // segment within the window, each weighted by its tap. Where the segment leaves the format, the taps beyond
    // the edge are left out and the others weigh more (edgeCut). Soft Lines spreads each tap over the 3 by 3 pixels
    // around it, a ninth of its weight each (a still pixel too, with Blur Inside).
    void splatPixel(int x,
                    int y,
                    double u,
                    double v,
                    const PIX* srcPix,
                    const OfxRectI& procWindow,
                    std::vector<VectorTap>& taps,
                    std::vector<double>& acc) const
    {
        const int width = procWindow.x2 - procWindow.x1;
        const int height = procWindow.y2 - procWindow.y1;
        _s.taps(u, v, taps);
        const EdgeCut edge = edgeCut(x, y, u, v, taps);
        const int soft = _s.spreads(u, v) ? 1 : 0;
        const double share = soft ? edge.factor / 9. : edge.factor;
        for (std::size_t i = 0; i < taps.size(); ++i) {
            const double tapWeight = taps[i].w * share *
                                     ( edge.cut ? edge.within(edge.alongX ? taps[i].dx : taps[i].dy) : 1. );
            if ( !(tapWeight > 0.) ) {
                continue;
            }
            for (int oy = -soft; oy <= soft; ++oy) {
                for (int ox = -soft; ox <= soft; ++ox) {
                    const int dx = x + taps[i].dx + ox - procWindow.x1;
                    const int dy = y + taps[i].dy + oy - procWindow.y1;
                    if ( (dx < 0) || (width <= dx) || (dy < 0) || (height <= dy) ) {
                        continue;
                    }
                    double* a = &acc[( (std::size_t)dy * width + dx ) * kAccStride];
                    for (int c = 0; c < nComponents; ++c) {
                        a[c] += tapWeight * srcPix[c];
                    }
                    a[nComponents] += tapWeight;
                }
            }
        }
    }

    // Each pixel of the window gets what it received. A pixel of the format outside the Source counts as a still
    // black pixel of weight 1. Normalize divides by the sum of the weights; with it, a hole of the format (a pixel
    // that no segment reaches) keeps the Source (hole fill). Then the mix and the mask apply.
    void writeScatterResult(const OfxRectI& procWindow,
                            const std::vector<double>& acc)
    {
        const int width = procWindow.x2 - procWindow.x1;
        float tmpPix[nComponents];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            const double* a = &acc[(std::size_t)(y - procWindow.y1) * width * kAccStride];
            const bool rowOutside = (y < _scatterArea.y1) || (y >= _scatterArea.y2);
            const bool rowInFormat = (_format.y1 <= y) && (y < _format.y2);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents, a += kAccStride) {
                const bool inFormat = rowInFormat && (_format.x1 <= x) && (x < _format.x2);
                const bool still = inFormat && ( rowOutside || (x < _scatterArea.x1) || (x >= _scatterArea.x2) );
                const double w = a[nComponents] + (still ? 1. : 0.);
                const PIX* srcPix = NULL;
                if ( _s.normalize && !(w > 0.) && inFormat ) {
                    srcPix = (const PIX *)_srcImg->getPixelAddress(x, y);
                }
                const double div = (_s.normalize && w > 0.) ? 1. / w : 1.;
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = srcPix ? (float)srcPix[c] : (float)(a[c] * div);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix,
                                                              _maskFringe, MaskClampEnum::eMaskClampWeight);
                keepUnprocessed(x, y, dstPix);
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class VectorBlurPlugin
    : public MultiPlane::MultiPlaneEffect
{
public:

    /** @brief ctor */
    VectorBlurPlugin(OfxImageEffectHandle handle)
        : MultiPlane::MultiPlaneEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _uvClip(NULL)
        , _maskClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert(_dstClip);
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert(_srcClip);
        _uvClip = fetchClip(kClipUV);
        assert(_uvClip);
        _maskClip = fetchClip("Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _process = ofxsProcessFetchParams(*this);
        assert(_process.r && _process.g && _process.b && _process.a);
        _channelU = fetchChoiceParam(kParamChannelU);
        _channelV = fetchChoiceParam(kParamChannelV);
        _alpha = fetchChoiceParam(kParamAlpha);
        assert(_channelU && _channelV && _alpha);
        if (gIsMultiPlaneV2) {
            // each menu keeps its selected option when the input loses that layer (keepMissingOption): the render then
            // fails, rather than reading the option that the host selects in its place (Natron 2.6 selects the default)
            FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
            args.dependsClips.push_back(_uvClip);
            fetchDynamicMultiplaneChoiceParameter(kParamChannelU, args);
            fetchDynamicMultiplaneChoiceParameter(kParamChannelV, args);
            fetchDynamicMultiplaneChoiceParameter(kParamAlpha, args);
            onAllParametersFetched();
        }
        _presets = fetchChoiceParam(kParamPresets);
        _blurInside = fetchBooleanParam(kParamBlurInside);
        assert(_presets && _blurInside);
        _output = fetchChoiceParam(kParamOutput);
        _blurUV = fetchChoiceParam(kParamBlurUV);
        _invertUV = fetchBooleanParam(kParamInvertUV);
        _constant = fetchDouble2DParam(kParamUVOffset);
        _blurType = fetchChoiceParam(kParamBlurType);
        _scale = fetchDouble2DParam(kParamMotionAmount);
        _falloff = fetchDoubleParam(kParamMotionFalloff);
        _offset = fetchDoubleParam(kParamShutterOffset);
        _growRoD = fetchDouble2DParam(kParamGrowRoD);
        _softLines = fetchBooleanParam(kParamSoftLines);
        _normalize = fetchBooleanParam(kParamNormalize);
        assert(_blurUV && _softLines);
        assert(_output && _invertUV && _constant && _blurType && _scale && _falloff && _offset && _growRoD && _normalize);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        assert(_mix && _maskInvert && _maskFringe);
        updateEnabled();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief clear a failed render's error: connecting another UV input may fix "Cannot find the channels..." */
    virtual void changedClip(const InstanceChangedArgs &args,
                             const std::string &clipName) OVERRIDE FINAL
    {
        clearPersistentMessage();
        MultiPlane::MultiPlaneEffect::changedClip(args, clipName);
    }
#ifdef OFX_EXTENSIONS_NUKE
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
#endif

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(VectorBlurProcessorBase &, const RenderArguments &args);

    // the channels of the vectors and their alpha, from the UV input (see setupAndProcess)
    void fetchVectorChannels(const RenderArguments &args, std::vector<std::unique_ptr<Image> >& images,
                             std::array<VectorChannel, 3>& channels);
    void fetchChannelsInPlanes(const RenderArguments &args, std::vector<std::unique_ptr<Image> >& images,
                               std::array<VectorChannel, 3>& channels);
    void fetchChannelsRGBA(double time, std::vector<std::unique_ptr<Image> >& images,
                           std::array<VectorChannel, 3>& channels);

    VectorBlurSettings renderSettings(double time, const OfxPointD& renderScale, double par) const;

    // the regions of the Source, in pixels of the rendered image (empty without a Source)
    struct PixelRegions
    {
        OfxRectI scatterArea; // the Source within the format: the pixels that move
        OfxRectI format; // the format, where the segments are cut at the edges
        int reach; // the longest segment, in pixels along an axis (1 without a Source, as in VectorBlurSettings)

        PixelRegions() : reach(1)
        {
            scatterArea.x1 = scatterArea.y1 = scatterArea.x2 = scatterArea.y2 = 0;
            format = scatterArea;
        }
    };

    PixelRegions pixelRegions(double time, const OfxPointD& renderScale, double par) const;

    // the region of definition of the output (false without a Source), see getRegionOfDefinition
    bool getRoD(double time, OfxRectD* rod) const;

    // can a pixel move? (a UV input or a UV Offset along an axis whose Motion Amount is not 0)
    bool somethingMoves(double time) const
    {
        const OfxPointD scale = _scale->getValueAtTime(time);
        const OfxPointD constant = _constant->getValueAtTime(time);
        const bool uvConnected = _uvClip && _uvClip->isConnected();

        return ( (scale.x != 0.) && (uvConnected || (constant.x != 0.)) ) ||
               ( (scale.y != 0.) && (uvConnected || (constant.y != 0.)) );
    }

    void updateEnabled()
    {
        _falloff->setEnabled( (BlurTypeEnum)_blurType->getValue() == eBlurTypeGaussian );
        _invertUV->setEnabled( (BlurUVEnum)_blurUV->getValue() != eBlurUVNone );
        _blurInside->setEnabled( _softLines->getValue() );
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_uvClip;
    Clip *_maskClip;
    OfxsProcessParams _process; // R, G, B and A (ofxsProcessDescribeParams)
    ChoiceParam *_channelU;
    ChoiceParam *_channelV;
    ChoiceParam *_alpha;
    ChoiceParam *_presets;
    BooleanParam *_blurInside;
    ChoiceParam *_output;
    ChoiceParam *_blurUV;
    BooleanParam *_invertUV;
    BooleanParam *_softLines;
    ChoiceParam *_blurType;
    DoubleParam *_falloff;
    Double2DParam *_scale;
    Double2DParam *_constant;
    DoubleParam *_offset;
    Double2DParam *_growRoD;
    BooleanParam *_normalize;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
};

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

/* set up and run a processor */
void
VectorBlurPlugin::setupAndProcess(VectorBlurProcessorBase &processor,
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
        if ( ( src->getPixelDepth() != dstBitDepth) || ( src->getPixelComponents() != dstComponents) ) {
            setPersistentMessage(Message::eMessageError, "", "OFX Host gave an input image with wrong depth or components");
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    std::vector<std::unique_ptr<Image> > images; // the images of the UV input, deleted at the end of the render
    std::array<VectorChannel, 3> channels;
    fetchVectorChannels(args, images, channels);

    const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
# ifndef NDEBUG
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
# endif
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time) );
    }

    // the vectors are in pixels of the full image, with square pixels
    const double par = (_srcClip && _srcClip->isConnected()) ? Coords::parOrOne( _srcClip->getPixelAspectRatio() ) : 1.;
    VectorBlurSettings s = renderSettings(time, args.renderScale, par);
    const PixelRegions regions = src.get() ? pixelRegions(time, args.renderScale, par) : PixelRegions();
    s.reach = regions.reach;
    processor.setRoDs(regions.scatterArea, regions.format);
    const OfxsProcessChannels process = _process.atTime(time);
    processor.setProcess(process.r, process.g, process.b, process.a);
    processor.setValues( channels[0], channels[1], channels[2], s, _mix->getValueAtTime(time) );
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // VectorBlurPlugin::setupAndProcess

// The two channels of the vectors (U Channel, V Channel), and the alpha they are premultiplied by (UV Alpha).
// Without a UV input, the channel choices are ignored (even the constant 1): the vectors are 0 and the alpha 1,
// as in isIdentity and getRegionOfDefinition. The images fetched go into images, which owns them.
void
VectorBlurPlugin::fetchVectorChannels(const RenderArguments &args,
                                      std::vector<std::unique_ptr<Image> >& images,
                                      std::array<VectorChannel, 3>& channels)
{
    channels[2].constant = 1.;
    if ( !_uvClip || !_uvClip->isConnected() ) {
        return;
    }
    if (gIsMultiPlaneV2) {
        fetchChannelsInPlanes(args, images, channels);
    } else {
        fetchChannelsRGBA(args.time, images, channels);
    }
# ifndef NDEBUG
    for (int i = 0; i < 3; ++i) {
        if (channels[i].img) {
            checkBadRenderScaleOrField(channels[i].img, args);
        }
    }
# endif
}

// a host with multiple planes: each channel may be in any plane of the UV input (each plane is fetched once)
void
VectorBlurPlugin::fetchChannelsInPlanes(const RenderArguments &args,
                                        std::vector<std::unique_ptr<Image> >& images,
                                        std::array<VectorChannel, 3>& channels)
{
    const double time = args.time;
    ChoiceParam* const params[3] = {_channelU, _channelV, _alpha};
    std::map<std::string, Image*> fetched;
    for (int i = 0; i < 3; ++i) {
        Clip* clip = 0;
        MultiPlane::ImagePlaneDesc plane;
        int index = -1;
        const MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(time, params[i]->getName(), &clip, &plane, &index);
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
            setPersistentMessage(Message::eMessageError, "", kMessageMissingChannels);
            throwSuiteStatusException(kOfxStatFailed);
        }
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant0) {
            channels[i].constant = 0.;
        } else if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant1) {
            channels[i].constant = 1.;
        } else if ( (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane) &&
                    (plane.getNumComponents() > 0) && clip && clip->isConnected() ) {
            Image* img = 0;
            std::map<std::string, Image*>::iterator found = fetched.find( plane.getPlaneID() );
            if ( found != fetched.end() ) {
                img = found->second;
            } else {
#ifdef OFX_EXTENSIONS_NUKE
                img = clip->fetchImagePlane( time, args.renderView, plane.getPlaneID().c_str() );
#else
                img = clip->fetchImage(time);
#endif
                if (img) {
                    fetched[plane.getPlaneID()] = img;
                    images.emplace_back(img);
                }
            }
            channels[i].constant = 0.;
            if ( img && (index >= 0) && ( index < img->getPixelComponentCount() ) ) {
                channels[i].img = img;
                channels[i].index = index;
            }
        }
    }
}

// a host without multiple planes: each channel is R, G, B, A, 0 or 1 of the UV input
void
VectorBlurPlugin::fetchChannelsRGBA(double time,
                                    std::vector<std::unique_ptr<Image> >& images,
                                    std::array<VectorChannel, 3>& channels)
{
    ChoiceParam* const params[3] = {_channelU, _channelV, _alpha};
    Image* img = _uvClip->fetchImage(time);
    if (img) {
        images.emplace_back(img);
    }
    for (int i = 0; i < 3; ++i) {
        const int option = params[i]->getValueAtTime(time);
        channels[i].constant = (option == 5) ? 1. : 0.;
        // the A of an Alpha image is its only component, which R, G and B are not
        const int nComps = img ? img->getPixelComponentCount() : 0;
        const int index = (nComps == 1) ? (option == 3 ? 0 : -1) : option;
        if ( img && (0 <= index) && (index < 4) && (index < nComps) ) {
            channels[i].img = img;
            channels[i].index = index;
        }
    }
}

// the params at time, as the processor uses them: the vectors are scaled to pixels of the rendered image
VectorBlurSettings
VectorBlurPlugin::renderSettings(double time,
                                 const OfxPointD& renderScale,
                                 double par) const
{
    VectorBlurSettings s;
    const OfxPointD scale = _scale->getValueAtTime(time);
    s.scaleX = scale.x * renderScale.x / par;
    s.scaleY = scale.y * renderScale.y;
    const OfxPointD constant = _constant->getValueAtTime(time);
    s.constantX = constant.x;
    s.constantY = constant.y;
    s.offset = _offset->getValueAtTime(time);
    s.gaussian = (BlurTypeEnum)_blurType->getValueAtTime(time) == eBlurTypeGaussian;
    s.falloff = (std::max)( 0., _falloff->getValueAtTime(time) );
    s.normalize = _normalize->getValueAtTime(time);
    s.outputUVs = (OutputEnum)_output->getValueAtTime(time) == eOutputUVs;
    // Blur UV spreads the vectors in pixels of the rendered image, U divided by the pixel aspect ratio as in the
    // blur, for the result and the UVs output alike
    s.geomX = renderScale.x / par;
    s.geomY = renderScale.y;
    s.blurUV = (BlurUVEnum)_blurUV->getValueAtTime(time);
    s.invert = (s.blurUV != eBlurUVNone) && _invertUV->getValueAtTime(time);
    s.softLines = _softLines->getValueAtTime(time);
    s.blurInside = _blurInside->getValueAtTime(time);

    return s;
}

// The Source's regions in pixels of the rendered image: the format, where the segments are cut at the edges,
// the Source within it (the pixels that move), and the longest segment.
VectorBlurPlugin::PixelRegions
VectorBlurPlugin::pixelRegions(double time,
                               const OfxPointD& renderScale,
                               double par) const
{
    PixelRegions r;
    OfxRectI srcRodPixel = {0, 0, 0, 0};
    const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    Coords::toPixelEnclosing(srcRod, renderScale, par, &srcRodPixel);
    // a segment longer than the picture adds nothing (in double: an infinite RoD would overflow an int)
    const double size = ( (double)srcRodPixel.x2 - srcRodPixel.x1 ) + ( (double)srcRodPixel.y2 - srcRodPixel.y1 ) + 2.;
    r.reach = (int)(std::min)(size, kMaxReachPixels);
    Coords::toPixelNearest(Coords::clipFormatCanonical(_srcClip, *this), renderScale, par, &r.format);
    if ( !Coords::rectIntersection(srcRodPixel, r.format, &r.scatterArea) ) {
        r.scatterArea.x1 = r.scatterArea.y1 = r.scatterArea.x2 = r.scatterArea.y2 = 0;
    }

    return r;
}

// the internal render function
template <int nComponents>
void
VectorBlurPlugin::renderInternal(const RenderArguments &args,
                                 BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        VectorBlurProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        VectorBlurProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        VectorBlurProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
VectorBlurPlugin::render(const RenderArguments &args)
{
    // the error of a previous render: this render sets it again if it still holds
    clearPersistentMessage();
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    const int dstComponentCount  = _dstClip->getPixelComponentCount();

    assert( kSupportsMultipleClipPARs   || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    switch (dstComponentCount) {
    case 4:
        renderInternal<4>(args, dstBitDepth);
        break;
    case 3:
        renderInternal<3>(args, dstBitDepth);
        break;
    case 2:
        renderInternal<2>(args, dstBitDepth);
        break;
    case 1:
        renderInternal<1>(args, dstBitDepth);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

bool
VectorBlurPlugin::isIdentity(const IsIdentityArguments &args,
                             Clip * &identityClip,
                             double & /*identityTime*/,
                             int& /*view*/,
                             std::string& /*plane*/)
{
    const double time = args.time;

    const OfxsProcessChannels process = _process.atTime(time);
    const bool processed = process.r || process.g || process.b || process.a;
    if ( !processed || (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) ) {
        identityClip = _srcClip;

        return true;
    }
    if ( (OutputEnum)_output->getValueAtTime(time) == eOutputUVs ) {
        return false;
    }
    // Soft Lines with Blur Inside spreads every pixel, still ones too
    if ( _softLines->getValueAtTime(time) && _blurInside->getValueAtTime(time) ) {
        return false;
    }
    // no vector moves a pixel, and the region of definition is the Source's
    if ( !somethingMoves(time) ) {
        OfxRectD rod = {0., 0., 0., 0.};
        const OfxRectD srcRod = ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getRegionOfDefinition(time) : rod;
        if ( !getRoD(time, &rod) || ( (rod.x1 == srcRod.x1) && (rod.y1 == srcRod.y1) && (rod.x2 == srcRod.x2) &&
                                      (rod.y2 == srcRod.y2) ) ) {
            identityClip = _srcClip;

            return true;
        }
    }
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

// The vectors are not known before the render: any pixel of the Source may reach the region, so all of the
// Source and of its vectors are needed.
void
VectorBlurPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                       RegionOfInterestSetter &rois)
{
    const double time = args.time;

    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    if ( Coords::rectIsEmpty(srcRod) ) {
        return;
    }
    rois.setRegionOfInterest(*_srcClip, srcRod);
    if ( _uvClip && _uvClip->isConnected() ) {
        rois.setRegionOfInterest(*_uvClip, srcRod);
    }
}

// the largest growth of the region of definition, in pixels
constexpr double kMaxGrowPixels = 1e5;

static double
growPixels(double v)
{
    return (v > 0. || v < 0.) ? (std::max)( -kMaxGrowPixels, (std::min)(v, kMaxGrowPixels) ) : 0.; // NaN: 0
}

// One axis of the region of definition: the side a of the Source (pixels) moves by shift, and outwards by
// grow, but never inwards; a side at or inside the format side f stays within the format. A negative grow
// moves the side inwards by -grow (and shift does not apply). The side is rounded outwards (the low sides
// down, the high sides up), so that it never cuts the blur.
// side is -1 for x1 or y1, +1 for x2 or y2.
static int
growSide(int a,
         int f,
         int side,
         double shift,
         double grow)
{
    if ( (a <= kOfxFlagInfiniteMin) || (kOfxFlagInfiniteMax <= a) ) {
        return a;
    }
    if (grow < 0.) {
        return (side < 0) ? a + (int)std::floor(-grow) : a - (int)std::floor(-grow);
    }
    if (side < 0) {
        const int b = a + (int)std::floor( (std::min)(0., shift - grow) );

        return (f <= a) ? (std::max)(f, b) : b;
    }
    const int b = a + (int)std::ceil( (std::max)(0., shift + grow) );

    return (a <= f) ? (std::min)(f, b) : b;
}

// the side *a (pixels) goes no further out than the format side f, nor than keep if keep is further
// out (the Source side, where the Source shows through). side is -1 for x1 or y1, +1 for x2 or y2.
static void
clampSide(int* a,
          int f,
          int side,
          int keep)
{
    if ( (*a <= kOfxFlagInfiniteMin) || (kOfxFlagInfiniteMax <= *a) ) {
        return;
    }
    if (side < 0) {
        *a = (std::max)( *a, (std::min)(f, keep) );
    } else {
        *a = (std::min)( *a, (std::max)(f, keep) );
    }
}

// The output is where the Source is, grown by UV Offset (by half its length times Motion Amount on each side,
// moved along it by Shutter Offset, unless the Source covers the format), by Grow RoD, and by one pixel for Soft
// Lines, each side rounded outwards. A side of the Source at or inside the format stays within it. The output
// stays within the format, unless the mix or a mask lets the Source through. A Source entirely outside the
// format draws nothing: the output is empty, or the Source where it shows through. Without a UV input, with UV
// Offset at zero and without Soft Lines, it is the Source's.
bool
VectorBlurPlugin::getRoD(double time,
                         OfxRectD* rod) const
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    *rod = srcRod;
    if ( (OutputEnum)_output->getValueAtTime(time) == eOutputUVs ) {
        return true;
    }
    const OfxPointD constant = _constant->getValueAtTime(time);
    const OfxPointD scale = _scale->getValueAtTime(time);
    // Soft Lines spreads one pixel further (the still pixels only with Blur Inside)
    const double soft = ( _softLines->getValueAtTime(time) &&
                          ( _blurInside->getValueAtTime(time) || somethingMoves(time) ) ) ? 1. : 0.;
    if ( Coords::rectIsEmpty(srcRod) ||
         ( ( !_uvClip || !_uvClip->isConnected() ) && (constant.x == 0.) && (constant.y == 0.) && (soft == 0.) ) ) {
        return true;
    }
    const double par = Coords::parOrOne( _srcClip->getPixelAspectRatio() );
    const OfxPointD rs1 = {1., 1.};
    OfxRectI src, format;
    Coords::toPixelEnclosing(srcRod, rs1, par, &src);
    Coords::toPixelNearest(Coords::clipFormatCanonical(_srcClip, *this), rs1, par, &format);
    const bool covers = (src.x1 <= format.x1) && (src.y1 <= format.y1) && (format.x2 <= src.x2) && (format.y2 <= src.y2);
    const double offset = _offset->getValueAtTime(time);
    const OfxPointD grow = _growRoD->getValueAtTime(time);
    // the vector of UV Offset times Motion Amount, and the growth, in pixels
    const double cx = covers ? 0. : constant.x * scale.x / par;
    const double cy = covers ? 0. : constant.y * scale.y;
    const double shiftX = growPixels( (offset + 0.5) * cx );
    const double shiftY = growPixels( (offset + 0.5) * cy );
    const double growX = growPixels(0.5 * std::abs(cx) + grow.x / par + soft);
    const double growY = growPixels(0.5 * std::abs(cy) + grow.y + soft);
    OfxRectI dst;
    dst.x1 = growSide(src.x1, format.x1, -1, shiftX, growX);
    dst.x2 = growSide(src.x2, format.x2, +1, shiftX, growX);
    dst.y1 = growSide(src.y1, format.y1, -1, shiftY, growY);
    dst.y2 = growSide(src.y2, format.y2, +1, shiftY, growY);
    // the output stays within the format, except where the Source shows through a mix or a mask
    const bool masked = ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected();
    const bool blended = masked || (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) < 1.);
    if ( !( (format.x1 < src.x2) && (src.x1 < format.x2) && (format.y1 < src.y2) && (src.y1 < format.y2) ) ) {
        // a Source entirely outside the format draws nothing (only the pixels within the format move)
        if (!blended) {
            rod->x1 = rod->y1 = rod->x2 = rod->y2 = 0.;
        }

        return true;
    }
    clampSide(&dst.x1, format.x1, -1, blended ? src.x1 : format.x1);
    clampSide(&dst.x2, format.x2, +1, blended ? src.x2 : format.x2);
    clampSide(&dst.y1, format.y1, -1, blended ? src.y1 : format.y1);
    clampSide(&dst.y2, format.y2, +1, blended ? src.y2 : format.y2);
    // the sides that moved, in canonical coordinates
    if (dst.x1 != src.x1) {
        rod->x1 = dst.x1 * par;
    }
    if (dst.x2 != src.x2) {
        rod->x2 = dst.x2 * par;
    }
    if (dst.y1 != src.y1) {
        rod->y1 = dst.y1;
    }
    if (dst.y2 != src.y2) {
        rod->y2 = dst.y2;
    }

    return true;
}

bool
VectorBlurPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                        OfxRectD &rod)
{
    return getRoD(args.time, &rod);
}

void
VectorBlurPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // the output is what the Source is, whatever the UV input is
    if ( _srcClip && _srcClip->isConnected() ) {
        clipPreferences.setClipComponents( *_dstClip, _srcClip->getPixelComponents() );
    }
    // the vectors are best read as float; a host without multiple clip depths gives all the clips one depth
    if ( getImageEffectHostDescription()->supportsMultipleClipDepths ) {
        if ( _srcClip && _srcClip->isConnected() ) {
            clipPreferences.setClipBitDepth( *_dstClip, _srcClip->getPixelDepth() );
        }
        if (_uvClip) {
            clipPreferences.setClipBitDepth(*_uvClip, eBitDepthFloat);
        }
    }
    if (gIsMultiPlaneV2 && _uvClip) {
        MultiPlaneEffect::getClipPreferences(clipPreferences);
    }
}

void
VectorBlurPlugin::changedParam(const InstanceChangedArgs &args,
                               const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    if ( (paramName == kParamBlurType) || (paramName == kParamBlurUV) || (paramName == kParamSoftLines) ) {
        updateEnabled();
    }
    if ( (paramName == kParamPresets) && (args.reason == eChangeUserEdit) ) {
        const int i = _presets->getValueAtTime(args.time);
        if ( (0 <= i) && (i < kNPresets) ) {
            const PresetValues& p = kPresetValues[i];
            EditBlock eb(*this, kParamPresets, EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
            _blurUV->setValue( (int)p.blurUV );
            _constant->setValue(p.offset, p.offset);
            _softLines->setValue(p.softLines);
            _normalize->setValue(p.normalize);
            _blurInside->setValue(true);
        }
    }
    if (gIsMultiPlaneV2) {
        MultiPlaneEffect::changedParam(args, paramName);
    }
}

#ifdef OFX_EXTENSIONS_NUKE
OfxStatus
VectorBlurPlugin::getClipComponents(const ClipComponentsArguments& args,
                                    ClipComponentsSetter& clipComponents)
{
    assert(gIsMultiPlaneV2);

    OfxStatus stat = kOfxStatReplyDefault;
    if (_uvClip) {
        // a channel menu that names a layer that the UV input lacks posts the render's error, as soon as the
        // layer goes missing
        stat = getClipComponentsWithMissingMessage(args, clipComponents, _srcClip, kMessageMissingChannels);
    }

    return stat;
}

#endif

mDeclarePluginFactory(VectorBlurPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
VectorBlurPluginFactory::describe(ImageEffectDescriptor &desc)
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
    desc.setChannelSelector(ePixelComponentNone); // the Source is the colour plane, the vectors have their own selectors
#endif

    gIsMultiPlaneV1 = false;
    gIsMultiPlaneV2 = false;
#if defined(OFX_EXTENSIONS_NUKE)
    gIsMultiPlaneV1 = getImageEffectHostDescription()->isMultiPlanar;
#endif
#if defined(OFX_EXTENSIONS_NUKE) && defined(OFX_EXTENSIONS_NATRON)
    gIsMultiPlaneV2 = getImageEffectHostDescription()->supportsDynamicChoices && gIsMultiPlaneV1;
    if (gIsMultiPlaneV2) {
        // the vectors may be read in any plane of the UV input
        desc.setIsMultiPlanar(true);
    }
#endif
}

void
VectorBlurPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                           ContextEnum /*context*/)
{
#ifdef OFX_EXTENSIONS_NUKE
    if ( gIsMultiPlaneV2 && !fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true) ) {
        throwHostMissingSuiteException(kFnOfxImageEffectPlaneSuite);
    }
#endif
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

    ClipDescriptor *uvClip = desc.defineClip(kClipUV);
    uvClip->setHint(kClipUVHint);
    uvClip->addSupportedComponent(ePixelComponentRGBA);
    uvClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    uvClip->addSupportedComponent(ePixelComponentXY);
#endif
    uvClip->addSupportedComponent(ePixelComponentAlpha);
    uvClip->setTemporalClipAccess(false);
    uvClip->setSupportsTiles(kSupportsTiles);
    uvClip->setOptional(true);
    uvClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    maskClip->setOptional(true);
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    ofxsProcessDescribeParams(desc, page);
    {
        std::vector<std::string> clipsForChannels(1);
        clipsForChannels[0] = kClipUV;
        const char* const names[2] = {kParamChannelU, kParamChannelV};
        const char* const labels[2] = {kParamChannelULabel, kParamChannelVLabel};
        const char* const hints[2] = {kParamChannelUHint, kParamChannelVHint};
        for (int i = 0; i < 2; ++i) {
            ChoiceParamDescriptor* param;
            if (gIsMultiPlaneV2) {
                // keeps a missing option (keepMissingOption), a loaded one too
                param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, names[i], labels[i], hints[i],
                                                                                    /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                    /*keepsMissingOption=*/ true);
            } else {
                param = desc.defineChoiceParam(names[i]);
                param->setLabel(labels[i]);
                param->setHint(hints[i]);
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*onlyColorPlane*/);
                if (page) {
                    page->addChild(*param);
                }
            }
            param->setDefault(i); // red, then green
#ifdef OFX_EXTENSIONS_NUKE
            if (i == 0) {
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
            }
#endif
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamPresets);
        param->setLabel(kParamPresetsLabel);
        param->setHint(kParamPresetsHint);
        assert(param->getNOptions() == (int)ePresetsScanline);
        param->appendOption(kParamPresetsOptionScanline);
        assert(param->getNOptions() == (int)ePresetsPRMan);
        param->appendOption(kParamPresetsOptionPRMan);
        assert(param->getNOptions() == (int)ePresetsVRayClamped);
        param->appendOption(kParamPresetsOptionVRayClamped);
        assert(param->getNOptions() == (int)ePresetsVRay);
        param->appendOption(kParamPresetsOptionVRay);
        assert(param->getNOptions() == (int)ePresetsArnold);
        param->appendOption(kParamPresetsOptionArnold);
        assert(param->getNOptions() == (int)ePresetsModo);
        param->appendOption(kParamPresetsOptionModo);
        assert(param->getNOptions() == (int)ePresetsModoRemap);
        param->appendOption(kParamPresetsOptionModoRemap);
        assert(param->getNOptions() == (int)ePresetsMentalRay);
        param->appendOption(kParamPresetsOptionMentalRay);
        param->setDefault( (int)ePresetsScanline );
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutput);
        param->setLabel(kParamOutputLabel);
        param->setHint(kParamOutputHint);
        assert(param->getNOptions() == (int)eOutputResult);
        param->appendOption(kParamOutputOptionResult);
        assert(param->getNOptions() == (int)eOutputUVs);
        param->appendOption(kParamOutputOptionUVs);
        param->setDefault( (int)eOutputResult );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamBlurUV);
        param->setLabel(kParamBlurUVLabel);
        param->setHint(kParamBlurUVHint);
        assert(param->getNOptions() == (int)eBlurUVNone);
        param->appendOption(kParamBlurUVOptionNone);
        assert(param->getNOptions() == (int)eBlurUVUniform);
        param->appendOption(kParamBlurUVOptionUniform);
        assert(param->getNOptions() == (int)eBlurUVLinear);
        param->appendOption(kParamBlurUVOptionLinear);
        param->setDefault( (int)eBlurUVNone );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamInvertUV);
        param->setLabel(kParamInvertUVLabel);
        param->setHint(kParamInvertUVHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamUVOffset);
        param->setLabel(kParamUVOffsetLabel);
        param->setHint(kParamUVOffsetHint);
        param->setDefault(0., 0.);
        param->setDisplayRange(-1., -1., 1., 1.);
        param->setIncrement(0.01);
        param->setUseHostNativeOverlayHandle(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        std::vector<std::string> clipsForChannels(1, kClipUV);
        ChoiceParamDescriptor* param;
        if (gIsMultiPlaneV2) {
            param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamAlpha, kParamAlphaLabel, kParamAlphaHint,
                                                                                /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                /*keepsMissingOption=*/ true);
        } else {
            param = desc.defineChoiceParam(kParamAlpha);
            param->setLabel(kParamAlphaLabel);
            param->setHint(kParamAlphaHint);
            MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*onlyColorPlane*/);
            if (page) {
                page->addChild(*param);
            }
        }
        param->setDefault(5); // the constant 1: not premultiplied
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamBlurType);
        param->setLabel(kParamBlurTypeLabel);
        param->setHint(kParamBlurTypeHint);
        assert(param->getNOptions() == (int)eBlurTypeUniform);
        param->appendOption(kParamBlurTypeOptionUniform);
        assert(param->getNOptions() == (int)eBlurTypeGaussian);
        param->appendOption(kParamBlurTypeOptionGaussian);
        param->setDefault( (int)eBlurTypeGaussian );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamMotionAmount);
        param->setLabel(kParamMotionAmountLabel);
        param->setHint(kParamMotionAmountHint);
        // 0 is the knob default of the reference node, created by a script or by its menu's command with the
        // knob defaults of its install (checked headless).
        param->setDefault(0., 0.);
        param->setDoubleType(eDoubleTypeScale);
        param->setDisplayRange(0., 0., 100., 100.);
        param->setIncrement(0.05);
        param->setUseHostNativeOverlayHandle(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamMotionFalloff);
        param->setLabel(kParamMotionFalloffLabel);
        param->setHint(kParamMotionFalloffHint);
        param->setDefault(0.33);
        param->setRange(0.08, 1.);
        param->setDisplayRange(0.08, 1.);
        param->setIncrement(0.01);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamShutterOffset);
        param->setLabel(kParamShutterOffsetLabel);
        param->setHint(kParamShutterOffsetHint);
        param->setDefault(-0.5);
        param->setDisplayRange(-1., 0.);
        param->setIncrement(0.05);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamGrowRoD);
        param->setLabel(kParamGrowRoDLabel);
        param->setHint(kParamGrowRoDHint);
        param->setDefault(0., 0.);
        param->setDisplayRange(0., 0., 100., 100.);
        param->setUseHostNativeOverlayHandle(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamSoftLines);
        param->setLabel(kParamSoftLinesLabel);
        param->setHint(kParamSoftLinesHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamBlurInside);
        param->setLabel(kParamBlurInsideLabel);
        param->setHint(kParamBlurInsideHint);
        param->setDefault(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamNormalize);
        param->setLabel(kParamNormalizeLabel);
        param->setHint(kParamNormalizeHint);
        param->setDefault(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/ true);
} // VectorBlurPluginFactory::describeInContext

ImageEffect*
VectorBlurPluginFactory::createInstance(OfxImageEffectHandle handle,
                                        ContextEnum /*context*/)
{
    return new VectorBlurPlugin(handle);
}

static VectorBlurPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
