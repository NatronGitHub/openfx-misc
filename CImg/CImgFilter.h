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

//
//  CImgFilter.h
//
//  A base class to simplify the creation of CImg plugins that have one image as input and an optional mask.
//

#ifndef Misc_CImgFilter_h
#define Misc_CImgFilter_h

#define PLUGIN_PACK_GPL2 // include GPL2 plugins by default

#include <cassert>
#include <cmath> // floor, abs
#include <memory>
#include <algorithm> // max
#include <atomic>
#include <cstddef>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxGPURender.h" // kOfxStatGPURenderFailed
#include "ofxsMacros.h"
#include "ofxsPixelProcessor.h"
#include "ofxsCopier.h"
#include "ofxsMaskMix.h" // OFX::MaskClampEnum
#include "ofxsCoords.h"
#include "ofxsRGBAProcessing.h" // ofxsMaskRoDExcludesRenderWindow
#include "ofxsTime.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif
#include "ofxsMultiThread.h" // OFX::MultiThread::ThreadScope
#include "ofxsThreadSuite.h"



//#define CIMG_DEBUG

// use the locally-downloaded CImg.h
//
// To download the latest CImg.h, use:
// git archive --remote=git://git.code.sf.net/p/gmic/source HEAD:src CImg.h |tar xf -
//
// CImg.h must at least be the version from Oct 17 2014, commit 9b52016cab3368744ea9f3cc20a3e9b4f0c66eb3
// To download, use:
// git archive --remote=git://git.code.sf.net/p/gmic/source 9b52016cab3368744ea9f3cc20a3e9b4f0c66eb3:src CImg.h |tar xf -
#define cimg_display 0
// CImg 3.x removed support for cimg_namespace_suffix: rename the cimg_library namespace
// with a macro instead, so that the CImg symbols stay private to openfx-misc and do not
// clash with another copy of CImg loaded in the host (this also works with older CImg.h).
#define cimg_library cimg_library_openfx_misc
// Do not define cimg_use_openmp when OpenMP is not available: since CImg 3.x, any
// definition of cimg_use_openmp (even "0") enables OpenMP and includes <omp.h>.
// If it is not defined, CImg.h defines it to 1 if _OPENMP is defined, else to 0.
#if defined(_OPENMP) && !defined(cimg_use_openmp)
#  define cimg_use_openmp 1
#endif
#define cimg_verbosity 0

#ifndef OFXS_SUPPORT_HAS_THREAD_SCOPE
#error "CImgFilter.h needs OFX::MultiThread::ThreadScope (openfx 0b19e90e, #386, or later)"
#endif

// Abort mechanism: a CImgAbortScope makes an OFX::ImageEffect the one whose abort() the CImg abort
// test calls on the thread that renders it (see CImgAbortScope below)
#define cimg_abort_test gImageEffectAbort()
inline void gImageEffectAbort();


#ifdef cimg_version
#error "CImg.h was included before this file"
#endif

#ifdef PLUGIN_PACK_GPL2

// include the inpaint and nlmeans cimg plugins
#define cimg_plugin "Inpaint/inpaint.h"
//#define cimg_plugin1 "nlmeans.h"
#endif

CLANG_DIAG_OFF(shorten-64-to-32)
#include "CImg.h"
CLANG_DIAG_ON(shorten-64-to-32)

// Since CImg 4.0, cimg_for() and cimg_rof() declare two loop variables, so they cannot follow
// "#pragma omp parallel for" (the loop is not in OpenMP canonical form): use cimg_rof_openmp().
#ifndef cimg_rof_openmp
#define cimg_rof_openmp(img,ptrs,T_ptrs) for (T_ptrs *ptrs = (img)._data + (img).size() - 1; ptrs>=(img)._data; --ptrs)
#endif

typedef float cimgpix_t;
typedef float cimgpixfloat_t;

#define CIMG_ABORTABLE // use abortable versions of CImg functions

// Makes effect the one whose abort() the CImg abort test (cimg_abort_test, gImageEffectAbort())
// and cimgRenderAborted() call on the calling thread, until the scope ends (also on an
// exception), which restores the enclosing scope's effect. Construct it on the thread that runs
// the render action, as a local variable: OpenMP worker threads see no effect (and don't call
// abort()).
// Not a thread_local variable: macOS never unloads a binary that has one (openfx #385).
class CImgAbortScope
{
public:
    explicit CImgAbortScope(OFX::ImageEffect* effect)
        : _effect(effect)
        , _scope(this)
    {
    }

    CImgAbortScope(const CImgAbortScope&) = delete;
    CImgAbortScope& operator=(const CImgAbortScope&) = delete;

    // the effect of the innermost scope of the calling thread, or nullptr
    static OFX::ImageEffect* currentEffect() noexcept
    {
        const CImgAbortScope* s = OFX::MultiThread::ThreadScope<CImgAbortScope>::current();

        return s ? s->_effect : nullptr;
    }

private:
    OFX::ImageEffect* const _effect;
    OFX::MultiThread::ThreadScope<CImgAbortScope> _scope; // last: pushed once _effect is set
};

inline void
gImageEffectAbort()
{
#  if cimg_use_openmp!=0
    if ( omp_get_thread_num() ) {
        return;
    }
#  endif
    OFX::ImageEffect* effect = CImgAbortScope::currentEffect();
    if ( effect && effect->abort() ) {
        throw cimg_library::CImgAbortException("");
    }
}

// true if the host asks to abort the render, without throwing (for plug-in code with its own OpenMP loops,
// which cannot leave a parallel loop with an exception): only the thread that runs the render (OpenMP thread 0,
// the one whose CImgAbortScope is set) asks the host; the others return false
inline bool
cimgRenderAborted()
{
#  if cimg_use_openmp!=0
    if ( omp_get_thread_num() ) {
        return false;
    }
#  endif
    OFX::ImageEffect* effect = CImgAbortScope::currentEffect();

    return effect && effect->abort();
}

// cimgForEachLine() runs in parallel (OpenMP, as CImg) when there are at least this many pixels
[[maybe_unused]] constexpr std::size_t kCImgParallelPixels = 4096;

// Calls filterLine(l, buffer) for each line l of [0, lines), in parallel if pixels is at least
// kCImgParallelPixels. buffer is a std::vector<cimgpix_t>& of bufferSize elements, one per thread,
// which keeps its values from one line to the next. The host is asked before each line whether to abort the render
// (see cimgRenderAborted()); the lines left are then skipped. Returns false if the render was aborted.
// The lines are filtered in any order: filterLine must not read what another line writes, and must not throw.
template <typename FilterLine>
bool
cimgForEachLine(int lines,
                std::size_t pixels,
                std::size_t bufferSize,
                const FilterLine& filterLine)
{
    std::atomic<bool> aborted(false);
    cimg_pragma_openmp(parallel if (pixels >= kCImgParallelPixels))
    {
        std::vector<cimgpix_t> buffer(bufferSize);
        cimg_pragma_openmp(for)
        for (int l = 0; l < lines; ++l) {
            if ( aborted || cimgRenderAborted() ) {
                aborted = true;
                continue; // a loop of an OpenMP for cannot be left early
            }
            filterLine(l, buffer);
        }
    }
    (void)pixels; // unused without OpenMP

    return !aborted;
}

