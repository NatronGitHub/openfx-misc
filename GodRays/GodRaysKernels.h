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
 * The GPU kernels of GodRays 2 (GodRays.md, "On the GPU"), in SupportExt's kernel dialect (SupportExt/doc/gpu-layer.md):
 * the twins of godRaysFillImage0, godRaysPass and godRaysWriteOutput (GodRaysPasses.h). The images are in the scale of
 * the source's samples, as on the CPU. The arithmetic: positions, widths and sums in float-float, weights in float,
 * one rounding of each stored value; each sum has the NaN or infinity of the CPU's sum of doubles (OfxsGPUExactSum).
 */

#ifndef OFXMISC_GODRAYSKERNELS_H
#define OFXMISC_GODRAYSKERNELS_H

#include "ofxsGPUDialect.h"
#include "ofxsGPUParams.h"
#include "ofxsGPUPixel.h"
#include "ofxsGPUMaskMix.h"
#include "ofxsGPUResample.h"
#include "GodRaysGPUParams.h"

// The scale of the sums' values, exact, so that sums and averages beyond the float range don't overflow
#define GODRAYS_GPU_SCALE 0.125f
// the taps of the widest kernel: 2 R w + 2 for the radius R = 2 of the (B, C) filters and the width w = 64
#define GODRAYS_GPU_MAX_TAPS 258
// kGodRaysFar (GodRaysPasses.h)
#define GODRAYS_GPU_FAR 512.f
// kGodRaysMinWeight (GodRaysPasses.h)
#define GODRAYS_GPU_MIN_WEIGHT 1e-8f

OFXS_GPU_FUNC OfxsGPUFF
godRaysGPUPair(OFXS_GPU_CONSTANT const float* p)
{
    return ofxsGPUMakeFF(p[0], p[1]);
}

// v 2^e, by exact products (up to the overflow, and to an underflow, which is below the absolute tolerance)
OFXS_GPU_FUNC OfxsGPUFF
godRaysGPULdexp(OfxsGPUFF v,
                int e)
{
    while (e > 0 && v.hi != 0.f && isfinite(v.hi)) {
        const int k = ofxsGPUMinI(e, 30);
        v = ofxsGPUFFScale( v, (float)(1 << k) );
        e -= k;
    }
    while (e < 0 && v.hi != 0.f && isfinite(v.hi)) {
        const int k = ofxsGPUMinI(-e, 30);
        v = ofxsGPUFFScale( v, 1.f / (float)(1 << k) );
        e += k;
    }

    return v;
}

// The color factor of channel c times v (a scaled finite value, or infinite or NaN), as a value of the same kind:
// infinite beyond the float range
OFXS_GPU_FUNC OfxsGPUFF
godRaysGPUTimesColor(OFXS_GPU_CONSTANT const GodRaysGPUColor* k,
                     int c,
                     OfxsGPUFF v)
{
    const OfxsGPUFF m = ofxsGPUMakeFF(k->m[2 * c], k->m[2 * c + 1]);

    if ( !isfinite(v.hi) || !isfinite(m.hi) ) {
        return ofxsGPUMakeFF(m.hi * v.hi, 0.f);
    }
    const OfxsGPUFF r = godRaysGPULdexp(ofxsGPUFFMul(m, v), k->e[c]);

    return isfinite(r.hi) ? r : ofxsGPUMakeFF(r.hi, 0.f);
}

// a (box, not empty) clamps (x, y): its nearest pixel (godRaysClampToRect)
OFXS_GPU_FUNC void
godRaysGPUClampToBox(OfxsGPUWindow b,
                     OFXS_GPU_PRIVATE int* x,
                     OFXS_GPU_PRIVATE int* y)
{
    *x = ofxsGPUClampI(*x, b.x1, b.x2 - 1);
    *y = ofxsGPUClampI(*y, b.y1, b.y2 - 1);
}

OFXS_GPU_FUNC int
godRaysGPUInBox(OfxsGPUWindow b,
                int x,
                int y)
{
    return (b.x1 <= x) && (x < b.x2) && (b.y1 <= y) && (y < b.y2);
}

