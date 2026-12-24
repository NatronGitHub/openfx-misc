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
 * OFX CImgMatrix plugin.
 */

#include <memory>
#include <cmath>
#include <cstring>
#include <cfloat> // DBL_MAX
#include <algorithm>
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
using namespace cimg_library;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "Matrix0x0CImg"
#define kPluginGrouping      "Filter/Matrix"
#define kPluginDescription \
"Convolves the image with a matrix of coefficients.\n" \
"Each output pixel is the sum of the input pixels around it, each weighted by the matrix coefficient at its place (the matrix is centered on the output pixel).\n" \
"For example, the matrix [-1 -1 -1] [-1 8 -1] [-1 -1 -1] gives 8 times the center pixel minus the sum of its eight neighbours: an approximation of the Laplacian (up to its sign), which detects edges.\n" \
"Uses the CImg library.\n" \
"CImg is a free, open-source library distributed under the CeCILL-C " \
"(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
"It can be used in commercial applications (see http://cimg.eu)."

#define kPluginIdentifier    "eu.cimg.CImgMatrix"
// History:
// version 1.0: initial version
// version 1.1: NaN/inf-safe premultiply (SupportExt #73, #79)
// #271, in the current minor versions: a Fringe checkbox on the mask of the plug-ins with a Mask input
//      (off by default) applies the effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult, where there is one
//      (off by default), divides and re-multiplies by 1 - alpha
// version 2.0 (#557; version 1 kept): the weight of the mask (after Invert Mask and Fringe) times Mix is
//              clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the
//              effect (version 1 keeps the raw mask)
// in place (version 2 is not released, openfx-supportext#414): with (Un)premult checked, the colour is divided by
//      the input alpha only where it is in (0, 1) and multiplied back by that alpha (black where it is 0 or less,
//      processed as it is where it is 1 or more), and the alpha is left unchanged (A is then disabled);
//      connecting a premultiplied Source no longer checks (Un)premult
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 2 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kVersionPremultReference 2 // the first major version with the reference (un)premult rule
                                   // (PremultRuleEnum::ePremultRuleReference, openfx-supportext#414)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1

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

#define kParamMatrix "matrix"
#define kParamMatrixLabel "Matrix", "The coefficients of the matrix filter."
#define kParamMatrixCoeffLabel "", "Matrix coefficient."

#define kParamNormalize "normalize"
#define kParamNormalizeLabel "Normalize", "Normalize the matrix coefficients so that their sum is 1."


// index in the 3x3 matrix of row (or column) i of a dim x dim matrix (dim is 3 or 5):
// a 5x5 matrix is folded as 0,1 -> 0, 2 -> 1, 3,4 -> 2
static inline int
foldIndexTo3x3(int i,
               int dim)
{
    if (dim == 3) {
        return i;
    }

    return (i < 2) ? 0 : ( (i == 2) ? 1 : 2 );
}

/// Matrix plugin
template<int dim>
struct CImgMatrixParams
{
    double coeff[dim*dim];
    bool normalize;
};

