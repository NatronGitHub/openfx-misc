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
 * OFX HueCorrect and HueKeyer plugins
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>

#ifdef __APPLE__
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION // Yes, we are still doing OpenGL 2.1
#endif
#include <OpenGL/gl.h>
#else
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <GL/gl.h>
#endif

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsLut.h"
#include "ofxsMacros.h"
#include "ofxsNonFinite.h" // sampleToFloat

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

// whether the host supports periodic parametric params (set in describeInContext)
static bool gParametricPeriodic = false;

#define kPluginName "HueCorrectOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Apply hue-dependent color adjustments using lookup curves.\n" \
    "Hue and saturation are computed from the the source RGB values. Depending on the hue value, the various adjustment values are computed, and then applied:\n" \
    "hue: hue shift.\n" \
    "sat: saturation gain. This modification is applied last.\n" \
    "lum: luminance gain\n" \
    "red: red gain\n" \
    "green: green gain\n" \
    "blue: blue gain\n" \
    "r_sup: red suppression. If r > min(g,b),  r = min(g,b) + r_sup * (r-min(g,b))\n" \
    "g_sup: green suppression\n" \
    "b_sup: blue suppression\n" \
    "sat_thrsh: if source saturation is below this value, do not apply the lum, red, green, blue gains. Above this value, apply gain progressively.\n" \
    "\n" \
    "The 'Luminance Mix' parameter may be used to restore partially or fully the original luminance (luminance is computed using the 'Luminance Math' parameter)."

#define kPluginIdentifier "net.sf.openfx.HueCorrect"
// History:
// version 1.0 (deprecated, in HueCorrect1.cpp): initial version
// version 2.0: add Hue vs Hue support
// version 2.1: curve values above kCurveValueMax are replaced by 0, without detecting non-finite values;
//              HueKeyer: a zero sat_thrsh no longer divides by zero;
//              HueCorrect: NaN/inf-safe premultiply (SupportExt #73, #79);
//              HueCorrect, HueKeyer: the hue of a NaN pixel no longer converts NaN to int for the curve lookup (undefined behaviour) (#178)
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult (off by default)
//      divides and re-multiplies by 1 - alpha
// #271, in the current minor versions: R, G and B checkboxes (all checked by default) choose
//      the channels to process; the others are the source's
// #598, in the current minor versions: HueKeyer has an Invert checkbox (checked by default, the
//      previous output); unchecked, the output alpha is the key itself instead of 1 - key
// #687, in the current minor versions: HueKeyer has R, G and B checkboxes (Channels, all checked by
//      default): the key needs the three channels, and is 0 when one is unchecked; and an Output
//      choice (Alpha by default, the previous output), the channel that receives the key; the other
//      channels are the source's
// HueKeyer, in the current minor version: with Output Alpha, the output is declared unpremultiplied
//      (its colour is the source's, its alpha the new key), as Keyer's
// version 3.0 (HueCorrect; HueKeyer stays at 2.1): the (Un)premult rule of the reference host (SupportExt #414):
//      with (Un)premult on, the alpha is left unchanged, and the colour is multiplied back by the input alpha: black
//      where it is 0 or less, processed as it is where it is 1 or more
// in version 3.0 (not released yet, #557): the weight of the mask (after Invert Mask and Fringe) times Mix is
//      clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the effect
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 1 // the minor version of version 2
#define kVersionPremultReference 3 // the first major version with PremultRuleEnum::ePremultRuleReference
#define kPluginKeyerVersionMajor 2 // HueKeyer's version (it has no (Un)premult)
#define kPluginKeyerVersionMinor 1

// curve values above this (or infinite) are invalid, and replaced by 0
#define kCurveValueMax 1e6

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamHue "hue"
#define kParamHueLabel "Hue Curves"
#define kParamHueHint "Hue-dependent adjustment lookup curves:\n" \
    "hue: hue shift.\n" \
    "sat: saturation gain. This modification is applied last.\n" \
    "lum: luminance gain\n" \
    "red: red gain\n" \
    "green: green gain\n" \
    "blue: blue gain\n" \
    "r_sup: red suppression. If r > min(g,b),  r = min(g,b) + r_sup * (r-min(g,b))\n" \
    "g_sup: green suppression\n" \
    "b_sup: blue suppression\n" \
    "sat_thrsh: if source saturation is below this value, do not apply the lum, red, green, blue gains. Above this value, apply gain progressively."

#define kParamHueVsHue "huevshue"
#define kParamHueVsHueLabel "Hue Vs Hue Guide"
#define kParamHueVsHueHint "Display a curve background guide designed for hue vs. hue tuning."

#define kParamLuminanceMathHint "Formula used to compute luminance from RGB values (only used by 'Set Master')."

#define kParamClampBlack "clampBlack"
#define kParamClampBlackLabel "Clamp Black"
#define kParamClampBlackHint "All colors below 0 on output are set to 0."

#define kParamClampWhite "clampWhite"
#define kParamClampWhiteLabel "Clamp White"
#define kParamClampWhiteHint "All colors above 1 on output are set to 1."

#define kParamMixLuminanceEnable "mixLuminanceEnable"
#define kParamMixLuminanceEnableLabel "Mix Luminance"
#define kParamMixLuminanceEnableHint "Mix luminance"

#define kParamMixLuminance "mixLuminance"
#define kParamMixLuminanceLabel ""
#define kParamMixLuminanceHint "Mix luminance"

#define kCurveHue 0
#define kCurveSat 1
#define kCurveLum 2
#define kCurveRed 3
#define kCurveGreen 4
#define kCurveBlue 5
#define kCurveRSup 6
#define kCurveGSup 7
#define kCurveBSup 8
#define kCurveSatThrsh 9
#define kCurveNb 10


class HueCorrectProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
    LuminanceMathEnum _luminanceMath;
    double _luminanceMix;
    const bool _clampBlack;
    const bool _clampWhite;
    bool _premult;
    int _premultChannel;
    bool _premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
    PremultRuleEnum _premultRule; // the (un)premult rule (ofxsMaskMix.h)
    OfxsProcessChannels _process = {true, true, true, true}; // the channels to process
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)

