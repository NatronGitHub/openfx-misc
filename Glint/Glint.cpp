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
 * OFX Glint plugin: star-shaped rays from the bright parts of an image.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsMultiThread.h"
#include "ofxsCoords.h"
#include "ofxsFilter.h"
#include "ofxsMacros.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

// GLINT_NK_COMPAT (off by default; no build option or parameter defines it: set it by hand on the compiler's command
// line, -DGLINT_NK_COMPAT): the lengths are in pixels along x, as the reference host's, instead of canonical
// coordinates. The rays then keep their direction and grow by the pixel aspect ratio: the same rays at a pixel aspect
// ratio of 1, and longer ones by that ratio otherwise. tests/nuke runs the Glint cases in that mode with
// GLINT_NK_COMPAT=1 in the environment (cases/Glint.py).
#ifdef GLINT_NK_COMPAT
#define kPluginDescriptionLengths "The lengths are in pixels along x (at full resolution)."
#define kParamLengthUnits "in pixels along x"
#else
#define kPluginDescriptionLengths \
    "The lengths are in canonical coordinates (pixels at full resolution, times the pixel aspect ratio along x)."
#define kParamLengthUnits "in canonical coordinates"
#endif

#define kPluginName "GlintOFX"
#define kPluginGrouping "Draw"
#define kPluginDescription \
    "Star-shaped rays from the bright parts of an image.\n" \
    "The glint sources are the pixels brighter than Tolerance (the Rec. 709 luminance for R, G and B, the value " \
    "itself for A), raised to the power 1/Gamma (the others are black), and optionally multiplied by the W channel. " \
    "Each of the No. of Rays rays smears the sources along its direction, over its length, in Steps passes that " \
    "each keep the brightest of the image and of its copy moved by half the previous distance: the colors go " \
    "geometrically from From Color at the source towards To Color at the tip. The rays are combined by their " \
    "maximum (Max) or their sum, then with the input (the brightest of the two, or their sum), unless Effect Only " \
    "is checked.\n" \
    kPluginDescriptionLengths
#define kPluginIdentifier "net.sf.openfx.Glint"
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

#define kParamRepeat "repeat"
#define kParamRepeatLabel "No. of Rays"
#define kParamRepeatHint "The number of rays, evenly spaced around each source pixel, at most 10000. With 0 rays, " \
    "there is no glint (the output is the input)."
#define kRepeatMax 10000 // (beyond any reasonable count: a huge one would only fail to allocate)

#define kParamLength "length"
#define kParamLengthLabel "Length"
#define kParamLengthHint "The length of the rays, " kParamLengthUnits ". A negative length points the rays the other way."

#define kParamAspect "aspect"
#define kParamAspectLabel "Aspect Ratio"
#define kParamAspectHint "The rays are stretched by this factor along x, and shrunk by it along y."

#define kParamOddLength "oddLength"
#define kParamOddLengthLabel "Odd Ray Length"
#define kParamOddLengthHint "The length of every other ray (the second, the fourth...), relative to Length. A negative " \
    "value points those rays the other way."

#define kParamRotation "rotation"
#define kParamRotationLabel "Rotation"
#define kParamRotationHint "The rotation of the rays, in degrees, clockwise. At 0, the first ray points up."

#define kParamFromColor "fromColor"
#define kParamFromColorLabel "From Color"
#define kParamFromColorHint "The color of the rays at the source pixel."

#define kParamToColor "toColor"
#define kParamToColorLabel "To Color"
#define kParamToColorHint "The color that the rays go towards at their tip, geometrically from From Color (each " \
    "color is at least 0.001)."

#define kParamSteps "steps"
#define kParamStepsLabel "Steps"
#define kParamStepsHint "The number of passes that draw each ray: 2^Steps copies of the sources are merged along it."

#define kParamMax "max"
#define kParamMaxLabel "Max"
#define kParamMaxHint "Output the brightest of the rays and of the input, rather than adding the rays up and to the input. " \
    "The rays are 0 away from the sources, so negative input values become 0 (with at least one ray)."

#define kParamEffectOnly "effectOnly"
#define kParamEffectOnlyLabel "Effect Only"
#define kParamEffectOnlyHint "Output the rays only, without the input."

#define kParamWChannel "wChannel"
#define kParamWChannelLabel "W"
#define kParamWChannelHint "The input channel that multiplies the glint sources of the other channels (a channel " \
    "that the image lacks is 1). The W channel itself is glinted from its own values, without the Tolerance and the " \
    "Gamma."
#define kParamWChannelOptionNone "None", "No W channel.", "none"
#define kParamWChannelOptionR "R", "The red channel.", "r"
#define kParamWChannelOptionG "G", "The green channel.", "g"
#define kParamWChannelOptionB "B", "The blue channel.", "b"
#define kParamWChannelOptionA "A", "The alpha channel.", "a"
enum class WChannelEnum
{
    eWChannelNone = 0,
    eWChannelR,
    eWChannelG,
    eWChannelB,
    eWChannelA,
};

