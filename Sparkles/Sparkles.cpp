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
 * OFX Sparkles plugin: rays, sparkles or fireworks drawn from a point and added to the image.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <cstdint>
#include <algorithm>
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

#define kPluginName "SparklesOFX"
#define kPluginGrouping "Draw"
#define kPluginDescription \
    "Draw rays, sparkles or fireworks from a point, and add them to the image.\n" \
    "Each ray starts at Position, and its brightness along its length follows a profile (Ray Falloff). The " \
    "directions, lengths, thicknesses and breaks of the rays are random, from Seed: the same Seed always draws the " \
    "same rays. With Rays, the profile along a ray is " \
    "(1 - t)^Ray Falloff, t from 0 at the center to 1 at its end. With Sparkles and Fireworks, the rays have random " \
    "lengths, the longest of Size, and their profile is P^Ray Falloff, where P is Sparkle Falloff times min(t, 0.5) " \
    "plus 0.5 sin(2 pi (t - 0.5)) beyond t = 0.5 for Sparkles (brightest at three quarters of the ray), and twice " \
    "Sparkle Falloff times min(t, 0.5) plus sin(pi (t - 0.5)) beyond t = 0.5 for Fireworks (brightest at its " \
    "end).\n" \
    "The Effects animate the rays (Sparkle Crawl, in the Sparkles and Fireworks modes: animate Motion to make the " \
    "rays opposite Direction grow from the center and those towards it shrink back to it, again and again), " \
    "break them into dashes (Broken Rays), or keep only the rays within an angle (Sparks).\n" \
    "Where rays overlap, they add up, and their sum is clipped to 1 (before the antialiasing of the pixels) " \
    "before Brightness and Color multiply it; the result is added to the image.\n" \
    "The positions and lengths are in canonical coordinates (pixels at full resolution, times the pixel aspect " \
    "ratio along x), and the angles are true angles in the picture; the thickness of a ray is in pixels across " \
    "it. The rays are drawn over the input and the project's frame."
#define kPluginIdentifier "net.sf.openfx.Sparkles"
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

#define kPageEffects "effects"
#define kPageEffectsLabel "Effects"

#define kParamMode "mode"
#define kParamModeLabel "Sparkle Type"
#define kParamModeHint "What is drawn."
#define kParamModeOptionRays "Rays", "Rays from the center.", "rays"
#define kParamModeOptionSparkles "Sparkles", "Rays of random lengths, the longest of Size, brightest at three " \
    "quarters of their length.", "sparkles"
#define kParamModeOptionFireworks "Fireworks", "Rays of random lengths, the longest of Size, that brighten towards " \
    "their end.", "fireworks"
enum class ModeEnum
{
    eModeRays = 0,
    eModeSparkles,
    eModeFireworks,
};

#define kParamTriangle "triangleThick"
#define kParamTriangleLabel "Triangle Shape"
#define kParamTriangleHint "The thickness of the rays goes linearly from Thickness at their start to 1 pixel at " \
    "their ends (thinner rays get thicker)."

#define kParamPosition "position"
#define kParamPositionLabel "Position"
#define kParamPositionHint "The center of the rays."

#define kParamSize "size"
#define kParamSizeLabel "Size"
#define kParamSizeHint "The length of the rays; for sparkles, the length of the longest ray."

#define kParamAnamorphic "anamorphic"
#define kParamAnamorphicLabel "Anamorphic"
#define kParamAnamorphicHint "Stretches the star of rays horizontally by this factor and shrinks it vertically by " \
    "the same factor, before Rotation: a ray's direction and length are those of its stretched vector, and its " \
    "brightness is divided by that length's ratio, so that it keeps its sum. The rays are then cut by the ellipse of " \
    "their length times Anamorphic horizontally and over Anamorphic vertically, centered on Position (they still " \
    "fade along their whole length). At 0 or less, no ray is drawn."

#define kParamRotation "rotation"
#define kParamRotationLabel "Rotation"
#define kParamRotationHint "Rotates the rays by this angle, in degrees, counterclockwise."

#define kParamRelativeRotation "relativeRotation"
#define kParamRelativeRotationLabel "Relative"
#define kParamRelativeRotationHint "The rotation is relative to the direction from the center of the project to " \
    "Position."

#define kParamRayNb "rayNb"
#define kParamRayNbLabel "Rays"
#define kParamRayNbHint "The number of rays, at most 10000."
#define kRayNbMax 10000 // (beyond any reasonable count: a huge one would only fail to allocate)

#define kParamRayThick "rayThick"
#define kParamRayThickLabel "Thickness"
#define kParamRayThickHint "The thickness of the rays. With Random, the thickness of each ray is random, between 1 " \
    "and Thickness."

#define kParamRandomThick "randomThick"
#define kParamRandomThickLabel "Random"
#define kParamRandomThickHint "The thickness of each ray is random, between 1 and Thickness."

#define kParamSparkFalloff "sparkFalloff"
#define kParamSparkFalloffLabel "Sparkle Falloff"
#define kParamSparkFalloffHint "Sparkles and Fireworks modes: the brightness of the inner half of each ray, which " \
    "grows from the center to half this value (to this value with Fireworks) at half the ray, and lights its outer " \
    "half as much (0: the inner half is dark; no effect at a Ray Falloff of 0)."

#define kParamRayFalloff "rayFalloff"
#define kParamRayFalloffLabel "Ray Falloff"
#define kParamRayFalloffHint "The exponent of the profile along each ray, with t from 0 at its start to 1 at its end: " \
    "(1 - t)^Ray Falloff in the Rays mode, and in the Sparkles and Fireworks modes the power of their profile (see " \
    "the description). 0: the ray has a constant brightness; below 0, the profile is inverted (bright where it is " \
    "dark, up to 1)."

#define kParamSeed "seed"
#define kParamSeedLabel "Seed"
#define kParamSeedHint "The seed of the random directions, lengths and thicknesses of the rays."

#define kParamBrightness "brightness"
#define kParamBrightnessLabel "Brightness"
#define kParamBrightnessHint "Multiplies the rays."

#define kParamColor "color"
#define kParamColorLabel "Color"
#define kParamColorHint "The color of the rays."

#define kParamChromaShift "chromaShift"
#define kParamChromaShiftLabel "Chroma Shift"
#define kParamChromaShiftHint "Turns the red rays by this angle, in degrees, counterclockwise, and the blue rays by " \
    "the opposite."

