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
 * OFX DirBlur2 plugin.
 */

#include <cfloat>
#include <cmath>
#include <algorithm>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>
#include <cstddef>
#include <cstdlib>

#include "ofxsImageEffect.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h" // ofxsMaskRoDExcludesRenderWindow
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

// compiled without fused multiply-adds, as on the macOS Clang build where tests/nuke checks the sample positions
// at ties (GCC and Clang: -ffp-contract=off in CMakeLists.txt)
#ifdef _MSC_VER
#pragma fp_contract (off)
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "DirBlur2OFX"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Blur the image along a direction (Linear), towards a centre (Zoom) or around a centre (Radial).\n" \
    "Each pixel of the output is the plain mean of point samples of the Source, each taken at the nearest pixel: " \
    "the samples start at the pixel and go one way only (against the direction for Linear, towards the centre " \
    "for Zoom, without going past it, counter-clockwise around the centre for Radial). DirBlurOFX instead " \
    "averages transformed copies of the whole image (translated, scaled or rotated), filtered, on both sides " \
    "of the pixel when Centered is checked.\n" \
    "Outside of the format, Linear reads the pixels of its edge; outside of the Source, it reads black, and so " \
    "do Zoom and Radial.\n" \
    "A negative Length blurs Zoom away from the centre and Radial clockwise; Linear blurs as with the positive " \
    "Length.\n" \
    "By default R, G and B are blurred. Linear gives the channels that are not blurred the value of the Source " \
    "on the left edge of the format, on the same row (clamped to the format); Zoom and Radial keep them."

#define kPluginIdentifier "net.sf.openfx.DirBlur2"
// history:
// 1.0 initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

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
    "left out, and the smear goes on towards the centre to replace them, and past it, but it stops on a row one " \
    "pixel or more past the centre: the samples that are not replaced count as black. With a negative Length, the " \
    "smear goes on away from the centre, but not more than Length rows above or below the pixel (Length rounded " \
    "down above it, up below it). A channel that the Source does not have holds nothing."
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
    "Its length is still Length. With Target on Center, there is no direction: every channel of the output " \
    "is the Source on the left edge of the format, on the same row (clamped to the format): the mean of as many " \
    "copies of it as Linear has samples, divided the same way, so close to that pixel."

#define kParamSamples "samples"
#define kParamSamplesLabel "Samples"
#define kParamSamplesHint "The number of samples per pixel of Length (per degree for Radial; far from the centre, " \
    "where one pixel of arc is less than a degree, Radial takes this many samples per pixel of arc). It may be " \
    "fractional (the samples are 1 / Samples apart); below 1, it is 1. A pixel takes at most 32768 samples: " \
    "above that, they are spread over the whole length or arc. Zoom has two exceptions: a negative Pixel Offset " \
    "adds up to 32768 more samples before the pixel (below -32768, the extra samples are cut, not spread), and " \
    "with a Holdout the walk that replaces the held samples goes on for at most 16777216 steps."

#define kParamPixelAspect "pixelAspect"
#define kParamPixelAspectLabel "Pixel Aspect"
#define kParamPixelAspectHint "The blur is done as if the pixels were this many times wider than high: lengths, " \
    "angles and the circles of Radial are computed with this width. It does not depend on the pixel aspect ratio " \
    "of the Source, which only places Center and Target. A negative value mirrors the blur horizontally; with " \
    "0, every sample that moves horizontally reads column 0 (x = 0)."

#define kParamQuality "quality"
#define kParamQualityLabel "Quality"
#define kParamQualityHint "The whole part of this value (at least 1) divides Length for Linear and Zoom, and the " \
    "coordinates of Center for Zoom and Radial (the centre moves towards the origin)."

#define kParamPixelOffset "pixelOffset"
#define kParamPixelOffsetLabel "Pixel Offset"
#define kParamPixelOffsetHint "Zoom: the first samples of each pixel, as many as the whole part of this value, count " \
    "as black (the pixels closer to the centre than one step are kept). A negative value adds as many samples " \
    "before the pixel, on the other side from the centre (towards it with a negative Length), except those on a " \
    "row past the row of the pixel; the mean is still divided by the number of samples without them, so the " \
    "result can be brighter than the Source. With a holdout, they count as samples: the smear then takes as " \
    "many more."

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

// the sizes of Pixel Aspect that the render uses, but 0
static const double kMinPixelAspect = 1e-6;
static const double kMaxPixelAspect = 1e6;

// the sine and cosine of a single-precision angle, both at once where the platform has a function for it (on
// macOS, its results differ from sinf() and cosf() by one unit in the last place for a few angles, and the
// samples where the nearest pixel is a tie follow them)
static inline void
sinCos(float a,
       float* s,
       float* c)
{
#if defined(__APPLE__)
    __sincosf(a, s, c);
#else
    *s = std::sin(a);
    *c = std::cos(a);
#endif
}

// a coordinate rounded to the nearest pixel (halves go to the even pixel, as rint() does), kept in the range of
// an int (a far-off sample is outside of the Source anyway); a coordinate that is not finite (Pixel Aspect 0,
// where a step in x is infinite) is pixel 0
static inline int
nearestPixel(double v)
{
    if ( !std::isfinite(v) ) {
        return 0;
    }

    return (int)(std::max)( -1e9, (std::min)(std::nearbyint(v), 1e9) );
}