// Impulse's mean over the footprint, from its centre sample v: ofxsFilterInterpolate2DSuper takes it where the transform
// scales down, as for the other filters, but the Transform3x3 plug-ins' Impulse, and so ofxsGPUSuper, doesn't
OFXS_GPU_FUNC void
godRaysGPUSuperImpulse(OFXS_GPU_CONSTANT const OfxsGPUTransformParams* p,
                       OFXS_GPU_PRIVATE const OfxsGPUTransformMatrix* m,
                       OFXS_GPU_GLOBAL const OFXS_GPU_UINT8* src,
                       OfxsGPUFF fx,
                       OfxsGPUFF fy,
                       OFXS_GPU_PRIVATE const OfxsGPUFF* J,
                       int n,
                       OFXS_GPU_PRIVATE float* v)
{
    const OfxsGPUFootprint fp = ofxsGPUFootprintOf(p, OFXS_GPU_FILTER_IMPULSE, fx, fy);

    if ( !ofxsGPUFootprintReads(p, OFXS_GPU_FILTER_IMPULSE, &fp) ) {
        const OfxsGPUFF halfPixel = ofxsGPUMakeFF(0.5f, 0.f);
        const OfxsGPUFF hx = ofxsGPUFFAdd( ofxsGPUFFScale(ofxsGPUFFAdd( ofxsGPUFFAbs(J[0]), ofxsGPUFFAbs(J[1]) ), 0.5f), halfPixel );
        const OfxsGPUFF hy = ofxsGPUFFAdd( ofxsGPUFFScale(ofxsGPUFFAdd( ofxsGPUFFAbs(J[2]), ofxsGPUFFAbs(J[3]) ), 0.5f), halfPixel );
        if ( ofxsGPUMissesBounds(p, fx, fy, hx, hy) ) {
            return;
        }
    }
    const int lx = m->affine ? m->levels[6] : ofxsGPUSuperLevel( ofxsGPUNorm2(J[0], J[2]) );
    const int ly = m->affine ? m->levels[7] : ofxsGPUSuperLevel( ofxsGPUNorm2(J[1], J[3]) );
    const int pow3[5] = { 1, 3, 9, 27, 81 };
    if ( (lx > 0) || (ly > 0) ) {
        ofxsGPUSuperMean(p, src, fx, fy, J, pow3[lx], pow3[ly], n, v);
    }
}

// The image 0 (godRaysFillImage0): the source's pixel, or the source filtered through its transform (ofxsGPUSuper),
// times the color. buffers: 1 the source, 2 the image
OFXS_GPU_KERNEL(godRaysGPUImage0)(OFXS_GPU_ARG_PARAMS(GodRaysGPUImage0Params, p),
                                  OFXS_GPU_ARG_BUFFER(const OFXS_GPU_UINT8, src, 1),
                                  OFXS_GPU_ARG_BUFFER(OFXS_GPU_UINT8, dst, 2) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const int n = p->t.dstDesc.nComponents;
    float v[4] = { 0.f, 0.f, 0.f, 0.f };
    if (!p->transformed) {
        ofxsGPUFetchPixelRaw(&p->t.srcDesc, src, x, y, v);
    } else {
        const OfxsGPUTransformMatrix mat = p->t.m; // in private memory for the device functions
        OfxsGPUFF fx = OFXS_GPU_ZERO, fy = OFXS_GPU_ZERO, t[3] = OFXS_GPU_ZERO, J[4] = OFXS_GPU_ZERO;
        if ( ofxsGPUSourcePosition(&mat, x - p->t.origin[0], y - p->t.origin[1], &fx, &fy, t) ) {
            ofxsGPUJacobian(&mat, t, fx, fy, J);
            // (3: every derivative is kept, inside the source or not, as godRaysSampleFootprint does)
            ofxsGPUSuper(&p->t, &mat, src, x, y, fx, fy, J, 3, n, v, 0);
            if (p->t.filter == OFXS_GPU_FILTER_IMPULSE) {
                godRaysGPUSuperImpulse(&p->t, &mat, src, fx, fy, J, n, v);
            }
            const float maxValue = ofxsGPUMaxValue(p->t.srcDesc.depth);
            for (int c = 0; c < n; ++c) {
                v[c] *= maxValue;
            }
        }
    }
    for (int c = 0; c < n; ++c) {
        const OfxsGPUFF r = godRaysGPUTimesColor( &p->color, c, ofxsGPUExtOfTap(v[c], GODRAYS_GPU_SCALE) );
        ofxsGPUStore( &p->t.dstDesc, dst, x, y, c, ofxsGPUExtToFloat(r, 1.f / GODRAYS_GPU_SCALE) );
    }
}