#define kParamChromaSpread "chromaSpread"
#define kParamChromaSpreadLabel "Chroma Spread"
#define kParamChromaSpreadHint "Makes the red rays longer by this part of their length, and the blue rays shorter."

#define kParamVisMask "vismask"
#define kParamVisMaskLabel "Mask"
#define kParamVisMaskHint "The channel of the input whose value at Position, blurred by Mask Blur, multiplies the " \
    "rays."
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

#define kParamVisMaskSize "vismaskSize"
#define kParamVisMaskSizeLabel "Mask Blur"
#define kParamVisMaskSizeHint "The radius over which the mask is averaged around Position, in canonical coordinates."

#define kParamCrawl "sparkleCrawl"
#define kParamCrawlLabel "Sparkle Crawl"
#define kParamCrawlHint "Sparkles and Fireworks modes: as Motion increases, the end of each ray moves along it, " \
    "outward for the rays opposite Direction (they grow from the center) and inward for those towards it (they " \
    "shrink back to it), and starts again once it has moved by the ray's length. At a Motion of 0, the rays are " \
    "drawn uncrawled (and in the Sparkles mode, at a Ray Falloff above 0, Ray Fade darkens them). No effect in the " \
    "Rays mode."

#define kParamMotion "motion"
#define kParamMotionLabel "Motion"
#define kParamMotionHint "Animate this to make the rays crawl (Sparkle Crawl, in the Sparkles and Fireworks modes): " \
    "the distance, in canonical coordinates, that the end of a ray along Direction or opposite to it has moved; a " \
    "ray at an angle a from Direction moves at |cos a| times that, and one at right angles does not move. The angles " \
    "are those of the rays in the star, before Rotation: the crawl turns with the star. A negative Motion runs the " \
    "crawl backwards."

#define kParamDirection "direction"
#define kParamDirectionLabel "Direction"
#define kParamDirectionHint "The direction of the crawl, in degrees, counterclockwise: the rays towards it shrink, " \
    "the opposite ones grow, both the faster the closer they are to Direction or to its opposite."

#define kParamFadeTolerance "fadeTolerance"
#define kParamFadeToleranceLabel "Ray Fade"
#define kParamFadeToleranceHint "Sparkles mode, with Sparkle Crawl: each ray fades out as its end nears its length, " \
    "over this distance (its profile, before the power of Ray Falloff, is multiplied by (length - end) / Ray Fade, " \
    "up to 1), so that the uncrawled rays are dark at a Ray Falloff above 0 (below 0, they are bright). No effect " \
    "in the Fireworks mode, at a Ray Falloff of 0, or at a Ray Fade of 0 or below."

#define kParamBroken "brokenRays"
#define kParamBrokenLabel "Broken Rays"
#define kParamBrokenHint "Break some of the rays into dashes."

#define kParamBrokenAffected "brokenAffected"
#define kParamBrokenAffectedLabel "Rays Affected (percent)"
#define kParamBrokenAffectedHint "The percentage of the rays that are broken."

#define kParamBrokenStart "brokenStart"
#define kParamBrokenStartLabel "Break Start"
#define kParamBrokenStartHint "The part of each broken ray, from its start, where the breaks start."

#define kParamRandomBrokenStart "randomBrokenStart"
#define kParamRandomBrokenStartLabel "Random"
#define kParamRandomBrokenStartHint "Each broken ray starts its breaks at a random part, up to Break Start."

#define kParamBrokenHoles "brokenHoles"
#define kParamBrokenHolesLabel "Breaks"
#define kParamBrokenHolesHint "The number of breaks of each broken ray, in tenths (0.2: two breaks)."

#define kParamRandomBrokenHoles "randomBrokenHoles"
#define kParamRandomBrokenHolesLabel "Random"
#define kParamRandomBrokenHolesHint "Each broken ray has a random number of breaks, up to Breaks."

#define kParamSparks "sparks"
#define kParamSparksLabel "Sparks (Direction Clip)"
#define kParamSparksHint "Draw only the rays within Open Angle around Direction."

#define kParamSparksDirection "sparksDirection"
#define kParamSparksDirectionLabel "Direction"
#define kParamSparksDirectionHint "The direction of the sparks, in degrees, counterclockwise from the x axis, in the " \
    "star of rays before Anamorphic and Rotation: the sparks turn with Rotation."

#define kParamSparksAngle "sparksAngle"
#define kParamSparksAngleLabel "Open Angle"
#define kParamSparksAngleHint "The angle, in degrees, around Direction within which the rays are drawn."

struct SparklesPositionParam
{
    static const char * name() { return kParamPosition; }
    static const char * interactiveName() { return NULL; }
};

// the width (standard deviation) of the antialiased profile across a ray, in pixels
static const double kRaySigma = 0.7;
// the clip of the rays' sum to 1 is checked on a kClipGrid x kClipGrid grid in the pixels where the sum is above
// kClipCheck, with the antialiasing kClipSigma (fitted on the row sums of clipped rays of Thickness 0.4 to 5, within
// 1 %)
static const int kClipGrid = 4;
static const double kClipCheck = 0.1;
static const double kClipSigma = 0.578;

// The antialiasing at the render scale s, in pixels: kRaySigma pixels at scale 1, widened by the box of a pixel of
// the render scale (so that a thin ray keeps its mass and its look at any scale)
inline double
sparklesSigma(double s)
{
    return std::sqrt( (kRaySigma * s) * (kRaySigma * s) + (std::max)(0., 1. - s * s) / 12. );
}

// The same for the clip's grid of points, widened by the box of a point of the grid
inline double
sparklesClipSigma(double s)
{
    return std::sqrt( (kClipSigma * s) * (kClipSigma * s) +
                      (std::max)(0., 1. - s * s) / ( 12. * kClipGrid * kClipGrid ) );
}

// The reach of a ray beyond its thickness and its ends, in pixels at the render scale s: the profile is 0 farther
// out, so that a ray keeps its width at any gain (a very negative Ray Falloff). The clip's grid of points reaches
// kRayReach times its antialiasing (fitted on the width of clipped rays at Ray Falloff -1000, about 2.2 pixels);
// the pixel's own value reaches kGridReach pixels farther (the farthest point of the grid from the pixel's center,
// 0.53 pixel, with a margin), so that every pixel with a point within the grid's reach takes the clip's path, and
// at least kRayReach times its own antialiasing (wider than the grid's below scale 1).
static const double kRayReach = 3.75;
static const double kGridReach = 0.75;
inline double
sparklesReach(double s,
              bool grid)
{
    const double reachFine = kRayReach * sparklesClipSigma(s);

    return grid ? reachFine : (std::max)(reachFine + kGridReach * s, kRayReach * sparklesSigma(s) );
}