template<int dim>
class CImgMatrixPlugin
: public CImgFilterPluginHelper<CImgMatrixParams<dim>, false>
{
public:

    CImgMatrixPlugin(OfxImageEffectHandle handle,
                     int majorVersion)
    : CImgFilterPluginHelper<CImgMatrixParams<dim>, false>(handle, /*usesMask=*/false, kSupportsComponentRemapping, kSupportsTiles, kSupportsMultiResolution, kSupportsRenderScale, /*defaultUnpremult=*/ false)
    {
        this->setMaskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) );
        this->setPremultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
        for (int i = 0; i < dim; ++i) {
            for (int j = 0; j < dim; ++j) {
                _coeff[i*dim + j] = ImageEffect::fetchDoubleParam(std::string(kParamMatrix) + (char)('1' + i) + (char)('1' + j));
                assert(_coeff[i*dim + j]);
            }
        }
        _normalize  = ImageEffect::fetchBooleanParam(kParamNormalize);
        assert(_normalize);
    }

    virtual void getValuesAtTime(double time,
                                 CImgMatrixParams<dim>& params) OVERRIDE FINAL
    {
        for (int i = 0; i < dim; ++i) {
            for (int j = 0; j < dim; ++j) {
                _coeff[i*dim + j]->getValueAtTime(time, params.coeff[i*dim + j]);
            }
        }
        _normalize->getValueAtTime(time, params.normalize);
    }

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    // only called if mix != 0.
    virtual void getRoI(const OfxRectI& rect,
                        const OfxPointD& renderScale,
                        const CImgMatrixParams<dim>& /*params*/,
                        OfxRectI* roi) OVERRIDE FINAL
    {
        int delta_pix_x = (int)std::ceil((dim * renderScale.x - 1)/2.);
        int delta_pix_y = (int)std::ceil((dim * renderScale.x - 1)/2.); // note: we only use renderScale.x

        cimgPadRect(rect, delta_pix_x, delta_pix_y, roi);
    }

    virtual void render(const RenderArguments &args,
                        const CImgMatrixParams<dim>& params,
                        int /*x1*/,
                        int /*y1*/,
                        CImg<cimgpix_t>& /*mask*/,
                        CImg<cimgpix_t>& cimg,
                        int /*alphaChannel*/) OVERRIDE FINAL
    {
        // PROCESSING.
        // This is the only place where the actual processing takes place
        // compute the filter size from renderscale.x:
        // - 1x1: identity if normalize is checked, else mult by scalar
        // - 3x3 if dim=3 and renderScale.x > 0.33 or dim=5 and renderScale.x > 0.4
        // - 5x5 if dim=5 and renderScale.x > 0.6
        const OfxPointD& renderScale = args.renderScale;
        double sum = 0.;
        for (int i=0; i < dim * dim; ++i) {
            sum += params.coeff[i];
        }
        double s = 1;
        if (params.normalize) {
            s = sum;
            if (s == 0.) {
                ImageEffect::setPersistentMessage(OFX::Message::eMessageError, "", "Matrix sums to zero, cannot normalize");
                throwSuiteStatusException(kOfxStatFailed);
            }
        }
        if (dim == 5 && renderScale.x > 0.6) {
            CImg<cimgpix_t> res(cimg.width(), cimg.height(), cimg.depth(), cimg.spectrum());
            double *M = (double*)params.coeff;
            double Mbb = M[0]; double Mpb = M[1]; double Mcb = M[2]; double Mnb = M[3]; double Mab = M[4];
            double Mbp = M[5]; double Mpp = M[6]; double Mcp = M[7]; double Mnp = M[8]; double Map = M[9];
            double Mbc = M[10]; double Mpc = M[11]; double Mcc = M[12]; double Mnc = M[13]; double Mac = M[14];
            double Mbn = M[15]; double Mpn = M[16]; double Mcn = M[17]; double Mnn = M[18]; double Man = M[19];
            double Mba = M[20]; double Mpa = M[21]; double Mca = M[22]; double Mna = M[23]; double Maa = M[24];

            cimg_pragma_openmp(parallel for cimg_openmp_if(cimg.width() * cimg.height() >= 262144 && cimg.spectrum() >= 2))
            cimg_forC(cimg,c) {
                cimgpix_t *ptrd = res.data() + cimg.width() * cimg.height() * c;
                CImg_5x5(I,cimgpix_t);
                cimg_for5x5(cimg,x,y,0,c,I,cimgpix_t) {
                    *(ptrd++) = static_cast<cimgpix_t>(Mbb * Ibb + Mpb * Ipb + Mcb * Icb + Mnb * Inb + Mab * Iab +
                                                       Mbp * Ibp + Mpp * Ipp + Mcp * Icp + Mnp * Inp + Map * Iap +
                                                       Mbc * Ibc + Mpc * Ipc + Mcc * Icc + Mnc * Inc + Mac * Iac +
                                                       Mbn * Ibn + Mpn * Ipn + Mcn * Icn + Mnn * Inn + Man * Ian +
                                                       Mba * Iba + Mpa * Ipa + Mca * Ica + Mna * Ina + Maa * Iaa);
                }
            }
            cimg = res;
            if (params.normalize) {
                cimg /= s;
            }

        } else if ( (dim == 3 && renderScale.x > 1./3.) ||
                    (dim == 5 && renderScale.x > 0.4) ) {
            CImg<cimgpix_t> res(cimg.width(), cimg.height(), cimg.depth(), cimg.spectrum());
            // for a 5x5 matrix, fold the outer rows/columns into the 3x3 matrix,
            // so that the sum of coefficients is kept
            double M[9] = {0., 0., 0., 0., 0., 0., 0., 0., 0.};
            for (int i = 0; i < dim; ++i) {
                const int i3 = foldIndexTo3x3(i, dim);
                for (int j = 0; j < dim; ++j) {
                    const int j3 = foldIndexTo3x3(j, dim);
                    M[i3 * 3 + j3] += params.coeff[i * dim + j];
                }
            }
            double Mpp = M[0]; double Mcp = M[1]; double Mnp = M[2];
            double Mpc = M[3]; double Mcc = M[4]; double Mnc = M[5];
            double Mpn = M[6]; double Mcn = M[7]; double Mnn = M[8];

            cimg_pragma_openmp(parallel for cimg_openmp_if(cimg.width() * cimg.height() >= 262144 && cimg.spectrum() >= 2))
            cimg_forC(cimg,c) {
                cimgpix_t *ptrd = res.data() + cimg.width() * cimg.height() * c;
                CImg_3x3(I,cimgpix_t);
                cimg_for3x3(cimg,x,y,0,c,I,cimgpix_t) {
                    *(ptrd++) = static_cast<cimgpix_t>(Mpp * Ipp + Mcp * Icp + Mnp * Inp +
                                                       Mpc * Ipc + Mcc * Icc + Mnc * Inc +
                                                       Mpn * Ipn + Mcn * Icn + Mnn * Inn);
                }
            }
            cimg = res;
            if (params.normalize) {
                cimg /= s;
            }

        } else {
            // the matrix is reduced to a 1x1 matrix: the sum of its coefficients
            if (params.normalize) {
                return;
            }
            cimg *= sum;
        }
    }

    virtual bool isIdentity(const IsIdentityArguments &/*args*/,
                            const CImgMatrixParams<dim>& params) OVERRIDE FINAL
    {
        for (int i = 0; i < dim; ++i) {
            for (int j = 0; j < dim; ++j) {
                bool isIdentityCoeff = false;
                if (i == (dim-1)/2 && j == (dim-1)/2 ) {
                    if ( (params.coeff[i*dim + j] == 1.) ||
                        (params.coeff[i*dim + j] != 0. && params.normalize) ) {
                        isIdentityCoeff = true;
                    }
                } else if (params.coeff[i*dim + j] == 0.) {
                    isIdentityCoeff = true;
                }
                if (!isIdentityCoeff) {
                    return false;
                }
            }
        }
        return true;
    };

    virtual void changedParam(const InstanceChangedArgs &args,
                              const std::string &paramName) OVERRIDE FINAL
    {
        CImgFilterPluginHelper<CImgMatrixParams<dim>, false>::changedParam(args, paramName);
    }