// godRaysNearBox: a coordinate far beyond [b1, b2) moved by whole pixels to just beyond it
OFXS_GPU_FUNC OfxsGPUFF
godRaysGPUNearBox(OfxsGPUFF f,
                  int b1,
                  int b2)
{
    const OfxsGPUFF above = ofxsGPUFFAdd( ofxsGPUFFAdd( f, ofxsGPUFFNeg( ofxsGPUFFOfInt(b2) ) ), ofxsGPUMakeFF(-GODRAYS_GPU_FAR, 0.f) );
    if (above.hi > 0.f) {
        return ofxsGPUFFAdd( f, ofxsGPUMakeFF(-ofxsGPUFFFloor(above), 0.f) );
    }
    const OfxsGPUFF below = ofxsGPUFFAdd( ofxsGPUFFAdd( ofxsGPUFFOfInt(b1), ofxsGPUFFNeg(f) ), ofxsGPUMakeFF(-GODRAYS_GPU_FAR, 0.f) );
    if (below.hi > 0.f) {
        return ofxsGPUFFAdd( f, ofxsGPUMakeFF(ofxsGPUFFFloor(below), 0.f) );
    }

    return f;
}

// The n taps of a sample along one axis, from the pixel first, with their normalized weights (OfxsFilterTaps)
typedef struct GodRaysGPUTaps
{
    OFXS_GPU_INT64 first;
    int n;
    float k[GODRAYS_GPU_MAX_TAPS];
} GodRaysGPUTaps;

// The taps at f (godRaysPassTaps) for the width w and its inverse: Box's by how much of the footprint covers each
// pixel (godRaysBoxTaps), the pixel that contains f for a width of 0; the other filters' as ofxsFilterPrefilterTaps.
// The weights below GODRAYS_GPU_MIN_WEIGHT are 0. Returns 0 where there is no tap, or their weights sum to 0
OFXS_GPU_FUNC int
godRaysGPUPassTaps(OFXS_GPU_CONSTANT const OfxsGPUTransformParams* p,
                   OfxsGPUFF f,
                   OfxsGPUFF w,
                   OfxsGPUFF invW,
                   OFXS_GPU_PRIVATE GodRaysGPUTaps* t)
{
    float lo[GODRAYS_GPU_MAX_TAPS]; // the low parts of the weights in t->k, before the normalization
    OfxsGPUFF sum = ofxsGPUMakeFF(0.f, 0.f);

    if (p->filter == OFXS_GPU_FILTER_BOX) {
        if ( !(w.hi > 0.f) ) {
            t->first = ofxsGPUNearestPixel(f);
            t->n = 1;
            t->k[0] = 1.f;

            return 1;
        }
        const OfxsGPUFF h = ofxsGPUFFScale(w, 0.5f);
        const OfxsGPUFF a = ofxsGPUFFAdd( f, ofxsGPUFFNeg(h) );
        const OfxsGPUFF b = ofxsGPUFFAdd(f, h);
        t->first = ofxsGPUFloorToPixel(a);
        t->n = ofxsGPUMinI( (int)(ofxsGPUFloorToPixel(b) - t->first) + 1, GODRAYS_GPU_MAX_TAPS );
        for (int i = 0; i < t->n; ++i) {
            const OfxsGPUFF end = ofxsGPUFFMin( b, ofxsGPUFFOfInt(t->first + i + 1) );
            const OfxsGPUFF start = ofxsGPUFFMax( a, ofxsGPUFFOfInt(t->first + i) );
            const OfxsGPUFF k = ofxsGPUFFMax( ofxsGPUMakeFF(0.f, 0.f), ofxsGPUFFAdd( end, ofxsGPUFFNeg(start) ) );
            t->k[i] = k.hi;
            lo[i] = k.lo;
            sum = ofxsGPUFFAdd(sum, k);
        }
    } else {
        const OfxsGPUFF g = ofxsGPUFFAdd( f, ofxsGPUMakeFF(-0.5f, 0.f) );
        const OfxsGPUFF reach = ofxsGPUFFMulF( w, (float)ofxsGPUFilterRadius(p->filter) );
        const int unit = (w.hi == 1.f) && (w.lo == 0.f);
        t->first = ofxsGPUFloorToPixel( ofxsGPUFFAdd( g, ofxsGPUFFNeg(reach) ) ) + 1;
        t->n = ofxsGPUMinI( (int)(ofxsGPUFloorToPixel( ofxsGPUFFAdd(g, reach) ) - t->first) + 1, GODRAYS_GPU_MAX_TAPS );
        for (int i = 0; i < t->n; ++i) {
            const OfxsGPUFF d = ofxsGPUFFAdd( ofxsGPUFFOfInt(t->first + i), ofxsGPUFFNeg(g) );
            const OfxsGPUFF k = ofxsGPUPrefilterKernel( p, p->filter, unit ? d : ofxsGPUFFMul(d, invW) );
            t->k[i] = k.hi;
            lo[i] = k.lo;
            sum = ofxsGPUFFAdd(sum, k);
        }
    }
    if ( (t->n <= 0) || (sum.hi == 0.f) ) {
        return 0;
    }
    const OfxsGPUFF invSum = ofxsGPUFFDiv(ofxsGPUMakeFF(1.f, 0.f), sum);
    for (int i = 0; i < t->n; ++i) {
        const float k = ofxsGPUFFMul(ofxsGPUMakeFF(t->k[i], lo[i]), invSum).hi;
        t->k[i] = (fabs(k) < GODRAYS_GPU_MIN_WEIGHT) ? 0.f : k;
    }

    return 1;
}

