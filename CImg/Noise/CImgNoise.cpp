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
 * OFX CImgNoise plugin.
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

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "NoiseCImg"
#define kPluginGrouping      "Draw"
#define kPluginDescription \
    "Add random noise to input stream.\n" \
    "\n" \
    "Uses the 'noise' function from the CImg library, modified so that noise is reproductible at each render.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginIdentifier    "net.sf.cimg.CImgNoise"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1 (kept for backward compatibility): NaN/inf-safe premultiply (SupportExt #73, #79)
// version 3.0: fix Rice noise (used the first channel only, real and imaginary parts were identical),
//              Poisson noise (wrong distribution), and Salt & Pepper noise (pattern depended on the tile,
//              and the salt and pepper values were the max and min of each tile; they are now 1 and 0);
//              NaN/inf-safe premultiply (SupportExt #73, #79)
// #271, in the current minor versions: a Fringe checkbox on the mask of the plug-ins with a Mask input
//      (off by default) applies the effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult, where there is one
//      (off by default), divides and re-multiplies by 1 - alpha
// in the current minor versions: in the general context, the time domain is the frame range of the connected Source
//      (optional; the Mask never counts), the spec's rule applied to the connected non-mask inputs; a host that
//      follows the OFX spec made it infinite; with no Source connected, the host decides (Natron#3010)
// in version 3.0 (not released yet, #557): the weight of the mask (after Invert Mask and Fringe) times Mix is
//      clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the effect
// in place (version 3 is not released, openfx-supportext#414): with (Un)premult checked, the colour is divided by
//      the input alpha only where it is in (0, 1) and multiplied back by that alpha (black where it is 0 or less,
//      processed as it is where it is 1 or more), and the alpha is left unchanged (A is then disabled);
//      connecting a premultiplied Source no longer checks (Un)premult
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kVersionPremultReference 3 // the first major version with the reference (un)premult rule
                                   // (PremultRuleEnum::ePremultRuleReference, openfx-supportext#414)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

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

#define kParamSigma "sigma"
#define kParamSigmaLabel "Sigma"
#define kParamSigmaHint "Amplitude of the random additive noise."
#define kParamSigmaDefault 0.01

#define kParamType "type"
#define kParamTypeLabel "Type"
#define kParamTypeHint "Type of additive noise."
#define kParamTypeOptionGaussian "Gaussian", "Gaussian noise.", "gaussian"
#define kParamTypeOptionUniform "Uniform", "Uniform noise.", "uniform"
#define kParamTypeOptionSaltPepperLegacy "Salt & Pepper", "Salt & pepper noise.", "saltnpepper"
#define kParamTypeOptionSaltPepper "Salt & Pepper", "Salt & pepper noise: a fraction Sigma (in percent) of the pixel values is set to 0 (pepper) or 1 (salt).", "saltnpepper"
#define kParamTypeOptionPoisson "Poisson", "Poisson noise. Image is divided by Sigma before computing noise, then remultiplied by Sigma.", "poisson"
#define kParamTypeOptionRice "Rice", "Rician noise.", "rice"
#define kParamTypeDefault eTypeGaussian

#define kParamSeed "seed"
#define kParamSeedLabel "Seed"
#define kParamSeedHint "Random seed: change this if you want different instances to have different noise."

#define kParamStaticSeed "staticSeed"
#define kParamStaticSeedLabel "Static Seed"
#define kParamStaticSeedHint "Checked: the noise is the same on every frame. Unchecked: it changes from frame to frame."

enum TypeEnum
{
    eTypeGaussian = 0,
    eTypeUniform,
    eTypeSaltPepper,
    eTypePoisson,
    eTypeRice,
};

#define cimg_noise_internal

#ifdef cimg_noise_internal

// the following is cimg_library::CImg::noise(), but with a fixed seed and pseudo-random function
//! Add random noise to pixel values.

#define T cimgpix_t
#define Tfloat cimgpixfloat_t
using namespace cimg_library;

// derive a second seed from seed, to get random values independent from those drawn with seed
// (0x9e3779b9 is the usual golden-ratio hashing constant)
static inline unsigned int
otherSeed(unsigned int seed)
{
    return cimg_hash(seed ^ 0x9e3779b9U);
}