// The integer part of a count (a Double param), within the int range
inline int
sparklesToInt(double v)
{
    if ( !(v == v) ) {
        return 0;
    }

    return (int)std::trunc( (std::max)( (double)INT_MIN, (std::min)(v, (double)INT_MAX) ) );
}

// A random number in [0, 1) for the ray i, the variation k and the seed
inline double
sparklesRandom(int seed,
               int i,
               int k)
{
    const uint32_t h = Noise::hash32( (uint32_t)k, Noise::hash32( (uint32_t)i, (uint32_t)seed ) );

    return h / 4294967296.;
}

// The ray's end has the edge of its sides this far before its length, in canonical units (fitted on a ray of 80
// pixels of the reference host's renders, at full resolution and a pixel aspect ratio of 1, where a canonical unit is
// a pixel)
#define kSparklesEndEdge 1.3

// A crawl speed at most this is a ray at right angles to Direction, within the rounding of the cosine: drawn whole
#define kSparklesRightAngleSpeed 1e-12

// One ray of one channel: a segment of the canonical plane, and its profile, in pixels at the render scale (the
// thickness and the antialiasing are in pixels across the ray)
struct SparklesRay
{
    OfxPointD start = {0., 0.};
    OfxPointD dir = {1., 0.}; // the unit direction
    double length = 0.; // the drawn length
    double fadeLength = 0.; // the length of the fade (longer than the drawn one where the ellipse cuts the ray)
    ModeEnum mode = ModeEnum::eModeRays; // the profile along the ray
    double sparkFalloff = 0.; // the brightness of the inner half (Sparkles and Fireworks)
    double fade = 1.; // the crawl's Ray Fade factor of the profile, before Ray Falloff's power (Sparkles)
    double falloff = 2.;
    double thickness = 0.2; // in pixels at the render scale
    double scale = 1.; // the render scale (along y)
    bool triangle = false;
    double gain = 1.; // the ray's own factor (its anamorphic intensity), inside the clip to 1
    int holes = 0; // the breaks: from holeStart (a part of the length) to the end
    double holeStart = 1.;
    OfxRectD box = {0., 0., 0., 0.}; // the pixels it covers, with its antialiasing
};

// The profile across a ray of the given thickness (in pixels at the render scale): int(5 thickness) lines (of the
// thickness at scale 1) of unit mass at scale 1 spread over the thickness, each a Gaussian of sigma pixels; at a
// render scale below 1, the same profile shrunk (its values kept); 0 beyond reach pixels from the thickness
inline double
sparklesAcross(double q,
               double thickness,
               double sigma,
               double reach,
               double scale)
{
    const int n = (int)std::floor(thickness / scale * 5. + 1e-9);
    if ( (n <= 0) || (std::abs(q) > 0.5 * thickness + reach) ) {
        return 0.;
    }
    if ( (n == 1) || !(thickness > 0.) ) {
        return scale * std::exp(-0.5 * q * q / (sigma * sigma) ) / ( sigma * std::sqrt(2. * OFXS_PI) );
    }
    // n lines over the thickness: n times the Gaussian convolved with the box of the thickness, normalized
    // (the profile is even in q; in its tail, where both erf round to 1, the difference of the erfc keeps its value)
    const double k = 1. / (sigma * std::sqrt(2.) );
    const double h = 0.5 * thickness;
    const double qa = std::abs(q);
    const double lo = (qa - h) * k, hi = (qa + h) * k;
    const double d = (lo > 0.) ? std::erfc(lo) - std::erfc(hi) : std::erf(hi) - std::erf(lo);

    return scale * n * 0.5 * d / thickness;
}

// The profile along the ray r at t (0 at its start, 1 at its end), before the power of Ray Falloff, as the reference
// host's renders give it (one ray at Ray Falloffs 0 to 5 and Sparkle Falloffs 0 to 1, #783): 1 - t in the Rays mode;
// in the Sparkles and Fireworks modes, a ramp of the inner half and an arch of the outer half (the renders are this
// profile to the power Ray Falloff, so that both modes draw the same constant ray at a Ray Falloff of 0)
inline double
sparklesProfile(const SparklesRay& r,
                double t)
{
    const double inner = (std::min)(t, 0.5);
    const double outer = (std::max)(0., t - 0.5);
    const double p = (r.mode == ModeEnum::eModeRays) ? 1. - t
                     // Sparkles: brightest at three quarters of the ray, Sparkle Falloff / 2 at its end
                     : (r.mode == ModeEnum::eModeSparkles)
                     ? r.sparkFalloff * inner + 0.5 * std::sin(2. * OFXS_PI * outer)
                     // Fireworks: brightest at its end
                     : 2. * r.sparkFalloff * inner + std::sin(OFXS_PI * outer);

    return (std::max)(0., p * r.fade);
}

