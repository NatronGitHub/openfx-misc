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
 * OFX Sampler plugin: the values of a scan line of the input, as curves.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MIN, INT_MAX
#include <cstdint>
#include <algorithm>
#include <mutex>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsCopier.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsOverlayDraw.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "SamplerOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Sample the values of a scan line of the input, to inspect gradients, edges and clipping. The image " \
    "passes through unchanged.\n\n" \
    "The row under the Sampler point is sampled when the point or a channel checkbox changes, and when Sample " \
    "Current Frame is pressed: the samples are those of the current frame, and they stay as they are when " \
    "the frame or the input changes, until the next sampling. Each selected channel gets one sample per " \
    "pixel of the row, across the whole input, from its left edge to its right edge; a point above or below " \
    "the input samples its top or bottom row. The samples are the pixel values, without any filtering or " \
    "unpremultiplication; infinite and NaN values are left out.\n\n" \
    "The samples follow the render scale of the sampling: the button samples the full image (or the proxy " \
    "image, in proxy mode), and dragging the point in a viewer that shows a lower resolution samples that " \
    "resolution, with fewer pixels.\n\n" \
    "The Samples curves hold them, with the pixel's position in x: from 0 at the first pixel of the row to 1 " \
    "at the last one with Normalize X, else the pixel's column. The overlay draws the scan line and the " \
    "samples over the image, where the bottom of the input is the value 0 and its top the value 1; drag the " \
    "point to sample another row."
#define kPluginIdentifier "net.sf.openfx.Sampler"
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

#define kParamSampler "sampler"
#define kParamSamplerLabel "Sampler"
#define kParamSamplerHint "A point of the scan line to sample: its y selects the row, its x only places the handle."

#define kParamNormalizeX "normalizeX"
#define kParamNormalizeXLabel "Normalize X"
#define kParamNormalizeXHint "The x of the samples goes from 0 at the first pixel of the row to 1 at the last one. " \
    "Off: the x of a sample is the column of its pixel, at the render scale of the sampling, so the curves go " \
    "beyond [0, 1] and the curve editor may need reframing. Changing it rewrites the x of the samples without " \
    "sampling again."

#define kParamSampleCurrent "sampleCurrent"
#define kParamSampleCurrentLabel "Sample Current Frame"
#define kParamSampleCurrentHint "Sample the row again, at the current frame: press it when the frame or the input changes."

#define kParamSamples "samples"
#define kParamSamplesLabel "Samples"
#define kParamSamplesHint "The red, green and blue samples of the sampled row; the next sampling replaces them."

// Secret: the Normalize X that the keys of Samples were written with, so that the overlay places the keys of a
// loaded project right even when they no longer follow Normalize X (SAMPLER_NK_COMPAT, after a Normalize X change)
#define kParamSamplesNormalized "samplesNormalized"

#define kCurveNb 3

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

// SAMPLER_NK_COMPAT (off by default; no build option or parameter defines it: set it by hand on the compiler's
// command line, e.g. with CMake by appending -DSAMPLER_NK_COMPAT to CMAKE_CXX_FLAGS) reproduces two behaviours of
// the reference host's curves (tests/nuke/test_sampler.py), each in an #ifdef SAMPLER_NK_COMPAT block below:
// - Normalize X on a row whose left edge is not at 0: the reference host's curves match x = column / (n - 1), with
//   the absolute column, so they don't go from 0 to 1 (curveX, rowFromParam);
// - Normalize X turned off or on after a sampling: the reference host's curves keep their keys unchanged until the
//   next sampling (changedParam); the secret samplesNormalized records how they were written, for the overlay.
// Neither build reproduces the other known differences, since an OFX parametric curve can't hold them safely:
// the reference host's x of a one-pixel row with Normalize X is NaN (ours is 0), and its curves keep infinite
// and NaN values as keys (ours leaves them out).
// The params, their labels and their hints are the same in both builds, and describe the default build.

// The samples of a row, per channel: the column of each pixel (at the render scale of the sampling) and its value.
struct SampledRow
{
    SampledRow() : valid(false), x1(0), x2(0), y(0), scaleX(1.), scaleY(1.) {}

    bool valid;
    int x1, x2; // the columns of the input's row, x1 <= x < x2, at the render scale
    int y; // the row, at the render scale
    double scaleX, scaleY; // the render scale
    std::vector<std::pair<int, double> > values[kCurveNb]; // (column, value) of the finite samples
};