// Linear, Zoom: the number of samples of a smear of 'length' pixels (of the image being rendered), with
// 'samples' samples per pixel, before it is clamped to [1, kMaxSamples]; the first sample is the pixel itself,
// and the samples are 1 / samples pixel apart. Linear: the samples whose distance, the sum of the steps of
// 1 / samples in single precision, is less than the length (a sum that is rounded down, as for 10 or 100
// samples, gives one more sample than length * samples when that is a whole number; at least one sample).
// Zoom: the whole number of steps of 1 / samples (a float) in the length: a step that is rounded up (1/3, 1/5)
// gives one sample less than length * samples when that is a whole number (11 for 4 and 3); 0 when the length
// is shorter than a step.
// Linear also gives what the sum of the samples is divided by: the end of the samples (the first sum of the steps
// that is not less than the length) divided by the step, in single precision, which gives the results of
// tests/nuke (a mean of ones is not always 1); 0 where there is no sample in the length, or where the count
// stops at kMaxSamples before the end of the length (capped: then the number of samples).
struct SampleCount
{
    double n = 0.;
    float divisor = 0.f;
    bool capped = false; // Linear: the count stopped at kMaxSamples before the length
};

static SampleCount
sampleCount(double length,
            float samples,
            bool zoom)
{
    SampleCount count;
    if (zoom) {
        count.n = std::floor( length / (double)(1.f / samples) );

        return count;
    }
    const float end = (float)(std::min)(length, (double)kMaxSamples);
    const float step = 1.f / samples;
    int n = 0;
    float t = 0.f;
    for (; (t < end) && (n < kMaxSamples); t += step) {
        ++n;
    }
    count.n = n;
    if (n > 0) {
        // (the length and the end in single precision, as the loop)
        count.capped = !( t >= (float)length );
        if (!count.capped) {
            count.divisor = t / step;
        }
    }

    return count;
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
    float step = 0.f;
};

// Radial: the samples of a pixel at the distance r (pixels) of the centre, for a smear of theta degrees with
// 'samples' samples per degree. Either the samples are 1 / samples degree apart (floor(theta * samples) + 1 of
// them), or, far from the centre, where one pixel of arc is less than a degree, they are one pixel of arc
// apart divided by samples: asin(1 / r) / samples, in single precision (as many as fit in theta, rounded up).
// Above kMaxSamples, the samples are spread over the whole arc, sparser.
static RadialSteps
radialSamples(double theta,
              float samples,
              float r)
{
    // the angle (radians) of one pixel of arc
    const double arc = (r > 1.f) ? std::asin(1. / r) : 0.;
    const bool fromArc = (r > 1.f) && (arc < kDegToRad);
    // (the angle and the division in single precision)
    const float arcStep = (float)arc / samples;
    const double nWanted = fromArc ? std::ceil(theta * kDegToRad / arcStep) : std::floor(theta * samples) + 1.;
    RadialSteps steps;

    steps.n = (int)(std::max)( 1., (std::min)(nWanted, (double)kMaxSamples) );
    if (nWanted > kMaxSamples) {
        steps.step = (float)(theta / steps.n * kDegToRad);
    } else {
        steps.step = fromArc ? arcStep : (float)(1. / samples * kDegToRad);
    }

    return steps;
}

// the whole part of Quality, at least 1
static double
qualityDivisor(double quality)
{
    return (std::max)( 1., std::floor(quality) );
}

// the settings shared by all pixels
struct DirBlur2Settings
{
    TypeEnum type = eTypeZoom;
    double zcx = 0., zcy = 0.; // Zoom, Radial: the centre (divided by Quality), in pixels of the image being rendered
    float cx = 0.f, cy = 0.f; // Zoom: the same, in single precision
    float dx = 0.f, dy = 1.f; // Linear: the step for one sample per pixel (y up; x divided by Pixel Aspect)
    bool noDirection = false; // Linear: Use Target with Target on Center
    bool leftEdge = false; // Linear with a length: the channels that are not processed are those of the left edge
    float pixelAspect = 1.f; // negative: mirrored horizontally
    float pixelAspectSize = 1.f; // its absolute value
    double theta = 0.; // Radial: the length, in degrees (positive)
    double turn = 1.; // Radial: 1 to turn counter-clockwise, -1 clockwise (a negative Length)
    int nLinear = 1; // Linear, Zoom: the number of samples
    float divisor = 0.f; // Linear: what the sum of the samples is divided by (0: their number)
    float spread = 0.f; // Linear, Zoom above kMaxSamples: the distance between two samples (0: 1 / samples)
    float length = 0.f; // Zoom: the length (divided by Quality, positive), in pixels of the image being rendered
    bool outward = false; // Zoom: away from the centre (a negative Length)
    int rowsBelow = 0, rowsAbove = 0; // Zoom away from the centre, with a holdout: the rows that it reads
    float samples = 1.f; // per pixel, or per degree
    int skip = 0; // Zoom: the number of first samples that count as black
    HoldoutEnum holdout = eHoldoutNone; // Zoom
};

class DirBlur2ProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    DirBlur2Settings _s;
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

