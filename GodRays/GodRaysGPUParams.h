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
 * The parameter blocks of GodRays 2's GPU kernels (GodRaysKernels.h), which GodRaysGPU.h fills: as SupportExt's
 * (gpu/ofxsGPUParams.h), 4-byte members only, the launch window first, under 4 KB.
 */

#ifndef OFXMISC_GODRAYSGPUPARAMS_H
#define OFXMISC_GODRAYSGPUPARAMS_H

// (no include: SupportExt's gpu/ofxsGPUParams.h comes first, from the kernels or from ofxsGPUTransform.h)

// A color factor of each channel, beyond the float range too: (m[2c] + m[2c + 1]) 2^e[c], the float-float mantissa
// 0 or of magnitude in [0.5, 1), or infinite or NaN
typedef struct GodRaysGPUColor
{
    float m[8];
    int e[4];
} GodRaysGPUColor;

// godRaysGPUImage0: the image 0 over the window
typedef struct GodRaysGPUImage0Params
{
    OfxsGPUWindow win;
    OfxsGPUTransformParams t; // the source and the image; with transformed, the source's transform and its filter
    int transformed; // 1: the source is filtered through the transform that the host attached to it
    GodRaysGPUColor color;
} GodRaysGPUImage0Params;

// godRaysGPUPass: one pass over the window. t: the previous image (srcDesc), the next one (dstDesc), the inverse
// transform, the filter; t.bounds is the computed part of the previous image, t.rod its box, and t.blackOutside
// says that its taps beyond the box are black
typedef struct GodRaysGPUPassParams
{
    OfxsGPUWindow win;
    OfxsGPUTransformParams t;
    OfxsGPUWindow tbox; // the box of the transformed image
    int blackOutside; // 1: each term is black beyond its box
    int samples; // 0: the transformed image is black everywhere
    int isMax; // Max
    int rows; // 1: the taps are along x, then along y; 0: along y, then along x
    float slope[2]; // the source line's: across per along (hi, lo)
    float widthAlong[2]; // the filter's widths, and their inverses (hi, lo)
    float widthAcross[2];
    float invWidthAlong[2];
    float invWidthAcross[2];
    GodRaysGPUColor color;
} GodRaysGPUPassParams;

// godRaysGPUOutput: the output over the window
typedef struct GodRaysGPUOutputParams
{
    OfxsGPUWindow win;
    OfxsGPUImageDesc imgDesc; // the last image
    OfxsGPUImageDesc srcDesc;
    OfxsGPUImageDesc maskDesc;
    OfxsGPUImageDesc dstDesc;
    OfxsGPUWindow box; // the last image's box
    int hasImage; // 0: the image is empty, and the output black before the mask and Mix
    int blackOutside;
    int clipNegative;
    int process[4]; // per channel, 0: the output is the source's
    OfxsGPUMaskMixParams mm;
} GodRaysGPUOutputParams;

#endif // OFXMISC_GODRAYSGPUPARAMS_H