// The value of channel c of the pixel at p, as a float in [0, 1] for the integer depths.
template<class PIX, int maxValue>
static double
sampleValue(const void* p,
            int c)
{
    const PIX* pix = static_cast<const PIX*>(p);

    return (maxValue == 1) ? static_cast<double>(pix[c]) : static_cast<double>(pix[c]) / maxValue;
}

// The region of definition rod (canonical) of the input, with an infinite side replaced by the project's: the
// project extent goes from (0, 0) to getProjectExtent().
static OfxRectD
boundedRoD(const ImageEffect& effect,
           OfxRectD rod)
{
    if ( Coords::rectIsInfinite(rod) ) {
        const OfxPointD extent = effect.getProjectExtent();
        if (rod.x1 <= kOfxFlagInfiniteMin) {
            rod.x1 = 0.;
        }
        if (rod.x2 >= kOfxFlagInfiniteMax) {
            rod.x2 = extent.x;
        }
        if (rod.y1 <= kOfxFlagInfiniteMin) {
            rod.y1 = 0.;
        }
        if (rod.y2 >= kOfxFlagInfiniteMax) {
            rod.y2 = extent.y;
        }
    }

    return rod;
}

// The pixel bounds of the input, at renderScale, from its region of definition rod (canonical), an infinite side
// replaced by the project's.
static OfxRectI
inputBounds(const ImageEffect& effect,
            const OfxRectD& rod,
            const OfxPointD& renderScale,
            double par)
{
    OfxRectI bounds;
    Coords::toPixelEnclosing(boundedRoD(effect, rod), renderScale, par, &bounds);

    return bounds;
}

// The row of the pixels whose bottom edge is at or below the canonical y, at the render scale sy, clamped to the
// rows of bounds (a point above or below the input samples its top or bottom row). bounds must not be empty.
static int
clampedRow(double y,
           double sy,
           const OfxRectI& bounds)
{
    const double py = std::floor(y * sy);

    // NaN gives the bottom row
    return static_cast<int>( (std::max)( static_cast<double>(bounds.y1),
                                         (std::min)(py, static_cast<double>(bounds.y2) - 1.) ) );
}

// Sample row y of img, at the columns of bounds, for each selected channel among the first min(3, components)
// ones of img. bounds are the input's pixel bounds at renderScale, the scale of img, and y one of its rows.
// Non-finite values are left out, and so are the pixels that img doesn't hold.
static SampledRow
sampleRow(const Image& img,
          const OfxRectI& bounds,
          const OfxPointD& renderScale,
          int y,
          const bool process[kCurveNb])
{
    SampledRow row;

    row.valid = true;
    row.x1 = bounds.x1;
    row.x2 = bounds.x2;
    row.y = y;
    row.scaleX = renderScale.x;
    row.scaleY = renderScale.y;
    // an Alpha image has no colour channel
    const int nColour = (img.getPixelComponents() == ePixelComponentAlpha) ? 0 :
                        (std::min)(img.getPixelComponentCount(), kCurveNb);
    const BitDepthEnum depth = img.getPixelDepth();
    for (int c = 0; c < nColour; ++c) {
        if (!process[c]) {
            continue;
        }
        row.values[c].reserve( static_cast<size_t>(static_cast<std::int64_t>(bounds.x2) - bounds.x1) );
        for (int x = bounds.x1; x < bounds.x2; ++x) {
            const void* p = img.getPixelAddress(x, y);
            if (!p) {
                continue;
            }
            double v;
            switch (depth) {
            case eBitDepthUByte:
                v = sampleValue<unsigned char, 255>(p, c);
                break;
            case eBitDepthUShort:
                v = sampleValue<unsigned short, 65535>(p, c);
                break;
            case eBitDepthFloat:
                v = sampleValue<float, 1>(p, c);
                break;
            default:
                throwSuiteStatusException(kOfxStatErrUnsupported);

                return row;
            }
            if ( std::isfinite(v) ) {
                row.values[c].push_back( std::make_pair(x, v) );
            }
        }
    }

    return row;
}

