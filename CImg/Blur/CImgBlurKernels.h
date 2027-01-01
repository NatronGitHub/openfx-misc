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
 * The GPU kernels of Blur 5, Laplacian 5, Sharpen 5, Soften 5 and ErodeBlur 5, in SupportExt's kernel dialect
 * (doc/gpu-layer.md, Section 3): the passes of CImgFilterPluginHelper::render() and of the FIR Gaussian and the
 * sampled Box, Triangle and Quadratic filters of CImgBlur.cpp, with the Quality (reducedBlurAxis(): reduce, blur,
 * enlarge), and the per-pixel steps that render() applies after the blur. The CPU computes the sums of each axis in
 * double and stores float between the axes; these kernels compute them in float-float arithmetic, with the
 * non-finite rule of a double sum (CImgBlurGPUAcc), and also store float between the axes.
 */

#ifndef openfx_misc_CImgBlurKernels_h
#define openfx_misc_CImgBlurKernels_h

#include "ofxsGPUBasics.h"
#include "../Blur/CImgBlurGPUParams.h" // found from CImg/Erode too, whose kernels include this file

// A sum of weighted samples with the result of the CPU's double sum: NaN if a sample is NaN, if an infinite sample
// has a zero weight, or if the infinite terms have both signs; else the infinity of their sign; else the finite
// part, in float-float. (OfxsGPUSum has the limit rule of SupportExt's filters instead, where opposite infinities
// may cancel.) The weights are scaled by 1 / scaleUp on the host, so that no partial sum overflows.
typedef struct CImgBlurGPUAcc
{
    int nanFlag;
    int posInf;
    int negInf;
    OfxsGPUFF f;
} CImgBlurGPUAcc;

OFXS_GPU_FUNC CImgBlurGPUAcc
cimgBlurGPUAccInit(void)
{
    CImgBlurGPUAcc a;

    a.nanFlag = 0;
    a.posInf = 0;
    a.negInf = 0;
    a.f = ofxsGPUMakeFF(0.f, 0.f);

    return a;
}

// a + w v for finite values, the product error-free and rounded once with its small terms (float-float)
OFXS_GPU_FUNC OfxsGPUFF
cimgBlurGPUFFMulAdd(OfxsGPUFF a,
                    OfxsGPUFF w,
                    OfxsGPUFF v)
{
    const OfxsGPUFF p = ofxsGPUTwoProd(w.hi, v.hi);
    const float t = fma( w.hi, v.lo, fma(w.lo, v.hi, p.lo) );

    return ofxsGPUFFAdd( a, ofxsGPUTwoSum(p.hi, t) );
}

// adds w v, for the scaled weight w and the sample v (float-float values; an infinite or NaN v is in v.hi)
OFXS_GPU_FUNC void
cimgBlurGPUAccAdd(OFXS_GPU_PRIVATE CImgBlurGPUAcc* a,
                  OfxsGPUFF w,
                  OfxsGPUFF v)
{
    if ( isnan(v.hi) ) {
        a->nanFlag = 1;
    } else if ( isinf(v.hi) ) {
        if (w.hi == 0.f) {
            a->nanFlag = 1; // 0 times infinity
        } else if ( (v.hi > 0.f) == (w.hi > 0.f) ) {
            a->posInf = 1;
        } else {
            a->negInf = 1;
        }
    } else {
        a->f = cimgBlurGPUFFMulAdd(a->f, w, v);
    }
}

// the sum, times the exact power of two scaleUp, as a float-float value (non-finite values in hi, with lo 0)
OFXS_GPU_FUNC OfxsGPUFF
cimgBlurGPUAccResult(OFXS_GPU_PRIVATE const CImgBlurGPUAcc* a,
                     float scaleUp)
{
    if ( a->nanFlag || (a->posInf && a->negInf) ) {
        return ofxsGPUMakeFF(OFXS_GPU_NAN, 0.f);
    }
    if (a->posInf) {
        return ofxsGPUMakeFF(OFXS_GPU_INFINITY, 0.f);
    }
    if (a->negInf) {
        return ofxsGPUMakeFF(-OFXS_GPU_INFINITY, 0.f);
    }
    const float hi = a->f.hi * scaleUp;

    return ofxsGPUMakeFF( hi, isinf(hi) ? 0.f : a->f.lo * scaleUp );
}

