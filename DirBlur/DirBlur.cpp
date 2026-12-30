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
 * OFX DirBlur plugin.
 */

#include <cfloat>
#include <climits>
#include <cmath>
#include <algorithm>
#include <limits>
#include <string>
#include <vector>
#include <cstddef>
#include <cstdlib>

#include "ofxsImageEffect.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h" // ofxsMaskRoDExcludesRenderWindow, ofxsProcessDescribeParams
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "DirBlurOFX"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Blur the image along a direction (Linear), towards a centre (Zoom) or around a centre (Radial).\n" \
    "Each pixel of the output is the plain mean of point samples of the Source, each taken at the nearest pixel: " \
    "the samples start at the pixel and go one way only (against the direction for Linear, towards the centre " \
    "for Zoom, without going past it, counter-clockwise around the centre for Radial). DirBlur version 1 (obsolete) " \
    "instead averages transformed copies of the whole image (translated, scaled or rotated), filtered, on both sides " \
    "of the pixel when Centered is checked.\n" \
    "Outside of the format, Linear reads the pixels of its edge; outside of the Source, it reads black, and so " \
    "do Zoom and Radial, except that with a Quality above 1, the squares beyond the Source take its edge pixels.\n" \
    "A negative Length blurs Zoom away from the centre and Radial clockwise; Linear blurs as with the positive " \
    "Length.\n" \
    "By default R, G and B are blurred; the channels that are not blurred keep the Source."

#define kPluginIdentifier "net.sf.openfx.DirBlur"

// the inner step of DirBlur: Quality divides Length and Center, at full resolution (obsolete: the hosts that
// support the flag hide it)
#define kPluginBareName "DirBlurBareOFX"
#define kPluginBareDescription \
    "The inner step of DirBlurOFX, not meant for direct use (the hosts that support the obsolete flag hide it): use " \
    "DirBlurOFX.\n" \
    "The same blur, but Quality only divides Length and the coordinates of Center, at full resolution (the " \
    "centre moves towards the origin), where DirBlurOFX renders the blur on the Source made Quality times " \
    "smaller with them, and enlarges it."
#define kPluginBareIdentifier "net.sf.openfx.DirBlurBare"
// history:
// DirBlur 1.x (Transform/Transform.cpp, obsolete): the mean of transformed copies of the image (Transform3x3)
// DirBlur 2.0: this plug-in, a new major of the same identifier (Linear, Zoom and Radial)
// DirBlurBare 1.0: initial version
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginBareVersionMajor 1 // DirBlurBare
#define kPluginBareVersionMinor 0

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamType "type"
#define kParamTypeLabel "Type"
#define kParamTypeHint "The shape of the blur."
#define kParamTypeOptionZoom "Zoom", "Each pixel is smeared away from the centre, over Length pixels.", "zoom"
#define kParamTypeOptionRadial "Radial", "Each pixel is smeared around the centre, over Length degrees.", "radial"
#define kParamTypeOptionLinear "Linear", "Each pixel is smeared in the direction of Angle, over Length pixels.", "linear"
enum TypeEnum
{
    eTypeZoom = 0,
    eTypeRadial,
    eTypeLinear,
};

#define kParamHoldout "holdout"
#define kParamHoldoutLabel "Holdout"
#define kParamHoldoutHint "Zoom: the samples that fall on a pixel where this channel of the Source is not zero are " \
    "left out, and the smear goes on towards the centre to replace them, and past it, but not more than one pixel " \
    "past the centre: the samples that are not replaced count as black. With a negative Length, the smear goes on " \
    "away from the centre, but not more than Length away from the pixel. A channel that the Source does not have " \
    "holds nothing."
#define kParamHoldoutOptionNone "None", "No holdout.", "none"
#define kParamHoldoutOptionR "R", "The red channel of the Source.", "r"
#define kParamHoldoutOptionG "G", "The green channel of the Source.", "g"
#define kParamHoldoutOptionB "B", "The blue channel of the Source.", "b"
#define kParamHoldoutOptionA "A", "The alpha channel of the Source.", "a"
enum HoldoutEnum
{
    eHoldoutNone = 0,
    eHoldoutR,
    eHoldoutG,
    eHoldoutB,
    eHoldoutA,
};

#define kParamCenter "center"
#define kParamCenterLabel "Center"
#define kParamCenterHint "Zoom, Radial: the centre of the blur. Linear with Use Target: the start of the direction."

#define kParamLength "length"
#define kParamLengthLabel "Length"
#define kParamLengthHint "The length of the blur: pixels for Linear and Zoom, degrees for Radial. Negative: Zoom " \
    "goes away from the centre, Radial turns clockwise, and Linear is the same as with the positive length."

#define kParamAngle "angle"
#define kParamAngleLabel "Angle"
#define kParamAngleHint "Linear: the direction of the blur, in degrees (0: up, 90: right)."

#define kParamTarget "target"
#define kParamTargetLabel "Target"
#define kParamTargetHint "Linear with Use Target: the blur goes in the direction from Center to Target."

#define kParamUseTarget "useTarget"
#define kParamUseTargetLabel "Use Target"
#define kParamUseTargetHint "Linear: the direction of the blur goes from Center to Target, instead of Angle. " \
    "Its length is still Length. With Target on Center, there is no direction, and no blur."

#define kParamSamples "samples"
#define kParamSamplesLabel "Samples"
#define kParamSamplesHint "The number of samples per pixel of Length (per degree for Radial; far from the centre, " \
    "where one pixel of arc is less than a degree, Radial takes this many samples per pixel of arc). It may be " \
    "fractional (the samples are 1 / Samples apart); below 1, it is 1. A pixel takes at most 32768 samples: " \
    "above that, they are spread over the whole length or arc. Zoom takes at least one sample, the pixel itself, " \
    "and a negative Pixel Offset adds up to 32768 more samples before the pixel (below -32768, the extra samples " \
    "are cut, not spread)."

#define kParamPixelAspect "pixelAspect"
#define kParamPixelAspectLabel "Pixel Aspect"
#define kParamPixelAspectHint "The blur is done as if the pixels were this many times wider than high: lengths, " \
    "angles and the circles of Radial are computed with this width. It does not depend on the pixel aspect ratio " \
    "of the Source, which only places Center and Target. A negative value mirrors the blur horizontally. A value " \
    "closer to 0 than 1e-6 is taken as 1e-6 (-1e-6 if negative): the horizontal steps are then a million times " \
    "as long."

#define kParamQuality "quality"
#define kParamQualityLabel "Quality"
#define kParamQualityHint "The blur is rendered on the Source made Quality times smaller (at least 1: each pixel " \
    "the mean of a square of Quality by Quality pixels, the pixels beyond the " \
    "Source being its edge pixels), then scaled back up (bilinearly): faster, but less sharp. Length and Center " \
    "are divided by it, so the blur keeps its size and its place. 1 is the best quality."
#define kParamQualityBareHint "This value (at least 1) divides Length for Linear and Zoom, and " \
    "the coordinates of Center for Zoom and Radial (the centre moves towards the origin), at full resolution: " \
    "the inner step of the Quality of DirBlurOFX, the node to use."

#define kParamPixelOffset "pixelOffset"
#define kParamPixelOffsetLabel "Pixel Offset"
#define kParamPixelOffsetHint "Zoom: the first samples of each pixel, as many as this value, count as black. A negative value adds as many samples before the pixel, on the other side from the centre (towards " \
    "it with a negative Length); the mean is still divided by the number of samples without them, so the result can " \
    "be brighter than the Source. With a holdout, they count as samples: the smear then takes as many more. The " \
    "pixel at the centre, which has no direction, is kept."

// No pixel takes more samples than this, in every type (a design choice: the power of two above what the sliders
// of Linear and Zoom reach, Length 200 times Samples 100, and it bounds the render time); above it, the samples
// are spread over the whole length or arc
static const int kMaxSamples = 32768;
// Zoom with a holdout: the walk towards the centre ends after this many steps at most. Held samples do not count,
// so the walk is not bounded by kMaxSamples: it takes about the distance to the centre times Samples steps (within
// the sliders, far below this guard), and only this guard bounds it for huge values. Zoom with a negative Pixel
// Offset also takes up to kMaxSamples more samples before the pixel (pixelOffsetSamples() cuts them there).
static const int kMaxWalk = 1 << 24;

static const double kDegToRad = OFXS_PI / 180.;

// the sizes of Pixel Aspect that the render uses
static const double kMinPixelAspect = 1e-6;
static const double kMaxPixelAspect = 1e6;

// a coordinate rounded to the nearest pixel (halves go up, so that an image moved by whole pixels rounds the same),
// kept in the range of an int (a far-off sample is outside of the Source anyway); a coordinate that is not finite is
// pixel 0
static inline int
nearestPixel(double v)
{
    if ( !std::isfinite(v) ) {
        return 0;
    }

    return (int)(std::max)( -1e9, (std::min)(std::floor(v + 0.5), 1e9) );
}

// Linear, Zoom: the number of samples of a smear of 'length' pixels (of the image being rendered), with
// 'samples' samples per pixel, before it is clamped to [1, kMaxSamples]; the first sample is the pixel itself,
// and the samples are 1 / samples pixel apart. Linear: the samples closer than the length, ceil(length *
// samples) (0 for a length of 0). Zoom: the whole number of steps in the length, floor(length * samples) (at
// least 1 after the clamp: the pixel itself). Linear divides the sum of its samples by their number.
static double
sampleCount(double length,
            double samples,
            bool zoom)
{
    const double steps = length * samples;

    return zoom ? std::floor(steps) : std::ceil(steps);
}

// a number of samples, clamped to [1, kMaxSamples] (NaN gives 1)
static int
clampSamples(double n)
{
    return (int)(std::max)( 1., (std::min)(n, (double)kMaxSamples) );
}

// Radial: the samples of a pixel, and the angle between two of them (radians, positive)
struct RadialSteps
{
    int n = 1;
    double step = 0.;
};