// The radius in pixels of a (signed) size in pixels at a render scale, rounded half away from zero: 0.5 is a
// radius of 1 (ErodeCImg/DilateCImg 3, MedianCImg 3). The rounding happens after the scaling, so a small size
// is relatively stronger at a proxy scale.
inline int
cimgRadius(double size,
           double renderScale)
{
    return (int)std::floor(std::abs(size) * renderScale + 0.5);
}

// set *dst to rect, enlarged by dx pixels on the left and right sides and dy pixels on the bottom and top sides
// (dst may be &rect)
inline void
cimgPadRect(const OfxRectI& rect,
            int dx,
            int dy,
            OfxRectI* dst)
{
    dst->x1 = rect.x1 - dx;
    dst->x2 = rect.x2 + dx;
    dst->y1 = rect.y1 - dy;
    dst->y2 = rect.y2 + dy;
}

#define kCImgFilterBitDepthUnsupportedMessage \
    "This plug-in only supports 32-bit floating-point images, but the host gave it images of another bit depth. " \
    "Please set the pixel format (bit depth) of the host project to 32-bit floating point."
#define kCImgFilterComponentsUnsupportedMessage \
    "The source image has other components than the output (e.g. RGB and RGBA), " \
    "and this plug-in needs them to be the same. Convert the source to the output's components first."

// The CImg plug-ins only support float images (they only declare eBitDepthFloat). If the host
// gives another depth anyway, post an error message that explains it and throw kOfxStatFailed
// (the render action doc: "kOfxStatFailed, something wrong, but no error code appropriate,
// plugin to post message"). A later successful render clears the message.
[[noreturn]] void cimgThrowBitDepthUnsupported(OFX::ImageEffect& effect);

class CImgFilterPluginHelperBase
    : public OFX::ImageEffect
{
public:

    CImgFilterPluginHelperBase(OfxImageEffectHandle handle,
                               bool usesMask, // true if the mask parameter to render should be a single-channel image containing the mask
                               bool supportsComponentRemapping, // true if the number and order of components of the image passed to render() has no importance
                               bool supportsTiles,
                               bool supportsMultiResolution,
                               bool supportsRenderScale,
                               bool defaultUnpremult /* = true*/,
                               bool isFilter /* = true*/);


    virtual void changedClip(const OFX::InstanceChangedArgs &args, const std::string &clipName) OVERRIDE;
    virtual void changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName) OVERRIDE;
    // In the general context, map Source and Output to the same components (render() needs them to
    // be the same). Plug-ins that override getClipPreferences() must call this one first.
    // CImgOperatorPluginHelper intentionally doesn't: it maps its two inputs to the output's
    // default components instead (CImgOperator.h).
    virtual void getClipPreferences(OFX::ClipPreferencesSetter &clipPreferences) OVERRIDE;
    static OFX::PageParamDescriptor* describeInContextBegin(bool sourceIsOptional,
                                                            OFX::ImageEffectDescriptor &desc,
                                                            OFX::ContextEnum context,
                                                            bool supportsRGBA,
                                                            bool supportsRGB,
                                                            bool supportsXY,
                                                            bool supportsAlpha,
                                                            bool supportsTiles,
                                                            bool processRGB /* = true*/,
                                                            bool processAlpha /* = false*/,
                                                            bool processIsSecret /* = false*/);
    // describeInContextBegin() is describeInContextClips() (the clips and the Controls page) then
    // describeProcessParams() (the R, G, B and A checkboxes); a plug-in whose first params come
    // before the channels (EdgeDetect) calls them separately.
    static OFX::PageParamDescriptor* describeInContextClips(bool sourceIsOptional,
                                                            OFX::ImageEffectDescriptor &desc,
                                                            OFX::ContextEnum context,
                                                            bool supportsRGBA,
                                                            bool supportsRGB,
                                                            bool supportsXY,
                                                            bool supportsAlpha,
                                                            bool supportsTiles);
    static void describeProcessParams(OFX::ImageEffectDescriptor &desc,
                                      OFX::PageParamDescriptor* page,
                                      bool processRGB,
                                      bool processAlpha,
                                      bool processIsSecret);
    static void describeInContextEnd(OFX::ImageEffectDescriptor &desc,
                                     OFX::ContextEnum context,
                                     OFX::PageParamDescriptor* page,
                                     bool hasUnpremult = true,
                                     bool hasMask = true,
                                     // the rule of the (Un)premult hint (setPremultRule())
                                     OFX::PremultRuleEnum premultRule = OFX::PremultRuleEnum::ePremultRuleLegacy);

protected:
    // The clamp of the mask weight (MaskClampEnum, ofxsMaskMix.h), eMaskClampNone by default (the released plug-in
    // versions). Call it only from the subclass's constructor, according to its plug-in version.
    void setMaskClamp(OFX::MaskClampEnum maskClamp) { _maskClamp = maskClamp; }

    // The (un)premult rule (PremultRuleEnum, ofxsMaskMix.h), ePremultRuleLegacy by default (the released plug-in
    // versions). With ePremultRuleReference (openfx-supportext#414), (Un)premult divides the colour by the input alpha
    // and multiplies it back by that alpha, and leaves the alpha unchanged: A is not processed (and is greyed out)
    // while (Un)premult is checked, and connecting a premultiplied Source no longer checks (Un)premult. Call it only
    // from the subclass's constructor, according to its plug-in version, and give the same rule to
    // describeInContextEnd() for the hint.
    void setPremultRule(OFX::PremultRuleEnum premultRule)
    {
        _premultRule = premultRule;
        OFX::ofxsPremultUpdateProcessAEnabled(_processA, _premult, _premultRule);
    }

    // true if A is not processed at time because (Un)premult is checked, with ePremultRuleReference (see
    // setPremultRule()); writesAlpha: render() writes the alpha (renderWritesAlpha()), which then ignores (Un)premult
    bool premultAlphaLeftOut(double time,
                             bool writesAlpha) const
    {
        return !writesAlpha && OFX::ofxsPremultAlphaLeftOut(_premult, _premultRule, time);
    }

    // see cimgThrowBitDepthUnsupported()
    [[noreturn]] void throwBitDepthUnsupported() { cimgThrowBitDepthUnsupported(*this); }

    // The source and output components must match (the copies to the temporary image use the
    // output's). If the host gives other components, post a message and throw kOfxStatFailed,
    // as throwBitDepthUnsupported() does.
    void throwComponentsUnsupported();

    // the components a CImg plug-in may declare (describeInContextBegin: RGBA, RGB, XY, Alpha)
    static bool isSupportedComponents(OFX::PixelComponentEnum c)
    {
        return c == OFX::ePixelComponentRGBA || c == OFX::ePixelComponentRGB ||
#ifdef OFX_EXTENSIONS_NATRON
               c == OFX::ePixelComponentXY ||
#endif
               c == OFX::ePixelComponentAlpha;
    }

#ifdef CIMG_DEBUG
    static void printRectI(const char*name,
                           const OfxRectI& rect)
    {
        printf("%s= (%d, %d)-(%d, %d)\n", name, rect.x1, rect.y1, rect.x2, rect.y2);
    }

    static void printRectD(const char*name,
                           const OfxRectD& rect)
    {
        printf("%s= (%g, %g)-(%g, %g)\n", name, rect.x1, rect.y1, rect.x2, rect.y2);
    }