public:
    HueCorrectProcessorBase(ImageEffect &instance,
                            bool clampBlack,
                            bool clampWhite)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _doMasking(false)
        , _luminanceMath(eLuminanceMathRec709)
        , _luminanceMix(0.)
        , _clampBlack(clampBlack)
        , _clampWhite(clampWhite)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
    {
    }

    void setSrcImg(const Image *v) {_srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }


    void setPremultInvert(bool v) { _premultInvert = v; }

    void setPremultRule(PremultRuleEnum v) { _premultRule = v; }

    void setMaskClamp(MaskClampEnum v) { _maskClamp = v; }

    void doMasking(bool v) {_doMasking = v; }

    // the channels to process (the others are the source's)
    void setProcessChannels(const OfxsProcessChannels& v) { _process = v; }

    void setValues(LuminanceMathEnum luminanceMath,
                   double luminanceMix,
                   bool premult,
                   int premultChannel,
                   double mix)
    {
        _luminanceMath = luminanceMath;
        _luminanceMix = luminanceMix;
        _premult = premult;
        _premultChannel = premultChannel;
        _mix = mix;
    }

protected:
    // clamp for integer types
    template<class PIX>
    float clamp(float value,
                int maxValue)
    {
        return (std::max)( 0.f, (std::min)( value, float(maxValue) ) );
    }

    // clamp for integer types
    template<class PIX>
    double clamp(double value,
                 int maxValue)
    {
        return (std::max)( 0., (std::min)( value, double(maxValue) ) );
    }
};


// floats don't clamp except if _clampBlack or _clampWhite
template<>
float
HueCorrectProcessorBase::clamp<float>(float value,
                                      int maxValue)
{
    assert(maxValue == 1.);
    unused(maxValue);
    if ( _clampBlack && (value < 0.) ) {
        value = 0.f;
    } else if ( _clampWhite && (value > 1.0) ) {
        value = 1.0f;
    }

    return value;
}

// template to do the processing.
// nbValues is the number of values in the LUT minus 1. For integer types, it should be the same as
// maxValue
template <class PIX, int nComponents, int maxValue, int nbValues>
class HueCorrectProcessor
    : public HueCorrectProcessorBase
{
public:
    // ctor
    HueCorrectProcessor(ImageEffect &instance,
                        const RenderArguments &args,
                        ParametricParam  *hueParam,
                        bool clampBlack,
                        bool clampWhite)
        : HueCorrectProcessorBase(instance, clampBlack, clampWhite)
        , _hueParam(hueParam)
    {
        // build the LUT
        assert(_hueParam);
        _time = args.time;
        for (int c = 0; c < kCurveNb; ++c) {
            _hue[c].resize(nbValues + 1);
            for (int position = 0; position <= nbValues; ++position) {
                // position to evaluate the param at
                double parametricPos = 6 * double(position) / nbValues;

                // evaluate the parametric param
                double value = _hueParam->getValue(c, _time, parametricPos);
                // a huge or infinite value (some hosts return inf or NaN with keys at both 0
                // and 6, NatronGitHub/Natron#1267) would give NaN pixels: use 0, as for negative
                // values (below). This domain check also works with -ffast-math. NaN is not
                // detected: in IEEE arithmetic, std::max(0., NaN) below gives 0, but a NaN curve
                // value from the host is not guaranteed to be caught in -ffast-math builds, where
                // std::max with NaN is undefined.
                if (value > kCurveValueMax) {
                    value = 0.;
                }

                // all the values (in HueCorrect) must be positive. We don't care if sat_thrsh goes above 1.
                value = (std::max)(0., value);
                // set that in the lut
                _hue[c][position] = value;
            }
            // the curves are periodic (hue 6 is hue 0) on hosts that support it: use the value at 0
            // for the end of the period, which some hosts evaluate wrongly when a curve has keys at
            // both 0 and 6 (NatronGitHub/Natron#1267). This doesn't rely on detecting non-finite
            // values, which -ffast-math builds can't do.
            if (gParametricPeriodic) {
                _hue[c][nbValues] = _hue[c][0];
            }
        }
    }

private:
    // and do some processing
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(nComponents == 3 || nComponents == 4);
        assert(_dstImg);
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert, _premultRule);
                // ofxsUnPremult outputs normalized data

                float r = unpPix[0];
                float g = unpPix[1];
                float b = unpPix[2];
                float l_in = 0.;
                if (_luminanceMix > 0.) {
                    l_in = luminance(r, g, b, _luminanceMath);
                }
                float h0, h, s, v;
                Color::rgb_to_hsv( r, g, b, &h0, &s, &v );
                h = h0 * 6 + 1;
                if (h > 6) {
                    h -= 6;
                }
                float hue = interpolate(kCurveHue, h);
                double sat = interpolate(kCurveSat, h);
                double lum = interpolate(kCurveLum, h);
                double red = interpolate(kCurveRed, h);
                double green = interpolate(kCurveGreen, h);
                double blue = interpolate(kCurveBlue, h);
                double r_sup = interpolate(kCurveRSup, h);
                double g_sup = interpolate(kCurveGSup, h);
                double b_sup = interpolate(kCurveBSup, h);
                float sat_thrsh = interpolate(kCurveSatThrsh, h);

                if (hue != 1.f) {
                    float h1 = h0 + (hue - 1.f) / 2;
                    h1 = h1 - std::floor(h1);
                    Color::hsv_to_rgb( h1, s, v, &r, &g, &b );
                }
                if (r_sup != 1.) {
                    // If r > min(g,b),  r = min(g,b) + r_sup * (r-min(g,b))
                    float m = (std::min)(g, b);
                    if (r > m) {
                        r = m + r_sup * (r - m);
                    }
                }
                if (g_sup != 1.) {
                    float m = (std::min)(r, b);
                    if (g > m) {
                        g = m + g_sup * (g - m);
                    }
                }
                if (b_sup != 1.) {
                    float m = (std::min)(r, g);
                    if (b > m) {
                        b = m + b_sup * (b - m);
                    }
                }
                if (s > sat_thrsh) {
                    // Get a smooth effect: identity at s=sat_thrsh, full if sat_thrsh = 0
                    r *= (float)((sat_thrsh * 1. + (s - sat_thrsh) * red * lum) / s); // red * lum
                    g *= (float)((sat_thrsh * 1. + (s - sat_thrsh) * green * lum) / s); // green * lum;
                    b *= (float)((sat_thrsh * 1. + (s - sat_thrsh) * blue * lum) / s); // blue * lum;
                } else if (sat_thrsh == 0.) {
                    // s <= 0 if all the components are negative (s is NaN for a NaN pixel)
                    r *= (float)(red * lum); // red * lum
                    g *= (float)(green * lum); // green * lum;
                    b *= (float)(blue * lum); // blue * lum;
                }
                if (sat != 1.) {
                    float l_sat = luminance(r, g, b, _luminanceMath);
                    r = (float)((1. - sat) * l_sat + sat * r);
                    g = (float)((1. - sat) * l_sat + sat * g);
                    b = (float)((1. - sat) * l_sat + sat * b);
                }
                if (_luminanceMix > 0.) {
                    float l_out = luminance(r, g, b, _luminanceMath);
                    if (l_out <= 0.) {
                        r = g = b = l_in;
                    } else {
                        float f = (float)(1 + _luminanceMix * (l_in / l_out - 1.));
                        r *= f;
                        g *= f;
                        b *= f;
                    }
                }

                tmpPix[0] = clamp<float>(r, 1.);
                tmpPix[1] = clamp<float>(g, 1.);
                tmpPix[2] = clamp<float>(b, 1.);
                tmpPix[3] = unpPix[3]; // alpha is left unchanged

                // ofxsPremultMaskMixPix expects normalized input
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        _maskClamp, MixClampEnum::eMixClamp, _premultRule);
                if ( !ofxsProcessChannelsAll(_process, nComponents) ) {
                    ofxsCopyBackUnprocessedChannels<PIX, nComponents>(srcPix, dstPix, _process);
                }
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // multiThreadProcessImages

    double interpolate(int c, // the curve number
                       double value)
    {
        if ( (value < 0.) || (6. < value) ) {
            // slow version
            double ret = _hueParam->getValue(c, _time, value);

            return ret;
        } else {
            double x = value / 6.;
            // a NaN input pixel gives a NaN hue, which fails both range tests above: convert to int only
            // inside the LUT range (converting NaN is undefined behaviour), with comparisons only
            const double xn = x * nbValues;
            int i = (xn > 0.) ? ( (xn < nbValues) ? (int)xn : nbValues ) : 0;
            double alpha = (std::max)( 0., (std::min)(x * nbValues - i, 1.) );
            double a = _hue[c][i];
            double b = (i  < nbValues) ? _hue[c][i + 1] : 0.f;

            return a * (1.f - alpha) + b * alpha;
        }
    }

