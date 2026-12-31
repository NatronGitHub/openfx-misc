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
 * The stages of GodRays 2's render on the CPU (GodRays.md): the colors and the plan of the passes, the image 0, the
 * passes and the output, which GodRaysPlugin::renderRecursive() runs in that order.
 */

#ifndef OFXMISC_GODRAYSPASSES_H
#define OFXMISC_GODRAYSPASSES_H

#include <algorithm>
#include <array>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <cmath>
#include <vector>

#include "ofxsCoords.h"
#include "ofxsFilter.h"
#include "ofxsForRows.h"
#include "ofxsImageEffect.h"
#include "ofxsMaskMix.h"
#include "ofxsMatrix2D.h"
#include "ofxsRGBAProcessing.h" // ofxsCopyBackUnprocessedChannels

#include "GodRaysSample.h"
#include "LightUtils.h" // LightUtils::geometricColor

namespace OFX {
namespace GodRaysPasses {

#ifdef GODRAYS_NK_COMPAT
// GODRAYS_NK_COMPAT (off by default, no build option sets it): with Black Outside, the tests/nuke reference renders
// of scales and rotations match a model in which each pass's transformed copy covers the transform of the previous
// image's box grown by this many pixels (the copy is black beyond it), the next image's box is the union of the
// two, and the previous image's edge pixels repeat over it: the source's edge pixels leak outside it, and back into
// the frame through the next passes. This build follows that model, which doesn't explain the renders of a
// translation without a rotation or a scale. GodRays.md ("Where the rays leave the image") describes it.
constexpr int kGodRaysCompatCopyMargin = 3;
#endif

// The color of the intermediate image at the amount t of the transform, from 0 (the identity, From Color) to
// t < 1, for one component (this matches the tests/nuke reference renders of a one-pixel dot along a ray): the
// colors go geometrically from From Color towards To Color, which the last transform doesn't reach, in the
// space of each component raised to the power Gamma, where each color is at least 0.001 (LightUtils::geometricColor).
inline double
godRaysColor(double fromColor,
             double toColor,
             double g,
             double t)
{
    return LightUtils::geometricColor(fromColor, toColor, g, t);
}

// An intermediate image of renderRecursive(): nComponents floats per pixel over the rectangle r (in pixels at
// the render scale), in the scale of PIX (as the filters' output, ofxsMaskMix's input)
template <int nComponents>
struct GodRaysBuffer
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
godRaysRectContains(const OfxRectI& r,
                    int x,
                    int y)
{
    return (r.x1 <= x) && (x < r.x2) && (r.y1 <= y) && (y < r.y2);
}

// The pixel of the rectangle b (not empty) nearest to (x, y): the edge pixels repeat beyond it
inline void
godRaysClampToRect(const OfxRectI& b,
                   int* x,
                   int* y)
{
    *x = (std::max)( b.x1, (std::min)(*x, b.x2 - 1) );
    *y = (std::max)( b.y1, (std::min)(*y, b.y2 - 1) );
}

// The bounding box, rounded out to pixels, of the rectangle r mapped by the matrix H (pixels to pixels), grown
// by mx and my pixels; false if a corner goes to infinity
inline bool
godRaysTransformRect(const Matrix3x3& H,
                     const OfxRectI& r,
                     int mx,
                     int my,
                     OfxRectI* out)
{
    double x1 = DBL_MAX, y1 = DBL_MAX, x2 = -DBL_MAX, y2 = -DBL_MAX;
    const double xs[2] = { (double)r.x1, (double)r.x2 };
    const double ys[2] = { (double)r.y1, (double)r.y2 };
    for (double cy : ys) {
        for (double cx : xs) {
            const double z = H(2,0) * cx + H(2,1) * cy + H(2,2);
            if ( !(z > 0.) ) {
                return false;
            }
            const double px = (H(0,0) * cx + H(0,1) * cy + H(0,2)) / z;
            const double py = (H(1,0) * cx + H(1,1) * cy + H(1,2)) / z;
            x1 = (std::min)(x1, px);
            y1 = (std::min)(y1, py);
            x2 = (std::max)(x2, px);
            y2 = (std::max)(y2, py);
        }
    }
    // far beyond any image: not representable in pixels
    const double lim = (double)(INT_MAX / 2);
    if ( !(std::abs(x1) < lim) || !(std::abs(y1) < lim) || !(std::abs(x2) < lim) || !(std::abs(y2) < lim) ) {
        return false;
    }
    out->x1 = (int)std::floor(x1) - mx;
    out->y1 = (int)std::floor(y1) - my;
    out->x2 = (int)std::ceil(x2) + mx;
    out->y2 = (int)std::ceil(y2) + my;

    return true;
}

// The kernel filter whose reach (its radius times the width clamped to at least 1) bounds the taps of
// godRaysSample for filter: Bilinear for Box (godRaysBoxTaps reaches w / 2 + 1/2, at most max(w, 1)), filter
// itself otherwise
constexpr FilterEnum
godRaysReachFilter(FilterEnum filter)
{
    return (filter == eFilterBox) ? eFilterBilinear : filter;
}

// Box's taps along one axis at the source coordinate f, for a footprint of width w: each pixel [i, i + 1) weighted
// by the length of the footprint [f - w/2, f + w/2] that covers it, normalised. The width is not widened to one
// pixel: magnified (w < 1), Box is sharper than Bilinear and softer than Impulse; scaled down, it is the box
// convolved with the pixel (a trapezoid), not Bilinear's widened tent. A width of 0 (or a NaN) takes the pixel that
// contains f, as Impulse. The pixels and the arguments are those of ofxsFilterPrefilterTaps (with its width cap).
inline bool
godRaysBoxTaps(double f,
               double w,
               bool blackOutside,
               int b1,
               int b2,
               int r1,
               int r2,
               OfxsFilterPrefilterTaps* taps)
{
    const double h = (w > 0.) ? 0.5 * (std::min)(w, kOfxsFilterPrefilterMaxWidth) : 0.;
    if ( !(h > 0.) ) {
        taps->k[0] = 1.;

        return ofxsFilterTapsNormalise(ofxsNearestPixel(f), 1, 1., blackOutside, b1, b2, r1, r2, taps);
    }
    const double lo = f - h;
    const double hi = f + h;
    const int i1 = ofxsFloorToPixel(lo);
    const int n = (std::min)( ofxsFloorToPixel(hi) - i1 + 1, OfxsFilterPrefilterTaps::capacity );
    double sum = 0.;
    for (int i = 0; i < n; ++i) {
        taps->k[i] = (std::max)( 0., (std::min)(hi, i1 + i + 1.) - (std::max)(lo, (double)(i1 + i)) );
        sum += taps->k[i];
    }

    return ofxsFilterTapsNormalise(i1, n, sum, blackOutside, b1, b2, r1, r2, taps);
}

// The projection of the rectangle r on the rectangle b: the pixels of b nearest to r (empty if either is empty)
inline OfxRectI
godRaysProject(const OfxRectI& r,
               const OfxRectI& b)
{
    if ( Coords::rectIsEmpty(r) || Coords::rectIsEmpty(b) ) {
        return OfxRectI{0, 0, 0, 0};
    }

    return OfxRectI{ (std::max)( b.x1, (std::min)(r.x1, b.x2 - 1) ), (std::max)( b.y1, (std::min)(r.y1, b.y2 - 1) ),
                     (std::min)( b.x2, (std::max)(r.x2, b.x1 + 1) ), (std::min)( b.y2, (std::max)(r.y2, b.y1 + 1) ) };
}

// The plan of renderRecursive() for one render window: the passes, and the region of each intermediate image to
// compute. getRegionsOfInterest() asks for the source region of image 0.
struct GodRaysPlan
{
    std::vector<Matrix3x3> inv; // the inverse transform of each pass (output to input pixels at the render scale)
    std::vector<char> invOk; // whether it is valid
    std::vector<char> edges; // whether its taps beyond the previous box read its edge (no Black Outside) or black
    std::vector<char> readOk; // whether the region it reads could be computed (else it samples nothing)
    std::vector<OfxRectI> boxes; // the bounding boxes of the images 0 to steps
    std::vector<OfxRectI> tboxes; // the boxes of the transformed images of the passes
    std::vector<OfxRectI> regions; // the region of each image 0 to steps to compute, within its box
};

// The boxes of the images, forwards from box0 (the source's), and the regions to compute, backwards from the
// render window: the pixels of each image that the next pass reads (its samples, plus the reach of the filter),
// projected on its box (beyond it, the next pass reads its edge pixels or black). plan has the passes
// (GodRaysPlugin::getPasses).
inline void
godRaysPlanRegions(FilterEnum filter,
                   bool blackOutside,
                   const OfxRectI& box0,
                   const OfxRectI& window,
                   GodRaysPlan* plan)
{
    const int steps = (int)plan->inv.size();
    plan->edges.assign(steps, 1);
    plan->readOk.assign(steps, 0);
    plan->boxes.assign(steps + 1, OfxRectI{0, 0, 0, 0});
    plan->tboxes.assign(steps, OfxRectI{0, 0, 0, 0});
    plan->regions.assign(steps + 1, OfxRectI{0, 0, 0, 0});
    plan->boxes[0] = box0;
    for (int i = 0; i < steps; ++i) {
        const OfxRectI& b = plan->boxes[i];
        plan->edges[i] = !blackOutside;
        Matrix3x3 fwd;
        OfxRectI tb = {0, 0, 0, 0};
#ifdef GODRAYS_NK_COMPAT
        const int m = blackOutside ? kGodRaysCompatCopyMargin : 0;
        const OfxRectI bt = { b.x1 - m, b.y1 - m, b.x2 + m, b.y2 + m };
#else
        const OfxRectI& bt = b;
#endif
        if ( plan->invOk[i] && !Coords::rectIsEmpty(b) && plan->inv[i].inverse(&fwd) &&
             godRaysTransformRect(fwd, bt, 0, 0, &tb) ) {
            plan->tboxes[i] = tb;
            Coords::rectBoundingBox(b, tb, &plan->boxes[i + 1]);
        } else {
            plan->boxes[i + 1] = b;
        }
    }
    plan->regions[steps] = godRaysProject(window, plan->boxes[steps]);
    for (int i = steps - 1; i >= 0; --i) {
        const OfxRectI& next = plan->regions[i + 1];
        OfxRectI need = next;
        if ( plan->invOk[i] && !Coords::rectIsEmpty(next) ) {
            // the taps of the filter (godRaysSample), beyond the pixel of the sample: its reach at the widest of its
            // widths, on the row and across it (the line across moves by at most one pixel per pixel along it)
            const Matrix3x3& H = plan->inv[i];
            const double w = (std::max)( (std::max)( std::abs( H(0,0) ), std::abs( H(0,1) ) ),
                                         (std::max)( std::abs( H(1,0) ), std::abs( H(1,1) ) ) );
            const double reach = ofxsFilterRadius( godRaysReachFilter(filter) ) * ofxsFilterPrefilterClampWidth(w);
            const int margin = (int)std::ceil(2. * reach) + 2;
            OfxRectI read;
            // (a corner of the region at infinity or beyond the int range: the pass samples nothing)
            if ( godRaysTransformRect(H, next, margin, margin, &read) ) {
                Coords::rectBoundingBox(need, read, &need);
                plan->readOk[i] = 1;
            }
        }
        plan->regions[i] = godRaysProject(need, plan->boxes[i]);
    }
}

// The largest radius of the kernels of godRaysSample: those of eFilterSetCubic (Cubic, Keys, Simon, Rifman,
// Mitchell, Parzen and Notch, radius 2; Bilinear for Box, 1)
constexpr int kGodRaysMaxRadius = ofxsFilterRadius(eFilterMitchell);
// godRaysSample: beyond this many pixels from the box, every tap of a sample is beyond it (the widest reach of a
// kernel, kGodRaysMaxRadius times the widest width, with room)
constexpr double kGodRaysFar = 4. * kGodRaysMaxRadius * kOfxsFilterPrefilterMaxWidth;

// A coordinate f far beyond [b1, b2) (where every tap is beyond it) moved by a whole number of pixels to just beyond
// it: the taps keep their weights and their values (the edge pixel, or black), and the pixel indices stay far from
// the int range limits
inline double
godRaysNearBox(double f,
               int b1,
               int b2)
{
    if (f > b2 + kGodRaysFar) {
        return f - std::floor( f - (b2 + kGodRaysFar) );
    }
    if (f < b1 - kGodRaysFar) {
        return f + std::floor( (b1 - kGodRaysFar) - f );
    }

    return f;
}

// A normalized weight of magnitude below this one is 0, and its pixel isn't read (godRaysPassTaps). At a zero of the
// filter's kernel (a tap at a whole number of widths, e.g. on the row of a Center at a pixel's centre), the computed
// weight is 0 or some rounding noise: up to about 1e-13 for coordinates of tens of pixels and 2e-10 at 32000. Reading
// the pixel or not would then depend on the rounding, and it matters where the pixel widens the range of Deringing, or
// is infinite or NaN. The threshold is well above that noise, and too small for the sum: a float rounds by up to 6e-8.
constexpr double kGodRaysMinWeight = 1e-8;

// The taps of godRaysSample at f for the derivative j along one axis, as indices from the start of [i1, i2) (the
// computed part of the image): clamped to it without Black Outside (edge; where they are beyond the box, the nearest
// pixel of [i1, i2) is the edge pixel of the box), and black beyond the box [b1, b2) (passed as the RoD). Box weights
// the pixels by their coverage (godRaysBoxTaps); the other filters are widened where j > 1 (ofxsFilterPrefilterTaps).
// The weights below kGodRaysMinWeight are 0.
template <FilterEnum filter>
bool
godRaysPassTaps(double f,
                double j,
                bool edge,
                int i1,
                int i2,
                int b1,
                int b2,
                OfxsFilterPrefilterTaps* t)
{
    bool taps;
    if constexpr (filter == eFilterBox) {
        taps = godRaysBoxTaps(f, j, !edge, i1, i2, b1, b2, t);
    } else {
        taps = ofxsFilterPrefilterTaps<filter>(f, ofxsFilterPrefilterClampWidth(j), !edge, i1, i2, b1, b2, t);
    }
    if (!taps) {
        return false;
    }
    for (int i = 0; i < t->n; ++i) {
        t->k[i] = (std::abs(t->k[i]) < kGodRaysMinWeight) ? 0. : t->k[i];
    }

    return true;
}

// The range of the values of one pass of godRaysSampleDeringing, per component
template <int nComponents>
struct GodRaysPassRange
{
    double lo[nComponents];
    double hi[nComponents];