#define kParamTolerance "tolerance"
#define kParamToleranceLabel "Tolerance"
#define kParamToleranceHint "The glint sources are the pixels brighter than this: their Rec. 709 luminance for R, G " \
    "and B, their alpha for A."

#define kParamGamma "gamma"
#define kParamGammaLabel "Gamma"
#define kParamGammaHint "The glint sources are raised to the power 1/Gamma (negative values are 0). A Gamma of 0 " \
    "gives no glint."

// beyond 30 passes, the distances are below 1e-9 of the length: each pass is then an identity, up to rounding
#define kStepsMax 30

// the reach of the Cubic filter of the passes (its radius, 1 pixel), with room
#define kPassMargin 2

// The color of the rays at the fraction t of their length, for one component: geometric from From Color towards
// To Color, each at least 0.001 (as GodRays's colors with a Gamma of 1)
inline double
glintColor(double fromColor,
           double toColor,
           double t)
{
    const double floorColor = 0.001;
    // (written so that a NaN color gives the floor)
    const double col1 = (fromColor > floorColor) ? fromColor : floorColor;
    const double col2 = (toColor > floorColor) ? toColor : floorColor;
    if ( (col1 == col2) || (t == 0.) ) {
        return col1;
    }

    return col1 * std::pow(col2 / col1, t);
}

// An image of the passes, over the rectangle r, in floats
template <int nComponents>
struct GlintBuffer
{
    OfxRectI r = {0, 0, 0, 0};
    std::vector<float> px;

    void allocate(const OfxRectI& rect)
    {
        r = rect;
        const std::size_t w = (std::size_t)(std::max)(0, r.x2 - r.x1);
        const std::size_t h = (std::size_t)(std::max)(0, r.y2 - r.y1);
        px.assign(w * h * nComponents, 0.f);
    }

    float* at(int x,
              int y)
    {
        return &px[( (std::size_t)(y - r.y1) * (std::size_t)(r.x2 - r.x1) + (std::size_t)(x - r.x1) ) * nComponents];
    }

    const float* at(int x,
                    int y) const
    {
        return &px[( (std::size_t)(y - r.y1) * (std::size_t)(r.x2 - r.x1) + (std::size_t)(x - r.x1) ) * nComponents];
    }
};

inline bool
glintRectContains(const OfxRectI& r,
                  int x,
                  int y)
{
    return (r.x1 <= x) && (x < r.x2) && (r.y1 <= y) && (y < r.y2);
}

inline OfxRectI
glintIntersect(const OfxRectI& a,
               const OfxRectI& b)
{
    OfxRectI r = {0, 0, 0, 0};
    if ( !Coords::rectIntersection(a, b, &r) ) {
        return OfxRectI{0, 0, 0, 0};
    }

    return r;
}

