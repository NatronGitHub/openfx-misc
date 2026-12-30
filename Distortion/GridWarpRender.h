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
 * The render of GridWarp (GridWarp.cpp) through the sampler of IDistort, STMap and LensDistortion (Distortion.cpp):
 * each covered output pixel is the source filtered at the position that the pixel map gives, with the footprint of
 * its triangle (the filter's kernel is stretched where the warp minifies), then composited with the background,
 * the morph dissolve, Background Mix and the mask.
 */

#ifndef openfx_misc_Distortion_GridWarpRender_h
#define openfx_misc_Distortion_GridWarpRender_h

#include "ofxsImageEffect.h"
#include "ofxsFilter.h"
#include "ofxsMaskMix.h"

#include "GridWarpMesh.h"

// where the warped image is not defined (outside the destination grid), and what Background Mix blends with
enum GridWarpBackgroundEnum
{
    eGridWarpBackgroundBlack = 0, // transparent black
    eGridWarpBackgroundSource, // the unwarped Source
    eGridWarpBackgroundDestination, // the unwarped Destination
    eGridWarpBackgroundBackground, // the Background input
};

struct GridWarpRenderArgs
{
    OFX::Image* dstImg = nullptr; // the output
    OfxRectI renderWindow = {0, 0, 0, 0};
    OfxPointD renderScale = {1., 1.};
    // the pixel map of the render window, and the images sampled through its maps 0 and 1: without morph, only
    // map 0, with a weight of 1; with morph, (1 - morphMix) sampled[0] + morphMix sampled[1] (a null image is
    // transparent black)
    const GridWarpMesh::PixelMap* map = nullptr;
    const OFX::Image* sampled[2] = {nullptr, nullptr};
    bool morph = false;
    double sourceSize[2] = {1., 1.}; // the size of each sampled image's RoD, in pixels (bounds the kernels)
    double morphMix = 0.;
    // the background (null: transparent black), and Background Mix
    const OFX::Image* background = nullptr;
    double backgroundMix = 0.;
    // the unwarped Source, which the mask dissolves with and whose unprocessed channels are copied
    const OFX::Image* srcImg = nullptr;
    // the mask (doMasking): the channel maskComponent of maskImg, where a missing image or pixel is 0 (without
    // doMasking, the weight is 1)
    bool doMasking = false;
    const OFX::Image* maskImg = nullptr;
    int maskComponent = 0;
    bool maskInvert = false;
    bool maskFringe = false;
    bool processR = true, processG = true, processB = true, processA = true;
    OFX::FilterEnum filter = OFX::eFilterCubic;
    bool rangeClamp = false; // Deringing (ofxsFilterClampsRange)
    bool clipNegative = false; // Clamp: the negative output values are set to 0
    bool blackOutside = true;
};

// The size of an image's RoD in pixels at the render scale (at least 1, and finite for an infinite RoD), as the
// sampler of Distortion.cpp computes it, and the widest kernel that the sampler stretches for an image of that size,
// in its pixels: the bounds of the kernels of the render, which the RoI follows.
double gridWarpSourceSize(const OfxRectD& rod, const OfxPointD& renderScale, double par);
double gridWarpMaxKernelWidth(double sourceSize);

// Renders args (the processor of Distortion.cpp, multi-threaded). Fails the render (throws) for an unsupported depth
// or component count.
void gridWarpRender(OFX::ImageEffect& effect, const GridWarpRenderArgs& args);

#endif // openfx_misc_Distortion_GridWarpRender_h