private:

    // params
    DoubleParam *_coeff[dim*dim];
    BooleanParam *_normalize;
};


//mDeclarePluginFactory(CImgMatrixPluginFactory, {ofxsThreadSuiteCheck();}, {});
// one class per size and major version: the OFX support library keeps the plug-in's identity per factory class
template<int dim, unsigned int majorVersion>
class CImgMatrixPluginFactory
: public PluginFactoryHelper<CImgMatrixPluginFactory<dim, majorVersion> >
{
public:
    CImgMatrixPluginFactory(const std::string & id, unsigned int verMin)
    : PluginFactoryHelper<CImgMatrixPluginFactory<dim, majorVersion> >(id, majorVersion, verMin)
    {
    }

    virtual void load() OVERRIDE FINAL {ofxsThreadSuiteCheck();}
    virtual void describe(ImageEffectDescriptor &desc) OVERRIDE FINAL;
    virtual void describeInContext(ImageEffectDescriptor &desc, ContextEnum context) OVERRIDE FINAL;
    virtual ImageEffect* createInstance(OfxImageEffectHandle handle, ContextEnum context) OVERRIDE FINAL;
};

template<int dim, unsigned int majorVersion>
void
CImgMatrixPluginFactory<dim, majorVersion>::describe(ImageEffectDescriptor& desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }

    // basic labels
    std::string pluginName(kPluginName);
    std::replace( pluginName.begin(), pluginName.end(), '0', (char)('0' + dim));
    desc.setLabel(pluginName);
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

