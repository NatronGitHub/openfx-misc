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
 * OFX CImgEqualize plugin.
 */

#include <algorithm> // max
#include <memory>
#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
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

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "EqualizeCImg"
#define kPluginGrouping      "Color"
#define kPluginDescription \
    "Equalize histogram of pixel values.\n" \
    "To equalize image brightness only, use the HistEQCImg plugin.\n" \
    "Uses the 'equalize' function from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginIdentifier    "net.sf.cimg.CImgEqualize"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: NaN/inf-safe premultiply (SupportExt #73, #79); Clamp to Range (on by default): values
//      outside [Min, Max] count as Min or Max in the histogram; NbLevels is at least 1
// #271, in the current minor versions: a Fringe checkbox on the mask of the plug-ins with a Mask input
//      (off by default) applies the effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult, where there is one
//      (off by default), divides and re-multiplies by 1 - alpha
// in the current minor versions: the host may not render parts of a frame in parallel (the result depends
//      on the whole image)
// in the current minor versions: each value is equalized with the histogram level it was counted in (CImg's
//      equalize() read the level below, #586), and values outside [Min, Max] (Clamp to Range unchecked) and NaN
//      are left unchanged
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
#define kSupportsTiles 0 // Histogram must be computed on the whole image
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe
// the histogram is computed over the whole image: the host must not split a frame into render windows rendered in
// parallel (kOfxImageEffectPluginPropHostFrameThreading), with or without OpenMP
#define kHostFrameThreading false
#define kSupportsRGBA true
#define kSupportsRGB true
#define kSupportsXY true
#define kSupportsAlpha true

#define kParamNbLevels "nb_levels"
#define kParamNbLevelsLabel "NbLevels"
#define kParamNbLevelsHint "Number of histogram levels used for the equalization."
#define kParamNbLevelsDefault 4096

#define kParamMin "min_value"
#define kParamMinLabel "Min Value"
#define kParamMinHint "Minimum pixel value considered for the histogram computation. Lower values count as Min if Clamp to Range is checked, else they are not counted."
#define kParamMinDefault 0.0

#define kParamMax "max_value"
#define kParamMaxLabel "Max Value"
#define kParamMaxHint "Maximum pixel value considered for the histogram computation. Higher values count as Max if Clamp to Range is checked, else they are not counted."
#define kParamMaxDefault 1.0

#define kParamClampToRange "clampToRange"
#define kParamClampToRangeLabel "Clamp to Range"
#define kParamClampToRangeHint \
    "Values outside [Min, Max] count as Min or Max in the histogram and are equalized as such. " \
    "Unchecked, they are not counted, and are left unchanged."
#define kParamClampToRangeDefault true


/// Equalize plugin
struct CImgEqualizeParams
{
    int nb_levels;
    double min_value;
    double max_value;
    bool clampToRange;
};

