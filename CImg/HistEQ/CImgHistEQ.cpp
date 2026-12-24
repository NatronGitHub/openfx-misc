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
 * OFX CImgHistEQ plugin.
 */

#include <memory>
#include <algorithm>
#include <array>
#include <climits> // INT_MAX
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#include <windows.h>
#endif

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsCopier.h"
#include "ofxsLut.h"

#include "CImgFilter.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "HistEQCImg"
#define kPluginGrouping      "Color"
#define kPluginDescriptionTitle \
    "Equalize histogram of brightness values.\n"
#define kPluginDescriptionHead kPluginDescriptionTitle \
    "Uses the 'equalize' function from the CImg library on the 'V' channel of the HSV decomposition of the image.\n"
#define kPluginDescriptionMode \
    "With Mode set to Fraction (the default), the brightness of each pixel becomes the fraction of the pixels at or " \
    "below its level (see the hint of Mode), and the hue and saturation are kept. With Mode set to Input Range, the " \
    "'equalize' function from the CImg library is applied to the 'V' channel of the HSV decomposition of the image.\n"
#define kPluginDescriptionChannels \
    "The HSV decomposition always uses the R, G and B channels, and only the processed channels are modified. " \
    "The alpha channel is equalized on its own only if no color channel is processed (e.g. on Alpha images).\n"
#define kPluginDescriptionTail \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."
#define kPluginDescription kPluginDescriptionTitle kPluginDescriptionMode kPluginDescriptionChannels kPluginDescriptionTail
#define kPluginDescriptionLegacy kPluginDescriptionHead kPluginDescriptionTail

#define kPluginIdentifier    "net.sf.cimg.CImgHistEQ"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1 (kept for backward compatibility): NaN/inf-safe premultiply (SupportExt #73, #79); the range of
//              the brightness is that of its finite values (a NaN or infinite one gave a NaN or infinite range),
//              and a pixel with a NaN or infinite R, G or B is left unchanged (its HSV round trip gave NaN)
// version 3.0: when only some of the R, G, B channels are processed, compute the HSV decomposition
//              from R, G and B anyway, and only write the processed channels (version 2 used the
//              processed channels as if they were R, G, B);
//              NaN/inf-safe premultiply (SupportExt #73, #79);
//              Mode: Fraction (the default) makes the brightness the fraction of the pixels at or below its
//              level, counting only the pixels where the mask is above 0; Input Range is the equalization of
//              version 2, over the range of the finite brightness values (as 2.1)
// versions 2.1 and 3.0: with Premult, an infinite unpremultiplied value stays infinite, and is left out of the
//              range, instead of becoming FLT_MAX, which squashed every other pixel into the first level (issue #601)
// #271, in the current minor versions: a Fringe checkbox on the mask of the plug-ins with a Mask input
//      (off by default) applies the effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult, where there is one
//      (off by default), divides and re-multiplies by 1 - alpha
// in the current minor versions: the host may not render parts of a frame in parallel (the result depends
//      on the whole image)
// in the current minor versions: NbLevels has no hard range, as the reference's knob (below 1, Input Range
//      keeps the image, as a 0 saved by 2.5.0 did, and Fraction uses one level); a uniform image is left
//      unchanged without calling CImg's equalize() (which computed 0 / 0 there: same output)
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
#define kParamNbLevelsHint "Number of histogram levels used for the equalization (below 1: Input Range leaves the image unchanged, Fraction uses one level)."
#define kParamNbLevelsDefault 4096

#define kParamMode "mode"
#define kParamModeLabel "Mode"
#define kParamModeHint \
    "How the brightness (the largest of R, G and B) is equalized (Fraction by default). The Mask input and Mix " \
    "then blend the result with the input, in both modes."
#define kParamModeOptionInputRange "Input Range", \
    "The histogram covers the brightness range of the image, from its minimum to its maximum, and the equalized " \
    "brightness spans that same range. The histogram counts every pixel, whatever the mask. Pixels with a NaN or " \
    "infinite R, G or B are left unchanged.", "inputRange"