// the result of a fast-path sum s (cimgBlurGPUFFMulAdd() alone): with finite samples, the same as
// cimgBlurGPUAccResult() of the accumulator; returns 0 if s is not finite, after which the caller sums again with
// the accumulator, which gives the infinite and NaN cases (a NaN or an infinity in a sample or a product makes s
// NaN or infinite, and keeps it so)
OFXS_GPU_FUNC int
cimgBlurGPUFastResult(OfxsGPUFF s,
                      float scaleUp,
                      OFXS_GPU_PRIVATE OfxsGPUFF* r)
{
    if ( !isfinite(s.hi) || !isfinite(s.lo) ) {
        return 0;
    }
    CImgBlurGPUAcc a = cimgBlurGPUAccInit();
    a.f = s;
    *r = cimgBlurGPUAccResult(&a, scaleUp);

    return 1;
}

// the coordinate q along the axis after the edge mode on [lo, hi]: 0 if the sample is black (outside it, with
// OFXS_GPU_EDGE_BLACK), 1 otherwise, with q clamped for OFXS_GPU_EDGE_NEAREST
OFXS_GPU_FUNC int
cimgBlurGPUEdge(int edge,
                int lo,
                int hi,
                OFXS_GPU_PRIVATE OFXS_GPU_INT64* q)
{
    if (edge == OFXS_GPU_EDGE_NEAREST) {
        *q = ofxsGPUClampI64(*q, lo, hi);

        return 1;
    }

    return ( (*q >= lo) && (*q <= hi) ) ? 1 : 0;
}

// sample c of the float image at (x, y), 0 where it has no pixel
OFXS_GPU_FUNC float
cimgBlurGPURead(OFXS_GPU_CONSTANT const OfxsGPUImageDesc* img,
                OFXS_GPU_GLOBAL const float* buf,
                OFXS_GPU_INT64 x,
                OFXS_GPU_INT64 y,
                int c)
{
    return ofxsGPUHasPixel(img, x, y) ? buf[ofxsGPUSampleIndex(img, x, y, c)] : 0.f;
}

// sample c of the float image at the coordinate q along the axis, the other coordinate being o; after the edge mode
OFXS_GPU_FUNC float
cimgBlurGPUReadAxis(OFXS_GPU_CONSTANT const CImgBlurGPUPassParams* p,
                    OFXS_GPU_GLOBAL const float* src,
                    OFXS_GPU_INT64 q,
                    int o,
                    int c)
{
    if ( !cimgBlurGPUEdge(p->edge, p->edgeLo, p->edgeHi, &q) ) {
        return 0.f;
    }

    return (p->axis == 0) ? cimgBlurGPURead(&p->srcDesc, src, q, o, c) : cimgBlurGPURead(&p->srcDesc, src, o, q, c);
}

// buffers: 1 src, 2 dst (CImgBlurGPUPrepareParams)
OFXS_GPU_KERNEL(cimgBlurGPUPrepare)(OFXS_GPU_ARG_PARAMS(CImgBlurGPUPrepareParams, p),
                                    OFXS_GPU_ARG_BUFFER(const OFXS_GPU_UINT8, src, 1),
                                    OFXS_GPU_ARG_BUFFER(OFXS_GPU_UINT8, dst, 2) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const int n = p->dstDesc.nComponents;
    OFXS_GPU_INT64 sx = x;
    OFXS_GPU_INT64 sy = y;
    float raw[4] = { 0.f, 0.f, 0.f, 0.f };
    int has = 0;
    if ( ofxsGPUEdgeCoords(p->edge, ofxsGPUImageRect(&p->srcDesc), &sx, &sy) ) {
        has = ofxsGPUFetchPixelRaw(&p->srcDesc, src, sx, sy, raw);
    }
    if (n == 4) {
        // PixelCopierUnPremult
        float unp[4];
        ofxsGPUUnPremult(raw, has, 4, ofxsGPUMaxValue(p->srcDesc.depth), p->premult, p->premultInvert, p->premultRule, unp);
        for (int c = 0; c < 4; ++c) {
            ofxsGPUStore(&p->dstDesc, dst, x, y, c, unp[c]);
        }
    } else {
        // PixelCopier: the samples as they are (float)
        for (int c = 0; c < n; ++c) {
            ofxsGPUStore(&p->dstDesc, dst, x, y, c, raw[c]);
        }
    }
}

