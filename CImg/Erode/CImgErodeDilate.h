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
 * Shared implementation of the OFX CImgErode and CImgDilate plugins.
 *
 * Both plugins are the same filter with the sign of the size swapped:
 * a positive size erodes in CImgErode and dilates in CImgDilate.
 * This header must be included by exactly one .cpp per plugin, which
 * instantiates CImgErodeDilatePluginFactory<dilate> and registers it.
 */

#ifndef Misc_CImgErodeDilate_h
#define Misc_CImgErodeDilate_h

#include <memory>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <vector>
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#include <windows.h>
#endif

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsCopier.h"
#include "ofxsGPU.h"
#include "../Blur/CImgBlurGPUParams.h"
#include "CImgErodeDilateGPUParams.h"

#include "CImgFilter.h"
#include "CImgMorpho.h"

OFXS_GPU_DECLARE_KERNELS(CImgErodeDilateKernels) // CImgErodeDilateKernels.h, embedded by supportext_gpu_kernels()

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginGrouping      "Filter"
#define kPluginDescriptionCommon \
    "Different sizes can be given for the x and y axis.\n"
#define kPluginDescriptionNaN \
    "A NaN anywhere in the structuring element of a pixel gives NaN there.\n"
#define kPluginDescriptionCImg \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kErodePluginName          "ErodeCImg"
#define kErodePluginDescription \
    "Erode (or dilate) input stream by a rectangular structuring element of specified size and Neumann boundary conditions (pixels out of the image get the value of the nearest pixel).\n" \
    "A negative size will perform a dilation instead of an erosion.\n" \
    kPluginDescriptionCommon \
    kPluginDescriptionNaN \
    kPluginDescriptionCImg
#define kErodePluginIdentifier    "net.sf.cimg.CImgErode"

#define kDilatePluginName          "DilateCImg"
#define kDilatePluginDescription \
    "Dilate (or erode) input stream by a rectangular structuring element of specified size and Neumann boundary conditions (pixels out of the image get the value of the nearest pixel).\n" \
    "A negative size will perform an erosion instead of a dilation.\n" \
    kPluginDescriptionCommon \
    kPluginDescriptionNaN \
    kPluginDescriptionCImg
#define kDilatePluginIdentifier    "net.sf.cimg.CImgDilate"

// History (both plugins):
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: add expand rod parameter
// version 2.2: NaN/inf-safe premultiply (SupportExt #73, #79)
// version 3.0: the default size is 0 (no change), as in the reference; the size is fractional, in canonical
//              units: each radius is the size (x: divided by the pixel aspect ratio) rounded half away from 0;
//              pixels outside the source get the value of the nearest pixel; no unpremultiplication by default;
//              version 2 (default size 1, integer sizes) is kept for backward compatibility
//              (#557, in version 3.0, not released yet) the weight of the mask (after Invert Mask and Fringe) times
//              Mix is clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the
//              effect
// in place (version 3 is not released, openfx-supportext#414): with (Un)premult checked, the colour is divided by
//      the input alpha only where it is in (0, 1) and multiplied back by that alpha (black where it is 0 or less,
//      processed as it is where it is 1 or more), and the alpha is left unchanged (A is then disabled);
//      connecting a premultiplied Source no longer checks (Un)premult
// in place (versions 2.2 and 3.0 are not released, #862): a NaN anywhere in the structuring element of a pixel
//      gives NaN there, whatever the render window (CImg's erode() and dilate() gave a NaN result that depended on
//      where the NaN fell in the tile), and the ends of a line of radius + 2 pixels get the minimum or maximum over
//      their element, not over the whole line
// in place (version 3.0 is not released, #831): renders on the GPU with OpenCL and Metal on OFX 1.5 hosts, with the
//      CPU's minimum and maximum (renderGPU()); very large structuring elements render on the CPU
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kVersionPremultReference 3 // the first major version with the reference (un)premult rule
                                   // (PremultRuleEnum::ePremultRuleReference, openfx-supportext#414)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMajorOld 2 // version 2, kept for backward compatibility