//! Add random noise to pixel values.
// Differences with the original cimg_library::CImg::noise:
// - static function
// - replaced *this with img
// - replaced all cimg_rof loops with cimg_forXYC, in order to get reproductible results
// - replaced cimg::grand with cimg_grand, etc.
// - add cimg_pragma_openmp(...)
/**
 \param sigma Amplitude of the random additive noise. If \p sigma<0, it stands for a percentage of the
 global value range.
 \param noise_type Type of additive noise (can be \p 0=gaussian, \p 1=uniform, \p 2=Salt and Pepper,
 \p 3=Poisson or \p 4=Rician).
 \return A reference to the modified image instance.
 \note
 - For Poisson noise (\p noise_type=3), parameter \p sigma is ignored, as Poisson noise only depends on
 the image value itself.
 - Function \p CImg<T>::get_noise() is also defined. It returns a non-shared modified copy of the image instance.
 \par Example
 \code
 const CImg<float> img("reference.jpg"), res = img.get_noise(40);
 (img,res.normalize(0,255)).display();
 \endcode
 \image html ref_noise.jpg
 **/
static
CImg<T>&
noise(CImg<T>&img, const double sigma, const unsigned int noise_type, unsigned int seed, int x1, int y1, bool legacy)
{
    if (img.is_empty()) {
        return img;
    }
    const Tfloat vmin = (Tfloat)cimg::type<T>::min();
    const Tfloat vmax = (Tfloat)cimg::type<T>::max();
    Tfloat nsigma = (Tfloat)sigma;
    Tfloat m = 0;
    Tfloat M = 0;
    if (nsigma==0 && noise_type!=3) {
        return img;
    }
    if (nsigma<0 || (noise_type==2 && legacy)) {
        // legacy: the salt and pepper values were the min and max of the tile being rendered,
        // so they differed from tile to tile (kept so old projects render the same)
        m = (Tfloat)img.min_max(M);
    }
    if (nsigma<0) {
        nsigma = (Tfloat)(-nsigma*(M-m)/100.0);
    }
    switch (noise_type) {
        case 0 : { // Gaussian noise
            cimg_pragma_openmp(parallel for collapse(3) cimg_openmp_if(img.size()>=2048))
            cimg_forXYC(img, x, y, c) {
                Tfloat val = (Tfloat)(img(x,y,0,c) + nsigma * cimg_grand(seed, x + x1, y + y1, c));
                if (val > vmax) {
                    val = vmax;
                } else if (val < vmin) {
                    val = vmin;
                }
                img(x,y,0,c) = (T)val;
            }
        } break;
        case 1 : { // Uniform noise
            cimg_pragma_openmp(parallel for collapse(3) cimg_openmp_if(img.size()>=2048))
            cimg_forXYC(img, x, y, c) {
                Tfloat val = (Tfloat)(img(x,y,0,c) + nsigma * cimg_rand(seed, x + x1, y + y1, c, -1,1));
                if (val > vmax) {
                    val = vmax;
                } else if (val < vmin) {
                    val = vmin;
                }
                img(x,y,0,c) = (T)val;
            }
        } break;
        case 2 : { // Salt & Pepper noise
            if (nsigma<0) {
                nsigma = -nsigma;
            }
            if (!legacy) {
                // a render only sees its own tile (OFX: the render window), so the range of
                // the whole image is not available: use black and white, which is what
                // "salt and pepper" means, so that all tiles get the same values
                m = 0;
                M = cimg::type<T>::is_float()?(Tfloat)1:(Tfloat)cimg::type<T>::max();
            } else if (M==m) {
                m = 0;
                M = cimg::type<T>::is_float()?(Tfloat)1:(Tfloat)cimg::type<T>::max();
            }
            cimg_pragma_openmp(parallel for collapse(3) cimg_openmp_if(img.size()>=2048))
            cimg_forXYC(img, x, y, c) {
                // legacy: the probability depended on the tile position and size
                if ( ( legacy ? cimg_rand(seed, x + x1, y1 + img.height() - y, c, 100) :
                       cimg_rand(otherSeed(seed), x + x1, y + y1, c, 100) ) < nsigma ) {
                    img(x,y,0,c) = (T)(cimg_rand(seed, x + x1, y + y1, c)<0.5?M:m);
                }
            }
        } break;
        case 3 : { // Poisson Noise
            cimg_pragma_openmp(parallel for collapse(3) cimg_openmp_if(img.size()>=2048))
            cimg_forXYC(img,x,y,c) {
                img(x,y,0,c) = (T)cimg_prand(seed, x + x1, y + y1, c, img(x,y,0,c), legacy);
            }
        } break;
        case 4 : { // Rice noise
            const Tfloat sqrt2 = (Tfloat)std::sqrt(2.0);
            cimg_pragma_openmp(parallel for collapse(3) cimg_openmp_if(img.size()>=2048))
            cimg_forXYC(img, x, y, c) {
                const Tfloat
                // legacy: used the first channel only, and re and im had the same noise
                val0 = (Tfloat)(legacy ? img(x,y) : img(x,y,0,c))/sqrt2,
                re = (Tfloat)(val0 + nsigma * cimg_grand(seed, x + x1, y + y1, c)),
                im = (Tfloat)(val0 + nsigma * cimg_grand(legacy ? seed : otherSeed(seed), x + x1, y + y1, c));
                Tfloat val = cimg::hypot(re,im);
                if (val > vmax) {
                    val = vmax;
                } else if (val < vmin) {
                    val = vmin;
                }
                img(x,y,0,c) = (T)val;
            }
        } break;
        default :
            /*
             throw CImgArgumentException(_cimg_instance
             "noise(): Invalid specified noise type %d "
             "(should be { 0=gaussian | 1=uniform | 2=salt&Pepper | 3=poisson }).",
             cimg_instance,
             noise_type);
             */
            break;
    }
    return img;
}
#endif // cimg_noise_internal