// the sum at full resolution (firGaussian(), or reducedBlurAxis() with a factor of 1): buffers 1 src (float), 2 the
// 2 radius + 1 weights, 3 dst (float)
OFXS_GPU_KERNEL(cimgBlurGPUSum)(OFXS_GPU_ARG_PARAMS(CImgBlurGPUPassParams, p),
                                OFXS_GPU_ARG_BUFFER(const float, src, 1),
                                OFXS_GPU_ARG_BUFFER(const OfxsGPUWeight, weights, 2),
                                OFXS_GPU_ARG_BUFFER(float, dst, 3) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const OFXS_GPU_INT64 q0 = (p->axis == 0) ? x : y;
    const int o = (p->axis == 0) ? y : x;
    const int r = p->radius;
    const int n = p->dstDesc.nComponents;
    // the fast path: all 2 r + 1 samples inside the image and the edge range, so no edge mode applies; all the
    // channels per tap (contiguous samples), 32-bit indices, and float-float sums without the non-finite checks
    int done = 0; // bit c: channel c is written
    const int lo = (p->axis == 0) ? p->srcDesc.x1 : p->srcDesc.y1;
    const int hi = (p->axis == 0) ? p->srcDesc.x2 : p->srcDesc.y2;
    const int olo = (p->axis == 0) ? p->srcDesc.y1 : p->srcDesc.x1;
    const int ohi = (p->axis == 0) ? p->srcDesc.y2 : p->srcDesc.x2;
    if ( p->idx32 && p->srcDesc.present && (n == p->srcDesc.nComponents) && (o >= olo) && (o < ohi) &&
         (q0 - r >= lo) && (q0 + r < hi) && (q0 - r >= p->edgeLo) && (q0 + r <= p->edgeHi) ) {
        const int step = (p->axis == 0) ? n : p->srcDesc.rowStride;
        const int x0 = (p->axis == 0) ? (int)q0 - r : o;
        const int y0 = (p->axis == 0) ? o : (int)q0 - r;
        int i = (y0 - p->srcDesc.y1) * p->srcDesc.rowStride + (x0 - p->srcDesc.x1) * n;
        // (the loops over the sums run to 4, not to n, so that compilers unroll them and keep the sums in registers:
        // clang puts an array indexed by a loop of unknown length in memory, slow on CUDA)
        OfxsGPUFF s[4];
        for (int c = 0; c < 4; ++c) {
            s[c] = ofxsGPUMakeFF(0.f, 0.f);
        }
        for (int k = 0; k <= 2 * r; ++k, i += step) {
            const OfxsGPUWeight w = weights[k];
            const OfxsGPUFF wf = ofxsGPUMakeFF(w.hi, w.lo);
            for (int c = 0; c < 4; ++c) {
                if (c < n) {
                    s[c] = cimgBlurGPUFFMulAdd( s[c], wf, ofxsGPUMakeFF(src[i + c], 0.f) );
                }
            }
        }
        const int o32 = (y - p->dstDesc.y1) * p->dstDesc.rowStride + (x - p->dstDesc.x1) * n;
        for (int c = 0; c < 4; ++c) {
            OfxsGPUFF v = ofxsGPUMakeFF(0.f, 0.f);
            if ( (c < n) && ( !( (p->procMask >> c) & 1 ) || cimgBlurGPUFastResult(s[c], p->scaleUp, &v) ) ) {
                dst[o32 + c] = ( (p->procMask >> c) & 1 ) ? ofxsGPUFFToFloat(v) : 0.f;
                done |= 1 << c;
            }
        }
    }
    // the general path: the edge mode per sample, and the channels the fast path left (a non-finite sum)
    for (int c = 0; c < n; ++c) {
        if ( (done >> c) & 1 ) {
            continue;
        }
        float v = 0.f;
        if ( (p->procMask >> c) & 1 ) {
            CImgBlurGPUAcc a = cimgBlurGPUAccInit();
            for (int k = -r; k <= r; ++k) {
                const OfxsGPUWeight w = weights[k + r];
                const float t = cimgBlurGPUReadAxis(p, src, q0 + k, o, c);
                cimgBlurGPUAccAdd( &a, ofxsGPUMakeFF(w.hi, w.lo), ofxsGPUMakeFF(t, 0.f) );
            }
            v = ofxsGPUFFToFloat( cimgBlurGPUAccResult(&a, p->scaleUp) );
        }
        dst[ofxsGPUSampleIndex(&p->dstDesc, x, y, c)] = v;
    }
}