#define kPluginVersionMinorOld 2
// the first version with fractional sizes, rounded to the nearest radius (kParamSize is a Double2DParam)
constexpr unsigned int kPluginVersionFractionalSize = 3;
// the first version that renders on the GPU (renderGPU()), with OpenCL and Metal on OFX 1.5 hosts
constexpr unsigned int kPluginVersionGPU = 3;
// the GPU's cost cap (renderGPU()): the samples that the passes of a render read, at most, in about 0.1 s on an
// Apple M5 Pro (Metal) and 0.2 s on an NVIDIA A10G (OpenCL) for the two launches (2026-12-28): a 4K RGBA render up to
// a radius of about 15 on both axes, an HD one up to about 60. It bounds the launch time against the drivers'
// timeouts, and is calibrated on these two fast devices only: a GPU 5 to 10 times slower takes about 0.5 to 2 s at
// the cap, which only the slowest bring near Windows' default of 2 s; past its timeout, a launch is stopped by the
// driver (Windows resets the GPU, Metal aborts the command buffer).
constexpr double kGPUMaxReads = 2e9;

#define kSupportsComponentRemapping 1
#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety OFX::eRenderFullySafe
#if cimg_use_openmp!=0
#define kHostFrameThreading false
#else
#define kHostFrameThreading true
#endif
#define kSupportsRGBA true
#define kSupportsRGB true
#define kSupportsXY true
#define kSupportsAlpha true

#define kParamSize "size"
#define kParamSizeLabel "Size"
#define kParamSizeHint "Size of the rectangular structuring element, in canonical units (x is in pixels times the pixel " \
    "aspect ratio PAR). Each radius r is the size (x: divided by the PAR) rounded half away from zero, and the element " \
    "is 2*r+1 pixels wide, so its width is always odd: W pixels is a size of (W-1)/2 (x: times the PAR), and a size " \
    "strictly between -0.5 and 0.5 (x: times the PAR) leaves that axis unchanged. E.g. 1.5 with a PAR of 1.0667 is " \
    "a radius of 1 in x and 2 in y. The radius is rounded after scaling to the render scale, so a small size is relatively " \
    "stronger at a proxy scale."
#define kParamSizeHintOld "Width/height of the rectangular structuring element is 2*size+1, in pixel units (>=0). " \
    "For a single fractional size s in canonical units (canonical x is pixel x times the pixel aspect ratio PAR), use " \
    "round(s/PAR) for x and round(s) for y: e.g. s = 1.5 with PAR = 1.0667 is (1, 2)."
#define kParamSizeDefault 0
#define kParamSizeDefaultOld 1 // version 2

#define kParamExpandRoD "expandRoD"
#define kParamExpandRoDLabel "Expand RoD"
#define kErodeParamExpandRoDHint "Expand the source region of definition by the radius of the structuring element where size is negative"
#define kDilateParamExpandRoDHint "Expand the source region of definition by the radius of the structuring element where size is positive"


// parameter values at a given time
struct CImgErodeDilateParams
{
    double sx; // signed size in pixels at render scale 1 (version 3: divided by the PAR)
    double sy;
    bool expandRod;
};

