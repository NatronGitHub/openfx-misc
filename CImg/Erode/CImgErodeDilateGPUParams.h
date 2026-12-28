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
 * The parameter block of the GPU pass of CImgErode 3 and CImgDilate 3 (CImgErodeDilateKernels.h), shared by the
 * kernel and the host code: plain C with 4-byte members only, after SupportExt's gpu/ofxsGPUParams.h
 * (doc/gpu-layer.md, Section 4.1). The other kernels of their render are Blur 5's (CImg/Blur/CImgBlurGPUParams.h).
 */

#ifndef openfx_misc_CImgErodeDilateGPUParams_h
#define openfx_misc_CImgErodeDilateGPUParams_h

// cimgErodeDilateGPUPass: the minimum (isMin) or the maximum along one axis over radius pixels on each side, the
// coordinate along the axis clamped to [edgeLo, edgeHi] (the CPU's buffer); float images, and along the other axis
// the pixel coordinates of the input and the output are the same
typedef struct CImgErodeDilateGPUPassParams
{
    OfxsGPUWindow win;
    OfxsGPUImageDesc srcDesc;
    OfxsGPUImageDesc dstDesc;
    int axis; // 0: along x, 1: along y
    int radius;
    int edgeLo;
    int edgeHi;
    int procMask; // bit c set: channel c is processed (the others are written as 0)
    int isMin; // 1: the minimum (erode), 0: the maximum (dilate)
} CImgErodeDilateGPUPassParams;

#endif // openfx_misc_CImgErodeDilateGPUParams_h
