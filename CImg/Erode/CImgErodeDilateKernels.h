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
 * The GPU kernels of CImgErode 3 and CImgDilate 3, in SupportExt's kernel dialect (doc/gpu-layer.md, Section 3):
 * Blur 5's kernels for the steps of CImgFilterPluginHelper::render() (cimgBlurGPUPrepare, the temporary image, and
 * cimgBlurGPUFinishMaskMix, the premult, mask and mix), and the pass of cimgMorphoAxis() (CImg/CImgMorpho.h), whose
 * minimum and maximum are those of cimgMorphoOp(): NaN if a sample is NaN, and -0 below +0, the CPU's own selection
 * (on a device that flushes denormals, a denormal may compare equal to 0).
 */

#ifndef openfx_misc_CImgErodeDilateKernels_h
#define openfx_misc_CImgErodeDilateKernels_h

#include "../Blur/CImgBlurKernels.h"
#include "CImgErodeDilateGPUParams.h"

// cimgMorphoOp(): the minimum (isMin) or the maximum of a and b, NaN if either is NaN, -0 below +0
OFXS_GPU_FUNC float
cimgErodeDilateGPUOp(int isMin,
                     float a,
                     float b)
{
    if ( isnan(a) || isnan(b) ) {
        return OFXS_GPU_NAN;
    }
    if (a == b) { // only the signs of zeros may differ
        return ( (signbit(a) ? 1 : 0) == isMin ) ? a : b;
    }

    return ( (b < a ? 1 : 0) == isMin ) ? b : a;
}

// cimgMorphoLine(), with the window clamped to [edgeLo, edgeHi] (the CPU extends the line by its end samples, which
// changes neither the minimum nor the maximum): buffers 1 src (float), 2 dst (float)
OFXS_GPU_KERNEL(cimgErodeDilateGPUPass)(OFXS_GPU_ARG_PARAMS(CImgErodeDilateGPUPassParams, p),
                                        OFXS_GPU_ARG_BUFFER(const float, src, 1),
                                        OFXS_GPU_ARG_BUFFER(float, dst, 2) OFXS_GPU_KERNEL_IDS)
{
    const int x = p->win.x1 + OFXS_GPU_ID_X;
    const int y = p->win.y1 + OFXS_GPU_ID_Y;

    if ( (x >= p->win.x2) || (y >= p->win.y2) ) {
        return;
    }
    const OFXS_GPU_INT64 q0 = (p->axis == 0) ? x : y;
    const int o = (p->axis == 0) ? y : x;
    const int r = p->radius;
    for (int c = 0; c < p->dstDesc.nComponents; ++c) {
        float v = 0.f;
        if ( (p->procMask >> c) & 1 ) {
            for (int k = -r; k <= r; ++k) {
                OFXS_GPU_INT64 q = q0 + k;
                cimgBlurGPUEdge(OFXS_GPU_EDGE_NEAREST, p->edgeLo, p->edgeHi, &q);
                const float t = (p->axis == 0) ? cimgBlurGPURead(&p->srcDesc, src, q, o, c) :
                                cimgBlurGPURead(&p->srcDesc, src, o, q, c);
                v = (k == -r) ? t : cimgErodeDilateGPUOp(p->isMin, v, t);
            }
        }
        dst[ofxsGPUSampleIndex(&p->dstDesc, x, y, c)] = v;
    }
}

#endif // openfx_misc_CImgErodeDilateKernels_h