// dilate=false: CImgErode (positive size erodes), dilate=true: CImgDilate (positive size dilates)
template <bool dilate>
class CImgErodeDilatePlugin
    : public CImgFilterPluginHelper<CImgErodeDilateParams, false>
{
public:

    CImgErodeDilatePlugin(OfxImageEffectHandle handle,
                          unsigned int majorVersion)
        : CImgFilterPluginHelper<CImgErodeDilateParams, false>(handle, /*usesMask=*/false, kSupportsComponentRemapping, kSupportsTiles, kSupportsMultiResolution, kSupportsRenderScale,
                                                               /*defaultUnpremult=*/ majorVersion < kPluginVersionFractionalSize)
        , _fractionalSize(majorVersion >= kPluginVersionFractionalSize)
        , _gpuRender(majorVersion >= kPluginVersionGPU)
        , _size(NULL)
        , _sizeOld(NULL)
        , _expandRod(NULL)
    {
        setMaskClamp( OFX::ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) );
        setPremultRule( OFX::ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
        if (_fractionalSize) {
            _size = fetchDouble2DParam(kParamSize);
        } else {
            _sizeOld = fetchInt2DParam(kParamSize);
        }
        _expandRod = fetchBooleanParam(kParamExpandRoD);
        assert( (_size || _sizeOld) && _expandRod );
        updateGPUSupport();
    }

    virtual void changedClip(const OFX::InstanceChangedArgs &args,
                             const std::string &clipName) OVERRIDE FINAL
    {
        CImgFilterPluginHelper<CImgErodeDilateParams, false>::changedClip(args, clipName);
        if (clipName == kOfxImageEffectSimpleSourceClipName) {
            updateGPUSupport();
        }
    }

    // _gpuRender: the GPU layer keeps the buffers of finished renders for reuse (OpenCL) until the next render or
    // the unload; a purge releases them
    virtual void purgeCaches() OVERRIDE FINAL
    {
        CImgFilterPluginHelper<CImgErodeDilateParams, false>::purgeCaches();
        if (_gpuRender) {
            OFX::ofxsGPUPurge();
        }
    }

    // _gpuRender: the GPU APIs of renderGPU()
    static OFX::GPUApiSet gpuApis()
    {
        return OFX::GPUApiSet{OFX::GPUApiEnum::eGPUApiOpenCL, OFX::GPUApiEnum::eGPUApiMetal};
    }

    virtual void getValuesAtTime(double time,
                                 CImgErodeDilateParams& params) OVERRIDE FINAL
    {
        if (_fractionalSize) {
            _size->getValueAtTime(time, params.sx, params.sy);
            // a PAR that is not > 0 (or a disconnected Source) is 1
            params.sx /= OFX::Coords::parOrOne( (_srcClip && _srcClip->isConnected()) ? _srcClip->getPixelAspectRatio() : 0. );
        } else {
            int sx, sy;
            _sizeOld->getValueAtTime(time, sx, sy);
            params.sx = sx;
            params.sy = sy;
        }
        _expandRod->getValueAtTime(time, params.expandRod);
    }

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    // only called if mix != 0.
    virtual void getRoI(const OfxRectI& rect,
                        const OfxPointD& renderScale,
                        const CImgErodeDilateParams& params,
                        OfxRectI* roi) OVERRIDE FINAL
    {
        cimgPadRect(rect, padRadius(params.sx, renderScale.x), padRadius(params.sy, renderScale.y), roi);
    }

    bool getRegionOfDefinition(const OfxRectI& srcRoD,
                               const OfxPointD& renderScale,
                               const CImgErodeDilateParams& params,
                               OfxRectI* dstRoD) OVERRIDE FINAL
    {
        if (params.expandRod) {
            // the RoD grows only where the filter dilates:
            // for a negative size in Erode, for a positive size in Dilate
            const bool dilateX = dilate ? (params.sx > 0) : (params.sx < 0);
            const bool dilateY = dilate ? (params.sy > 0) : (params.sy < 0);
            int delta_pix_x = dilateX ? padRadius(params.sx, renderScale.x) : 0;
            int delta_pix_y = dilateY ? padRadius(params.sy, renderScale.y) : 0;
            cimgPadRect(srcRoD, delta_pix_x, delta_pix_y, dstRoD);

            return true;
        } else {
            return false;
        }
    }

    virtual void render(const OFX::RenderArguments &args,
                        const CImgErodeDilateParams& params,
                        int /*x1*/,
                        int /*y1*/,
                        cimg_library::CImg<cimgpix_t>& /*mask*/,
                        cimg_library::CImg<cimgpix_t>& cimg,
                        int /*alphaChannel*/) OVERRIDE FINAL
    {
        // PROCESSING.
        // This is the only place where the actual processing takes place
        // positive sizes first (erode in Erode, dilate in Dilate), then negative sizes (the opposite operation)
        // (a radius of 0 on one axis gives a structuring element of width 1 there)
        const int rx = radius(params.sx, args.renderScale.x);
        const int ry = radius(params.sy, args.renderScale.y);
        if ( (params.sx > 0) || (params.sy > 0) ) {
            cimgMorpho(cimg, !dilate, params.sx > 0 ? rx : 0, params.sy > 0 ? ry : 0);
        }
        if ( abort() ) { return; }
        if ( (params.sx < 0) || (params.sy < 0) ) {
            cimgMorpho(cimg, dilate, params.sx < 0 ? rx : 0, params.sy < 0 ? ry : 0);
        }
    }

    // _gpuRender, on the GPU: the steps of CImgFilterPluginHelper::render() (the temporary image, unpremultiplied,
    // with the nearest pixel outside the source, then the processed channels, then the premult, mask and mix), with
    // Blur 5's kernels (CImg/Blur/CImgBlurKernels.h), and those of render(): one pass of cimgErodeDilateGPUPass along
    // each axis whose radius is not 0, in render()'s order, clamped to the CPU's buffer. Its minimum and maximum are
    // cimgMorphoOp()'s (CImg/CImgMorpho.h), NaN and -0 included; the (Un)premult of the first and last steps divides
    // and multiplies in float, within the GPU tolerance of the CPU (G50). Throws a GPUError, and the host renders on
    // the CPU, for the images that the CPU render handles and for the structuring elements over the cost cap
    // (kGPUMaxReads).
    virtual void renderGPU(const OFX::RenderArguments &args) OVERRIDE FINAL
    {
        const OFX::GPUApiEnum api = OFX::ofxsGPUApiFromArgs(args);
        if (!_gpuRender || api == OFX::GPUApiEnum::eGPUApiNone) {
            gpuFail("this plug-in renders on the CPU");
        }
        const double time = args.time;
        const OfxRectI& renderWindow = args.renderWindow;
        OFX::auto_ptr<OFX::Image> dst( _dstClip->fetchImage(time) );
        if ( !dst.get() ) {
            OFX::throwSuiteStatusException(kOfxStatFailed);
        }
        OFX::auto_ptr<const OFX::Image> src( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->fetchImage(time) : 0 );
        const OFX::PixelComponentEnum components = dst->getPixelComponents();
        const int n = dst->getPixelComponentCount();
        if ( !src.get() || (dst->getPixelDepth() != OFX::eBitDepthFloat) || (src->getPixelDepth() != OFX::eBitDepthFloat) ||
             (src->getPixelComponents() != components) || (components == OFX::ePixelComponentXY) || (n < 1) || (n > 4) ) {
            gpuFail("no source, or images that the CPU render handles");
        }
        CImgErodeDilateParams params{};
        getValuesAtTime(time, params);
        assert(_supportsComponentRemapping && _supportsTiles && _fractionalSize);
        bool processR = true, processG = true, processB = true, processA = true;
        if (_processR) {
            _processR->getValueAtTime(time, processR);
            _processG->getValueAtTime(time, processG);
            _processB->getValueAtTime(time, processB);
            _processA->getValueAtTime(time, processA);
        }
        bool premult = _premult ? _premult->getValueAtTime(time) : false;
        if (!processR && !processG && !processB) {
            premult = false;
        }
        const double mix = _mix->getValueAtTime(time);
        const bool maskInvert = _maskInvert->getValueAtTime(time);
        const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
        OFX::auto_ptr<const OFX::Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
        if ( mask.get() && (mask->getPixelDepth() != OFX::eBitDepthFloat) ) {
            gpuFail("a mask that the CPU render handles");
        }
        if ( premultAlphaLeftOut(time, false) ) {
            processA = false;
        }

        const OFX::GPUImage gSrc( src.get() );
        const OFX::GPUImage gDst( dst.get() );
        const OFX::GPUImage gMask( mask.get() );
        OFX::GPURender render(api, args);
        OfxsGPUCopyParams cp;
        std::memset( &cp, 0, sizeof(cp) );
        cp.origDesc = gSrc.desc();
        cp.maskDesc = gMask.desc();
        cp.dstDesc = gDst.desc();
        cp.mm.premult = (premult && n == 4) ? 1 : 0;
        cp.mm.premultChannel = 3;
        cp.mm.premultInvert = (premult && _premultInvert && _premultInvert->getValueAtTime(time)) ? 1 : 0;
        cp.mm.premultRule = static_cast<int>(_premultRule);
        cp.mm.domask = doMasking ? 1 : 0;
        cp.mm.maskInvert = maskInvert ? 1 : 0;
        cp.mm.maskFringe = (_maskFringe && _maskFringe->getValueAtTime(time)) ? 1 : 0;
        cp.mm.maskClamp = static_cast<int>(_maskClamp);
        cp.mm.mixClamp = OFXS_GPU_MIX_CLAMP;
        cp.mm.mix = static_cast<float>(mix);
        if (OFX::ofxsMixClamped(mix, OFX::MixClampEnum::eMixClamp) == 0.) {
            // no processing: the source as it is, black outside its bounds (render()'s copy outside processWindow)
            cp.srcDesc = gSrc.desc();
            cp.srcBoundary = 0;
            cp.mm.premult = 0;
            cp.mm.premultInvert = 0;
            cp.mm.domask = 0;
            cp.mm.mix = 1.f;
            render.launch( OFX::GPUKernels::CImgErodeDilateKernels, "ofxsGPUCopyMaskMix", cp,
                           { gSrc, gSrc, gMask, OFX::ofxsGPUOutput(gDst) }, renderWindow );

            return;
        }
        // the buffer of the CPU render, srcRoI (getRoI(), within the output's RoD)
        OfxRectI dstRoD, buffer;
        OFX::Coords::toPixelEnclosing(_dstClip->getRegionOfDefinition(time), args.renderScale, _dstClip->getPixelAspectRatio(), &dstRoD);
        getRoI(renderWindow, args.renderScale, params, &buffer);
        OfxRectI window; // the pixels of renderWindow that the CPU's temporary image has
        if ( !OFX::Coords::rectIntersection(buffer, dstRoD, &buffer) ||
             !OFX::Coords::rectIntersection(renderWindow, buffer, &window) ) {
            gpuFail("an empty buffer");
        }
        // the processed channels (render()'s cimg)
        const int procMask = (n == 1) ? (processA ? 1 : 0)
                             : ( (processR ? 1 : 0) | (processG ? 2 : 0) | (processB ? 4 : 0) | ( (processA && n == 4) ? 8 : 0 ) );
        // the passes of render() (step 2 below): the positive sizes first (erode in Erode, dilate in Dilate), then the
        // negative ones, along x then y, each pass over the pixels that the next ones read (the last one: the window)
        struct Pass
        {
            int axis;
            int radius;
            bool isMin;
            OfxRectI out;
        };
        std::vector<Pass> passes;
        if (procMask != 0) {
            // a radius beyond the buffer gives the same windows (cimgMorphoLine()): the whole line
            const int rx = (std::min)(radius(params.sx, args.renderScale.x), buffer.x2 - buffer.x1 - 1);
            const int ry = (std::min)(radius(params.sy, args.renderScale.y), buffer.y2 - buffer.y1 - 1);
            for (int sign = 1; sign >= -1; sign -= 2) {
                const bool isMin = (sign > 0) != dilate;
                if ( (params.sx * sign > 0) && (rx > 0) ) {
                    passes.push_back( Pass{0, rx, isMin, window} );
                }
                if ( (params.sy * sign > 0) && (ry > 0) ) {
                    passes.push_back( Pass{1, ry, isMin, window} );
                }
            }
        }
        for (std::size_t k = passes.size(); k > 1; --k) {
            const Pass& next = passes[k - 1];
            OfxRectI r = next.out;
            if (next.axis == 0) {
                r.x1 -= next.radius;
                r.x2 += next.radius;
            } else {
                r.y1 -= next.radius;
                r.y2 += next.radius;
            }
            OFX::Coords::rectIntersection(r, buffer, &passes[k - 2].out); // not empty: it contains next.out
        }
        // the cost cap: a pass reads 2 radius + 1 samples per processed sample, where the CPU's cimgMorphoLine()
        // takes a few operations whatever the radius; a render over kGPUMaxReads renders on the CPU, so that every
        // launch stays far within the devices' watchdogs (Windows' TDR, Metal's command buffer timeout)
        double reads = 0.;
        for (const Pass& pass : passes) {
            reads += (2. * pass.radius + 1.) * ( static_cast<double>(pass.out.x2 - pass.out.x1) * (pass.out.y2 - pass.out.y1) ) *
                     procChannels(procMask);
        }
        if (reads > kGPUMaxReads) {
            gpuFail("a structuring element too large for the GPU");
        }
        // 1- the temporary image, unpremultiplied, with the nearest pixel outside the source (getBoundary())
        const OFX::GPUBuffer tmp = render.scratch(buffer, n);
        {
            CImgBlurGPUPrepareParams pp;
            std::memset( &pp, 0, sizeof(pp) );
            pp.srcDesc = gSrc.desc();
            pp.dstDesc = tmp.desc();
            pp.edge = OFXS_GPU_EDGE_NEAREST;
            pp.premult = cp.mm.premult;
            pp.premultInvert = cp.mm.premultInvert;
            pp.premultRule = cp.mm.premultRule;
            render.launch( OFX::GPUKernels::CImgErodeDilateKernels, "cimgBlurGPUPrepare", pp,
                           { gSrc, OFX::ofxsGPUOutput(tmp) }, buffer );
        }
        // 2- the passes
        std::vector<OFX::GPUBuffer> outs;
        outs.reserve( passes.size() );
        for (const Pass& pass : passes) {
            const OFX::GPUBuffer& in = outs.empty() ? tmp : outs.back();
            outs.push_back( render.scratch(pass.out, n) );
            CImgErodeDilateGPUPassParams p;
            std::memset( &p, 0, sizeof(p) );
            p.srcDesc = in.desc();
            p.dstDesc = outs.back().desc();
            p.axis = pass.axis;
            p.radius = pass.radius;
            p.edgeLo = (pass.axis == 0) ? buffer.x1 : buffer.y1;
            p.edgeHi = ( (pass.axis == 0) ? buffer.x2 : buffer.y2 ) - 1;
            p.procMask = procMask;
            p.isMin = pass.isMin ? 1 : 0;
            render.launch( OFX::GPUKernels::CImgErodeDilateKernels, "cimgErodeDilateGPUPass", p,
                           { in, OFX::ofxsGPUOutput( outs.back() ) }, pass.out );
        }
        const OFX::GPUBuffer& result = outs.empty() ? tmp : outs.back();
        // 3- the processed channels into the temporary image, over the window, then 4- premult, mask and mix
        // (createTmpToDstCopier()) over the render window: black outside the window
        CImgBlurGPUFinishParams fp;
        std::memset( &fp, 0, sizeof(fp) );
        fp.srcDesc = result.desc();
        fp.tmpDesc = tmp.desc();
        fp.origDesc = gSrc.desc();
        fp.maskDesc = gMask.desc();
        fp.dstDesc = gDst.desc();
        fp.finish.x1 = window.x1;
        fp.finish.y1 = window.y1;
        fp.finish.x2 = window.x2;
        fp.finish.y2 = window.y2;
        fp.procMask = outs.empty() ? 0 : procMask;
        fp.thresholdChannel = -1;
        fp.op = CIMG_BLUR_GPU_OP_BLUR;
        fp.mm = cp.mm;
        render.launch( OFX::GPUKernels::CImgErodeDilateKernels, "cimgBlurGPUFinishMaskMix", fp,
                       { result, tmp, gSrc, gMask, OFX::ofxsGPUOutput(gDst) }, renderWindow );
    } // renderGPU

    virtual bool isIdentity(const OFX::IsIdentityArguments &args,
                            const CImgErodeDilateParams& params) OVERRIDE FINAL
    {
        if (_fractionalSize) {
            return radius(params.sx, args.renderScale.x) == 0 && radius(params.sy, args.renderScale.y) == 0;
        }

        // version 2 (kept as it was): the signed sizes are rounded down
        return (std::floor(params.sx * args.renderScale.x) == 0 && std::floor(params.sy * args.renderScale.y) == 0);
    };

    // version 3: pixels outside the source get the value of the nearest pixel (inside the image, CImg's erode()
    // and dilate() do the same), so that a dilation of negative values or an erosion near the edge of the
    // expanded RoD does not see black; version 2: black, as it was
    virtual int getBoundary(const CImgErodeDilateParams& /*params*/) OVERRIDE FINAL { return _fractionalSize ? 1 : 0; }

private:
    // _gpuRender: the instance declares the GPU APIs except for an XY source, which renders on the CPU
    void updateGPUSupport()
    {
        if (!_gpuRender) {
            return;
        }
        const bool ok = !_srcClip || (_srcClip->getPixelComponents() != OFX::ePixelComponentXY);
        OFX::ofxsGPUSetInstanceSupport( *this, ok ? gpuApis() : OFX::GPUApiSet() );
    }

    [[noreturn]] static void gpuFail(const char* message)
    {
        throw OFX::GPUError(kOfxStatGPURenderFailed, std::string(dilate ? "Dilate: " : "Erode: ") + message);
    }

    // the number of channels of a procMask
    static int procChannels(int procMask)
    {
        return (procMask & 1) + ( (procMask >> 1) & 1 ) + ( (procMask >> 2) & 1 ) + ( (procMask >> 3) & 1 );
    }

    // The radius in pixels of the structuring element for a signed size in pixels: version 3 rounds half away
    // from zero (a size of 0.5 is a radius of 1), version 2 rounds down.
    int radius(double size,
               double renderScale) const
    {
        return _fractionalSize ? cimgRadius(size, renderScale) : (int)std::floor(std::abs(size) * renderScale);
    }

    // The padding of the RoI and RoD: the radius (version 2: rounded up, as it was)
    int padRadius(double size,
                  double renderScale) const
    {
        return _fractionalSize ? radius(size, renderScale) : (int)std::ceil(std::abs(size) * renderScale);
    }

    const bool _fractionalSize; // version 3 and later
    const bool _gpuRender; // version 3 and later (kPluginVersionGPU): renders on the GPU (renderGPU())
    // params
    OFX::Double2DParam *_size; // version 3 and later
    OFX::Int2DParam *_sizeOld; // version 2
    OFX::BooleanParam* _expandRod;
};