template<int dim, unsigned int majorVersion>
void
CImgMatrixPluginFactory<dim, majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                         ContextEnum context)
{
    // create the clips and params
    PageParamDescriptor *page = CImgMatrixPlugin<dim>::describeInContextBegin(desc, context,
                                                                              kSupportsRGBA,
                                                                              kSupportsRGB,
                                                                              kSupportsXY,
                                                                              kSupportsAlpha,
                                                                              kSupportsTiles,
                                                                              /*processRGB=*/ true,
                                                                              /*processAlpha*/ true,
                                                                              /*processIsSecret=*/ false);
    
    
    {
        GroupParamDescriptor* group = desc.defineGroupParam(kParamMatrix);
        if (group) {
            group->setLabelAndHint(kParamMatrixLabel);
            group->setOpen(true);
        }
        for (int i = dim-1; i >=0; --i) {
            for (int j = 0; j < dim; ++j) {
                DoubleParamDescriptor* param = desc.defineDoubleParam(std::string(kParamMatrix) + (char)('1' + i) + (char)('1' + j));
                param->setLabelAndHint(kParamMatrixCoeffLabel);
                param->setDisplayRange(-1., 1.);
                param->setDefault(0.);
                if (j < dim - 1) {
                    param->setLayoutHint(eLayoutHintNoNewLine, 1);
                }
                if (group) {
                    param->setParent(*group);
                }
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamNormalize);
        param->setLabelAndHint(kParamNormalizeLabel);
        param->setDefault(false);
        param->setAnimates(false);
        //if (group) {
        //    param->setParent(*group);
        //}
        if (page) {
            page->addChild(*param);
        }
    }

    CImgMatrixPlugin<dim>::describeInContextEnd(desc, context, page, /*hasUnpremult=*/ true, /*hasMask=*/ true,
                                                ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
}

template<int dim, unsigned int majorVersion>
ImageEffect*
CImgMatrixPluginFactory<dim, majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                      ContextEnum /*context*/)
{
    return new CImgMatrixPlugin<dim>(handle, majorVersion);
}

// version 1 is kept for backward compatibility (the raw mask weight)
static CImgMatrixPluginFactory<3, 1> p3old(kPluginIdentifier "3x3", kPluginVersionMinorV1);
static CImgMatrixPluginFactory<5, 1> p5old(kPluginIdentifier "5x5", kPluginVersionMinorV1);
static CImgMatrixPluginFactory<3, kPluginVersionMajor> p3(kPluginIdentifier "3x3", kPluginVersionMinor);
static CImgMatrixPluginFactory<5, kPluginVersionMajor> p5(kPluginIdentifier "5x5", kPluginVersionMinor);
mRegisterPluginFactoryInstance(p3old)
mRegisterPluginFactoryInstance(p5old)
mRegisterPluginFactoryInstance(p3)
mRegisterPluginFactoryInstance(p5)

OFXS_NAMESPACE_ANONYMOUS_EXIT