// Radial: the samples of a pixel at the distance r (pixels) of the centre, for a smear of theta degrees with
// 'samples' samples per degree. Either the samples are 1 / samples degree apart (floor(theta * samples) + 1 of
// them), or, far from the centre, where one pixel of arc is less than a degree, they are one pixel of arc
// apart divided by samples: asin(1 / r) / samples (as many as fit in theta, rounded up).
// Above kMaxSamples, the samples are spread over the whole arc, sparser.
static RadialSteps
radialSamples(double theta,
              double samples,
              double r)
{
    // the angle (radians) of one pixel of arc
    const double arc = (r > 1.) ? std::asin(1. / r) : 0.;
    const bool fromArc = (r > 1.) && (arc < kDegToRad);
    const double arcStep = arc / samples;
    const double nWanted = fromArc ? std::ceil(theta * kDegToRad / arcStep) : std::floor(theta * samples) + 1.;
    RadialSteps steps;

    steps.n = (int)(std::max)( 1., (std::min)(nWanted, (double)kMaxSamples) );
    if (nWanted > kMaxSamples) {
        steps.step = theta / steps.n * kDegToRad;
    } else {
        steps.step = fromArc ? arcStep : kDegToRad / samples;
    }

    return steps;
}

// Quality, at least 1
static double
qualityDivisor(int quality)
{
    return (std::max)( 1., (double)quality );
}

// a pixel coordinate, kept in [INT_MIN / 2, INT_MAX / 2]: an infinite region (kOfxFlagInfiniteMin and Max) stays far
// beyond any image, and the sum or the difference of two of them fits in an int (NaN gives INT_MIN / 2)
static int
clampPixel(double v)
{
    return (int)(std::max)( (double)(INT_MIN / 2), (std::min)( v, (double)(INT_MAX / 2) ) );
}

// Quality q above 1: the pixels a1 <= a < a2 of the image (on one axis) give the pixels *s1 <= i < *s2 of the image q
// times smaller (pixel i is the box of the pixels q i to q i + q - 1), with h = (q - 1) / 2: from floor((a1 + h) / q)
// - 1 to floor((a2 + h) / q), the boxes that cover the Source and, where the edge allows it, one box beyond each edge.
// The boxes beyond the Source take its edge pixels, so that the bilinear enlargement near the edge reads an image
// clamped at its edge, and the enlarged image is cut at the centres of the outer boxes (from q s1 + h to
// q s2 - h), past which the enlargement would only repeat them.
static void
shrinkRange(int a1,
            int a2,
            int q,
            int* s1,
            int* s2)
{
    const long long h = (q - 1) / 2;

    *s1 = clampPixel( std::floor( ( (long long)a1 + h ) / (double)q ) - 1. );
    *s2 = clampPixel( std::floor( ( (long long)a2 + h ) / (double)q ) + 1. );
}

// Quality above 1: the pixel x of the output reads the pixels floor(s) and floor(s) + 1 of the image Quality times
// smaller, s = (x + 0.5) / q - 0.5: the lowest one for the pixels x1 <= x (*lo), the highest one for the pixels
// x < x2 (*hi)
static void
enlargeReads(int x1,
             int x2,
             int q,
             int* lo,
             int* hi)
{
    *lo = (int)std::floor( (x1 + 0.5) / q - 0.5 );
    *hi = (int)std::floor( (x2 - 0.5) / q - 0.5 ) + 1;
}

// the settings shared by all pixels
struct DirBlurSettings
{
    TypeEnum type = eTypeZoom;
    double zcx = 0., zcy = 0.; // Zoom, Radial: the centre (divided by Quality), in pixels of the image being rendered,
                               // where pixel (x, y) is sampled at (x, y): its centre
    double dx = 0., dy = 1.; // Linear: the step for one sample per pixel (y up; x divided by Pixel Aspect)
    double pixelAspect = 1.; // negative: mirrored horizontally
    double pixelAspectSize = 1.; // its absolute value
    double theta = 0.; // Radial: the length, in degrees (positive)
    double turn = 1.; // Radial: 1 to turn counter-clockwise, -1 clockwise (a negative Length)
    int nLinear = 1; // Linear, Zoom: the number of samples
    double spread = 0.; // Linear, Zoom above kMaxSamples: the distance between two samples (0: 1 / samples)
    double length = 0.; // Zoom: the length (divided by Quality, positive), in pixels of the image being rendered
    bool outward = false; // Zoom: away from the centre (a negative Length)
    double samples = 1.; // per pixel, or per degree
    int skip = 0; // Zoom: the number of first samples that count as black
    HoldoutEnum holdout = eHoldoutNone; // Zoom
};

class DirBlurProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask
    DirBlurSettings _s;
    bool _process[4];
    OfxRectI _srcRod; // the region of definition of the Source, in pixels (the image may be a part of it)
    OfxRectI _format; // Linear: the format of the Source, in pixels
    // the pixels of the Source image, for the samples: its data, bounds, row and pixel bytes, and the pixels a
    // sample reads (in its region of definition and its bounds; the others are black)
    const char* _srcData;
    OfxRectI _srcBounds;
    std::ptrdiff_t _srcRowBytes;
    std::ptrdiff_t _srcPixelBytes;
    OfxRectI _srcRead;
    // Quality above 1: the blur of the shrunk image writes its sums, divided, into _smallDst (nComponents floats per
    // pixel, over _smallDstBounds) instead of the output image; the render that enlarges it reads them from _up
    // (over _upBounds), and _q is Quality
    float* _smallDst;
    OfxRectI _smallDstBounds;
    const float* _up;
    OfxRectI _upBounds;
    int _q;

public:
    DirBlurProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
    {
        _srcRod.x1 = _srcRod.y1 = _srcRod.x2 = _srcRod.y2 = 0;
        _format = _srcRod;
        _srcData = NULL;
        _srcBounds = _srcRod;
        _srcRowBytes = 0;
        _srcPixelBytes = 0;
        _srcRead = _srcRod;
        _smallDst = NULL;
        _smallDstBounds = _srcRod;
        _up = NULL;
        _upBounds = _srcRod;
        _q = 1;
        std::fill(_process, _process + 4, true);
    }

    void setSrcImg(const Image *v)
    {
        _srcImg = v;
        updateSrcRead();
    }

    // the blur of the shrunk image: its Source (nComponents floats per pixel over bounds) and its output
    void setSmall(const float* src,
                  const OfxRectI& srcBounds,
                  float* dst,
                  const OfxRectI& dstBounds,
                  int nComponents)
    {
        _srcImg = NULL;
        _srcData = (const char*)src;
        _srcBounds = srcBounds;
        _srcPixelBytes = (std::ptrdiff_t)nComponents * (std::ptrdiff_t)sizeof(float);
        _srcRowBytes = (std::ptrdiff_t)(srcBounds.x2 - srcBounds.x1) * _srcPixelBytes;
        _smallDst = dst;
        _smallDstBounds = dstBounds;
        updateSrcRead();
    }

    // the render that enlarges the blur of the image Quality times smaller (nComponents floats per pixel)
    void setUp(const float* up,
               const OfxRectI& upBounds,
               int q)
    {
        _up = up;
        _upBounds = upBounds;
        _q = q;
    }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const DirBlurSettings& s,
                   const OfxRectI& srcRod,
                   const OfxRectI& format,
                   double mix)
    {
        _s = s;
        _srcRod = srcRod;
        _format = format;
        _mix = mix;
        updateSrcRead();
    }

private:
    // the pixels that a sample reads: in the region of definition and in the bounds of the Source image
    void updateSrcRead()
    {
        _srcRead.x1 = _srcRead.y1 = _srcRead.x2 = _srcRead.y2 = 0;
        if (_smallDst) {
            // the shrunk image (setSmall())
            if (!_srcData) {
                return;
            }
        } else {
            _srcData = NULL;
            if ( !_srcImg || !_srcImg->getPixelData() || (_srcImg->getPixelBytes() == 0) ) {
                return;
            }
            _srcData = (const char*)_srcImg->getPixelData();
            _srcBounds = _srcImg->getBounds();
            _srcRowBytes = _srcImg->getRowBytes();
            _srcPixelBytes = _srcImg->getPixelBytes();
        }
        _srcRead.x1 = (std::max)(_srcRod.x1, _srcBounds.x1);
        _srcRead.y1 = (std::max)(_srcRod.y1, _srcBounds.y1);
        _srcRead.x2 = (std::min)(_srcRod.x2, _srcBounds.x2);
        _srcRead.y2 = (std::min)(_srcRod.y2, _srcBounds.y2);
    }

public:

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

    // Quality q above 1: shrinks the Source q times (the pixels srcRead of the image q times smaller, whose
    // Source is smallSrc and format smallFormat), blurs it over read, and enlarges that into the render window
    virtual void processShrunk(int q,
                               const OfxRectI& smallSrc,
                               const OfxRectI& srcRead,
                               const OfxRectI& read,
                               const OfxRectI& smallFormat) = 0;
};

// Quality above 1, along one axis: the box of q pixels from a, its pixels beyond lo <= x < hi being those of the
// edges: the pixels first to last, each one counted once, plus below more times for the first one and above more
// times for the last one
struct BoxAxis
{
    int first = 0, last = 0;
    double below = 0., above = 0.;
};

static BoxAxis
boxAxis(long long a,
        int q,
        int lo,
        int hi)
{
    BoxAxis box;
    const long long b = a + q - 1;
    const long long i1 = (std::max)(a, (long long)lo);
    const long long i2 = (std::min)(b, (long long)hi - 1);

    if (i1 > i2) {
        // all beyond the edge
        box.first = box.last = (b < lo) ? lo : hi - 1;
        box.below = q - 1;

        return box;
    }
    box.first = (int)i1;
    box.last = (int)i2;
    box.below = (double)(i1 - a);
    box.above = (double)(b - i2);

    return box;
}

static double
boxWeight(const BoxAxis& box,
          int x)
{
    return 1. + ( (x == box.first) ? box.below : 0. ) + ( (x == box.last) ? box.above : 0. );
}