// The previous image img at the source position (fx, fy) (godRaysSample), the n channels in s as scaled values:
// the taps along the source's axis, and for each those across it, whose sums are clamped with Deringing
// (godRaysSampleDeringing) to the range of what each read
OFXS_GPU_FUNC void
godRaysGPUSample(OFXS_GPU_CONSTANT const GodRaysGPUPassParams* p,
                 OFXS_GPU_GLOBAL const OFXS_GPU_UINT8* img,
                 OfxsGPUFF fx,
                 OfxsGPUFF fy,
                 int n,
                 OFXS_GPU_PRIVATE OfxsGPUFF* s)
{
    OFXS_GPU_CONSTANT const OfxsGPUTransformParams* t = &p->t;
    const int rows = p->rows;
    // along each axis, the box [b1, b2), and the part [i1, i2) of it that was computed
    const int a1 = rows ? t->rod.x1 : t->rod.y1, a2 = rows ? t->rod.x2 : t->rod.y2;
    const int c1 = rows ? t->rod.y1 : t->rod.x1, c2 = rows ? t->rod.y2 : t->rod.x2;
    const int ai1 = rows ? t->bounds.x1 : t->bounds.y1, ai2 = rows ? t->bounds.x2 : t->bounds.y2;
    const int ci1 = rows ? t->bounds.y1 : t->bounds.x1, ci2 = rows ? t->bounds.y2 : t->bounds.x2;
    const OfxsGPUFF fa = godRaysGPUNearBox(rows ? fx : fy, a1, a2);
    const OfxsGPUFF fc = rows ? fy : fx;
    const OfxsGPUFF slope = godRaysGPUPair(p->slope);
    const OfxsGPUFF minusFa = ofxsGPUFFAdd( ofxsGPUMakeFF(0.5f, 0.f), ofxsGPUFFNeg(fa) );
    const OfxsGPUFF zero = ofxsGPUMakeFF(0.f, 0.f);

    for (int c = 0; c < n; ++c) {
        s[c] = zero;
    }
    if (t->filter == OFXS_GPU_FILTER_IMPULSE) {
        const OFXS_GPU_INT64 ia = ofxsGPUNearestPixel(fa);
        const OfxsGPUFF across = ofxsGPUFFAdd( fc, ofxsGPUFFMul( slope, ofxsGPUFFAdd(ofxsGPUFFOfInt(ia), minusFa) ) );
        const OFXS_GPU_INT64 ic = ofxsGPUNearestPixel( godRaysGPUNearBox(across, c1, c2) );
        if ( t->blackOutside && ( (ia < a1) || (ia >= a2) || (ic < c1) || (ic >= c2) ) ) {
            return;
        }
        const OFXS_GPU_INT64 ja = ofxsGPUClampI64(ia, a1, a2 - 1), jc = ofxsGPUClampI64(ic, c1, c2 - 1);
        for (int c = 0; c < n; ++c) {
            s[c] = ofxsGPUExtOfTap(ofxsGPUFetchSample(&t->srcDesc, img, rows ? ja : jc, rows ? jc : ja, c), GODRAYS_GPU_SCALE);
        }

        return;
    }
    GodRaysGPUTaps ta, tc;
    if ( !godRaysGPUPassTaps(t, fa, godRaysGPUPair(p->widthAlong), godRaysGPUPair(p->invWidthAlong), &ta) ) {
        return;
    }
    const int clamp = t->deringing;
    const int oneLine = (slope.hi == 0.f); // the taps across are the same for every tap along
    int across = 0; // whether tc has taps
    OfxsGPUExactSum acc[4];
    OfxsGPUFF lo[4], hi[4]; // the range of the sums across
    for (int c = 0; c < n; ++c) {
        acc[c] = ofxsGPUExactSumInit();
        lo[c] = ofxsGPUMakeFF(OFXS_GPU_INFINITY, 0.f);
        hi[c] = ofxsGPUMakeFF(-OFXS_GPU_INFINITY, 0.f);
    }
    for (int i = 0; i < ta.n; ++i) {
        if (ta.k[i] == 0.f) {
            continue;
        }
        if ( !oneLine || (i == 0) || !across ) {
            const OfxsGPUFF f = oneLine ? fc : ofxsGPUFFAdd( fc, ofxsGPUFFMul( slope, ofxsGPUFFAdd(ofxsGPUFFOfInt(ta.first + i), minusFa) ) );
            across = godRaysGPUPassTaps(t, godRaysGPUNearBox(f, c1, c2), godRaysGPUPair(p->widthAcross),
                                        godRaysGPUPair(p->invWidthAcross), &tc);
        }
        OFXS_GPU_INT64 xa = 0;
        const int inAlong = ofxsGPUPrefilterTapPixel(ta.first + i, t->blackOutside, ai1, ai2, a1, a2, &xa);
        if (!across || !inAlong) {
            for (int c = 0; c < n; ++c) { // black: a sum across of 0
                ofxsGPURangeAdd(&lo[c], &hi[c], zero);
            }
            continue;
        }
        OfxsGPUExactSum line[4];
        OfxsGPUFF llo[4], lhi[4];
        for (int c = 0; c < n; ++c) {
            line[c] = ofxsGPUExactSumInit();
            llo[c] = ofxsGPUMakeFF(OFXS_GPU_INFINITY, 0.f);
            lhi[c] = ofxsGPUMakeFF(-OFXS_GPU_INFINITY, 0.f);
        }
        for (int j = 0; j < tc.n; ++j) {
            if (tc.k[j] == 0.f) {
                continue;
            }
            OFXS_GPU_INT64 xc = 0;
            const int in = ofxsGPUPrefilterTapPixel(tc.first + j, t->blackOutside, ci1, ci2, c1, c2, &xc);
            for (int c = 0; c < n; ++c) {
                const OfxsGPUFF v = in ? ofxsGPUExtOfTap(ofxsGPUFetchSample(&t->srcDesc, img, rows ? xa : xc, rows ? xc : xa, c),
                                                         GODRAYS_GPU_SCALE) : zero;
                if (in) {
                    ofxsGPUExactSumAdd(&line[c], tc.k[j], v);
                }
                if (clamp) {
                    ofxsGPURangeAdd(&llo[c], &lhi[c], v);
                }
            }
        }
        for (int c = 0; c < n; ++c) {
            OfxsGPUFF v = ofxsGPUExactSumDouble(&line[c]);
            if (clamp) {
                v = ofxsGPUClampToPass(v, llo[c], lhi[c]);
                ofxsGPURangeAdd(&lo[c], &hi[c], v);
            }
            ofxsGPUExactSumAdd(&acc[c], ta.k[i], v);
        }
    }
    for (int c = 0; c < n; ++c) {
        s[c] = ofxsGPUExactSumDouble(&acc[c]);
        if (clamp) {
            s[c] = ofxsGPUClampToPass(s[c], lo[c], hi[c]);
        }
    }
}