// The x of the sample of column x in the curves: from 0 at the first pixel (x1) to 1 at the last one (x2 - 1),
// or 0 for a row of one pixel (normalized); else the column, at the render scale of the sampling.
static double
curveX(const SampledRow& row,
       int x,
       bool normalized)
{
    if (normalized) {
        const double n = static_cast<double>(row.x2) - row.x1;

#ifdef SAMPLER_NK_COMPAT
        // the reference host's curves match the absolute column over (n - 1), from x1 / (n - 1) to
        // (x2 - 1) / (n - 1); the default build goes from 0 to 1 wherever the row starts, so that a crop or a
        // translation of the input doesn't move the curves (the one-pixel row stays 0, not the reference's NaN)
        return (n > 1.) ? x / (n - 1.) : 0.;
#else
        return (n > 1.) ? (x - static_cast<double>(row.x1)) / (n - 1.) : 0.;
#endif
    }

    return x;
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class SamplerPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    SamplerPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _sampler(NULL)
        , _normalizeX(NULL)
        , _samples(NULL)
        , _samplesNormalized(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || OFX_COMPONENTS_OK(_dstClip->getPixelComponents())) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents())) ) );
        _process[0] = fetchBooleanParam(kOfxsParamProcessR);
        _process[1] = fetchBooleanParam(kOfxsParamProcessG);
        _process[2] = fetchBooleanParam(kOfxsParamProcessB);
        _sampler = fetchDouble2DParam(kParamSampler);
        _normalizeX = fetchBooleanParam(kParamNormalizeX);
        assert(_process[0] && _process[1] && _process[2] && _sampler && _normalizeX);
        if ( paramExists(kParamSamples) ) { // not on hosts without the parametric parameter suite
            _samples = fetchParametricParam(kParamSamples);
            _samplesNormalized = fetchBooleanParam(kParamSamplesNormalized);
            assert(_samplesNormalized);
        }
    }

    /// The samples to draw, for the overlay: those of the last sampling, else (after a project load) those of
    /// the Samples param, placed on the current input. Returns false if there are none.
    bool getSampledRow(double time,
                       SampledRow* row);

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    // sample the row of the Sampler point at time, into the Samples param and _row; keep the previous samples if
    // no image comes back
    void sample(double time, const OfxPointD& renderScale);

    // the samples of the Samples param, placed on the input at time (their x normalized or not, as
    // samplesNormalized records)
    bool rowFromParam(double time, SampledRow* row);

    // replace the curves of the Samples param by the samples of row, and record normalized in samplesNormalized
    void writeCurves(const SampledRow& row, double time, bool normalized);

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip* _dstClip;
    Clip* _srcClip;
    BooleanParam* _process[kCurveNb];
    Double2DParam* _sampler;
    BooleanParam* _normalizeX;
    ParametricParam* _samples;
    BooleanParam* _samplesNormalized; // with _samples
    std::mutex _rowMutex; // the overlay and the instance changed actions may run on different threads
    SampledRow _row; // the last sampling (for the overlay)
};