// The value of the ray r at the point (x, y), with the antialiasing sigma and the reach (sparklesReach)
inline double
sparklesValue(const SparklesRay& r,
              double x,
              double y,
              double sigma,
              double reach)
{
    if ( (x < r.box.x1) || (x > r.box.x2) || (y < r.box.y1) || (y > r.box.y2) || !(r.length > 0.) ) {
        return 0.;
    }
    const double px = x - r.start.x, py = y - r.start.y;
    const double along = px * r.dir.x + py * r.dir.y;
    const double across = -px * r.dir.y + py * r.dir.x;
    // the start of the ray is antialiased like its sides: a cap that reaches half a pixel behind the start, with
    // the edge of the Gaussian of sigma (the first pixel behind the start gets about a quarter of the ray);
    // the end of the ray has the same edge, 1.3 pixels before its length (fitted on a ray of 80 pixels)
    const double cap = 0.5 * r.scale; // half a pixel, at the render scale
    const double endEdge = r.length - kSparklesEndEdge * r.scale;
    if ( (along < -cap - reach) || (along > endEdge + reach) ) {
        return 0.;
    }
    const double capWeight = 0.25 * std::erfc( -(along + cap) / (sigma * std::sqrt(2.) ) ) *
                             std::erfc( (along - endEdge) / (sigma * std::sqrt(2.) ) );
    const double t = (std::max)( 0., (std::min)(along / r.fadeLength, 1.) );
    if (r.holes > 0 && t > r.holeStart) {
        // the breaks: holes of half a period each, from holeStart to the end
        const double u = (t - r.holeStart) / (1. - r.holeStart) * r.holes;
        if (u - std::floor(u) >= 0.5) {
            return 0.;
        }
    }
    // (below 0, the power grows without bound where the profile nears 0, towards the end in the Rays mode and at
    // the start in the others, where the value is clipped to 1 below; it stops growing at the edge of the end, which
    // fades it)
    const double tf = (r.falloff < 0.) ? (std::min)(t, (std::max)(0., endEdge) / r.fadeLength) : t;
    double f = std::pow(sparklesProfile(r, tf), r.falloff);
    if ( !(f <= DBL_MAX) ) {
        f = DBL_MAX;
    }
    // (Triangle: from the thickness to 1 pixel at the end, linearly)
    const double thickness = r.triangle ? r.thickness + (r.scale - r.thickness) * t : r.thickness;

    // (f * capWeight is finite: a profile of 0 gives 0, never inf * 0)
    return r.gain * ( f * capWeight * sparklesAcross(across, thickness, sigma, reach, r.scale) );
}