template <class PIX, int nComponents, int maxValue>
class DirBlurProcessor
    : public DirBlurProcessorBase
{
public:
    DirBlurProcessor(ImageEffect &instance)
        : DirBlurProcessorBase(instance)
    {
    }

private:
    // the component of the holdout channel in the images, or -1 (none, or not in the images)
    static int holdoutComponent(HoldoutEnum h)
    {
        if (h == eHoldoutNone) {
            return -1;
        }
        if (nComponents == 1) {
            return (h == eHoldoutA) ? 0 : -1;
        }
        const int c = (int)h - (int)eHoldoutR;

        return (c < nComponents) ? c : -1;
    }

    // the Source pixel (sx, sy), NULL (black) outside of the Source; Linear first moves it to the nearest pixel
    // of the format
    const PIX* sourcePixel(int sx,
                           int sy) const
    {
        if (_s.type == eTypeLinear) {
            sx = (std::max)( _format.x1, (std::min)(sx, _format.x2 - 1) );
            sy = (std::max)( _format.y1, (std::min)(sy, _format.y2 - 1) );
        }
        if ( (sx < _srcRead.x1) || (_srcRead.x2 <= sx) || (sy < _srcRead.y1) || (_srcRead.y2 <= sy) ) {
            return NULL;
        }

        return srcAddress(sx, sy);
    }

    // the address of the Source pixel (sx, sy), which is in its bounds
    const PIX* srcAddress(int sx,
                          int sy) const
    {
        return (const PIX *)( _srcData + (std::ptrdiff_t)(sy - _srcBounds.y1) * _srcRowBytes +
                              (std::ptrdiff_t)(sx - _srcBounds.x1) * _srcPixelBytes );
    }

    // the Source pixel nearest to (px, py) (halves go up: nearestPixel())
    const PIX* sourcePixel(double px,
                           double py) const
    {
        return sourcePixel( nearestPixel(px), nearestPixel(py) );
    }

    // the sums of the samples, in double precision
    typedef double Acc;

    static void add(const PIX* p,
                    Acc* acc)
    {
        if (p) {
            for (int c = 0; c < nComponents; ++c) {
                acc[c] += (Acc)p[c];
            }
        }
    }

    // ---- Quality: the Source made q times smaller, its blur, enlarged

    // Quality q above 1: the image q times smaller over the pixels wanted of it (nComponents floats per pixel, in
    // *shrunk, over *srcRead): the mean of each box of q by q pixels of the Source, its pixels beyond the Source
    // being those of its edges; only the boxes of the Source image that the host gave (and one beyond each edge),
    // so that an infinite Source makes no infinite image: beyond them, the blur reads black, as at Quality 1.
    // False if there is none (no Source, or none of it wanted).
    bool shrinkSource(int q,
                      const OfxRectI& wanted,
                      OfxRectI* srcRead,
                      std::vector<float>* shrunk) const
    {
        OfxRectI given = {0, 0, 0, 0};
        shrinkRange(_srcRead.x1, _srcRead.x2, q, &given.x1, &given.x2);
        shrinkRange(_srcRead.y1, _srcRead.y2, q, &given.y1, &given.y2);
        const bool haveSrc = _srcData && !Coords::rectIsEmpty(_srcRead) &&
                             Coords::rectIntersection(wanted, given, srcRead);
        if (!haveSrc) {
            return false;
        }
        boxMeans(q, *srcRead, shrunk);

        return true;
    }

    // Quality q above 1: the box means of the pixels srcRead of the image q times smaller, into *small (each box
    // weighted by the pixels it covers, its pixels beyond the Source counted as its edge pixels: boxAxis())
    void boxMeans(int q,
                  const OfxRectI& srcRead,
                  std::vector<float>* shrunk) const
    {
        const std::ptrdiff_t w = (std::ptrdiff_t)srcRead.x2 - srcRead.x1;
        shrunk->assign( (std::size_t)w * (std::size_t)( (std::ptrdiff_t)srcRead.y2 - srcRead.y1 ) * nComponents, 0.f );
        std::vector<BoxAxis> columns( (std::size_t)w );
        for (int i = srcRead.x1; i < srcRead.x2; ++i) {
            columns[i - srcRead.x1] = boxAxis( (long long)q * i, q, _srcRead.x1, _srcRead.x2 );
        }
        const double area = (double)q * q;
        Acc acc[nComponents];
        float* out = shrunk->data();
        for (int j = srcRead.y1; j < srcRead.y2; ++j) {
            if ( _effect.abort() ) {
                return;
            }
            const BoxAxis rows = boxAxis( (long long)q * j, q, _srcRead.y1, _srcRead.y2 );
            for (int i = srcRead.x1; i < srcRead.x2; ++i, out += nComponents) {
                const BoxAxis& cols = columns[i - srcRead.x1];
                std::fill(acc, acc + nComponents, Acc(0));
                for (int sy = rows.first; sy <= rows.last; ++sy) {
                    const double wy = boxWeight(rows, sy);
                    for (int sx = cols.first; sx <= cols.last; ++sx) {
                        const double wxy = wy * boxWeight(cols, sx);
                        const PIX* p = srcAddress(sx, sy);
                        for (int c = 0; c < nComponents; ++c) {
                            acc[c] += wxy * (Acc)p[c];
                        }
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    out[c] = (float)(acc[c] / area);
                }
            }
        }
    }

    // Quality q above 1: shrinks the Source (shrinkSource()), blurs that over read with the same settings (Length
    // and the centre are already divided by q), and enlarges it into the render window (enlargeRow())
    void processShrunk(int q,
                       const OfxRectI& smallSrc,
                       const OfxRectI& smallSrcRead,
                       const OfxRectI& read,
                       const OfxRectI& smallFormat) OVERRIDE FINAL
    {
        OfxRectI srcRead = {0, 0, 0, 0};
        std::vector<float> shrunk;
        const bool haveSrc = shrinkSource(q, smallSrcRead, &srcRead, &shrunk);
        if ( _effect.abort() ) {
            return;
        }
        // its blur
        std::vector<float> blurred( (std::size_t)( (std::ptrdiff_t)read.x2 - read.x1 ) *
                                    (std::size_t)( (std::ptrdiff_t)read.y2 - read.y1 ) * nComponents, 0.f );
        {
            DirBlurProcessor<float, nComponents, 1> inner(_effect);
            inner.setValues(_s, smallSrc, smallFormat, 1.);
            inner.setSmall(haveSrc ? shrunk.data() : NULL, srcRead, blurred.data(), read, nComponents);
            inner.setRenderWindow(read, _renderScale);
            inner.process();
        }
        if ( _effect.abort() ) {
            return;
        }
        // enlarged into the render window
        setUp(blurred.data(), read, q);
        process();
        setUp(NULL, read, 1);
    }

    // ---- Zoom: the geometry of the ray, then the walk along it (Pixel Offset and Holdout)

    // Zoom: the ray of the pixel (x, y), from the pixel towards the centre (away from it with a negative Length)
    struct ZoomRay
    {
        double len = 0.; // the distance to the centre, x times Pixel Aspect (0: the pixel is the centre)
        double dx = 0., dy = 0.; // the unit step along the ray, from the pixel (x divided by |Pixel Aspect|)
        int n = 1; // the number of samples, the divisor of their sum
        double spread = 0.; // the distance between two samples (0: 1 / Samples)
    };

    // Zoom: the ray of the pixel (x, y). Towards the centre, a pixel closer to it than the length takes only the
    // samples before the centre: floor(distance * Samples) of them (at least one, the pixel itself), so that no
    // sample goes past the centre.
    ZoomRay zoomRay(int x,
                    int y) const
    {
        ZoomRay ray;
        // the vector from the centre, x times Pixel Aspect (a negative Pixel Aspect mirrors it)
        const double vx = x - _s.zcx;
        const double vy = y - _s.zcy;
        const double vxs = vx * _s.pixelAspect;
        const double len = std::sqrt(vxs * vxs + vy * vy);

        ray.len = len;
        ray.n = _s.nLinear;
        // above kMaxSamples, the samples are spread over the whole length (0: 1 / samples apart)
        ray.spread = _s.spread;
        if (len == 0.) {
            return ray; // no direction
        }
        if ( !_s.outward && (len <= _s.length) ) {
            const double steps = len * _s.samples;
            ray.n = (int)(std::max)( 1., (std::min)( std::floor(steps), (double)kMaxSamples ) );
            ray.spread = (steps > kMaxSamples) ? len / kMaxSamples : 0.;
        }
        ray.dx = vxs / len / _s.pixelAspectSize;
        ray.dy = vy / len;
        if (_s.outward) {
            ray.dx = -ray.dx;
            ray.dy = -ray.dy;
        }

        return ray;
    }

    // Zoom: the sum of the samples of the pixel (x, y) along its ray, into acc (their divisor is ray.n).
    // - Pixel Offset: a positive one makes the first samples black (they still count); a negative one adds as
    //   many samples before the pixel (k < 0, on the other side from the centre, or towards it with a negative
    //   Length), which do not change the divisor, so the result may be brighter than the Source.
    // - Holdout (the channel `holdout`, or -1): a sample on a held pixel (that channel not 0) is left out and the
    //   walk goes on, until it has the number of samples or is more than one pixel past the centre along the ray
    //   (away from the centre: more than the length from the pixel). The samples that a negative Pixel Offset
    //   adds count towards that number then, and are never left out. The divisor stays ray.n.
    void zoomWalk(int x,
                  int y,
                  const ZoomRay& ray,
                  int holdout,
                  Acc* acc) const
    {
        const bool countBefore = (holdout >= 0) && (_s.skip < 0);
        const int wanted = countBefore ? ray.n - _s.skip : ray.n;
        const double tMax = _s.outward ? _s.length : ray.len + 1.;
        int taken = 0;
        for (int k = (std::min)(0, _s.skip); (k < 0 || taken < wanted) && k < kMaxWalk; ++k) {
            if ( (k >= 0) && (k < _s.skip) ) {
                ++taken; // black
                continue;
            }
            const double t = (ray.spread > 0.) ? k * ray.spread : k / _s.samples;
            if ( (holdout >= 0) && (t > tMax) ) {
                break; // too far along the ray
            }
            const double px = x - t * ray.dx;
            const double py = y - t * ray.dy;
            const PIX* p = sourcePixel(px, py);
            if ( (holdout >= 0) && p && (p[holdout] != 0) ) {
                continue;
            }
            if ( (k >= 0) || countBefore ) {
                ++taken;
            }
            add(p, acc);
        }
    }

    // Zoom: the sum of the samples of the pixel (x, y) and their divisor; the pixel at the centre has no
    // direction and is its only sample
    int zoom(int x,
             int y,
             int holdout,
             Acc* acc) const
    {
        const ZoomRay ray = zoomRay(x, y);

        if (ray.len == 0.) {
            add(sourcePixel(x, y), acc);

            return 1;
        }

        zoomWalk(x, y, ray, holdout, acc);

        return ray.n;
    }

    // ---- Radial: the samples on the arc of the pixel around the centre

    // Radial: the polar angle of the vector (vxs, vy) from the centre, x times Pixel Aspect, in [-pi / 2, pi / 2]:
    // the arc tangent of vy / vxs, up or down on the vertical line through the centre (0 at the centre). Left of
    // the centre the distance is taken negative instead (radial()).
    static double radialStartAngle(double vxs,
                                   double vy)
    {
        if (vxs != 0.) {
            return std::atan(vy / vxs);
        }
        if (vy != 0.) {
            return (vy > 0.) ? OFXS_PI / 2 : -OFXS_PI / 2;
        }

        return 0.;
    }

    // Radial: the sum of the samples of the pixel (x, y) and their number. The pixel is turned around the centre
    // (counter-clockwise, y up, or clockwise with a negative Length), x times Pixel Aspect: sample k is at the
    // angle k step from the pixel's, at the pixel's distance from the centre (radialSamples()).
    int radial(int x,
               int y,
               Acc* acc) const
    {
        const double vy = y - _s.zcy;
        const double vx = x - _s.zcx;
        const double vxs = vx * _s.pixelAspect;
        const double r = std::sqrt(vxs * vxs + vy * vy);
        const RadialSteps steps = radialSamples(_s.theta, _s.samples, r);
        const double angle0 = radialStartAngle(vxs, vy);
        const double rSigned = (vx < 0.) ? -r : r;
        const double step = (_s.turn < 0.) ? -steps.step : steps.step;

        for (int k = 0; k < steps.n; ++k) {
            const double angle = angle0 + k * step;
            // (the centre stays the centre)
            const double px = _s.zcx + ( (r == 0.) ? 0. : rSigned * std::cos(angle) / _s.pixelAspect );
            const double py = _s.zcy + rSigned * std::sin(angle);
            add(sourcePixel(px, py), acc);
        }

        return steps.n;
    }

    // the sum of the samples of the pixel (x, y), and their number: a one-sided mean, that starts at the pixel
    int smear(int x,
              int y,
              int holdout,
              Acc* acc) const
    {
        switch (_s.type) {
        case eTypeZoom:

            return zoom(x, y, holdout, acc);
        case eTypeRadial:

            return radial(x, y, acc);
        case eTypeLinear:
            break;
        }
        // (Linear is summed by rows: linearRow())
        assert(false);

        return 1;
    }

    // Linear (with a direction): the sums of the samples of the pixels x1 <= x < x2 of row y, into rowAcc
    // (nComponents per pixel), sample k of every pixel, then sample k + 1. Sample k is k / samples from the pixel;
    // above kMaxSamples, k times the spread, so that the samples are spread over the whole length. False if the
    // render was aborted.
    bool linearRow(int y,
                   int x1,
                   int x2,
                   Acc* rowAcc) const
    {
        std::fill(rowAcc, rowAcc + (std::ptrdiff_t)(x2 - x1) * nComponents, Acc(0));
        for (int k = 0; k < _s.nLinear; ++k) {
            if ( ( (k & 63) == 63 ) && _effect.abort() ) {
                return false;
            }
            const double t = (_s.spread > 0.) ? k * _s.spread : k / _s.samples;
            const double ox = t * _s.dx;
            // the row of the sample: in the format, then in the Source (or black)
            const int sy = (std::max)( _format.y1, (std::min)(nearestPixel(y - t * _s.dy), _format.y2 - 1) );
            if ( (sy < _srcRead.y1) || (_srcRead.y2 <= sy) ) {
                continue;
            }
            const char* row = _srcData + (std::ptrdiff_t)(sy - _srcBounds.y1) * _srcRowBytes;
            Acc* a = rowAcc;
            for (int x = x1; x < x2; ++x, a += nComponents) {
                const int sx = (std::max)( _format.x1, (std::min)(nearestPixel(x - ox), _format.x2 - 1) );
                if ( (sx < _srcRead.x1) || (_srcRead.x2 <= sx) ) {
                    continue;
                }
                const PIX* p = (const PIX*)( row + (std::ptrdiff_t)(sx - _srcBounds.x1) * _srcPixelBytes );
                for (int c = 0; c < nComponents; ++c) {
                    a[c] += (Acc)p[c];
                }
            }
        }

        return true;
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        const bool empty = !_srcData || (_srcBounds.x2 <= _srcBounds.x1) || (_srcBounds.y2 <= _srcBounds.y1) ||
                           (_srcRod.x2 <= _srcRod.x1) || (_srcRod.y2 <= _srcRod.y1);
        const int holdout = holdoutComponent(_s.holdout);
        float tmpPix[nComponents];
        Acc pixAcc[nComponents];
        // Linear: the sums of a whole row, sample after sample, and what they are divided by
        const bool byRow = !_up && !empty && (_s.type == eTypeLinear);
        std::vector<Acc> rowAcc( byRow ? (std::size_t)(procWindow.x2 - procWindow.x1) * nComponents : 0 );
        const Acc rowDivisor = (Acc)_s.nLinear;
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            if ( byRow && !linearRow(y, procWindow.x1, procWindow.x2, rowAcc.data()) ) {
                break;
            }
            if (_up) {
                enlargeRow(y, procWindow.x1, procWindow.x2);
                continue;
            }
            float* smallPix = _smallDst ? _smallDst + ( (std::ptrdiff_t)(y - _smallDstBounds.y1) *
                                                        (_smallDstBounds.x2 - _smallDstBounds.x1) +
                                                        (procWindow.x1 - _smallDstBounds.x1) ) * nComponents : NULL;
            PIX *dstPix = _smallDst ? NULL : (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += _smallDst ? 0 : nComponents) {
                const Acc* acc = pixAcc;
                Acc n;
                if (byRow) {
                    acc = rowAcc.data() + (std::size_t)(x - procWindow.x1) * nComponents;
                    n = rowDivisor;
                } else {
                    // (many samples per pixel: abort within the row too)
                    if ( ( ( (x - procWindow.x1) & 15 ) == 15 ) && _effect.abort() ) {
                        return;
                    }
                    std::fill(pixAcc, pixAcc + nComponents, Acc(0));
                    n = (Acc)(empty ? 1 : smear(x, y, holdout, pixAcc));
                }
                if (smallPix) {
                    for (int c = 0; c < nComponents; ++c) {
                        *smallPix++ = (float)(acc[c] / n);
                    }
                    continue;
                }
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = (float)(acc[c] / n);
                }
                output(tmpPix, x, y, dstPix);
            }
        }
    }

    // the output pixel (x, y) from the blurred value tmpPix: masked and mixed with the Source, and the components
    // that are not processed are those of the Source (alpha is the only one of an Alpha image)
    void output(float* tmpPix,
                int x,
                int y,
                PIX* dstPix) const
    {
        ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix,
                                                      _maskFringe, MaskClampEnum::eMaskClampWeight); // mask x Mix clamped to [0, 1]
        for (int c = 0; c < nComponents; ++c) {
            if ( !_process[nComponents == 1 ? 3 : c] ) {
                const bool in = _srcData && (_srcBounds.x1 <= x) && (x < _srcBounds.x2) &&
                                (_srcBounds.y1 <= y) && (y < _srcBounds.y2);
                const PIX *srcPix = in ? srcAddress(x, y) : NULL;
                dstPix[c] = srcPix ? srcPix[c] : PIX();
            }
        }
    }

    // Quality above 1: the pixel x of the output reads the shrunk image at (x + 0.5) / Quality - 0.5 (pixel i of the
    // shrunk image is the box of Quality by Quality pixels from Quality times i, so that the two have the same
    // centre), bilinearly, its pixels beyond its bounds being those of its edges
    static void upTap(int x,
                      int q,
                      int lo,
                      int hi,
                      int* i0,
                      int* i1,
                      float* w1)
    {
        const double sx = (x + 0.5) / q - 0.5;
        const double f = std::floor(sx);
        const int i = (int)f;

        *w1 = (float)(sx - f);
        *i0 = (std::max)( lo, (std::min)(i, hi - 1) );
        *i1 = (std::max)( lo, (std::min)(i + 1, hi - 1) );
    }

    // Quality above 1: the pixels x1 <= x < x2 of row y, enlarged from the blur of the shrunk image
    void enlargeRow(int y,
                    int x1,
                    int x2) const
    {
        int j0, j1;
        float wy;
        upTap(y, _q, _upBounds.y1, _upBounds.y2, &j0, &j1, &wy);
        const std::ptrdiff_t rowFloats = (std::ptrdiff_t)(_upBounds.x2 - _upBounds.x1) * nComponents;
        const float* row0 = _up + (std::ptrdiff_t)(j0 - _upBounds.y1) * rowFloats;
        const float* row1 = _up + (std::ptrdiff_t)(j1 - _upBounds.y1) * rowFloats;
        float tmpPix[nComponents];
        PIX *dstPix = (PIX *) _dstImg->getPixelAddress(x1, y);
        for (int x = x1; x < x2; x++, dstPix += nComponents) {
            int i0, i1;
            float wx;
            upTap(x, _q, _upBounds.x1, _upBounds.x2, &i0, &i1, &wx);
            const float* a = row0 + (std::ptrdiff_t)(i0 - _upBounds.x1) * nComponents;
            const float* b = row0 + (std::ptrdiff_t)(i1 - _upBounds.x1) * nComponents;
            const float* c0 = row1 + (std::ptrdiff_t)(i0 - _upBounds.x1) * nComponents;
            const float* d = row1 + (std::ptrdiff_t)(i1 - _upBounds.x1) * nComponents;
            for (int c = 0; c < nComponents; ++c) {
                const float bottom = a[c] + wx * (b[c] - a[c]);
                const float top = c0[c] + wx * (d[c] - c0[c]);
                tmpPix[c] = bottom + wy * (top - bottom);
            }
            output(tmpPix, x, y, dstPix);
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class DirBlurPlugin
    : public ImageEffect
{
public:

    /** @brief ctor */
    // bare: the inner step only (Quality divides Length and Center, at full resolution)
    DirBlurPlugin(OfxImageEffectHandle handle,
                  bool bare)
        : ImageEffect(handle)
        , _bare(bare)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert(_dstClip);
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert(_srcClip);
        _maskClip = fetchClip("Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _type = fetchChoiceParam(kParamType);
        _processR = fetchBooleanParam(kOfxsParamProcessR);
        _processG = fetchBooleanParam(kOfxsParamProcessG);
        _processB = fetchBooleanParam(kOfxsParamProcessB);
        _processA = fetchBooleanParam(kOfxsParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        _holdout = fetchChoiceParam(kParamHoldout);
        _center = fetchDouble2DParam(kParamCenter);
        _length = fetchDoubleParam(kParamLength);
        _angle = fetchDoubleParam(kParamAngle);
        _target = fetchDouble2DParam(kParamTarget);
        _useTarget = fetchBooleanParam(kParamUseTarget);
        _samples = fetchDoubleParam(kParamSamples);
        _pixelAspect = fetchDoubleParam(kParamPixelAspect);
        _quality = fetchIntParam(kParamQuality);
        _pixelOffset = fetchIntParam(kParamPixelOffset);
        assert(_type && _holdout && _center && _length && _angle && _target && _useTarget && _samples &&
               _pixelAspect && _quality && _pixelOffset);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = _bare ? NULL : fetchBooleanParam(kParamMaskFringe);
        assert( _mix && _maskInvert && (_bare || _maskFringe) );

        updateEnabled();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(DirBlurProcessorBase &, const RenderArguments &args);

    // the settings of the blur at the render scale renderScale, for a Source of pixel aspect ratio par, and their
    // stages
    DirBlurSettings blurSettings(double time, const OfxPointD& renderScale, double par) const;
    void sampleSettings(double time, double renderScale, double q, DirBlurSettings& s) const;
    void linearGeometry(double time, double par, DirBlurSettings& s) const;
    void centreGeometry(double time, const OfxPointD& renderScale, double par, double q, DirBlurSettings& s) const;
    void zoomOptions(double time, double renderScale, DirBlurSettings& s) const;

    void updateEnabled()
    {
        const TypeEnum type = (TypeEnum)_type->getValue();
        const bool linear = type == eTypeLinear;
        const bool useTarget = linear && _useTarget->getValue();

        _holdout->setEnabled(type == eTypeZoom);
        _center->setEnabled(!linear || useTarget);
        _angle->setEnabled(linear && !useTarget);
        _target->setEnabled(useTarget);
        _useTarget->setEnabled(linear);
        _pixelOffset->setEnabled(type == eTypeZoom);
    }

    // Linear: the unit direction of the blur in pixels (y up, before Pixel Aspect), false if there is none (Use
    // Target with Target on Center)
    bool linearDirection(double time,
                         double par,
                         double* dx,
                         double* dy) const
    {
        if ( _useTarget->getValueAtTime(time) ) {
            const OfxPointD center = _center->getValueAtTime(time);
            const OfxPointD target = _target->getValueAtTime(time);
            *dx = (target.x - center.x) / par;
            *dy = target.y - center.y;
            const double d = std::sqrt(*dx * *dx + *dy * *dy);
            if ( !(d > 0.) ) {
                *dx = *dy = 0.;

                return false;
            }
            *dx /= d;
            *dy /= d;
        } else {
            const double a = _angle->getValueAtTime(time) * kDegToRad;
            *dx = std::sin(a); // 0: up, 90: right
            *dy = std::cos(a);
        }

        return true;
    }

    // the Pixel Aspect param, at least kMinPixelAspect and at most kMaxPixelAspect in size (0 and NaN give
    // kMinPixelAspect)
    double pixelAspect(double time) const
    {
        const double pa = _pixelAspect->getValueAtTime(time);
        const double a = std::fabs(pa);
        const double size = (a >= kMinPixelAspect) ? (std::min)(a, kMaxPixelAspect) : kMinPixelAspect;

        return (pa < 0.) ? -size : size;
    }

    // the size of Length (a negative Length blurs the other way), 0 if it is not finite
    double absLength(double time) const
    {
        const double length = std::fabs( _length->getValueAtTime(time) );

        return std::isfinite(length) ? length : 0.;
    }

    // the Samples param, at least 1 (its hard minimum, for hosts that don't enforce it)
    double samples(double time) const
    {
        return (std::max)( 1., _samples->getValueAtTime(time) );
    }

    // Zoom: the number of first samples that count as black (negative: the number of samples added before the
    // pixel), at the render scale: Pixel Offset
    int pixelOffsetSamples(double time,
                           double renderScale) const
    {
        const double offset = _pixelOffset->getValueAtTime(time);
        const double skip = std::floor(offset * renderScale + 0.5);

        // (a NaN render scale gives 0)
        return (int)(std::max)( (double)-kMaxSamples, (std::min)( (double)kMaxSamples, (skip == skip) ? skip : 0. ) );
    }

    // Linear: whether the output reads the Source under it: mixed with it (Mix below 1, or a mask), or in the
    // channels that are not blurred, which keep it
    bool readsSourceUnder(double time) const
    {
        return ( ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) < 1. ) ||
               ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() ) ||
               !( _processR->getValueAtTime(time) && _processG->getValueAtTime(time) &&
                  _processB->getValueAtTime(time) && _processA->getValueAtTime(time) );
    }

    // Linear, Zoom: how far the samples of a pixel are from it at most, along x and y, in pixels of the image
    // the blur is done on (at the render scale renderScale, with Length lq in those pixels). Linear: Length along
    // its direction, x divided by |Pixel Aspect| as its steps are (0 without a direction). Zoom: Length, or the
    // reach of the samples that a negative Pixel Offset adds (that many samples, 1 / Samples pixel apart), along
    // any ray, whose horizontal steps are up to 1 / |Pixel Aspect| pixels wide. Radial: 0 (radialRod()). The
    // regions of definition and of interest of every Quality all grow by it.
    OfxPointD sampleReach(double time,
                          double par,
                          double renderScale,
                          double lq) const
    {
        const TypeEnum type = (TypeEnum)_type->getValueAtTime(time);
        const double pa = std::fabs( pixelAspect(time) );
        OfxPointD r = {0., 0.};

        if (type == eTypeLinear) {
            double dx = 0., dy = 0.;
            if ( linearDirection(time, par, &dx, &dy) ) {
                r.x = std::fabs(lq * dx) / pa;
                r.y = std::fabs(lq * dy);
            }
        } else if (type == eTypeZoom) {
            double reach = lq;
            const int skip = pixelOffsetSamples(time, renderScale);
            if (skip < 0) {
                reach = (std::max)( reach, -skip / samples(time) );
            }
            r.x = reach * (std::max)(1., 1. / pa);
            r.y = reach;
        }

        return r;
    }

    // Linear, Zoom: the reach of the samples (sampleReach()), in canonical coordinates (*padX, *padY), rounded up
    // to whole pixels of the image being rendered, plus one for the rounding of the samples to the nearest pixel
    void linearPad(double time,
                   const OfxPointD& renderScale,
                   double par,
                   double* padX,
                   double* padY) const
    {
        const OfxPointD r = sampleReach(time, par, renderScale.x, absLength(time) * renderScale.x);

        *padX = ( std::ceil(r.x) + 1. ) / renderScale.x * par;
        *padY = ( std::ceil(r.y) + 1. ) / renderScale.y;
    }

    // the region of definition of the blur of the pixels src (pixels of the image it is done on, at the render
    // scale renderScale, Length lq and the centre c in those pixels; see getRegionOfDefinition())
    OfxRectD blurRod(double time,
                     double par,
                     double renderScale,
                     const OfxRectD& src,
                     double lq,
                     const OfxPointD& c) const;
    // its stages, one per type
    OfxRectD linearRod(double time, double par, const OfxRectD& src, double lq) const;
    OfxRectD zoomRod(double time, double par, double renderScale, const OfxRectD& src, double lq,
                     const OfxPointD& c) const;
    OfxRectD radialRod(double time, const OfxRectD& src, const OfxPointD& c) const;

    // Quality above 1, the pixels of the image Quality times smaller (all at the render scale): its Source (the
    // boxes that cover the Source, one more on each side), the region of definition of its blur, the pixels of
    // that blur that the enlarged render window reads, the pixels of its Source that they read, and its format
    struct Shrink
    {
        int q = 1;
        OfxRectI src = {0, 0, 0, 0};
        OfxRectI blurred = {0, 0, 0, 0};
        OfxRectI read = {0, 0, 0, 0};
        OfxRectI srcRead = {0, 0, 0, 0}; // may be empty
        OfxRectI format = {0, 0, 0, 0};
    };

    // Quality, at least 1 (and at most INT_MAX / 4)
    int shrinkFactor(double time) const
    {
        return (int)(std::min)( qualityDivisor( _quality->getValueAtTime(time) ), (double)(INT_MAX / 4) );
    }

    // Quality above 1: the Shrink of the render window (false if nothing is rendered)
    bool shrinkWindows(double time,
                       const OfxPointD& renderScale,
                       double par,
                       const OfxRectI& srcRodPixel,
                       const OfxRectI& formatPixel,
                       const OfxRectI& window,
                       Shrink* sh) const;

private:
    const bool _bare;
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    ChoiceParam *_type;
    BooleanParam *_processR;
    BooleanParam *_processG;
    BooleanParam *_processB;
    BooleanParam *_processA;
    ChoiceParam *_holdout;
    Double2DParam *_center;
    DoubleParam *_length;
    DoubleParam *_angle;
    Double2DParam *_target;
    BooleanParam *_useTarget;
    DoubleParam *_samples;
    DoubleParam *_pixelAspect;
    IntParam *_quality;
    IntParam *_pixelOffset;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe; // NULL for the bare one, which has no Fringe
};

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

/* set up and run a processor */
void
DirBlurPlugin::setupAndProcess(DirBlurProcessorBase &processor,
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
    // the Source, once, for the region of interest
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

    const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
# ifndef NDEBUG
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
# endif
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time), _maskFringe && _maskFringe->getValueAtTime(time) );
    }

    // lengths are in pixels of the full image: the horizontal render scale is used, and the pixel aspect ratio
    // of the Source only places the centre and the target (the smear is done on the pixels, with Pixel Aspect)
    const double par = Coords::parOrOne( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : 1. );
    const double q = shrinkFactor(time);
    const DirBlurSettings s = blurSettings(time, args.renderScale, par);
    OfxRectI srcRodPixel = {0, 0, 0, 0};
    OfxRectI formatPixel = {0, 0, 0, 0};
    if ( src.get() ) {
        Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(time), args.renderScale, par, &srcRodPixel);
        // the format, or the project on hosts without one (at least one pixel)
        Coords::toPixelEnclosing(Coords::clipFormatCanonical(_srcClip, *this), args.renderScale, par, &formatPixel);
        formatPixel.x2 = (std::max)(formatPixel.x1 + 1, formatPixel.x2);
        formatPixel.y2 = (std::max)(formatPixel.y1 + 1, formatPixel.y2);
    }
    processor.setProcess( _processR->getValueAtTime(time), _processG->getValueAtTime(time),
                          _processB->getValueAtTime(time), _processA->getValueAtTime(time) );
    processor.setValues( s, srcRodPixel, formatPixel, _mix->getValueAtTime(time) );
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    // Quality above 1: the blur of the image Quality times smaller, enlarged
    Shrink sh;
    if ( !_bare && (q > 1.) && src.get() &&
         shrinkWindows(time, args.renderScale, par, srcRodPixel, formatPixel, args.renderWindow, &sh) ) {
        processor.processShrunk(sh.q, sh.src, sh.srcRead, sh.read, sh.format);

        return;
    }
    processor.process();
} // DirBlurPlugin::setupAndProcess