#define kParamModeOptionFraction "Fraction", \
    "The brightness of a pixel becomes the fraction of the counted pixels whose brightness is at or below its " \
    "level, between 0 (excluded) and 1: the brightest level gives 1, and a uniform image gives 1. The levels cover " \
    "the brightness range of the counted pixels, extended to include 0, and a pixel goes to the nearest level. " \
    "Only the pixels where the mask is above 0 are counted (all of them without a mask; Fringe does not change " \
    "which pixels are counted), the others are left unchanged. A pixel whose brightness is 0 or less is shifted " \
    "(the same amount is added to R, G and B) instead of scaled. Pixels with a NaN or infinite R, G or B are left " \
    "out and unchanged.", "fraction"
enum ModeEnum
{
    eModeInputRange = 0,
    eModeFraction,
};
#define kParamModeDefault eModeFraction


/// HistEQ plugin
struct CImgHistEQParams
{
    int nb_levels;
    ModeEnum mode;
    bool processR, processG, processB, processA;
};

class CImgHistEQPlugin
    : public CImgFilterPluginHelper<CImgHistEQParams, false>
{
public:

    CImgHistEQPlugin(OfxImageEffectHandle handle,
                     int majorVersion)
        // version >= 3 gets all the channels in render() (no component remapping), in order to
        // compute the HSV decomposition from R, G and B even if some of them are not processed
        // the mask selects the pixels counted in the histogram (Mode Fraction, version >= 3)
        : CImgFilterPluginHelper<CImgHistEQParams, false>(handle, /*usesMask=*/ majorVersion >= 3, /*supportsComponentRemapping=*/ (majorVersion < 3) && kSupportsComponentRemapping, kSupportsTiles, kSupportsMultiResolution, kSupportsRenderScale, /*defaultUnpremult=*/ true)
        , _mode(nullptr)
        , _legacyChannels(majorVersion < 3)
    {
        setMaskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) );
        setPremultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
        _nb_levels  = fetchIntParam(kParamNbLevels);
        assert(_nb_levels);
        if (majorVersion >= 3) {
            _mode = fetchChoiceParam(kParamMode);
            assert(_mode);
        }
    }

    virtual void getValuesAtTime(double time,
                                 CImgHistEQParams& params) OVERRIDE FINAL
    {
        _nb_levels->getValueAtTime(time, params.nb_levels);
        params.mode = _mode ? static_cast<ModeEnum>( _mode->getValueAtTime(time) ) : eModeInputRange;
        params.processR = params.processG = params.processB = params.processA = true;
        if (_processR) {
            _processR->getValueAtTime(time, params.processR);
            _processG->getValueAtTime(time, params.processG);
            _processB->getValueAtTime(time, params.processB);
            _processA->getValueAtTime(time, params.processA);
        }
    }

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    // only called if mix != 0.
    virtual void getRoI(const OfxRectI& rect,
                        const OfxPointD& /*renderScale*/,
                        const CImgHistEQParams& /*params*/,
                        OfxRectI* roi) OVERRIDE FINAL
    {
        // does not support tiles: the whole image is processed anyway
        *roi = rect;
    }

    virtual void render(const RenderArguments & /*args*/,
                        const CImgHistEQParams& params,
                        int /*x1*/,
                        int /*y1*/,
                        cimg_library::CImg<cimgpix_t>& mask,
                        cimg_library::CImg<cimgpix_t>& cimg,
                        int /*alphaChannel*/) OVERRIDE FINAL
    {
        // PROCESSING.
        // This is the only place where the actual processing takes place
        if (!_legacyChannels) {
            renderAllChannels(params, mask, cimg);

            return;
        }
        // legacy (version < 3): cimg only holds the processed channels, which are used as if
        // they were R, G, B (kept so old projects render the same)
        if (cimg.spectrum() < 3) {
            assert(cimg.spectrum() == 1); // Alpha image
            equalizeInputRange(params.nb_levels, cimg);
        } else {
            // a pixel with a NaN or infinite R, G or B is left unchanged (its HSV is NaN): kept here, and
            // restored after the conversion back to RGB
            struct KeptPixel
            {
                int x, y;
                cimgpix_t rgb[3];
            };
            std::vector<KeptPixel> kept;
            cimg_forXY(cimg, x, y) {
                if ( !isFiniteRGB(cimg, x, y) ) {
                    kept.push_back( { x, y, { cimg(x, y, 0, 0), cimg(x, y, 0, 1), cimg(x, y, 0, 2) } } );
                }
            }
            cimg_pragma_openmp(parallel for if (cimg.size()>=1048576))
            cimg_forXY(cimg, x, y) {
                float h, s, v;
                Color::rgb_to_hsv(cimg(x, y, 0, 0), cimg(x, y, 0, 1), cimg(x, y, 0, 2), &h, &s, &v);

                cimg(x, y, 0, 0) = h;
                cimg(x, y, 0, 1) = s;
                cimg(x, y, 0, 2) = v;
            }
            cimg_library::CImg<cimgpix_t> vchannel = cimg.get_shared_channel(2);
            equalizeInputRange(params.nb_levels, vchannel);
            cimg_forXY(cimg, x, y) {
                float r, g, b;
                Color::hsv_to_rgb(cimg(x, y, 0, 0), cimg(x, y, 0, 1), cimg(x, y, 0, 2), &r, &g, &b);

                cimg(x, y, 0, 0) = r;
                cimg(x, y, 0, 1) = g;
                cimg(x, y, 0, 2) = b;
            }
            for (const KeptPixel& p : kept) {
                for (int c = 0; c < 3; ++c) {
                    cimg(p.x, p.y, 0, c) = p.rgb[c];
                }
            }
        }
    }

    // whether R, G and B (the first three channels) of pixel (x, y) are finite
    static bool isFiniteRGB(const cimg_library::CImg<cimgpix_t>& img,
                            int x,
                            int y)
    {
        return std::isfinite( img(x, y, 0, 0) ) && std::isfinite( img(x, y, 0, 1) ) && std::isfinite( img(x, y, 0, 2) );
    }

    // CImg's equalize over [vmin, vmax] of the finite values (Mode Input Range): NaN and infinite values are not
    // counted, and equalize() leaves them unchanged. A uniform image is left unchanged (equalize() would map every
    // value to vmin: the same), and so is an image without finite values, and any image if nbLevels < 1 (a value
    // saved before NbLevels had a range: 0 left the image unchanged).
    static void equalizeInputRange(int nbLevels,
                                   cimg_library::CImg<cimgpix_t>& values)
    {
        // not CImg's min_max(), which starts from the first value (NaN gives a NaN range) and counts infinities
        float vmin = std::numeric_limits<float>::infinity();
        float vmax = -std::numeric_limits<float>::infinity();
        cimg_for(values, p, cimgpix_t) {
            if ( std::isfinite(*p) ) {
                vmin = (std::min)(vmin, *p);
                vmax = (std::max)(vmax, *p);
            }
        }
        if ( (nbLevels >= 1) && (vmin < vmax) ) {
            values.equalize(nbLevels, vmin, vmax);
        }
    }

    // Mode Fraction: a value is counted (and equalized) if it is finite and the mask is above 0 at its pixel
    static bool isCounted(const cimg_library::CImg<cimgpix_t>& mask,
                          int x,
                          int y,
                          double v)
    {
        return (mask(x, y) > 0) && std::isfinite(v);
    }

    // Mode Fraction: each counted value becomes the fraction of the counted values at or below its level, in
    // (0, 1]. The counted values are the finite ones of the pixels (x, y) where mask(x, y) > 0 (mask: one
    // channel, the size of values); the others are left unchanged. The nbLevels levels cover
    // [min(0, vmin), max(0, vmax)] of the counted values, and a value goes to the nearest level (the top one if
    // that range is empty).
    static void equalizeFraction(int nbLevels,
                                 const cimg_library::CImg<cimgpix_t>& mask,
                                 cimg_library::CImg<cimgpix_t>& values)
    {
        assert(nbLevels >= 1);
        assert(mask.width() == values.width() && mask.height() == values.height() && mask.spectrum() == 1);
        double lo = 0.;
        double hi = 0.;
        cimg_forXYC(values, x, y, c) {
            const double v = values(x, y, 0, c);
            if ( isCounted(mask, x, y, v) ) {
                lo = (std::min)(lo, v);
                hi = (std::max)(hi, v);
            }
        }
        // 0 for an empty range (every value then goes to the top level) or a single level
        const double scale = (hi > lo) ? (nbLevels - 1) / (hi - lo) : 0.;
        std::vector<std::size_t> cumul(static_cast<std::size_t>(nbLevels), 0);
        std::size_t count = 0;
        cimg_forXYC(values, x, y, c) {
            const double v = values(x, y, 0, c);
            if ( isCounted(mask, x, y, v) ) {
                ++cumul[levelOf(v, lo, scale, nbLevels)];
                ++count;
            }
        }
        for (std::size_t i = 1; i < cumul.size(); ++i) {
            cumul[i] += cumul[i - 1];
        }
        cimg_forXYC(values, x, y, c) {
            const double v = values(x, y, 0, c);
            if ( isCounted(mask, x, y, v) ) {
                values(x, y, 0, c) = static_cast<cimgpix_t>( static_cast<double>(cumul[levelOf(v, lo, scale, nbLevels)]) / count );
            }
        }
    }

    // the nearest of the nbLevels levels lo + i / scale, or the top one if scale is 0
    static std::size_t levelOf(double v,
                               double lo,
                               double scale,
                               int nbLevels)
    {
        if (scale == 0.) {
            return static_cast<std::size_t>(nbLevels - 1);
        }
        const double level = std::floor( (v - lo) * scale + 0.5 );

        return static_cast<std::size_t>( (std::min)( (std::max)(level, 0.), static_cast<double>(nbLevels - 1) ) );
    }

    // version >= 3: cimg holds all the channels of the image (no component remapping)
    void renderAllChannels(const CImgHistEQParams& params,
                           const cimg_library::CImg<cimgpix_t>& mask,
                           cimg_library::CImg<cimgpix_t>& cimg)
    {
        const bool fraction = (params.mode == eModeFraction);
        const int nc = cimg.spectrum();
        const bool hasRGB = (nc >= 3);
        if ( hasRGB && (params.processR || params.processG || params.processB) ) {
            const std::array<bool, 3> process = { params.processR, params.processG, params.processB };
            if (fraction) {
                renderFraction((std::max)(1, params.nb_levels), process, mask, cimg);

                return;
            }
            // HSV decomposition from R, G and B, whichever of them are processed
            cimg_library::CImg<cimgpix_t> h(cimg.width(), cimg.height(), 1, 1);
            cimg_library::CImg<cimgpix_t> s(cimg.width(), cimg.height(), 1, 1);
            cimg_library::CImg<cimgpix_t> v(cimg.width(), cimg.height(), 1, 1);
            cimg_pragma_openmp(parallel for if (cimg.size()>=1048576))
            cimg_forXY(cimg, x, y) {
                Color::rgb_to_hsv(cimg(x, y, 0, 0), cimg(x, y, 0, 1), cimg(x, y, 0, 2), &h(x, y), &s(x, y), &v(x, y));
            }
            equalizeInputRange(params.nb_levels, v);
            cimg_forXY(cimg, x, y) {
                if ( !isFiniteRGB(cimg, x, y) ) {
                    continue; // left unchanged (its HSV is NaN), as in Mode Fraction
                }
                float rgb[3];
                Color::hsv_to_rgb(h(x, y), s(x, y), v(x, y), &rgb[0], &rgb[1], &rgb[2]);
                // only write the processed channels, the others keep the source values
                for (int c = 0; c < 3; ++c) {
                    if (process[c]) {
                        cimg(x, y, 0, c) = rgb[c];
                    }
                }
            }
            // the alpha channel (if any) is kept, as in version 2

            return;
        }
        // no color channel processed (Alpha or XY images, or RGBA with only alpha processed):
        // equalize the processed channels together, as in version 2
        std::vector<int> channels;
        if (nc == 1) {
            if (params.processA) {
                channels.push_back(0);
            }
        } else if (nc == 2) {
            // XY images have no B channel
            if (params.processR) {
                channels.push_back(0);
            }
            if (params.processG) {
                channels.push_back(1);
            }
        } else if ( (nc == 4) && params.processA ) {
            channels.push_back(3);
        }
        if ( channels.empty() ) {
            return;
        }
        cimg_library::CImg<cimgpix_t> sub(cimg.width(), cimg.height(), 1, (int)channels.size());
        for (int i = 0; i < (int)channels.size(); ++i) {
            cimg_forXY(cimg, x, y) {
                sub(x, y, 0, i) = cimg(x, y, 0, channels[i]);
            }
        }
        if (fraction) {
            equalizeFraction((std::max)(1, params.nb_levels), mask, sub);
        } else {
            equalizeInputRange(params.nb_levels, sub);
        }
        for (int i = 0; i < (int)channels.size(); ++i) {
            cimg_forXY(cimg, x, y) {
                cimg(x, y, 0, channels[i]) = sub(x, y, 0, i);
            }
        }
    }

    // Mode Fraction on R, G and B: the brightness V = max(R, G, B) becomes V' = its fraction (equalizeFraction),
    // the colour is scaled by V' / V (the hue and saturation are kept), or shifted by V' - V where V <= 0;
    // only the processed channels are written
    static void renderFraction(int nbLevels,
                               const std::array<bool, 3>& process,
                               const cimg_library::CImg<cimgpix_t>& mask,
                               cimg_library::CImg<cimgpix_t>& cimg)
    {
        cimg_library::CImg<cimgpix_t> v(cimg.width(), cimg.height(), 1, 1);
        cimg_forXY(cimg, x, y) {
            const float r = cimg(x, y, 0, 0), g = cimg(x, y, 0, 1), b = cimg(x, y, 0, 2);
            // NaN if a channel is not finite (left out by equalizeFraction)
            v(x, y) = ( std::isfinite(r) && std::isfinite(g) && std::isfinite(b) ) ? (std::max)((std::max)(r, g), b) : std::numeric_limits<cimgpix_t>::quiet_NaN();
        }
        const cimg_library::CImg<cimgpix_t> v0(v);
        equalizeFraction(nbLevels, mask, v);
        cimg_forXY(cimg, x, y) {
            const float vin = v0(x, y);
            if ( !isCounted(mask, x, y, vin) ) {
                continue;
            }
            const float vout = v(x, y);
            for (int c = 0; c < 3; ++c) {
                if (process[c]) {
                    cimg(x, y, 0, c) = (vin > 0) ? cimg(x, y, 0, c) * (vout / vin) : cimg(x, y, 0, c) + (vout - vin);
                }
            }
        }
    }

    //virtual bool isIdentity(const IsIdentityArguments &args, const CImgHistEQParams& params) OVERRIDE FINAL
    //{
    //    return false;
    //};