template <class F>
class SparklesRows
    : public MultiThread::Processor
{
public:
    SparklesRows(int rowBegin,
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
struct SparklesMaskAxis
{
    int lo = 0;
    std::vector<double> w;
    double total = 0.;
};

inline double
sparklesMaskWeight(double d,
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
sparklesMaskAxis1D(double l,
                   double r,
                   int b1,
                   int b2,
                   SparklesMaskAxis* a)
{
    // the pixels whose centers can be within r of l (doubles: l and r may be of any size)
    const double x1 = std::floor(l - r), x2 = std::ceil(l + r);
    const double kSumMax = 1 << 22; // (the sum of more weights is the integral, 16 r / 15, within rounding)
    a->total = 0.;
    if ( (std::abs(x1) < 1e15) && (std::abs(x2) < 1e15) && (x2 - x1 <= kSumMax) ) {
        for (double x = x1; x <= x2; x += 1.) {
            a->total += sparklesMaskWeight(std::abs(x + 0.5 - l), r);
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
            a->w.push_back( sparklesMaskWeight(std::abs(x + 0.5 - l), r) );
        }
    }
}

// The mean of the channel c of src around (lx, ly), weighted by w along x (radius rx) and along y (radius ry), black
// outside the image; with a radius of 0, the pixel at (lx, ly). Separable: the weights are computed once per axis and
// only the pixels where the box meets the image are read, checking abort() once per row (0 if aborted).
template <class PIX, int nComponents, int maxValue>
double
sparklesMaskMean(const ImageEffect& effect,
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
    SparklesMaskAxis ax, ay;
    sparklesMaskAxis1D(lx, rx, b.x1, b.x2, &ax);
    sparklesMaskAxis1D(ly, ry, b.y1, b.y2, &ay);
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
class SparklesPlugin
    : public ImageEffect
{
public:
    SparklesPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        _mode = fetchChoiceParam(kParamMode);
        _triangle = fetchBooleanParam(kParamTriangle);
        _position = fetchDouble2DParam(kParamPosition);
        _size = fetchDoubleParam(kParamSize);
        _anamorphic = fetchDoubleParam(kParamAnamorphic);
        _rotation = fetchDoubleParam(kParamRotation);
        _relativeRotation = fetchBooleanParam(kParamRelativeRotation);
        _rayNb = fetchDoubleParam(kParamRayNb);
        _rayThick = fetchDoubleParam(kParamRayThick);
        _randomThick = fetchBooleanParam(kParamRandomThick);
        _sparkFalloff = fetchDoubleParam(kParamSparkFalloff);
        _rayFalloff = fetchDoubleParam(kParamRayFalloff);
        _seed = fetchIntParam(kParamSeed);
        _brightness = fetchDoubleParam(kParamBrightness);
        _color = fetchRGBParam(kParamColor);
        _chromaShift = fetchDoubleParam(kParamChromaShift);
        _chromaSpread = fetchDoubleParam(kParamChromaSpread);
        _visMask = fetchChoiceParam(kParamVisMask);
        _visMaskSize = fetchDoubleParam(kParamVisMaskSize);
        _crawl = fetchBooleanParam(kParamCrawl);
        _motion = fetchDoubleParam(kParamMotion);
        _direction = fetchDoubleParam(kParamDirection);
        _fadeTolerance = fetchDoubleParam(kParamFadeTolerance);
        _broken = fetchBooleanParam(kParamBroken);
        _brokenAffected = fetchDoubleParam(kParamBrokenAffected);
        _brokenStart = fetchDoubleParam(kParamBrokenStart);
        _randomBrokenStart = fetchBooleanParam(kParamRandomBrokenStart);
        _brokenHoles = fetchDoubleParam(kParamBrokenHoles);
        _randomBrokenHoles = fetchBooleanParam(kParamRandomBrokenHoles);
        _sparks = fetchBooleanParam(kParamSparks);
        _sparksDirection = fetchDoubleParam(kParamSparksDirection);
        _sparksAngle = fetchDoubleParam(kParamSparksAngle);
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;

    template <class PIX, int nComponents, int maxValue>
    void renderForBitDepth(const RenderArguments &args);

    // the rays of each channel at time, in pixels at the render scale, and the factor of each channel
    // (Brightness, the mask, Color) of their sum clipped to 1
    void getRays(double time, const OfxPointD& rs, double par, double sy, double mask,
                 std::vector<SparklesRay> rays[3], double gains[3]) const;

    Clip *_dstClip;
    Clip *_srcClip;
    ChoiceParam* _mode;
    BooleanParam* _triangle;
    Double2DParam* _position;
    DoubleParam* _size;
    DoubleParam* _anamorphic;
    DoubleParam* _rotation;
    BooleanParam* _relativeRotation;
    DoubleParam* _rayNb;
    DoubleParam* _rayThick;
    BooleanParam* _randomThick;
    DoubleParam* _sparkFalloff;
    DoubleParam* _rayFalloff;
    IntParam* _seed;
    DoubleParam* _brightness;
    RGBParam* _color;
    DoubleParam* _chromaShift;
    DoubleParam* _chromaSpread;
    ChoiceParam* _visMask;
    DoubleParam* _visMaskSize;
    BooleanParam* _crawl;
    DoubleParam* _motion;
    DoubleParam* _direction;
    DoubleParam* _fadeTolerance;
    BooleanParam* _broken;
    DoubleParam* _brokenAffected;
    DoubleParam* _brokenStart;
    BooleanParam* _randomBrokenStart;
    DoubleParam* _brokenHoles;
    BooleanParam* _randomBrokenHoles;
    BooleanParam* _sparks;
    DoubleParam* _sparksDirection;
    DoubleParam* _sparksAngle;
};

void
SparklesPlugin::getRays(double time,
                        const OfxPointD& rs,
                        double par,
                        double sy,
                        double mask,
                        std::vector<SparklesRay> rays[3],
                        double gains[3]) const
{
    for (int c = 0; c < 3; ++c) {
        rays[c].clear();
        gains[c] = 0.;
    }
    const int m = _mode->getValueAtTime(time);
    const ModeEnum mode = (m >= 0 && m <= (int)ModeEnum::eModeFireworks) ? static_cast<ModeEnum>(m) : ModeEnum::eModeRays;
    const bool triangle = _triangle->getValueAtTime(time);
    OfxPointD pos;
    _position->getValueAtTime(time, pos.x, pos.y);
    const double size = _size->getValueAtTime(time);
    const double anamorphic = _anamorphic->getValueAtTime(time);
    double rotation = _rotation->getValueAtTime(time);
    if ( _relativeRotation->getValueAtTime(time) ) {
        const OfxPointD offset = getProjectOffset();
        const OfxPointD psize = getProjectSize();
        const double dx = pos.x - (offset.x + 0.5 * psize.x), dy = pos.y - (offset.y + 0.5 * psize.y);
        if ( (dx != 0.) || (dy != 0.) ) {
            rotation += std::atan2(dy, dx) * 180. / OFXS_PI;
        }
    }
    const int n = (std::max)( 0, (std::min)( sparklesToInt( _rayNb->getValueAtTime(time) ), kRayNbMax ) );
    const double thick = _rayThick->getValueAtTime(time);
    const bool randomThick = _randomThick->getValueAtTime(time);
    const double sparkFalloff = _sparkFalloff->getValueAtTime(time);
    const double rayFalloff = _rayFalloff->getValueAtTime(time);
    const int seed = _seed->getValueAtTime(time);
    const double brightness = _brightness->getValueAtTime(time) * mask;
    double color[3];
    _color->getValueAtTime(time, color[0], color[1], color[2]);
    const double chromaShift = _chromaShift->getValueAtTime(time);
    const double chromaSpread = _chromaSpread->getValueAtTime(time);
    const bool crawl = _crawl->getValueAtTime(time);
    const double motion = _motion->getValueAtTime(time);
    const double direction = _direction->getValueAtTime(time) * OFXS_PI / 180.;
    const double fadeTolerance = _fadeTolerance->getValueAtTime(time);
    const bool broken = _broken->getValueAtTime(time);
    const double brokenAffected = _brokenAffected->getValueAtTime(time) / 100.;
    const double brokenStart = _brokenStart->getValueAtTime(time);
    const bool randomBrokenStart = _randomBrokenStart->getValueAtTime(time);
    const int brokenHoles = (std::max)( 0, sparklesToInt( std::floor(_brokenHoles->getValueAtTime(time) * 10. + 0.5) ) );
    const bool randomBrokenHoles = _randomBrokenHoles->getValueAtTime(time);
    const bool sparks = _sparks->getValueAtTime(time);
    const double sparksDirection = _sparksDirection->getValueAtTime(time);
    const double sparksAngle = _sparksAngle->getValueAtTime(time);
    if ( !(brightness != 0.) || !(size > 0.) || !(anamorphic > 0.) ) {
        return;
    }
    for (int c = 0; c < 3; ++c) {
        gains[c] = brightness * color[c];
    }
    const double sx = rs.x / par;
    for (int i = 0; i < n; ++i) {
        // the random variations of the ray i
        // the direction of the ray in the star, stretched by Anamorphic (a ray of length 1 becomes one of length
        // stretch, and its brightness is divided by stretch), then turned by Rotation
        const double angle0 = 360. * sparklesRandom(seed, i, 0) * OFXS_PI / 180.;
        const double ax = std::cos(angle0) * anamorphic, ay = std::sin(angle0) / anamorphic;
        const double stretch = std::sqrt(ax * ax + ay * ay);
        if ( !(stretch > 0.) || !(stretch <= DBL_MAX) ) {
            continue;
        }
        const double starAngle = std::atan2(ay, ax) * 180. / OFXS_PI; // (in the star, before Rotation)
        const double angle = starAngle + rotation;
        if (sparks) {
            // (the ray's direction in the star, before Anamorphic and Rotation: the sparks turn with the star)
            const double delta = std::remainder(angle0 * 180. / OFXS_PI - sparksDirection, 360.);
            if ( !(std::abs(delta) <= 0.5 * sparksAngle) ) {
                continue;
            }
        }
        // (every ray starts at the center; the Sparkles and Fireworks modes have the same random lengths, as the
        // reference host's renders, which are the same in both at a Ray Falloff of 0)
        double length = size;
        if (mode == ModeEnum::eModeRays) {
            // the first ray has the full length
            length = (i == 0) ? size : size * ( 0.3 + 0.7 * sparklesRandom(seed, i, 1) );
        } else {
            const double u = sparklesRandom(seed, i, 1);
            length = (i == 0) ? size : size * u * u;
        }
        const double gain = 1. / stretch;
        double fade = 1.;
        // Sparkle Crawl acts in the Sparkles and Fireworks modes only (#799), as the reference host's renders give it
        // (#783): the end of the ray moves along it at a speed of -cos(the ray's angle in the star - Direction) per
        // unit of Motion: outward (the ray grows from the center) for a ray opposite Direction, inward (it shrinks
        // back to the center) for one towards it, with a period of its length; a ray at right angles is drawn
        // whole. At a Motion of 0, the end is the ray's. The end and the length are those of the visible ray, whose
        // half-value end is kSparklesEndEdge before its drawn length, where the reference's ray ends. In the Sparkles
        // mode, Ray Fade multiplies the profile, before the power of Ray Falloff, by (length - end) / Ray Fade, up to
        // 1: a ray fades out as its end nears its length, and the uncrawled rays are dark at a Ray Falloff above 0
        // (bright below 0, no effect at 0). The reference's lengths move by whole pixels, a raster step that ours does
        // not copy.
        if ( crawl && (mode != ModeEnum::eModeRays) ) {
            const double visible = (std::max)(0., length - kSparklesEndEdge);
            double end = visible;
            if ( (motion != 0.) && (visible > 0.) ) {
                const double period = visible;
                // (the ray's angle in the star, stretched by Anamorphic, before Rotation: the crawl turns with the
                // star)
                const double speed = -std::cos(starAngle * OFXS_PI / 180. - direction);
                // (a negative Motion runs the crawl backwards, as in the reference's renders)
                double phase = std::fmod(motion * std::abs(speed), period);
                if (phase < 0.) {
                    phase += period;
                }
                if ( !(phase >= 0.) || !(phase <= period) ) {
                    phase = 0.; // (an infinite or NaN Motion or Direction)
                }
                end = (speed > kSparklesRightAngleSpeed) ? phase : period - phase;
            }
            if ( (mode == ModeEnum::eModeSparkles) && (fadeTolerance > 0.) ) {
                fade = (std::min)( 1., (std::max)(0., (visible - end) / fadeTolerance) );
            }
            // (an uncrawled ray keeps its length, even one shorter than kSparklesEndEdge; a ray of kSparklesEndEdge or
            // shorter has no visible length, so it never crawls: it is drawn at its full length at any Motion)
            if (end < visible) {
                length = (end > 0.) ? end + kSparklesEndEdge : 0.;
            }
        }
        const double thickness = randomThick ? 1. + sparklesRandom(seed, i, 4) * (thick - 1.) : thick;
        int holes = 0;
        double holeStart = 1.;
        if ( broken && (sparklesRandom(seed, i, 5) < brokenAffected) ) {
            holes = randomBrokenHoles ? (int)std::floor( sparklesRandom(seed, i, 6) * (brokenHoles + 1) ) : brokenHoles;
            holeStart = randomBrokenStart ? brokenStart * sparklesRandom(seed, i, 7) : brokenStart;
            holeStart = (std::max)( 0., (std::min)(holeStart, 1.) );
            if (holeStart >= 1.) {
                holes = 0;
            }
        }
        for (int c = 0; c < 3; ++c) {
            if (color[c] == 0.) {
                continue;
            }
            const double sign = (c == 0) ? 1. : (c == 2) ? -1. : 0.;
            const double a = (angle + sign * chromaShift) * OFXS_PI / 180.;
            const double dx = std::cos(a), dy = std::sin(a);
            const double spread = (std::max)(0., 1. + sign * chromaSpread);
            // the stretched end along the ray, cut by the ellipse of the stretched length (of half-axes l times
            // Anamorphic along x, over it along y), where Rotation turned the ray off its stretch; the ray fades along
            // its whole stretched length
            const double reach = length * spread;
            const double ellipse = reach / std::sqrt(dx * dx / (anamorphic * anamorphic) +
                                                     dy * dy * anamorphic * anamorphic);
            const double t1 = (std::min)(reach * stretch, ellipse);
            if ( !(t1 > 0.) ) {
                continue;
            }
            // in pixels
            SparklesRay r;
            r.start.x = pos.x * sx;
            r.start.y = pos.y * sy;
            const OfxPointD s1 = { (pos.x + dx * t1) * sx, (pos.y + dy * t1) * sy };
            const double ex = s1.x - r.start.x, ey = s1.y - r.start.y;
            r.length = std::sqrt(ex * ex + ey * ey);
            if ( !(r.length > 0.) || !(r.length <= DBL_MAX) ) {
                continue;
            }
            r.dir.x = ex / r.length;
            r.dir.y = ey / r.length;
            r.fadeLength = r.length * (reach * stretch) / t1;
            r.mode = mode;
            r.sparkFalloff = sparkFalloff;
            r.fade = fade;
            r.falloff = rayFalloff;
            r.thickness = (std::max)(0., thickness) * rs.y;
            r.scale = rs.y;
            r.triangle = triangle;
            r.gain = gain;
            r.holes = holes;
            r.holeStart = holeStart;
            // (the box holds the ray's reach; the 1 pixel covers a Triangle ray that thickens to 1 pixel)
            const double margin = 0.5 * r.thickness + sparklesReach(rs.y, false) + 1.;
            r.box.x1 = (std::min)(r.start.x, s1.x) - margin;
            r.box.x2 = (std::max)(r.start.x, s1.x) + margin;
            r.box.y1 = (std::min)(r.start.y, s1.y) - margin;
            r.box.y2 = (std::max)(r.start.y, s1.y) + margin;
            rays[c].push_back(r);
        }
    }
} // SparklesPlugin::getRays

// The input's RoD and the project's frame: the rays are drawn over the frame
bool
SparklesPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                      OfxRectD &rod)
{
    const OfxPointD offset = getProjectOffset();
    const OfxPointD size = getProjectSize();
    const OfxRectD frame = { offset.x, offset.y, offset.x + size.x, offset.y + size.y };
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

void
SparklesPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                     RegionOfInterestSetter &rois)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    OfxRectD roi = args.regionOfInterest;
    if ( _visMask->getValueAtTime(args.time) != (int)VisMaskEnum::eVisMaskNone ) {
        OfxPointD pos;
        _position->getValueAtTime(args.time, pos.x, pos.y);
        const double s = (std::max)(0., _visMaskSize->getValueAtTime(args.time) ) + 1.;
        const OfxRectD box = { pos.x - s, pos.y - s, pos.x + s, pos.y + s };
        Coords::rectBoundingBox(roi, box, &roi);
    }
    rois.setRegionOfInterest(*_srcClip, roi);
}

template <class PIX, int nComponents, int maxValue>
void
SparklesPlugin::renderForBitDepth(const RenderArguments &args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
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

    // the visibility mask: the mean of the channel around Position, weighted by (1 - d^2)^2 along x and y, d the
    // distance relative to Mask Blur (as Flare's)
    double mask = 1.;
    const int v = _visMask->getValueAtTime(time);
    if ( src.get() && (v != (int)VisMaskEnum::eVisMaskNone) ) {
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
            OfxPointD pos;
            _position->getValueAtTime(time, pos.x, pos.y);
            const double radius = (std::max)(0., _visMaskSize->getValueAtTime(time) );
            const double lx = pos.x * rs.x / par, ly = pos.y * sy;
            const double rx = radius * rs.x / par, ry = radius * sy;
            mask = sparklesMaskMean<PIX, nComponents, maxValue>(*this, *src, c, lx, ly, rx, ry);
        }
    }
    std::vector<SparklesRay> rays[3];
    double gains[3];
    getRays(time, rs, par, sy, mask, rays, gains);
    const double sigma = sparklesSigma(rs.y);
    const double sigmaFine = sparklesClipSigma(rs.y);
    const double reach = sparklesReach(rs.y, false);
    const double reachFine = sparklesReach(rs.y, true);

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
            const double Y = y + 0.5;
            for (int x = window.x1; x < window.x2; ++x, dstPix += nComponents) {
                const PIX* sp = s ? (const PIX*)s->getPixelAddress(x, y) : NULL;
                const double X = x + 0.5;
                for (int c = 0; c < nComponents; ++c) {
                    double value = sp ? sp[c] / (double)maxValue : 0.;
                    if ( (nComponents >= 3) && (c < 3) && !rays[c].empty() ) {
                        // the rays add up, and their sum is clipped to 1 before Brightness and Color
                        double sum = 0.;
                        for (const SparklesRay& r : rays[c]) {
                            sum += sparklesValue(r, X, Y, sigma, reach);
                        }
                        if (sum > kClipCheck) {
                            // the clip acts before the pixel's antialiasing: the sum clipped to 1 on a grid of points
                            // in the pixel (each with the clip's own antialiasing, kClipSigma), averaged;
                            // the unclipped points keep the pixel's own value (where no point is clipped, the pixel
                            // keeps it all; where all are, it is 1)
                            double clipped = 0., all = 0., belowSum = 0.;
                            int below = 0;
                            for (int j = 0; j < kClipGrid; ++j) {
                                const double sY = y + (j + 0.5) / kClipGrid;
                                for (int i = 0; i < kClipGrid; ++i) {
                                    const double sX = x + (i + 0.5) / kClipGrid;
                                    double sub = 0.;
                                    for (const SparklesRay& r : rays[c]) {
                                        sub += sparklesValue(r, sX, sY, sigmaFine, reachFine);
                                    }
                                    all += sub;
                                    if (sub < 1.) {
                                        clipped += sub;
                                        belowSum += sub;
                                        ++below;
                                    } else {
                                        clipped += 1.;
                                    }
                                }
                            }
                            const double n = kClipGrid * kClipGrid;
                            // the unclipped points' share of the difference between the pixel's value and the grid's:
                            // all of it where no point is clipped (the pixel keeps its value), else within their own
                            // sum either way (at a huge gain, that difference is huge where points are clipped or
                            // beyond the reach; where the sums overflow, inf - inf, the points alone)
                            const double rest = sum - all / n;
                            double share = 0.;
                            if ( (below == kClipGrid * kClipGrid) && (belowSum > 0.) ) {
                                share = rest;
                            } else if ( std::isfinite(rest) ) {
                                share = (std::max)( -belowSum / n, (std::min)(rest * below / n, belowSum / n) );
                            }
                            sum = (std::max)(0., clipped / n + share);
                        }
                        value += gains[c] * (std::min)(sum, 1.);
                    }
                    if (maxValue == 1) {
                        dstPix[c] = (PIX)value;
                    } else {
                        dstPix[c] = (PIX)( (std::max)( 0., (std::min)(value, 1.) ) * maxValue + 0.5 );
                    }
                }
            }
        }
    };
    SparklesRows<decltype(rows)> processor(window.y1, window.y2, rows);
    if (window.y1 < window.y2) {
        processor.multiThread( (unsigned int)(std::min)(window.y2 - window.y1, (int)MultiThread::getNumCPUs()) );
    }
} // SparklesPlugin::renderForBitDepth