// The settings of the blur, shared by all pixels, in pixels of the image being rendered (Quality times smaller
// when it is above 1): the type, then the samples (sampleSettings(), which reads the type), then the geometry of
// the type (linearGeometry() for Linear, centreGeometry() for Zoom and Radial), then the options of Zoom
// (zoomOptions()) and of Radial. Each stage writes its own fields of the settings, except that linearGeometry()
// resets the sample count when there is no direction.
DirBlurSettings
DirBlurPlugin::blurSettings(double time,
                            const OfxPointD& renderScale,
                            double par) const
{
    DirBlurSettings s;
    const double length = absLength(time);
    const bool negative = _length->getValueAtTime(time) < 0.;
    const double q = shrinkFactor(time);

    s.type = (TypeEnum)_type->getValueAtTime(time);
    sampleSettings(time, renderScale.x, q, s);
    if (s.type == eTypeLinear) {
        linearGeometry(time, par, s);
    } else {
        centreGeometry(time, renderScale, par, q, s);
    }
    if (s.type == eTypeZoom) {
        zoomOptions(time, renderScale.x, s);
    }
    s.theta = length; // Radial: an angle does not depend on the render scale
    s.turn = negative ? -1. : 1.;

    return s;
}

// Samples, Pixel Aspect, and for Linear and Zoom (s.type) the length in pixels of the image being rendered (at
// the render scale renderScale, divided by Quality q) and the number of samples of a pixel; above kMaxSamples,
// they are spread over the length
void
DirBlurPlugin::sampleSettings(double time,
                              double renderScale,
                              double q,
                              DirBlurSettings& s) const
{
    const double pa = pixelAspect(time);
    const double lengthPixels = absLength(time) * renderScale / q;

    s.samples = samples(time);
    s.pixelAspect = pa;
    s.pixelAspectSize = std::fabs(pa);
    s.nLinear = clampSamples( sampleCount(lengthPixels, s.samples, s.type == eTypeZoom) );
    s.length = lengthPixels;
    if ( (s.type != eTypeRadial) && (lengthPixels * s.samples > kMaxSamples) ) {
        s.spread = lengthPixels / kMaxSamples;
    }
}