#else
    static void printRectI(const char*,
                           const OfxRectI&) {}

    static void printRectD(const char*,
                           const OfxRectD&) {}

#endif


    // Create the float pixel processors used by render() to copy images, given the
    // components of the destination. They return NULL for unsupported component counts.
    // plain copy
    OFX::PixelProcessorFilterBase* createPixelCopier(int dstPixelComponentCount);
    // source to temporary image: black fill if there is no source, else copy and unpremult RGBA
    OFX::PixelProcessorFilterBase* createSrcToTmpCopier(bool hasSrc,
                                                        OFX::PixelComponentEnum dstPixelComponents,
                                                        int dstPixelComponentCount);
    // temporary image to destination: copy, premult RGBA, mask and mix
    OFX::PixelProcessorFilterBase* createTmpToDstCopier(OFX::PixelComponentEnum dstPixelComponents,
                                                        int dstPixelComponentCount,
                                                        bool doMasking);

    void setupAndCopy(OFX::PixelProcessorFilterBase & processor,
                      double time,
                      const OfxRectI &renderWindow,
                      const OfxPointD &renderScale,
                      const OFX::Image* orig,
                      const OFX::Image* mask,
                      const void *srcPixelData,
                      const OfxRectI& srcBounds,
                      OFX::PixelComponentEnum srcPixelComponents,
                      int srcPixelComponentCount,
                      OFX::BitDepthEnum srcBitDepth,
                      int srcRowBytes,
                      int srcBoundary,
                      void *dstPixelData,
                      const OfxRectI& dstBounds,
                      OFX::PixelComponentEnum dstPixelComponents,
                      int dstPixelComponentCount,
                      OFX::BitDepthEnum dstPixelDepth,
                      int dstRowBytes,
                      bool premult,
                      int premultChannel,
                      double mix,
                      bool maskInvert);


    // utility functions
    static
    bool maskLineIsZero(const OFX::Image* mask, int x1, int x2, int y, bool maskInvert);
    static
    bool maskColumnIsZero(const OFX::Image* mask, int x, int y1, int y2, bool maskInvert);

protected:
    // do not need to delete these, the ImageEffect is managing them for us
    OFX::Clip *_dstClip;
    OFX::Clip *_srcClip;
    OFX::Clip *_maskClip;

    // params
    OFX::BooleanParam* _processR;
    OFX::BooleanParam* _processG;
    OFX::BooleanParam* _processB;
    OFX::BooleanParam* _processA;
    OFX::BooleanParam* _premult;
    OFX::ChoiceParam* _premultChannel;
    OFX::BooleanParam* _premultInvert; // NULL if there is none (kParamPremultInvert is opt-in)
    OFX::DoubleParam* _mix;
    OFX::BooleanParam* _maskApply;
    OFX::BooleanParam* _maskInvert;
    OFX::BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    bool _usesMask; // true if the mask parameter to render() should be a single-channel mask of the same size as the image
    bool _supportsComponentRemapping; // true if the number and order of components of the image passed to render() has no importance
    bool _supportsTiles;
    bool _supportsMultiResolution;
    bool _supportsRenderScale;
    bool _defaultUnpremult; //!< unpremult by default
    OFX::BooleanParam* _premultChanged; // set to true the when user changes premult
    OFX::MaskClampEnum _maskClamp; // the clamp of the mask weight (setMaskClamp)
    OFX::PremultRuleEnum _premultRule; // the (un)premult rule (setPremultRule)
};

template <class Params, bool sourceIsOptional>
class CImgFilterPluginHelper
    : public CImgFilterPluginHelperBase
{
public:

    CImgFilterPluginHelper(OfxImageEffectHandle handle,
                           bool usesMask, // true if the mask parameter to render should be a single-channel image containing the mask
                           bool supportsComponentRemapping, // true if the number and order of components of the image passed to render() has no importance
                           bool supportsTiles,
                           bool supportsMultiResolution,
                           bool supportsRenderScale,
                           bool defaultUnpremult /* = true*/)
        : CImgFilterPluginHelperBase(handle, usesMask, supportsComponentRemapping, supportsTiles, supportsMultiResolution, supportsRenderScale, defaultUnpremult, /*isFilter=*/ true)
    {
    }

    // override the roi call
    // (not final: plugins with extra input clips may override it to set the RoI on these clips, but must call this one)
    virtual void getRegionsOfInterest(const OFX::RegionsOfInterestArguments &args, OFX::RegionOfInterestSetter &rois) OVERRIDE;
    virtual bool getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    // the time domain, only called in the general context: with an optional Source (sourceIsOptional), every input is
    // optional there, so the spec's default (the union of the non-optional inputs) would be infinite: the spec's rule
    // applied to the connected non-mask inputs, i.e. the connected Source's frame range (the Mask never counts); the
    // host decides with no Source connected (Natron#3010). A mandatory Source gives the host's default, its frame
    // range.
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE
    {
        if ( !sourceIsOptional || (getContext() != OFX::eContextGeneral) ) {
            return false;
        }

        return OFX::ofxsTimeDomainUnionOfConnectedClips({ _srcClip }, range);
    }

    /* Override the render */
    virtual void render(const OFX::RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const OFX::IsIdentityArguments &args, OFX::Clip* &identityClip, double &identityTime, int& /*view*/, std::string& /*plane*/) OVERRIDE FINAL;

    // the following functions can be overridden/implemented by the plugin
    // (params is value-initialised by the callers: this may leave fields unset)
    virtual void getValuesAtTime(double time, Params& params) = 0;

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    virtual void getRoI(const OfxRectI& rect, const OfxPointD& renderScale, const Params& params, OfxRectI* roi) = 0;
    virtual bool getRegionOfDefinition(const OfxRectI& /*srcRoD*/,
                                       const OfxPointD& /*renderScale*/,
                                       const Params& /*params*/,
                                       OfxRectI* /*dstRoD*/) { return false; };
    virtual void render(const OFX::RenderArguments &args,
                        const Params& params,
                        int x1, //!< origin of the image tile
                        int y1, //!< origin of the image tile
                        cimg_library::CImg<cimgpix_t>& mask, //!< in: if the filter uses the mask, a single-channel mask (can be modified by the render func without any side-effect), else an empty image.
                        cimg_library::CImg<cimgpix_t>& cimg, //!< in/out: image
                        int alphaChannel //!< alpha channel in cimg, or -1 if there is no alpha channel
                        ) = 0;
    virtual bool isIdentity(const OFX::IsIdentityArguments & /*args*/,
                            const Params& /*params*/) { return false; };

    // true if the image passed to render() has an alpha channel (its alphaChannel argument is not -1):
    // Alpha and RGBA images with Process A (render() passes processA || renderWritesAlpha()), when the
    // components can be remapped. Used by render() and by the isIdentity() of the plug-ins.
    bool renderHasAlphaChannel(int nComponents,
                               bool processA) const
    {
        return _supportsComponentRemapping && processA && ( (nComponents == 1) || (nComponents == 4) );
    }

    // true if render() writes the alpha channel even when A is not processed (e.g. an edge matte
    // computed from R, G and B): the image passed to render() then also has the alpha channel of
    // Alpha and RGBA images (last, as always). The Premult parameter is then ignored: the colours
    // are not unpremultiplied before render() nor premultiplied after it, since render() must not
    // change them (premultiplying them by the new alpha would). Only for plug-ins whose components
    // can be remapped.
    virtual bool renderWritesAlpha(const Params& /*params*/) const { return false; }

    // 0: Black/Dirichlet, 1: Nearest/Neumann, 2: Repeat/Periodic
    virtual int getBoundary(const Params& /*params*/) { return 0; }

    // A GPU render (the host enabled OpenCL, Metal or CUDA for this render: the plug-in declared it, see
    // SupportExt's ofxsGPU.h). It does the whole render on the device, or throws an exception
    // (kOfxStatGPURenderFailed by default), after which the host renders on the CPU.
    virtual void renderGPU(const OFX::RenderArguments& /*args*/)
    {
        OFX::throwSuiteStatusException(kOfxStatGPURenderFailed);
    }

    //static void describe(OFX::ImageEffectDescriptor &desc, bool supportsTiles);

    static OFX::PageParamDescriptor* describeInContextBegin(OFX::ImageEffectDescriptor &desc,
                                                            OFX::ContextEnum context,
                                                            bool supportsRGBA,
                                                            bool supportsRGB,
                                                            bool supportsXY,
                                                            bool supportsAlpha,
                                                            bool supportsTiles,
                                                            bool processRGB /* = true*/,
                                                            bool processAlpha /* = false*/,
                                                            bool processIsSecret /* = false*/)
    {
        return CImgFilterPluginHelperBase::describeInContextBegin(sourceIsOptional,
                                                                  desc,
                                                                  context,
                                                                  supportsRGBA,
                                                                  supportsRGB,
                                                                  supportsXY,
                                                                  supportsAlpha,
                                                                  supportsTiles,
                                                                  processRGB,
                                                                  processAlpha,
                                                                  processIsSecret);
    }

    static OFX::PageParamDescriptor* describeInContextClips(OFX::ImageEffectDescriptor &desc,
                                                            OFX::ContextEnum context,
                                                            bool supportsRGBA,
                                                            bool supportsRGB,
                                                            bool supportsXY,
                                                            bool supportsAlpha,
                                                            bool supportsTiles)
    {
        return CImgFilterPluginHelperBase::describeInContextClips(sourceIsOptional,
                                                                  desc,
                                                                  context,
                                                                  supportsRGBA,
                                                                  supportsRGB,
                                                                  supportsXY,
                                                                  supportsAlpha,
                                                                  supportsTiles);
    }
};