// one factory class per version: the Support library allows one instance of each factory class
template <bool dilate, unsigned int majorVersion>
class CImgErodeDilatePluginFactory
    : public OFX::PluginFactoryHelper<CImgErodeDilatePluginFactory<dilate, majorVersion> >
{
public:
    CImgErodeDilatePluginFactory(const std::string & id,
                                 unsigned int verMin)
        : OFX::PluginFactoryHelper<CImgErodeDilatePluginFactory<dilate, majorVersion> >(id, majorVersion, verMin)
    {
    }

    virtual void load() OVERRIDE FINAL
    {
        OFX::ofxsThreadSuiteCheck();
        if (majorVersion >= kPluginVersionGPU) {
            OFX::ofxsGPULoad();
        }
    }

    virtual void unload() OVERRIDE FINAL
    {
        if (majorVersion >= kPluginVersionGPU) {
            OFX::ofxsGPUUnload();
        }
    }

    virtual void describe(OFX::ImageEffectDescriptor &desc) OVERRIDE FINAL;
    virtual void describeInContext(OFX::ImageEffectDescriptor &desc, OFX::ContextEnum context) OVERRIDE FINAL;
    virtual OFX::ImageEffect* createInstance(OfxImageEffectHandle handle, OFX::ContextEnum context) OVERRIDE FINAL;
};