// reduceLine(): the mean of the f samples of the reduced pixel (its coordinate along the axis is the reduced one):
// buffers 1 src (float), 2 dstHi, 3 dstLo
OFXS_GPU_KERNEL(cimgBlurGPUReduce)(OFXS_GPU_ARG_PARAMS(CImgBlurGPUPassParams, p),
                                   OFXS_GPU_ARG_BUFFER(const float, src, 1),
                                   OFXS_GPU_ARG_BUFFER(float, dstHi, 2),
                                   OFXS_GPU_ARG_BUFFER(float, dstLo, 3) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const OFXS_GPU_INT64 k = (p->axis == 0) ? x : y;
    const int o = (p->axis == 0) ? y : x;
    const OfxsGPUFF w = ofxsGPUMakeFF(p->wHi, p->wLo);
    for (int c = 0; c < p->dstDesc.nComponents; ++c) {
        OfxsGPUFF v = ofxsGPUMakeFF(0.f, 0.f);
        if ( (p->procMask >> c) & 1 ) {
            CImgBlurGPUAcc a = cimgBlurGPUAccInit();
            for (int j = 0; j < p->f; ++j) {
                const float t = cimgBlurGPUReadAxis(p, src, k * p->f + j, o, c);
                cimgBlurGPUAccAdd( &a, w, ofxsGPUMakeFF(t, 0.f) );
            }
            v = cimgBlurGPUAccResult(&a, p->scaleUp);
        }
        const OFXS_GPU_INT64 i = ofxsGPUSampleIndex(&p->dstDesc, x, y, c);
        dstHi[i] = v.hi;
        dstLo[i] = v.lo;
    }
}

// blurReducedLine(): the blur of the reduced image (float-float, read inside its bounds): buffers 1 srcHi, 2 srcLo,
// 3 the 2 radius + 1 weights, 4 dstHi, 5 dstLo
OFXS_GPU_KERNEL(cimgBlurGPUBlurReduced)(OFXS_GPU_ARG_PARAMS(CImgBlurGPUPassParams, p),
                                        OFXS_GPU_ARG_BUFFER(const float, srcHi, 1),
                                        OFXS_GPU_ARG_BUFFER(const float, srcLo, 2),
                                        OFXS_GPU_ARG_BUFFER(const OfxsGPUWeight, weights, 3),
                                        OFXS_GPU_ARG_BUFFER(float, dstHi, 4),
                                        OFXS_GPU_ARG_BUFFER(float, dstLo, 5) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const int dx = (p->axis == 0) ? 1 : 0;
    const int dy = 1 - dx;
    const int r = p->radius;
    const int n = p->dstDesc.nComponents;
    int done = 0; // bit c: channel c is written
    if (p->idx32) {
        // the fast path, as in cimgBlurGPUSum (the reads are inside the reduced image)
        const int step = (p->axis == 0) ? n : p->srcDesc.rowStride;
        int i = (y - r * dy - p->srcDesc.y1) * p->srcDesc.rowStride + (x - r * dx - p->srcDesc.x1) * n;
        OfxsGPUFF s[4];
        for (int c = 0; c < 4; ++c) {
            s[c] = ofxsGPUMakeFF(0.f, 0.f);
        }
        for (int k = 0; k <= 2 * r; ++k, i += step) {
            const OfxsGPUWeight w = weights[k];
            const OfxsGPUFF wf = ofxsGPUMakeFF(w.hi, w.lo);
            for (int c = 0; c < 4; ++c) {
                if (c < n) {
                    s[c] = cimgBlurGPUFFMulAdd( s[c], wf, ofxsGPUMakeFF(srcHi[i + c], srcLo[i + c]) );
                }
            }
        }
        const int o32 = (y - p->dstDesc.y1) * p->dstDesc.rowStride + (x - p->dstDesc.x1) * n;
        for (int c = 0; c < 4; ++c) {
            OfxsGPUFF v = ofxsGPUMakeFF(0.f, 0.f);
            if ( (c < n) && ( !( (p->procMask >> c) & 1 ) || cimgBlurGPUFastResult(s[c], p->scaleUp, &v) ) ) {
                dstHi[o32 + c] = v.hi;
                dstLo[o32 + c] = v.lo;
                done |= 1 << c;
            }
        }
    }
    for (int c = 0; c < n; ++c) {
        if ( (done >> c) & 1 ) {
            continue;
        }
        OfxsGPUFF v = ofxsGPUMakeFF(0.f, 0.f);
        if ( (p->procMask >> c) & 1 ) {
            CImgBlurGPUAcc a = cimgBlurGPUAccInit();
            for (int k = -r; k <= r; ++k) {
                const OfxsGPUWeight w = weights[k + r];
                const OFXS_GPU_INT64 i = ofxsGPUSampleIndex(&p->srcDesc, x + k * dx, y + k * dy, c);
                cimgBlurGPUAccAdd( &a, ofxsGPUMakeFF(w.hi, w.lo), ofxsGPUMakeFF(srcHi[i], srcLo[i]) );
            }
            v = cimgBlurGPUAccResult(&a, p->scaleUp);
        }
        const OFXS_GPU_INT64 i = ofxsGPUSampleIndex(&p->dstDesc, x, y, c);
        dstHi[i] = v.hi;
        dstLo[i] = v.lo;
    }
}

