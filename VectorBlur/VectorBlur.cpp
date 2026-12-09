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
#include <climits> // INT_MAX
#include <cstdint>
#include <algorithm>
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

#define kPluginName "VectorBlurOFX"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Blur each pixel along its motion vector, to give motion blur to a picture that was rendered without it.\n" \
    "The vectors are two channels of the UV input, in pixels (U: the horizontal move, V: the vertical move); " \
    "on hosts that support it, the motion layer of a render can be chosen directly. The blur of a pixel is a " \
    "segment as long as its vector times Motion Amount, placed by Shutter Offset (-0.5: centred on the pixel). " \
    "Motion Amount is 0 by default: set it (1 for vectors that are the move over one frame) to blur.\n" \
    "Scatter (the default): each pixel of the Source is spread along its own vector, and each pixel of the " \
    "output is the mean of what it receives: a moving object blurs over a still background, and a still object " \
    "stays sharp in front of a moving background.\n" \
    "Gather: each pixel becomes the mean of the Source along the segment of its own vector. It is fast, and " \
    "right where the vectors change slowly.\n" \
    "Along the axis that the vector follows most, each pixel that the segment crosses weighs by the length of the " \
    "segment in it, on the line of the vector, shared between the two nearest pixels of the other axis. Gather " \
    "reads a segment shorter than one pixel as one pixel long, about its middle; and when the segment is on two " \
    "pixels of that axis, or on three with more of it in the first one than in the last one, the first pixel " \
    "weighs as a whole one. Gaussian multiplies the weights by a gaussian of the distance to the middle of the " \
    "segment, of deviation Motion Falloff times half the length of the segment."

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
    "the vectors of a renderer, when a preset is picked; they can be changed afterwards. The UV Offset is set as a " \
    "whole while its two values are equal (as on a new node), and only its second value otherwise. A new node " \
    "shows the first preset but keeps the defaults of the params: to apply the preset shown, pick another one " \
    "first (some hosts only report a change)."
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
    "first UV Offset in red, V plus the second one in green (both divided by the UV Alpha as the Method does), and 0 " \
    "in blue and alpha.", "uvs"
enum OutputEnum
{
    eOutputResult = 0,
    eOutputUVs,
};

#define kParamBlurUV "blurUV"
#define kParamBlurUVLabel "Blur UV"
#define kParamBlurUVHint "Blur the vectors before they are used, to soften the blur between regions that move " \
    "differently: each pixel spreads its vector (plus UV Offset, divided by the UV Alpha) along itself, centred " \
    "on the pixel, whatever Motion Amount and Shutter Offset are, and each pixel gets the mean of what it " \
    "receives. The UVs output shows the blurred vectors (blurred in pixels, not square pixels)."
#define kParamBlurUVOptionNone "None", "The vectors are used as they are.", "none"
#define kParamBlurUVOptionUniform "Uniform", "The same weight all along the vector.", "uniform"
#define kParamBlurUVOptionLinear "Linear", "A weight that falls from 1 at the pixel to 0 at half the length of the " \
    "vector: a still pixel weighs as much as the middle of a moving one, and a vector shorter than one pixel " \
    "weighs 1 more on its own pixel.", "linear"
enum BlurUVEnum
{
    eBlurUVNone = 0,
    eBlurUVUniform,
    eBlurUVLinear,
};

#define kParamInvertUV "invertUV"
#define kParamInvertUVLabel "Invert UV"
#define kParamInvertUVHint "Invert the vectors and the shutter together: each pixel blurs along the same segment, " \
    "so neither the result nor the UVs output changes."

#define kParamUVOffset "uvOffset"
#define kParamUVOffsetLabel "UV Offset"
#define kParamUVOffsetHint "A vector added to every vector of the UV input (before the UV Alpha and Motion Amount), " \
    "in square pixels; without a UV input, the vector of every pixel. The region of definition grows by it: by " \
    "half its length times Motion Amount on each side, moved along it by Shutter Offset (unless the Source covers " \
    "the format)."

#define kParamAlpha "alpha"
#define kParamAlphaLabel "UV Alpha"
#define kParamAlphaHint "The channel of the UV input that the vectors are premultiplied by. Scatter: the vectors " \
    "(plus UV Offset) are divided by it, and each pixel of the Source weighs by it in the result (not in the " \
    "Normalize divisor), so the result is multiplied by it; a pixel where it is 0 or below does not move and " \
    "brings its weight but no colour (the constant 0 gives black). Gather: where it is between 0.01 and 1, the " \
    "vectors are divided by it; at 0.01 or below, the pixel does not move; at 1 or above, the vectors are used as " \
    "they are. Blur UV and the UVs output follow the rule of the Method. The default, the constant 1, changes " \
    "nothing. Not used without a UV input."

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
    "a sharp fall-off, to 1, a shallow one)."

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
#define kParamSoftLinesHint "Scatter: each pixel draws its segment three pixels wide (each pixel of the segment " \
    "spread over the 3 by 3 pixels around it), for a softer blur. Still pixels are spread too, and so are the " \
    "vectors of Blur UV."

#define kParamBlurInside "blurInside"
#define kParamBlurInsideLabel "Blur Inside"
#define kParamBlurInsideHint "Kept for compatibility: it changes nothing."

#define kParamNormalize "normalize"
#define kParamNormalizeLabel "Normalize"
#define kParamNormalizeHint "Scatter: divide each pixel by the weights it received. If unchecked, a pixel that " \
    "receives little gets darker, and one that receives a lot gets brighter."

#define kParamMethod "method"
#define kParamMethodLabel "Method"
#define kParamMethodHint "How the vectors are used."
#define kParamMethodOptionScatter "Scatter", "Each pixel of the Source is spread along its own vector, and each " \
    "pixel of the output is the mean of what it receives: a moving object blurs over a still background, and a " \
    "still object stays sharp in front of a moving background. Within the format, the pixels on the left and " \
    "right edges of the Source do not move horizontally, and those on the bottom and top edges do not move " \
    "vertically. A pixel of the format outside the Source counts as a still black pixel.", "scatter"
#define kParamMethodOptionGather "Gather", "Each pixel is the mean of the Source along its own vector: faster, and " \
    "right where the vectors change slowly.", "gather"
enum MethodEnum
{
    eMethodScatter = 0,
    eMethodGather,
};

#define kParamBlackOutside "blackOutside"
#define kParamBlackOutsideLabel "Black Outside"
#define kParamBlackOutsideHint "Gather: outside of the Source the picture is black. If unchecked, the " \
    "pixels of the edge of the Source are repeated up to the format, and beyond the format and the Source the picture is " \
    "mirrored (about the middle of the first column and row, and about the far edge of the last ones)."

#define kParamLockBorder "lockBorder"
#define kParamLockBorderLabel "Lock Border"
#define kParamLockBorderHint "Gather: the outermost columns and rows of the output are only blurred along themselves " \
    "(the part of the vector that crosses the border is ignored)."