template <bool dilate, unsigned int majorVersion>
void
CImgErodeDilatePluginFactory<dilate, majorVersion>::describe(OFX::ImageEffectDescriptor& desc)
{
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);
    // basic labels
    desc.setLabel(dilate ? kDilatePluginName : kErodePluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(dilate ? kDilatePluginDescription : kErodePluginDescription);

    // add supported context
    desc.addSupportedContext(OFX::eContextFilter);
    desc.addSupportedContext(OFX::eContextGeneral);

    // add supported pixel depths
    //desc.addSupportedBitDepth(eBitDepthUByte);
    //desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(OFX::eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(kHostFrameThreading);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(true);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    if (majorVersion >= kPluginVersionGPU) {
        // renders on the GPU (renderGPU())
        OFX::ofxsGPUDescribe( desc, CImgErodeDilatePlugin<dilate>::gpuApis() );
    }

#ifdef OFX_EXTENSIONS_NATRON
    if (!dilate) {
        // historically, only Erode sets the channel selector
        desc.setChannelSelector(OFX::ePixelComponentRGBA); // Enable alpha by default, so it works OK on masks
    }
#endif
}

template <bool dilate, unsigned int majorVersion>
void
CImgErodeDilatePluginFactory<dilate, majorVersion>::describeInContext(OFX::ImageEffectDescriptor& desc,
                                                        OFX::ContextEnum context)
{
    // create the clips and params
    OFX::PageParamDescriptor *page = CImgErodeDilatePlugin<dilate>::describeInContextBegin(desc, context,
                                                                                           kSupportsRGBA,
                                                                                           kSupportsRGB,
                                                                                           kSupportsXY,
                                                                                           kSupportsAlpha,
                                                                                           kSupportsTiles,
                                                                                           /*processRGB=*/ true,
                                                                                           /*processAlpha*/ true,      // Enable alpha by default, so it works OK on masks
                                                                                           /*processIsSecret=*/ false);

    if (majorVersion >= kPluginVersionFractionalSize) {
        OFX::Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamSize);
        param->setLabel(kParamSizeLabel);
        param->setHint(kParamSizeHint);
        param->setDoubleType(OFX::eDoubleTypeXY);
        param->setRange(-1000, -1000, 1000, 1000);
        param->setDisplayRange(-100, -100, 100, 100);
        param->setDefault(kParamSizeDefault, kParamSizeDefault);
        param->setDigits(1);
        param->setIncrement(0.5);
        if (page) {
            page->addChild(*param);
        }
    } else {
        OFX::Int2DParamDescriptor *param = desc.defineInt2DParam(kParamSize);
        param->setLabel(kParamSizeLabel);
        param->setHint(kParamSizeHintOld);
        param->setRange(-1000, -1000, 1000, 1000);
        param->setDisplayRange(-100, -100, 100, 100);
        param->setDefault(kParamSizeDefaultOld, kParamSizeDefaultOld);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        OFX::BooleanParamDescriptor *param = desc.defineBooleanParam(kParamExpandRoD);
        param->setLabel(kParamExpandRoDLabel);
        param->setHint(dilate ? kDilateParamExpandRoDHint : kErodeParamExpandRoDHint);
        param->setDefault(true);
        if (page) {
            page->addChild(*param);
        }
    }

    CImgErodeDilatePlugin<dilate>::describeInContextEnd(desc, context, page, /*hasUnpremult=*/ true, /*hasMask=*/ true,
                                                        OFX::ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
}

template <bool dilate, unsigned int majorVersion>
OFX::ImageEffect*
CImgErodeDilatePluginFactory<dilate, majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                     OFX::ContextEnum /*context*/)
{
    return new CImgErodeDilatePlugin<dilate>(handle, majorVersion);
}

OFXS_NAMESPACE_ANONYMOUS_EXIT

#endif // ifndef Misc_CImgErodeDilate_h