// the floor of a / b, for b > 0
OFXS_GPU_FUNC OFXS_GPU_INT64
cimgBlurGPUFloorDiv(OFXS_GPU_INT64 a,
                    OFXS_GPU_INT64 b)
{
    return (a >= 0) ? a / b : -( (-a + b - 1) / b );
}

// enlargeLine(): the linear interpolation of the blurred reduced image (float-float) at the centre of the pixel X,
// (X + 0.5) / f - 0.5 = (2 X + 1 - f) / (2 f), between the reduced pixels k0 and k0 + 1, with the weights of the
// remainder r = 2 X + 1 - f - 2 f k0 in the table (2 r: the weight of k0, 2 r + 1: that of k0 + 1, scaled); r = 0
// takes the reduced pixel as it is. Buffers 1 srcHi, 2 srcLo, 3 the weights, 4 dst (float).
OFXS_GPU_KERNEL(cimgBlurGPUEnlarge)(OFXS_GPU_ARG_PARAMS(CImgBlurGPUPassParams, p),
                                    OFXS_GPU_ARG_BUFFER(const float, srcHi, 1),
                                    OFXS_GPU_ARG_BUFFER(const float, srcLo, 2),
                                    OFXS_GPU_ARG_BUFFER(const OfxsGPUWeight, weights, 3),
                                    OFXS_GPU_ARG_BUFFER(float, dst, 4) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const OFXS_GPU_INT64 X = (p->axis == 0) ? x : y;
    const OFXS_GPU_INT64 d = 2 * (OFXS_GPU_INT64)p->f;
    const OFXS_GPU_INT64 num = 2 * X + 1 - p->f;
    const OFXS_GPU_INT64 k0 = cimgBlurGPUFloorDiv(num, d);
    const int r = (int)(num - d * k0);
    const OFXS_GPU_INT64 x0 = (p->axis == 0) ? k0 : x;
    const OFXS_GPU_INT64 y0 = (p->axis == 0) ? y : k0;
    const int dx = (p->axis == 0) ? 1 : 0;
    const int dy = 1 - dx;
    for (int c = 0; c < p->dstDesc.nComponents; ++c) {
        float v = 0.f;
        if ( (p->procMask >> c) & 1 ) {
            const OFXS_GPU_INT64 i0 = ofxsGPUSampleIndex(&p->srcDesc, x0, y0, c);
            const OfxsGPUFF b0 = ofxsGPUMakeFF(srcHi[i0], srcLo[i0]);
            if (r == 0) {
                v = ofxsGPUFFToFloat(b0);
            } else {
                const OFXS_GPU_INT64 i1 = ofxsGPUSampleIndex(&p->srcDesc, x0 + dx, y0 + dy, c);
                const OfxsGPUWeight w0 = weights[2 * r];
                const OfxsGPUWeight w1 = weights[2 * r + 1];
                CImgBlurGPUAcc a = cimgBlurGPUAccInit();
                cimgBlurGPUAccAdd( &a, ofxsGPUMakeFF(w0.hi, w0.lo), b0 );
                cimgBlurGPUAccAdd( &a, ofxsGPUMakeFF(w1.hi, w1.lo), ofxsGPUMakeFF(srcHi[i1], srcLo[i1]) );
                v = ofxsGPUFFToFloat( cimgBlurGPUAccResult(&a, p->scaleUp) );
            }
        }
        dst[ofxsGPUSampleIndex(&p->dstDesc, x, y, c)] = v;
    }
}

