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
 * The host side of GodRays 2's GPU kernels (GodRaysKernels.h): their parameter blocks, from the plan of the passes
 * (GodRaysPasses.h), and the bands of the launches. Needs no GPU backend, so that the functional test
 * tests/godrays/functional/gpu_kernels.cpp runs the kernels, built as C++, with the blocks of the render.
 */

#ifndef OFXMISC_GODRAYSGPU_H
#define OFXMISC_GODRAYSGPU_H

#include <algorithm>
#include <cmath>
#include <cstddef> // offsetof
#include <vector>

#include "ofxsCoords.h"
#include "ofxsGPUTransform.h"
#include "ofxsMaskMix.h"

#include "GodRaysPasses.h"
#include "GodRaysGPUParams.h"

namespace OFX {
namespace GodRaysPasses {

static_assert(sizeof(GodRaysGPUColor) == 48 && offsetof(GodRaysGPUColor, e) == 32, "GodRaysGPUColor layout");
static_assert(sizeof(GodRaysGPUImage0Params) == 548 && offsetof(GodRaysGPUImage0Params, t) == 16 &&
              offsetof(GodRaysGPUImage0Params, transformed) == 496 && offsetof(GodRaysGPUImage0Params, color) == 500,
              "GodRaysGPUImage0Params layout");
static_assert(sizeof(GodRaysGPUPassParams) == 616 && offsetof(GodRaysGPUPassParams, t) == 16 &&
              offsetof(GodRaysGPUPassParams, tbox) == 496 && offsetof(GodRaysGPUPassParams, rows) == 524 &&
              offsetof(GodRaysGPUPassParams, slope) == 528 && offsetof(GodRaysGPUPassParams, color) == 568,
              "GodRaysGPUPassParams layout");
static_assert(sizeof(GodRaysGPUOutputParams) == 228 && offsetof(GodRaysGPUOutputParams, box) == 144 &&
              offsetof(GodRaysGPUOutputParams, hasImage) == 160 && offsetof(GodRaysGPUOutputParams, process) == 172 &&
              offsetof(GodRaysGPUOutputParams, mm) == 188,
              "GodRaysGPUOutputParams layout");

inline OfxsGPUWindow
godRaysGPUWindow(const OfxRectI& r)
{
    return OfxsGPUWindow{ r.x1, r.y1, r.x2, r.y2 };
}

/// The color factors k of the n channels, as mantissas and powers of two: a ratio of colors may be beyond the float
/// range, where its product with a sample isn't
inline GodRaysGPUColor
godRaysGPUColorOf(const double* k,
                  int n)
{
    GodRaysGPUColor r = {};
    for (int c = 0; c < n; ++c) {
        int e = 0;
        const double m = std::isfinite(k[c]) ? std::frexp(k[c], &e) : k[c];
        if ( std::isfinite(m) ) {
            ofxsGPUSplitDouble(m, r.m + 2 * c);
        } else {
            r.m[2 * c] = (float)m;
        }
        r.e[c] = e;
    }

    return r;
}

/// godRaysGPUImage0 over region, as godRaysFillImage0 (color0 has the n channels of the images)
inline GodRaysGPUImage0Params
godRaysGPUImage0Params(const Image& src,
                       const OfxsGPUImageDesc& srcDesc,
                       const OfxsGPUImageDesc& imgDesc,
                       const OfxRectI& region,
                       bool srcTransformed,
                       const Matrix3x3& srcInv,
                       FilterEnum filter,
                       bool deringing,
                       bool blackOutside,
                       const double* color0)
{
    GodRaysGPUImage0Params q = {};
    q.t.srcDesc = srcDesc;
    q.t.dstDesc = imgDesc;
    q.t.bounds = godRaysGPUWindow( src.getBounds() );
    ofxsGPUTransformParamsSet(q.t, srcInv, region, filter, blackOutside, deringing, false);
    q.transformed = srcTransformed ? 1 : 0;
    q.color = godRaysGPUColorOf(color0, imgDesc.nComponents);

    return q;
}

/// The axes of a pass with the inverse transform H, which are the same at every pixel (godRaysSample)
struct GodRaysGPUPassAxes
{
    bool rows; // whether the taps along the source's axis are along its rows
    double slope; // of the line of the taps across, which moves by slope pixels per pixel along the axis
    double widthAlong; // the widths of the filter
    double widthAcross;
};

inline GodRaysGPUPassAxes
godRaysGPUPassAxes(const Matrix3x3& H,
                   FilterEnum filter)
{
    GodRaysGPUPassAxes a;
    a.rows = !( std::abs( H(0,0) ) < std::abs( H(1,0) ) );
    const double along = a.rows ? H(0,0) : H(1,0);
    a.slope = (along != 0.) ? (a.rows ? H(1,0) : H(0,0)) / along : 0.;
    if ( !std::isfinite(a.slope) ) {
        a.slope = 0.;
    }
    // (godRaysBoxTaps and ofxsFilterPrefilterClampWidth)
    const auto width = [filter](double j) {
        const double w = std::abs(j);
        if (filter != eFilterBox) {
            return ofxsFilterPrefilterClampWidth(w);
        }

        return (w > 0.) ? (std::min)(w, kOfxsFilterPrefilterMaxWidth) : 0.;
    };
    a.widthAlong = width(along);
    a.widthAcross = width( a.rows ? H(1,1) : H(0,1) );

    return a;
}

/// The most taps that a pixel of a pass reads from the transformed image: 2 r w + 2 along each axis, for a filter of
/// radius r widened by w (Impulse reads one)
inline double
godRaysGPUPixelTaps(const GodRaysGPUPassAxes& a,
                    FilterEnum filter)
{
    if (filter == eFilterImpulse) {
        return 1.;
    }
    const double r = (filter == eFilterBox) ? 0.5 : ofxsFilterRadius(filter);

    return (2. * r * a.widthAlong + 2.) * (2. * r * a.widthAcross + 2.);
}

/// The taps that one launch of a pass may read. The longest launches (Mitchell, Deringing and a rotation, at the cost
/// cap below) take about 0.1 s on an Apple M5 Pro (Metal) and up to 0.3 s on an NVIDIA Tesla T4 (OpenCL) (2026-12-31).
/// Windows resets a GPU after 2 s by default: by these times, one about 20 times slower than the M5 Pro, or 7 times
/// slower than the T4, could reach that (an estimate, no such GPU was measured). A smaller budget would hardly help: a
/// launch needs thousands of pixels to fill the GPU, and a pixel can't be split. On the T4, going from 2^28 to 2^27
/// made these launches only about a tenth shorter, and their renders up to 1.7 times longer
constexpr double kGodRaysGPULaunchTaps = 134217728.; // 2^27
/// The cost cap (GodRaysPlugin::renderGPU): a render with a pass whose pixels read more taps than this renders on the
/// CPU, which is as fast there as the GPU on the M5 Pro (8 threads). A launch then has room for at least 2^12 pixels to
/// share its taps
constexpr double kGodRaysGPUMaxPixelTaps = 32768.; // 2^15

/// Whether the passes of plan are under the cost cap
inline bool
godRaysGPUCanRender(const GodRaysPlan& plan,
                    FilterEnum filter)
{
    for (std::size_t i = 0; i < plan.inv.size(); ++i) {
        if ( plan.invOk[i] && plan.readOk[i] &&
             (godRaysGPUPixelTaps(godRaysGPUPassAxes(plan.inv[i], filter), filter) > kGodRaysGPUMaxPixelTaps) ) {
            return false;
        }
    }

    return true;
}

/// godRaysGPUPass for the pass i of plan (whose boxes and regions aren't empty), from the buffer imgDesc to nextDesc,
/// as godRaysPass: ratio has the n channels
inline GodRaysGPUPassParams
godRaysGPUPassParams(const GodRaysPlan& plan,
                     int i,
                     const OfxsGPUImageDesc& imgDesc,
                     const OfxsGPUImageDesc& nextDesc,
                     FilterEnum filter,
                     bool deringing,
                     bool blackOutside,
                     bool max,
                     const double* ratio)
{
    GodRaysGPUPassParams q = {};
    const Matrix3x3& H = plan.inv[i];
    q.t.srcDesc = imgDesc;
    q.t.dstDesc = nextDesc;
    q.t.bounds = godRaysGPUWindow(plan.regions[i]);
    ofxsGPUTransformParamsSet(q.t, H, plan.regions[i + 1], filter, !plan.edges[i], deringing && ofxsFilterUsesClamp(filter), false);
    q.t.rod = godRaysGPUWindow(plan.boxes[i]);
    q.tbox = godRaysGPUWindow(plan.tboxes[i]);
    q.blackOutside = blackOutside ? 1 : 0;
    q.samples = (plan.invOk[i] && plan.readOk[i]) ? 1 : 0;
    q.isMax = max ? 1 : 0;
    const GodRaysGPUPassAxes a = godRaysGPUPassAxes(H, filter);
    const double wa = a.widthAlong, wc = a.widthAcross;
    q.rows = a.rows ? 1 : 0;
    ofxsGPUSplitDouble(a.slope, q.slope);
    ofxsGPUSplitDouble(wa, q.widthAlong);
    ofxsGPUSplitDouble(wc, q.widthAcross);
    ofxsGPUSplitDouble( (wa > 0.) ? 1. / wa : 0., q.invWidthAlong );
    ofxsGPUSplitDouble( (wc > 0.) ? 1. / wc : 0., q.invWidthAcross );
    q.color = godRaysGPUColorOf(ratio, imgDesc.nComponents);

    return q;
}

/// godRaysGPUOutput, as godRaysWriteOutput: the last image imgDesc, of the box box (hasImage: neither is empty)
inline GodRaysGPUOutputParams
godRaysGPUOutputParams(const GodRaysRenderParams& p,
                       bool hasImage,
                       const OfxRectI& box,
                       const OfxsGPUImageDesc& imgDesc,
                       const OfxsGPUImageDesc& srcDesc,
                       const OfxsGPUImageDesc& maskDesc,
                       const OfxsGPUImageDesc& dstDesc,
                       const OfxsProcessChannels& process)
{
    GodRaysGPUOutputParams q = {};
    const int n = dstDesc.nComponents;
    q.imgDesc = imgDesc;
    q.srcDesc = srcDesc;
    q.maskDesc = maskDesc;
    q.dstDesc = dstDesc;
    q.box = godRaysGPUWindow(box);
    q.hasImage = hasImage ? 1 : 0;
    q.blackOutside = p.blackOutside ? 1 : 0;
    q.clipNegative = p.clipNegative ? 1 : 0;
    // (ofxsCopyBackUnprocessedChannels: Alpha is A, and an XY image is processed whole)
    const bool rgba[4] = { process.r, process.g, process.b, process.a };
    for (int c = 0; c < 4; ++c) {
        q.process[c] = ( (n == 2) || (n == 1 ? process.a : rgba[c]) ) ? 1 : 0;
    }
    q.mm.premultRule = OFXS_GPU_PREMULT_RULE_LEGACY;
    q.mm.domask = p.doMasking ? 1 : 0;
    q.mm.maskInvert = p.maskInvert ? 1 : 0;
    q.mm.maskFringe = p.maskFringe ? 1 : 0;
    q.mm.maskClamp = (int)p.maskClamp;
    q.mm.mixClamp = OFXS_GPU_MIX_CLAMP;
    q.mm.mix = (float)p.mix;

    return q;
}

/// The bands of the launches of the pass i of plan (its parameters q), over its region, each reading at most budget taps
/// (ofxsGPUTransformBandsOf). A pixel reads one tap of its own, and where the transformed image is sampled (everywhere,
/// or in its box with Black Outside), godRaysGPUPixelTaps. A tap costs about the same with every filter, 1.4 times more
/// where the taps across are laid out again for each tap along (a slope), and 1.25 times more with Deringing, which are
/// left out: the budget has room for them
inline std::vector<OfxRectI>
godRaysGPUPassBands(const GodRaysPlan& plan,
                    int i,
                    const GodRaysGPUPassParams& q,
                    double budget)
{
    const OfxRectI& region = plan.regions[i + 1];
    const FilterEnum filter = static_cast<FilterEnum>(q.t.filter);
    const double sample = godRaysGPUPixelTaps(godRaysGPUPassAxes(plan.inv[i], filter), filter);
    const double width = (double)region.x2 - region.x1;
    const double sampled = !q.blackOutside ? width :
                           (std::max)( 0., (double)(std::min)(region.x2, q.tbox.x2) - (std::max)(region.x1, q.tbox.x1) );
    std::vector<OfxRectI> bands;
    // the mean of a row's pixels bounds a band of whole rows, but not a piece of a row: a row that needs splitting takes
    // the taps of a sampled pixel for each
    const double mean = 1. + sample * sampled / width;
    ofxsGPUTransformBandsOf(region, budget, HUGE_VAL, [&](int y) {
        const bool in = q.samples && ( !q.blackOutside || ( (q.tbox.y1 <= y) && (y < q.tbox.y2) ) );

        return !in ? 1. : (mean * width <= budget) ? mean : 1. + sample;
    }, &bands);

    return bands;
}

/// The bounding box of the regions of plan, over which the two buffers of the GPU render's images are allocated
inline OfxRectI
godRaysGPUImageBounds(const GodRaysPlan& plan)
{
    OfxRectI r = plan.regions[0];
    for (const OfxRectI& region : plan.regions) {
        Coords::rectBoundingBox(r, region, &r);
    }

    return r;
}

} // namespace GodRaysPasses
} // namespace OFX

#endif // OFXMISC_GODRAYSGPU_H
