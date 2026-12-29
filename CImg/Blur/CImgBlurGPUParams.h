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
 * The parameter blocks of Blur 5's GPU kernels (CImgBlurKernels.h), shared by the kernels and the host code: plain C
 * with 4-byte members only, after SupportExt's gpu/ofxsGPUParams.h (doc/gpu-layer.md, Section 4.1).
 */

#ifndef openfx_misc_CImgBlurGPUParams_h
#define openfx_misc_CImgBlurGPUParams_h

// cimgBlurGPUPrepare: the temporary image of CImgFilterPluginHelper::render(), the source over the window (the
// buffer of the blur), with the boundary outside the source's bounds, and unpremultiplied if RGBA
typedef struct CImgBlurGPUPrepareParams
{
    OfxsGPUWindow win;
    OfxsGPUImageDesc srcDesc;
    OfxsGPUImageDesc dstDesc; // float, with the source's components
    int edge; // OFXS_GPU_EDGE_BLACK or OFXS_GPU_EDGE_NEAREST, on the source's bounds
    int premult;
    int premultInvert;
    int premultRule; // OFXS_GPU_PREMULT_RULE_*
} CImgBlurGPUPrepareParams;

// a pass of the blur along one axis (cimgBlurGPUSum, cimgBlurGPUReduce, cimgBlurGPUBlurReduced, cimgBlurGPUEnlarge):
// float images, and float-float ones as two buffers (hi, lo) with the same descriptor; along the other axis, the
// pixel coordinates of the input and the output are the same
typedef struct CImgBlurGPUPassParams
{
    OfxsGPUWindow win;
    OfxsGPUImageDesc srcDesc;
    OfxsGPUImageDesc dstDesc;
    int axis; // 0: along x, 1: along y
    int radius; // cimgBlurGPUSum, cimgBlurGPUBlurReduced: the 2 radius + 1 weights
    int f; // cimgBlurGPUReduce, cimgBlurGPUEnlarge: the reduction factor
    int edge; // cimgBlurGPUSum, cimgBlurGPUReduce: OFXS_GPU_EDGE_* outside [edgeLo, edgeHi] along the axis
    int edgeLo;
    int edgeHi;
    int procMask; // bit c set: channel c is blurred (the others are written as 0)
    float scaleUp; // the weights are scaled by 1 / scaleUp, an exact power of two
    float wHi; // cimgBlurGPUReduce: the weight of each sample, 1 / f, scaled, as hi + lo
    float wLo;
    int idx32; // 1 if every buffer of the pass has fewer than 2^31 samples: the fast paths index in 32 bits
} CImgBlurGPUPassParams;

// what render() makes of the blurred value b of a processed channel, whose value in the temporary image is a
// (CImgBlurGPUFinishParams.op)
#define CIMG_BLUR_GPU_OP_BLUR 0 // Blur: b
#define CIMG_BLUR_GPU_OP_LAPLACIAN 1 // Laplacian: a - b, in float
#define CIMG_BLUR_GPU_OP_SHARPEN 2 // Sharpen and Soften version 5: a + amount sharpenSoftenDelta(a - b), as in double
#define CIMG_BLUR_GPU_OP_REMAP 3 // ErodeBlur version 5: erodeBlurRemap() of b, as in double

// cimgBlurGPUFinishMaskMix: the channels that render() changed from the blurred image (with op), the others from the
// temporary image (black outside the source), and the Alpha Threshold, over the pixels of the render window that the
// temporary image has (finish); then the premult, the mask and the mix with the source (createTmpToDstCopier(), as
// ofxsGPUCopyMaskMix with the black boundary), and black and transparent elsewhere in the render window
typedef struct CImgBlurGPUFinishParams
{
    OfxsGPUWindow win;
    OfxsGPUImageDesc srcDesc; // the blurred image
    OfxsGPUImageDesc tmpDesc; // the temporary image (cimgBlurGPUPrepare)
    OfxsGPUImageDesc origDesc; // the source: the mix's, and the input alpha of the reference rule
    OfxsGPUImageDesc maskDesc;
    OfxsGPUImageDesc dstDesc;
    OfxsGPUWindow finish;
    int procMask;
    int thresholdChannel; // -1 for none
    float threshold; // the smallest float not below the Alpha Threshold: alpha < threshold as in double
    int op; // CIMG_BLUR_GPU_OP_*
    // CIMG_BLUR_GPU_OP_SHARPEN: the Amount, the Minimum and the Maximum, as float-float values (hi + lo)
    float amountHi;
    float amountLo;
    float minimumHi;
    float minimumLo;
    float maximumHi;
    float maximumLo;
    // CIMG_BLUR_GPU_OP_REMAP: the thresholds t0 and t1: b < t0 as in double is b < t0Above (the smallest float not
    // below t0), and b > t1 is b > t1Below (the largest float not above t1); crossed if t1 <= t0; t0 = t0Hi + t0Mid +
    // t0Lo exactly, and t1 - t0 (in double) as rangeHi + rangeLo
    float t0Above;
    float t1Below;
    int crossed;
    float t0Hi;
    float t0Mid;
    float t0Lo;
    float rangeHi;
    float rangeLo;
    OfxsGPUMaskMixParams mm;
} CImgBlurGPUFinishParams;

#endif // openfx_misc_CImgBlurGPUParams_h