// Runs f(y1, y2) on the rows [y1, y2) of [rowBegin, rowEnd), split over the host's threads
template <class F>
class GlintRows
    : public MultiThread::Processor
{
public:
    GlintRows(int rowBegin,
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

template <class F>
void
glintForRows(int rowBegin,
             int rowEnd,
             const F& f)
{
    if (rowBegin >= rowEnd) {
        return;
    }
    GlintRows<F> rows(rowBegin, rowEnd, f);
    rows.multiThread( (unsigned int)(std::min)(rowEnd - rowBegin, (int)MultiThread::getNumCPUs()) );
}

// The plan of one ray for a render window: the translations of its passes (in pixels, from half the ray to
// 1/2^Steps of it), the bounding box of each of its images 0 to Steps (black outside), the box of the moved copy of
// each pass, and the region of each image to compute (what the next pass reads for the window, within its box)
struct GlintRayPlan
{
    bool ok = false; // false if the ray is not representable (an Aspect Ratio of 0, or a vector not finite)
    std::vector<OfxPointD> t; // the translation of each pass
    std::vector<OfxRectI> boxes; // the boxes of the images 0 to steps
    std::vector<OfxRectI> tboxes; // the boxes of the moved copies of the passes
    std::vector<OfxRectI> regions; // the regions of the images 0 to steps to compute
};

// The boxes of the ray of vector (dx, dy) pixels in steps passes, from box0 (the source's): each image's box is
// the union of the previous one and of its copy moved by the pass's translation, rounded out to pixels. False if
// a box leaves the int range.
inline bool
glintPlanBoxes(const OfxRectI& box0,
               double dx,
               double dy,
               int steps,
               GlintRayPlan* plan)
{
    plan->ok = false;
    plan->t.assign( steps, OfxPointD() );
    plan->boxes.assign( steps + 1, OfxRectI{0, 0, 0, 0} );
    plan->tboxes.assign( steps, OfxRectI{0, 0, 0, 0} );
    plan->regions.assign( steps + 1, OfxRectI{0, 0, 0, 0} );
    plan->boxes[0] = box0;
    const double lim = (double)(INT_MAX / 4);
    for (int i = 0; i < steps; ++i) {
        const double a = std::ldexp(1., -(i + 1));
        plan->t[i].x = a * dx;
        plan->t[i].y = a * dy;
        if ( !( std::abs(plan->t[i].x) < lim ) || !( std::abs(plan->t[i].y) < lim ) ) {
            return false;
        }
        const OfxRectI& b = plan->boxes[i];
        if ( Coords::rectIsEmpty(b) ) {
            plan->boxes[i + 1] = b;
            continue;
        }
        const double x1 = std::floor(b.x1 + plan->t[i].x), y1 = std::floor(b.y1 + plan->t[i].y);
        const double x2 = std::ceil(b.x2 + plan->t[i].x), y2 = std::ceil(b.y2 + plan->t[i].y);
        if ( !(std::abs(x1) < lim) || !(std::abs(y1) < lim) || !(std::abs(x2) < lim) || !(std::abs(y2) < lim) ) {
            return false;
        }
        const OfxRectI tb = { (int)x1, (int)y1, (int)x2, (int)y2 };
        plan->tboxes[i] = tb;
        Coords::rectBoundingBox(b, tb, &plan->boxes[i + 1]);
    }
    plan->ok = true;

    return true;
}

// The regions of the ray's images to compute for the render window, backwards from it: the pixels of the next image
// that are in its box, and the pixels that its pass reads there (moved back by its translation, plus the reach of
// the filter), within the box of each image (black outside)
inline void
glintPlanRegions(const OfxRectI& window,
                 GlintRayPlan* plan)
{
    const int steps = (int)plan->t.size();
    plan->regions[steps] = glintIntersect(window, plan->boxes[steps]);
    for (int i = steps - 1; i >= 0; --i) {
        const OfxRectI& next = plan->regions[i + 1];
        OfxRectI need = next;
        if ( !Coords::rectIsEmpty(next) ) {
            const OfxRectI read = { (int)std::floor(next.x1 - plan->t[i].x) - kPassMargin,
                                    (int)std::floor(next.y1 - plan->t[i].y) - kPassMargin,
                                    (int)std::ceil(next.x2 - plan->t[i].x) + kPassMargin,
                                    (int)std::ceil(next.y2 - plan->t[i].y) + kPassMargin };
            Coords::rectBoundingBox(need, read, &need);
        }
        plan->regions[i] = glintIntersect(need, plan->boxes[i]);
    }
}

// The parameters of a render, read once at its time
struct GlintParams
{
    int repeat = 2;
    double length = 50.;
    double aspect = 1.;
    double oddLength = 1.;
    double rotation = 0.;
    double fromColor[4] = {1., 1., 1., 1.};
    double toColor[4] = {0., 0., 0., 0.};
    int steps = 5;
    bool max = true;
    bool effectOnly = false;
    WChannelEnum wChannel = WChannelEnum::eWChannelNone;
    double tolerance = 0.5;
    double gamma = 1.;
    double mix = 1.;
    bool doMasking = false;
    bool maskInvert = false;
    bool maskFringe = false;
};

// The vector of ray i, in canonical coordinates: Length (times Odd Ray Length for the odd rays) along the angle
// 90 - Rotation - i 360 / No. of Rays degrees (clockwise from up), stretched by the aspect ratio along x and shrunk
// by it along y
inline OfxPointD
glintRayVector(const GlintParams& p,
               int i)
{
    const double l = (i % 2 == 1) ? p.length * p.oddLength : p.length;
    const double theta = (90. - p.rotation - i * 360. / p.repeat) * OFXS_PI / 180.;
    OfxPointD v;
    v.x = l * std::cos(theta) * p.aspect;
    v.y = l * std::sin(theta) / p.aspect;

    return v;
}

// The part of the source box box0 that the rays can carry into window: box0 within the window grown by the reach of
// the rays at the scale (sx, sy) from canonical coordinates to pixels (the longest ray along x and along y, and the
// margins of the passes). The sources farther away cannot reach the window, so the render is the same, and an
// infinite source box plans finite boxes.
inline OfxRectI
glintReachableBox(const GlintParams& p,
                  double sx,
                  double sy,
                  const OfxRectI& box0,
                  const OfxRectI& window)
{
    const double l = (std::max)( std::abs(p.length), (p.repeat > 1) ? std::abs(p.length * p.oddLength) : 0. );
    const double a = std::abs(p.aspect);
    const double margin = (p.steps + 1.) * kPassMargin + 1.;
    const double gx = std::ceil(l * a * std::abs(sx) + margin), gy = std::ceil(l / a * std::abs(sy) + margin);
    const double lim = (double)(INT_MAX / 4);
    if ( !(gx < lim) || !(gy < lim) ) {
        return box0; // (a ray too long for the int range: the source box as it is)
    }
    auto bound = [lim](double v) {
        return (int)(std::max)( -lim, (std::min)(v, lim) );
    };
    const OfxRectI grown = { bound(window.x1 - gx), bound(window.y1 - gy), bound(window.x2 + gx), bound(window.y2 + gy) };
    OfxRectI r;
    if ( !Coords::rectIntersection(box0, grown, &r) ) {
        return OfxRectI{0, 0, 0, 0};
    }

    return r;
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class GlintPlugin
    : public ImageEffect
{
public:
    GlintPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentAlpha ||
                             _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() == ePixelComponentAlpha ||
                               _srcClip->getPixelComponents() == ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);

        _process = ofxsProcessFetchParams(*this);
        _repeat = fetchIntParam(kParamRepeat);
        _length = fetchDoubleParam(kParamLength);
        _aspect = fetchDoubleParam(kParamAspect);
        _oddLength = fetchDoubleParam(kParamOddLength);
        _rotation = fetchDoubleParam(kParamRotation);
        _fromColor = fetchRGBAParam(kParamFromColor);
        _toColor = fetchRGBAParam(kParamToColor);
        _steps = fetchIntParam(kParamSteps);
        _max = fetchBooleanParam(kParamMax);
        _effectOnly = fetchBooleanParam(kParamEffectOnly);
        _wChannel = fetchChoiceParam(kParamWChannel);
        _tolerance = fetchDoubleParam(kParamTolerance);
        _gamma = fetchDoubleParam(kParamGamma);
        assert(_repeat && _length && _aspect && _oddLength && _rotation && _fromColor && _toColor && _steps && _max &&
               _effectOnly && _wChannel && _tolerance && _gamma);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        assert(_mix && _maskInvert && _maskFringe);
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    template <class PIX, int nComponents, int maxValue>
    void renderForBitDepth(const RenderArguments &args);

    GlintParams getParams(double time) const;

    // the plans of the rays at the render scale renderScale (fielded: a field of it), for the pixel aspect ratio par,
    // from box0 (the box of the source, in pixels)
    void planRays(const GlintParams& p, const OfxPointD& renderScale, bool fielded, double par, const OfxRectI& box0,
                  std::vector<GlintRayPlan>* plans) const;

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    OfxsProcessParams _process;
    IntParam* _repeat;
    DoubleParam* _length;
    DoubleParam* _aspect;
    DoubleParam* _oddLength;
    DoubleParam* _rotation;
    RGBAParam* _fromColor;
    RGBAParam* _toColor;
    IntParam* _steps;
    BooleanParam* _max;
    BooleanParam* _effectOnly;
    ChoiceParam* _wChannel;
    DoubleParam* _tolerance;
    DoubleParam* _gamma;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
};

GlintParams
GlintPlugin::getParams(double time) const
{
    GlintParams p;
    p.repeat = (std::min)(_repeat->getValueAtTime(time), kRepeatMax);
    p.length = _length->getValueAtTime(time);
#ifdef GLINT_NK_COMPAT
    // the length in pixels along x: in canonical coordinates, times the pixel aspect ratio
    if (_srcClip) {
        p.length *= _srcClip->getPixelAspectRatio();
    }
#endif
    p.aspect = _aspect->getValueAtTime(time);
    p.oddLength = _oddLength->getValueAtTime(time);
    p.rotation = _rotation->getValueAtTime(time);
    _fromColor->getValueAtTime(time, p.fromColor[0], p.fromColor[1], p.fromColor[2], p.fromColor[3]);
    _toColor->getValueAtTime(time, p.toColor[0], p.toColor[1], p.toColor[2], p.toColor[3]);
    p.steps = (std::max)( 0, (std::min)(_steps->getValueAtTime(time), kStepsMax) );
    p.max = _max->getValueAtTime(time);
    p.effectOnly = _effectOnly->getValueAtTime(time);
    const int w = _wChannel->getValueAtTime(time);
    p.wChannel = (w >= 0 && w <= (int)WChannelEnum::eWChannelA) ? static_cast<WChannelEnum>(w) : WChannelEnum::eWChannelNone;
    p.tolerance = _tolerance->getValueAtTime(time);
    p.gamma = _gamma->getValueAtTime(time);
    p.mix = _mix->getValueAtTime(time);
    p.doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    p.maskInvert = p.doMasking && _maskInvert->getValueAtTime(time);
    p.maskFringe = p.doMasking && _maskFringe->getValueAtTime(time);

    return p;
}

void
GlintPlugin::planRays(const GlintParams& p,
                      const OfxPointD& renderScale,
                      bool fielded,
                      double par,
                      const OfxRectI& box0,
                      std::vector<GlintRayPlan>* plans) const
{
    plans->clear();
    const int n = (std::max)(p.repeat, 0);
    plans->resize(n);
    const double sx = renderScale.x / par;
    const double sy = fielded ? renderScale.y * 0.5 : renderScale.y;
    for (int i = 0; i < n; ++i) {
        const OfxPointD v = glintRayVector(p, i);
        if ( !std::isfinite(v.x) || !std::isfinite(v.y) ) {
            continue;
        }
        glintPlanBoxes(box0, v.x * sx, v.y * sy, p.steps, &(*plans)[i]);
    }
}

// The output is the input where the effect is off, and where there is no ray without Effect Only
bool
GlintPlugin::isIdentity(const IsIdentityArguments &args,
                        Clip * &identityClip,
                        double & /*identityTime*/,
                        int& /*view*/,
                        std::string& /*plane*/)
{
    if (!_srcClip) {
        return false;
    }
    const double time = args.time;
    if (_mix->getValueAtTime(time) == 0.) {
        identityClip = _srcClip;

        return true;
    }
    if ( (_repeat->getValueAtTime(time) <= 0) && !_effectOnly->getValueAtTime(time) ) {
        identityClip = _srcClip;

        return true;
    }
    const OfxsProcessChannels process = _process.atTime(time);
    if ( !process.r && !process.g && !process.b && !process.a ) {
        identityClip = _srcClip;

        return true;
    }
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

// The source's RoD, grown by the reach of the rays
bool
GlintPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                   OfxRectD &rod)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    const double time = args.time;
    const OfxRectD srcRoD = _srcClip->getRegionOfDefinition(time);
    if ( Coords::rectIsInfinite(srcRoD) || Coords::rectIsEmpty(srcRoD) ) {
        return false;
    }
    const GlintParams p = getParams(time);
    const double par = _srcClip->getPixelAspectRatio();
    const OfxPointD rs = {1., 1.};
    OfxRectI box0;
    Coords::toPixelEnclosing(srcRoD, rs, par, &box0);
    std::vector<GlintRayPlan> plans;
    planRays(p, rs, false, par, box0, &plans);
    OfxRectI box = box0;
    for (const GlintRayPlan& plan : plans) {
        if (plan.ok) {
            Coords::rectBoundingBox(box, plan.boxes.back(), &box);
        }
    }
    Coords::toCanonical(box, rs, par, &rod);

    return true;
}

// The source region that the passes of the rays read for the RoI, and the RoI itself (the output combines the
// rays with the input there)
void
GlintPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                  RegionOfInterestSetter &rois)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    const double time = args.time;
    const OfxRectD srcRoD = _srcClip->getRegionOfDefinition(time);
    if ( Coords::rectIsInfinite(args.regionOfInterest) ) {
        return; // (the default: the RoI)
    }
    const bool infinite = Coords::rectIsInfinite(srcRoD);
    const GlintParams p = getParams(time);
    const double par = _srcClip->getPixelAspectRatio();
    OfxRectD srcRoI = args.regionOfInterest;
    // the field is not known here: the union of the regions that a frame and a field read
    for (int f = 0; f < 2; ++f) {
        const bool fielded = (f == 1);
        const OfxPointD rs = { args.renderScale.x, fielded ? args.renderScale.y * 0.5 : args.renderScale.y };
        OfxRectI box0, window;
        Coords::toPixelEnclosing(args.regionOfInterest, rs, par, &window);
        if (infinite) {
            box0 = { -INT_MAX / 2, -INT_MAX / 2, INT_MAX / 2, INT_MAX / 2 };
        } else {
            Coords::toPixelEnclosing(srcRoD, rs, par, &box0);
        }
        box0 = glintReachableBox(p, rs.x / par, rs.y, box0, window);
        std::vector<GlintRayPlan> plans;
        planRays(p, args.renderScale, fielded, par, box0, &plans);
        for (GlintRayPlan& plan : plans) {
            if (!plan.ok) {
                continue;
            }
            glintPlanRegions(window, &plan);
            if ( !Coords::rectIsEmpty(plan.regions[0]) ) {
                OfxRectD r;
                Coords::toCanonical(plan.regions[0], rs, par, &r);
                Coords::rectBoundingBox(srcRoI, r, &srcRoI);
            }
        }
    }
    rois.setRegionOfInterest(*_srcClip, srcRoI);
}