private:

    // params
    IntParam *_nb_levels;
    ChoiceParam *_mode; // version >= 3
    bool _legacyChannels; // version < 3: the processed channels were used as if they were R, G, B
};


mDeclarePluginFactoryVersioned(CImgHistEQPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgHistEQPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    // version 2 processed channels as if they were R, G, B (kept so old projects render the same)
    desc.setPluginDescription(majorVersion < 3 ? kPluginDescriptionLegacy : kPluginDescription);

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
CImgHistEQPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                           ContextEnum context)
{
    // create the clips and params
    PageParamDescriptor *page = CImgHistEQPlugin::describeInContextBegin(desc, context,
                                                                              kSupportsRGBA,
                                                                              kSupportsRGB,
                                                                              kSupportsXY,
                                                                              kSupportsAlpha,
                                                                              kSupportsTiles,
                                                                              /*processRGB=*/ true,
                                                                              /*processAlpha=*/ true,
                                                                              /*processIsSecret=*/ true);

    {
        IntParamDescriptor *param = desc.defineIntParam(kParamNbLevels);
        param->setLabel(kParamNbLevelsLabel);
        param->setHint(kParamNbLevelsHint);
        param->setDefault(kParamNbLevelsDefault);
        param->setRange(INT_MIN, INT_MAX); // below 1: Input Range keeps the image, Fraction uses 1 level
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= 3) {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamMode);
        param->setLabel(kParamModeLabel);
        param->setHint(kParamModeHint);
        assert(param->getNOptions() == eModeInputRange);
        param->appendOption(kParamModeOptionInputRange);
        assert(param->getNOptions() == eModeFraction);
        param->appendOption(kParamModeOptionFraction);
        param->setDefault( static_cast<int>(kParamModeDefault) );
        if (page) {
            page->addChild(*param);
        }
    }
    CImgHistEQPlugin::describeInContextEnd(desc, context, page, /*hasUnpremult=*/ true, /*hasMask=*/ true,
                                           ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
}

template<unsigned int majorVersion>
ImageEffect*
CImgHistEQPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                        ContextEnum /*context*/)
{
    return new CImgHistEQPlugin(handle, majorVersion);
}

// version 2 is kept for backward compatibility
static CImgHistEQPluginFactory<2> p2(kPluginIdentifier, 1);
static CImgHistEQPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p2)
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
