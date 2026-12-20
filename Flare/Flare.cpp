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
 * OFX Flare plugin: a lens flare element (a ring, a disc or a polygon) added to the image.
 * The algorithm is described in Flare.md.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <cstdint>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsMultiThread.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsNoise.h" // OFX::Noise::hash32
#include "ofxsPositionInteract.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "FlareOFX"
#define kPluginGrouping "Draw"
#define kPluginDescription \
    "Add a lens flare element to the image: a ring, a disc or a polygon, with optional chromatic effects.\n" \
    "The flare is drawn from three radii: inside the inner radius, it is Inner Color; between the inner and the " \
    "middle radius, it goes to Ring Color; between the middle and the outer radius, it fades to black (raised " \
    "cosines, shaped by Inner Falloff and Outer Falloff). The flare is added to the RGB channels of the input " \
    "(alpha is left as it is).\n" \
    "Its center is on the line from the light (Position) to the center of the project, at Offset (0: the light, " \
    "1: the center of the project). Edge Flattening turns the circle into a polygon of Corners corners, with " \
    "corners rounded by Corner Sharpness. The Asymmetry parameters darken sections of the flare around its " \
    "circumference. Chroma Spread scales red outward and blue inward, Chroma Shift moves red and blue in " \
    "opposite directions. The flare fades out as the light leaves the frame (Visibility In and Out, relative " \
    "to the frame), and its brightness may be multiplied by a channel of the input at the light (Visibility " \
    "Mask). Repeat draws several flares along the same line, each one varied at random.\n" \
    "The positions and radii are in canonical coordinates (pixels at full resolution, times the pixel aspect " \
    "ratio along x)."
#define kPluginIdentifier "net.sf.openfx.Flare"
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

#define kPageMulti "multi"
#define kPageMultiLabel "Multi"
#define kPagePresets "presets"
#define kPagePresetsLabel "Presets"

#define kParamPosition "position"
#define kParamPositionLabel "Position"
#define kParamPositionHint "The position of the light. The flare is on the line from the light to the center of the " \
    "project, at Offset."

#define kParamOffset "offset"
#define kParamOffsetLabel "Offset"
#define kParamOffsetHint "The position of the flare on the line from the light (0) to the center of the project (1)."

#define kParamRadius "radius"
#define kParamRadiusLabel "Radius"
#define kParamRadiusHint "The inner, middle and outer radii of the flare. Inside the inner radius, the flare is " \
    "Inner Color; at the middle radius, Ring Color; beyond the outer radius, nothing is drawn."

#define kParamSizeMult "sizeMult"
#define kParamSizeMultLabel "Size Mult"
#define kParamSizeMultHint "Multiplies the three radii (a negative value: by its absolute value)."

#define kParamAnamorph "anamorph"
#define kParamAnamorphLabel "Anamorph"
#define kParamAnamorphHint "Stretches the flare horizontally by this factor, as with an anamorphic lens, and squeezes " \
    "it vertically by the same factor (a negative value: by its absolute value). At 0, no flare is drawn."

#define kParamRingColor "ringColor"
#define kParamRingColorLabel "Ring Color"
#define kParamRingColorHint "The color of the flare at its middle radius."

#define kParamInnerColor "innerColor"
#define kParamInnerColorLabel "Inner Color"
#define kParamInnerColorHint "The color of the flare inside its inner radius."

#define kParamOuterFalloff "outerFalloff"
#define kParamOuterFalloffLabel "Outer Falloff"
#define kParamOuterFalloffHint "The shape of the fade from Ring Color at the middle radius to black at the outer " \
    "radius, per channel: above 1, the ring fades faster; below 1, slower; at 0, it ends at the outer radius " \
    "without a fade; below 0, it oscillates."

#define kParamInnerFalloff "innerFalloff"
#define kParamInnerFalloffLabel "Inner Falloff"
#define kParamInnerFalloffHint "The shape of the fade from Ring Color at the middle radius to Inner Color at the " \
    "inner radius, per channel: above 1, the ring fades faster; below 1, slower; at 0, it ends at the inner radius " \
    "without a fade; below 0, it oscillates."

#define kParamChromaSpread "chromaSpread"
#define kParamChromaSpreadLabel "Chroma Spread"
#define kParamChromaSpreadHint "Scales the radii of red by 1 + Chroma Spread, and those of blue by 1 / (1 + Chroma " \
    "Spread): positive values move red outward and blue inward. From -1 down, red vanishes and blue fills the " \
    "frame with the value at its center (Inner Color, or Ring Color when the inner radius is 0)."

#define kParamChromaShift "chromaShift"
#define kParamChromaShiftLabel "Chroma Shift"
#define kParamChromaShiftHint "Moves red by this distance along the angle below, and blue by the opposite."

#define kParamChromaShiftAngle "chromaShiftAngle"
#define kParamChromaShiftAngleLabel "Angle"
#define kParamChromaShiftAngleHint "The direction of the chroma shift, in degrees, counterclockwise from the x axis."

#define kParamChromaShiftAngleRel "chromaShiftAngleRel"
#define kParamChromaShiftAngleRelLabel "Rel"
#define kParamChromaShiftAngleRelHint "The angle of the chroma shift is relative to the direction from the light to " \
    "the center of the project."

#define kParamBrightness "brightness"
#define kParamBrightnessLabel "Brightness"
#define kParamBrightnessHint "Multiplies the flare."

#define kParamVisIn "visIn"
#define kParamVisInLabel "In"
#define kParamVisInHint "The distance of the light from the center of the frame, relative to the half diagonal of the " \
    "frame, up to which the flare is fully visible."

#define kParamVisOut "visOut"
#define kParamVisOutLabel "Out"
#define kParamVisOutHint "The distance of the light from the center of the frame, relative to the half diagonal of " \
    "the frame, from which the flare is invisible (in between, it fades with a raised cosine). Out takes precedence " \
    "over In: with Out at or below In, the flare is fully visible up to Out and invisible from it."

#define kParamVisMask "visMask"
#define kParamVisMaskLabel "Mask"
#define kParamVisMaskHint "The channel of the input whose value at the light, blurred by Mask Blur, multiplies the " \
    "flare (e.g. the matte of an object that hides the light)."
#define kParamVisMaskOptionNone "None", "No mask.", "none"
#define kParamVisMaskOptionR "R", "The red channel.", "r"
#define kParamVisMaskOptionG "G", "The green channel.", "g"
#define kParamVisMaskOptionB "B", "The blue channel.", "b"
#define kParamVisMaskOptionA "A", "The alpha channel.", "a"
enum class VisMaskEnum
{
    eVisMaskNone = 0,
    eVisMaskR,
    eVisMaskG,
    eVisMaskB,
    eVisMaskA,
};

#define kParamVisMaskSize "visMaskSize"
#define kParamVisMaskSizeLabel "Mask Blur"
#define kParamVisMaskSizeHint "The radius over which the mask is averaged around the light, in canonical coordinates."

#define kParamCorners "corners"
#define kParamCornersLabel "Corners"
#define kParamCornersHint "The number of corners of the polygon of Edge Flattening (fewer than 3: a circle)."

#define kParamFlattening "flattening"
#define kParamFlatteningLabel "Edge Flattening"
#define kParamFlatteningHint "0 draws a circle, 1 a polygon whose edges touch the circle, in between a blend of both."