    GodRaysPassRange()
    {
        std::fill(lo, lo + nComponents, HUGE_VAL);
        std::fill(hi, hi + nComponents, -HUGE_VAL);
    }

    void add(const double* v)
    {
        for (int c = 0; c < nComponents; ++c) {
            if (v[c] == v[c]) { // a NaN doesn't widen the range
                lo[c] = (std::min)(lo[c], v[c]);
                hi[c] = (std::max)(hi[c], v[c]);
            }
        }
    }

    void addZero()
    {
        const double zero[nComponents] = {};
        add(zero);
    }

    // v clamped to the range (ofxsFilterClampToPass: a NaN stays NaN, and an empty range clamps nothing)
    void clamp(double* v) const
    {
        for (int c = 0; c < nComponents; ++c) {
            v[c] = ofxsFilterClampToPass(v[c], lo[c], hi[c]);
        }
    }
};

// godRaysSample with Deringing: the taps ta along the line, then for each the taps across it, each pass clamped to
// the range of the values it read (see godRaysSample)
template <int nComponents, FilterEnum filter>
void
godRaysSampleDeringing(const GodRaysBuffer<nComponents>& I,
                       bool edge,
                       const OfxsFilterPrefilterTaps& ta,
                       double fa,
                       double fc,
                       double slope,
                       double jc,
                       bool rows,
                       int c1,
                       int c2,
                       int ci1,
                       int ci2,
                       double* out)
{
    GodRaysPassRange<nComponents> along; // the results across the line
    OfxsFilterPrefilterTaps tc;
    for (int i = 0; i < ta.n; ++i) {
        if (ta.k[i] == 0.) {
            continue;
        }
        double across[nComponents] = {};
        if ( !godRaysPassTaps<filter>(godRaysNearBox(fc + slope * (ta.first + i + 0.5 - fa), c1, c2), jc, edge, ci1, ci2, c1, c2, &tc) ) {
            along.addZero(); // no tap in the box: a 0 result

            continue;
        }
        GodRaysPassRange<nComponents> range; // the pixels read across the line
        for (int j = 0; j < tc.n; ++j) {
            if (tc.k[j] == 0.) {
                continue;
            }
            if ( (ta.index[i] < 0) || (tc.index[j] < 0) ) {
                range.addZero(); // black

                continue;
            }
            const int x = (rows ? ta.index[i] : tc.index[j]) + I.r.x1;
            const int y = (rows ? tc.index[j] : ta.index[i]) + I.r.y1;
            const float* p = I.at(x, y);
            double v[nComponents];
            for (int c = 0; c < nComponents; ++c) {
                v[c] = p[c];
                across[c] += tc.k[j] * v[c];
            }
            range.add(v);
        }
        range.clamp(across);
        along.add(across);
        for (int c = 0; c < nComponents; ++c) {
            out[c] += ta.k[i] * across[c];
        }
    }
    along.clamp(out);
}

// The value of the intermediate image I at (fx, fy) (pixel coordinates, the centre of pixel (0,0) is at (0.5,0.5)),
// sampled along the row of the output, as ofxsFilterInterpolate2DRows samples an image (J is the derivative of the
// sample position over the output position): the filter of the Filter parameter widened where the pass scales
// down, its kernel evaluated at the exact width and tap distance (ofxsFilterPrefilterTaps; the tests/nuke
// reference renders match filters read from a table of 1/64 pixel, which ofxsFilterRowsTaps copies, with its
// rounded widths: not used here).
// The rectangle box is where I is defined (I.r is the
// part of it that was computed, which holds every tap): beyond it, the taps are its edge pixels (edge) or black.
// Impulse takes the nearest pixel along the row, then on the line. Box weights each pixel by how much of the
// footprint (of the exact width along each axis, not widened to one pixel) covers it, in every pass
// (godRaysBoxTaps; ofxsFilterInterpolate2DRows supersamples Box, which it can't do on these images). With clamp
// (Deringing, FilterClampEnum::eFilterClampNegative), one pass at a time, as SupportExt's Rows: each sum across the
// line is clamped to the range of the pixels it read, then the sum along the line to the range of those results; a
// black tap counts as 0, a line with no tap in the box as a 0 result, and a NaN result stays NaN.
template <int nComponents, FilterEnum filter, bool clamp>
void
godRaysSample(const GodRaysBuffer<nComponents>& I,
              const OfxRectI& box,
              bool edge,
              double fx,
              double fy,
              double Jxx,
              double Jxy,
              double Jyx,
              double Jyy,
              double* out)
{
    std::fill(out, out + nComponents, 0.);
    if ( Coords::rectIsEmpty(I.r) || Coords::rectIsEmpty(box) || (fx != fx) || (fy != fy) ) {
        return;
    }
    const bool rows = !(std::abs(Jxx) < std::abs(Jyx));
    const double along = rows ? Jxx : Jyx;
    double slope = (along != 0.) ? (rows ? Jyx : Jxx) / along : 0.;
    if ( !std::isfinite(slope) ) {
        slope = 0.;
    }
    // along each axis, from the side of [b1, b2) and the part [i1, i2) of it in I.r
    const int a1 = rows ? box.x1 : box.y1, a2 = rows ? box.x2 : box.y2;
    const int c1 = rows ? box.y1 : box.x1, c2 = rows ? box.y2 : box.x2;
    const int ai1 = rows ? I.r.x1 : I.r.y1, ai2 = rows ? I.r.x2 : I.r.y2;
    const int ci1 = rows ? I.r.y1 : I.r.x1, ci2 = rows ? I.r.y2 : I.r.x2;
    const double fa = godRaysNearBox(rows ? fx : fy, a1, a2);
    const double fc = rows ? fy : fx;
    const double ja = std::abs(along);
    const double jc = std::abs(rows ? Jyy : Jxy);
    if (filter == eFilterImpulse) {
        const int ia = ofxsNearestPixel(fa);
        const int ic = ofxsNearestPixel( godRaysNearBox(fc + slope * (ia + 0.5 - fa), c1, c2) );
        if ( !edge && ( (ia < a1) || (ia >= a2) || (ic < c1) || (ic >= c2) ) ) {
            return;
        }
        int x = rows ? ia : ic;
        int y = rows ? ic : ia;
        godRaysClampToRect(box, &x, &y);
        const float* p = I.at(x, y);
        for (int c = 0; c < nComponents; ++c) {
            out[c] = p[c];
        }

        return;
    }
    OfxsFilterPrefilterTaps ta;
    OfxsFilterPrefilterTaps tc;
    if ( !godRaysPassTaps<filter>(fa, ja, edge, ai1, ai2, a1, a2, &ta) ) {
        return;
    }
    if constexpr (clamp) {
        godRaysSampleDeringing<nComponents, filter>(I, edge, ta, fa, fc, slope, jc, rows, c1, c2, ci1, ci2, out);

        return;
    }
    for (int i = 0; i < ta.n; ++i) {
        if (ta.k[i] == 0.) {
            continue;
        }
        if ( !godRaysPassTaps<filter>(godRaysNearBox(fc + slope * (ta.first + i + 0.5 - fa), c1, c2), jc, edge, ci1, ci2, c1, c2, &tc) ) {
            continue;
        }
        for (int j = 0; j < tc.n; ++j) {
            const double w = ta.k[i] * tc.k[j];
            if (w == 0.) {
                continue;
            }
            if ( (ta.index[i] < 0) || (tc.index[j] < 0) ) {
                continue; // black
            }
            const int x = (rows ? ta.index[i] : tc.index[j]) + I.r.x1;
            const int y = (rows ? tc.index[j] : ta.index[i]) + I.r.y1;
            const float* p = I.at(x, y);
            for (int c = 0; c < nComponents; ++c) {
                out[c] += w * p[c];
            }
        }
    }
} // godRaysSample

// The parameters of a GodRays 2 render (renderRecursive), read once at its time
struct GodRaysRenderParams
{
    bool invert = false;
    bool blackOutside = true; // this effect's, or the edge handling folded from upstream
    double mix = 1.;
    int steps = 0; // the number of passes (getRecursiveSteps)
    double fromColor[4] = {1., 1., 1., 1.};
    double toColor[4] = {1., 1., 1., 1.};
    double gamma[4] = {1., 1., 1., 1.};
    bool max = false;
    bool doMasking = false;
    bool maskInvert = false;
    bool maskFringe = false;
    MaskClampEnum maskClamp = MaskClampEnum::eMaskClampNone; // the mask clamp of the major version
    bool clipNegative = false; // Clamp of version 2 (eFilterClampNegative): the output is set to 0 where negative
};

// The colors of the passes (the fall-off from From Color towards To Color): color0, From Color's, multiplies the
// source (the image 0), and ratio[i], the ratio of the colors of the amounts 2^-(i+1) and 0, multiplies the
// transformed image of pass i. godRaysColor is geometric, so the products over the passes give the colors of the
// 2^Steps amounts k / 2^Steps. Without a pass (a Steps of 0 or less), the output is the source times From Color.
template <int nComponents>
void
godRaysPassColors(const GodRaysRenderParams& p,
                  double color0[nComponents],
                  std::vector<std::array<double, nComponents> >* ratio)
{
    ratio->assign( p.steps, std::array<double, nComponents>() );
    for (int c = 0; c < nComponents; ++c) {
        const int ci = (nComponents == 1) ? 3 : c; // an Alpha image takes the alpha color
        color0[c] = godRaysColor(p.fromColor[ci], p.toColor[ci], p.gamma[ci], 0.);
        for (int i = 0; i < p.steps; ++i) {
            const double col = godRaysColor( p.fromColor[ci], p.toColor[ci], p.gamma[ci], std::ldexp(1., -(i + 1)) );
            (*ratio)[i][c] = (color0[c] > 0.) ? col / color0[c] : 0.;
        }
    }
}

// The image 0 of the passes over the region img->r: the source times color0. Through a transform that the host
// attached to the source (srcTransformed, srcInv its inverse in pixels), the source is filtered over its footprint
// (godRaysSampleFootprint), as version 1 samples it (setupAndProcess); else its pixels are copied (black where the
// host gave smaller bounds than the RoI).
template <class PIX, int nComponents, FilterEnum filter, bool clamp>
void
godRaysFillImage0(ImageEffect& effect,
                  const Image& src,
                  bool srcTransformed,
                  const Matrix3x3& srcInv,
                  bool blackOutside,
                  const double color0[nComponents],
                  GodRaysBuffer<nComponents>* img)
{
    const OfxRectI r = img->r;
    if ( Coords::rectIsEmpty(r) ) {
        return;
    }
    const Image* s = &src;
    ofxsForRows(r.y1, r.y2, [&](int y1, int y2) {
        float tmpPix[nComponents];
        for (int y = y1; y < y2; ++y) {
            if ( effect.abort() ) {
                return;
            }
            for (int x = r.x1; x < r.x2; ++x) {
                float* p = img->at(x, y);
                if (srcTransformed) {
                    const double X = x + 0.5, Y = y + 0.5;
                    const double tx = srcInv(0,0) * X + srcInv(0,1) * Y + srcInv(0,2);
                    const double ty = srcInv(1,0) * X + srcInv(1,1) * Y + srcInv(1,2);
                    const double z = srcInv(2,0) * X + srcInv(2,1) * Y + srcInv(2,2);
                    if (z > 0.) {
                        godRaysSampleFootprint<PIX, nComponents, filter, clamp>(srcInv, x, y, tx, ty, z, s, blackOutside, tmpPix);
                    } else {
                        std::fill(tmpPix, tmpPix + nComponents, 0.f);
                    }
                } else {
                    const PIX* sp = (const PIX*)s->getPixelAddress(x, y);
                    for (int c = 0; c < nComponents; ++c) {
                        tmpPix[c] = sp ? (float)sp[c] : 0.f;
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    p[c] = (float)(color0[c] * tmpPix[c]);
                }
            }
        }
    });
}

// Pass i of renderRecursive: next (over its region) is the average, or with Max the maximum, of the previous image
// img and of img transformed by the pass's inverse transform (godRaysSample) times its color ratio k. With Black
// Outside, each term is black beyond its box (img's box, and the box of the transformed copy); without, the edge
// pixels of img's box repeat. GODRAYS_NK_COMPAT: img's edge pixels repeat over the next box with Black Outside too,
// and the copy's box is grown (kGodRaysCompatCopyMargin).
template <int nComponents, FilterEnum filter, bool clamp>
void
godRaysPass(ImageEffect& effect,
            const GodRaysPlan& plan,
            int i,
            const double* k,
            bool blackOutside,
            bool max,
            const GodRaysBuffer<nComponents>& img,
            GodRaysBuffer<nComponents>* next)
{
    const OfxRectI r = next->r;
    const OfxRectI b = plan.boxes[i];
    const OfxRectI tb = plan.tboxes[i];
    const bool sampleOk = plan.invOk[i] && plan.readOk[i] && !Coords::rectIsEmpty(b) && !Coords::rectIsEmpty(img.r);
    const Matrix3x3 H = plan.inv[i];
    const bool edge = plan.edges[i];
    ofxsForRows(r.y1, r.y2, [&](int y1, int y2) {
        double s[nComponents];
        for (int y = y1; y < y2; ++y) {
            if ( effect.abort() ) {
                return;
            }
            for (int x = r.x1; x < r.x2; ++x) {
                float* p = next->at(x, y);
                // the previous image (black outside its box with Black Outside, else its edge)
                double a[nComponents] = {};
#ifdef GODRAYS_NK_COMPAT
                const bool readA = true; // its edge pixels repeat over the next box
#else
                const bool readA = !blackOutside || godRaysRectContains(b, x, y);
#endif
                if ( !Coords::rectIsEmpty(b) && !Coords::rectIsEmpty(img.r) && readA ) {
                    int ax = x, ay = y;
                    godRaysClampToRect(b, &ax, &ay);
                    const float* q = img.at(ax, ay);
                    for (int c = 0; c < nComponents; ++c) {
                        a[c] = q[c];
                    }
                }
                // the transformed image (black outside its box with Black Outside)
                bool sampled = false;
                if ( sampleOk && ( !blackOutside || godRaysRectContains(tb, x, y) ) ) {
                    const double X = x + 0.5, Y = y + 0.5;
                    const double z = H(2,0) * X + H(2,1) * Y + H(2,2);
                    if (z > 0.) {
                        godRaysSample<nComponents, filter, clamp>( img, b, edge, (H(0,0) * X + H(0,1) * Y + H(0,2)) / z,
                                                                  (H(1,0) * X + H(1,1) * Y + H(1,2)) / z,
                                                                  H(0,0), H(0,1), H(1,0), H(1,1), s );
                        sampled = true;
                    }
                }
                if (!sampled) {
                    std::fill(s, s + nComponents, 0.);
                }
                for (int c = 0; c < nComponents; ++c) {
                    const double t = k[c] * s[c];
                    p[c] = (float)( max ? (std::max)(a[c], t) : 0.5 * (a[c] + t) );
                }
            }
        }
    });
}

// The output of renderRecursive: the last image img over the render window (black beyond its box with Black
// Outside, else its edge pixels), masked and mixed with the source, the unprocessed channels being the source's
template <class PIX, int nComponents, int maxValue>
void
godRaysWriteOutput(ImageEffect& effect,
                   const GodRaysRenderParams& p,
                   const OfxRectI& window,
                   const OfxRectI& box,
                   const GodRaysBuffer<nComponents>& img,
                   const Image* s,
                   const Image* m,
                   const OfxsProcessChannels& process,
                   Image* dst)
{
    ofxsForRows(window.y1, window.y2, [&](int y1, int y2) {
        float tmpPix[nComponents];
        for (int y = y1; y < y2; ++y) {
            if ( effect.abort() ) {
                return;
            }
            PIX* dstPix = (PIX*)dst->getPixelAddress(window.x1, y);
            if (!dstPix) {
                continue;
            }
            for (int x = window.x1; x < window.x2; ++x, dstPix += nComponents) {
                if ( !Coords::rectIsEmpty(box) && !Coords::rectIsEmpty(img.r) && ( !p.blackOutside || godRaysRectContains(box, x, y) ) ) {
                    int ix = x, iy = y;
                    godRaysClampToRect(box, &ix, &iy);
                    const float* q = img.at(ix, iy);
                    std::copy(q, q + nComponents, tmpPix);
                    if (p.clipNegative) {
                        ofxsFilterClipNegative(tmpPix, nComponents);
                    }
                } else {
                    std::fill(tmpPix, tmpPix + nComponents, 0.f);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, s, p.doMasking, m, (float)p.mix, p.maskInvert, dstPix, p.maskFringe,
                                                              p.maskClamp);
                if ( !ofxsProcessChannelsAll(process, nComponents) ) {
                    ofxsCopyBackUnprocessedChannels<PIX, nComponents>(s ? static_cast<const PIX*>( s->getPixelAddress(x, y) ) : nullptr, dstPix, process);
                }
            }
        }
    });
}

// The image 0, the passes and the output on the CPU, over window: plan is that of the window, and color0 and ratio the
// colors of godRaysPassColors. Without a source image (src NULL), plan has no pass, and the output is black, masked and
// mixed.
template <class PIX, int nComponents, int maxValue, FilterEnum filter, bool clamp>
void
godRaysRenderPasses(ImageEffect& effect,
                    const GodRaysRenderParams& p,
                    const GodRaysPlan& plan,
                    const OfxRectI& window,
                    bool srcTransformed,
                    const Matrix3x3& srcInv,
                    const double color0[nComponents],
                    const std::vector<std::array<double, nComponents> >& ratio,
                    const Image* src,
                    const Image* mask,
                    const OfxsProcessChannels& process,
                    Image* dst)
{
    const int passes = (int)plan.inv.size(); // Steps, or none without a source
    GodRaysBuffer<nComponents> img;
    img.allocate(plan.regions[0]);
    if (src) {
        godRaysFillImage0<PIX, nComponents, filter, clamp>(effect, *src, srcTransformed, srcInv, p.blackOutside, color0, &img);
    }
    for (int i = 0; i < passes; ++i) {
        if ( effect.abort() ) {
            return;
        }
        GodRaysBuffer<nComponents> next;
        next.allocate(plan.regions[i + 1]);
        godRaysPass<nComponents, filter, clamp>(effect, plan, i, ratio[i].data(), p.blackOutside, p.max, img, &next);
        img.px.swap(next.px);
        img.r = next.r;
    }
    if ( effect.abort() ) {
        return;
    }
    godRaysWriteOutput<PIX, nComponents, maxValue>(effect, p, window, plan.boxes[passes], img, src, mask, process, dst);
}

// The box of the image 0 of the passes: the source's RoD, or, through a transform that the host attached to the
// source, the box of its image (the RoD of the output if a corner goes behind the camera or beyond the int range);
// *srcInv is then the inverse of that transform (pixels), and *srcTransformed true
inline OfxRectI
godRaysSourceBox(const Image& src,
                 const Image& dst,
                 Matrix3x3* srcInv,
                 bool* srcTransformed)
{
    const OfxRectI& rod = src.getRegionOfDefinition();
    OfxRectI box0 = rod;
    *srcTransformed = false;
    if ( !src.getTransformIsIdentity() ) {
        double t[9];
        src.getTransform(t);
        const Matrix3x3 srcMat(t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8]);
        if ( srcMat.inverse(srcInv) ) {
            *srcTransformed = true;
            if ( !godRaysTransformRect(srcMat, rod, 0, 0, &box0) ) {
                box0 = dst.getRegionOfDefinition();
            }
        } else {
            box0 = OfxRectI{0, 0, 0, 0};
        }
    }

    return box0;
}

} // namespace GodRaysPasses
} // namespace OFX

#endif // OFXMISC_GODRAYSPASSES_H