/// Noise plugin
struct CImgNoiseParams
{
    double sigma;
    int type_i;
    int seed;
    bool staticSeed;
};

class CImgNoisePlugin
    : public CImgFilterPluginHelper<CImgNoiseParams, true>
{
public:

    CImgNoisePlugin(OfxImageEffectHandle handle,
                    int majorVersion)
        : CImgFilterPluginHelper<CImgNoiseParams, true>(handle, /*usesMask=*/false, kSupportsComponentRemapping, kSupportsTiles, kSupportsMultiResolution, kSupportsRenderScale, /*defaultUnpremult=*/ false)
        , _legacy(majorVersion < 3)
    {
        setMaskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) );
        setPremultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
        _sigma  = fetchDoubleParam(kParamSigma);
        _type = fetchChoiceParam(kParamType);
        assert(_sigma && _type);
        _seed   = fetchIntParam(kParamSeed);
        _staticSeed = fetchBooleanParam(kParamStaticSeed);
        assert(_seed && _staticSeed);
    }

    virtual void getValuesAtTime(double time,
                                 CImgNoiseParams& params) OVERRIDE FINAL
    {
        _sigma->getValueAtTime(time, params.sigma);
        _type->getValueAtTime(time, params.type_i);
        _seed->getValueAtTime(time, params.seed);
        _staticSeed->getValueAtTime(time, params.staticSeed);
    }

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    // only called if mix != 0.
    virtual void getRoI(const OfxRectI& rect,
                        const OfxPointD& /*renderScale*/,
                        const CImgNoiseParams& /*params*/,
                        OfxRectI* roi) OVERRIDE FINAL
    {
        *roi = rect;
    }

    virtual void render(const RenderArguments &args,
                        const CImgNoiseParams& params,
                        int x1,
                        int y1,
                        cimg_library::CImg<cimgpix_t>& /*mask*/,
                        cimg_library::CImg<cimgpix_t>& cimg,
                        int /*alphaChannel*/) OVERRIDE FINAL
    {
        // PROCESSING.
        // This is the only place where the actual processing takes place
        // the noise vs. scale dependency formula is only valid for Gaussian noise
        if (params.type_i == eTypePoisson) {
            cimg /= params.sigma;
        }
#ifdef cimg_noise_internal
        unsigned int seed = cimg_hash(params.seed);
        if (!params.staticSeed) {
            float time_f = static_cast<float>(args.time);

            // set the seed based on the current time, and double it we get difference seeds on different fields
            seed = cimg_hash( *( (unsigned int*)&time_f ) ^ seed );
        }
        noise(cimg, params.sigma * std::sqrt(args.renderScale.x), params.type_i, seed, x1, y1, _legacy);
#else
        cimg.noise(params.sigma * std::sqrt(args.renderScale.x), params.type_i);
#endif
        if (params.type_i == eTypePoisson) {
            cimg *= params.sigma;
        }
    }

    virtual bool isIdentity(const IsIdentityArguments & /*args*/,
                            const CImgNoiseParams& params) OVERRIDE FINAL
    {
        return (params.sigma == 0.);
    };

    /* Override the clip preferences, we need to say we are setting the frame varying flag */
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL
    {
        CImgFilterPluginHelperBase::getClipPreferences(clipPreferences); // components (#251)
        bool staticSeed = _staticSeed->getValue();
        if (!staticSeed) {
            clipPreferences.setOutputFrameVarying(true);
            clipPreferences.setOutputHasContinuousSamples(true);
        }
    }