#define kParamSharpness "sharpness"
#define kParamSharpnessLabel "Corner Sharpness"
#define kParamSharpnessHint "The sharpness of the corners of the polygon: 1 draws sharp corners, lower values round " \
    "them, and 0 draws the circle that the edges touch."

#define kParamCornersAngle "cornersAngle"
#define kParamCornersAngleLabel "Angle"
#define kParamCornersAngleHint "The direction of the first corner of the polygon, in degrees, counterclockwise from the " \
    "x axis."

#define kParamCornersAngleRel "cornersAngleRel"
#define kParamCornersAngleRelLabel "Rel"
#define kParamCornersAngleRelHint "The angle of the corners is relative to the direction from the light to the center " \
    "of the project."

#define kParamAsymRepeat "asymRepeat"
#define kParamAsymRepeatLabel "Repeat"
#define kParamAsymRepeatHint "The number of bright sections around the flare."

#define kParamAsymMultiplier "asymMultiplier"
#define kParamAsymMultiplierLabel "Multiplier"
#define kParamAsymMultiplierHint "The brightness of the flare between its bright sections (1: no asymmetry)."

#define kParamAsymFalloff "asymFalloff"
#define kParamAsymFalloffLabel "Falloff"
#define kParamAsymFalloffHint "The shape of the fade between the sections: above 1, the bright sections are narrower."

#define kParamAsymAngle "asymAngle"
#define kParamAsymAngleLabel "Angle"
#define kParamAsymAngleHint "The direction of the first bright section, in degrees, counterclockwise from the x axis."

#define kParamAsymAngleRel "asymAngleRel"
#define kParamAsymAngleRelLabel "Rel"
#define kParamAsymAngleRelHint "The angle of the asymmetry is relative to the direction from the light to the center " \
    "of the project."

#define kParamMultNum "multNum"
#define kParamMultNumLabel "Repeat"
#define kParamMultNumHint "The number of flares. With more than one, every flare is varied at random by the " \
    "parameters below."

#define kParamMultSeed "multSeed"
#define kParamMultSeedLabel "Seed"
#define kParamMultSeedHint "The seed of every random variation of the flares."

#define kParamMultOffset "multOffset"
#define kParamMultOffsetLabel "Random Offset"
#define kParamMultOffsetHint "The random variation of the offset of each flare along the line from the light to the " \
    "center."

#define kParamMultSize "multSize"
#define kParamMultSizeLabel "...Size"
#define kParamMultSizeHint "The random variation of the size of each flare, relative to it."

#define kParamMultColor "multColor"
#define kParamMultColorLabel "...Hue"
#define kParamMultColorHint "The random variation of the hue of each flare, in turns."

#define kParamMultBrightness "multBrightness"
#define kParamMultBrightnessLabel "...Brightness"
#define kParamMultBrightnessHint "The random variation of the brightness of each flare, relative to it."

#define kParamMultVisibility "multVisibility"
#define kParamMultVisibilityLabel "...Visibility"
#define kParamMultVisibilityHint "The probability that each flare is hidden."

#define kParamMultFlattening "multFlattening"
#define kParamMultFlatteningLabel "...Edge Flattening"
#define kParamMultFlatteningHint "The random variation of the edge flattening of each flare."

#define kParamMultRotate "multRotate"
#define kParamMultRotateLabel "...Rotation"
#define kParamMultRotateHint "The random variation of the angle of the corners of each flare, in turns."

#define kSeedSuffix "Seed"
#define kSeedHint "The seed of this variation."

#define kParamPresetMultiPenta "presetMultiPenta"
#define kParamPresetLgRainbow "presetLgRainbow"
#define kParamPresetBright "presetBright"
#define kParamPresetManyBright "presetManyBright"
#define kParamPresetSymmetry4 "presetSymmetry4"
#define kParamPresetReset "presetReset"

// the random variations: their param names and default seeds
static const char* const kMultParams[7] = {
    kParamMultOffset, kParamMultSize, kParamMultColor, kParamMultBrightness, kParamMultVisibility,
    kParamMultFlattening, kParamMultRotate,
};
static const int kMultSeedDefaults[7] = { 48235, 94335, 77088, 75021, 68995, 45203, 49429 };
enum MultIndex
{
    eMultOffset = 0, eMultSize, eMultColor, eMultBrightness, eMultVisibility, eMultFlattening, eMultRotate,
};

struct FlarePositionParam
{
    static const char * name() { return kParamPosition; }
    static const char * interactiveName() { return NULL; }
};

// The raised cosine of a fade over w in [0, 1], shaped by the falloff f: 1 at w = 0, 0 at w = 1, through
// (1 + cos(pi (1 - (1 - w)^f))) / 2 (f = 1: the plain raised cosine; above 1, it falls faster; 0: no fade, 1 up to
// w = 1 included; below 0, (1 - w)^f grows without bound and the fade oscillates, faster and faster towards w = 1).
// Where the power overflows, the cosine has no value: the mean of its oscillation, 1/2
inline double
flareFade(double w,
          double f)
{
    if ( !(w > 0.) ) {
        return 1.;
    }
    const double c = std::cos( OFXS_PI * ( 1. - std::pow( (std::max)(0., 1. - w), f ) ) );

    return (c == c) ? 0.5 * (1. + c) : 0.5;
}

// The radial profile of one channel at the distance d from the center: Inner Color inside r1, then towards Ring
// Color at r2 (the inner fade, mirrored), then towards 0 at r3 (the outer fade)
inline double
flareProfile(double d,
             double r1,
             double r2,
             double r3,
             double inner,
             double ring,
             double innerFalloff,
             double outerFalloff)
{
    if (d < r1) {
        return inner;
    }
    if (d < r2) {
        return inner + (ring - inner) * flareFade( (r2 - d) / (r2 - r1), innerFalloff );
    }
    if (d < r3) {
        return ring * flareFade( (d - r2) / (r3 - r2), outerFalloff );
    }

    return 0.;
}

// The radius of the rounded corners of the polygon, relative to the radius of its inscribed circle, as a function
// of Corner Sharpness: 1 at 0 (the inscribed circle), 0 from 2 on (the sharp polygon), linear between the values
// measured on renders of five corners (tests/nuke/cases/Flare.py; below 0, the circle)
inline double
flareRoundness(double sharpness)
{
    static const double s[] = { 0., 0.1, 0.25, 0.5, 0.75, 0.9, 1., 2. };
    static const double r[] = { 1., 0.9507, 0.7937, 0.5329, 0.3083, 0.1557, 0.0183, 0. };
    const int n = (int)( sizeof(s) / sizeof(s[0]) );
    if ( !(sharpness > s[0]) ) {
        return r[0];
    }
    for (int i = 1; i < n; ++i) {
        if (sharpness < s[i]) {
            const double t = (sharpness - s[i - 1]) / (s[i] - s[i - 1]);

            return r[i - 1] + t * (r[i] - r[i - 1]);
        }
    }

    return r[n - 1];
}

// The polygon of Edge Flattening, of n corners (n >= 3), of circumradius 1, with its edges at h = cos(pi / n)
// from the center, and each corner rounded by an arc of radius rho tangent to both of its edges: rho = h (1 -
// sharpness) (flareRoundness), so that a sharpness of 0 gives the circle of radius h that the edges touch, and 2
// the sharp polygon. factor(a) is the inverse of the radius of that curve along the angle a from a corner: the distance d
// of a point becomes d * factor, so that the curve is the unit circle of the profile (see Flare.md).
struct FlarePolygon
{
    int n = 0; // 0: a circle
    double half = 0.; // pi / n
    double h = 1.; // cos(pi / n)
    double rho = 0.; // the radius of the rounded corners
    double dist = 1.; // the distance of the center of the arc of a corner from the center
    double tangent = 0.; // the angle from an edge normal where the arc starts