private:
    std::vector<double> _hue[kCurveNb];
    ParametricParam*  _hueParam;
    double _time;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class HueCorrectPlugin
    : public ImageEffect
{
public:
    HueCorrectPlugin(OfxImageEffectHandle handle,
                     unsigned int majorVersion)
        : ImageEffect(handle)
        , _premultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) )
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) )
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _luminanceMath(NULL)
        , _premultChanged(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentAlpha ||
                             _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentAlpha ||
                               _srcClip->getPixelComponents() == ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );

        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _hue = fetchParametricParam(kParamHue);
        _luminanceMath = fetchChoiceParam(kParamLuminanceMath);
        _luminanceMixEnable = fetchBooleanParam(kParamMixLuminanceEnable);
        _luminanceMix = fetchDoubleParam(kParamMixLuminance);
        assert(_luminanceMath);
        _clampBlack = fetchBooleanParam(kParamClampBlack);
        _clampWhite = fetchBooleanParam(kParamClampWhite);
        assert(_clampBlack && _clampWhite);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = ( paramExists(kParamPremultInvert) ? fetchBooleanParam(kParamPremultInvert) : NULL );
        _process = ofxsProcessFetchParams(*this);
        assert(_premult && _premultChannel);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = ( paramExists(kParamMaskFringe) ? fetchBooleanParam(kParamMaskFringe) : NULL );
        assert(_mix && _maskInvert);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);
        _luminanceMix->setEnabled( _luminanceMixEnable->getValue() );
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

    template <int nComponents>
    void renderForComponents(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(HueCorrectProcessorBase &, const RenderArguments &args);

    virtual void changedParam(const InstanceChangedArgs &args,
                              const std::string &paramName) OVERRIDE FINAL
    {
        const double time = args.time;

        if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
            _premultChanged->setValue(true);
        }
        if ( (paramName == kParamMixLuminanceEnable) && (args.reason == eChangeUserEdit) ) {
            _luminanceMix->setEnabled( _luminanceMixEnable->getValueAtTime(time) );
        }
    } // changedParam

private:
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    ParametricParam  *_hue;
    ChoiceParam* _luminanceMath;
    BooleanParam* _luminanceMixEnable;
    DoubleParam* _luminanceMix;
    BooleanParam* _clampBlack;
    BooleanParam* _clampWhite;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert; // NULL if there is none (kParamPremultInvert is opt-in)
    OfxsProcessParams _process = {nullptr, nullptr, nullptr, nullptr}; // the channel selector
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    BooleanParam* _premultChanged; // set to true the first time the user connects src
};


void
HueCorrectPlugin::setupAndProcess(HueCorrectProcessorBase &processor,
                                  const RenderArguments &args)
{
    const double time = args.time;

    assert(_dstClip);
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth    = dst->getPixelDepth();
    PixelComponentEnum dstComponents  = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                    _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        bool maskInvert;
        _maskInvert->getValueAtTime(time, maskInvert);
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)) );
    }

    if ( src.get() && dst.get() ) {
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        BitDepthEnum dstBitDepth       = dst->getPixelDepth();
        PixelComponentEnum dstComponents  = dst->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setPremultInvert( (_premultInvert && _premultInvert->getValueAtTime(args.time)) );
    processor.setPremultRule(_premultRule);
    processor.setMaskClamp(_maskClamp);
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    LuminanceMathEnum luminanceMath = (LuminanceMathEnum)_luminanceMath->getValueAtTime(time);
    bool luminanceMixEnable = _luminanceMixEnable->getValueAtTime(time);
    double luminanceMix = luminanceMixEnable ? _luminanceMix->getValueAtTime(time) : 0;
    bool premult = _premult ? _premult->getValueAtTime(time) : false;
    int premultChannel = (premult && _premultChannel) ? _premultChannel->getValueAtTime(time) : 3;
    double mix = _mix->getValueAtTime(time);
    processor.setValues(luminanceMath, luminanceMix, premult, premultChannel, mix);
    processor.setProcessChannels( _process.atTime(args.time) );
    processor.process();
} // HueCorrectPlugin::setupAndProcess