// The glint sources over the rectangle r (in the source box box0, black outside it): for each channel, the
// source value v where the measure of its pixel (the Rec. 709 luminance of R, G and B for those, A for A) is
// above Tolerance, as max(v, 0)^(1/Gamma), else 0; times the W channel (except the W channel, which is its value)
template <class PIX, int nComponents, int maxValue>
void
glintSources(ImageEffect& effect,
             const Image* src,
             const GlintParams& p,
             const OfxRectI& box0,
             GlintBuffer<nComponents>* img)
{
    const OfxRectI r = img->r;
    if ( !src || Coords::rectIsEmpty(r) ) {
        return;
    }
    // the index of the W channel in the pixel, -1 if none, -2 if the image lacks it (1)
    int wIndex = -1;
    switch (p.wChannel) {
    case WChannelEnum::eWChannelNone:
        wIndex = -1;
        break;
    case WChannelEnum::eWChannelR:
    case WChannelEnum::eWChannelG:
    case WChannelEnum::eWChannelB:
        wIndex = (nComponents >= 3) ? (int)p.wChannel - 1 : -2;
        break;
    case WChannelEnum::eWChannelA:
        wIndex = (nComponents == 4) ? 3 : (nComponents == 1) ? 0 : -2;
        break;
    }
    const double invGamma = (p.gamma > 0.) ? 1. / p.gamma : 0.;
    glintForRows(r.y1, r.y2, [&](int y1, int y2) {
        for (int y = y1; y < y2; ++y) {
            if ( effect.abort() ) {
                return;
            }
            for (int x = r.x1; x < r.x2; ++x) {
                float* q = img->at(x, y);
                const PIX* sp = glintRectContains(box0, x, y) ? (const PIX*)src->getPixelAddress(x, y) : NULL;
                if (!sp || !(p.gamma > 0.)) {
                    std::fill(q, q + nComponents, 0.f);
                    if (sp && wIndex >= 0) {
                        // (the W channel is its value, whatever the Gamma)
                        const double v = sp[wIndex] / (double)maxValue;
                        q[wIndex] = (v == v) ? (float)v : 0.f;
                    }
                    continue;
                }
                double v[nComponents];
                for (int c = 0; c < nComponents; ++c) {
                    v[c] = sp[c] / (double)maxValue;
                }
                const double luminance = (nComponents >= 3) ? 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2] : 0.;
                double w = 1.;
                if (wIndex >= 0) {
                    w = (v[wIndex] == v[wIndex]) ? v[wIndex] : 0.;
                }
                for (int c = 0; c < nComponents; ++c) {
                    if (c == wIndex) {
                        q[c] = (float)w;
                        continue;
                    }
                    const double measure = (nComponents == 1 || c == 3) ? v[c] : luminance;
                    q[c] = (measure > p.tolerance) ? (float)(std::pow( (std::max)(v[c], 0.), invGamma ) * w) : 0.f;
                }
            }
        }
    });
}