    void set(int corners,
             double sharpness)
    {
        if (corners < 3) {
            n = 0;

            return;
        }
        n = corners;
        half = OFXS_PI / n;
        h = std::cos(half);
        rho = h * flareRoundness(sharpness);
        dist = (h - rho) / h;
        tangent = std::atan2(dist * std::sin(half), h);
    }

    // the factor at the angle a (radians) from a corner: 1 / (the radius of the curve along a)
    double factor(double a) const
    {
        if (n == 0) {
            return 1.;
        }
        const double period = 2. * half;
        double e = std::fmod(a, period);
        if (e < 0.) {
            e += period;
        }
        // the angle from the normal of the nearest edge, in [0, half]
        const double fromNormal = std::abs(e - half);
        if ( (fromNormal <= tangent) || (rho <= 0.) ) {
            return std::cos(fromNormal) / h;
        }
        // on the arc: the angle from the corner direction
        const double delta = half - fromNormal;
        const double sd = dist * std::sin(delta);
        const double b = dist * std::cos(delta) + std::sqrt( (std::max)(0., rho * rho - sd * sd) );

        return (b > 0.) ? 1. / b : 1.;
    }
};

// One flare to draw, in canonical coordinates
struct FlareElement
{
    OfxPointD center = {0., 0.};
    double r[3][3] = {}; // the radii of each channel (inner, middle, outer)
    double inner[3] = {};
    double ring[3] = {};
    double innerFalloff[3] = {};
    double outerFalloff[3] = {};
    double gain[3] = {}; // brightness times visibility
    bool flat[3] = {}; // an infinite flare: its value at the center everywhere
    OfxPointD shift = {0., 0.}; // the chroma shift of red (blue: the opposite)
    double anamorph = 1.;
    double flattening = 0.;
    FlarePolygon polygon;
    double cornersAngle = 0.; // radians
    int asymRepeat = 1;
    double asymMultiplier = 1.;
    double asymFalloff = 1.;
    double asymAngle = 0.; // radians
};

// The value of one channel c of the flare e at the canonical point (x, y)
inline double
flareValue(const FlareElement& e,
           int c,
           double x,
           double y)
{
    const double sign = (c == 0) ? 1. : (c == 2) ? -1. : 0.;
    const double dx = (x - e.center.x - sign * e.shift.x) / e.anamorph;
    const double dy = (y - e.center.y - sign * e.shift.y) * e.anamorph;
    double d = e.flat[c] ? 0. : std::sqrt(dx * dx + dy * dy);
    const double theta = std::atan2(dy, dx);
    if ( (e.polygon.n != 0) && (e.flattening != 0.) && (d > 0.) ) {
        d *= 1. + e.flattening * (e.polygon.factor(theta - e.cornersAngle) - 1.);
    }
    double v = flareProfile(d, e.r[c][0], e.r[c][1], e.r[c][2], e.inner[c], e.ring[c], e.innerFalloff[c], e.outerFalloff[c]);
    if (v == 0.) {
        return 0.;
    }
    if ( (e.asymRepeat != 0) && (e.asymMultiplier != 1.) ) {
        double phase = std::remainder(e.asymRepeat * (theta - e.asymAngle), 2. * OFXS_PI);
        const double w = std::abs(phase) / OFXS_PI;
        const double s = flareFade(w, e.asymFalloff);
        v *= e.asymMultiplier + (1. - e.asymMultiplier) * s;
    }

    return v * e.gain[c];
}

// A random number in [-1, 1] for the flare k of the variation of seed seed (the master seed mixed in)
inline double
flareRandom(int masterSeed,
            int seed,
            int k)
{
    const uint32_t h = Noise::hash32( (uint32_t)k, Noise::hash32( (uint32_t)seed, (uint32_t)masterSeed ) );

    return h / 2147483647.5 - 1.;
}

// A rotation of the hue of the RGB color by the angle a (radians), around the grey axis
inline void
flareRotateHue(double a,
               double rgb[3])
{
    const double c = std::cos(a), s = std::sin(a);
    const double k = 1. / 3., q = std::sqrt(1. / 3.);
    const double m00 = c + (1. - c) * k, m01 = k * (1. - c) - q * s, m02 = k * (1. - c) + q * s;
    const double m10 = k * (1. - c) + q * s, m11 = c + k * (1. - c), m12 = k * (1. - c) - q * s;
    const double m20 = k * (1. - c) - q * s, m21 = k * (1. - c) + q * s, m22 = c + k * (1. - c);
    const double r = rgb[0], g = rgb[1], b = rgb[2];
    rgb[0] = m00 * r + m01 * g + m02 * b;
    rgb[1] = m10 * r + m11 * g + m12 * b;
    rgb[2] = m20 * r + m21 * g + m22 * b;
}

// Runs f(y1, y2) on the rows [y1, y2) of [rowBegin, rowEnd), split over the host's threads
template <class F>
class FlareRows
    : public MultiThread::Processor
{
public:
    FlareRows(int rowBegin,
              int rowEnd,
              const F& f)
        : _rowBegin(rowBegin)
        , _rowEnd(rowEnd)
        , _f(f)
    {
    }

    void multiThreadFunction(unsigned int threadID,
                             unsigned int nThreads) OVERRIDE FINAL
    {
        int y1 = 0, y2 = 0;
        MultiThread::getThreadRange(threadID, nThreads, _rowBegin, _rowEnd, &y1, &y2);
        if (y1 < y2) {
            _f(y1, y2);
        }
    }

private:
    int _rowBegin;
    int _rowEnd;
    const F& _f;
};

// The weights of the visibility mask along one axis, around l with radius r (in pixels): w(d) = (1 - (d/r)^2)^2 for
// |d| < r, d from l to the pixel centers (the nearest pixel alone if no center is within r). w holds the weights
// of the pixels from lo, within the image's [b1, b2);
// total is their sum over the whole axis (outside the image too, where the mask is black), in closed form when the
// box is too large to sum.
struct FlareMaskAxis
{
    int lo = 0;
    std::vector<double> w;
    double total = 0.;
};

inline double
flareMaskWeight(double d,
                double r)
{
    const double t = d / r;
    if ( !(t < 1.) ) {
        return 0.;
    }
    const double q = 1. - t * t;

    return q * q;
}

inline void
flareMaskAxis1D(double l,
                double r,
                int b1,
                int b2,
                FlareMaskAxis* a)
{
    // the pixels whose centers can be within r of l (doubles: l and r may be of any size)
    const double x1 = std::floor(l - r), x2 = std::ceil(l + r);
    const double kSumMax = 1 << 22; // (the sum of more weights is the integral, 16 r / 15, within rounding)
    a->total = 0.;
    if ( (std::abs(x1) < 1e15) && (std::abs(x2) < 1e15) && (x2 - x1 <= kSumMax) ) {
        for (double x = x1; x <= x2; x += 1.) {
            a->total += flareMaskWeight(std::abs(x + 0.5 - l), r);
        }
    } else {
        a->total = r * 16. / 15.;
    }
    a->lo = 0;
    a->w.clear();
    if ( (a->total == 0.) && (std::abs(l) < 1e15) ) {
        // no pixel center within r (a radius below half a pixel, at a low render scale): the nearest pixel, as
        // with a radius of 0
        const double x = std::floor(l);
        a->total = 1.;
        if ( (x >= b1) && (x < b2) ) {
            a->lo = (int)x;
            a->w.push_back(1.);
        }

        return;
    }
    const double lo = (std::max)(x1, (double)b1), hi = (std::min)(x2, b2 - 1.);
    if (lo <= hi) { // (false if l or r is NaN)
        a->lo = (int)lo;
        for (int x = a->lo; x <= (int)hi; ++x) {
            a->w.push_back( flareMaskWeight(std::abs(x + 0.5 - l), r) );
        }
    }
}