// the internal render function
template <int nComponents>
void
HueCorrectPlugin::renderForComponents(const RenderArguments &args,
                                      BitDepthEnum dstBitDepth)
{
    const double time = args.time;
    bool clampBlack = _clampBlack->getValueAtTime(time);
    bool clampWhite = _clampWhite->getValueAtTime(time);

    switch (dstBitDepth) {
    case eBitDepthUByte: {
        HueCorrectProcessor<unsigned char, nComponents, 255, 255> fred(*this, args, _hue, clampBlack, clampWhite);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        HueCorrectProcessor<unsigned short, nComponents, 65535, 65535> fred(*this, args, _hue, clampBlack, clampWhite);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        HueCorrectProcessor<float, nComponents, 1, 1023> fred(*this, args, _hue, clampBlack, clampWhite);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
HueCorrectPlugin::render(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    if (dstComponents == ePixelComponentRGBA) {
        renderForComponents<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentRGB) {
        renderForComponents<3>(args, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
        //} else if (dstComponents == ePixelComponentXY) {
        //    renderForComponents<2>(args, dstBitDepth);
#endif
        //} else {
        //    assert(dstComponents == ePixelComponentAlpha);
        //    renderForComponents<1>(args, dstBitDepth);
    } else {
        throwSuiteStatusException(kOfxStatErrFormat);
    }
}

bool
HueCorrectPlugin::isIdentity(const IsIdentityArguments &args,
                             Clip * &identityClip,
                             double & /*identityTime*/
                             , int& /*view*/, std::string& /*plane*/)
{
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

void
HueCorrectPlugin::changedClip(const InstanceChangedArgs &args,
                              const std::string &clipName)
{
    ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
}

class HueCorrectInteract
    : public ParamInteract
{
public:
    HueCorrectInteract(OfxInteractHandle handle,
                       ImageEffect* effect,
                       const std::string& paramName)
        : ParamInteract(handle, effect)
        , _hueParam(NULL)
        , _hueVsHue(NULL)
        , _xMin(0.)
        , _xMax(0.)
        , _yMin(0.)
        , _yMax(0.)
    {
        _hueParam = effect->fetchParametricParam(paramName);
        if (effect->paramExists(kParamHueVsHue)) {
            _hueVsHue = effect->fetchBooleanParam(kParamHueVsHue);
            addParamToSlaveTo(_hueVsHue);
        }
        setColourPicking(true);
        _hueParam->getRange(_xMin, _xMax);
        _hueParam->getDimensionDisplayRange(0, _yMin, _yMax);
        if ( (_yMin == 0.) && (_yMax == 0.) ) {
            _yMax = 2.; // default for hosts that don't support displayrange
        }
    }

    virtual bool draw(const DrawArgs &args) OVERRIDE FINAL
    {
        if ( _hueVsHue && _hueVsHue->getValue() ) {
            // let us draw one slice every 8 pixels
            const int sliceWidth = 8;
            const float s = 1.;
            const float v = 0.3;
            int nbValues = args.pixelScale.x > 0 ? std::ceil( (_xMax - _xMin) / (sliceWidth * args.pixelScale.x) ) : 1;

            glBegin (GL_TRIANGLE_STRIP);

            for (int position = -nbValues; position <= 2 * nbValues; ++position) {
                // position to evaluate the param at
                double parametricPos = _xMin + (_xMax - _xMin) * double(position) / nbValues;

                // red is at parametricPos = 1
                float h = (parametricPos - 1) / 6;
                float r, g, b;
                Color::hsv_to_rgb( h, s, v, &r, &g, &b, true ); // the overlay strip extends beyond one hue period
                glColor3f(r, g, b);
                glVertex2f(parametricPos+9, _yMin-(_yMax-_yMin));
                glVertex2f(parametricPos-9, _yMax+(_yMax-_yMin));
            }

            glEnd();

            if (args.hasPickerColour) {
                glLineWidth(1.5);
                glBegin(GL_LINES);
                {
                    float h, s, v;
                    Color::rgb_to_hsv( args.pickerColour.r, args.pickerColour.g, args.pickerColour.b, &h, &s, &v );
                    const OfxRGBColourD yellow   = {1, 1, 0};
                    glColor3f(yellow.r, yellow.g, yellow.b);
                    // map [0,1] to [0,6]
                    h = _xMin + h * (_xMax - _xMin) + 1;
                    if (h > 6) {
                        h -= 6;
                    }
                    glVertex2f(h-6+3, _yMin);
                    glVertex2f(h-6-3, _yMax);
                    glVertex2f(h+3, _yMin);
                    glVertex2f(h-3, _yMax);
                    glVertex2f(h+6+3, _yMin);
                    glVertex2f(h+6-3, _yMax);
                }
                glEnd();
            }
            return true;
        }
        //const double time = args.time;

        // let us draw one slice every 8 pixels
        const int sliceWidth = 8;
        const float s = 1.;
        const float v = 0.3;
        int nbValues = args.pixelScale.x > 0 ? std::ceil( (_xMax - _xMin) / (sliceWidth * args.pixelScale.x) ) : 1;

        glBegin (GL_TRIANGLE_STRIP);

        for (int position = 0; position <= nbValues; ++position) {
            // position to evaluate the param at
            double parametricPos = _xMin + (_xMax - _xMin) * double(position) / nbValues;

            // red is at parametricPos = 1
            float h = (parametricPos - 1) / 6;
            float r, g, b;
            Color::hsv_to_rgb( h, s, v, &r, &g, &b, true ); // the overlay strip extends beyond one hue period
            glColor3f(r, g, b);
            glVertex2f(parametricPos, _yMin);
            glVertex2f(parametricPos, _yMax);
        }

        glEnd();

        if (args.hasPickerColour) {
            glLineWidth(1.5);
            glBegin(GL_LINES);
            {
                float h, s, v;
                Color::rgb_to_hsv( args.pickerColour.r, args.pickerColour.g, args.pickerColour.b, &h, &s, &v );
                const OfxRGBColourD yellow   = {1, 1, 0};
                const OfxRGBColourD grey  = {2. / 3., 2. / 3., 2. / 3.};
                glColor3f(yellow.r, yellow.g, yellow.b);
                // map [0,1] to [0,6]
                h = _xMin + h * (_xMax - _xMin) + 1;
                if (h > 6) {
                    h -= 6;
                }
                glVertex2f(h, _yMin);
                glVertex2f(h, _yMax);
                glColor3f(grey.r, grey.g, grey.b);
                glVertex2f(_xMin, s);
                glVertex2f(_xMax, s);
            }
            glEnd();
        }

        return true;
    } // draw

    virtual ~HueCorrectInteract() {}

protected:
    ParametricParam* _hueParam;
    BooleanParam* _hueVsHue;
    double _xMin, _xMax;
    double _yMin, _yMax;
};

// We are lucky, there's only one hue param, so we need only one interact
// descriptor. If there were several, be would have to use a template parameter,
// as in propTester.cpp
class HueCorrectInteractDescriptor
    : public DefaultParamInteractDescriptor<HueCorrectInteractDescriptor, HueCorrectInteract>
{
public:
    virtual void describe() OVERRIDE FINAL
    {
        setColourPicking(true);
    }
};

mDeclarePluginFactoryVersioned(HueCorrectPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
HueCorrectPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription kParamPremultAutoDescription);
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextPaint);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    // returning an error here crashes Nuke
    //if (!getImageEffectHostDescription()->supportsParametricParameter) {
    //  throwHostMissingSuiteException(kOfxParametricParameterSuite);
    //}
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

template<unsigned int majorVersion>
void
HueCorrectPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                        ContextEnum context)
{
    // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
    const bool supportsParametricParameter = getImageEffectHostDescription()->supportsParametricParameter;

    if (!supportsParametricParameter) {
        throwHostMissingSuiteException(kOfxParametricParameterSuite);
    }

    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    assert(srcClip);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    //srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    assert(dstClip);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    //dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the channels to process (the others are the source's)
    ofxsProcessDescribeParams(desc, page, /*alpha=*/ false); // alpha is left unchanged

    // define it
    {
        ParametricParamDescriptor* param = desc.defineParametricParam(kParamHue);
        assert(param);
        param->setPeriodic(true);
        param->setLabel(kParamHueLabel);
        param->setHint(kParamHueHint);
        {
            HueCorrectInteractDescriptor* interact = new HueCorrectInteractDescriptor;
            param->setInteractDescriptor(interact);
        }

        param->setDimension(kCurveNb);

        // label our dimensions are r/g/b
        param->setDimensionLabel("sat", kCurveSat);
        param->setDimensionLabel("lum", kCurveLum);
        param->setDimensionLabel("red", kCurveRed);
        param->setDimensionLabel("green", kCurveGreen);
        param->setDimensionLabel("blue", kCurveBlue);
        param->setDimensionLabel("r_sup", kCurveRSup);
        param->setDimensionLabel("g_sup", kCurveGSup);
        param->setDimensionLabel("b_sup", kCurveBSup);
        param->setDimensionLabel("sat_thrsh", kCurveSatThrsh);
        param->setDimensionLabel("hue", kCurveHue);

        // set the UI colour for each dimension
        //const OfxRGBColourD master  = {0.9, 0.9, 0.9};
        // the following are magic colors, they all have the same Rec709 luminance
        const OfxRGBColourD red   = {1, (0.7152-0.2126)/(0.7152+0.0722),(0.7152-0.2126)/(0.7152+0.0722)};      //set red color to red curve
        const OfxRGBColourD green = {0., 1, 0.};        //set green color to green curve
        const OfxRGBColourD blue  = {(0.7152-0.0722)/(0.7152+0.2126),(0.7152-0.0722)/(0.7152+0.2126), 1};      //set blue color to blue curve
        const OfxRGBColourD alpha  = {0.7152,0.7152,0.7152};
        // const OfxRGBColourD yellow  = {0.7152/(0.7152+0.2126),0.7152/(0.7152+0.2126),0};
        // Lower luminance version:
        /*
        const OfxRGBColourD red   = {0.711519527404004, 0.164533420851110, 0.164533420851110};      //set red color to red curve
        const OfxRGBColourD green = {0., 0.546986106552894, 0.};        //set green color to green curve
        const OfxRGBColourD blue  = {0.288480472595996, 0.288480472595996, 0.835466579148890};      //set blue color to blue curve
        const OfxRGBColourD alpha  = {0.398979, 0.398979, 0.398979};
         */
        param->setUIColour( kCurveSat, alpha );
        param->setUIColour( kCurveLum, alpha );
        param->setUIColour( kCurveRed, red );
        param->setUIColour( kCurveGreen, green );
        param->setUIColour( kCurveBlue, blue );
        param->setUIColour( kCurveRSup, red );
        param->setUIColour( kCurveGSup, green );
        param->setUIColour( kCurveBSup, blue );
        param->setUIColour( kCurveSatThrsh, alpha );
        param->setUIColour( kCurveHue, alpha );

        // set the min/max parametric range to 0..6
        param->setRange(0.0, 6.0);


        gParametricPeriodic = param->supportsPeriodic();
        int plast = param->supportsPeriodic() ? 5 : 6;
        // set a default curve
        for (int c = 0; c < kCurveNb; ++c) {
            // minimum/maximum: are these supported by OpenFX?
            param->setDimensionRange(c == kCurveHue ? -DBL_MAX : 0., c == kCurveSatThrsh ? 1. : DBL_MAX, c);
            param->setDimensionDisplayRange(0., 2., c);
            for (int p = 0; p <= plast; ++p) {
                // add a control point at p
                param->addControlPoint(c, // curve to set
                                       0.0,   // time, ignored in this case, as we are not adding a key
                                       p,   // parametric position, zero
                                       (c == kCurveSatThrsh) ? 0. : 1.,   // value to be
                                       false);   // don't add a key
            }
        }

        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamHueVsHue);
        param->setLabel(kParamHueVsHueLabel);
        param->setHint(kParamHueVsHueHint);
        param->setDefault(false);
        param->setEvaluateOnChange(false);
        param->setIsPersistent(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamLuminanceMath);
        param->setLabel(kParamLuminanceMathLabel);
        param->setHint(kParamLuminanceMathHint);
        param->setEvaluateOnChange(false); // WARNING: RENDER IS NOT AFFECTED BY THIS OPTION IN THIS PLUGIN
        assert(param->getNOptions() == eLuminanceMathRec709);
        param->appendOption(kParamLuminanceMathOptionRec709);
        assert(param->getNOptions() == eLuminanceMathRec2020);
        param->appendOption(kParamLuminanceMathOptionRec2020);
        assert(param->getNOptions() == eLuminanceMathACESAP0);
        param->appendOption(kParamLuminanceMathOptionACESAP0);
        assert(param->getNOptions() == eLuminanceMathACESAP1);
        param->appendOption(kParamLuminanceMathOptionACESAP1);
        assert(param->getNOptions() == eLuminanceMathCcir601);
        param->appendOption(kParamLuminanceMathOptionCcir601);
        assert(param->getNOptions() == eLuminanceMathAverage);
        param->appendOption(kParamLuminanceMathOptionAverage);
        assert(param->getNOptions() == eLuminanceMathMaximum);
        param->appendOption(kParamLuminanceMathOptionMaximum);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampBlack);
        param->setLabel(kParamClampBlackLabel);
        param->setHint(kParamClampBlackHint);
        param->setDefault(false);
        param->setAnimates(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 0);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampWhite);
        param->setLabel(kParamClampWhiteLabel);
        param->setHint(kParamClampWhiteHint);
        param->setDefault(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamMixLuminanceEnable);
        param->setLabel(kParamMixLuminanceEnableLabel);
        param->setHint(kParamMixLuminanceEnableHint);
        param->setDefault(true);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamMixLuminance);
        param->setLabel(kParamMixLuminanceLabel);
        param->setHint(kParamMixLuminanceHint);
        param->setDefault(0.);
        param->setRange(0., 1.);
        param->setDisplayRange(0., 1.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams( desc, page, /*premultInvert=*/ true, ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
    ofxsMixDescribeParams(desc, page);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // HueCorrectPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
HueCorrectPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                     ContextEnum /*context*/)
{
    return new HueCorrectPlugin(handle, majorVersion);
}

static HueCorrectPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
// version 2: the former (un)premult rule (PremultRuleEnum::ePremultRuleLegacy)
static HueCorrectPluginFactory<2> p_v2(kPluginIdentifier, kPluginVersionMinorV2);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p_v2)


//////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////////
//
// HueKeyer
//
//////////////////////////////////////////////////////////////////////////////////

#define kPluginKeyerName "HueKeyerOFX"
#define kPluginKeyerGrouping "Keyer"
#define kPluginKeyerDescription \
    "Compute a key depending on hue value.\n" \
    "Hue and saturation are computed from the red, green and blue channels of the source: the key is 0 unless R, G and B are all checked. Depending on the hue value, the various adjustment values are computed, and then applied:\n" \
    "amount: the key for the given hue.\n" \
    "sat_thrsh: if source saturation is below this value, the key is gradually decreased.\n" \
    "The Output channel (alpha by default) receives 1 - key when Invert is checked (the default: amount=1 means alpha=0, which mattes a foreground from a bluescreen), and the key itself otherwise; the other channels are the source's, and None outputs the source. With Output Alpha, the output is unpremultiplied: its colour is the source's, and its alpha the key."

#define kPluginKeyerIdentifier "net.sf.openfx.HueKeyer"

#define kParamKeyerHue "hue"
#define kParamKeyerHueLabel "Hue Curves"
#define kParamKeyerHueHint "Hue-dependent key lookup curves:\n" \
    "amount: the key for the given hue (1 - key in the Output channel when Invert is checked)\n" \
    "sat_thrsh: if source saturation is below this value, the key is decreased progressively."

#define kParamKeyerOutput "output"
#define kParamKeyerOutputLabel "Output"
#define kParamKeyerOutputHint "The channel that receives the key (1 - key when Invert is checked). The other channels are the source's; with None, the output is the source."
#define kParamKeyerOutputOptionNone "None", "The output is the source.", "none"
#define kParamKeyerOutputOptionRed "Red", "The key goes to the red channel.", "red"
#define kParamKeyerOutputOptionGreen "Green", "The key goes to the green channel.", "green"
#define kParamKeyerOutputOptionBlue "Blue", "The key goes to the blue channel.", "blue"
#define kParamKeyerOutputOptionAlpha "Alpha", "The key goes to the alpha channel, and the output is unpremultiplied.", "alpha"
// the Output options, in that order: the channel index of each is the option minus 1 (none: -1)
enum class KeyerOutputEnum
{
    eKeyerOutputNone = 0,
    eKeyerOutputRed,
    eKeyerOutputGreen,
    eKeyerOutputBlue,
    eKeyerOutputAlpha,
};
#define kParamKeyerOutputDefault KeyerOutputEnum::eKeyerOutputAlpha

// the hints of the R, G and B checkboxes: here they choose the channels that the key reads
#define kParamKeyerProcessRHint "Red is one of the channels that the hue and saturation are computed from: the key is 0 unless R, G and B are all checked."
#define kParamKeyerProcessGHint "Green is one of the channels that the hue and saturation are computed from: the key is 0 unless R, G and B are all checked."
#define kParamKeyerProcessBHint "Blue is one of the channels that the hue and saturation are computed from: the key is 0 unless R, G and B are all checked."

#define kParamKeyerInvert "invert"
#define kParamKeyerInvertLabel "Invert"
#define kParamKeyerInvertHint "Output 1 - key (the default), so that the selected hues, such as those of a blue screen, become transparent. Unchecked, the output is the key itself."
#define kParamKeyerInvertDefault true

#define kCurveKeyerAmount 0
#define kCurveKeyerSatThrsh 1
#define kCurveKeyerNb 2


class HueKeyerProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg = nullptr;
    bool _keyed = true; // R, G and B are all checked (else the key is 0)
    int _output = 3; // the channel that receives the key (0 to 3), -1 for none
    bool _invert = kParamKeyerInvertDefault; // the output is 1 - key (else the key)

public:
    HueKeyerProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
    {
    }

    void setSrcImg(const Image *v) {_srcImg = v; }

    void setValues(bool keyed,
                   int output,
                   bool invert)
    {
        assert(-1 <= output && output < 4); // the processor is RGBA only
        _keyed = keyed;
        _output = output;
        _invert = invert;
    }
};