#define kParamEdgeDefects "edgeDefects"
#define kParamEdgeDefectsLabel "Edge Defects"
#define kParamEdgeDefectsHint "Scatter: weigh the segments that cross the left and bottom edges of the format " \
    "asymmetrically. A segment " \
    "whose low end is A pixels beyond the edge is weighed as if it ended at -1 - A for A between -1 and 0 (with " \
    "gaussian weights, below 0), and at -3 - A for A between -1.5 and -1; at A = -1 exactly, as it is. A segment " \
    "that runs mostly along x draws its pixel on the row just below the bottom edge on the row just above it " \
    "instead, and a segment that runs mostly along y draws its pixel on the column just left of the left edge on " \
    "the column just right of it. Unchecked, a segment that goes beyond an edge is cut 1.5 pixels beyond it, and " \
    "its weights sum to 1 over what is left, on every side."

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
#define kParamProcessRHint  "Process red component."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G"
#define kParamProcessGHint  "Process green component."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B"
#define kParamProcessBHint  "Process blue component."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A"
#define kParamProcessAHint  "Process alpha component."
#endif

static bool gIsMultiPlaneV1;
static bool gIsMultiPlaneV2;

// the longest segment, in pixels (for an infinite Source RoD)
constexpr double kMaxReachPixels = 1e5;

// Scatter: a segment is cut this far (in pixels) beyond the edges of the Source within the format
constexpr double kEdgeCut = 1.5;

// a gaussian tap that weighs less than this (once the weights sum to 1) is left out
constexpr double kMinGaussianWeight = 1e-7;

// what each preset (PresetsEnum) sets: Blur UV, the UV Offset (both while they are equal, else the second), Soft
// Lines and Normalize (and Blur Inside on)
struct PresetValues
{
    BlurUVEnum blurUV;
    double offsetV;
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
    bool scatter;
    bool gaussian;
    double falloff;
    bool normalize;
    bool blackOutside;
    bool lockBorder;
    bool outputUVs; // the output is the vectors, not the blur
    double geomX, geomY; // Blur UV: a vector in pixels of the image being rendered (the render scale; the PAR for the result)
    BlurUVEnum blurUV; // how the vectors are blurred before they are used
    bool softLines; // Scatter: each segment is drawn three pixels wide
    bool edgeDefects; // Scatter: the segments that cross the left and bottom edges weigh asymmetrically
    int reach; // no tap is further than this along an axis

    VectorBlurSettings()
        : scaleX(1.), scaleY(1.), constantX(0.), constantY(0.), offset(-0.5), scatter(false), gaussian(false)
        , falloff(0.33), normalize(true), blackOutside(false), lockBorder(false), outputUVs(false), geomX(1.)
        , geomY(1.), blurUV(eBlurUVNone), softLines(false), edgeDefects(false), reach(1)
    {
    }

    // the axis that the vector (u, v) follows most, and where its segment starts and ends along it (m0 <= m1),
    // from the pixel
    void segment(double u,
                 double v,
                 double start,
                 bool* alongX,
                 double* m0,
                 double* m1) const
    {
        *alongX = !(std::abs(u) < std::abs(v));
        const double along = *alongX ? u : v;
        const double e0 = start * along;
        const double e1 = (start + 1.) * along;
        *m0 = (std::max)( (std::min)(e0, e1), (double)-reach );
        *m1 = (std::min)( (std::max)(e0, e1), (double)reach );
    }

    // where the segment of the vector (u, v) starts and ends, in vectors, from the pixel: Gather reads there,
    // Scatter writes there
    double start() const { return scatter ? offset : -(offset + 1.); }

    // the pixels of the segment of the vector (u, v) (already scaled), with weights that sum to 1
    void taps(double u,
              double v,
              std::vector<VectorTap>& out) const
    {
        tapsFrom(u, v, start(), gaussian, !scatter, out);
    }