// The mean of the channel c of src around (lx, ly), weighted by w along x (radius rx) and along y (radius ry), black
// outside the image; with a radius of 0, the pixel at (lx, ly). Separable: the weights are computed once per axis and
// only the pixels where the box meets the image are read, checking abort() once per row (0 if aborted).
template <class PIX, int nComponents, int maxValue>
double
flareMaskMean(const ImageEffect& effect,
              const Image& src,
              int c,
              double lx,
              double ly,
              double rx,
              double ry)
{
    const OfxRectI& b = src.getBounds();
    if ( !(rx > 0.) || !(ry > 0.) ) {
        const double px = std::floor(lx), py = std::floor(ly);
        if ( !(px >= b.x1) || !(px < b.x2) || !(py >= b.y1) || !(py < b.y2) ) {
            return 0.;
        }
        const PIX* p = (const PIX*)src.getPixelAddress( (int)px, (int)py );

        return p ? p[c] / (double)maxValue : 0.;
    }
    FlareMaskAxis ax, ay;
    flareMaskAxis1D(lx, rx, b.x1, b.x2, &ax);
    flareMaskAxis1D(ly, ry, b.y1, b.y2, &ay);
    if ( !(ax.total > 0.) || !(ay.total > 0.) ) {
        return 0.;
    }
    double sum = 0.;
    for (std::size_t j = 0; j < ay.w.size(); ++j) {
        if ( effect.abort() ) {
            return 0.;
        }
        if (ay.w[j] == 0.) {
            continue;
        }
        const PIX* p = (const PIX*)src.getPixelAddress(ax.lo, ay.lo + (int)j);
        if (!p) {
            continue;
        }
        double row = 0.;
        for (std::size_t i = 0; i < ax.w.size(); ++i, p += nComponents) {
            row += ax.w[i] * p[c];
        }
        sum += ay.w[j] * row / maxValue;
    }

    return sum / (ax.total * ay.total);
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class FlarePlugin
    : public ImageEffect
{
public:
    FlarePlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        _position = fetchDouble2DParam(kParamPosition);
        _offset = fetchDoubleParam(kParamOffset);
        _radius = fetchDouble3DParam(kParamRadius);
        _sizeMult = fetchDoubleParam(kParamSizeMult);
        _anamorph = fetchDoubleParam(kParamAnamorph);
        _ringColor = fetchRGBParam(kParamRingColor);
        _innerColor = fetchRGBParam(kParamInnerColor);
        _outerFalloff = fetchRGBParam(kParamOuterFalloff);
        _innerFalloff = fetchRGBParam(kParamInnerFalloff);
        _chromaSpread = fetchDoubleParam(kParamChromaSpread);
        _chromaShift = fetchDoubleParam(kParamChromaShift);
        _chromaShiftAngle = fetchDoubleParam(kParamChromaShiftAngle);
        _chromaShiftAngleRel = fetchBooleanParam(kParamChromaShiftAngleRel);
        _brightness = fetchRGBParam(kParamBrightness);
        _visIn = fetchDoubleParam(kParamVisIn);
        _visOut = fetchDoubleParam(kParamVisOut);
        _visMask = fetchChoiceParam(kParamVisMask);
        _visMaskSize = fetchDoubleParam(kParamVisMaskSize);
        _corners = fetchIntParam(kParamCorners);
        _flattening = fetchDoubleParam(kParamFlattening);
        _sharpness = fetchDoubleParam(kParamSharpness);
        _cornersAngle = fetchDoubleParam(kParamCornersAngle);
        _cornersAngleRel = fetchBooleanParam(kParamCornersAngleRel);
        _asymRepeat = fetchIntParam(kParamAsymRepeat);
        _asymMultiplier = fetchDoubleParam(kParamAsymMultiplier);
        _asymFalloff = fetchDoubleParam(kParamAsymFalloff);
        _asymAngle = fetchDoubleParam(kParamAsymAngle);
        _asymAngleRel = fetchBooleanParam(kParamAsymAngleRel);
        _multNum = fetchIntParam(kParamMultNum);
        _multSeed = fetchIntParam(kParamMultSeed);
        for (int i = 0; i < 7; ++i) {
            _mult[i] = fetchDoubleParam(kMultParams[i]);
            _multSeeds[i] = fetchIntParam(std::string(kMultParams[i]) + kSeedSuffix);
        }
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    template <class PIX, int nComponents, int maxValue>
    void renderForBitDepth(const RenderArguments &args);

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    // the flares at time; visibility: the factor of the light's position in the frame, mask: the factor of the
    // visibility mask
    void getElements(double time, double par, double mask, std::vector<FlareElement>* elements) const;

    // the light, the center of the project
    OfxPointD getLight(double time) const;
    OfxPointD getProjectCenter() const;

    // the visibility mask's box around the light, in canonical coordinates (empty: no mask)
    bool getMaskBox(double time, OfxRectD* box) const;

    void setPreset(const std::string& name);

private:
    Clip *_dstClip;
    Clip *_srcClip;
    Double2DParam* _position;
    DoubleParam* _offset;
    Double3DParam* _radius;
    DoubleParam* _sizeMult;
    DoubleParam* _anamorph;
    RGBParam* _ringColor;
    RGBParam* _innerColor;
    RGBParam* _outerFalloff;
    RGBParam* _innerFalloff;
    DoubleParam* _chromaSpread;
    DoubleParam* _chromaShift;
    DoubleParam* _chromaShiftAngle;
    BooleanParam* _chromaShiftAngleRel;
    RGBParam* _brightness;
    DoubleParam* _visIn;
    DoubleParam* _visOut;
    ChoiceParam* _visMask;
    DoubleParam* _visMaskSize;
    IntParam* _corners;
    DoubleParam* _flattening;
    DoubleParam* _sharpness;
    DoubleParam* _cornersAngle;
    BooleanParam* _cornersAngleRel;
    IntParam* _asymRepeat;
    DoubleParam* _asymMultiplier;
    DoubleParam* _asymFalloff;
    DoubleParam* _asymAngle;
    BooleanParam* _asymAngleRel;
    IntParam* _multNum;
    IntParam* _multSeed;
    DoubleParam* _mult[7];
    IntParam* _multSeeds[7];
};

OfxPointD
FlarePlugin::getLight(double time) const
{
    OfxPointD p;
    _position->getValueAtTime(time, p.x, p.y);

    return p;
}

OfxPointD
FlarePlugin::getProjectCenter() const
{
    const OfxPointD offset = getProjectOffset();
    const OfxPointD size = getProjectSize();
    OfxPointD c = { offset.x + 0.5 * size.x, offset.y + 0.5 * size.y };

    return c;
}

// The visibility of the light (FlarePlugin::getElements): 1 where its distance from the center of the frame,
// relative to the half diagonal of the frame, is In or less, 0 from Out on, a raised cosine in between. The
// distances are in pixels (canonical x divided by the pixel aspect ratio), so that the frame's corners are at 1.
inline double
flareVisibility(const OfxPointD& light,
                const OfxPointD& center,
                const OfxPointD& size,
                double par,
                double visIn,
                double visOut)
{
    const double hx = 0.5 * size.x / par, hy = 0.5 * size.y;
    const double halfDiagonal = std::sqrt(hx * hx + hy * hy);
    if ( !(halfDiagonal > 0.) ) {
        return 1.;
    }
    const double dx = (light.x - center.x) / par, dy = light.y - center.y;
    const double u = std::sqrt(dx * dx + dy * dy) / halfDiagonal;
    // (Out first: with Out at In or less, the flare is invisible from Out on)
    if (u >= visOut) {
        return 0.;
    }
    if (u <= visIn) {
        return 1.;
    }

    return 0.5 * ( 1. + std::cos( OFXS_PI * (u - visIn) / (visOut - visIn) ) );
}

void
FlarePlugin::getElements(double time,
                         double par,
                         double mask,
                         std::vector<FlareElement>* elements) const
{
    elements->clear();
    const OfxPointD light = getLight(time);
    const OfxPointD center = getProjectCenter();
    // the direction from the light to the center (0 if they coincide)
    const double toCenter = ( (center.x != light.x) || (center.y != light.y) ) ? std::atan2(center.y - light.y, center.x - light.x) : 0.;
    const double visibility = flareVisibility( light, center, getProjectSize(), par, _visIn->getValueAtTime(time), _visOut->getValueAtTime(time) ) * mask;
    if ( !(visibility > 0.) ) {
        return;
    }
    const double offset = _offset->getValueAtTime(time);
    double r1, r2, r3;
    _radius->getValueAtTime(time, r1, r2, r3);
    const double sizeMult = _sizeMult->getValueAtTime(time);
    const double anamorph = _anamorph->getValueAtTime(time);
    if (anamorph == 0.) {
        // (the limit of a flare squeezed horizontally to no width; a negative Anamorph is its absolute value)
        return;
    }
    double ring[3], inner[3], ofo[3], ifo[3], bright[3];
    _ringColor->getValueAtTime(time, ring[0], ring[1], ring[2]);
    _innerColor->getValueAtTime(time, inner[0], inner[1], inner[2]);
    _outerFalloff->getValueAtTime(time, ofo[0], ofo[1], ofo[2]);
    _innerFalloff->getValueAtTime(time, ifo[0], ifo[1], ifo[2]);
    _brightness->getValueAtTime(time, bright[0], bright[1], bright[2]);
    const double spread = _chromaSpread->getValueAtTime(time);
    const double shift = _chromaShift->getValueAtTime(time);
    const double shiftAngle = _chromaShiftAngle->getValueAtTime(time) * OFXS_PI / 180. +
                              (_chromaShiftAngleRel->getValueAtTime(time) ? toCenter : 0.);
    const int corners = _corners->getValueAtTime(time);
    const double flattening = _flattening->getValueAtTime(time);
    const double sharpness = _sharpness->getValueAtTime(time);
    const double cornersAngle = _cornersAngle->getValueAtTime(time) * OFXS_PI / 180. +
                                (_cornersAngleRel->getValueAtTime(time) ? toCenter : 0.);
    const int asymRepeat = _asymRepeat->getValueAtTime(time);
    const double asymMultiplier = _asymMultiplier->getValueAtTime(time);
    const double asymFalloff = _asymFalloff->getValueAtTime(time);
    const double asymAngle = _asymAngle->getValueAtTime(time) * OFXS_PI / 180. +
                             (_asymAngleRel->getValueAtTime(time) ? toCenter : 0.);
    const int num = _multNum->getValueAtTime(time);
    const int masterSeed = _multSeed->getValueAtTime(time);
    double mult[7];
    int seeds[7];
    for (int i = 0; i < 7; ++i) {
        mult[i] = _mult[i]->getValueAtTime(time);
        seeds[i] = _multSeeds[i]->getValueAtTime(time);
    }
    // the spread of the radii of each channel: red shrinks to nothing at a spread of -1 and stays so below; blue
    // grows without bound towards -1 and stays infinite below (spreadScale 0 and flat: the flare's center value
    // everywhere)
    const bool blueFlat = !(1. + spread > 0.);
    const double spreadScale[3] = { (std::max)(0., 1. + spread), 1., blueFlat ? 1. : 1. / (1. + spread) };
    const bool varied = num > 1;
    for (int k = 0; k < (std::max)(num, 0); ++k) {
        double u[7] = {};
        if (varied) {
            for (int i = 0; i < 7; ++i) {
                u[i] = flareRandom(masterSeed, seeds[i], k);
            }
            // visibility: each flare is hidden with the probability ...Visibility
            if ( 0.5 * (u[eMultVisibility] + 1.) < mult[eMultVisibility] ) {
                continue;
            }
        }
        FlareElement e;
        const double o = offset + mult[eMultOffset] * u[eMultOffset];
        e.center.x = light.x + o * (center.x - light.x);
        e.center.y = light.y + o * (center.y - light.y);
        const double size = std::abs( sizeMult * (1. + mult[eMultSize] * u[eMultSize]) );
        double ringK[3] = { ring[0], ring[1], ring[2] };
        double innerK[3] = { inner[0], inner[1], inner[2] };
        if (varied && mult[eMultColor] != 0.) {
            const double a = 2. * OFXS_PI * mult[eMultColor] * u[eMultColor];
            flareRotateHue(a, ringK);
            flareRotateHue(a, innerK);
        }
        const double gain = visibility * (1. + mult[eMultBrightness] * u[eMultBrightness]);
        for (int c = 0; c < 3; ++c) {
            e.r[c][0] = r1 * size * spreadScale[c];
            e.r[c][1] = r2 * size * spreadScale[c];
            e.r[c][2] = r3 * size * spreadScale[c];
            e.inner[c] = innerK[c];
            e.ring[c] = ringK[c];
            e.innerFalloff[c] = ifo[c];
            e.outerFalloff[c] = ofo[c];
            e.gain[c] = bright[c] * gain;
        }
        e.shift.x = shift * std::cos(shiftAngle);
        e.shift.y = shift * std::sin(shiftAngle);
        e.anamorph = std::abs(anamorph);
        e.flat[2] = blueFlat;
        e.flattening = flattening + mult[eMultFlattening] * u[eMultFlattening];
        e.polygon.set(corners, sharpness);
        e.cornersAngle = cornersAngle + 2. * OFXS_PI * mult[eMultRotate] * u[eMultRotate];
        e.asymRepeat = asymRepeat;
        e.asymMultiplier = asymMultiplier;
        e.asymFalloff = asymFalloff;
        e.asymAngle = asymAngle;
        elements->push_back(e);
    }
} // FlarePlugin::getElements

bool
FlarePlugin::getMaskBox(double time,
                        OfxRectD* box) const
{
    if ( !_srcClip || !_srcClip->isConnected() || ( _visMask->getValueAtTime(time) == (int)VisMaskEnum::eVisMaskNone ) ) {
        return false;
    }
    const OfxPointD light = getLight(time);
    const double s = (std::max)(0., _visMaskSize->getValueAtTime(time));
    box->x1 = light.x - s;
    box->x2 = light.x + s;
    box->y1 = light.y - s;
    box->y2 = light.y + s;

    return true;
}

// The input's RoD and the project's frame: the flare is drawn over the frame
bool
FlarePlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                   OfxRectD &rod)
{
    const OfxPointD offset = getProjectOffset();
    const OfxPointD size = getProjectSize();
    OfxRectD frame = { offset.x, offset.y, offset.x + size.x, offset.y + size.y };
    rod = frame;
    if ( _srcClip && _srcClip->isConnected() ) {
        const OfxRectD srcRoD = _srcClip->getRegionOfDefinition(args.time);
        if ( Coords::rectIsInfinite(srcRoD) ) {
            return false;
        }
        Coords::rectBoundingBox(srcRoD, frame, &rod);
    }

    return true;
}