// Pass i of a ray: next (over its region) is the brightest of the previous image img (black outside its box) and of
// img moved by the pass's translation (Cubic filter, black outside img's box and outside the box of the moved
// copy) times the ratio k of the colors of the pass
template <int nComponents>
void
glintPass(ImageEffect& effect,
          const GlintRayPlan& plan,
          int i,
          const double* k,
          const GlintBuffer<nComponents>& img,
          GlintBuffer<nComponents>* next)
{
    const OfxRectI r = next->r;
    if ( Coords::rectIsEmpty(r) ) {
        return;
    }
    const OfxRectI& b = plan.boxes[i];
    const OfxRectI& tb = plan.tboxes[i];
    const bool sampleOk = !Coords::rectIsEmpty(img.r);
    // the taps of the moved copy, per column and per row (the translation is the same everywhere)
    std::vector<OfxsFilterPrefilterTaps> tx(r.x2 - r.x1), ty(r.y2 - r.y1);
    std::vector<char> txOk(r.x2 - r.x1, 0), tyOk(r.y2 - r.y1, 0);
    if (sampleOk) {
        for (int x = r.x1; x < r.x2; ++x) {
            txOk[x - r.x1] = ofxsFilterPrefilterTaps<eFilterCubic>(x + 0.5 - plan.t[i].x, 1., true, img.r.x1, img.r.x2, b.x1, b.x2, &tx[x - r.x1]);
        }
        for (int y = r.y1; y < r.y2; ++y) {
            tyOk[y - r.y1] = ofxsFilterPrefilterTaps<eFilterCubic>(y + 0.5 - plan.t[i].y, 1., true, img.r.y1, img.r.y2, b.y1, b.y2, &ty[y - r.y1]);
        }
    }
    glintForRows(r.y1, r.y2, [&](int y1, int y2) {
        double s[nComponents];
        for (int y = y1; y < y2; ++y) {
            if ( effect.abort() ) {
                return;
            }
            const OfxsFilterPrefilterTaps& ry = ty[y - r.y1];
            for (int x = r.x1; x < r.x2; ++x) {
                float* p = next->at(x, y);
                double a[nComponents] = {};
                if ( glintRectContains(b, x, y) && glintRectContains(img.r, x, y) ) {
                    const float* q = img.at(x, y);
                    for (int c = 0; c < nComponents; ++c) {
                        a[c] = q[c];
                    }
                }
                std::fill(s, s + nComponents, 0.);
                if ( sampleOk && glintRectContains(tb, x, y) && txOk[x - r.x1] && tyOk[y - r.y1] ) {
                    const OfxsFilterPrefilterTaps& rx = tx[x - r.x1];
                    for (int j = 0; j < ry.n; ++j) {
                        if ( (ry.k[j] == 0.) || (ry.index[j] < 0) ) {
                            continue;
                        }
                        for (int l = 0; l < rx.n; ++l) {
                            const double w = ry.k[j] * rx.k[l];
                            if ( (w == 0.) || (rx.index[l] < 0) ) {
                                continue;
                            }
                            const float* q = img.at(rx.index[l] + img.r.x1, ry.index[j] + img.r.y1);
                            for (int c = 0; c < nComponents; ++c) {
                                s[c] += w * q[c];
                            }
                        }
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    p[c] = (float)(std::max)(a[c], k[c] * s[c]);
                }
            }
        }
    });
}

// The render: the glint sources (glintSources), then for each ray its Steps passes (glintPass), from the largest
// translation, half the ray, to the smallest, its image 0 being the sources times From Color, each pass the
// brightest of the previous image and of its moved copy times the matching ratio of the colors (glintColor); the
// rays combined by their maximum or their sum, then with the input (unless Effect Only), masked and mixed with the
// input, the unprocessed channels being the input's
template <class PIX, int nComponents, int maxValue>
void
GlintPlugin::renderForBitDepth(const RenderArguments &args)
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
    const GlintParams p = getParams(time);
    auto_ptr<const Image> mask(p.doMasking ? _maskClip->fetchImage(time) : 0);
    const OfxsProcessChannels process = _process.atTime(time);
    const OfxRectI& window = args.renderWindow;
    const bool fielded = args.fieldToRender == eFieldLower || args.fieldToRender == eFieldUpper;

    // the colors of the passes: color0 multiplies the sources, ratio[i] the moved copy of pass i
    double color0[nComponents];
    std::vector<std::array<double, nComponents> > ratio( p.steps, std::array<double, nComponents>() );
    for (int c = 0; c < nComponents; ++c) {
        const int ci = (nComponents == 1) ? 3 : c; // an Alpha image takes the alpha color
        color0[c] = glintColor(p.fromColor[ci], p.toColor[ci], 0.);
        for (int i = 0; i < p.steps; ++i) {
            ratio[i][c] = glintColor( p.fromColor[ci], p.toColor[ci], std::ldexp(1., -(i + 1)) ) / color0[c];
        }
    }

    // the rays
    GlintBuffer<nComponents> rays;
    rays.allocate(window);
    bool anyRay = false;
    if ( src.get() ) {
        const double par = src->getPixelAspectRatio();
        const OfxRectI box0 = glintReachableBox(p, args.renderScale.x / par,
                                                fielded ? 0.5 * args.renderScale.y : args.renderScale.y,
                                                src->getRegionOfDefinition(), window);
        std::vector<GlintRayPlan> plans;
        planRays(p, args.renderScale, fielded, par, box0, &plans);
        OfxRectI sourceRegion = {0, 0, 0, 0};
        for (GlintRayPlan& plan : plans) {
            if (plan.ok) {
                glintPlanRegions(window, &plan);
                if ( !Coords::rectIsEmpty(plan.regions[0]) ) {
                    if ( Coords::rectIsEmpty(sourceRegion) ) {
                        sourceRegion = plan.regions[0];
                    } else {
                        Coords::rectBoundingBox(sourceRegion, plan.regions[0], &sourceRegion);
                    }
                }
            }
        }
        GlintBuffer<nComponents> sources;
        sources.allocate(sourceRegion);
        glintSources<PIX, nComponents, maxValue>(*this, src.get(), p, box0, &sources);
        for (const GlintRayPlan& plan : plans) {
            if ( !plan.ok || abort() ) {
                continue;
            }
            GlintBuffer<nComponents> img;
            img.allocate(plan.regions[0]);
            const OfxRectI& r0 = img.r;
            for (int y = r0.y1; y < r0.y2; ++y) {
                for (int x = r0.x1; x < r0.x2; ++x) {
                    const float* q = sources.at(x, y);
                    float* o = img.at(x, y);
                    for (int c = 0; c < nComponents; ++c) {
                        o[c] = (float)(color0[c] * q[c]);
                    }
                }
            }
            for (int i = 0; i < p.steps; ++i) {
                if ( abort() ) {
                    return;
                }
                GlintBuffer<nComponents> next;
                next.allocate(plan.regions[i + 1]);
                glintPass<nComponents>(*this, plan, i, ratio[i].data(), img, &next);
                img.px.swap(next.px);
                img.r = next.r;
            }
            // combine the ray with the others (each ray is black outside its region: the window in its box)
            const OfxRectI& r = img.r;
            for (int y = window.y1; y < window.y2; ++y) {
                for (int x = window.x1; x < window.x2; ++x) {
                    const bool in = glintRectContains(r, x, y);
                    const float* q = in ? img.at(x, y) : NULL;
                    float* o = rays.at(x, y);
                    for (int c = 0; c < nComponents; ++c) {
                        const float v = in ? q[c] : 0.f;
                        o[c] = !anyRay ? v : p.max ? (std::max)(o[c], v) : o[c] + v;
                    }
                }
            }
            anyRay = true;
        }
    }
    if ( abort() ) {
        return;
    }

    // the output
    const Image* s = src.get();
    const Image* m = mask.get();
    glintForRows(window.y1, window.y2, [&](int y1, int y2) {
        float tmpPix[nComponents];
        for (int y = y1; y < y2; ++y) {
            if ( abort() ) {
                return;
            }
            PIX* dstPix = (PIX*)dst->getPixelAddress(window.x1, y);
            if (!dstPix) {
                continue;
            }
            for (int x = window.x1; x < window.x2; ++x, dstPix += nComponents) {
                const PIX* sp = s ? (const PIX*)s->getPixelAddress(x, y) : NULL;
                const float* q = rays.at(x, y);
                for (int c = 0; c < nComponents; ++c) {
                    const double e = q[c];
                    double v = e;
                    if (!p.effectOnly) {
                        // (without a ray, the input, as isIdentity says)
                        const double in = sp ? sp[c] / (double)maxValue : 0.;
                        v = !anyRay ? in : p.max ? (std::max)(in, e) : in + e;
                    }
                    tmpPix[c] = (float)(v * maxValue);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, s, p.doMasking, m, (float)p.mix, p.maskInvert, dstPix, p.maskFringe);
                if ( !ofxsProcessChannelsAll(process, nComponents) ) {
                    ofxsCopyBackUnprocessedChannels<PIX, nComponents>(sp, dstPix, process);
                }
            }
        }
    });
} // renderForBitDepth

