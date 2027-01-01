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
 * The GPU render of the CImg filters (CImgBlur 5's family, CImgErode 3 and CImgDilate 3): the steps of
 * CImgFilterPluginHelper::render() (CImgFilter.h) that come before and after the plug-in's own render(), on the GPU,
 * with Blur 5's kernels (CImg/Blur/CImgBlurKernels.h, which each plug-in's kernel source includes): the temporary
 * image, unpremultiplied, over the CPU render's buffer (cimgBlurGPUPrepare), then the processed channels into it and
 * the premult, mask and mix (cimgBlurGPUFinishMaskMix), and the source as it is at Mix 0 (ofxsGPUCopyMaskMix); and
 * the instance's GPU decision (SupportExt's OFX::GPUInstanceDecision), which follows the parameters and the clips.
 * SupportExt/doc/gpu-layer.md describes the GPU layer, and SupportExt/doc/gpu-filters.md (Section 9) the decision.
 */

#ifndef openfx_misc_CImgFilterGPU_h
#define openfx_misc_CImgFilterGPU_h

#include <cstring>
#include <optional>
#include <string>

#include "ofxsCoords.h"
#include "ofxsGPU.h"
#include "ofxsGPUDecision.h"
#include "ofxsMaskMix.h"
#include "Blur/CImgBlurGPUParams.h"
#include "CImgFilter.h"

// The GPU APIs of the GPU render of the CImg filters below, those of OpenCL, Metal and CUDA that the build has
// (ofxsGPUAvailable()): what each version that renders on the GPU declares and gives its instances
inline OFX::GPUApiSet
CImgGPUApis()
{
    return OFX::ofxsGPUAvailable( OFX::GPUApiSet{OFX::GPUApiEnum::eGPUApiOpenCL, OFX::GPUApiEnum::eGPUApiMetal,
                                                  OFX::GPUApiEnum::eGPUApiCUDA} );
}

