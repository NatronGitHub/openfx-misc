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
 * OFX CImgGuided plugin.
 */

#include <memory>
#include <cmath>
#include <cstring>
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#include <windows.h>
#endif

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsCopier.h"

#include "CImgFilter.h"

#if cimg_version < 161
#error "This plugin requires CImg 1.6.1, please upgrade CImg."
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "SmoothGuidedCImg"
#define kPluginGrouping      "Filter"
#define kPluginDescription \
    "Blur image, with the Guided Image filter.\n" \
    "The algorithm is described in: " \
    "He et al., \"Guided Image Filtering,\" " \
    "http://research.microsoft.com/en-us/um/people/kahe/publications/pami12guidedfilter.pdf\n" \
    "Uses the 'blur_guided' function from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginIdentifier    "net.sf.cimg.CImgGuided"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: NaN/inf-safe premultiply (SupportExt #73, #79)
// #271, in the current minor versions: a Fringe checkbox on the mask of the plug-ins with a Mask input
//      (off by default) applies the effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult, where there is one
//      (off by default), divides and re-multiplies by 1 - alpha
// version 3.0 (#557; version 2 kept): the weight of the mask (after Invert Mask and Fringe) times Mix is
//              clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the
//              effect (version 2 keeps the raw mask)
// in place (version 3 is not released, openfx-supportext#414): with (Un)premult checked, the colour is divided by
//      the input alpha only where it is in (0, 1) and multiplied back by that alpha (black where it is 0 or less,
//      processed as it is where it is 1 or more), and the alpha is left unchanged (A is then disabled);
//      connecting a premultiplied Source no longer checks (Un)premult
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kVersionPremultReference 3 // the first major version with the reference (un)premult rule
                                   // (PremultRuleEnum::ePremultRuleReference, openfx-supportext#414)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 1 // the minor version of the obsolete version 2

#define kSupportsComponentRemapping 1
#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe
#if cimg_use_openmp!=0
#define kHostFrameThreading false
#else
#define kHostFrameThreading true
#endif
#define kSupportsRGBA true
#define kSupportsRGB true
#define kSupportsXY true
#define kSupportsAlpha true

#define kParamRadius "radius"
#define kParamRadiusLabel "Radius"
#define kParamRadiusHint "Radius of the spatial kernel (positional sigma), in pixel units (>=0)."
#define kParamRadiusDefault 5

#define kParamEpsilon "epsilon"
#define kParamEpsilonLabel "Smoothness"
#define kParamEpsilonHint "Regularization parameter. The actual guided filter parameter is epsilon^2)."
#define kParamEpsilonDefault 0.2

#define kParamIterations "iterations"
#define kParamIterationsLabel "Iterations"
#define kParamIterationsHint "Number of iterations."
#define kParamIterationsDefault 1


/// Guided plugin
struct CImgGuidedParams
{
    int radius;
    double epsilon;
    int iterations;
};