void
SamplerPlugin::render(const RenderArguments &args)
{
    // an identity (isIdentity()), but a host may render it anyway: copy the input
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                               _srcClip->fetchImage(args.time) : 0 );
    if ( src.get() ) {
        if ( (src->getPixelDepth() != dst->getPixelDepth()) ||
             (src->getPixelComponents() != dst->getPixelComponents()) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    copyPixels( *this, args.renderWindow, args.renderScale, src.get(), dst.get() );
}

bool
SamplerPlugin::isIdentity(const IsIdentityArguments & /*args*/,
                          Clip * &identityClip,
                          double & /*identityTime*/
                          , int& /*view*/, std::string& /*plane*/)
{
    identityClip = _srcClip;

    return true;
}

void
SamplerPlugin::writeCurves(const SampledRow& row,
                           double time,
                           bool normalized)
{
    if (!_samples) {
        return;
    }
    EditBlock eb(*this, "sample");
    for (int c = 0; c < kCurveNb; ++c) {
        _samples->deleteControlPoint(c);
        for (size_t i = 0; i < row.values[c].size(); ++i) {
            const std::pair<int, double>& v = row.values[c][i];
            _samples->addControlPoint(c, time, curveX(row, v.first, normalized), v.second, false);
        }
    }
    _samplesNormalized->setValue(normalized);
}

void
SamplerPlugin::sample(double time,
                      const OfxPointD& renderScale)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    const OfxRectD rod = _srcClip->getRegionOfDefinition(time);
    const double par = (_srcClip->getPixelAspectRatio() > 0.) ? _srcClip->getPixelAspectRatio() : 1.;
    const double y = _sampler->getValueAtTime(time).y;
    const OfxRectI bounds = inputBounds(*this, rod, renderScale, par);
    if ( Coords::rectIsEmpty(bounds) ) {
        return;
    }
    // fetch only the sampled row of the input
    const int py = clampedRow(y, renderScale.y, bounds);
    OfxRectI rowRect = bounds;
    rowRect.y1 = py;
    rowRect.y2 = py + 1;
    OfxRectD region;
    Coords::toCanonical(rowRect, renderScale, par, &region);
    // The spec allows image fetches in instance changed only for user edits: a host may refuse the others (a drag
    // in the overlay, kOfxChangePluginEdited), and then the previous samples stay.
    auto_ptr<const Image> src( _srcClip->fetchImage(time, region) );
    if ( !src.get() ) {
        return;
    }
    // The image is at the action's render scale (Support keeps Image::getRenderScale() protected because a host
    // reports a wrong one); it may be larger than the region, and sampleRow reads only the columns of the input.
    if ( (py < src->getBounds().y1) || (py >= src->getBounds().y2) ) {
        return;
    }
    bool process[kCurveNb];
    for (int c = 0; c < kCurveNb; ++c) {
        process[c] = _process[c]->getValueAtTime(time);
    }
    const SampledRow row = sampleRow(*src, bounds, renderScale, py, process);
    {
        std::lock_guard<std::mutex> lock(_rowMutex);
        _row = row;
    }
    writeCurves( row, time, _normalizeX->getValueAtTime(time) );
    redrawOverlays();
}

void
SamplerPlugin::changedParam(const InstanceChangedArgs &args,
                            const std::string &paramName)
{
    if ( (paramName == kParamSampleCurrent) || (paramName == kParamSampler) ||
         (paramName == kOfxsParamProcessR) || (paramName == kOfxsParamProcessG) || (paramName == kOfxsParamProcessB) ) {
        sample(args.time, args.renderScale);
    } else if (paramName == kParamNormalizeX) {
#ifdef SAMPLER_NK_COMPAT
        // the reference host's curves keep their keys unchanged until the next sampling, so that their x no longer
        // follow Normalize X; the default build rewrites them, so that the curves always follow the checkbox
#else
        // rewrite the x of the samples, without sampling again: the samples stay those of the last sampling
        const bool normalized = _normalizeX->getValueAtTime(args.time);
        SampledRow row;
        {
            std::lock_guard<std::mutex> lock(_rowMutex);
            row = _row;
        }
        if ( row.valid || rowFromParam(args.time, &row) ) {
            writeCurves(row, args.time, normalized);
        }
#endif
    }
}