void
SparklesPlugin::render(const RenderArguments &args)
{
    const BitDepthEnum depth = _dstClip->getPixelDepth();
    const PixelComponentEnum components = _dstClip->getPixelComponents();
    const int n = (components == ePixelComponentRGBA) ? 4 : (components == ePixelComponentRGB) ? 3 :
                  (components == ePixelComponentAlpha) ? 1 : 0;
#define SPARKLES_RENDER(N) \
    switch (depth) { \
    case eBitDepthUByte: renderForBitDepth<unsigned char, N, 255>(args); break; \
    case eBitDepthUShort: renderForBitDepth<unsigned short, N, 65535>(args); break; \
    case eBitDepthFloat: renderForBitDepth<float, N, 1>(args); break; \
    default: throwSuiteStatusException(kOfxStatErrUnsupported); \
    }
    if (n == 4) {
        SPARKLES_RENDER(4)
    } else if (n == 3) {
        SPARKLES_RENDER(3)
    } else if (n == 1) {
        SPARKLES_RENDER(1)
    } else {
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
#undef SPARKLES_RENDER
}

mDeclarePluginFactory(SparklesPluginFactory, {ofxsThreadSuiteCheck();}, {});

void
SparklesPluginFactory::describe(ImageEffectDescriptor &desc)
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
    ofxsSetOverlayInteractDescriptorV2(desc, new PositionOverlayDescriptorV2<SparklesPositionParam>);
}