public:
    DirBlur2ProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
    {
        _srcRod.x1 = _srcRod.y1 = _srcRod.x2 = _srcRod.y2 = 0;
        _format = _srcRod;
        _srcData = NULL;
        _srcBounds = _srcRod;
        _srcRowBytes = 0;
        _srcPixelBytes = 0;
        _srcRead = _srcRod;
        std::fill(_process, _process + 4, true);
    }

    void setSrcImg(const Image *v)
    {
        _srcImg = v;
        updateSrcRead();
    }

    void setMaskImg(const Image *v,
                    bool maskInvert) { _maskImg = v; _maskInvert = maskInvert; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const DirBlur2Settings& s,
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
        _srcData = NULL;
        _srcRead.x1 = _srcRead.y1 = _srcRead.x2 = _srcRead.y2 = 0;
        if ( !_srcImg || !_srcImg->getPixelData() || (_srcImg->getPixelBytes() == 0) ) {
            return;
        }
        _srcData = (const char*)_srcImg->getPixelData();
        _srcBounds = _srcImg->getBounds();
        _srcRowBytes = _srcImg->getRowBytes();
        _srcPixelBytes = _srcImg->getPixelBytes();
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
};

template <class PIX, int nComponents, int maxValue>
class DirBlur2Processor
    : public DirBlur2ProcessorBase
{
public:
    DirBlur2Processor(ImageEffect &instance)
        : DirBlur2ProcessorBase(instance)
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

    // the Source pixel nearest to (px, py) (halves go to the even pixel, as rint() does)
    const PIX* sourcePixel(double px,
                           double py) const
    {
        return sourcePixel( nearestPixel(px), nearestPixel(py) );
    }

    // Linear: the Source pixel on the left edge of the format, on row y (the value of the channels that are not
    // blurred, and of all of them without a direction)
    const PIX* leftEdgePixel(int y) const
    {
        return sourcePixel(_format.x1, y);
    }

    // the sums of the samples, one sample after the other: in single precision for float images (which gives the
    // results of tests/nuke also with many samples), in double precision for integer images (exact)
    typedef typename std::conditional<std::numeric_limits<PIX>::is_integer, double, float>::type Acc;

    static void add(const PIX* p,
                    Acc* acc)
    {
        if (p) {
            for (int c = 0; c < nComponents; ++c) {
                acc[c] += (Acc)p[c];
            }
        }
    }

    // Zoom: the samples go back towards the centre (away from it with a negative Length). With a holdout, the
    // samples on held pixels are left out and the walk goes on, until it has the number of samples or reaches a
    // row one pixel or more past the centre (vertically); away from the centre, until it has the number of samples
    // or leaves the rows rowsBelow below to rowsAbove above the pixel.
    int zoom(int x,
             int y,
             int holdout,
             Acc* acc) const
    {
        const float fx = (float)x;
        const float fy = (float)y;
        // the vector from the centre: the difference in double precision, then rounded
        const float vx = (float)( (double)x - _s.zcx );
        const float vy = (float)( (double)y - _s.zcy );
        const float vxs = vx * _s.pixelAspect;
        const float len = (float)std::sqrt( (double)vxs * vxs + (double)vy * vy );

        int n = _s.nLinear;
        // above kMaxSamples, the samples are spread over the whole length (0: 1 / samples apart)
        float spread = _s.spread;
        // towards the centre, not farther from it than the length: the samples stop before the centre (at the
        // length exactly, that is length * samples of them, even where nLinear is one less); closer to the
        // centre than one step (or at the centre), the pixel is kept
        if ( (!_s.outward && (len <= _s.length)) || (len == 0.f) ) {
            const float steps = len * _s.samples;
            n = (int)(std::min)( std::floor( (double)steps ), (double)kMaxSamples );
            if (n < 1) {
                add(sourcePixel(x, y), acc);

                return 1;
            }
            spread = ( (double)steps > kMaxSamples ) ? len / kMaxSamples : 0.f;
        }
        // the direction in x is computed from vxs (so that a negative Pixel Aspect mirrors it; Pixel Aspect 0
        // gives no finite x, that is column 0)
        const float ux = vxs / len;
        float dx = ux / _s.pixelAspectSize;
        float dy = vy / len;
        if (_s.outward) {
            dx = -dx;
            dy = -dy;
        }
        // A negative Pixel Offset adds as many samples before the pixel (k < 0, on the other side from the centre,
        // or towards it with a negative Length); they do not change the divisor, so the result may be brighter
        // than the Source. They are left out on a row past the row of the pixel, away from the centre; with a
        // negative Length, also past the row Length - 1 beyond the centre (or Length beyond the pixel, if that is
        // farther). The holdout does not stop the walk on them. With a holdout, these samples count towards the
        // number of samples (those on a row left out count, those on a held pixel do not), which is then n plus
        // their number.
        const bool countBefore = (holdout >= 0) && (_s.skip < 0);
        const int wanted = countBefore ? n - _s.skip : n;
        const float rowFar = _s.outward ? (std::max)(_s.cy + _s.length - 1.f, fy + _s.length) : 0.f;
        const float rowNear = _s.outward ? (std::min)(_s.cy - _s.length - 1.f, fy - _s.length) : 0.f;
        int taken = 0;
        for (int k = (std::min)(0, _s.skip); (k < 0 || taken < wanted) && k < kMaxWalk; ++k) {
            if ( (k >= 0) && (k < _s.skip) ) {
                ++taken; // black
                continue;
            }
            // (each product a statement of its own: not fused into a multiply-add)
            const float t = (spread > 0.f) ? k * spread : k / _s.samples;
            const float ox = t * dx;
            const float oy = t * dy;
            const float px = fx - ox;
            const float py = fy - oy;
            const float ry = std::nearbyint(py);
            if ( (holdout >= 0) && (k >= 0) ) {
                const float dRow = ry - _s.cy;
                if ( (dRow * vy < 0.f) && (std::fabs(dRow) >= 1.f) ) {
                    break; // past the centre
                }
                if ( _s.outward && ( (ry < (float)(y - _s.rowsBelow)) || ((float)(y + _s.rowsAbove) < ry) ) ) {
                    break; // too many rows away
                }
            }
            if (k < 0) {
                bool leftOut = (ry - fy) * vy > 0.f;
                if (_s.outward) {
                    leftOut = leftOut || ( (vy < 0.f) ? (ry > rowFar) : (ry < rowNear) );
                }
                if (leftOut) {
                    if (countBefore) {
                        ++taken;
                    }
                    continue;
                }
            }
            const PIX* p = sourcePixel( (double)px, (double)py );
            if ( (holdout >= 0) && p && (p[holdout] != 0) ) {
                continue;
            }
            if ( (k >= 0) || countBefore ) {
                ++taken;
            }
            add(p, acc);
        }

        return n;
    }

    // the sum of the samples of the pixel (x, y), and their number: a one-sided mean, that starts at the pixel.
    // The positions are computed in single precision.
    int smear(int x,
              int y,
              int holdout,
              Acc* acc) const
    {
        switch (_s.type) {
        case eTypeZoom:

            return zoom(x, y, holdout, acc);
        case eTypeRadial: {
            // the pixel, turned around the centre (counter-clockwise, y up, or clockwise), x times Pixel Aspect;
            // where x times Pixel Aspect is 0 (on the vertical line through the centre, or Pixel Aspect 0; but not
            // at the centre), the pixel is turned as if it were pi / 2 to the right of that line, x times Pixel
            // Aspect. With Pixel Aspect 0, a sample (but at the centre) has no finite x, that is column 0.
            // The pixel is turned in polar coordinates, in single precision, so that the samples where the nearest
            // pixel is a tie read the expected pixel: its angle is the arc tangent of vy / vxs (half a turn more on
            // the left of the centre, vx < 0: the distance is then negative), and a sample at the angle k step from it is
            // at the distance times its cosine and sine from the centre. Each operation is a statement of its own,
            // so that no two are fused (into a fused multiply-add).
            // the vector from the centre: the difference in double precision, then rounded
            const float vy = (float)( (double)y - _s.zcy );
            const float vx = (float)( (double)x - _s.zcx );
            const float vxp = vx * _s.pixelAspect;
            const float vxs = ( (vxp == 0.f) && ( (vy != 0.f) || (vx != 0.f) ) ) ? (float)(OFXS_PI / 2) : vxp;
            // the distance in double precision, then rounded
            const float r = (float)std::sqrt( (double)vxs * vxs + (double)vy * vy );
            const RadialSteps steps = radialSamples(_s.theta, _s.samples, r);
            float angle0 = 0.f;
            if (vxs != 0.f) {
                const float slope = vy / vxs;
                angle0 = std::atan(slope);
            } else if (vy != 0.f) {
                angle0 = (vy > 0.f) ? (float)(OFXS_PI / 2) : (float)(-OFXS_PI / 2);
            }
            const float rSigned = (vx < 0.f) ? -r : r;
            const float step = (_s.turn < 0.) ? -steps.step : steps.step;
            for (int k = 0; k < steps.n; ++k) {
                const float turn = (float)k * step;
                const float angle = angle0 + turn;
                float s, c;
                sinCos(angle, &s, &c);
                const float ox = rSigned * c;
                const float oy = rSigned * s;
                const float oxa = (r == 0.f) ? 0.f : ox / _s.pixelAspect; // the centre stays the centre
                // the position, in double precision
                const double px = _s.zcx + (double)oxa;
                const double py = _s.zcy + (double)oy;
                add(sourcePixel(px, py), acc);
            }

            return steps.n;
        }
        case eTypeLinear:
            break;
        }
        // (Linear is summed by rows: linearRow(), edgeRow())
        assert(false);

        return 1;
    }

    // Linear without a direction: the sum of its samples on row y, all of them the left edge of the format (as
    // many as with a direction, so that the sum is divided alike). False if the render was aborted.
    bool edgeRow(int y,
                 Acc* acc) const
    {
        std::fill(acc, acc + nComponents, Acc(0));
        const PIX* p = leftEdgePixel(y);
        if (!p) {
            return true;
        }
        for (int k = 0; k < _s.nLinear; ++k) {
            if ( ( (k & 4095) == 4095 ) && _effect.abort() ) {
                return false;
            }
            add(p, acc);
        }

        return true;
    }

    // Linear (with a direction): the sums of the samples of the pixels x1 <= x < x2 of row y, into rowAcc
    // (nComponents per pixel), sample k of every pixel, then sample k + 1. The distance of each sample is the sum
    // of the steps, in single precision (as their number); above kMaxSamples, k times the spread, so that the
    // samples are spread over the whole length. False if the render was aborted.
    bool linearRow(int y,
                   int x1,
                   int x2,
                   Acc* rowAcc) const
    {
        std::fill(rowAcc, rowAcc + (std::ptrdiff_t)(x2 - x1) * nComponents, Acc(0));
        const float fy = (float)y;
        const float step = 1.f / _s.samples;
        float t = 0.f;
        for (int k = 0; k < _s.nLinear; ++k, t += step) {
            if ( ( (k & 63) == 63 ) && _effect.abort() ) {
                return false;
            }
            // (above kMaxSamples, k * spread: a sum of the steps would drift past the length)
            const float tk = (_s.spread > 0.f) ? (float)k * _s.spread : t;
            const float ox = tk * _s.dx;
            const float oy = tk * _s.dy;
            const float py = fy - oy;
            // the row of the sample: in the format, then in the Source (or black)
            const int sy = (std::max)( _format.y1, (std::min)(nearestPixel( (double)py ), _format.y2 - 1) );
            if ( (sy < _srcRead.y1) || (_srcRead.y2 <= sy) ) {
                continue;
            }
            const char* row = _srcData + (std::ptrdiff_t)(sy - _srcBounds.y1) * _srcRowBytes;
            Acc* a = rowAcc;
            for (int x = x1; x < x2; ++x, a += nComponents) {
                const float px = (float)x - ox;
                const int sx = (std::max)( _format.x1, (std::min)(nearestPixel( (double)px ), _format.x2 - 1) );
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
        OfxRectI bounds = {0, 0, 0, 0};
        if (_srcImg) {
            bounds = _srcImg->getBounds();
        }
        const bool empty = !_srcImg || (bounds.x2 <= bounds.x1) || (bounds.y2 <= bounds.y1) ||
                           (_srcRod.x2 <= _srcRod.x1) || (_srcRod.y2 <= _srcRod.y1);
        const int holdout = holdoutComponent(_s.holdout);
        float tmpPix[nComponents];
        Acc pixAcc[nComponents];
        // Linear: the sums of a whole row, sample after sample (without a direction, one for the whole row), and
        // what they are divided by
        const bool byRow = !empty && (_s.type == eTypeLinear);
        const bool edgeOnly = byRow && _s.noDirection;
        std::vector<Acc> rowAcc( (byRow && !edgeOnly) ? (std::size_t)(procWindow.x2 - procWindow.x1) * nComponents : 0 );
        Acc edgeAcc[nComponents];
        const Acc rowDivisor = (_s.divisor > 0.f) ? (Acc)_s.divisor : (Acc)_s.nLinear;
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            if ( edgeOnly ? !edgeRow(y, edgeAcc) : ( byRow && !linearRow(y, procWindow.x1, procWindow.x2, rowAcc.data()) ) ) {
                break;
            }
            // Linear: the components that are not processed are those of the left edge of the format (then
            // masked and mixed with the Source, as the others)
            const PIX *edgePix = (!empty && _s.leftEdge) ? leftEdgePixel(y) : NULL;
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                const Acc* acc = pixAcc;
                Acc n;
                if (byRow) {
                    acc = edgeOnly ? edgeAcc : rowAcc.data() + (std::size_t)(x - procWindow.x1) * nComponents;
                    n = rowDivisor;
                } else {
                    // (many samples per pixel: abort within the row too)
                    if ( ( ( (x - procWindow.x1) & 15 ) == 15 ) && _effect.abort() ) {
                        return;
                    }
                    std::fill(pixAcc, pixAcc + nComponents, Acc(0));
                    n = (Acc)(empty ? 1 : smear(x, y, holdout, pixAcc));
                }
                for (int c = 0; c < nComponents; ++c) {
                    if ( _s.leftEdge && !_process[nComponents == 1 ? 3 : c] ) {
                        tmpPix[c] = edgePix ? (float)edgePix[c] : 0.f;
                    } else {
                        tmpPix[c] = (float)(acc[c] / n);
                    }
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
                // Zoom, Radial (and Linear of length 0): the components that are not processed are those of the
                // Source (alpha is the only one of an Alpha image)
                for (int c = 0; c < nComponents; ++c) {
                    if ( !_s.leftEdge && !_process[nComponents == 1 ? 3 : c] ) {
                        const bool in = _srcData && (_srcBounds.x1 <= x) && (x < _srcBounds.x2) &&
                                        (_srcBounds.y1 <= y) && (y < _srcBounds.y2);
                        const PIX *srcPix = in ? srcAddress(x, y) : NULL;
                        dstPix[c] = srcPix ? srcPix[c] : PIX();
                    }
                }
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class DirBlur2Plugin
    : public ImageEffect
{
public:

    /** @brief ctor */
    DirBlur2Plugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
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
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        _holdout = fetchChoiceParam(kParamHoldout);
        _center = fetchDouble2DParam(kParamCenter);
        _length = fetchDoubleParam(kParamLength);
        _angle = fetchDoubleParam(kParamAngle);
        _target = fetchDouble2DParam(kParamTarget);
        _useTarget = fetchBooleanParam(kParamUseTarget);
        _samples = fetchDoubleParam(kParamSamples);
        _pixelAspect = fetchDoubleParam(kParamPixelAspect);
        _quality = fetchDoubleParam(kParamQuality);
        _pixelOffset = fetchDoubleParam(kParamPixelOffset);
        assert(_type && _holdout && _center && _length && _angle && _target && _useTarget && _samples &&
               _pixelAspect && _quality && _pixelOffset);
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
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(DirBlur2ProcessorBase &, const RenderArguments &args);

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
    // Target with Target on Center). For the region of definition (forRoD), the direction of Angle is computed
    // from Angle - 270 degrees, and the length along each axis in single precision, which sets its borders at the
    // multiples of 90 degrees and where the length along an axis is a whole number.
    bool linearDirection(double time,
                         double par,
                         double* dx,
                         double* dy,
                         bool forRoD = false) const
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
        } else if (forRoD) {
            const double a = (_angle->getValueAtTime(time) - 270.) * kDegToRad;
            *dx = -std::cos(a); // the sine of Angle
            *dy = std::sin(a); // its cosine
        } else {
            const double a = _angle->getValueAtTime(time) * kDegToRad;
            *dx = std::sin(a); // 0: up, 90: right
            *dy = std::cos(a);
        }

        return true;
    }

    // Linear: whether some output channels are those of the left edge of the format: without a direction, or
    // when a component of the output is not processed
    bool linearReadsLeftEdge(double time,
                             double par) const
    {
        double dx, dy;
        if ( !linearDirection(time, par, &dx, &dy) ) {
            return true;
        }
        const bool p[4] = {_processR->getValueAtTime(time), _processG->getValueAtTime(time),
                           _processB->getValueAtTime(time), _processA->getValueAtTime(time)};
        switch ( _dstClip->getPixelComponents() ) {
        case ePixelComponentAlpha:

            return !p[3];
        case ePixelComponentRGB:

            return !p[0] || !p[1] || !p[2];
        default:

            return !p[0] || !p[1] || !p[2] || !p[3];
        }
    }

    // the Pixel Aspect param, at least kMinPixelAspect and at most kMaxPixelAspect in size (NaN gives
    // kMinPixelAspect); 0 stays 0 (the samples that move in x read column 0)
    double pixelAspect(double time) const
    {
        const double pa = _pixelAspect->getValueAtTime(time);
        if (pa == 0.) {
            return 0.;
        }
        const double size = (std::min)( (std::max)(std::fabs(pa), kMinPixelAspect), kMaxPixelAspect );

        return (pa < 0.) ? -size : size;
    }

    // the size of Length (a negative Length blurs the other way), 0 if it is not finite
    double absLength(double time) const
    {
        const double length = std::fabs( _length->getValueAtTime(time) );

        return std::isfinite(length) ? length : 0.;
    }

    // the Samples param, at least 1
    float samples(double time) const
    {
        return (float)(std::max)( 1., _samples->getValueAtTime(time) );
    }

    // Zoom: the number of first samples that count as black (negative: the number of samples added before the
    // pixel), at the render scale: the whole part of Pixel Offset (rounded towards 0)
    int pixelOffsetSamples(double time,
                           double renderScale) const
    {
        const double offset = std::trunc( _pixelOffset->getValueAtTime(time) );
        const double skip = std::floor(offset * renderScale + 0.5);

        // (NaN gives 0)
        return (int)(std::max)( (double)-kMaxSamples, (std::min)( (double)kMaxSamples, (skip == skip) ? skip : 0. ) );
    }

    // Linear: whether the output is mixed with the Source under it (Mix below 1, or a mask)
    bool mixesSource(double time) const
    {
        return ( _mix->getValueAtTime(time) < 1. ) ||
               ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    }

    // Linear, Zoom: how far a sample may be from its pixel, in pixels of the image being rendered, plus one
    static double reach(double length,
                        double renderScale)
    {
        return std::ceil(length * renderScale) + 1.;
    }

    // Linear, Zoom: the reach of the samples, in canonical coordinates (*padX, *padY): Length, and for Zoom the
    // samples that a negative Pixel Offset adds (|Pixel Offset| / Samples pixels); with Pixel Aspect below 1 in
    // size, a step of the samples is up to 1 / |Pixel Aspect| pixels wide (Pixel Aspect 0: column 0, so the
    // whole width)
    void linearPad(double time,
                   const OfxPointD& renderScale,
                   double par,
                   double* padX,
                   double* padY) const
    {
        double length = absLength(time);
        if ( (TypeEnum)_type->getValueAtTime(time) == eTypeZoom ) {
            const double offset = std::trunc( _pixelOffset->getValueAtTime(time) );
            if (offset < 0.) {
                length = (std::max)( length, (std::min)(-offset, (double)kMaxSamples) / samples(time) );
            }
        }
        const double pa = std::fabs( pixelAspect(time) );

        *padX = (pa == 0.) ? DBL_MAX : reach( length * (std::max)(1., 1. / pa), renderScale.x ) / renderScale.x * par;
        *padY = reach(length, renderScale.y) / renderScale.y;
    }

private:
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
    DoubleParam *_quality;
    DoubleParam *_pixelOffset;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
};

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

/* set up and run a processor */
void
DirBlur2Plugin::setupAndProcess(DirBlur2ProcessorBase &processor,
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
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time) );
    }

    // lengths are in pixels of the full image: the horizontal render scale is used, and the pixel aspect ratio
    // of the Source only places the centre and the target (the smear is done on the pixels, with Pixel Aspect)
    const double par = Coords::parOrOne( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : 1. );
    DirBlur2Settings s;
    const double length = absLength(time);
    const bool negative = _length->getValueAtTime(time) < 0.;
    const double q = qualityDivisor( _quality->getValueAtTime(time) );
    const double pa = pixelAspect(time);
    const OfxPointD center = _center->getValueAtTime(time);
    const double cx = center.x * args.renderScale.x / par; // pixel (x, y) is sampled at (x, y)
    const double cy = center.y * args.renderScale.y;
    s.type = (TypeEnum)_type->getValueAtTime(time);
    s.samples = samples(time);
    s.pixelAspect = (float)pa;
    s.pixelAspectSize = (float)std::fabs(pa);
    // Linear, Zoom: the length in pixels of the image being rendered, and the number of samples
    const double lengthPixels = length * args.renderScale.x / q;
    const SampleCount count = sampleCount(lengthPixels, s.samples, s.type == eTypeZoom);
    s.nLinear = clampSamples(count.n);
    s.length = (float)lengthPixels;
    // above kMaxSamples: Linear, where its count stops there; Zoom, where length times samples is more
    if ( (s.type == eTypeLinear) ? count.capped :
         ( (s.type == eTypeZoom) && (lengthPixels * s.samples > kMaxSamples) ) ) {
        s.spread = (float)(lengthPixels / kMaxSamples);
    }
    if (s.type == eTypeLinear) {
        double dx, dy;
        s.leftEdge = length > 0.;
        s.divisor = count.divisor;
        s.noDirection = !linearDirection(time, par, &dx, &dy) && s.leftEdge;
        s.dx = (float)(dx / pa);
        s.dy = (float)dy;
    } else {
        s.zcx = cx / q;
        s.zcy = cy / q;
        s.cx = (float)s.zcx;
        s.cy = (float)s.zcy;
    }
    if (s.type == eTypeZoom) {
        s.outward = negative;
        s.rowsBelow = (int)(std::min)( 1e9, std::ceil(lengthPixels) );
        s.rowsAbove = (int)(std::min)( 1e9, std::floor(lengthPixels) );
        // shorter than one step: the pixel itself, whatever Pixel Offset and Holdout are
        if (count.n >= 1.) {
            s.skip = pixelOffsetSamples(time, args.renderScale.x);
            s.holdout = (HoldoutEnum)_holdout->getValueAtTime(time);
        }
    }
    s.theta = length; // an angle does not depend on the render scale
    s.turn = negative ? -1. : 1.;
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

    processor.process();
} // DirBlur2Plugin::setupAndProcess