bool
SamplerPlugin::rowFromParam(double time,
                            SampledRow* row)
{
    if ( !_samples || !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    // The param doesn't record the render scale of its sampling: the samples are placed at scale 1, so the ones
    // sampled without Normalize X at a lower scale (in proxy mode) are drawn at the wrong place after a reload.
    const OfxRectD rod = _srcClip->getRegionOfDefinition(time);
    const double par = (_srcClip->getPixelAspectRatio() > 0.) ? _srcClip->getPixelAspectRatio() : 1.;
    const OfxPointD rs = {1., 1.};
    const OfxRectI bounds = inputBounds(*this, rod, rs, par);
    if ( Coords::rectIsEmpty(bounds) ) {
        return false;
    }
    *row = SampledRow();
    row->valid = true;
    row->x1 = bounds.x1;
    row->x2 = bounds.x2;
    row->y = clampedRow(_sampler->getValueAtTime(time).y, 1., bounds);
    const double n = static_cast<double>(bounds.x2) - bounds.x1;
    const bool normalized = _samplesNormalized->getValue();
    for (int c = 0; c < kCurveNb; ++c) {
        const int nPoints = _samples->getNControlPoints(c, time);
        row->values[c].reserve(nPoints);
        for (int i = 0; i < nPoints; ++i) {
            const std::pair<double, double> k = _samples->getNthControlPoint(c, time, i);
#ifdef SAMPLER_NK_COMPAT
            // the inverse of curveX's (column / (n - 1)); the key of a one-pixel row is its only column, x1
            const double x = normalized ? (n > 1. ? k.first * (n - 1.) : static_cast<double>(bounds.x1)) : k.first;
#else
            const double x = normalized ? (bounds.x1 + k.first * (n > 1. ? n - 1. : 0.)) : k.first;
#endif
            const double xr = (std::max)( static_cast<double>(INT_MIN),
                                          (std::min)(std::floor(x + 0.5), static_cast<double>(INT_MAX)) );
            row->values[c].push_back( std::make_pair(static_cast<int>(xr), k.second) );
        }
    }

    return true;
}

bool
SamplerPlugin::getSampledRow(double time,
                             SampledRow* row)
{
    {
        std::lock_guard<std::mutex> lock(_rowMutex);
        if (_row.valid) {
            *row = _row;

            return true;
        }
    }

    // no sampling since the instance was created: the samples of the param, rebuilt at each draw (so that an undo
    // or an edit of the curves shows)
    return rowFromParam(time, row);
}

////////////////////////////////////////////////////////////////////////////////
// The overlay: the scan line, the samples drawn over the input (the bottom of the input is the value 0, its top
// the value 1), and the Sampler point, which the pen drags. It draws with OpenGL (V1) or the DrawSuite (V2),
// through OverlayDraw.

static const double kPointSize = 7.; // screen pixels
static const double kPickRadius = 6.; // screen pixels

class SamplerInteract
    : public OverlayInteract
{
public:
    SamplerInteract(OfxInteractHandle handle,
                    ImageEffect* effect)
        : OverlayInteract(handle)
        , _plugin( dynamic_cast<SamplerPlugin*>(effect) )
        , _srcClip(NULL)
        , _sampler(NULL)
        , _dragging(false)
        , _hovered(false)
        , _drawMode( ofxsOverlayDrawModeForNewInteract() )
    {
        assert(_plugin);
        _srcClip = effect->fetchClip(kOfxImageEffectSimpleSourceClipName);
        _sampler = effect->fetchDouble2DParam(kParamSampler);
        assert(_sampler);
        addParamToSlaveTo(_sampler);
        _dragPos.x = _dragPos.y = 0.;
        _dragOffset.x = _dragOffset.y = 0.;
    }

private:
    virtual bool draw(const DrawArgs &args) OVERRIDE FINAL;
    virtual bool penMotion(const PenArgs &args) OVERRIDE FINAL;
    virtual bool penDown(const PenArgs &args) OVERRIDE FINAL;
    virtual bool penUp(const PenArgs &args) OVERRIDE FINAL;
    virtual void loseFocus(const FocusArgs &args) OVERRIDE FINAL;

    bool drawSamples(const DrawArgs &args);

    // abandon the drag: the point stays where it was
    void abandonDrag()
    {
        if (_dragging || _hovered) {
            _dragging = false;
            _hovered = false;
            requestRedraw();
        }
    }

    OfxPointD pointAt(double time) const
    {
        if (_dragging) {
            return _dragPos;
        }

        return _sampler->getValueAtTime(time);
    }

    bool isPicked(const OfxPointD& pen,
                  const OfxPointD& pixelScale,
                  double time) const
    {
        const OfxPointD p = _sampler->getValueAtTime(time);

        return ( std::fabs(pen.x - p.x) <= kPickRadius * pixelScale.x ) &&
               ( std::fabs(pen.y - p.y) <= kPickRadius * pixelScale.y );
    }

    SamplerPlugin* _plugin;
    Clip* _srcClip;
    Double2DParam* _sampler;
    bool _dragging;
    bool _hovered;
    OfxPointD _dragPos; // the point while dragging
    OfxPointD _dragOffset; // the point minus the pen, at pen down
    OverlayDrawModeEnum _drawMode;
};

bool
SamplerInteract::draw(const DrawArgs &args)
{
    try {
        return drawSamples(args);
    } catch (...) {
        return false;
    }
}

bool
SamplerInteract::drawSamples(const DrawArgs &args)
{
    if ( !_srcClip || !_srcClip->isConnected() || !_sampler->getIsEnable() || _sampler->getIsSecret() ) {
        return false;
    }
    // every host call before the first drawing call (see PointsInteract::drawPoints)
    const OfxRectD rod = boundedRoD( *_plugin, _srcClip->getRegionOfDefinition(args.time) );
    const double par = (_srcClip->getPixelAspectRatio() > 0.) ? _srcClip->getPixelAspectRatio() : 1.;
    const OfxPointD point = pointAt(args.time);
    SampledRow row;
    const bool hasRow = _plugin->getSampledRow(args.time, &row);
    double rowY = hasRow ? (row.y + 0.5) / row.scaleY : point.y;
    if (_dragging) {
        // the row that pen up will sample, at the render scale of the viewer, which pen up samples at
        const OfxRectI bounds = inputBounds(*_plugin, rod, args.renderScale, par);
        if ( !Coords::rectIsEmpty(bounds) ) {
            rowY = (clampedRow(point.y, args.renderScale.y, bounds) + 0.5) / args.renderScale.y;
        }
    }

    OverlayDraw d(args, _drawMode);
    if ( !d.canDraw() ) {
        return false;
    }
    double screenPixelRatio = OverlayDraw::hostScreenPixelRatio(args);
    screenPixelRatio = d.overlayScreenPixelRatio(screenPixelRatio);

    d.glEnable(GL_LINE_SMOOTH);
    d.glEnable(GL_BLEND);
    d.glHint(GL_LINE_SMOOTH_HINT, GL_DONT_CARE);
    d.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    d.glLineWidth( static_cast<GLfloat>(1. * screenPixelRatio) );

    // the sampled row
    if ( (rod.x1 < rod.x2) && (rod.y1 < rod.y2) ) {
        d.glColor4f(1.f, 1.f, 1.f, 0.5f);
        d.glBegin(GL_LINES);
        d.glVertex2d(rod.x1, rowY);
        d.glVertex2d(rod.x2, rowY);
        d.glEnd();

        // the samples: the bottom of the input is 0, its top 1
        if (hasRow) {
            static const float colours[kCurveNb][3] = { {1.f, 0.25f, 0.25f}, {0.25f, 1.f, 0.25f}, {0.4f, 0.5f, 1.f} };
            const double h = rod.y2 - rod.y1;
            d.glLineWidth( static_cast<GLfloat>(1.5 * screenPixelRatio) );
            for (int c = 0; c < kCurveNb; ++c) {
                const std::vector<std::pair<int, double> >& v = row.values[c];
                if ( v.empty() ) {
                    continue;
                }
                d.glColor4f(colours[c][0], colours[c][1], colours[c][2], 0.9f);
                d.glBegin(GL_LINE_STRIP);
                for (size_t i = 0; i < v.size(); ++i) {
                    // the centre of the pixel, in canonical coordinates
                    const double x = (v[i].first + 0.5) / row.scaleX * par;
                    d.glVertex2d(x, rod.y1 + v[i].second * h);
                }
                d.glEnd();
            }
        }
    }

    // the point
    d.glPointSize( static_cast<GLfloat>(kPointSize * screenPixelRatio) );
    d.glEnable(GL_POINT_SMOOTH);
    if (_dragging || _hovered) {
        d.glColor3f(0.f, 1.f, 0.f);
    } else {
        d.glColor3f(1.f, 1.f, 1.f);
    }
    d.glBegin(GL_POINTS);
    d.glVertex2d(point.x, point.y);
    d.glEnd();
    d.glDisable(GL_POINT_SMOOTH);

    return true;
}

bool
SamplerInteract::penMotion(const PenArgs &args)
{
    if ( _dragging && !_sampler->getIsEnable() ) {
        abandonDrag();

        return false;
    }
    if (_dragging) {
        _dragPos.x = args.penPosition.x + _dragOffset.x;
        _dragPos.y = args.penPosition.y + _dragOffset.y;
        requestRedraw();

        return true;
    }
    const bool hovered = _sampler->getIsEnable() && isPicked(args.penPosition, args.pixelScale, args.time);
    if (hovered != _hovered) {
        _hovered = hovered;
        requestRedraw();
    }

    return false;
}

bool
SamplerInteract::penDown(const PenArgs &args)
{
    if ( !_sampler->getIsEnable() || !isPicked(args.penPosition, args.pixelScale, args.time) ) {
        return false;
    }
    _dragging = true;
    _dragPos = _sampler->getValueAtTime(args.time);
    _dragOffset.x = _dragPos.x - args.penPosition.x;
    _dragOffset.y = _dragPos.y - args.penPosition.y;
    requestRedraw();

    return true;
}

bool
SamplerInteract::penUp(const PenArgs &args)
{
    if (!_dragging) {
        return false;
    }
    if ( !_sampler->getIsEnable() ) {
        abandonDrag();

        return false;
    }
    _dragging = false; // before the host call, which may throw
    _dragPos.x = args.penPosition.x + _dragOffset.x;
    _dragPos.y = args.penPosition.y + _dragOffset.y;
    requestRedraw();
    const OfxPointD old = _sampler->getValueAtTime(args.time);
    if ( (_dragPos.x != old.x) || (_dragPos.y != old.y) ) {
        _sampler->setValueAtTime(args.time, _dragPos.x, _dragPos.y); // a key only if it animates (Support)
    }

    return true;
}

void
SamplerInteract::loseFocus(const FocusArgs & /*args*/)
{
    abandonDrag();
}

class SamplerOverlayDescriptor
    : public DefaultEffectOverlayDescriptorV2<SamplerOverlayDescriptor, SamplerInteract>
{
};

mDeclarePluginFactory(SamplerPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
SamplerPluginFactory::describe(ImageEffectDescriptor &desc)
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
    ofxsSetOverlayInteractDescriptorV2(desc, new SamplerOverlayDescriptor);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

void
SamplerPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                        ContextEnum /*context*/)
{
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

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the colour channels (the samples have no alpha curve)
    ofxsProcessDescribeParams(desc, page, ProcessAlphaEnum::eProcessAlphaNone);
    // the output doesn't depend on them
    for (const char* name : {kOfxsParamProcessR, kOfxsParamProcessG, kOfxsParamProcessB}) {
        ParamDescriptor* param = desc.getParamDescriptor(name);
        if (param) {
            param->getPropertySet().propSetInt(kOfxParamPropEvaluateOnChange, 0, 0);
        }
    }
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamSampler);
        param->setLabel(kParamSamplerLabel);
        param->setHint(kParamSamplerHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        param->setDefaultCoordinateSystem(eCoordinatesCanonical);
        param->setDefault(0., 0.);
        // Resolve requires range and display range or values are clamped to (-1,1)
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(-10000, -10000, 10000, 10000);
        param->setEvaluateOnChange(false); // the output doesn't depend on it
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamNormalizeX);
        param->setLabel(kParamNormalizeXLabel);
        param->setHint(kParamNormalizeXHint);
        param->setDefault(true);
        param->setEvaluateOnChange(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamSampleCurrent);
        param->setLabel(kParamSampleCurrentLabel);
        param->setHint(kParamSampleCurrentHint);
        if (page) {
            page->addChild(*param);
        }
    }
    // false on the hosts whose parametric suite is broken (Support, NatronGitHub/openfx#351): the
    // overlay still draws the samples there
    if (getImageEffectHostDescription()->supportsParametricParameter) {
        ParametricParamDescriptor* param = desc.defineParametricParam(kParamSamples);
        param->setLabel(kParamSamplesLabel);
        param->setHint(kParamSamplesHint);
        param->setDimension(kCurveNb);
        param->setDimensionLabel("red", 0);
        param->setDimensionLabel("green", 1);
        param->setDimensionLabel("blue", 2);
        const OfxRGBColourD red   = {0.711519527404004, 0.164533420851110, 0.164533420851110};
        const OfxRGBColourD green = {0., 0.546986106552894, 0.};
        const OfxRGBColourD blue  = {0.288480472595996, 0.288480472595996, 0.835466579148890};
        param->setUIColour(0, red);
        param->setUIColour(1, green);
        param->setUIColour(2, blue);
        param->setRange(0., 1.);
        param->getPropertySet().propSetInt(kOfxParamPropEvaluateOnChange, 0, 0); // the output doesn't depend on it
        if (page) {
            page->addChild(*param);
        }
        BooleanParamDescriptor* normalized = desc.defineBooleanParam(kParamSamplesNormalized);
        normalized->setDefault(true); // Normalize X's
        normalized->setIsSecret(true);
        normalized->setEvaluateOnChange(false);
        normalized->setAnimates(false);
    }
}

ImageEffect*
SamplerPluginFactory::createInstance(OfxImageEffectHandle handle,
                                     ContextEnum /*context*/)
{
    return new SamplerPlugin(handle);
}

static SamplerPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