// Linear: the step between two samples (one per pixel, against the direction; x divided by Pixel Aspect).
// Without a direction (Use Target with Target on Center), one sample: the pixel itself (isIdentity() gives the
// Source).
void
DirBlurPlugin::linearGeometry(double time,
                              double par,
                              DirBlurSettings& s) const
{
    double dx = 0., dy = 0.;

    if ( !linearDirection(time, par, &dx, &dy) ) {
        s.nLinear = 1;
        s.spread = 0.;
    }
    s.dx = dx / pixelAspect(time);
    s.dy = dy;
}

// Zoom, Radial: the centre, divided by Quality q (in the image q times smaller, pixel i covers q i to q i + q), at
// the index of the pixel whose centre it is (pixel x covers x to x + 1, its centre at x + 0.5), so that the
// blur keeps its place at every Quality
void
DirBlurPlugin::centreGeometry(double time,
                              const OfxPointD& renderScale,
                              double par,
                              double q,
                              DirBlurSettings& s) const
{
    const OfxPointD center = _center->getValueAtTime(time);
    // from the bottom left corner of pixel (0, 0)
    const double cx = center.x * renderScale.x / par;
    const double cy = center.y * renderScale.y;

    s.zcx = cx / q - 0.5;
    s.zcy = cy / q - 0.5;
}