class CImgGuidedPlugin
    : public CImgFilterPluginHelper<CImgGuidedParams, false>
{
public:

    CImgGuidedPlugin(OfxImageEffectHandle handle,
                     int majorVersion)
        : CImgFilterPluginHelper<CImgGuidedParams, false>(handle, /*usesMask=*/false, kSupportsComponentRemapping, kSupportsTiles, kSupportsMultiResolution, kSupportsRenderScale, /*defaultUnpremult=*/ true)
    {
        setMaskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) );
        setPremultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
        _radius  = fetchIntParam(kParamRadius);
        _epsilon  = fetchDoubleParam(kParamEpsilon);
        _iterations = fetchIntParam(kParamIterations);
        assert(_radius && _epsilon && _iterations);
    }

    virtual void getValuesAtTime(double time,
                                 CImgGuidedParams& params) OVERRIDE FINAL
    {
        _radius->getValueAtTime(time, params.radius);
        _epsilon->getValueAtTime(time, params.epsilon);
        _iterations->getValueAtTime(time, params.iterations);
    }

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    // only called if mix != 0.
    virtual void getRoI(const OfxRectI& rect,
                        const OfxPointD& renderScale,
                        const CImgGuidedParams& params,
                        OfxRectI* roi) OVERRIDE FINAL
    {
        // each iteration of blur_guided applies two box filters of radius r
        int delta_pix = (int)std::ceil(2 * params.radius * renderScale.x * params.iterations);

        cimgPadRect(rect, delta_pix, delta_pix, roi);
    }

    virtual void render(const RenderArguments &args,
                        const CImgGuidedParams& params,
                        int /*x1*/,
                        int /*y1*/,
                        cimg_library::CImg<cimgpix_t>& /*mask*/,
                        cimg_library::CImg<cimgpix_t>& cimg,
                        int /*alphaChannel*/) OVERRIDE FINAL
    {
        // PROCESSING.
        // This is the only place where the actual processing takes place
        if ( (params.iterations <= 0) || (params.radius <= 0) ) {
            return;
        }
        for (int i = 0; i < params.iterations; ++i) {
            if ( abort() ) {
                return;
            }

            // blur_guided was introduced in CImg 1.6.0 on Thu Oct 30 11:47:06 2014 +0100
            cimg.blur_guided( cimg, (float)(params.radius * args.renderScale.x), (float)(params.epsilon * params.epsilon) );
        }
    }

    virtual bool isIdentity(const IsIdentityArguments & /*args*/,
                            const CImgGuidedParams& params) OVERRIDE FINAL
    {
        return (params.iterations <= 0) || (params.radius == 0);
    };

private:

    // params
    IntParam *_radius;
    DoubleParam *_epsilon;
    IntParam *_iterations;
};


mDeclarePluginFactoryVersioned(CImgGuidedPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgGuidedPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }

    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // add supported context
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    // add supported pixel depths
    //desc.addSupportedBitDepth(eBitDepthUByte);
    //desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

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
}

template<unsigned int majorVersion>
void
CImgGuidedPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                         ContextEnum context)
{
    // create the clips and params
    PageParamDescriptor *page = CImgGuidedPlugin::describeInContextBegin(desc, context,
                                                                         kSupportsRGBA,
                                                                         kSupportsRGB,
                                                                         kSupportsXY,
                                                                         kSupportsAlpha,
                                                                         kSupportsTiles,
                                                                         /*processRGB=*/ true,
                                                                         /*processAlpha*/ false,
                                                                         /*processIsSecret=*/ false);

    {
        IntParamDescriptor *param = desc.defineIntParam(kParamRadius);
        param->setLabel(kParamRadiusLabel);
        param->setHint(kParamRadiusHint);
        param->setRange(0, 100);
        param->setDisplayRange(1, 10);
        param->setDefault(kParamRadiusDefault);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamEpsilon);
        param->setLabel(kParamEpsilonLabel);
        param->setHint(kParamEpsilonHint);
        param->setRange(0, 1.);
        param->setDisplayRange(0., 0.4);
        param->setDefault(kParamEpsilonDefault);
        param->setIncrement(0.005);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamIterations);
        param->setLabel(kParamIterationsLabel);
        param->setHint(kParamIterationsHint);
        param->setRange(0, 10);
        param->setDisplayRange(0, 10);
        param->setDefault(kParamIterationsDefault);
        if (page) {
            page->addChild(*param);
        }
    }

    CImgGuidedPlugin::describeInContextEnd(desc, context, page, /*hasUnpremult=*/ true, /*hasMask=*/ true,
                                           ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
} // CImgGuidedPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
CImgGuidedPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                      ContextEnum /*context*/)
{
    return new CImgGuidedPlugin(handle, majorVersion);
}

// version 2 is kept for backward compatibility (the raw mask weight)
static CImgGuidedPluginFactory<2> pold(kPluginIdentifier, kPluginVersionMinorV2);
static CImgGuidedPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(pold)
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