template <int nComponents>
void
GlintPlugin::renderInternal(const RenderArguments &args,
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
GlintPlugin::render(const RenderArguments &args)
{
    const BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    const PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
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

mDeclarePluginFactory(GlintPluginFactory, {ofxsThreadSuiteCheck();}, {});

void
GlintPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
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
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

void
GlintPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                      ContextEnum context)
{
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the channels to process (the others are the source's)
    ofxsProcessDescribeParams(desc, page);

    {
        IntParamDescriptor* param = desc.defineIntParam(kParamRepeat);
        param->setLabel(kParamRepeatLabel);
        param->setHint(kParamRepeatHint);
        param->setDefault(2);
        param->setRange(INT_MIN, kRepeatMax); // (0 or less: no ray)
        param->setDisplayRange(0, 16);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamLength);
        param->setLabel(kParamLengthLabel);
        param->setHint(kParamLengthHint);
        param->setDefault(50.);
        param->setRange(-DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0., 1000.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamAspect);
        param->setLabel(kParamAspectLabel);
        param->setHint(kParamAspectHint);
        param->setDefault(1.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0.5, 2.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamOddLength);
        param->setLabel(kParamOddLengthLabel);
        param->setHint(kParamOddLengthHint);
        param->setDefault(1.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 2.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamRotation);
        param->setLabel(kParamRotationLabel);
        param->setHint(kParamRotationHint);
        param->setDoubleType(eDoubleTypeAngle);
        param->setDefault(0.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 360.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamFromColor);
        param->setLabel(kParamFromColorLabel);
        param->setHint(kParamFromColorHint);
        param->setDefault(1., 1., 1., 1.);
        // (below 0.001, as 0.001: glintColor)
        param->setRange(0., 0., 0., 0., DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 0., 0., 2., 2., 2., 2.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamToColor);
        param->setLabel(kParamToColorLabel);
        param->setHint(kParamToColorHint);
        param->setDefault(0., 0., 0., 0.);
        param->setRange(0., 0., 0., 0., DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 0., 0., 2., 2., 2., 2.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamSteps);
        param->setLabel(kParamStepsLabel);
        param->setHint(kParamStepsHint);
        param->setDefault(5);
        param->setRange(INT_MIN, INT_MAX); // (as 0 below 0, as kStepsMax above it)
        param->setDisplayRange(0, 10);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamMax);
        param->setLabel(kParamMaxLabel);
        param->setHint(kParamMaxHint);
        param->setDefault(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamEffectOnly);
        param->setLabel(kParamEffectOnlyLabel);
        param->setHint(kParamEffectOnlyHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamWChannel);
        param->setLabel(kParamWChannelLabel);
        param->setHint(kParamWChannelHint);
        assert(param->getNOptions() == (int)WChannelEnum::eWChannelNone);
        param->appendOption(kParamWChannelOptionNone);
        assert(param->getNOptions() == (int)WChannelEnum::eWChannelR);
        param->appendOption(kParamWChannelOptionR);
        assert(param->getNOptions() == (int)WChannelEnum::eWChannelG);
        param->appendOption(kParamWChannelOptionG);
        assert(param->getNOptions() == (int)WChannelEnum::eWChannelB);
        param->appendOption(kParamWChannelOptionB);
        assert(param->getNOptions() == (int)WChannelEnum::eWChannelA);
        param->appendOption(kParamWChannelOptionA);
        param->setDefault( (int)WChannelEnum::eWChannelNone );
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamTolerance);
        param->setLabel(kParamToleranceLabel);
        param->setHint(kParamToleranceHint);
        param->setDefault(0.5);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamGamma);
        param->setLabel(kParamGammaLabel);
        param->setHint(kParamGammaHint);
        param->setDefault(1.);
        param->setRange(0., DBL_MAX); // (the host clamps a negative value to 0)
        param->setDisplayRange(0., 2.);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/ true);
} // GlintPluginFactory::describeInContext

ImageEffect*
GlintPluginFactory::createInstance(OfxImageEffectHandle handle,
                                   ContextEnum /*context*/)
{
    return new GlintPlugin(handle);
}

static GlintPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