// One pass (godRaysPass): the average, or with Max the maximum, of the previous image and of its transform times the
// color ratio. buffers: 1 the previous image, 2 the next one
OFXS_GPU_KERNEL(godRaysGPUPass)(OFXS_GPU_ARG_PARAMS(GodRaysGPUPassParams, p),
                                OFXS_GPU_ARG_BUFFER(const OFXS_GPU_UINT8, img, 1),
                                OFXS_GPU_ARG_BUFFER(OFXS_GPU_UINT8, next, 2) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const int n = p->t.dstDesc.nComponents;
    float a[4] = { 0.f, 0.f, 0.f, 0.f };
    OfxsGPUFF s[4] = OFXS_GPU_ZERO;
    if ( !p->blackOutside || godRaysGPUInBox(p->t.rod, x, y) ) {
        int ax = x, ay = y;
        godRaysGPUClampToBox(p->t.rod, &ax, &ay);
        ofxsGPUFetchPixelRaw(&p->t.srcDesc, img, ax, ay, a);
    }
    if ( p->samples && ( !p->blackOutside || godRaysGPUInBox(p->tbox, x, y) ) ) {
        const OfxsGPUTransformMatrix mat = p->t.m; // in private memory for the device functions
        OfxsGPUFF fx = OFXS_GPU_ZERO, fy = OFXS_GPU_ZERO, t[3] = OFXS_GPU_ZERO;
        if ( ofxsGPUSourcePosition(&mat, x - p->t.origin[0], y - p->t.origin[1], &fx, &fy, t) ) {
            godRaysGPUSample(p, img, fx, fy, n, s);
        }
    }
    for (int c = 0; c < n; ++c) {
        const OfxsGPUFF u = ofxsGPUExtOfTap(a[c], GODRAYS_GPU_SCALE);
        const OfxsGPUFF v = godRaysGPUTimesColor(&p->color, c, s[c]);
        float r = 0.f;
        if (p->isMax) {
            r = ofxsGPUExtLess(u, v) ? ofxsGPUExtToFloat(v, 1.f / GODRAYS_GPU_SCALE) : a[c]; // std::max(a, v)
        } else if ( isfinite(u.hi) && isfinite(v.hi) ) {
            r = ofxsGPUFFToFloat( ofxsGPUFFAdd(u, v) ) * (0.5f / GODRAYS_GPU_SCALE);
        } else {
            r = u.hi + v.hi;
        }
        ofxsGPUStore(&p->t.dstDesc, next, x, y, c, r);
    }
}