    // the same, for a segment that starts at start (in vectors), with gaussian weights or not; gather: as Gather
    // reads short segments
    void tapsFrom(double u,
                  double v,
                  double start,
                  bool gaussian,
                  bool gather,
                  std::vector<VectorTap>& out) const
    {
        out.clear();
        // the vector follows the axis alongX most (m0..m1 along it), the other one changes by slope
        bool alongX;
        double m0, m1;
        segment(u, v, start, &alongX, &m0, &m1);
        const double along = alongX ? u : v;
        const double slope = (along != 0.) ? (alongX ? v : u) / along : 0.;
        if ( gather && (m1 - m0 < 1.) ) {
            // Gather: a segment shorter than one pixel is read as one pixel long, about its middle
            const double middle = 0.5 * (m0 + m1);
            m0 = middle - 0.5;
            m1 = middle + 0.5;
        }
        const double length = m1 - m0;
        double sum = 0.;
        if (length > 1e-9) {
            const double c = 0.5 * (m0 + m1);
            const double cOther = slope * c;
            const double sigma = falloff * 0.5 * length * std::sqrt(1. + slope * slope);
            const double g = (gaussian && sigma > 1e-9) ? -0.5 / (sigma * sigma) : 0.;
            const bool point = gaussian && !(sigma > 1e-9);
            const int k0 = (int)std::floor(m0 + 0.5);
            const int k1 = (int)std::ceil(m1 - 0.5);
            // the length of the segment in the pixel k of the axis
            auto coverOf = [m0, m1](int k) -> double {
                return (std::min)(m1, k + 0.5) - (std::max)(m0, k - 0.5);
            };
            // Gather: when the segment is on two pixels of the axis, or on three with more of it in the first
            // one than in the last one, the first pixel weighs as a whole one
            int kFirst = k0;
            int kLast = k1;
            while ( (kFirst < kLast) && !(coverOf(kFirst) > 1e-9) ) {
                ++kFirst;
            }
            while ( (kLast > kFirst) && !(coverOf(kLast) > 1e-9) ) {
                --kLast;
            }
            const bool firstWhole = gather && ( (kLast - kFirst == 1) ||
                                                  ( (kLast - kFirst == 2) && (coverOf(kFirst) > coverOf(kLast)) ) );
            if (point) {
                // a gaussian of no width: the pixel at the middle of the segment
                const int k = (int)std::floor(c + 0.5);
                const int j = (int)std::floor(slope * k + 0.5);
                const VectorTap t = { alongX ? k : j, alongX ? j : k, 1. };
                out.push_back(t);

                return;
            }
            for (int k = k0; k <= k1; ++k) {
                const double cover = (firstWhole && k == kFirst) ? 1. : coverOf(k);
                if ( !(cover > 0.) ) {
                    continue;
                }
                const double other = slope * k;
                const double j0 = std::floor(other);
                const double f = other - j0;
                for (int i = 0; i < 2; ++i) {
                    double w = cover * (i == 0 ? 1. - f : f);
                    if ( !(w > 0.) ) {
                        continue;
                    }
                    const double j = j0 + i;
                    const VectorTap t = { alongX ? k : (int)j, alongX ? (int)j : k, w };
                    out.push_back(t);
                }
            }
            // the gaussian, relative to its largest value on the taps: it does not underflow when the segment is
            // short and far from the pixel
            auto exponent = [&](const VectorTap& t) -> double {
                const double k = alongX ? t.dx : t.dy;
                const double j = alongX ? t.dy : t.dx;

                return g * ( (k - c) * (k - c) + (j - cOther) * (j - cOther) );
            };
            double top = -DBL_MAX;
            if (gaussian) {
                for (std::size_t i = 0; i < out.size(); ++i) {
                    top = (std::max)( top, exponent(out[i]) );
                }
            }
            for (std::size_t i = 0; i < out.size(); ++i) {
                if (gaussian) {
                    out[i].w *= std::exp(exponent(out[i]) - top);
                }
                sum += out[i].w;
            }
        }
        if ( !(sum > 0.) ) {
            out.clear();
            const VectorTap t = {0, 0, 1.};
            out.push_back(t);

            return;
        }
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i].w /= sum;
        }
        if (gaussian) {
            // the far tails of the gaussian weigh nothing
            out.erase( std::remove_if( out.begin(), out.end(), [](const VectorTap& t) { return t.w < kMinGaussianWeight; } ),
                       out.end() );
        }
    }

    // Blur UV Linear: the pixels of the segment of the vector (u, v) (already scaled, centred on the pixel), each
    // weighing by its length in the pixel and its share on the other axis, times 1 at the pixel down to 0 at
    // half the length of the vector (the distance from the pixel); the weights do not sum to 1. A segment
    // shorter than one pixel adds 1 to the weight of its own pixel, as a still pixel has.
    void linearTaps(double u,
                    double v,
                    std::vector<VectorTap>& out) const
    {
        out.clear();
        bool alongX;
        double m0, m1;
        segment(u, v, -0.5, &alongX, &m0, &m1);
        const double along = alongX ? u : v;
        const double slope = (along != 0.) ? (alongX ? v : u) / along : 0.;
        const double half = 0.5 * std::sqrt(u * u + v * v);
        if ( !(half > 1e-9) ) {
            const VectorTap t = {0, 0, 1.};
            out.push_back(t);

            return;
        }
        const int k0 = (int)std::floor(m0 + 0.5);
        const int k1 = (int)std::ceil(m1 - 0.5);
        for (int k = k0; k <= k1; ++k) {
            const double cover = (std::min)(m1, k + 0.5) - (std::max)(m0, k - 0.5);
            if ( !(cover > 0.) ) {
                continue;
            }
            const double other = slope * k;
            const double j0 = std::floor(other);
            const double f = other - j0;
            for (int i = 0; i < 2; ++i) {
                const int j = (int)j0 + i;
                const int dx = alongX ? k : j;
                const int dy = alongX ? j : k;
                const double tent = 1. - std::sqrt( (double)dx * dx + (double)dy * dy ) / half;
                double w = cover * (i == 0 ? 1. - f : f) * tent;
                if ( (dx == 0) && (dy == 0) && (m1 - m0 < 1.) ) {
                    // a segment shorter than one pixel also keeps the weight of a still pixel on its own pixel
                    w += 1.;
                }
                if (w > 0.) {
                    const VectorTap t = {dx, dy, w};
                    out.push_back(t);
                }
            }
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
    // value of its nearest pixel: the edge is repeated (the RoI asks for it, see getRegionsOfInterest)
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
    VectorChannel _u, _v, _alpha;
    VectorBlurSettings _s;
    bool _process[4];
    OfxRectI _srcRod; // the region of definition of the Source, in pixels (the image may be a part of it)
    OfxRectI _mirror; // the Source and the format: Gather mirrors the picture beyond
    OfxRectI _dstRod; // the region of definition of the output, in pixels: Lock Border locks its border
    OfxRectI _scatterArea; // Scatter: the Source within the format; the pixels on its edges do not move across them
    OfxRectI _format; // Scatter: the format, where the segments are cut (and Edge Defects acts) at the edges
    int _reachDown, _reachUp; // Scatter: the segments of the Source go from y + _reachDown to y + _reachUp at most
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
        , _reachDown(0)
        , _reachUp(0)
    {
        _srcRod.x1 = _srcRod.y1 = _srcRod.x2 = _srcRod.y2 = 0;
        _mirror = _srcRod;
        _dstRod = _srcRod;
        _scatterArea = _srcRod;
        _format = _srcRod;
        _fieldBounds = _srcRod;
        _alpha.constant = 1.;
        std::fill(_process, _process + 4, true);
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert) { _maskImg = v; _maskInvert = maskInvert; }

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

    void setRoDs(const OfxRectI& srcRod,
                 const OfxRectI& mirror,
                 const OfxRectI& dstRod,
                 const OfxRectI& scatterArea,
                 const OfxRectI& format)
    {
        _srcRod = srcRod;
        _mirror = mirror;
        _dstRod = dstRod;
        _scatterArea = scatterArea;
        _format = format;
    }

protected:
    // Scatter: how far up and down the segments of the Source go, so that each band of rows (one per thread)
    // only reads the rows of the Source that may reach it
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
        if (!_s.scatter || _s.outputUVs) {
            return;
        }
        const double t0 = _s.start();
        const double t1 = t0 + 1.;
        double lo = 0., hi = 0.;
        for (int y = b.y1; y < b.y2; ++y) {
            for (int x = b.x1; x < b.x2; ++x) {
                double u, v, a;
                splatVector(x, y, &u, &v, &a);
                lo = (std::min)( lo, (std::min)(t0 * v, t1 * v) );
                hi = (std::max)( hi, (std::max)(t0 * v, t1 * v) );
            }
        }
        // (a tap mirrored by Edge Defects lands at most one row above its pixel, within the margin)
        // one pixel more: the other axis is shared between two pixels (and one more for Soft Lines)
        const int margin = _s.softLines ? 3 : 2;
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

    // the vector of the pixel (x, y) of the UV input, plus UV Offset, before Motion Amount, with the alpha rule of
    // the method: Scatter divides it by its alpha *a, or gives 0 where the alpha is 0 or below (*a is then 0);
    // Gather divides it by an alpha below 1, and gives 0 where the alpha is 0.01 or below. Finite, and within
    // the range of floats.
    void rawVector(int x,
                   int y,
                   double* u,
                   double* v,
                   double* a) const
    {
        *a = _alpha.get(x, y);
        *u = _u.get(x, y) + _s.constantX;
        *v = _v.get(x, y) + _s.constantY;
        if (_s.scatter) {
            if (*a > 0.) {
                *u /= *a;
                *v /= *a;
            } else {
                *a = 0.;
                *u = *v = 0.;
            }
        } else if ( !(*a > 0.01) ) {
            *u = *v = 0.;
        } else if (*a < 1.) {
            *u /= *a;
            *v /= *a;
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
                  double* v,
                  double* a) const
    {
        if ( !_fieldU.empty() && (_fieldBounds.x1 <= x) && (x < _fieldBounds.x2) && (_fieldBounds.y1 <= y) &&
             (y < _fieldBounds.y2) ) {
            *a = _alpha.get(x, y);
            if ( _s.scatter && !(*a > 0.) ) {
                *a = 0.;
            }
            const std::size_t i = indexIn(_fieldBounds, x, y);
            *u = _fieldU[i];
            *v = _fieldV[i];

            return;
        }
        rawVector(x, y, u, v, a);
    }

    // Blur UV: each pixel of b spreads its vector along itself (centred on the pixel, with the edges of the
    // Source kept in place as Scatter does), uniform weights that sum to 1 or linear ones (see linearTaps); each
    // pixel gets the mean of what it receives. This runs in preProcess, on one thread, over the whole Source
    // within the format, for each render call: it keeps five doubles per pixel and costs the length of the
    // vectors per pixel.
    void blurVectors(const OfxRectI& b)
    {
        const int width = b.x2 - b.x1;
        const int height = b.y2 - b.y1;
        if ( (width <= 0) || (height <= 0) ) {
            return;
        }
        const std::size_t n = (std::size_t)width * height;
        std::vector<double> u(n), v(n), accU(n, 0.), accV(n, 0.), weights(n, 0.);
        for (int y = b.y1; y < b.y2; ++y) {
            for (int x = b.x1; x < b.x2; ++x) {
                double a;
                const std::size_t i = indexIn(b, x, y);
                rawVector(x, y, &u[i], &v[i], &a);
            }
        }
        std::vector<VectorTap> taps;
        const int soft = _s.softLines ? 1 : 0;
        for (int y = b.y1; y < b.y2; ++y) {
            if ( _effect.abort() ) {
                return;
            }
            for (int x = b.x1; x < b.x2; ++x) {
                const std::size_t i = indexIn(b, x, y);
                double su = u[i] * _s.geomX;
                double sv = v[i] * _s.geomY;
                if ( (x == _scatterArea.x1) || (x == _scatterArea.x2 - 1) ) {
                    su = 0.;
                }
                if ( (y == _scatterArea.y1) || (y == _scatterArea.y2 - 1) ) {
                    sv = 0.;
                }
                if (_s.blurUV == eBlurUVLinear) {
                    _s.linearTaps(su, sv, taps);
                } else {
                    _s.tapsFrom(su, sv, -0.5, false, false, taps);
                }
                for (std::size_t t = 0; t < taps.size(); ++t) {
                    // (Soft Lines: each tap is spread over the 3 by 3 pixels around it, as in the blur)
                    for (int oy = -soft; oy <= soft; ++oy) {
                        for (int ox = -soft; ox <= soft; ++ox) {
                            const int tx = x + taps[t].dx + ox;
                            const int ty = y + taps[t].dy + oy;
                            if ( (tx < b.x1) || (b.x2 <= tx) || (ty < b.y1) || (b.y2 <= ty) ) {
                                continue;
                            }
                            const std::size_t j = indexIn(b, tx, ty);
                            accU[j] += taps[t].w * u[i];
                            accV[j] += taps[t].w * v[i];
                            weights[j] += taps[t].w;
                        }
                    }
                }
            }
        }
        _fieldU.resize(n);
        _fieldV.resize(n);
        // (means of values within the range of floats)
        for (std::size_t i = 0; i < n; ++i) {
            _fieldU[i] = toFloat( (weights[i] > 0.) ? accU[i] / weights[i] : u[i] );
            _fieldV[i] = toFloat( (weights[i] > 0.) ? accV[i] / weights[i] : v[i] );
        }
        _fieldBounds = b;
    }

    // Scatter: the pixels of the Source image that splat, those within the format
    OfxRectI scatterBounds() const
    {
        OfxRectI b = {0, 0, 0, 0};
        if ( !_srcImg || !Coords::rectIntersection(_srcImg->getBounds(), _scatterArea, &b) ) {
            b.x1 = b.y1 = b.x2 = b.y2 = 0;
        }

        return b;
    }

    // Scatter: the vector the pixel (x, y) of the Source moves along (plus UV Offset, divided by its alpha *a, then
    // times Motion Amount). A pixel of alpha 0 or below does not move, and brings its weight but no colour (*a is
    // 0). On the left and right edges of the Source within the format, the pixels do not move along x; on the
    // bottom and top edges, along y.
    void splatVector(int x,
                     int y,
                     double* u,
                     double* v,
                     double* a) const
    {
        uvVector(x, y, u, v, a);
        *u *= _s.scaleX;
        *v *= _s.scaleY;
        if ( !std::isfinite(*u) || !std::isfinite(*v) ) {
            *u = *v = 0.;
        }
        if ( (x == _scatterArea.x1) || (x == _scatterArea.x2 - 1) ) {
            *u = 0.;
        }
        if ( (y == _scatterArea.y1) || (y == _scatterArea.y2 - 1) ) {
            *v = 0.;
        }
    }

    // Edge Defects: the taps of a segment along x (of the pixel (x, y)) on the row just below the bottom edge of the
    // format go to the row just above it (mirrored about the bottom row), and those of a segment along y on the
    // column just left of the left edge go to the column just right of it; the gaussian weighs them there (the
    // weights keep their sum). A mirrored tap lands at most one pixel above (right of) the pixel, which is within
    // the format.
    void mirrorAtEdges(int x,
                       int y,
                       double u,
                       double v,
                       std::vector<VectorTap>& taps) const
    {
        bool alongX;
        double m0, m1;
        _s.segment(u, v, _s.start(), &alongX, &m0, &m1);
        // (the slope, the centre on the other axis and the gaussian of tapsFrom)
        const double along = alongX ? u : v;
        const double slope = (along != 0.) ? (alongX ? v : u) / along : 0.;
        const double cOther = slope * 0.5 * (m0 + m1);
        const double sigma = _s.falloff * 0.5 * (m1 - m0) * std::sqrt(1. + slope * slope);
        const double g = (_s.gaussian && sigma > 1e-9) ? -0.5 / (sigma * sigma) : 0.;
        const int below = alongX ? (_format.y1 - y) : (_format.x1 - x); // the edge, from the pixel (0 or below)
        double before = 0., after = 0.;
        for (std::size_t i = 0; i < taps.size(); ++i) {
            before += taps[i].w;
            int& j = alongX ? taps[i].dy : taps[i].dx; // the other axis
            if (j == below - 1) {
                const double d0 = j - cOther;
                const double d1 = d0 + 2.;
                j = below + 1;
                taps[i].w *= std::exp( g * (d1 * d1 - d0 * d0) );
            }
            after += taps[i].w;
        }
        if ( (after > 0.) && (after != before) ) {
            for (std::size_t i = 0; i < taps.size(); ++i) {
                taps[i].w *= before / after;
            }
        }
    }

    // Scatter: how a segment is cut at the edges of the format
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

    // A segment that goes beyond the format along the axis it follows most is cut 1.5 pixels
    // beyond its edges: its taps beyond the cut are left out, and its weights are divided by what is left of
    // them (each tap weighs by the part of its piece of the segment within the cut), so that they sum to 1 over
    // the cut segment. Edge Defects: at the left or bottom edge, the low end A of the segment (in pixels from the
    // edge) counts as -1 - A between -1 and 0 (gaussian weights: below 0), and as -3 - A between -1.5 and -1. An
    // end beyond A cuts the segment there; an end before A adds the weight of the first pixel of the segment,
    // per pixel of length, over the difference.
    EdgeCut edgeCut(int x,
                    int y,
                    double u,
                    double v,
                    const std::vector<VectorTap>& taps) const
    {
        EdgeCut e;
        e.factor = 1.;
        e.cut = false;
        _s.segment(u, v, _s.start(), &e.alongX, &e.m0, &e.m1);
        e.lo = e.m0;
        e.hi = e.m1;
        if ( !(e.m1 - e.m0 > 1e-9) || taps.empty() ) {
            return e;
        }
        const int n = e.alongX ? (_format.x2 - _format.x1) : (_format.y2 - _format.y1);
        const double centre = 0.5 + (e.alongX ? (x - _format.x1) : (y - _format.y1));
        const double a = centre + e.m0; // the low end of the segment, from the low edge
        e.lo = -kEdgeCut - centre;
        e.hi = n + kEdgeCut - centre;
        double extra = 0.; // the length added before the low end
        if ( _s.edgeDefects && (a <= 0.) && (a != -1.) && ( (a < 0.) || !_s.gaussian ) && (a >= -kEdgeCut) ) {
            const double low = (a > -1.) ? -1. - a : -3. - a;
            if (low > a) {
                e.lo = (std::max)(e.lo, low - centre);
            } else {
                extra = a - low;
            }
        }
        e.cut = (e.m0 < e.lo) || (e.hi < e.m1);
        if ( !e.cut && (extra == 0.) ) {
            return e;
        }
        double sum = 0., within = 0., first = 0.;
        int kFirst = INT_MAX;
        for (std::size_t i = 0; i < taps.size(); ++i) {
            const int k = e.alongX ? taps[i].dx : taps[i].dy;
            const double piece = (std::min)(k + 0.5, e.m1) - (std::max)(k - 0.5, e.m0);
            if ( !(piece > 0.) ) {
                continue;
            }
            sum += taps[i].w;
            within += taps[i].w * e.within(k);
            if (k < kFirst) {
                kFirst = k;
                first = 0.;
            }
            if (k == kFirst) {
                first += taps[i].w / piece;
            }
        }
        within += extra * first;
        if (within > 1e-12) {
            e.factor = sum / within;
        }

        return e;
    }

    // Gather: the vector of a pixel, in pixels of the image being rendered
    void vector(int x,
                int y,
                double* u,
                double* v) const
    {
        double a;
        uvVector(x, y, u, v, &a);
        *u *= _s.scaleX;
        *v *= _s.scaleY;
        if ( !std::isfinite(*u) || !std::isfinite(*v) ) {
            *u = *v = 0.;
        }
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

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        OfxRectI bounds = {0, 0, 0, 0};
        if (_srcImg) {
            bounds = _srcImg->getBounds();
        }
        if ( !_srcImg || (bounds.x2 <= bounds.x1) || (bounds.y2 <= bounds.y1) ) {
            float black[nComponents];
            std::fill(black, black + nComponents, 0.f);
            for (int y = procWindow.y1; y < procWindow.y2; y++) {
                PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
                for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                    ofxsMaskMix<PIX, nComponents, maxValue, true>(black, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
                }
            }

            return;
        }
        if (_s.outputUVs) {
            uvs(procWindow);
        } else if (_s.scatter) {
            scatter( procWindow, scatterBounds() );
        } else {
            gather(procWindow);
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
                double u, v, a;
                uvVector(x, y, &u, &v, &a);
                std::fill(tmpPix, tmpPix + nComponents, 0.f);
                if (nComponents >= 2) {
                    tmpPix[0] = toFloat(u);
                    tmpPix[1] = toFloat(v);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
                keepUnprocessed(x, y, dstPix);
            }
        }
    }

    void gather(const OfxRectI& procWindow)
    {
        const OfxRectI& rod = _srcRod;
        const OfxRectI& dstRod = _dstRod;
        std::vector<VectorTap> taps;
        float tmpPix[nComponents];
        double acc[nComponents];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                double u, v;
                vector(x, y, &u, &v);
                if (_s.lockBorder) {
                    // a pixel of the border is only blurred along it
                    if ( (x <= dstRod.x1) || (dstRod.x2 - 1 <= x) ) {
                        u = 0.;
                    }
                    if ( (y <= dstRod.y1) || (dstRod.y2 - 1 <= y) ) {
                        v = 0.;
                    }
                }
                _s.taps(u, v, taps);
                std::fill(acc, acc + nComponents, 0.);
                for (std::size_t i = 0; i < taps.size(); ++i) {
                    int sx = x + taps[i].dx;
                    int sy = y + taps[i].dy;
                    if ( (sx < rod.x1) || (rod.x2 <= sx) || (sy < rod.y1) || (rod.y2 <= sy) ) {
                        if (_s.blackOutside) {
                            continue;
                        }
                        // beyond the format and the Source, mirrored about the middle of the first pixel, and about
                        // the far edge of the last one (further than one reflection: the edge); then outside of
                        // the Source, its nearest pixel
                        const OfxRectI& m = _mirror;
                        if (sx < m.x1) {
                            sx = 2 * m.x1 - sx;
                        } else if (m.x2 <= sx) {
                            sx = 2 * m.x2 - 1 - sx;
                        }
                        if (sy < m.y1) {
                            sy = 2 * m.y1 - sy;
                        } else if (m.y2 <= sy) {
                            sy = 2 * m.y2 - 1 - sy;
                        }
                        sx = (std::max)( rod.x1, (std::min)(sx, rod.x2 - 1) );
                        sy = (std::max)( rod.y1, (std::min)(sy, rod.y2 - 1) );
                    }
                    const PIX *p = (const PIX *)_srcImg->getPixelAddress(sx, sy);
                    if (p) {
                        for (int c = 0; c < nComponents; ++c) {
                            acc[c] += taps[i].w * p[c];
                        }
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = (float)acc[c];
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
                keepUnprocessed(x, y, dstPix);
            }
        }
    }

    void scatter(const OfxRectI& procWindow,
                 const OfxRectI& bounds)
    {
        const int width = procWindow.x2 - procWindow.x1;
        const int height = procWindow.y2 - procWindow.y1;
        const int n = nComponents + 1; // the components, the weights
        std::vector<double> acc( (std::size_t)width * height * n, 0. );
        std::vector<VectorTap> taps;
        const double t0 = _s.start();
        const double t1 = t0 + 1.;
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
                double u, v, alpha;
                splatVector(x, y, &u, &v, &alpha);
                // does the segment of this pixel reach the window? (one pixel more: the other axis is shared
                // between two pixels)
                const double ax = (std::max)( (double)-_s.reach, (std::min)(t0 * u, t1 * u) );
                double bx = (std::min)( (double)_s.reach, (std::max)(t0 * u, t1 * u) );
                const double ay = (std::max)( (double)-_s.reach, (std::min)(t0 * v, t1 * v) );
                double by = (std::min)( (double)_s.reach, (std::max)(t0 * v, t1 * v) );
                if (_s.edgeDefects) {
                    // a mirrored tap (mirrorAtEdges) lands on the column or the row just inside the format
                    bx = (std::max)( bx, (double)(_format.x1 + 1 - x) );
                    by = (std::max)( by, (double)(_format.y1 + 1 - y) );
                }
                const int margin = _s.softLines ? 3 : 2;
                if ( (x + bx + margin < procWindow.x1) || (x + ax - margin >= procWindow.x2) ||
                     (y + by + margin < procWindow.y1) || (y + ay - margin >= procWindow.y2) ) {
                    continue;
                }
                _s.taps(u, v, taps);
                if (_s.edgeDefects) {
                    mirrorAtEdges(x, y, u, v, taps);
                }
                const EdgeCut edge = edgeCut(x, y, u, v, taps);
                // Soft Lines: each pixel of the segment (or the still pixel itself) is spread over the 3 by 3 pixels
                // around it
                const int soft = _s.softLines ? 1 : 0;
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
                            double* a = &acc[( (std::size_t)dy * width + dx ) * n];
                            const double w = tapWeight;
                            // the colour weighs by the alpha, the divisor does not
                            for (int c = 0; c < nComponents; ++c) {
                                a[c] += w * alpha * srcPix[c];
                            }
                            a[nComponents] += w;
                        }
                    }
                }
            }
        }
        float tmpPix[nComponents];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            const double* a = &acc[(std::size_t)(y - procWindow.y1) * width * n];
            const bool rowOutside = (y < _scatterArea.y1) || (y >= _scatterArea.y2);
            const bool rowInFormat = (_format.y1 <= y) && (y < _format.y2);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents, a += n) {
                // a pixel of the format outside the Source is a still black pixel of weight 1
                const bool still = rowInFormat && (_format.x1 <= x) && (x < _format.x2) &&
                                   ( rowOutside || (x < _scatterArea.x1) || (x >= _scatterArea.x2) );
                const double w = a[nComponents] + (still ? 1. : 0.);
                const double div = (_s.normalize && w > 0.) ? 1. / w : 1.;
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = (float)(a[c] * div);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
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
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        _channelU = fetchChoiceParam(kParamChannelU);
        _channelV = fetchChoiceParam(kParamChannelV);
        _alpha = fetchChoiceParam(kParamAlpha);
        assert(_channelU && _channelV && _alpha);
        if (gIsMultiPlaneV2) {
            FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel();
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
        _method = fetchChoiceParam(kParamMethod);
        _blackOutside = fetchBooleanParam(kParamBlackOutside);
        _lockBorder = fetchBooleanParam(kParamLockBorder);
        _edgeDefects = fetchBooleanParam(kParamEdgeDefects);
        assert(_blurUV && _softLines && _edgeDefects);
        assert(_output && _invertUV && _constant && _blurType && _scale && _falloff && _offset && _growRoD && _normalize &&
               _method && _blackOutside && _lockBorder);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        assert(_mix && _maskInvert);
        updateEnabled();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    bool alphaIsOne(double time);
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
#ifdef OFX_EXTENSIONS_NUKE
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
#endif

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(VectorBlurProcessorBase &, const RenderArguments &args);

    // the region of definition of the output (false without a Source), see getRegionOfDefinition
    bool getRoD(double time, OfxRectD* rod) const;

    void updateEnabled()
    {
        const bool scatter = (MethodEnum)_method->getValue() == eMethodScatter;

        _falloff->setEnabled( (BlurTypeEnum)_blurType->getValue() == eBlurTypeGaussian );
        _normalize->setEnabled(scatter);
        _softLines->setEnabled(scatter);
        _edgeDefects->setEnabled(scatter);
        _blackOutside->setEnabled(!scatter);
        _lockBorder->setEnabled(!scatter);
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_uvClip;
    Clip *_maskClip;
    BooleanParam *_processR;
    BooleanParam *_processG;
    BooleanParam *_processB;
    BooleanParam *_processA;
    ChoiceParam *_channelU;
    ChoiceParam *_channelV;
    ChoiceParam *_alpha;
    ChoiceParam *_presets;
    BooleanParam *_blurInside;
    ChoiceParam *_output;
    ChoiceParam *_blurUV;
    BooleanParam *_invertUV;
    BooleanParam *_softLines;
    BooleanParam *_edgeDefects;
    ChoiceParam *_method;
    ChoiceParam *_blurType;
    DoubleParam *_falloff;
    Double2DParam *_scale;
    Double2DParam *_constant;
    DoubleParam *_offset;
    Double2DParam *_growRoD;
    BooleanParam *_normalize;
    BooleanParam *_blackOutside;
    BooleanParam *_lockBorder;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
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

    // the two channels of the vectors, and the alpha they are premultiplied by. Without a UV input, the
    // channel choices are ignored (even the constant 1): the vectors are 0 and the alpha 1, as in isIdentity
    // and getRegionOfDefinition
    std::vector<std::unique_ptr<Image> > images; // deleted at the end of the render
    VectorChannel channels[3];
    channels[2].constant = 1.;
    ChoiceParam* const params[3] = {_channelU, _channelV, _alpha};
    const bool uvConnected = _uvClip && _uvClip->isConnected();
    const int nChannels = uvConnected ? 3 : 0;
    if (gIsMultiPlaneV2) {
        std::map<std::string, Image*> fetched;
        for (int i = 0; i < nChannels; ++i) {
            Clip* clip = 0;
            MultiPlane::ImagePlaneDesc plane;
            int index = -1;
            const MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(params[i]->getName(), &clip, &plane, &index);
            if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
                setPersistentMessage(Message::eMessageError, "", "Cannot find the channels of the vectors in the UV input");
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
    } else {
        // R, G, B, A, 0, 1 of the UV input
        Image* img = uvConnected ? _uvClip->fetchImage(time) : 0;
        if (img) {
            images.emplace_back(img);
        }
        for (int i = 0; i < nChannels; ++i) {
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
# ifndef NDEBUG
    for (int i = 0; i < 3; ++i) {
        if (channels[i].img) {
            checkBadRenderScaleOrField(channels[i].img, args);
        }
    }
# endif

    const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
# ifndef NDEBUG
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
# endif
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time) );
    }

    VectorBlurSettings s;
    const OfxPointD scale = _scale->getValueAtTime(time);
    // the vectors are in pixels of the full image, with square pixels
    const double par = (_srcClip && _srcClip->isConnected()) ? Coords::parOrOne( _srcClip->getPixelAspectRatio() ) : 1.;
    s.scaleX = scale.x * args.renderScale.x / par;
    s.scaleY = scale.y * args.renderScale.y;
    const OfxPointD constant = _constant->getValueAtTime(time);
    s.constantX = constant.x;
    s.constantY = constant.y;
    s.offset = _offset->getValueAtTime(time);
    s.scatter = (MethodEnum)_method->getValueAtTime(time) == eMethodScatter;
    s.gaussian = (BlurTypeEnum)_blurType->getValueAtTime(time) == eBlurTypeGaussian;
    s.falloff = (std::max)( 0., _falloff->getValueAtTime(time) );
    s.normalize = _normalize->getValueAtTime(time);
    s.blackOutside = _blackOutside->getValueAtTime(time);
    s.lockBorder = _lockBorder->getValueAtTime(time);
    // Invert UV changes nothing: it inverts the vectors and the shutter together
    s.outputUVs = (OutputEnum)_output->getValueAtTime(time) == eOutputUVs;
    // Blur UV spreads the vectors in square pixels for the result, but in pixels for the UVs output
    s.geomX = s.outputUVs ? args.renderScale.x : args.renderScale.x / par;
    s.geomY = args.renderScale.y;
    s.blurUV = (BlurUVEnum)_blurUV->getValueAtTime(time);
    s.softLines = s.scatter && _softLines->getValueAtTime(time); // (disabled with Gather)
    s.edgeDefects = _edgeDefects->getValueAtTime(time);
    // Blur Inside changes nothing
    OfxRectI srcRodPixel = {0, 0, 0, 0};
    OfxRectI mirror = srcRodPixel; // the Source and its format
    OfxRectI dstRodPixel = srcRodPixel;
    OfxRectI scatterArea = srcRodPixel; // the Source within the format
    OfxRectI formatPixel = srcRodPixel;
    if ( src.get() ) {
        const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
        Coords::toPixelEnclosing(srcRod, args.renderScale, par, &srcRodPixel);
        // a segment longer than the picture adds nothing (in double: an infinite RoD would overflow an int)
        const double size = ( (double)srcRodPixel.x2 - srcRodPixel.x1 ) + ( (double)srcRodPixel.y2 - srcRodPixel.y1 ) + 2.;
        s.reach = (int)(std::min)(size, kMaxReachPixels);
        Coords::toPixelNearest(Coords::clipFormatCanonical(_srcClip, *this), args.renderScale, par, &formatPixel);
        Coords::rectBoundingBox(srcRodPixel, formatPixel, &mirror);
        if ( !Coords::rectIntersection(srcRodPixel, formatPixel, &scatterArea) ) {
            scatterArea.x1 = scatterArea.y1 = scatterArea.x2 = scatterArea.y2 = 0;
        }
        OfxRectD dstRod;
        if ( getRoD(time, &dstRod) ) {
            Coords::toPixelEnclosing(dstRod, args.renderScale, par, &dstRodPixel);
        }
    }
    processor.setRoDs(srcRodPixel, mirror, dstRodPixel, scatterArea, formatPixel);
    processor.setProcess( _processR->getValueAtTime(time), _processG->getValueAtTime(time),
                          _processB->getValueAtTime(time), _processA->getValueAtTime(time) );
    processor.setValues( channels[0], channels[1], channels[2], s, _mix->getValueAtTime(time) );
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // VectorBlurPlugin::setupAndProcess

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

// with a UV input, is the Alpha choice the constant 1?
bool
VectorBlurPlugin::alphaIsOne(double time)
{
    if (gIsMultiPlaneV2) {
        Clip* clip = 0;
        MultiPlane::ImagePlaneDesc plane;
        int index = -1;

        return getPlaneNeeded(_alpha->getName(), &clip, &plane, &index) == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant1;
    }

    return _alpha->getValueAtTime(time) == 5;
}

bool
VectorBlurPlugin::isIdentity(const IsIdentityArguments &args,
                             Clip * &identityClip,
                             double & /*identityTime*/,
                             int& /*view*/,
                             std::string& /*plane*/)
{
    const double time = args.time;

    const bool processed = _processR->getValueAtTime(time) || _processG->getValueAtTime(time) ||
                           _processB->getValueAtTime(time) || _processA->getValueAtTime(time);
    if ( !processed || (_mix->getValueAtTime(time) == 0.) ) {
        identityClip = _srcClip;

        return true;
    }
    if ( (OutputEnum)_output->getValueAtTime(time) == eOutputUVs ) {
        return false;
    }
    // Scatter with Soft Lines spreads every pixel, still ones too
    const bool scatter = (MethodEnum)_method->getValueAtTime(time) == eMethodScatter;
    if ( scatter && _softLines->getValueAtTime(time) ) {
        return false;
    }
    // no vector moves a pixel, and the region of definition is the Source's
    const OfxPointD scale = _scale->getValueAtTime(time);
    const OfxPointD constant = _constant->getValueAtTime(time);
    const bool uvConnected = _uvClip && _uvClip->isConnected();
    // (Scatter with an Alpha channel other than the constant 1 multiplies the pixels by their alpha, even when they
    // do not move)
    const bool dropsPixels = uvConnected && scatter && !alphaIsOne(time);
    if ( ( (scale.x == 0.) && (scale.y == 0.) && !dropsPixels ) || ( !uvConnected && (constant.x == 0.) && (constant.y == 0.) ) ) {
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

// [*a1, *a2) and at least the first w of [r1, r2) (the image of an interval of pixels clamped to [r1, r2))
static void
reachInterval(double r1,
              double r2,
              double w,
              double* a1,
              double* a2)
{
    if (r2 <= r1) {
        return;
    }
    if (*a2 <= r1) {
        *a2 = (std::min)(r1 + w, r2);
    } else if (r2 <= *a1) {
        *a1 = (std::max)(r2 - w, r1);
    }
}

// The vectors are not known before the render: any pixel of the Source may be read (Gather) or may reach the
// region (Scatter, which then also needs all the vectors, as Blur UV does). Gather reads the vector of each pixel
// of the region, repeating the edge of the UV input outside of it: the RoI also has its nearest pixels.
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
    if ( !_uvClip || !_uvClip->isConnected() ) {
        return;
    }
    // (Blur UV spreads the vectors of the whole Source, with either method)
    if ( ( (MethodEnum)_method->getValueAtTime(time) == eMethodScatter ) ||
         ( (BlurUVEnum)_blurUV->getValueAtTime(time) != eBlurUVNone ) ) {
        rois.setRegionOfInterest(*_uvClip, srcRod);

        return;
    }
    const OfxRectD uvRod = _uvClip->getRegionOfDefinition(time);
    OfxRectD roi = args.regionOfInterest;
    // one pixel, in canonical coordinates
    const double w = Coords::parOrOne( _uvClip->getPixelAspectRatio() ) / args.renderScale.x;
    const double h = 1. / args.renderScale.y;
    reachInterval(uvRod.x1, uvRod.x2, w, &roi.x1, &roi.x2);
    reachInterval(uvRod.y1, uvRod.y2, h, &roi.y1, &roi.y2);
    rois.setRegionOfInterest(*_uvClip, roi);
}

// the largest growth of the region of definition, in pixels
constexpr double kMaxGrowPixels = 1e5;

static int
growPixels(double v)
{
    return (int)( (std::max)( -kMaxGrowPixels, (std::min)(v, kMaxGrowPixels) ) ); // NaN: 0 (both comparisons false)
}

// One axis of the region of definition: the side a of the Source (pixels) moves by shift, and outwards by
// grow, but never inwards; a side at or inside the format side f stays within the format. A negative grow
// moves the side inwards by -grow (and shift does not apply).
// side is -1 for x1 or y1, +1 for x2 or y2.
static int
growSide(int a,
         int f,
         int side,
         int shift,
         int grow)
{
    if ( (a <= kOfxFlagInfiniteMin) || (kOfxFlagInfiniteMax <= a) ) {
        return a;
    }
    if (grow < 0) {
        return a + side * grow;
    }
    if (side < 0) {
        const int b = (std::min)(a, a + shift - grow);

        return (f <= a) ? (std::max)(f, b) : b;
    }
    const int b = (std::max)(a, a + shift + grow);

    return (a <= f) ? (std::min)(f, b) : b;
}

// Scatter: the side *a (pixels) goes no further out than the format side f, nor than keep if keep is further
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

// Scatter, on an axis where the Source [s1, s2) is entirely outside the format [f1, f2) (nothing splats): the
// output is the Source's interval where the Source shows through (blended), else the pixel of the format next
// to the Source. Returns false if the Source is not outside on this axis.
static bool
outsideAxis(int s1,
            int s2,
            int f1,
            int f2,
            bool blended,
            int* d1,
            int* d2)
{
    if ( (f1 < s2) && (s1 < f2) ) {
        return false;
    }
    if (blended) {
        *d1 = s1;
        *d2 = s2;
    } else if (f2 <= s1) {
        *d1 = f2 - 1;
        *d2 = f2;
    } else {
        *d1 = f1;
        *d2 = f1 + 1;
    }

    return true;
}

// The output is where the Source is, grown by UV Offset (by half its length times Motion Amount on each side,
// moved along it by Shutter Offset, unless the Source covers the format) and by Grow RoD: by ceil(half length
// + grow) pixels on each side, moved by the rounded move (halves to even). A side of the Source at or inside
// the format stays within it. Scatter's stays within the format, unless the mix or a mask lets the Source through; on an axis where the
// Source is outside the format, it is the format's pixel next to it (or the Source's). Without a UV input
// and with UV Offset at zero, it is the Source's.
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
    if ( Coords::rectIsEmpty(srcRod) || ( ( !_uvClip || !_uvClip->isConnected() ) && (constant.x == 0.) && (constant.y == 0.) ) ) {
        return true;
    }
    const double par = Coords::parOrOne( _srcClip->getPixelAspectRatio() );
    const OfxPointD rs1 = {1., 1.};
    OfxRectI src, format;
    Coords::toPixelEnclosing(srcRod, rs1, par, &src);
    Coords::toPixelNearest(Coords::clipFormatCanonical(_srcClip, *this), rs1, par, &format);
    const bool covers = (src.x1 <= format.x1) && (src.y1 <= format.y1) && (format.x2 <= src.x2) && (format.y2 <= src.y2);
    const OfxPointD scale = _scale->getValueAtTime(time);
    const double offset = _offset->getValueAtTime(time);
    const OfxPointD grow = _growRoD->getValueAtTime(time);
    // the vector of UV Offset times Motion Amount, and the growth, in pixels
    const double cx = covers ? 0. : constant.x * scale.x / par;
    const double cy = covers ? 0. : constant.y * scale.y;
    const int shiftX = growPixels( std::nearbyint( (offset + 0.5) * cx ) );
    const int shiftY = growPixels( std::nearbyint( (offset + 0.5) * cy ) );
    const int growX = growPixels( std::ceil(0.5 * std::abs(cx) + grow.x / par) );
    const int growY = growPixels( std::ceil(0.5 * std::abs(cy) + grow.y) );
    OfxRectI dst;
    dst.x1 = growSide(src.x1, format.x1, -1, shiftX, growX);
    dst.x2 = growSide(src.x2, format.x2, +1, shiftX, growX);
    dst.y1 = growSide(src.y1, format.y1, -1, shiftY, growY);
    dst.y2 = growSide(src.y2, format.y2, +1, shiftY, growY);
    if ( (MethodEnum)_method->getValueAtTime(time) == eMethodScatter ) {
        // Scatter: the output stays within the format, except where the Source shows through a mix or a mask
        const bool masked = ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected();
        const bool blended = masked || (_mix->getValueAtTime(time) < 1.);
        if ( !outsideAxis(src.x1, src.x2, format.x1, format.x2, blended, &dst.x1, &dst.x2) ) {
            clampSide(&dst.x1, format.x1, -1, blended ? src.x1 : format.x1);
            clampSide(&dst.x2, format.x2, +1, blended ? src.x2 : format.x2);
        }
        if ( !outsideAxis(src.y1, src.y2, format.y1, format.y2, blended, &dst.y1, &dst.y2) ) {
            clampSide(&dst.y1, format.y1, -1, blended ? src.y1 : format.y1);
            clampSide(&dst.y2, format.y2, +1, blended ? src.y2 : format.y2);
        }
    }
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
    if ( (paramName == kParamMethod) || (paramName == kParamBlurType) ) {
        updateEnabled();
    }
    if ( (paramName == kParamPresets) && (args.reason == eChangeUserEdit) ) {
        const int i = _presets->getValueAtTime(args.time);
        if ( (0 <= i) && (i < kNPresets) ) {
            const PresetValues& p = kPresetValues[i];
            const OfxPointD offset = _constant->getValueAtTime(args.time);
            EditBlock eb(*this, kParamPresets, EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
            _blurUV->setValue( (int)p.blurUV );
            // both offsets while they are equal (as on a new node), else only the second
            _constant->setValue( (offset.x == offset.y) ? p.offsetV : offset.x, p.offsetV );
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
        stat = MultiPlaneEffect::getClipComponents(args, clipComponents);
        clipComponents.setPassThroughClip(_srcClip, args.time, args.view);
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

    {
        const char* const names[4] = {kParamProcessR, kParamProcessG, kParamProcessB, kParamProcessA};
        const char* const labels[4] = {kParamProcessRLabel, kParamProcessGLabel, kParamProcessBLabel, kParamProcessALabel};
        const char* const hints[4] = {kParamProcessRHint, kParamProcessGHint, kParamProcessBHint, kParamProcessAHint};
        for (int i = 0; i < 4; ++i) {
            BooleanParamDescriptor* param = desc.defineBooleanParam(names[i]);
            param->setLabel(labels[i]);
            param->setHint(hints[i]);
            param->setDefault(true);
#ifdef OFX_EXTENSIONS_NUKE
            if (i < 3) {
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
            }
#endif
            if (page) {
                page->addChild(*param);
            }
        }
    }
    {
        std::vector<std::string> clipsForChannels(1);
        clipsForChannels[0] = kClipUV;
        const char* const names[2] = {kParamChannelU, kParamChannelV};
        const char* const labels[2] = {kParamChannelULabel, kParamChannelVLabel};
        const char* const hints[2] = {kParamChannelUHint, kParamChannelVHint};
        for (int i = 0; i < 2; ++i) {
            ChoiceParamDescriptor* param;
            if (gIsMultiPlaneV2) {
                param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, names[i], labels[i], hints[i]);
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
            param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamAlpha, kParamAlphaLabel, kParamAlphaHint);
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
        // 0 is the knob default of the reference node, as created by a script. The default of a node created from
        // the GUI menu is pending (a GUI probe): change it here if it differs.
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
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamMethod);
        param->setLabel(kParamMethodLabel);
        param->setHint(kParamMethodHint);
        assert(param->getNOptions() == (int)eMethodScatter);
        param->appendOption(kParamMethodOptionScatter);
        assert(param->getNOptions() == (int)eMethodGather);
        param->appendOption(kParamMethodOptionGather);
        param->setDefault( (int)eMethodScatter );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamBlackOutside);
        param->setLabel(kParamBlackOutsideLabel);
        param->setHint(kParamBlackOutsideHint);
        param->setDefault(false);
        param->setAnimates(false);
#ifdef OFX_EXTENSIONS_NUKE
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamLockBorder);
        param->setLabel(kParamLockBorderLabel);
        param->setHint(kParamLockBorderHint);
        param->setDefault(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamEdgeDefects);
        param->setLabel(kParamEdgeDefectsLabel);
        param->setHint(kParamEdgeDefectsHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskMixDescribeParams(desc, page);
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