// the internal render function
template <int nComponents>
void
DirBlur2Plugin::renderInternal(const RenderArguments &args,
                               BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        DirBlur2Processor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        DirBlur2Processor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        DirBlur2Processor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
DirBlur2Plugin::render(const RenderArguments &args)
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
DirBlur2Plugin::isIdentity(const IsIdentityArguments &args,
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
    // Linear: the channels that are not processed are those of the left edge of the format
    const bool leftEdge = (type == eTypeLinear) &&
                          linearReadsLeftEdge( time, Coords::parOrOne( _srcClip->getPixelAspectRatio() ) );
    // Linear, Zoom: a single sample is the pixel itself, unless Zoom leaves it out (Zoom shorter than one step
    // keeps it)
    const double count = sampleCount(length * args.renderScale.x / qualityDivisor( _quality->getValueAtTime(time) ),
                                     samples(time), type == eTypeZoom).n;
    const bool zoomLeavesOut = (type == eTypeZoom) && (count >= 1.) &&
                               ( ( (HoldoutEnum)_holdout->getValueAtTime(time) != eHoldoutNone ) ||
                                 (pixelOffsetSamples(time, args.renderScale.x) != 0) );
    const bool single = (type != eTypeRadial) && !zoomLeavesOut && !leftEdge && (count <= 1.);

    if ( ( !processed && !leftEdge ) || (length == 0.) || single || (_mix->getValueAtTime(time) == 0.) ) {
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
// and the left edge of the format may be read; Zoom: at most Length pixels away; Radial, and Zoom with a holdout:
// anywhere in the Source
void
DirBlur2Plugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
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
    if ( (type != eTypeRadial) && !holdout ) {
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
            // of it), and its left edge
            const OfxRectD format = Coords::clipFormatCanonical(_srcClip, *this);
            const double px = par / args.renderScale.x;
            const double py = 1. / args.renderScale.y;
            roi.x1 = (std::max)( format.x1, (std::min)(roi.x1, format.x2 - px) );
            roi.x2 = (std::min)( format.x2, (std::max)(roi.x2, format.x1 + px) );
            roi.y1 = (std::max)( format.y1, (std::min)(roi.y1, format.y2 - py) );
            roi.y2 = (std::min)( format.y2, (std::max)(roi.y2, format.y1 + py) );
            if ( linearReadsLeftEdge(time, par) ) {
                roi.x1 = format.x1;
            }
            // and the Source under the output, which is mixed with the blur (Mix below 1, or a mask)
            if ( mixesSource(time) ) {
                Coords::rectBoundingBox(roi, args.regionOfInterest, &roi);
            }
        }
        if ( !Coords::rectIntersection(roi, srcRod, &roi) ) {
            return; // nothing of the Source is read
        }
    }
    rois.setRegionOfInterest(*_srcClip, roi);
}

// The region of the Source, grown (in pixels of the full-size image, with Quality dividing Length and the centre):
// Linear by the length of the blur along each axis, rounded up; Zoom by the whole part f of the length, one pixel
// less towards the bottom left and one more towards the top right, and to the centre (f plus one pixel around it,
// and one more above); Zoom with a negative Length, from the Source and the centre, by the length plus f, rounded
// outwards, one pixel less towards the bottom left and one more towards the top right; Radial to the box of the circle
// around the centre through the farthest corner of the Source, plus one pixel. Length 0: the region of the
// Source. A negative Length grows Linear and Radial as the positive one.
bool
DirBlur2Plugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                      OfxRectD &rod)
{
    const double time = args.time;

    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    const double length = absLength(time);
    if ( Coords::rectIsEmpty(srcRod) || Coords::rectIsInfinite(srcRod) || (length == 0.) ) {
        return false; // the region of the Source
    }
    const double par = Coords::parOrOne( _srcClip->getPixelAspectRatio() );
    const double q = qualityDivisor( _quality->getValueAtTime(time) );
    const double lq = length / q;
    // in pixels of the full-size image
    const OfxRectD src = {srcRod.x1 / par, srcRod.y1, srcRod.x2 / par, srcRod.y2};
    const OfxPointD center = _center->getValueAtTime(time);
    const OfxPointD c = {center.x / par / q, center.y / q};
    OfxRectD r = src;
    switch ( (TypeEnum)_type->getValueAtTime(time) ) {
    case eTypeLinear: {
        double dx, dy;
        if ( linearDirection(time, par, &dx, &dy, /*forRoD=*/true) ) {
            const double padX = std::ceil( std::fabs( (double)( (float)lq * (float)dx ) ) );
            const double padY = std::ceil( std::fabs( (double)( (float)lq * (float)dy ) ) );
            r.x1 -= padX;
            r.x2 += padX;
            r.y1 -= padY;
            r.y2 += padY;
        }
        break;
    }
    case eTypeZoom: {
        const double f = std::floor(lq);
        if (_length->getValueAtTime(time) < 0.) {
            r.x1 = (std::min)( src.x1, std::ceil( (std::min)(src.x1, c.x) - lq ) + 1. - f );
            r.y1 = (std::min)( src.y1, std::ceil( (std::min)(src.y1, c.y) - lq ) + 1. - f );
            r.x2 = std::floor( (std::max)(src.x2, c.x) + lq ) + f + 1.;
            r.y2 = std::floor( (std::max)(src.y2, c.y) + lq ) + f + 1.;
            break;
        }
        r.x1 = (std::min)( src.x1, (std::min)( src.x1, std::trunc(c.x) ) - f + 1. );
        r.y1 = (std::min)( src.y1, (std::min)( src.y1, std::trunc(c.y) ) - f + 1. );
        r.x2 = (std::max)( src.x2, (std::max)( src.x2 + f + 1., std::floor(c.x + 0.5) + f + 1. ) );
        r.y2 = (std::max)( src.y2, (std::max)( src.y2 + f + 1., std::floor(c.y + 0.5) + f + 2. ) );
        break;
    }
    case eTypeRadial: {
        double radius = 0.;
        for (int j = 0; j < 4; ++j) {
            const double vx = ( (j & 1) ? src.x2 : src.x1 ) - c.x;
            const double vy = ( (j >> 1) ? src.y2 : src.y1 ) - c.y;
            radius = (std::max)( radius, std::sqrt(vx * vx + vy * vy) );
        }
        r.x1 = (std::min)(src.x1, std::ceil(c.x - radius) - 1.);
        r.y1 = (std::min)(src.y1, std::ceil(c.y - radius) - 1.);
        r.x2 = (std::max)(src.x2, std::floor(c.x + radius) + 1.);
        r.y2 = (std::max)(src.y2, std::floor(c.y + radius) + 1.);
        break;
    }
    }
    rod.x1 = r.x1 * par;
    rod.y1 = r.y1;
    rod.x2 = r.x2 * par;
    rod.y2 = r.y2;

    return true;
}