class CImgEqualizePlugin
    : public CImgFilterPluginHelper<CImgEqualizeParams, false>
{
public:

    CImgEqualizePlugin(OfxImageEffectHandle handle,
                       int majorVersion)
        : CImgFilterPluginHelper<CImgEqualizeParams, false>(handle, /*usesMask=*/false, kSupportsComponentRemapping, kSupportsTiles, kSupportsMultiResolution, kSupportsRenderScale, /*defaultUnpremult=*/ true)
    {
        setMaskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) );
        setPremultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
        _nb_levels  = fetchIntParam(kParamNbLevels);
        _min_value  = fetchDoubleParam(kParamMin);
        _max_value  = fetchDoubleParam(kParamMax);
        _clampToRange = fetchBooleanParam(kParamClampToRange);
        assert(_nb_levels && _min_value && _max_value && _clampToRange);
    }

    virtual void getValuesAtTime(double time,
                                 CImgEqualizeParams& params) OVERRIDE FINAL
    {
        _nb_levels->getValueAtTime(time, params.nb_levels);
        _min_value->getValueAtTime(time, params.min_value);
        _max_value->getValueAtTime(time, params.max_value);
        _clampToRange->getValueAtTime(time, params.clampToRange);
    }

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    // only called if mix != 0.
    virtual void getRoI(const OfxRectI& rect,
                        const OfxPointD& /*renderScale*/,
                        const CImgEqualizeParams& /*params*/,
                        OfxRectI* roi) OVERRIDE FINAL
    {
        // does not support tiles: the whole image is processed anyway
        *roi = rect;
    }

    virtual void render(const RenderArguments & /*args*/,
                        const CImgEqualizeParams& params,
                        int /*x1*/,
                        int /*y1*/,
                        cimg_library::CImg<cimgpix_t>& /*mask*/,
                        cimg_library::CImg<cimgpix_t>& cimg,
                        int /*alphaChannel*/) OVERRIDE FINAL
    {
        // PROCESSING.
        // This is the only place where the actual processing takes place
        const float vmin = (float)params.min_value;
        const float vmax = (float)params.max_value;
        if (params.clampToRange) {
            // equalize() leaves the values outside [vmin, vmax] out of the histogram (cut() and equalize()
            // both accept vmin > vmax)
            cimg.cut(vmin, vmax);
        }
        // at least one level, also on hosts that do not clamp the param to its range
        cimg.equalize(std::max(1, params.nb_levels), vmin, vmax);
    }

    //virtual bool isIdentity(const IsIdentityArguments &/*args*/, const CImgEqualizeParams& /*params*/) OVERRIDE FINAL
    //{
    //    return false;
    //};

private:

    // params
    IntParam *_nb_levels;
    DoubleParam *_min_value;
    DoubleParam *_max_value;
    BooleanParam *_clampToRange;
};


mDeclarePluginFactoryVersioned(CImgEqualizePluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgEqualizePluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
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
CImgEqualizePluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                           ContextEnum context)
{
    // create the clips and params
    PageParamDescriptor *page = CImgEqualizePlugin::describeInContextBegin(desc, context,
                                                                           kSupportsRGBA,
                                                                           kSupportsRGB,
                                                                           kSupportsXY,
                                                                           kSupportsAlpha,
                                                                           kSupportsTiles,
                                                                           /*processRGB=*/ true,
                                                                           /*processAlpha*/ false,
                                                                           /*processIsSecret=*/ false);

    {
        IntParamDescriptor *param = desc.defineIntParam(kParamNbLevels);
        param->setLabel(kParamNbLevelsLabel);
        param->setHint(kParamNbLevelsHint);
        param->setDefault(kParamNbLevelsDefault);
        param->setRange(1, INT_MAX);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamMin);
        param->setLabel(kParamMinLabel);
        param->setHint(kParamMinHint);
        param->setDefault(kParamMinDefault);
        param->setDisplayRange(0., 1.);
        param->setIncrement(0.001);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamMax);
        param->setLabel(kParamMaxLabel);
        param->setHint(kParamMaxHint);
        param->setDefault(kParamMaxDefault);
        param->setDisplayRange(0., 1.);
        param->setIncrement(0.001);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampToRange);
        param->setLabel(kParamClampToRangeLabel);
        param->setHint(kParamClampToRangeHint);
        param->setDefault(kParamClampToRangeDefault);
        if (page) {
            page->addChild(*param);
        }
    }

    CImgEqualizePlugin::describeInContextEnd(desc, context, page, /*hasUnpremult=*/ true, /*hasMask=*/ true,
                                             ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
}

template<unsigned int majorVersion>
ImageEffect*
CImgEqualizePluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                        ContextEnum /*context*/)
{
    return new CImgEqualizePlugin(handle, majorVersion);
}

// version 2 is kept for backward compatibility (the raw mask weight)
static CImgEqualizePluginFactory<2> pold(kPluginIdentifier, kPluginVersionMinorV2);
static CImgEqualizePluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(pold)
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