template <class Params, bool sourceIsOptional>
void
CImgFilterPluginHelper<Params, sourceIsOptional>::render(const OFX::RenderArguments &args)
{
    if (args.isEnabledOpenCLRender || args.isEnabledMetalRender || args.isEnabledCudaRender ||
        args.isEnabledMetalTextureRender) {
        renderGPU(args);
        // as below: the render is done, so clear the message of an earlier one
        clearPersistentMessage();

        return;
    }
    // keep the OpenMP runtime of CImg's parallel regions loaded once the plug-in is unloaded
    OFX::ofxsPinOpenMPRuntime();
# ifndef NDEBUG
    if ( !_supportsRenderScale && ( (args.renderScale.x != 1.) || (args.renderScale.y != 1.) ) ) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }
# endif

    const double time = args.time;
    const OfxPointD& renderScale = args.renderScale;
    const OfxRectI& renderWindow = args.renderWindow;
    OFX::auto_ptr<OFX::Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    const OFX::BitDepthEnum dstBitDepth       = dst->getPixelDepth();
    const OFX::PixelComponentEnum dstPixelComponents  = dst->getPixelComponents();
    const int dstPixelComponentCount = dst->getPixelComponentCount();
    // Only float is supported (the plugins only declare eBitDepthFloat), and the pixel processors
    // below access the images as float: check it in release builds too, since a host that ignores
    // kOfxImageEffectPropSupportedPixelDepths (e.g. giving 8-bit images) would otherwise make them
    // write past the end of the image buffers.
    if (dstBitDepth != OFX::eBitDepthFloat) {
        throwBitDepthUnsupported();
    }

    OFX::auto_ptr<const OFX::Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                         _srcClip->fetchImage(args.time) : 0 );
    if ( src.get() ) {
        if (src->getPixelDepth() != dstBitDepth) {
            throwBitDepthUnsupported();
        }
        // tmp is sized with the source components but filled with the output's component count
        // (createSrcToTmpCopier): a mismatch would overflow it, check in release builds too
        if (src->getPixelComponents() != dstPixelComponents) {
            throwComponentsUnsupported();
        }
#     ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
#     endif
    }

    const void *srcPixelData;
    OfxRectI srcBounds;
    OfxRectI srcRoD;
    OFX::PixelComponentEnum srcPixelComponents;
    int srcPixelComponentCount;
    OFX::BitDepthEnum srcBitDepth;
    //srcPixelBytes = getPixelBytes(srcPixelComponents, srcBitDepth);
    int srcRowBytes;
    if ( !src.get() ) {
        srcPixelData = NULL;
        srcBounds.x1 = srcBounds.y1 = srcBounds.x2 = srcBounds.y2 = 0;
        srcRoD.x1 = srcRoD.y1 = srcRoD.x2 = srcRoD.y2 = 0;
        srcPixelComponents = _srcClip ? _srcClip->getPixelComponents() : OFX::ePixelComponentNone;
        srcPixelComponentCount = _srcClip ? _srcClip->getPixelComponentCount() : 0;
        srcBitDepth = _srcClip ? _srcClip->getPixelDepth() : OFX::eBitDepthNone;
        srcRowBytes = 0;
    } else {
        assert(_srcClip);
        srcPixelData = src->getPixelData();
        srcBounds = src->getBounds();
        // = src->getRegionOfDefinition(); //  Nuke's image RoDs are wrong
        if (_supportsTiles) {
            OFX::Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(time), args.renderScale, _srcClip->getPixelAspectRatio(), &srcRoD);
        } else {
            // In Sony Catalyst Edit, clipGetRegionOfDefinition returns the RoD in pixels instead of canonical coordinates.
            // in hosts that do not support tiles (such as Sony Catalyst Edit), the image RoD is the image Bounds anyway.
            srcRoD = srcBounds;
        }
        srcPixelComponents = src->getPixelComponents();
        srcPixelComponentCount = src->getPixelComponentCount();
        srcBitDepth = src->getPixelDepth();
        srcRowBytes = src->getRowBytes();
    }

    void *dstPixelData = dst->getPixelData();
    const OfxRectI& dstBounds = dst->getBounds();
    OfxRectI dstRoD; // = dst->getRegionOfDefinition(); //  Nuke's image RoDs are wrong
    if (_supportsTiles) {
        OFX::Coords::toPixelEnclosing(_dstClip->getRegionOfDefinition(time), args.renderScale, _dstClip->getPixelAspectRatio(), &dstRoD);
    } else {
        // In Sony Catalyst Edit, clipGetRegionOfDefinition returns the RoD in pixels instead of canonical coordinates.
        // in hosts that do not support tiles (such as Sony Catalyst Edit), the image RoD is the image Bounds anyway.
        dstRoD = dstBounds;
    }
    //const OFX::PixelComponentEnum dstPixelComponents = dst->getPixelComponents();
    //const OFX::BitDepthEnum dstBitDepth = dst->getPixelDepth();
    const int dstRowBytes = dst->getRowBytes();

    if (!_supportsTiles) {
        // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsTiles
        //  If a clip or plugin does not support tiled images, then the host should supply full RoD images to the effect whenever it fetches one.
        if ( src.get() ) {
            assert(srcRoD.x1 == srcBounds.x1);
            assert(srcRoD.x2 == srcBounds.x2);
            assert(srcRoD.y1 == srcBounds.y1);
            assert(srcRoD.y2 == srcBounds.y2); // crashes on Natron if kSupportsTiles=0 & kSupportsMultiResolution=1
        }
        assert(dstRoD.x1 == dstBounds.x1);
        assert(dstRoD.x2 == dstBounds.x2);
        assert(dstRoD.y1 == dstBounds.y1);
        assert(dstRoD.y2 == dstBounds.y2); // crashes on Natron if kSupportsTiles=0 & kSupportsMultiResolution=1
    }
    if (!_supportsMultiResolution) {
        // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsMultiResolution
        //   Multiple resolution images mean...
        //    input and output images can be of any size
        //    input and output images can be offset from the origin
        // The source RoD is at the origin, but the output RoD may differ from it: it is the one that
        // getRegionOfDefinition() returned, which may be expanded (e.g. expandRoD in CImgBlur), and
        // this is kept so that existing projects render the same.
        if ( src.get() ) {
            assert(srcRoD.x1 == 0);
            assert(srcRoD.y1 == 0);
        }
    }

    bool processR, processG, processB, processA;
    if (_processR) {
        _processR->getValueAtTime(time, processR);
        _processG->getValueAtTime(time, processG);
        _processB->getValueAtTime(time, processB);
        _processA->getValueAtTime(time, processA);
    } else {
        processR = processG = processB = processA = true;
    }
    bool premult = _premult ? _premult->getValueAtTime(time) : false;
    int premultChannel = (premult && _premultChannel) ? _premultChannel->getValueAtTime(time) : 3;
    double mix = _mix->getValueAtTime(time);
    bool maskInvert = _maskInvert->getValueAtTime(time);
    if (!processR && !processG && !processB) {
        // no need to (un)premult if we don't change colors
        premult = false;
    }

    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(args.time) ) && _maskClip && _maskClip->isConnected() );
    OFX::auto_ptr<const OFX::Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    OfxRectI processWindow = renderWindow; //!< the window where pixels have to be computed (may be smaller than renderWindow if mask is zero on the borders)

    if (OFX::ofxsMixClamped(mix, OFX::MixClampEnum::eMixClamp) == 0.) {
        // no processing at all
        processWindow.x2 = processWindow.x1;
        processWindow.y2 = processWindow.y1;
    }
    if ( mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
        // the mask is also accessed as float
        if (mask->getPixelDepth() != OFX::eBitDepthFloat) {
            throwBitDepthUnsupported();
        }

        if (_supportsTiles) {
            // shrink the processWindow at much as possible
            // top
            while ( processWindow.y2 > processWindow.y1 && maskLineIsZero(mask.get(), processWindow.x1, processWindow.x2, processWindow.y2 - 1, maskInvert) ) {
                --processWindow.y2;
            }
            // bottom
            while ( processWindow.y2 > processWindow.y1 && maskLineIsZero(mask.get(), processWindow.x1, processWindow.x2, processWindow.y1, maskInvert) ) {
                ++processWindow.y1;
            }
            // left
            while ( processWindow.x2 > processWindow.x1 && maskColumnIsZero(mask.get(), processWindow.x1, processWindow.y1, processWindow.y2, maskInvert) ) {
                ++processWindow.x1;
            }
            // right
            while ( processWindow.x2 > processWindow.x1 && maskColumnIsZero(mask.get(), processWindow.x2 - 1, processWindow.y1, processWindow.y2, maskInvert) ) {
                --processWindow.x2;
            }
        }
    }
    // all the images are float: clear the message of throwBitDepthUnsupported() if a previous
    // render posted it (the plug-in may post another message below while processing)
    clearPersistentMessage();

    Params params{}; // see getValuesAtTime()
    getValuesAtTime(time, params);
    int srcBoundary = getBoundary(params);
    assert(0 <= srcBoundary && srcBoundary <= 2);
    // render() gets the alpha channel if it is processed, or if render() writes it
    assert( _supportsComponentRemapping || !renderWritesAlpha(params) );
    const bool writesAlpha = _supportsComponentRemapping && renderWritesAlpha(params);
    if ( premultAlphaLeftOut(time, writesAlpha) ) {
        // ePremultRuleReference: the alpha is left unchanged while (Un)premult is checked (setPremultRule())
        processA = false;
    }
    const bool renderAlpha = processA || writesAlpha;
    if (writesAlpha) {
        // render() does not change the colours: no need to (un)premult
        premult = false;
    }

    // copy areas of renderWindow that are not within processWindow to dst: there the mask (or a Mix of 0) leaves
    // the source as it is, black outside its bounds (boundary 0), as in the masked parts of processWindow (step 5)
    // and as in isIdentity(); the plug-in's boundary only applies to what the filter reads (step 1)

    OfxRectI copyWindowN, copyWindowS, copyWindowE, copyWindowW;
    // top
    copyWindowN.x1 = renderWindow.x1;
    copyWindowN.x2 = renderWindow.x2;
    copyWindowN.y1 = processWindow.y2;
    copyWindowN.y2 = renderWindow.y2;
    // bottom
    copyWindowS.x1 = renderWindow.x1;
    copyWindowS.x2 = renderWindow.x2;
    copyWindowS.y1 = renderWindow.y1;
    copyWindowS.y2 = processWindow.y1;
    // left
    copyWindowW.x1 = renderWindow.x1;
    copyWindowW.x2 = processWindow.x1;
    copyWindowW.y1 = processWindow.y1;
    copyWindowW.y2 = processWindow.y2;
    // right
    copyWindowE.x1 = processWindow.x2;
    copyWindowE.x2 = renderWindow.x2;
    copyWindowE.y1 = processWindow.y1;
    copyWindowE.y2 = processWindow.y2;
    {
        OFX::auto_ptr<OFX::PixelProcessorFilterBase> fred( createPixelCopier(dstPixelComponentCount) );
        assert( fred.get() );
        if ( fred.get() ) {
            setupAndCopy(*fred, time, copyWindowN, renderScale, src.get(), mask.get(),
                         srcPixelData, srcBounds, srcPixelComponents, srcPixelComponentCount, srcBitDepth, srcRowBytes, 0,
                         dstPixelData, dstBounds, dstPixelComponents, dstPixelComponentCount, dstBitDepth, dstRowBytes,
                         premult, premultChannel, mix, maskInvert);
            setupAndCopy(*fred, time, copyWindowS, renderScale, src.get(), mask.get(),
                         srcPixelData, srcBounds, srcPixelComponents, srcPixelComponentCount, srcBitDepth, srcRowBytes, 0,
                         dstPixelData, dstBounds, dstPixelComponents, dstPixelComponentCount, dstBitDepth, dstRowBytes,
                         premult, premultChannel, mix, maskInvert);
            setupAndCopy(*fred, time, copyWindowW, renderScale, src.get(), mask.get(),
                         srcPixelData, srcBounds, srcPixelComponents, srcPixelComponentCount, srcBitDepth, srcRowBytes, 0,
                         dstPixelData, dstBounds, dstPixelComponents, dstPixelComponentCount, dstBitDepth, dstRowBytes,
                         premult, premultChannel, mix, maskInvert);
            setupAndCopy(*fred, time, copyWindowE, renderScale, src.get(), mask.get(),
                         srcPixelData, srcBounds, srcPixelComponents, srcPixelComponentCount, srcBitDepth, srcRowBytes, 0,
                         dstPixelData, dstBounds, dstPixelComponents, dstPixelComponentCount, dstBitDepth, dstRowBytes,
                         premult, premultChannel, mix, maskInvert);
        }
    }

    printRectI("srcRoD", srcRoD);
    printRectI("srcBounds", srcBounds);
    printRectI("dstRoD", dstRoD);
    printRectI("dstBounds", dstBounds);
    printRectI("renderWindow", renderWindow);
    printRectI("processWindow", processWindow);

    if ( OFX::Coords::rectIsEmpty(processWindow) ) {
        // the area that actually has to be processed is empty, the job is finished!
        return;
    }
    assert(mix != 0.); // mix == 0. should give an empty processWindow

    // compute the src ROI (should be consistent with getRegionsOfInterest())
    OfxRectI srcRoI;
    getRoI(processWindow, renderScale, params, &srcRoI);
    printRectI("srcRoI", srcRoI);
    // intersect against the destination RoD
    bool intersect = OFX::Coords::rectIntersection(srcRoI, dstRoD, &srcRoI);
    printRectI("srcRoIIntersected", srcRoI);
    if (!intersect) {
        src.reset(NULL);
        srcPixelData = NULL;
        srcBounds.x1 = srcBounds.y1 = srcBounds.x2 = srcBounds.y2 = 0;
        srcRoD.x1 = srcRoD.y1 = srcRoD.x2 = srcRoD.y2 = 0;
        // _srcClip is NULL in the generator context
        srcPixelComponents = _srcClip ? _srcClip->getPixelComponents() : OFX::ePixelComponentNone;
        srcPixelComponentCount = _srcClip ? _srcClip->getPixelComponentCount() : 0;
        srcBitDepth = _srcClip ? _srcClip->getPixelDepth() : OFX::eBitDepthNone;
        srcRowBytes = 0;
    }