// The output (godRaysWriteOutput): the last image, black beyond its box with Black Outside, clamped, masked and mixed
// with the source, and the source's channels where they aren't processed. buffers: 1 the last image, 2 the source,
// 3 the mask, 4 the output
OFXS_GPU_KERNEL(godRaysGPUOutput)(OFXS_GPU_ARG_PARAMS(GodRaysGPUOutputParams, p),
                                  OFXS_GPU_ARG_BUFFER(const OFXS_GPU_UINT8, img, 1),
                                  OFXS_GPU_ARG_BUFFER(const OFXS_GPU_UINT8, src, 2),
                                  OFXS_GPU_ARG_BUFFER(const OFXS_GPU_UINT8, mask, 3),
                                  OFXS_GPU_ARG_BUFFER(OFXS_GPU_UINT8, dst, 4) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const int n = p->dstDesc.nComponents;
    float v[4] = { 0.f, 0.f, 0.f, 0.f };
    float s[4] = { 0.f, 0.f, 0.f, 0.f };
    float out[4] = { 0.f, 0.f, 0.f, 0.f };
    if ( p->hasImage && ( !p->blackOutside || godRaysGPUInBox(p->box, x, y) ) ) {
        int ix = x, iy = y;
        godRaysGPUClampToBox(p->box, &ix, &iy);
        ofxsGPUFetchPixelRaw(&p->imgDesc, img, ix, iy, v);
        for (int c = 0; c < n; ++c) {
            if ( p->clipNegative && (v[c] < 0.f) ) {
                v[c] = 0.f;
            }
        }
    }
    const int hasSrc = ofxsGPUFetchPixelRaw(&p->srcDesc, src, x, y, s);
    const float m = p->mm.domask ? ofxsGPUMaskSample(&p->maskDesc, mask, x, y) : 0.f;
    ofxsGPUMaskMixPix(&p->mm, v, n, hasSrc, s, m, out);
    for (int c = 0; c < n; ++c) {
        ofxsGPUStore(&p->dstDesc, dst, x, y, c, p->process[c] ? out[c] : s[c]);
    }
}

#endif // OFXMISC_GODRAYSKERNELS_H