static DoubleParamDescriptor*
sparklesDouble(ImageEffectDescriptor &desc,
               PageParamDescriptor* page,
               const char* name,
               const char* label,
               const char* hint,
               double def,
               double dmin,
               double dmax,
               bool angle = false)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setRange(-DBL_MAX, DBL_MAX);
    param->setDisplayRange(dmin, dmax);
    if (angle) {
        param->setDoubleType(eDoubleTypeAngle);
    }
    if (page) {
        page->addChild(*param);
    }

    return param;
}

static BooleanParamDescriptor*
sparklesBool(ImageEffectDescriptor &desc,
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

    return param;
}

static void
sparklesMaskChoice(ImageEffectDescriptor &desc,
                   PageParamDescriptor* page)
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
    param->setDefault(0);
    if (page) {
        page->addChild(*param);
    }
}

void
SparklesPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum /*context*/)
{
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamMode);
        param->setLabel(kParamModeLabel);
        param->setHint(kParamModeHint);
        assert(param->getNOptions() == (int)ModeEnum::eModeRays);
        param->appendOption(kParamModeOptionRays);
        assert(param->getNOptions() == (int)ModeEnum::eModeSparkles);
        param->appendOption(kParamModeOptionSparkles);
        assert(param->getNOptions() == (int)ModeEnum::eModeFireworks);
        param->appendOption(kParamModeOptionFireworks);
        param->setDefault( (int)ModeEnum::eModeRays );
        if (page) {
            page->addChild(*param);
        }
    }
    sparklesBool(desc, page, kParamTriangle, kParamTriangleLabel, kParamTriangleHint);
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamPosition);
        param->setLabel(kParamPositionLabel);
        param->setHint(kParamPositionHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        param->setDefaultCoordinateSystem(eCoordinatesCanonical);
        param->setDefault(700., 600.);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 1000., 1000.);
        if (page) {
            page->addChild(*param);
        }
    }
    sparklesDouble(desc, page, kParamSize, kParamSizeLabel, kParamSizeHint, 300., 100., 1000.);
    sparklesDouble(desc, page, kParamAnamorphic, kParamAnamorphicLabel, kParamAnamorphicHint, 1., 0.5, 2.);
    sparklesDouble(desc, page, kParamRotation, kParamRotationLabel, kParamRotationHint, 0., -90., 90., true)
        ->setLayoutHint(eLayoutHintNoNewLine, 1);
    sparklesBool(desc, page, kParamRelativeRotation, kParamRelativeRotationLabel, kParamRelativeRotationHint);
    {
        DoubleParamDescriptor* param = sparklesDouble(desc, page, kParamRayNb, kParamRayNbLabel, kParamRayNbHint, 50.,
                                                      1., 500.);
        param->setRange(-DBL_MAX, kRayNbMax);
        param->setDisplayRange(1., 500.); // (after setRange: setting the range resets the display range, ofxParam.h)
    }
    sparklesDouble(desc, page, kParamRayThick, kParamRayThickLabel, kParamRayThickHint, 0.2, 1., 15.)
        ->setLayoutHint(eLayoutHintNoNewLine, 1);
    sparklesBool(desc, page, kParamRandomThick, kParamRandomThickLabel, kParamRandomThickHint);
    sparklesDouble(desc, page, kParamSparkFalloff, kParamSparkFalloffLabel, kParamSparkFalloffHint, 0.05, 0., 0.5);
    sparklesDouble(desc, page, kParamRayFalloff, kParamRayFalloffLabel, kParamRayFalloffHint, 2., 0., 10.);
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamSeed);
        param->setLabel(kParamSeedLabel);
        param->setHint(kParamSeedHint);
        param->setDefault(23);
        param->setRange(INT_MIN, INT_MAX);
        param->setDisplayRange(0, 23);
        if (page) {
            page->addChild(*param);
        }
    }
    sparklesDouble(desc, page, kParamBrightness, kParamBrightnessLabel, kParamBrightnessHint, 1., 0., 2.);
    {
        RGBParamDescriptor* param = desc.defineRGBParam(kParamColor);
        param->setLabel(kParamColorLabel);
        param->setHint(kParamColorHint);
        param->setDefault(1., 1., 1.);
        param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 0., 1., 1., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    sparklesDouble(desc, page, kParamChromaShift, kParamChromaShiftLabel, kParamChromaShiftHint, 0., -2., 2.);
    sparklesDouble(desc, page, kParamChromaSpread, kParamChromaSpreadLabel, kParamChromaSpreadHint, 0., -0.5, 0.5);
    sparklesMaskChoice(desc, page);
    // (a negative size is a size of 0: see the render)
    sparklesDouble(desc, page, kParamVisMaskSize, kParamVisMaskSizeLabel, kParamVisMaskSizeHint, 4., 1., 30.);

    PageParamDescriptor *effects = desc.definePageParam(kPageEffects);
    effects->setLabel(kPageEffectsLabel);
    sparklesBool(desc, effects, kParamCrawl, kParamCrawlLabel, kParamCrawlHint);
    sparklesDouble(desc, effects, kParamMotion, kParamMotionLabel, kParamMotionHint, 300., 0., 1000.);
    sparklesDouble(desc, effects, kParamDirection, kParamDirectionLabel, kParamDirectionHint, 0., 0., 360., true);
    {
        // (below 0, Ray Fade does nothing, as at 0)
        DoubleParamDescriptor* param = sparklesDouble(desc, effects, kParamFadeTolerance, kParamFadeToleranceLabel,
                                                      kParamFadeToleranceHint, 30., 0., 500.);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0., 500.);
    }
    sparklesBool(desc, effects, kParamBroken, kParamBrokenLabel, kParamBrokenHint);
    sparklesDouble(desc, effects, kParamBrokenAffected, kParamBrokenAffectedLabel, kParamBrokenAffectedHint, 50., 0., 100.);
    {
        // (above 1, the reference renders 1: no break)
        DoubleParamDescriptor* param = sparklesDouble(desc, effects, kParamBrokenStart, kParamBrokenStartLabel,
                                                      kParamBrokenStartHint, 0.7, 0., 1.);
        param->setRange(-DBL_MAX, 1.);
        param->setDisplayRange(0., 1.);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    sparklesBool(desc, effects, kParamRandomBrokenStart, kParamRandomBrokenStartLabel, kParamRandomBrokenStartHint);
    sparklesDouble(desc, effects, kParamBrokenHoles, kParamBrokenHolesLabel, kParamBrokenHolesHint, 0.2, 0.1, 1.)
        ->setLayoutHint(eLayoutHintNoNewLine, 1);
    sparklesBool(desc, effects, kParamRandomBrokenHoles, kParamRandomBrokenHolesLabel, kParamRandomBrokenHolesHint);
    sparklesBool(desc, effects, kParamSparks, kParamSparksLabel, kParamSparksHint);
    sparklesDouble(desc, effects, kParamSparksDirection, kParamSparksDirectionLabel, kParamSparksDirectionHint, 0., 0., 360., true);
    sparklesDouble(desc, effects, kParamSparksAngle, kParamSparksAngleLabel, kParamSparksAngleHint, 45., 0., 360., true);
} // SparklesPluginFactory::describeInContext

ImageEffect*
SparklesPluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new SparklesPlugin(handle);
}

static SparklesPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