private:

    // params
    DoubleParam *_sigma;
    ChoiceParam *_type;
    IntParam* _seed;
    BooleanParam* _staticSeed;
    bool _legacy; // reproduce the noise of versions < 3
};


mDeclarePluginFactoryVersioned(CImgNoisePluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgNoisePluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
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
CImgNoisePluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                          ContextEnum context)
{
    // create the clips and params
    PageParamDescriptor *page = CImgNoisePlugin::describeInContextBegin(desc, context,
                                                                        kSupportsRGBA,
                                                                        kSupportsRGB,
                                                                        kSupportsXY,
                                                                        kSupportsAlpha,
                                                                        kSupportsTiles,
                                                                        /*processRGB=*/ true,
                                                                        /*processAlpha*/ false,
                                                                        /*processIsSecret=*/ false);

    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSigma);
        param->setLabel(kParamSigmaLabel);
        param->setHint(kParamSigmaHint);
        param->setRange(0., 10.);
        param->setDisplayRange(0., 1.);
        param->setIncrement(0.005);
        param->setDefault(kParamSigmaDefault);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamType);
        param->setLabel(kParamTypeLabel);
        param->setHint(kParamTypeHint);
        assert(param->getNOptions() == eTypeGaussian && param->getNOptions() == 0);
        param->appendOption(kParamTypeOptionGaussian);
        assert(param->getNOptions() == eTypeUniform && param->getNOptions() == 1);
        param->appendOption(kParamTypeOptionUniform);
        assert(param->getNOptions() == eTypeSaltPepper && param->getNOptions() == 2);
        if (majorVersion < 3) {
            // version 2 used the min and max of each tile (kept so old projects render the same)
            param->appendOption(kParamTypeOptionSaltPepperLegacy);
        } else {
            param->appendOption(kParamTypeOptionSaltPepper);
        }
        assert(param->getNOptions() == eTypePoisson && param->getNOptions() == 3);
        param->appendOption(kParamTypeOptionPoisson);
        assert(param->getNOptions() == eTypeRice && param->getNOptions() == 4);
        param->appendOption(kParamTypeOptionRice);
        param->setDefault( (int)kParamTypeDefault );
        if (page) {
            page->addChild(*param);
        }
    }

    // seed
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamSeed);
        param->setLabel(kParamSeedLabel);
        param->setHint(kParamSeedHint);
        param->setDefault(2000);
        param->setAnimates(true); // can animate
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamStaticSeed);
        param->setLabel(kParamStaticSeedLabel);
        param->setHint(kParamStaticSeedHint);
        param->setDefault(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    CImgNoisePlugin::describeInContextEnd(desc, context, page, /*hasUnpremult=*/ true, /*hasMask=*/ true,
                                          ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
}

template<unsigned int majorVersion>
ImageEffect*
CImgNoisePluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                       ContextEnum /*context*/)
{
    return new CImgNoisePlugin(handle, majorVersion);
}

// version 2 is kept for backward compatibility
static CImgNoisePluginFactory<2> p2(kPluginIdentifier, 1);
static CImgNoisePluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p2)
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