// x < y for float-float values (normalized: hi is the value rounded to float)
OFXS_GPU_FUNC int
cimgBlurGPUFFLess(OfxsGPUFF x,
                  OfxsGPUFF y)
{
    return (x.hi < y.hi) || ( (x.hi == y.hi) && (x.lo < y.lo) );
}

// -x for a float-float value
OFXS_GPU_FUNC OfxsGPUFF
cimgBlurGPUFFNeg(OfxsGPUFF x)
{
    return ofxsGPUMakeFF(-x.hi, -x.lo);
}

// Sharpen and Soften version 5, render(): a + amount sharpenSoftenDelta(a - b, minimum, maximum) for the values a
// (the temporary image) and b (blurred), computed in double on the CPU and rounded to float once.
// sharpenSoftenDelta(d) = sign(d) min(max(|d| - minimum, 0), maximum) is the Maximum for an infinite d (an infinite a
// or b), and NaN for a NaN d. With |amount|, |minimum| and |maximum| at most 2^20 (gpuSharpenSoften()), the only
// float-float value that can overflow is d, for finite a and b of opposite signs near FLT_MAX: its magnitude is then
// far above minimum + maximum, and its delta the Maximum, as for an infinite d.
OFXS_GPU_FUNC float
cimgBlurGPUSharpen(OFXS_GPU_CONSTANT const CImgBlurGPUFinishParams* p,
                   float a,
                   float b)
{
    const OfxsGPUFF d = ofxsGPUTwoSum(a, -b);
    if ( isnan(d.hi) ) {
        return OFXS_GPU_NAN; // a or b NaN, or a and b the same infinity
    }
    if ( isinf(a) ) {
        return a; // a plus a finite double
    }
    const OfxsGPUFF maximum = ofxsGPUMakeFF(p->maximumHi, p->maximumLo);
    OfxsGPUFF m = maximum;
    if ( !isinf(d.hi) ) {
        // std::min( std::max(|d| - minimum, 0.), maximum ), as the CPU's comparisons
        OfxsGPUFF t = ofxsGPUFFAdd( (d.hi < 0.f) ? cimgBlurGPUFFNeg(d) : d,
                                    ofxsGPUMakeFF(-p->minimumHi, -p->minimumLo) );
        if (t.hi < 0.f) {
            t = ofxsGPUMakeFF(0.f, 0.f);
        }
        if ( !cimgBlurGPUFFLess(maximum, t) ) {
            m = t;
        }
    }
    if (d.hi < 0.f) {
        m = cimgBlurGPUFFNeg(m);
    }
    const OfxsGPUFF r = cimgBlurGPUFFMulAdd( ofxsGPUMakeFF(a, 0.f), ofxsGPUMakeFF(p->amountHi, p->amountLo), m );

    return ofxsGPUFFToFloat(r);
}

// ErodeBlur version 5, erodeBlurRemap() with stepIfCrossed: 0 below t0, 1 above t1 or if t1 <= t0, else
// (b - t0) / (t1 - t0), computed in double on the CPU and rounded to float once; here b - t0 is computed in
// float-float (t0 = t0Hi + t0Mid + t0Lo: b - t0Hi is exact, the two other terms are double-word additions, within
// about 2^-47 relative, exact when b is near t0), and the quotient is refined once (q1 + (n - q1 range) / range),
// which leaves an error far below a float ulp whatever the accuracy of the device's division
OFXS_GPU_FUNC float
cimgBlurGPURemap(OFXS_GPU_CONSTANT const CImgBlurGPUFinishParams* p,
                 float b)
{
    if (b < p->t0Above) {
        return 0.f;
    }
    if ( (b > p->t1Below) || p->crossed ) {
        return 1.f;
    }
    if ( isnan(b) ) {
        return OFXS_GPU_NAN;
    }
    OfxsGPUFF n = ofxsGPUTwoSum(b, -p->t0Hi);
    n = ofxsGPUFFAdd( n, ofxsGPUMakeFF(-p->t0Mid, 0.f) );
    n = ofxsGPUFFAdd( n, ofxsGPUMakeFF(-p->t0Lo, 0.f) );
    const OfxsGPUFF range = ofxsGPUMakeFF(p->rangeHi, p->rangeLo);
    const float q1 = n.hi / range.hi;
    const OfxsGPUFF e = cimgBlurGPUFFMulAdd( n, cimgBlurGPUFFNeg(range), ofxsGPUMakeFF(q1, 0.f) );
    const float q2 = ofxsGPUFFToFloat(e) / range.hi;

    return ofxsGPUFFToFloat( ofxsGPUTwoSum(q1, q2) );
}

