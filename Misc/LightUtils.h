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
 * The code shared by the light plug-ins (Glint, GodRays, Flare and Sparkles): a loop over the rows of a region,
 * split over the host's threads, the colors that go geometrically from one color towards another (Glint and
 * GodRays), and the visibility mask of Flare and Sparkles (its choice of channel, and the weighted mean of that
 * channel around the light).
 */

#ifndef openfx_misc_LightUtils_h
#define openfx_misc_LightUtils_h

#include <cassert>
#include <cfloat>
#include <cmath>
#include <algorithm>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsCurves.h" // ofxsCurveInUnit
#include "ofxsMacros.h" // OVERRIDE, FINAL
#include "ofxsMultiThread.h"

namespace OFX {
namespace LightUtils {

// Runs f(y1, y2) on the rows [y1, y2) of [rowBegin, rowEnd), split over the host's threads
template <class F>
class Rows
    : public MultiThread::Processor
{
public:
    Rows(int rowBegin,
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

// f(y1, y2) on the rows [rowBegin, rowEnd), one range of rows per thread, at most one thread per row
template <class F>
void
forRows(int rowBegin,
        int rowEnd,
        const F& f)
{
    if (rowBegin >= rowEnd) {
        return;
    }
    Rows<F> rows(rowBegin, rowEnd, f);
    rows.multiThread( (unsigned int)(std::min)(rowEnd - rowBegin, (int)MultiThread::getNumCPUs()) );
}

// The color at the amount t (from 0, From Color, towards 1, To Color) of a geometric progression from From Color
// towards To Color, for one component, in the space of each component raised to the power Gamma, where each color
// is at least 0.001: Gamma only sets the floor of the colors, 0.001^(1/Gamma) (1e-3 for Gamma 1, 0.0316 for Gamma 2),
// and 0 for a Gamma of 0 or less (the limit as Gamma tends to 0). The colors of the rays of Glint (Gamma 1) and of
// the intermediate images of GodRays.
inline double
geometricColor(double fromColor,
               double toColor,
               double g,
               double t)
{
    // the floor of the colors (0 when it underflows, for a Gamma below about 0.01)
    const double floorColor = (g > 0.) ? std::pow(0.001, 1. / g) : 0.;
    // (written so that a NaN color gives the floor)
    const double col1 = (fromColor > floorColor) ? fromColor : floorColor;
    const double col2 = (toColor > floorColor) ? toColor : floorColor;
    if ( (col1 == col2) || (t == 0.) ) {
        return col1;
    }
    if (col1 <= 0.) {
        return 0.; // col1^(1 - t) with t < 1
    }
    const double col = col1 * std::pow(col2 / col1, t);
    if ( !(col < DBL_MAX) ) {
        // col2 / col1 overflowed (a huge To Color over a small From Color)
        return std::pow(col1, 1. - t) * std::pow(col2, t);
    }

    return col;
}

// The visibility mask of Flare and Sparkles: the channel of the input whose mean around the light multiplies the
// effect (its options, in this order)
#define kParamVisMaskLabel "Mask"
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

// Defines the choice of the visibility mask's channel, named name, None by default
inline void
defineVisMaskChoice(ImageEffectDescriptor& desc,
                    PageParamDescriptor* page,
                    const char* name,
                    const char* hint)
{
    ChoiceParamDescriptor* param = desc.defineChoiceParam(name);
    param->setLabel(kParamVisMaskLabel);
    param->setHint(hint);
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

// The index of the channel of the visibility mask choice in a pixel of nComponents components (1: alpha, 3: RGB,
// 4: RGBA), or -1 if there is no channel to read, *constantMask then being the mask: 1 for None and for alpha in an
// image without alpha (it is opaque), 0 for R, G or B in an Alpha image
inline int
visMaskChannel(int choice,
               int nComponents,
               double* constantMask)
{
    int c = -1;
    if (nComponents == 1) {
        c = (choice == (int)VisMaskEnum::eVisMaskA) ? 0 : -1;
    } else if ( (choice >= (int)VisMaskEnum::eVisMaskR) && (choice <= (int)VisMaskEnum::eVisMaskB) ) {
        c = choice - (int)VisMaskEnum::eVisMaskR;
    } else if ( (choice == (int)VisMaskEnum::eVisMaskA) && (nComponents == 4) ) {
        c = 3;
    }
    if (c < 0) {
        *constantMask = ( (choice == (int)VisMaskEnum::eVisMaskNone) || (choice == (int)VisMaskEnum::eVisMaskA) ) ? 1. : 0.;
    }

    return c;
}

// The weight of the visibility mask at the distance d from the light, along x or along y, with the radius r (in
// pixels): 1 - (3 t^2 - 2 t^3), one minus the smoothstep of t = |d| / r, for |d| < r, whose integral over (-r, r) is
// r. The reference host's renders of impulse masks match it at Mask Blurs of 2, 4, 8 and 16 pixels for Flare (other
// blurs: Flare.md) and of 2 to 8 pixels for Sparkles.
inline double
maskWeight(double d,
           double r)
{
    const double t = std::abs(d) / r;
    if ( !(t < 1.) ) {
        return 0.;
    }

    return 1. - ofxsCurveInUnit(OfxsCurveEnum::eSmooth, t);
}

// The weights of the visibility mask along one axis, around l with radius r (in pixels): maskWeight for |d| < r, d
// from l to the pixel centers (the nearest pixel alone if no center is within r). w holds the weights of the pixels
// from lo, within the image's [b1, b2); total is their sum over the whole axis (outside the image too, where the
// mask is black), in closed form when the box is too large to sum.
struct MaskAxis
{
    int lo = 0;
    std::vector<double> w;
    double total = 0.;
};

inline void
maskAxis1D(double l,
           double r,
           int b1,
           int b2,
           MaskAxis* a)
{
    // the pixels whose centers can be within r of l (doubles: l and r may be of any size)
    const double x1 = std::floor(l - r), x2 = std::ceil(l + r);
    const double kSumMax = 1 << 22; // (the sum of more weights is the integral, r, within rounding)
    a->total = 0.;
    if ( (std::abs(x1) < 1e15) && (std::abs(x2) < 1e15) && (x2 - x1 <= kSumMax) ) {
        for (double x = x1; x <= x2; x += 1.) {
            a->total += maskWeight(std::abs(x + 0.5 - l), r);
        }
    } else {
        a->total = r;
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
            a->w.push_back( maskWeight(std::abs(x + 0.5 - l), r) );
        }
    }
}

// The mean of the channel c of src around (lx, ly), weighted by maskWeight along x (radius rx) and along y (radius ry),
// black outside the image; with a radius of 0, the pixel at (lx, ly). Separable: the weights are computed once per
// axis and only the pixels where the box meets the image are read, checking abort() once per row (0 if aborted).
template <class PIX, int nComponents, int maxValue>
double
maskMean(const ImageEffect& effect,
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
    MaskAxis ax, ay;
    maskAxis1D(lx, rx, b.x1, b.x2, &ax);
    maskAxis1D(ly, ry, b.y1, b.y2, &ay);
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
} // namespace LightUtils
} // namespace OFX

#endif // openfx_misc_LightUtils_h