// Zoom: the way (towards the centre, away from it with a negative Length), Pixel Offset (the first samples that
// count as black, or those added before the pixel) and Holdout; with Length 0, no blur (as isIdentity()),
// whatever Pixel Offset and Holdout are
void
DirBlurPlugin::zoomOptions(double time,
                           double renderScale,
                           DirBlurSettings& s) const
{
    s.outward = _length->getValueAtTime(time) < 0.;
    if (absLength(time) > 0.) {
        s.skip = pixelOffsetSamples(time, renderScale);
        s.holdout = (HoldoutEnum)_holdout->getValueAtTime(time);
    }
}

// the internal render function
template <int nComponents>
void
DirBlurPlugin::renderInternal(const RenderArguments &args,
                              BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        DirBlurProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        DirBlurProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        DirBlurProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
DirBlurPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    const int dstComponentCount  = _dstClip->getPixelComponentCount();

    assert( kSupportsMultipleClipPARs   || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    switch (dstComponentCount) {
    case 4:
        renderInternal<4>(args, dstBitDepth);
        break;
    case 3:
        renderInternal<3>(args, dstBitDepth);
        break;
    case 1:
        renderInternal<1>(args, dstBitDepth);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

bool
DirBlurPlugin::isIdentity(const IsIdentityArguments &args,
                          Clip * &identityClip,
                          double & /*identityTime*/,
                          int& /*view*/,
                          std::string& /*plane*/)
{
    const double time = args.time;
    const double length = absLength(time);
    const bool processed = _processR->getValueAtTime(time) || _processG->getValueAtTime(time) ||
                           _processB->getValueAtTime(time) || _processA->getValueAtTime(time);
    const TypeEnum type = (TypeEnum)_type->getValueAtTime(time);
    // Linear without a direction (Use Target with Target on Center): no blur
    double dx = 0., dy = 0.;
    const bool noDirection = (type == eTypeLinear) &&
                             !linearDirection(time, Coords::parOrOne( _srcClip->getPixelAspectRatio() ), &dx, &dy);
    // Linear, Zoom: a single sample is the pixel itself, unless Zoom leaves it out or adds some
    const int q = shrinkFactor(time);
    const double count = sampleCount(length * args.renderScale.x / q, samples(time), type == eTypeZoom);
    const bool zoomLeavesOut = (type == eTypeZoom) &&
                               ( ( (HoldoutEnum)_holdout->getValueAtTime(time) != eHoldoutNone ) ||
                                 (pixelOffsetSamples(time, args.renderScale.x) != 0) );
    const bool single = (type != eTypeRadial) && !zoomLeavesOut && (count <= 1.);
    // (Quality above 1 shrinks and enlarges the Source, even without a blur; not the bare one)
    const bool noBlur = ( (q == 1) || _bare ) && ( (length == 0.) || noDirection || single );

    if ( !processed || noBlur || (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) ) {
        identityClip = _srcClip;

        return true;
    }
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

// Linear: the samples are at most Length pixels away from their pixel, moved to the nearest pixel of the format,
// and the Source under the output when it is mixed in or some channels are not blurred; Zoom: at most Length
// pixels away; Radial, and Zoom with a holdout: anywhere in the Source
void
DirBlurPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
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
    OfxRectD roi = srcRod;
    const TypeEnum type = (TypeEnum)_type->getValueAtTime(time);
    const bool holdout = (type == eTypeZoom) && ( (HoldoutEnum)_holdout->getValueAtTime(time) != eHoldoutNone );
    if ( !_bare && (shrinkFactor(time) > 1) ) {
        // Quality above 1: the boxes of the pixels of the image Quality times smaller that its blur reads (those
        // beyond the Source read its edges), and the Source under the output, which the blur is mixed with or
        // which the channels that are not blurred keep
        const double par = Coords::parOrOne( _srcClip->getPixelAspectRatio() );
        OfxRectI window, srcRodPixel, formatPixel;
        Coords::toPixelEnclosing(args.regionOfInterest, args.renderScale, par, &window);
        Coords::toPixelEnclosing(srcRod, args.renderScale, par, &srcRodPixel);
        Coords::toPixelEnclosing(Coords::clipFormatCanonical(_srcClip, *this), args.renderScale, par, &formatPixel);
        Shrink sh;
        if ( !shrinkWindows(time, args.renderScale, par, srcRodPixel, formatPixel, window, &sh) ||
             Coords::rectIsEmpty(sh.srcRead) ) {
            return; // nothing of the Source is read
        }
        // the pixel v of the Source (or the nearest edge pixel of lo <= v < hi)
        const auto clampTo = [](long long v, int lo, int hi) {
            return (int)(std::max)( (long long)lo, (std::min)(v, (long long)hi - 1) );
        };
        const long long q = sh.q;
        const OfxRectI read = {
            clampTo(q * sh.srcRead.x1, srcRodPixel.x1, srcRodPixel.x2),
            clampTo(q * sh.srcRead.y1, srcRodPixel.y1, srcRodPixel.y2),
            clampTo(q * sh.srcRead.x2 - 1, srcRodPixel.x1, srcRodPixel.x2) + 1,
            clampTo(q * sh.srcRead.y2 - 1, srcRodPixel.y1, srcRodPixel.y2) + 1
        };
        Coords::toCanonical(read, args.renderScale, par, &roi);
        if ( readsSourceUnder(time) ) {
            Coords::rectBoundingBox(roi, args.regionOfInterest, &roi);
        }
        if ( !Coords::rectIntersection(roi, srcRod, &roi) ) {
            return;
        }
    } else if ( (type != eTypeRadial) && !holdout ) {
        const double par = Coords::parOrOne( _srcClip->getPixelAspectRatio() );
        double padX, padY;
        linearPad(time, args.renderScale, par, &padX, &padY);
        roi = args.regionOfInterest;
        roi.x1 -= padX;
        roi.x2 += padX;
        roi.y1 -= padY;
        roi.y2 += padY;
        if (type == eTypeLinear) {
            // the nearest pixels of the format (or of the project, on hosts without a format; at least one pixel
            // of it)
            const OfxRectD format = Coords::clipFormatCanonical(_srcClip, *this);
            const double px = par / args.renderScale.x;
            const double py = 1. / args.renderScale.y;
            roi.x1 = (std::max)( format.x1, (std::min)(roi.x1, format.x2 - px) );
            roi.x2 = (std::min)( format.x2, (std::max)(roi.x2, format.x1 + px) );
            roi.y1 = (std::max)( format.y1, (std::min)(roi.y1, format.y2 - py) );
            roi.y2 = (std::min)( format.y2, (std::max)(roi.y2, format.y1 + py) );
            // and the Source under the output, which the blur is mixed with (Mix below 1, or a mask) or which the
            // channels that are not blurred keep
            if ( readsSourceUnder(time) ) {
                Coords::rectBoundingBox(roi, args.regionOfInterest, &roi);
            }
        }
        if ( !Coords::rectIntersection(roi, srcRod, &roi) ) {
            return; // nothing of the Source is read
        }
    }
    rois.setRegionOfInterest(*_srcClip, roi);
}

// The region of definition of the blur of the Source region src: src is in pixels of the image the blur is done on
// (at the render scale renderScale), and so are Length lq and the centre c (from the bottom left corner of pixel
// (0, 0)). Each type grows src by the reach of its samples (linearRod(), zoomRod(), radialRod()); with Length 0
// it is src.
OfxRectD
DirBlurPlugin::blurRod(double time,
                       double par,
                       double renderScale,
                       const OfxRectD& src,
                       double lq,
                       const OfxPointD& c) const
{
    if (lq == 0.) {
        return src;
    }
    switch ( (TypeEnum)_type->getValueAtTime(time) ) {
    case eTypeLinear:

        return linearRod(time, par, src, lq);
    case eTypeZoom:

        return zoomRod(time, par, renderScale, src, lq, c);
    case eTypeRadial:

        return radialRod(time, src, c);
    }

    return src;
}

// Linear: the Source grown by the reach of the samples along each axis (sampleReach()), rounded down, plus one
// pixel (the reach along an axis may be a whole number only up to rounding); without a direction, the Source.
// Within the format, it holds every pixel the samples can fill; past the format, where the samples repeat the
// format's edge pixels, it cuts that extension at the reach.
OfxRectD
DirBlurPlugin::linearRod(double time,
                         double par,
                         const OfxRectD& src,
                         double lq) const
{
    OfxRectD r = src;
    double dx = 0., dy = 0.;

    if ( linearDirection(time, par, &dx, &dy) ) {
        const OfxPointD reach = sampleReach(time, par, 1., lq);
        const double padX = std::floor(reach.x) + 1.;
        const double padY = std::floor(reach.y) + 1.;
        r.x1 -= padX;
        r.x2 += padX;
        r.y1 -= padY;
        r.y2 += padY;
    }

    return r;
}

// Zoom: the samples of a pixel are at most the reach of the samples away from it (sampleReach(); the walk of a
// holdout goes on only over held pixels, which are in the Source), plus one pixel for the rounding to the nearest
// pixel. The region also covers the centre, with one pixel around it, the same on every side. With a negative
// Length, the samples go away from the centre (those that a negative Pixel Offset adds go towards it, within the
// reach), so a pixel outside of the box of the Source and the centre reads the Source only within the reach:
// the same bound holds.
OfxRectD
DirBlurPlugin::zoomRod(double time,
                       double par,
                       double renderScale,
                       const OfxRectD& src,
                       double lq,
                       const OfxPointD& c) const
{
    OfxRectD r;
    const OfxPointD reach = sampleReach(time, par, renderScale, lq);
    const double padX = std::floor(reach.x) + 1.;
    const double padY = std::floor(reach.y) + 1.;
    r.x1 = (std::min)( src.x1, std::floor(c.x) - 1. ) - padX;
    r.y1 = (std::min)( src.y1, std::floor(c.y) - 1. ) - padY;
    r.x2 = (std::max)( src.x2, std::floor(c.x) + 2. ) + padX;
    r.y2 = (std::max)( src.y2, std::floor(c.y) + 2. ) + padY;

    return r;
}

// Radial: the samples of a pixel are on its ellipse around the centre, x times |Pixel Aspect| at the same
// distance r (radial()), and a pixel reads the Source only if its r is at most that of the farthest corner of the
// Source, rho; so the region is the box of the ellipse through that corner, rho / |Pixel Aspect| wide on each side
// of the centre and rho high, plus one pixel (a negative Length turns the other way, on the same ellipse)
OfxRectD
DirBlurPlugin::radialRod(double time,
                         const OfxRectD& src,
                         const OfxPointD& c) const
{
    OfxRectD r;
    const double pa = std::fabs( pixelAspect(time) );
    double rho = 0.;

    for (int j = 0; j < 4; ++j) {
        const double vx = ( ( (j & 1) ? src.x2 : src.x1 ) - c.x ) * pa;
        const double vy = ( (j >> 1) ? src.y2 : src.y1 ) - c.y;
        rho = (std::max)( rho, std::sqrt(vx * vx + vy * vy) );
    }
    const double rhoX = rho / pa;
    r.x1 = (std::min)(src.x1, std::ceil(c.x - rhoX) - 1.);
    r.y1 = (std::min)(src.y1, std::ceil(c.y - rho) - 1.);
    r.x2 = (std::max)(src.x2, std::floor(c.x + rhoX) + 1.);
    r.y2 = (std::max)(src.y2, std::floor(c.y + rho) + 1.);

    return r;
}

// The blur of the Source (in pixels of the full-size image, with Quality dividing Length and the centre:
// blurRod()). Quality q above 1 (not bare): the blur of the image q times smaller (the pixels i of shrinkRange()), enlarged
// from q i + h to q i - h, h = (q - 1) / 2, also with Length 0.
bool
DirBlurPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                     OfxRectD &rod)
{
    const double time = args.time;

    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    const double length = absLength(time);
    const int q = shrinkFactor(time);
    const bool shrink = !_bare && (q > 1);
    if ( Coords::rectIsEmpty(srcRod) || Coords::rectIsInfinite(srcRod) || ( (length == 0.) && !shrink ) ) {
        return false; // the region of the Source
    }
    const double par = Coords::parOrOne( _srcClip->getPixelAspectRatio() );
    const double lq = length / q;
    // in pixels of the full-size image
    OfxRectD src = {srcRod.x1 / par, srcRod.y1, srcRod.x2 / par, srcRod.y2};
    const OfxPointD center = _center->getValueAtTime(time);
    const OfxPointD c = {center.x / par / q, center.y / q};
    OfxRectD r;
    if (shrink) {
        // the image q times smaller
        int sx1, sx2, sy1, sy2;
        shrinkRange( clampPixel( std::floor(src.x1) ), clampPixel( std::ceil(src.x2) ), q, &sx1, &sx2 );
        shrinkRange( clampPixel( std::floor(src.y1) ), clampPixel( std::ceil(src.y2) ), q, &sy1, &sy2 );
        const OfxRectD shrunk = {(double)sx1, (double)sy1, (double)sx2, (double)sy2};
        const OfxRectD b = blurRod(time, par, 1., shrunk, lq, c);
        const int h = (q - 1) / 2;
        r.x1 = b.x1 * q + h;
        r.y1 = b.y1 * q + h;
        r.x2 = b.x2 * q - h;
        r.y2 = b.y2 * q - h;
    } else {
        r = blurRod(time, par, 1., src, lq, c);
    }
    rod.x1 = r.x1 * par;
    rod.y1 = r.y1;
    rod.x2 = r.x2 * par;
    rod.y2 = r.y2;

    return true;
}

bool
DirBlurPlugin::shrinkWindows(double time,
                             const OfxPointD& renderScale,
                             double par,
                             const OfxRectI& srcRodPixel,
                             const OfxRectI& formatPixel,
                             const OfxRectI& window,
                             Shrink* sh) const
{
    const int q = shrinkFactor(time);

    sh->q = q;
    if ( Coords::rectIsEmpty(srcRodPixel) || Coords::rectIsEmpty(window) ) {
        return false;
    }
    shrinkRange(srcRodPixel.x1, srcRodPixel.x2, q, &sh->src.x1, &sh->src.x2);
    shrinkRange(srcRodPixel.y1, srcRodPixel.y2, q, &sh->src.y1, &sh->src.y2);
    // the blur of the image q times smaller: Length and the centre divided by q (as in setupAndProcess())
    const OfxPointD center = _center->getValueAtTime(time);
    const OfxPointD c = {center.x * renderScale.x / par / q, center.y * renderScale.y / q};
    const double lq = absLength(time) * renderScale.x / q;
    const OfxRectD shrunk = {(double)sh->src.x1, (double)sh->src.y1, (double)sh->src.x2, (double)sh->src.y2};
    const OfxRectD b = blurRod(time, par, renderScale.x, shrunk, lq, c);
    sh->blurred.x1 = clampPixel( std::floor(b.x1) );
    sh->blurred.y1 = clampPixel( std::floor(b.y1) );
    sh->blurred.x2 = clampPixel( std::ceil(b.x2) );
    sh->blurred.y2 = clampPixel( std::ceil(b.y2) );
    // the pixels of the blur that the window reads (those beyond it are its edges)
    enlargeReads(window.x1, window.x2, q, &sh->read.x1, &sh->read.x2);
    enlargeReads(window.y1, window.y2, q, &sh->read.y1, &sh->read.y2);
    sh->read.x1 = (std::max)( sh->blurred.x1, (std::min)(sh->read.x1, sh->blurred.x2 - 1) );
    sh->read.x2 = (std::max)( sh->blurred.x1, (std::min)(sh->read.x2, sh->blurred.x2 - 1) ) + 1;
    sh->read.y1 = (std::max)( sh->blurred.y1, (std::min)(sh->read.y1, sh->blurred.y2 - 1) );
    sh->read.y2 = (std::max)( sh->blurred.y1, (std::min)(sh->read.y2, sh->blurred.y2 - 1) ) + 1;
    // Linear: the format q times smaller, as the Source (with one more pixel on each side)
    shrinkRange(formatPixel.x1, formatPixel.x2, q, &sh->format.x1, &sh->format.x2);
    shrinkRange(formatPixel.y1, formatPixel.y2, q, &sh->format.y1, &sh->format.y2);
    // the pixels of its Source that the blur of those reads (as getRegionsOfInterest())
    const TypeEnum type = (TypeEnum)_type->getValueAtTime(time);
    const bool holdout = (type == eTypeZoom) && ( (HoldoutEnum)_holdout->getValueAtTime(time) != eHoldoutNone );
    OfxRectI r = sh->src;
    if ( (type != eTypeRadial) && !holdout ) {
        const OfxPointD reach = sampleReach(time, par, renderScale.x, lq);
        const double padX = (std::min)( std::ceil(reach.x) + 1., (double)(INT_MAX / 4) );
        const double padY = (std::min)( std::ceil(reach.y) + 1., (double)(INT_MAX / 4) );
        r.x1 = clampPixel( (double)sh->read.x1 - padX );
        r.x2 = clampPixel( (double)sh->read.x2 + padX );
        r.y1 = clampPixel( (double)sh->read.y1 - padY );
        r.y2 = clampPixel( (double)sh->read.y2 + padY );
        if (type == eTypeLinear) {
            // the nearest pixels of the format
            r.x1 = (std::max)( sh->format.x1, (std::min)(r.x1, sh->format.x2 - 1) );
            r.x2 = (std::min)( sh->format.x2, (std::max)(r.x2, sh->format.x1 + 1) );
            r.y1 = (std::max)( sh->format.y1, (std::min)(r.y1, sh->format.y2 - 1) );
            r.y2 = (std::min)( sh->format.y2, (std::max)(r.y2, sh->format.y1 + 1) );
        }
    }
    if ( !Coords::rectIntersection(r, sh->src, &sh->srcRead) ) {
        sh->srcRead.x1 = sh->srcRead.y1 = sh->srcRead.x2 = sh->srcRead.y2 = 0;
    }

    return true;
}

void
DirBlurPlugin::changedParam(const InstanceChangedArgs & /*args*/,
                            const std::string &paramName)
{
    if ( (paramName == kParamType) || (paramName == kParamUseTarget) ) {
        updateEnabled();
    }
}

mDeclarePluginFactory(DirBlurPluginFactory, {ofxsThreadSuiteCheck();}, {});
mDeclarePluginFactory(DirBlurBarePluginFactory, {ofxsThreadSuiteCheck();}, {});

// both plug-ins (bare: DirBlurBareOFX)
static void
describeDirBlur(ImageEffectDescriptor &desc,
                bool bare)
{
    // basic labels
    desc.setLabel(bare ? kPluginBareName : kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(bare ? kPluginBareDescription : kPluginDescription);
    // the bare one, the inner step: the hosts that support the obsolete flag hide it
    desc.setIsObsolete(bare);

    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextFilter);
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

void
DirBlurPluginFactory::describe(ImageEffectDescriptor &desc)
{
    describeDirBlur(desc, false);
}

void
DirBlurBarePluginFactory::describe(ImageEffectDescriptor &desc)
{
    describeDirBlur(desc, true);
}

static void
defineXY(ImageEffectDescriptor &desc,
         PageParamDescriptor *page,
         const char* name,
         const char* label,
         const char* hint,
         double defaultX,
         double defaultY)
{
    Double2DParamDescriptor *param = desc.defineDouble2DParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDoubleType(eDoubleTypeXYAbsolute);
    param->setDefault(defaultX, defaultY);
    param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
    param->setIncrement(1.);
    if (page) {
        page->addChild(*param);
    }
}

// a range of values of a double param
struct DoubleRange
{
    double min, max;
};

// a double param with no hard maximum, and no hard minimum unless hardMin is given (the render clamps the values it
// cannot use), and a slider range
static void
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor *page,
             const char* name,
             const char* label,
             const char* hint,
             double defaultValue,
             const DoubleRange& displayRange,
             double hardMin = -DBL_MAX)
{
    DoubleParamDescriptor *param = desc.defineDoubleParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(defaultValue);
    param->setRange(hardMin, DBL_MAX);
    param->setDisplayRange(displayRange.min, displayRange.max);
    if (page) {
        page->addChild(*param);
    }
}

// an integer param with any value (the render clamps the values it cannot use), and a slider range
static void
defineInt(ImageEffectDescriptor &desc,
          PageParamDescriptor *page,
          const char* name,
          const char* label,
          const char* hint,
          int defaultValue,
          int displayMin,
          int displayMax)
{
    IntParamDescriptor *param = desc.defineIntParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(defaultValue);
    param->setRange(INT_MIN, INT_MAX);
    param->setDisplayRange(displayMin, displayMax);
    if (page) {
        page->addChild(*param);
    }
}

static void
describeInContextDirBlur(ImageEffectDescriptor &desc,
                         bool bare)
{
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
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
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamType);
        param->setLabel(kParamTypeLabel);
        param->setHint(kParamTypeHint);
        assert(param->getNOptions() == (int)eTypeZoom);
        param->appendOption(kParamTypeOptionZoom);
        assert(param->getNOptions() == (int)eTypeRadial);
        param->appendOption(kParamTypeOptionRadial);
        assert(param->getNOptions() == (int)eTypeLinear);
        param->appendOption(kParamTypeOptionLinear);
        param->setDefault( (int)eTypeZoom );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    ofxsProcessDescribeParams(desc, page, ProcessAlphaEnum::eProcessAlphaUnchecked);
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamHoldout);
        param->setLabel(kParamHoldoutLabel);
        param->setHint(kParamHoldoutHint);
        assert(param->getNOptions() == (int)eHoldoutNone);
        param->appendOption(kParamHoldoutOptionNone);
        assert(param->getNOptions() == (int)eHoldoutR);
        param->appendOption(kParamHoldoutOptionR);
        assert(param->getNOptions() == (int)eHoldoutG);
        param->appendOption(kParamHoldoutOptionG);
        assert(param->getNOptions() == (int)eHoldoutB);
        param->appendOption(kParamHoldoutOptionB);
        assert(param->getNOptions() == (int)eHoldoutA);
        param->appendOption(kParamHoldoutOptionA);
        param->setDefault( (int)eHoldoutNone );
        if (page) {
            page->addChild(*param);
        }
    }
    defineXY(desc, page, kParamCenter, kParamCenterLabel, kParamCenterHint, 320., 240.);
    defineDouble(desc, page, kParamLength, kParamLengthLabel, kParamLengthHint, 5., DoubleRange{0., 200.});
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamAngle);
        param->setLabel(kParamAngleLabel);
        param->setHint(kParamAngleHint);
        param->setDoubleType(eDoubleTypeAngle);
        param->setDefault(45.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 360.);
        if (page) {
            page->addChild(*param);
        }
    }
    defineXY(desc, page, kParamTarget, kParamTargetLabel, kParamTargetHint, 480., 240.);
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamUseTarget);
        param->setLabel(kParamUseTargetLabel);
        param->setHint(kParamUseTargetHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
    // at least 1, as the reference clamps it
    defineDouble(desc, page, kParamSamples, kParamSamplesLabel, kParamSamplesHint, 1., DoubleRange{1., 100.}, 1.);
    defineDouble(desc, page, kParamPixelAspect, kParamPixelAspectLabel, kParamPixelAspectHint, 1., DoubleRange{0., 2.});
    defineInt(desc, page, kParamQuality, kParamQualityLabel, bare ? kParamQualityBareHint : kParamQualityHint, 1, 1, 4);
    defineInt(desc, page, kParamPixelOffset, kParamPixelOffsetLabel, kParamPixelOffsetHint, 0, 0, 640);

    // Fringe is on the reference's DirBlur node; its inner step has no mask
    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/ !bare);
} // describeInContextDirBlur

void
DirBlurPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                        ContextEnum /*context*/)
{
    describeInContextDirBlur(desc, false);
}

void
DirBlurBarePluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                            ContextEnum /*context*/)
{
    describeInContextDirBlur(desc, true);
}

ImageEffect*
DirBlurPluginFactory::createInstance(OfxImageEffectHandle handle,
                                     ContextEnum /*context*/)
{
    return new DirBlurPlugin(handle, false);
}

ImageEffect*
DirBlurBarePluginFactory::createInstance(OfxImageEffectHandle handle,
                                         ContextEnum /*context*/)
{
    return new DirBlurPlugin(handle, true);
}

static DirBlurPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
static DirBlurBarePluginFactory pBare(kPluginBareIdentifier, kPluginBareVersionMajor, kPluginBareVersionMinor);
mRegisterPluginFactoryInstance(pBare)

OFXS_NAMESPACE_ANONYMOUS_EXIT