#if cimg_use_openmp!=0
    // set the number of OpenMP threads to a reasonable value
    // (but remember that the OpenMP threads are not counted my the multithread suite)
    {
        unsigned int ncpus = OFX::MultiThread::getNumCPUs();
        omp_set_num_threads( (std::max)(1u, ncpus) );
        //printf("ncpus=%u\n", ncpus);
    }
#endif

    // from here on, we do the following steps:
    // 1- copy & unpremult all channels from srcRoI, from src to a tmp image of size srcRoI
    // 2- extract channels to be processed from tmp to a cimg of size srcRoI (and do the interleaved to coplanar conversion)
    // 3- process the cimg
    // 4- copy back the processed channels from the cImg to tmp. only processWindow has to be copied
    // 4b- the unprocessed channels of tmp: black outside the source (the boundary only applies to what the filter reads)
    // 5- copy+premult+max+mix tmp to dst (only processWindow)

    //////////////////////////////////////////////////////////////////////////////////////////
    // 1- copy & unpremult all channels from srcRoI, from src to a tmp image of size srcRoI
    const OfxRectI tmpBounds = srcRoI;
    const OFX::PixelComponentEnum tmpPixelComponents = srcPixelData ? srcPixelComponents : dstPixelComponents;
    const int tmpPixelComponentCount = srcPixelData ? srcPixelComponentCount : dstPixelComponentCount;
    const OFX::BitDepthEnum tmpBitDepth = OFX::eBitDepthFloat;
    const int tmpWidth = tmpBounds.x2 - tmpBounds.x1;
    const int tmpHeight = tmpBounds.y2 - tmpBounds.y1;
    const int tmpRowBytes = tmpPixelComponentCount * getComponentBytes(tmpBitDepth) * tmpWidth;
    size_t tmpSize = (size_t)tmpRowBytes * tmpHeight;
    OFX::auto_ptr<OFX::ImageMemory> tmpData;
    float *tmpPixelData = NULL;
    if (tmpSize > 0) {
        tmpData.reset( new OFX::ImageMemory(tmpSize, this) );
        tmpPixelData = (float*)tmpData->lock();

        OFX::auto_ptr<OFX::PixelProcessorFilterBase> fred( createSrcToTmpCopier(src.get() != NULL, dstPixelComponents, dstPixelComponentCount) );
        assert( fred.get() );
        if ( fred.get() ) {
            setupAndCopy(*fred, time, srcRoI, renderScale, src.get(), mask.get(),
                         srcPixelData, srcBounds, srcPixelComponents, srcPixelComponentCount, srcBitDepth, srcRowBytes, srcBoundary,
                         tmpPixelData, tmpBounds, tmpPixelComponents, tmpPixelComponentCount, tmpBitDepth, tmpRowBytes,
                         premult, premultChannel, mix, maskInvert);
        }
    }
    if ( abort() ) {
        return;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // 2- extract channels to be processed from tmp to a cimg of size srcRoI (and do the interleaved to coplanar conversion)

    // allocate the cimg data to hold the src ROI
    int cimgSpectrum;
    if (!_supportsComponentRemapping) {
        cimgSpectrum = tmpPixelComponentCount;
    } else {
        switch (tmpPixelComponents) {
        case OFX::ePixelComponentAlpha:
            cimgSpectrum = (int)renderAlpha;
            break;
        case OFX::ePixelComponentXY:
            // XY images have no B channel
            cimgSpectrum = (int)processR + (int)processG;
            break;
        case OFX::ePixelComponentRGB:
            cimgSpectrum = (int)processR + (int)processG + (int) processB;
            break;
        case OFX::ePixelComponentRGBA:
            cimgSpectrum = (int)processR + (int)processG + (int) processB + (int)renderAlpha;
            break;
        default:
            cimgSpectrum = 0;
        }
    }
    const int cimgWidth = srcRoI.x2 - srcRoI.x1;
    const int cimgHeight = srcRoI.y2 - srcRoI.y1;
    const size_t cimgSize = (size_t)cimgWidth * cimgHeight * cimgSpectrum * sizeof(cimgpix_t);
    std::vector<int> srcChannel(cimgSpectrum, -1);

    int alphaChannel = -1;
    if (!_supportsComponentRemapping) {
        for (int c = 0; c < tmpPixelComponentCount; ++c) {
            srcChannel[c] = c;
        }
        assert(tmpPixelComponentCount == cimgSpectrum);
    } else {
        const bool hasAlphaChannel = renderHasAlphaChannel(tmpPixelComponentCount, renderAlpha);
        if (tmpPixelComponentCount == 1) {
            if (hasAlphaChannel) {
                assert(cimgSpectrum == 1);
                srcChannel[0] = 0;
                alphaChannel = 0;
            } else {
                assert(cimgSpectrum == 0);
            }
        } else {
            int c = 0;
            if (processR) {
                srcChannel[c] = 0;
                ++c;
            }
            if (processG) {
                srcChannel[c] = 1;
                ++c;
            }
            // XY images have no B channel (and only RGBA has A)
            if ( processB && (tmpPixelComponentCount >= 3) ) {
                srcChannel[c] = 2;
                ++c;
            }
            if (hasAlphaChannel) {
                srcChannel[c] = 3;
                alphaChannel = c;
                ++c;
            }
            assert(c == cimgSpectrum);
        }
    }
    if (cimgSize) { // may be zero if no channel is processed
        OFX::auto_ptr<OFX::ImageMemory> cimgData( new OFX::ImageMemory(cimgSize, this) );
        cimgpix_t *cimgPixelData = (cimgpix_t*)cimgData->lock();
        cimg_library::CImg<cimgpix_t> maskcimg;
        cimg_library::CImg<cimgpix_t> cimg(cimgPixelData, cimgWidth, cimgHeight, 1, cimgSpectrum, true);

        if (tmpSize > 0) {
            for (int c = 0; c < cimgSpectrum; ++c) {
                cimgpix_t *dst = cimg.data(0, 0, 0, c);
                const float *src = tmpPixelData + srcChannel[c];
                for (unsigned int siz = cimgWidth * cimgHeight; siz; --siz, src += tmpPixelComponentCount, ++dst) {
                    *dst = *src;
                }
            }
        } else {
            cimg.fill(0);
        }
        if ( abort() ) {
            return;
        }

        assert(sizeof(cimgpix_t) == 4); // the following only works for float pix
        if (_usesMask) {
            maskcimg.assign(cimgWidth, cimgHeight, 1, 1);
            if (!mask.get()) {
                maskcimg.fill(1.);
            } else {
                copyPixels(*this,
                           srcRoI, renderScale,
                           mask.get(),
                           maskcimg.data(),
                           srcRoI,
                           OFX::ePixelComponentAlpha,
                           1,
                           OFX::eBitDepthFloat,
                           cimgWidth * sizeof(float));
                if(maskInvert) {
                    maskcimg *= -1;
                    maskcimg += 1;
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        // 3- process the cimg
        printRectI("render srcRoI", srcRoI);
        try {
            CImgAbortScope abortScope(this);
            render(args, params, srcRoI.x1, srcRoI.y1, maskcimg, cimg, alphaChannel);
        } catch (const cimg_library::CImgAbortException&) {
            return;
        }
        // check that the dimensions didn't change
        assert(cimg.width() == cimgWidth && cimg.height() == cimgHeight && cimg.depth() == 1 && cimg.spectrum() == cimgSpectrum);
        if ( abort() ) {
            return;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        // 4- copy back the processed channels from the cImg to tmp. only processWindow has to be copied

        // We copy the whole srcRoI. This could be optimized to copy only renderWindow
        for (int c = 0; c < cimgSpectrum; ++c) {
            const cimgpix_t *src = cimg.data(0, 0, 0, c);
            float *dst = tmpPixelData + srcChannel[c];
            for (unsigned int siz = cimgWidth * cimgHeight; siz; --siz, ++src, dst += tmpPixelComponentCount) {
                *dst = *src;
            }
        }
    }
    if ( abort() ) {
        return;
    }
    // 4b- the channels that render() did not change are the source as it is, black outside its bounds, as outside
    // processWindow and in isIdentity(): step 1 filled them with the plug-in's boundary, which only applies to what
    // the filter reads (so an unprocessed alpha also premultiplies the processed channels by 0 there, as the
    // source's alpha does with the reference premult rule)
    if ( tmpPixelData && srcPixelData && (srcBoundary != 0) && (cimgSpectrum < tmpPixelComponentCount) ) {
        bool processed[4] = { false, false, false, false };
        assert(tmpPixelComponentCount <= 4);
        for (int c = 0; c < cimgSpectrum; ++c) {
            processed[srcChannel[c]] = true;
        }
        // clears the unprocessed channels of tmp from x = xa to xb (excluded) on row y
        auto clearUnprocessed = [&](int y, int xa, int xb) {
            if (xa >= xb) {
                return; // nothing to clear (the source may extend beyond tmp)
            }
            float *pix = tmpPixelData + ( (size_t)(y - tmpBounds.y1) * tmpWidth + (xa - tmpBounds.x1) ) * tmpPixelComponentCount;
            for (int x = xa; x < xb; ++x, pix += tmpPixelComponentCount) {
                for (int c = 0; c < tmpPixelComponentCount; ++c) {
                    if (!processed[c]) {
                        pix[c] = 0.f;
                    }
                }
            }
        };
        for (int y = tmpBounds.y1; y < tmpBounds.y2; ++y) {
            if ( (y < srcBounds.y1) || (srcBounds.y2 <= y) || (srcBounds.x2 <= srcBounds.x1) ) {
                clearUnprocessed(y, tmpBounds.x1, tmpBounds.x2);
            } else {
                clearUnprocessed( y, tmpBounds.x1, (std::min)(tmpBounds.x2, srcBounds.x1) );
                clearUnprocessed( y, (std::max)(tmpBounds.x1, srcBounds.x2), tmpBounds.x2 );
            }
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // 5- copy+premult+max+mix tmp to dst (only processWindow)

    {
        // in the generator context there may be no source clip (srcPixelComponents is then
        // ePixelComponentNone)
        assert(dstPixelComponentCount != 1 || !src.get() || srcPixelComponents == OFX::ePixelComponentAlpha);
        OFX::auto_ptr<OFX::PixelProcessorFilterBase> fred( createTmpToDstCopier(dstPixelComponents, dstPixelComponentCount, doMasking) );
        assert( fred.get() );
        if ( fred.get() ) {
            setupAndCopy(*fred, time, processWindow, renderScale, src.get(), mask.get(),
                         tmpPixelData, tmpBounds, tmpPixelComponents, tmpPixelComponentCount, tmpBitDepth, tmpRowBytes, 0,
                         dstPixelData, dstBounds, dstPixelComponents, dstPixelComponentCount, dstBitDepth, dstRowBytes,
                         premult, premultChannel, mix, maskInvert);
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // done!
} // >::render

// override the roi call
// Required if the plugin requires a region from the inputs which is different from the rendered region of the output.
// (this is the case here)
template <class Params, bool sourceIsOptional>
void
CImgFilterPluginHelper<Params, sourceIsOptional>::getRegionsOfInterest(const OFX::RegionsOfInterestArguments &args,
                                                                       OFX::RegionOfInterestSetter &rois)
{
# ifndef NDEBUG
    if ( !_supportsRenderScale && ( (args.renderScale.x != 1.) || (args.renderScale.y != 1.) ) ) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }
# endif
    if (!_srcClip) {
        // generator context: the source clip is not used (hosts such as VEGAS still call this action)
        return;
    }
    const double time = args.time;
    const OfxRectD& regionOfInterest = args.regionOfInterest;
    OfxRectD srcRoI;
    double mix = 1.;
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(args.time) ) && _maskClip && _maskClip->isConnected() );
    if (doMasking) {
        _mix->getValueAtTime(time, mix);
        if (OFX::ofxsMixClamped(mix, OFX::MixClampEnum::eMixClamp) == 0.) {
            // identity transform
            //srcRoI = regionOfInterest;

            //rois.setRegionOfInterest(*_srcClip, srcRoI);
            return;
        }
    }

    Params params{}; // see getValuesAtTime()
    getValuesAtTime(args.time, params);

    double pixelaspectratio = ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : 1.;
    OfxRectI rectPixel;
    OFX::Coords::toPixelEnclosing(regionOfInterest, args.renderScale, pixelaspectratio, &rectPixel);
    OfxRectI srcRoIPixel;
    getRoI(rectPixel, args.renderScale, params, &srcRoIPixel);
    OFX::Coords::toCanonical(srcRoIPixel, args.renderScale, pixelaspectratio, &srcRoI);

    if ( doMasking && (OFX::ofxsMixClamped(mix, OFX::MixClampEnum::eMixClamp) != 1.) ) {
        // for masking or mixing, we also need the source image.
        // compute the bounding box with the default ROI
        OFX::Coords::rectBoundingBox(srcRoI, regionOfInterest, &srcRoI);
    }

    // no need to set it on mask (the default ROI is OK)
    rois.setRegionOfInterest(*_srcClip, srcRoI);
}

template <class Params, bool sourceIsOptional>
bool
CImgFilterPluginHelper<Params, sourceIsOptional>::getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args,
                                                                        OfxRectD &rod)
{
# ifndef NDEBUG
    if ( !_supportsRenderScale && ( (args.renderScale.x != 1.) || (args.renderScale.y != 1.) ) ) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }
# endif
    Params params{}; // see getValuesAtTime()
    getValuesAtTime(args.time, params);

    OfxRectI srcRoDPixel = {0, 0, 0, 0};
    {
        double pixelaspectratio = ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : 1.;
        if (_srcClip) {
            OFX::Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(args.time), args.renderScale, pixelaspectratio, &srcRoDPixel);
        }
    }
    OfxRectI rodPixel;
    bool ret = getRegionOfDefinition(srcRoDPixel, args.renderScale, params, &rodPixel);
    if (ret) {
        double pixelaspectratio = _dstClip ? _dstClip->getPixelAspectRatio() : 1.;
        OFX::Coords::toCanonical(rodPixel, args.renderScale, pixelaspectratio, &rod);

        return true;
    }

    return false;
}

template <class Params, bool sourceIsOptional>
bool
CImgFilterPluginHelper<Params, sourceIsOptional>::isIdentity(const OFX::IsIdentityArguments &args,
                                                             OFX::Clip * &identityClip,
                                                             double & /*identityTime*/
                                                             , int& /*view*/, std::string& /*plane*/)
{
# ifndef NDEBUG
    if ( !_supportsRenderScale && ( (args.renderScale.x != 1.) || (args.renderScale.y != 1.) ) ) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }
# endif
    const double time = args.time;
    double mix;
    _mix->getValueAtTime(time, mix);
    if (OFX::ofxsMixClamped(mix, OFX::MixClampEnum::eMixClamp) == 0.) {
        identityClip = _srcClip;

        return true;
    }

    Params params{}; // see getValuesAtTime()
    getValuesAtTime(time, params);

    if (_processR) {
        bool processR;
        bool processG;
        bool processB;
        bool processA;
        _processR->getValueAtTime(args.time, processR);
        _processG->getValueAtTime(args.time, processG);
        _processB->getValueAtTime(args.time, processB);
        _processA->getValueAtTime(args.time, processA);
        if ( premultAlphaLeftOut(time, _supportsComponentRemapping && renderWritesAlpha(params)) ) {
            // as render(): the alpha is left unchanged while (Un)premult is checked (setPremultRule())
            processA = false;
        }
        if (!processR && !processG && !processB && !processA) {
            identityClip = _srcClip;

            return true;
        }
    }

    if ( isIdentity(args, params) ) {
        identityClip = _srcClip;

        return true;
    }

    if ( OFX::ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
} // >::isIdentity

// functions for a reproductible random number generator (used in CImgNoise.cpp and CImgPlasma.cpp)
inline unsigned int
cimg_hash(unsigned int a)
{
    a = (a ^ 61) ^ (a >> 16);
    a = a + (a << 3);
    a = a ^ (a >> 4);
    a = a * 0x27d4eb2d;
    a = a ^ (a >> 15);

    return a;
}

// returns a value from 0 to 0x100000000ULL excluded
inline unsigned int
cimg_irand(unsigned int seed, int x, int y, int nComponents)
{
    return cimg_hash(cimg_hash(cimg_hash(seed ^ x) ^ y) ^ nComponents);
}

inline double
cimg_rand(unsigned int seed, int x, int y, int nComponents, const double val_min, const double val_max)
{
    const double val = cimg_irand(seed, x, y, nComponents) / ( (double)0x100000000ULL );
    return val_min + (val_max - val_min)*val;
}

//! Return a random variable uniformely distributed between [0,val_max].
/**
 **/
inline double
cimg_rand(unsigned int seed, int x, int y, int nComponents, const double val_max = 1.)
{
    return cimg_rand(seed, x, y, nComponents, 0, val_max);
}

//! Return a random variable following a gaussian distribution and a standard deviation of 1.
/**
 **/
inline double
cimg_grand(unsigned int seed, int x, int y, int nComponents)
{
    double x1, w;
    unsigned int s = seed;
    do {
        unsigned int r1 = cimg_irand(s, x, y, nComponents);
        unsigned int r2 = cimg_irand(r1, x, y, nComponents);
        s = r2;

        const double x2 =  2 * (double) r2 / ( (double)0x100000000ULL ) - 1.;
        x1 =  2 * (double) r1 / ( (double)0x100000000ULL ) - 1.;
        w = x1*x1 + x2*x2;
    } while (w<=0 || w>=1.0);
    return x1*std::sqrt((-2*std::log(w))/w);
}

//! Return a random variable following a Poisson distribution of parameter z.
/**
 legacy=true reproduces the old (wrong) distribution, where the same uniform
 random value was used at each iteration.
 **/
inline unsigned int
cimg_prand(unsigned int seed, int x, int y, int nComponents, const double z, bool legacy = false)
{
    if (z<=1.0e-10) {
        return 0;
    }
    if (z>100) {
        return (unsigned int)((std::sqrt(z) * cimg_grand(seed, x, y, nComponents)) + z);
    }
    unsigned int k = 0;
    const double y1 = std::exp(-z);
    for (double s = 1.0; s >= y1; ++k) {
        // each iteration needs an independent uniform random value
        s *= cimg_rand(legacy ? (seed + 1) : cimg_hash(seed + 1 + k), x, y, nComponents);
    }
    return k > 0 ? k - 1 : 0;
}

#endif // ifndef Misc_CImgFilter_h