void
DirBlur2Plugin::changedParam(const InstanceChangedArgs & /*args*/,
                             const std::string &paramName)
{
    if ( (paramName == kParamType) || (paramName == kParamUseTarget) ) {
        updateEnabled();
    }
}

mDeclarePluginFactory(DirBlur2PluginFactory, {ofxsThreadSuiteCheck();}, {});
void
DirBlur2PluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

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

// a double param with any value (the render clamps the values it cannot use), and a slider range
static void
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor *page,
             const char* name,
             const char* label,
             const char* hint,
             double defaultValue,
             const DoubleRange& displayRange)
{
    DoubleParamDescriptor *param = desc.defineDoubleParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(defaultValue);
    param->setRange(-DBL_MAX, DBL_MAX);
    param->setDisplayRange(displayRange.min, displayRange.max);
    if (page) {
        page->addChild(*param);
    }
}

void
DirBlur2PluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum /*context*/)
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
    {
        const char* const names[4] = {kParamProcessR, kParamProcessG, kParamProcessB, kParamProcessA};
        const char* const labels[4] = {kParamProcessRLabel, kParamProcessGLabel, kParamProcessBLabel, kParamProcessALabel};
        const char* const hints[4] = {kParamProcessRHint, kParamProcessGHint, kParamProcessBHint, kParamProcessAHint};
        for (int i = 0; i < 4; ++i) {
            BooleanParamDescriptor* param = desc.defineBooleanParam(names[i]);
            param->setLabel(labels[i]);
            param->setHint(hints[i]);
            param->setDefault(i < 3); // R, G and B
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
    defineDouble(desc, page, kParamSamples, kParamSamplesLabel, kParamSamplesHint, 1., DoubleRange{1., 100.});
    defineDouble(desc, page, kParamPixelAspect, kParamPixelAspectLabel, kParamPixelAspectHint, 1., DoubleRange{0., 2.});
    defineDouble(desc, page, kParamQuality, kParamQualityLabel, kParamQualityHint, 1., DoubleRange{1., 4.});
    defineDouble(desc, page, kParamPixelOffset, kParamPixelOffsetLabel, kParamPixelOffsetHint, 0., DoubleRange{0., 640.});

    ofxsMaskMixDescribeParams(desc, page);
} // DirBlur2PluginFactory::describeInContext

ImageEffect*
DirBlur2PluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new DirBlur2Plugin(handle);
}

static DirBlur2PluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