// render()'s last steps (CImgBlurGPUFinishParams): buffers 1 src (the blurred image, float), 2 tmp (float), 3 orig,
// 4 mask, 5 dst
OFXS_GPU_KERNEL(cimgBlurGPUFinishMaskMix)(OFXS_GPU_ARG_PARAMS(CImgBlurGPUFinishParams, p),
                                          OFXS_GPU_ARG_BUFFER(const float, src, 1),
                                          OFXS_GPU_ARG_BUFFER(const float, tmp, 2),
                                          OFXS_GPU_ARG_BUFFER(const OFXS_GPU_UINT8, orig, 3),
                                          OFXS_GPU_ARG_BUFFER(const OFXS_GPU_UINT8, mask, 4),
                                          OFXS_GPU_ARG_BUFFER(OFXS_GPU_UINT8, dst, 5) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const int n = p->dstDesc.nComponents;
    if ( (x < p->finish.x1) || (x >= p->finish.x2) || (y < p->finish.y1) || (y >= p->finish.y2) ) {
        for (int c = 0; c < n; ++c) {
            ofxsGPUStore(&p->dstDesc, dst, x, y, c, 0.f);
        }

        return;
    }
    float v[4] = { 0.f, 0.f, 0.f, 0.f };
    // the channels that render() did not change: the source as it is, black outside its bounds (the temporary
    // image has the plug-in's edge mode there, which only applies to what the filter reads)
    const int inSrc = ofxsGPUHasPixel(&p->origDesc, x, y);
    for (int c = 0; c < n; ++c) {
        const float a = cimgBlurGPURead(&p->tmpDesc, tmp, x, y, c);
        v[c] = inSrc ? a : 0.f;
        if ( (p->procMask >> c) & 1 ) {
            const float b = cimgBlurGPURead(&p->srcDesc, src, x, y, c);
            if (p->op == CIMG_BLUR_GPU_OP_LAPLACIAN) {
                v[c] = a - b;
            } else if (p->op == CIMG_BLUR_GPU_OP_SHARPEN) {
                v[c] = cimgBlurGPUSharpen(p, a, b);
            } else if (p->op == CIMG_BLUR_GPU_OP_REMAP) {
                v[c] = cimgBlurGPURemap(p, b);
            } else {
                v[c] = b;
            }
        }
        if ( (c == p->thresholdChannel) && (v[c] < p->threshold) ) {
            v[c] = 0.f;
        }
    }
    // the pixel as ofxsGPUFetchPixel() reads it (RGBA, alpha last)
    float unp[4];
    if (n == 1) {
        unp[0] = 0.f;
        unp[1] = 0.f;
        unp[2] = 0.f;
        unp[3] = v[0];
    } else {
        unp[0] = v[0];
        unp[1] = v[1];
        unp[2] = (n > 2) ? v[2] : 0.f;
        unp[3] = (n == 4) ? v[3] : 1.f;
    }
    float origPix[4];
    const int hasOrig = ofxsGPUFetchPixelRaw(&p->origDesc, orig, x, y, origPix);
    const float maskValue = p->mm.domask ? ofxsGPUMaskSample(&p->maskDesc, mask, x, y) : 0.f;
    float res[4] = { 0.f, 0.f, 0.f, 0.f };
    ofxsGPUPremultMaskMixPix(&p->mm, unp, n, ofxsGPUMaxValue(p->dstDesc.depth), hasOrig, origPix, maskValue, res);
    for (int c = 0; c < n; ++c) {
        ofxsGPUStore(&p->dstDesc, dst, x, y, c, res[c]);
    }
}

#endif // openfx_misc_CImgBlurKernels_h