// The RoI and the box of the visibility mask around the light
void
FlarePlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                  RegionOfInterestSetter &rois)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    OfxRectD roi = args.regionOfInterest;
    OfxRectD box;
    if ( getMaskBox(args.time, &box) ) {
        // (a pixel more, for the pixels that the box covers in part)
        OfxRectD b = box;
        b.x1 -= 1.; b.y1 -= 1.; b.x2 += 1.; b.y2 += 1.;
        Coords::rectBoundingBox(roi, b, &roi);
    }
    rois.setRegionOfInterest(*_srcClip, roi);
}

template <class PIX, int nComponents, int maxValue>
void
FlarePlugin::renderForBitDepth(const RenderArguments &args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    if ( ( dst->getPixelDepth() != _dstClip->getPixelDepth() ) ||
         ( dst->getPixelComponents() != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->fetchImage(time) : 0 );
    if ( src.get() &&
         ( ( src->getPixelDepth() != dst->getPixelDepth() ) || ( src->getPixelComponents() != dst->getPixelComponents() ) ) ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    const double par = dst->getPixelAspectRatio();
    const OfxPointD rs = args.renderScale;
    const bool fielded = args.fieldToRender == eFieldLower || args.fieldToRender == eFieldUpper;
    const double sy = fielded ? 0.5 * rs.y : rs.y;

    // the visibility mask: the mean of the channel around the light, weighted by (1 - d^2)^2, where d is the
    // distance from the light along x or along y (separable) relative to Mask Blur, at the centers of the pixels
    double mask = 1.;
    OfxRectD box;
    if ( src.get() && getMaskBox(time, &box) ) {
        const int v = _visMask->getValueAtTime(time);
        int c = -1;
        if (nComponents == 1) {
            c = (v == (int)VisMaskEnum::eVisMaskA) ? 0 : -1;
        } else if (v >= (int)VisMaskEnum::eVisMaskR && v <= (int)VisMaskEnum::eVisMaskB) {
            c = v - 1;
        } else if (v == (int)VisMaskEnum::eVisMaskA && nComponents == 4) {
            c = 3;
        }
        if (c < 0) {
            mask = (v == (int)VisMaskEnum::eVisMaskA) ? 1. : 0.; // (an image without the channel: alpha is 1)
        } else {
            // the light and the blur radius in pixels at the render scale (a radius of 0: the pixel at the light)
            const double lx = 0.5 * (box.x1 + box.x2) * rs.x / par, ly = 0.5 * (box.y1 + box.y2) * sy;
            const double rx = 0.5 * (box.x2 - box.x1) * rs.x / par, ry = 0.5 * (box.y2 - box.y1) * sy;
            mask = flareMaskMean<PIX, nComponents, maxValue>(*this, *src, c, lx, ly, rx, ry);
        }
    }
    std::vector<FlareElement> elements;
    getElements(time, par, mask, &elements);

    const OfxRectI& window = args.renderWindow;
    const Image* s = src.get();
    auto rows = [&](int y1, int y2) {
        for (int y = y1; y < y2; ++y) {
            if ( abort() ) {
                return;
            }
            PIX* dstPix = (PIX*)dst->getPixelAddress(window.x1, y);
            if (!dstPix) {
                continue;
            }
            const double Y = (y + 0.5) / sy;
            for (int x = window.x1; x < window.x2; ++x, dstPix += nComponents) {
                const PIX* sp = s ? (const PIX*)s->getPixelAddress(x, y) : NULL;
                const double X = (x + 0.5) * par / rs.x;
                double add[3] = {0., 0., 0.};
                for (const FlareElement& e : elements) {
                    for (int c = 0; c < 3; ++c) {
                        add[c] += flareValue(e, c, X, Y);
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    double v = sp ? sp[c] / (double)maxValue : 0.;
                    if ( (nComponents >= 3) && (c < 3) ) {
                        v += add[c];
                    }
                    if (maxValue == 1) {
                        dstPix[c] = (PIX)v;
                    } else {
                        dstPix[c] = (PIX)( (std::max)( 0., (std::min)(v, 1.) ) * maxValue + 0.5 );
                    }
                }
            }
        }
    };
    FlareRows<decltype(rows)> processor(window.y1, window.y2, rows);
    if (window.y1 < window.y2) {
        processor.multiThread( (unsigned int)(std::min)(window.y2 - window.y1, (int)MultiThread::getNumCPUs()) );
    }
} // FlarePlugin::renderForBitDepth

template <int nComponents>
void
FlarePlugin::renderInternal(const RenderArguments &args,
                            BitDepthEnum dstBitDepth)
{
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

void
FlarePlugin::render(const RenderArguments &args)
{
    const BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    const PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentAlpha) {
        renderInternal<1>(args, dstBitDepth);
    } else {
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// The presets: the values that each one sets (the others keep theirs), and the reset of every parameter
void
FlarePlugin::setPreset(const std::string& name)
{
    beginEditBlock(name);
    if (name == kParamPresetReset) {
        const char* const doubles[] = {
            kParamOffset, kParamSizeMult, kParamAnamorph, kParamChromaSpread, kParamChromaShift,
            kParamChromaShiftAngle, kParamVisIn, kParamVisOut, kParamVisMaskSize, kParamFlattening, kParamSharpness,
            kParamCornersAngle, kParamAsymMultiplier, kParamAsymFalloff, kParamAsymAngle,
        };
        for (const char* p : doubles) {
            fetchDoubleParam(p)->resetToDefault();
        }
        _position->resetToDefault();
        _radius->resetToDefault();
        _ringColor->resetToDefault();
        _innerColor->resetToDefault();
        _outerFalloff->resetToDefault();
        _innerFalloff->resetToDefault();
        _brightness->resetToDefault();
        _chromaShiftAngleRel->resetToDefault();
        _cornersAngleRel->resetToDefault();
        _asymAngleRel->resetToDefault();
        _visMask->resetToDefault();
        _corners->resetToDefault();
        _asymRepeat->resetToDefault();
        _multNum->resetToDefault();
        _multSeed->resetToDefault();
        for (int i = 0; i < 7; ++i) {
            _mult[i]->resetToDefault();
            _multSeeds[i]->resetToDefault();
        }
        _mult[eMultOffset]->setValue(0.);
    } else if (name == kParamPresetMultiPenta) {
        _offset->setValue(0.1);
        _radius->setValue(10.87, 30.45, 35.22);
        _ringColor->setValue(0.05, 0.00566667, 0.00266667);
        _innerColor->setValue(0.04, 0., 0.);
        _chromaSpread->setValue(0.01);
        _chromaShift->setValue(-2.);
        _flattening->setValue(0.82);
        _sharpness->setValue(0.73);
        _cornersAngle->setValue(5.);
        _multNum->setValue(18);
        _multSeed->setValue(6);
        _mult[eMultOffset]->setValue(2.);
        _mult[eMultSize]->setValue(0.99);
        _mult[eMultColor]->setValue(0.3);
        _multSeeds[eMultColor]->setValue(77097);
        _mult[eMultBrightness]->setValue(-0.68);
        _multSeeds[eMultBrightness]->setValue(75027);
        _mult[eMultVisibility]->setValue(0.36);
        _multSeeds[eMultFlattening]->setValue(45204);
    } else if (name == kParamPresetLgRainbow) {
        _radius->setValue(247.39, 260.87, 274.35);
        _innerColor->setValue(0., 0., 0.);
        _chromaSpread->setValue(0.02);
        _brightness->setValue(0.035, 0.035, 0.035);
        _asymMultiplier->setValue(0.);
        _asymFalloff->setValue(2.2);
        _asymAngleRel->setValue(true);
    } else if (name == kParamPresetBright) {
        _radius->setValue(0., 0., 178.7);
        _ringColor->setValue(3., 2.6, 2.);
        _outerFalloff->setValue(5.2, 5.2, 5.2);
        _chromaSpread->setValue(0.08);
        _chromaShift->setValue(-2.);
        _brightness->setValue(0.9, 0.9, 0.9);
    } else if (name == kParamPresetManyBright) {
        _radius->setValue(0., 0., 174.35);
        _ringColor->setValue(3., 2.5, 2.);
        _outerFalloff->setValue(5.6, 5.6, 5.6);
        _chromaSpread->setValue(0.045);
        _chromaShift->setValue(-2.5);
        _brightness->setValue(0.53, 0.53, 0.53);
        _corners->setValue(1);
        _asymRepeat->setValue(27);
        _asymMultiplier->setValue(0.75);
    } else if (name == kParamPresetSymmetry4) {
        _radius->setValue(0., 0., 137.39);
        _ringColor->setValue(3., 2.5, 2.);
        _outerFalloff->setValue(2.5, 2.5, 2.5);
        _chromaSpread->setValue(0.015);
        _brightness->setValue(0.34, 0.34, 0.34);
        _asymRepeat->setValue(4);
        _asymMultiplier->setValue(0.46);
        _asymFalloff->setValue(3.8);
        _asymAngle->setValue(20.);
    }
    endEditBlock();
} // FlarePlugin::setPreset

void
FlarePlugin::changedParam(const InstanceChangedArgs &args,
                          const std::string &paramName)
{
    if ( (args.reason == eChangeUserEdit) &&
         ( (paramName == kParamPresetMultiPenta) || (paramName == kParamPresetLgRainbow) ||
           (paramName == kParamPresetBright) || (paramName == kParamPresetManyBright) ||
           (paramName == kParamPresetSymmetry4) || (paramName == kParamPresetReset) ) ) {
        setPreset(paramName);
    }
}

mDeclarePluginFactory(FlarePluginFactory, {ofxsThreadSuiteCheck();}, {});

void
FlarePluginFactory::describe(ImageEffectDescriptor &desc)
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

    ofxsSetOverlayInteractDescriptorV2(desc, new PositionOverlayDescriptorV2<FlarePositionParam>);
}

static DoubleParamDescriptor*
flareDefineDouble(ImageEffectDescriptor &desc,
                  PageParamDescriptor* page,
                  const char* name,
                  const char* label,
                  const char* hint,
                  double def,
                  double min,
                  double max,
                  double dmin,
                  double dmax)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setRange(min, max);
    param->setDisplayRange(dmin, dmax);
    if (page) {
        page->addChild(*param);
    }

    return param;
}

static RGBParamDescriptor*
flareDefineRGB(ImageEffectDescriptor &desc,
               PageParamDescriptor* page,
               const char* name,
               const char* label,
               const char* hint,
               double def,
               double min,
               double dmax)
{
    RGBParamDescriptor* param = desc.defineRGBParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def, def, def);
    param->setRange(min, min, min, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(0., 0., 0., dmax, dmax, dmax);
    if (page) {
        page->addChild(*param);
    }

    return param;
}

static void
flareDefineBool(ImageEffectDescriptor &desc,
                PageParamDescriptor* page,
                const char* name,
                const char* label,
                const char* hint)
{
    BooleanParamDescriptor* param = desc.defineBooleanParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(false);
    if (page) {
        page->addChild(*param);
    }
}

static void
flareDefineInt(ImageEffectDescriptor &desc,
               PageParamDescriptor* page,
               const char* name,
               const char* label,
               const char* hint,
               int def,
               int dmin,
               int dmax)
{
    IntParamDescriptor* param = desc.defineIntParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setRange(INT_MIN, INT_MAX);
    param->setDisplayRange(dmin, dmax);
    if (page) {
        page->addChild(*param);
    }
}

static void
flareDefineButton(ImageEffectDescriptor &desc,
                  PageParamDescriptor* page,
                  const char* name,
                  const char* label,
                  const char* hint)
{
    PushButtonParamDescriptor* param = desc.definePushButtonParam(name);
    param->setLabel(label);
    param->setHint(hint);
    if (page) {
        page->addChild(*param);
    }
}

void
FlarePluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                      ContextEnum /*context*/)
{
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setOptional(true);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamPosition);
        param->setLabel(kParamPositionLabel);
        param->setHint(kParamPositionHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        param->setDefaultCoordinateSystem(eCoordinatesCanonical);
        param->setDefault(100., 300.);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 1000., 1000.);
        if (page) {
            page->addChild(*param);
        }
    }
    flareDefineDouble(desc, page, kParamOffset, kParamOffsetLabel, kParamOffsetHint, 0., -DBL_MAX, DBL_MAX, -5., 5.);
    {
        Double3DParamDescriptor* param = desc.defineDouble3DParam(kParamRadius);
        param->setLabel(kParamRadiusLabel);
        param->setHint(kParamRadiusHint);
        param->setDefault(80., 100., 120.);
        param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 0., 500., 500., 500.);
        param->setDimensionLabels("inner", "middle", "outer");
        if (page) {
            page->addChild(*param);
        }
    }
    flareDefineDouble(desc, page, kParamSizeMult, kParamSizeMultLabel, kParamSizeMultHint, 1., -DBL_MAX, DBL_MAX, 0., 100.);
    flareDefineDouble(desc, page, kParamAnamorph, kParamAnamorphLabel, kParamAnamorphHint, 1., -DBL_MAX, DBL_MAX, 0.5, 2.);
    flareDefineRGB(desc, page, kParamRingColor, kParamRingColorLabel, kParamRingColorHint, 1., -DBL_MAX, 1.);
    flareDefineRGB(desc, page, kParamInnerColor, kParamInnerColorLabel, kParamInnerColorHint, 0.5, -DBL_MAX, 1.);
    flareDefineRGB(desc, page, kParamOuterFalloff, kParamOuterFalloffLabel, kParamOuterFalloffHint, 1., -DBL_MAX, 10.)
        ->setDisplayRange(0.1, 0.1, 0.1, 10., 10., 10.);
    flareDefineRGB(desc, page, kParamInnerFalloff, kParamInnerFalloffLabel, kParamInnerFalloffHint, 1., -DBL_MAX, 10.)
        ->setDisplayRange(0.1, 0.1, 0.1, 10., 10., 10.);
    flareDefineDouble(desc, page, kParamChromaSpread, kParamChromaSpreadLabel, kParamChromaSpreadHint, 0., -DBL_MAX, DBL_MAX, -0.25, 0.25);
    flareDefineDouble(desc, page, kParamChromaShift, kParamChromaShiftLabel, kParamChromaShiftHint, 0., -DBL_MAX, DBL_MAX, -20., 20.);
    {
        DoubleParamDescriptor* param = flareDefineDouble(desc, page, kParamChromaShiftAngle, kParamChromaShiftAngleLabel,
                                                         kParamChromaShiftAngleHint, 0., -DBL_MAX, DBL_MAX, -180., 180.);
        param->setDoubleType(eDoubleTypeAngle);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    flareDefineBool(desc, page, kParamChromaShiftAngleRel, kParamChromaShiftAngleRelLabel, kParamChromaShiftAngleRelHint);
    flareDefineRGB(desc, page, kParamBrightness, kParamBrightnessLabel, kParamBrightnessHint, 1., -DBL_MAX, 1.);
    flareDefineDouble(desc, page, kParamVisIn, kParamVisInLabel, kParamVisInHint, 1., -DBL_MAX, DBL_MAX, 0.9, 4.);
    flareDefineDouble(desc, page, kParamVisOut, kParamVisOutLabel, kParamVisOutHint, 1.1, -DBL_MAX, DBL_MAX, 0.9, 4.);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamVisMask);
        param->setLabel(kParamVisMaskLabel);
        param->setHint(kParamVisMaskHint);
        assert(param->getNOptions() == (int)VisMaskEnum::eVisMaskNone);
        param->appendOption(kParamVisMaskOptionNone);
        assert(param->getNOptions() == (int)VisMaskEnum::eVisMaskR);
        param->appendOption(kParamVisMaskOptionR);
        assert(param->getNOptions() == (int)VisMaskEnum::eVisMaskG);
        param->appendOption(kParamVisMaskOptionG);
        assert(param->getNOptions() == (int)VisMaskEnum::eVisMaskB);
        param->appendOption(kParamVisMaskOptionB);
        assert(param->getNOptions() == (int)VisMaskEnum::eVisMaskA);
        param->appendOption(kParamVisMaskOptionA);
        param->setDefault( (int)VisMaskEnum::eVisMaskNone );
        if (page) {
            page->addChild(*param);
        }
    }
    flareDefineDouble(desc, page, kParamVisMaskSize, kParamVisMaskSizeLabel, kParamVisMaskSizeHint, 4., 1., DBL_MAX, 1., 30.);
    flareDefineInt(desc, page, kParamCorners, kParamCornersLabel, kParamCornersHint, 5, 0, 5);
    flareDefineDouble(desc, page, kParamFlattening, kParamFlatteningLabel, kParamFlatteningHint, 0., 0., DBL_MAX, 0., 100.);
    flareDefineDouble(desc, page, kParamSharpness, kParamSharpnessLabel, kParamSharpnessHint, 0.5, -DBL_MAX, DBL_MAX, 0., 1.);
    {
        DoubleParamDescriptor* param = flareDefineDouble(desc, page, kParamCornersAngle, kParamCornersAngleLabel,
                                                         kParamCornersAngleHint, 0., -DBL_MAX, DBL_MAX, -180., 180.);
        param->setDoubleType(eDoubleTypeAngle);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    flareDefineBool(desc, page, kParamCornersAngleRel, kParamCornersAngleRelLabel, kParamCornersAngleRelHint);

    PageParamDescriptor *multi = desc.definePageParam(kPageMulti);
    multi->setLabel(kPageMultiLabel);
    flareDefineInt(desc, multi, kParamAsymRepeat, kParamAsymRepeatLabel, kParamAsymRepeatHint, 1, 0, 1);
    flareDefineDouble(desc, multi, kParamAsymMultiplier, kParamAsymMultiplierLabel, kParamAsymMultiplierHint, 1., -DBL_MAX, DBL_MAX, 0., 1.);
    flareDefineDouble(desc, multi, kParamAsymFalloff, kParamAsymFalloffLabel, kParamAsymFalloffHint, 1., -DBL_MAX, DBL_MAX, 0.1, 10.);
    {
        DoubleParamDescriptor* param = flareDefineDouble(desc, multi, kParamAsymAngle, kParamAsymAngleLabel,
                                                         kParamAsymAngleHint, 0., -DBL_MAX, DBL_MAX, -180., 180.);
        param->setDoubleType(eDoubleTypeAngle);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    flareDefineBool(desc, multi, kParamAsymAngleRel, kParamAsymAngleRelLabel, kParamAsymAngleRelHint);
    flareDefineInt(desc, multi, kParamMultNum, kParamMultNumLabel, kParamMultNumHint, 1, 0, 1);
    flareDefineInt(desc, multi, kParamMultSeed, kParamMultSeedLabel, kParamMultSeedHint, 0, 0, 1);
    for (int i = 0; i < 7; ++i) {
        static const char* const labels[7] = {
            kParamMultOffsetLabel, kParamMultSizeLabel, kParamMultColorLabel, kParamMultBrightnessLabel,
            kParamMultVisibilityLabel, kParamMultFlatteningLabel, kParamMultRotateLabel,
        };
        static const char* const hints[7] = {
            kParamMultOffsetHint, kParamMultSizeHint, kParamMultColorHint, kParamMultBrightnessHint,
            kParamMultVisibilityHint, kParamMultFlatteningHint, kParamMultRotateHint,
        };
        const double range = (i == eMultOffset) ? 5. : (i == eMultColor) ? 3. : 1.;
        DoubleParamDescriptor* param = flareDefineDouble(desc, multi, kMultParams[i], labels[i], hints[i],
                                                         (i == eMultOffset) ? 1. : 0., -DBL_MAX, DBL_MAX, -range, range);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        const std::string seedName = std::string(kMultParams[i]) + kSeedSuffix;
        const std::string seedLabel = std::string(labels[i]) + " " kSeedSuffix;
        flareDefineInt(desc, multi, seedName.c_str(), seedLabel.c_str(), kSeedHint, kMultSeedDefaults[i], 0,
                       kMultSeedDefaults[i]);
    }

    PageParamDescriptor *presets = desc.definePageParam(kPagePresets);
    presets->setLabel(kPagePresetsLabel);
    flareDefineButton(desc, presets, kParamPresetMultiPenta, "MultiPenta", "Several small pentagonal flares along the line.");
    flareDefineButton(desc, presets, kParamPresetLgRainbow, "LgRainbow", "A large, faint rainbow ring.");
    flareDefineButton(desc, presets, kParamPresetBright, "Bright", "A bright glow ball.");
    flareDefineButton(desc, presets, kParamPresetManyBright, "ManyBright", "A bright glow ball with many rays.");
    flareDefineButton(desc, presets, kParamPresetSymmetry4, "Symmetry4", "A bright glow ball with four rays.");
    flareDefineButton(desc, presets, kParamPresetReset, "Reset All", "Reset every parameter to its default, with a Random Offset of 0.");
} // FlarePluginFactory::describeInContext

ImageEffect*
FlarePluginFactory::createInstance(OfxImageEffectHandle handle,
                                   ContextEnum /*context*/)
{
    return new FlarePlugin(handle);
}

static FlarePluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