// A CImgFilterPluginHelper whose renderGPU() uses GPUFilterRender, with the instance's GPU decision _gpu
template <class Params, bool sourceIsOptional>
class CImgFilterGPUPluginHelper
    : public CImgFilterPluginHelper<Params, sourceIsOptional>
{
public:
    // gpuApis: the GPU APIs that the plug-in version's describe declared (ofxsGPUDescribe()), none for the versions
    // that render on the CPU only; the other arguments are CImgFilterPluginHelper's
    CImgFilterGPUPluginHelper(const OFX::GPUApiSet& gpuApis,
                              OfxImageEffectHandle handle,
                              bool usesMask,
                              bool supportsComponentRemapping,
                              bool supportsTiles,
                              bool supportsMultiResolution,
                              bool supportsRenderScale,
                              bool defaultUnpremult)
        : CImgFilterPluginHelper<Params, sourceIsOptional>(handle, usesMask, supportsComponentRemapping, supportsTiles,
                                                           supportsMultiResolution, supportsRenderScale, defaultUnpremult)
        , _gpu(*this, gpuApis)
    {
    }

    // a derived class that overrides changedParam or changedClip must call these: the GPU decision follows its rules'
    // parameters, and the clips, which a rule may read (the source's components)
    virtual void changedParam(const OFX::InstanceChangedArgs &args,
                              const std::string &paramName) OVERRIDE
    {
        CImgFilterPluginHelper<Params, sourceIsOptional>::changedParam(args, paramName);
        _gpu.changedParam(args, paramName);
    }

    virtual void changedClip(const OFX::InstanceChangedArgs &args,
                             const std::string &clipName) OVERRIDE
    {
        CImgFilterPluginHelper<Params, sourceIsOptional>::changedClip(args, clipName);
        _gpu.changedClip(args);
    }

protected:
    // The instance's GPU "supported" properties and the render's check (SupportExt's doc/gpu-filters.md, Section 9):
    // the constructor's APIs, the set that the plug-in version's describe gave ofxsGPUDescribe() (none for the
    // versions that render on the CPU only, which then refuse every GPU render), turned off where a rule needs the
    // CPU; it reads no property of the instance, which a host may leave without the descriptor's values. The plug-in
    // gives it its rules (cpuWhen()) and calls _gpu.update(0.) in its constructor, and its renderGPU() calls
    // _gpu.checkRender(args) first.
    OFX::GPUInstanceDecision _gpu;

    // One GPU render: the images, the parameters of the premult, mask and mix, the buffer and the window of the
    // CPU render, and the temporary image. Every step throws a GPUError, and the host renders on the CPU, where the
    // CPU render handles the images. In renderGPU():
    //     GPUFilterRender r(*this, args, params, "Name");
    //     if ( !r.begin(kernels) ) { return; } // Mix 0: the source, copied
    //     const OFX::GPUBuffer& tmp = r.prepare(kernels, edge);
    //     ... the plug-in's passes on tmp (r.render(), r.buffer(), r.window(), r.procMask()) ...
    //     r.finish(kernels, fp, result); // fp: the plug-in's op, procMask and threshold
    class GPUFilterRender
    {
    public:
        // fetches the images, and reads the parameters of the processed channels, the premult, the mask and the
        // mix at args.time (params: the plug-in's, for getRoI()); name prefixes the GPUError messages
        GPUFilterRender(CImgFilterGPUPluginHelper& plugin,
                        const OFX::RenderArguments& args,
                        const Params& params,
                        const char* name)
            : _plugin(plugin)
            , _args(args)
            , _params(params)
            , _name(name)
        {
            const double time = args.time;
            _dst.reset( plugin._dstClip->fetchImage(time) );
            if ( !_dst.get() ) {
                OFX::throwSuiteStatusException(kOfxStatFailed);
            }
            _src.reset( ( plugin._srcClip && plugin._srcClip->isConnected() ) ? plugin._srcClip->fetchImage(time) : 0 );
            const OFX::PixelComponentEnum components = _dst->getPixelComponents();
            _n = _dst->getPixelComponentCount();
            if ( !_src.get() || (_dst->getPixelDepth() != OFX::eBitDepthFloat) || (_src->getPixelDepth() != OFX::eBitDepthFloat) ||
                 (_src->getPixelComponents() != components) || (components == OFX::ePixelComponentXY) || (_n < 1) || (_n > 4) ) {
                fail("no source, or images that the CPU render handles");
            }
            bool processR = true, processG = true, processB = true;
            _processA = true;
            if (plugin._processR) {
                plugin._processR->getValueAtTime(time, processR);
                plugin._processG->getValueAtTime(time, processG);
                plugin._processB->getValueAtTime(time, processB);
                plugin._processA->getValueAtTime(time, _processA);
            }
            bool premult = plugin._premult ? plugin._premult->getValueAtTime(time) : false;
            if (!processR && !processG && !processB) {
                premult = false;
            }
            const double mix = plugin._mix->getValueAtTime(time);
            const bool maskInvert = plugin._maskInvert->getValueAtTime(time);
            const bool doMasking = ( ( !plugin._maskApply || plugin._maskApply->getValueAtTime(time) ) && plugin._maskClip &&
                                     plugin._maskClip->isConnected() );
            _mask.reset(doMasking ? plugin._maskClip->fetchImage(time) : 0);
            if ( _mask.get() && (_mask->getPixelDepth() != OFX::eBitDepthFloat) ) {
                fail("a mask that the CPU render handles");
            }
            if ( plugin.premultAlphaLeftOut(time, false) ) {
                _processA = false;
            }
            // the processed channels (render()'s cimg)
            _procMask = (_n == 1) ? (_processA ? 1 : 0)
                        : ( (processR ? 1 : 0) | (processG ? 2 : 0) | (processB ? 4 : 0) | ( (_processA && _n == 4) ? 8 : 0 ) );
            _gSrc.emplace( _src.get() );
            _gDst.emplace( _dst.get() );
            _gMask.emplace( _mask.get() );
            _render.emplace(OFX::ofxsGPUApiFromArgs(args), args);
            _cp.origDesc = _gSrc->desc();
            _cp.maskDesc = _gMask->desc();
            _cp.dstDesc = _gDst->desc();
            _cp.mm.premult = (premult && _n == 4) ? 1 : 0;
            _cp.mm.premultChannel = 3;
            _cp.mm.premultInvert = (premult && plugin._premultInvert && plugin._premultInvert->getValueAtTime(time)) ? 1 : 0;
            _cp.mm.premultRule = static_cast<int>(plugin._premultRule);
            _cp.mm.domask = doMasking ? 1 : 0;
            _cp.mm.maskInvert = maskInvert ? 1 : 0;
            _cp.mm.maskFringe = (plugin._maskFringe && plugin._maskFringe->getValueAtTime(time)) ? 1 : 0;
            _cp.mm.maskClamp = static_cast<int>(plugin._maskClamp);
            _cp.mm.mixClamp = OFXS_GPU_MIX_CLAMP;
            _cp.mm.mix = static_cast<float>(mix);
            _noMix = (OFX::ofxsMixClamped(mix, OFX::MixClampEnum::eMixClamp) == 0.);
        }

        GPUFilterRender(const GPUFilterRender&) = delete;
        GPUFilterRender& operator=(const GPUFilterRender&) = delete;

        // At Mix 0, launches the copy of the source (render()'s copy outside processWindow: the source as it is,
        // black outside its bounds) over the render window, and returns false. Otherwise computes the buffer of the
        // CPU render (srcRoI: getRoI(), within the output's RoD) and the window (the pixels of the render window that
        // the CPU's temporary image has), and returns true.
        bool begin(const OFX::GPUKernelSource& kernels)
        {
            if (_noMix) {
                OfxsGPUCopyParams cp = _cp;
                cp.srcDesc = _gSrc->desc();
                cp.srcBoundary = 0;
                cp.mm.premult = 0;
                cp.mm.premultInvert = 0;
                cp.mm.domask = 0;
                cp.mm.mix = 1.f;
                _render->launch( kernels, "ofxsGPUCopyMaskMix", cp, { *_gSrc, *_gSrc, *_gMask, OFX::ofxsGPUOutput(*_gDst) },
                                 _args.renderWindow );

                return false;
            }
            OfxRectI dstRoD;
            OFX::Coords::toPixelEnclosing(_plugin._dstClip->getRegionOfDefinition(_args.time), _args.renderScale,
                                          _plugin._dstClip->getPixelAspectRatio(), &dstRoD);
            _plugin.getRoI(_args.renderWindow, _args.renderScale, _params, &_buffer);
            if ( !OFX::Coords::rectIntersection(_buffer, dstRoD, &_buffer) ||
                 !OFX::Coords::rectIntersection(_args.renderWindow, _buffer, &_window) ) {
                fail("an empty buffer");
            }

            return true;
        }

        // 1- the temporary image over the buffer, unpremultiplied, with edge (OFXS_GPU_EDGE_BLACK or
        // OFXS_GPU_EDGE_NEAREST: the plug-in's getBoundary()) outside the source
        const OFX::GPUBuffer& prepare(const OFX::GPUKernelSource& kernels,
                                      int edge)
        {
            _tmp.emplace( _render->scratch(_buffer, _n) );
            CImgBlurGPUPrepareParams pp;
            std::memset( &pp, 0, sizeof(pp) );
            pp.srcDesc = _gSrc->desc();
            pp.dstDesc = _tmp->desc();
            pp.edge = edge;
            pp.premult = _cp.mm.premult;
            pp.premultInvert = _cp.mm.premultInvert;
            pp.premultRule = _cp.mm.premultRule;
            _render->launch( kernels, "cimgBlurGPUPrepare", pp, { *_gSrc, OFX::ofxsGPUOutput(*_tmp) }, _buffer );

            return *_tmp;
        }

        // 3- the processed channels of result into the temporary image (the others: black outside the source),
        // over the window, then 4- the premult, mask and mix (createTmpToDstCopier()) over the render window: black
        // outside the window. fp has the plug-in's op, procMask (0 where render() changed nothing) and threshold;
        // finish() sets the rest.
        void finish(const OFX::GPUKernelSource& kernels,
                    CImgBlurGPUFinishParams& fp,
                    const OFX::GPUBuffer& result)
        {
            fp.srcDesc = result.desc();
            fp.tmpDesc = _tmp->desc();
            fp.origDesc = _gSrc->desc();
            fp.maskDesc = _gMask->desc();
            fp.dstDesc = _gDst->desc();
            fp.finish.x1 = _window.x1;
            fp.finish.y1 = _window.y1;
            fp.finish.x2 = _window.x2;
            fp.finish.y2 = _window.y2;
            fp.mm = _cp.mm;
            _render->launch( kernels, "cimgBlurGPUFinishMaskMix", fp,
                             { result, *_tmp, *_gSrc, *_gMask, OFX::ofxsGPUOutput(*_gDst) }, _args.renderWindow );
        }

        OFX::GPURender& render() { return *_render; }
        int nComponents() const { return _n; }
        bool processA() const { return _processA; } // A is processed, after the premult rule (premultAlphaLeftOut())
        int procMask() const { return _procMask; } // bit c set: channel c is processed
        const OfxRectI& buffer() const { return _buffer; }
        const OfxRectI& window() const { return _window; }

        [[noreturn]] void fail(const char* message) const
        {
            throw OFX::GPUError(kOfxStatGPURenderFailed, _name + ": " + message);
        }

    private:
        CImgFilterGPUPluginHelper& _plugin;
        const OFX::RenderArguments& _args;
        const Params& _params;
        const std::string _name;
        OFX::auto_ptr<OFX::Image> _dst;
        OFX::auto_ptr<const OFX::Image> _src;
        OFX::auto_ptr<const OFX::Image> _mask;
        int _n = 0;
        bool _processA = true;
        int _procMask = 0;
        bool _noMix = false;
        OfxsGPUCopyParams _cp{};
        std::optional<OFX::GPUImage> _gSrc, _gDst, _gMask;
        std::optional<OFX::GPURender> _render;
        std::optional<OFX::GPUBuffer> _tmp;
        OfxRectI _buffer{0, 0, 0, 0};
        OfxRectI _window{0, 0, 0, 0};
    };
};

#endif // openfx_misc_CImgFilterGPU_h