template<class PIX, int maxValue>
static PIX
floatToSample(float value)
{
    if (maxValue == 1) {
        return PIX(value);
    }
    if (value <= 0) {
        return 0;
    } else if (value >= 1.) {
        return maxValue;
    }

    return PIX(value * maxValue + 0.5f);
}

template<class PIX, int maxValue>
static PIX
floatToSample(double value)
{
    if (maxValue == 1) {
        return PIX(value);
    }
    if (value <= 0) {
        return 0;
    } else if (value >= 1.) {
        return maxValue;
    }

    return PIX(value * maxValue + 0.5);
}

template <class PIX, int nComponents, int maxValue, int nbValues>
class HueKeyerProcessor
    : public HueKeyerProcessorBase
{
private:
    std::vector<double> _hue[kCurveKeyerNb];
    ParametricParam*  _hueParam;
    double _time;

public:
    // ctor
    HueKeyerProcessor(ImageEffect &instance,
                      const RenderArguments &args,
                      ParametricParam  *hueParam)
        : HueKeyerProcessorBase(instance)
        , _hueParam(hueParam)
    {
        assert(nComponents == 4);
        // build the LUT
        assert(_hueParam);
        _time = args.time;
        for (int c = 0; c < kCurveKeyerNb; ++c) {
            _hue[c].resize(nbValues + 1);
            for (int position = 0; position <= nbValues; ++position) {
                // position to evaluate the param at
                double parametricPos = 6 * double(position) / nbValues;

                // evaluate the parametric param
                double value = _hueParam->getValue(c, _time, parametricPos);
                // a huge or infinite value (some hosts return inf or NaN with keys at both 0
                // and 6, NatronGitHub/Natron#1267) would give NaN pixels: use 0, as for negative
                // values (below). This domain check also works with -ffast-math. NaN is not
                // detected: in IEEE arithmetic, std::max(0., NaN) below gives 0, but a NaN curve
                // value from the host is not guaranteed to be caught in -ffast-math builds, where
                // std::max with NaN is undefined.
                if (value > kCurveValueMax) {
                    value = 0.;
                }

                // all the values (in HueKeyer) must be positive. We don't care if sat_thrsh goes above 1.
                value = (std::max)(0., value);
                // set that in the lut
                _hue[c][position] = value;
            }
            // the curves are periodic (hue 6 is hue 0) on hosts that support it: use the value at 0
            // for the end of the period, which some hosts evaluate wrongly when a curve has keys at
            // both 0 and 6 (NatronGitHub/Natron#1267). This doesn't rely on detecting non-finite
            // values, which -ffast-math builds can't do.
            if (gParametricPeriodic) {
                _hue[c][nbValues] = _hue[c][0];
            }
        }
    }

private:
    // and do some processing
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(nComponents == 4);
        assert(_dstImg);
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                if (!srcPix) {
                    // no source (transparent black): the key is 0
                    std::fill( dstPix, dstPix + nComponents, PIX() );
                    if (_output >= 0) {
                        dstPix[_output] = _invert ? maxValue : 0;
                    }
                } else {
                    std::copy(srcPix, srcPix + nComponents, dstPix);
                    float r = sampleToFloat<PIX, maxValue>(srcPix[0]);
                    float g = sampleToFloat<PIX, maxValue>(srcPix[1]);
                    float b = sampleToFloat<PIX, maxValue>(srcPix[2]);
                    float h, s, v;
                    Color::rgb_to_hsv( r, g, b, &h, &s, &v );
                    h = h * 6 + 1;
                    if (h > 6) {
                        h -= 6;
                    }
                    double amount = interpolate(kCurveKeyerAmount, h);
                    double sat_thrsh = interpolate(kCurveKeyerSatThrsh, h);
                    float a = 0.;
                    if (!_keyed) {
                        // the hue needs the red, green and blue channels
                        a = 0.;
                    } else if (s == 0) {
                        // saturation is 0, hue is undetermined
                        a = 0.;
                    } else if (s >= sat_thrsh) {
                        a = amount;
                    } else if (sat_thrsh <= 0.) {
                        // s < sat_thrsh <= 0 (s is negative if all the components are negative):
                        // the ramp below sat_thrsh is empty, and the division would give -inf
                        // or NaN. sat_thrsh is in the LUT, which holds non-negative values.
                        a = 0.;
                    } else {
                        a = amount * s / sat_thrsh;
                    }
                    if (_output >= 0) {
                        dstPix[_output] = floatToSample<PIX, maxValue>(_invert ? 1. - a : a);
                    }
                }
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    }

    double interpolate(int c, // the curve number
                       double value)
    {
        if ( (value < 0.) || (6. < value) ) {
            // slow version
            double ret = _hueParam->getValue(c, _time, value);

            return ret;
        } else {
            double x = value / 6.;
            // a NaN input pixel gives a NaN hue, which fails both range tests above: convert to int only
            // inside the LUT range (converting NaN is undefined behaviour), with comparisons only
            const double xn = x * nbValues;
            int i = (xn > 0.) ? ( (xn < nbValues) ? (int)xn : nbValues ) : 0;
            double alpha = (std::max)( 0., (std::min)(x * nbValues - i, 1.) );
            double a = _hue[c][i];
            double b = (i  < nbValues) ? _hue[c][i + 1] : 0.f;

            return a * (1.f - alpha) + b * alpha;
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class HueKeyerPlugin
    : public ImageEffect
{
public:
    HueKeyerPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _hue(NULL)
        , _output(NULL)
        , _invert(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentAlpha ||
                             _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentAlpha ||
                               _srcClip->getPixelComponents() == ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );

        _process = ofxsProcessFetchParams(*this);
        _hue = fetchParametricParam(kParamKeyerHue);
        _output = fetchChoiceParam(kParamKeyerOutput);
        _invert = fetchBooleanParam(kParamKeyerInvert);
        assert(_process.r && _process.g && _process.b && _hue && _output && _invert);
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    template <int nComponents>
    void renderForComponents(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(HueKeyerProcessorBase &, const RenderArguments &args);

private:
    Clip *_dstClip;
    Clip *_srcClip;
    OfxsProcessParams _process = {nullptr, nullptr, nullptr, nullptr}; // the channels that the key reads
    ParametricParam  *_hue;
    ChoiceParam *_output;
    BooleanParam *_invert;
};


void
HueKeyerPlugin::setupAndProcess(HueKeyerProcessorBase &processor,
                                const RenderArguments &args)
{
    const double time = args.time;

    assert(_dstClip);
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth    = dst->getPixelDepth();
    PixelComponentEnum dstComponents  = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                    _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    if ( src.get() && dst.get() ) {
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        BitDepthEnum dstBitDepth       = dst->getPixelDepth();
        PixelComponentEnum dstComponents  = dst->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    const KeyerOutputEnum output = static_cast<KeyerOutputEnum>( _output->getValueAtTime(time) );
    const OfxsProcessChannels process = _process.atTime(time);
    processor.setValues( process.r && process.g && process.b, static_cast<int>(output) - 1, _invert->getValueAtTime(time) );
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    processor.process();
} // HueKeyerPlugin::setupAndProcess

// the internal render function
template <int nComponents>
void
HueKeyerPlugin::renderForComponents(const RenderArguments &args,
                                    BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        HueKeyerProcessor<unsigned char, nComponents, 255, 255> fred(*this, args, _hue);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        HueKeyerProcessor<unsigned short, nComponents, 65535, 65535> fred(*this, args, _hue);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        HueKeyerProcessor<float, nComponents, 1, 1023> fred(*this, args, _hue);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
HueKeyerPlugin::render(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    if (dstComponents == ePixelComponentRGBA) {
        renderForComponents<4>(args, dstBitDepth);
    } else {
        throwSuiteStatusException(kOfxStatErrFormat);
    }
}

bool
HueKeyerPlugin::isIdentity(const IsIdentityArguments &args,
                           Clip * &identityClip,
                           double & /*identityTime*/
                           , int& /*view*/, std::string& /*plane*/)
{
    // Output None: the source
    if ( _srcClip && _srcClip->isConnected() &&
         ( static_cast<KeyerOutputEnum>( _output->getValueAtTime(args.time) ) == KeyerOutputEnum::eKeyerOutputNone ) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

// With Output Alpha, the alpha is the key and the colour the source's: the output is
// unpremultiplied, as Keyer's. The other outputs keep the source's premultiplication.
void
HueKeyerPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    if ( static_cast<KeyerOutputEnum>( _output->getValue() ) == KeyerOutputEnum::eKeyerOutputAlpha ) {
        clipPreferences.setOutputPremultiplication(eImageUnPreMultiplied);
    }
}

mDeclarePluginFactory(HueKeyerPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
HueKeyerPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginKeyerName);
    desc.setPluginGrouping(kPluginKeyerGrouping);
    desc.setPluginDescription(kPluginKeyerDescription);

    desc.addSupportedContext(eContextFilter);
    //desc.addSupportedContext(eContextPaint);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    // returning an error here crashes Nuke
    //if (!getImageEffectHostDescription()->supportsParametricParameter) {
    //  throwHostMissingSuiteException(kOfxParametricParameterSuite);
    //}
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
HueKeyerPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum /*context*/)
{
    // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
    const bool supportsParametricParameter = getImageEffectHostDescription()->supportsParametricParameter;

    if (!supportsParametricParameter) {
        throwHostMissingSuiteException(kOfxParametricParameterSuite);
    }

    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    assert(srcClip);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    //srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    //srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    assert(dstClip);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    //dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    //dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);


    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the channels that the key reads (the reference's Channels, before the curves); the alpha
    // channel is never read
    ofxsProcessDescribeParams(desc, page, ProcessAlphaEnum::eProcessAlphaNone);
    // their hints: here an unchecked channel gives no key, it is not left unprocessed
    {
        const char* const names[] = {kOfxsParamProcessR, kOfxsParamProcessG, kOfxsParamProcessB};
        const char* const hints[] = {kParamKeyerProcessRHint, kParamKeyerProcessGHint, kParamKeyerProcessBHint};
        for (int i = 0; i < 3; ++i) {
            if ( ParamDescriptor* param = desc.getParamDescriptor(names[i]) ) {
                param->setHint(hints[i]);
            }
        }
    }

    // define it
    {
        ParametricParamDescriptor* param = desc.defineParametricParam(kParamKeyerHue);
        assert(param);
        param->setPeriodic(true);
        param->setLabel(kParamKeyerHueLabel);
        param->setHint(kParamKeyerHueHint);
        {
            HueCorrectInteractDescriptor* interact = new HueCorrectInteractDescriptor;
            param->setInteractDescriptor(interact);
        }

        // define it as three dimensional
        param->setDimension(kCurveKeyerNb);

        // label our dimensions are r/g/b
        param->setDimensionLabel("amount", kCurveKeyerAmount);
        param->setDimensionLabel("sat_thrsh", kCurveKeyerSatThrsh);

        // set the UI colour for each dimension
        //const OfxRGBColourD master  = {0.9, 0.9, 0.9};
        // const OfxRGBColourD red   = {1, (0.7152-0.2126)/(0.7152+0.0722),(0.7152-0.2126)/(0.7152+0.0722)};      //set red color to red curve
        // const OfxRGBColourD green = {0., 1, 0.};        //set green color to green curve
        // const OfxRGBColourD blue  = {(0.7152-0.0722)/(0.7152+0.2126),(0.7152-0.0722)/(0.7152+0.2126), 1};      //set blue color to blue curve
        const OfxRGBColourD alpha  = {0.7152,0.7152,0.7152};
        const OfxRGBColourD yellow  = {0.7152/(0.7152+0.2126),0.7152/(0.7152+0.2126),0};
        // Lower luminance version:
        /*
        const OfxRGBColourD red   = {0.711519527404004, 0.164533420851110, 0.164533420851110};      //set red color to red curve
        const OfxRGBColourD green = {0., 0.546986106552894, 0.};        //set green color to green curve
        const OfxRGBColourD blue  = {0.288480472595996, 0.288480472595996, 0.835466579148890};      //set blue color to blue curve
        const OfxRGBColourD alpha  = {0.398979, 0.398979, 0.398979};
        const OfxRGBColourD yellow  = {0.711519527404004, 0.711519527404004, 0.164533420851110};
         */
        param->setUIColour( kCurveKeyerAmount, alpha );
        param->setUIColour( kCurveKeyerSatThrsh, yellow );

        // set the min/max parametric range to 0..6
        param->setRange(0.0, 6.0);
        // set the default Y range to 0..1 for all dimensions
        param->setDimensionDisplayRange(0., 1., kCurveKeyerAmount);
        param->setDimensionDisplayRange(0., 1., kCurveKeyerSatThrsh);


        gParametricPeriodic = param->supportsPeriodic();
        int plast = param->supportsPeriodic() ? 5 : 6;
        // set a default curve
        for (int c = 0; c < kCurveKeyerNb; ++c) {
            // minimum/maximum: are these supported by OpenFX?
            param->setDimensionRange(0., 1., c);
            param->setDimensionDisplayRange(0., 1., c);
            for (int p = 0; p <= plast; ++p) {
                // add a control point at p
                param->addControlPoint(c, // curve to set
                                       0.0,   // time, ignored in this case, as we are not adding a key
                                       p,   // parametric position, zero
                                       (c == kCurveKeyerSatThrsh) ? 0.1 : (double)(p == 3 || p == 4),   // value to be
                                       false);   // don't add a key
            }
        }

        if (page) {
            page->addChild(*param);
        }
    }

    // output, then invert, after the curves (the reference knob order)
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamKeyerOutput);
        param->setLabel(kParamKeyerOutputLabel);
        param->setHint(kParamKeyerOutputHint);
        assert(param->getNOptions() == (int)KeyerOutputEnum::eKeyerOutputNone);
        param->appendOption(kParamKeyerOutputOptionNone);
        assert(param->getNOptions() == (int)KeyerOutputEnum::eKeyerOutputRed);
        param->appendOption(kParamKeyerOutputOptionRed);
        assert(param->getNOptions() == (int)KeyerOutputEnum::eKeyerOutputGreen);
        param->appendOption(kParamKeyerOutputOptionGreen);
        assert(param->getNOptions() == (int)KeyerOutputEnum::eKeyerOutputBlue);
        param->appendOption(kParamKeyerOutputOptionBlue);
        assert(param->getNOptions() == (int)KeyerOutputEnum::eKeyerOutputAlpha);
        param->appendOption(kParamKeyerOutputOptionAlpha);
        param->setDefault( (int)kParamKeyerOutputDefault );
        param->setAnimates(false); // it sets the output premultiplication
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamKeyerInvert);
        param->setLabel(kParamKeyerInvertLabel);
        param->setHint(kParamKeyerInvertHint);
        param->setDefault(kParamKeyerInvertDefault);
        if (page) {
            page->addChild(*param);
        }
    }
} // HueKeyerPluginFactory::describeInContext

ImageEffect*
HueKeyerPluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new HueKeyerPlugin(handle);
}

static HueKeyerPluginFactory p1(kPluginKeyerIdentifier, kPluginKeyerVersionMajor, kPluginKeyerVersionMinor);
mRegisterPluginFactoryInstance(p1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
