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
 * OFX ColorLookup plugin
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>
#include <memory>
#include <array>
#include <mutex>

#if !( defined(_WIN32) || defined(__WIN32__) || defined(WIN32) )
#define GL_GLEXT_PROTOTYPES
#endif
#ifdef __APPLE__
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION // Yes, we are still doing OpenGL 2.1
#endif
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#else
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <GL/gl.h>
#include <GL/glext.h>
#endif

#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#ifndef GL_VERSION_1_4
typedef void (APIENTRYP PFNGLBLENDFUNCSEPARATEPROC)(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha);
#endif
#ifndef GL_VERSION_2_0
typedef void (APIENTRYP PFNGLBLENDEQUATIONSEPARATEPROC)(GLenum modeRGB, GLenum modeAlpha);
#endif
#endif

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsLut.h"
#include "ofxsMacros.h"
#include "ofxsParamHelpers.h" // kOfxsCurveColour*
#include "ofxsThreadSuite.h"
#include "ofxsAnalysisScope.h" // InAnalysisScope

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "ColorLookupOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Apply a parametric lookup curve with the possibility to adjust each channel separately.\n" \
    "The master curve is combined with the red, green and blue curves, and with the alpha curve if \"Master Curve on Alpha\" is checked.\n" \
    "Different algorithms are available when applying the master curve, which are selectable using the \"Master Curve Mode\" parameter.\n" \
    "Computation is faster for values that are within the given range, so it is recommended to set the Range parameter if the input range goes beyond [0,1].\n" \
    "\n" \
    "Note that you can easily do color remapping by setting Source and Target colors and clicking \"Set RGB\" or \"Set RGBA\" below.\n" \
    "This will add control points on the curve to match the target from the source. You can add as many point as you like.\n" \
    "This is very useful for matching color of one shot to another, or adding custom colors to a black and white ramp.\n" \
    "\n" \
    "Optionally, the RGB histogram or a color ramp can be displayed in the background of the lookup curves."

// History:
// 1.0 initial version
// 1.1 (10/2017) add display/computation of histogram and master curve modes
// 1.2 NaN/inf-safe premultiply (SupportExt #73, #79); a NaN value no longer converts NaN to int for the curve
//     lookup (#178); "Composed" master curve mode (channel(master(x))) and "Master Curve on Alpha" parameter
//     (default off: the alpha curve is used alone, as before) (#290); Luminance master curve mode: below a
//     luminance l of 1e-3, the result is t * (the result with the gain) + (1 - t) * (the master curve applied to
//     each channel), t = l / 1e-3, instead of a gain master(1e-8) / 1e-8 that gave huge values; this changes
//     Natron 2.5 projects that use the Luminance mode, on pixels of near-zero or negative luminance (#411)
// 2.0 the defaults follow the node of the same name: Master Curve Mode is Composed and Master Curve on Alpha is
//     checked (#290); the Luminance mode applies the master gain before the channel curves, channel(gain * x), as
//     the Composed mode applies master then channel (#411). Version 1.2 is kept, obsolete, with the old defaults
//     (Standard, off) and gain * channel(x).
//     The (Un)premult rule of the reference host (SupportExt #414): with (Un)premult on, alpha is left unprocessed
//     even if A is checked (A is then disabled), and the colour is multiplied back by the input alpha: black where it
//     is 0 or less, processed as it is where it is 1 or more. Connecting a premultiplied input no longer checks
//     (Un)premult (it stays off by default), since A is on by default.
#define kPluginIdentifier "net.sf.openfx.ColorLookupPlugin"
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult (off by default)
//      divides and re-multiplies by 1 - alpha
// #271, in the current minor versions: R, G, B and A checkboxes (all checked by default) choose
//      the channels to process; the others are the source's (with A unchecked, the colour is
//      premultiplied by the source's alpha)
// in version 2.0 (not released yet, #557): the weight of the mask (after Invert Mask and Fringe) times Mix is
//      clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the effect
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 2 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMajor1Minor 2 // the obsolete version 1 (1.2)
#define kVersionPremultReference 2 // the first major version with PremultRuleEnum::ePremultRuleReference, and
                                   // without the automatic (Un)premult

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamLookupTable "lookupTable"
#define kParamLookupTableLabel "Lookup Table"
#define kParamLookupTableHint "Colour lookup table. The master curve is combined with the red, green and blue curves, and with the alpha curve if \"Master Curve on Alpha\" is checked."

#define kParamSource "source"
#define kParamSourceLabel "Source"
#define kParamSourceHint "Source color for newly added points (x coordinate on the curve)."

#define kParamTarget "target"
#define kParamTargetLabel "Target"
#define kParamTargetHint "Target color for newly added points (y coordinate on the curve)."

#define kParamSetMaster "setMaster"
#define kParamSetMasterLabel "Set Master"
#define kParamSetMasterHint "Add a new control point mapping source to target to the master curve (the relative luminance is computed using the 'Luminance Math' parameter)."

#define kParamSetRGB "setRGB"
#define kParamSetRGBLabel "Set RGB"
#define kParamSetRGBHint "Add a new control point mapping source to target to the red, green, and blue curves."

#define kParamSetRGBA "setRGBA"
#define kParamSetRGBALabel "Set RGBA"
#define kParamSetRGBAHint "Add a new control point mapping source to target to the red, green, blue and alpha curves."

#define kParamSetA "setA"
#define kParamSetALabel "Set A"
#define kParamSetAHint "Add a new control point mapping source to target to the alpha curve"

#ifdef COLORLOOKUP_ADD
#define kParamAddCtrlPts "addCtrlPts"
#define kParamAddCtrlPtsLabel "Add Control Points"
#endif

#ifdef COLORLOOKUP_RESET
#define kParamResetCtrlPts "resetCtrlPts"
#define kParamResetCtrlPtsLabel "Reset"
#endif

#define kParamMasterCurveMode "masterCurveMode"
#define kParamMasterCurveModeLabel "Master Curve Mode", "Algorithm that will be used for the master curve. The curve mode will have a strong effect on the appearance of colors, especially if you use a contrast-enhancing curve (S-curve). This can be used for creative effect, but can for some purposes or styles cause undesired color changes depending which mode you choose. Choose a mode that suits your specific taste and needs for the photo at hand. More information can be found at http://rawpedia.rawtherapee.com/Exposure"
#define kParamMasterCurveModeOptionStandard "Standard", "The marster curve is applied independently to R, G and B channels. The drawback of this mode is that e.g. considering an S-curve shape to get more contrast, an orange color with a high value of red and green and a low value of blue will tend to shift toward yellow, because the red and green channel will be raised, while the blue one will be lowered.", "standard"
#define kParamMasterCurveModeOptionWeightedStandard "Weighted Standard", "You can use this method to limit the color shift of the standard curve, even if it won't suppress it entirely.", "weightedstandard"
#define kParamMasterCurveModeOptionFilmLike "Film-Like", "The film-like curve provides a result highly similar to the standard type (that is strong saturation increase with increased contrast), but the RGB-HSV hue is kept constant - that is, there are less color-shift problems. This curve type was designed by Adobe as a part of DNG and is thus the one used by Adobe Camera Raw and Lightroom.", "filmlike"
#define kParamMasterCurveModeOptionComposed "Composed", "The master curve is applied first, then the red, green and blue curves: each channel is channel(master(x)). In Standard mode, it is channel(x) + master(x) - x, which is the same if one of the two curves is the identity. The default from version 2.0.", "composed"
#define kParamMasterCurveModeOptionLuminance "Luminance", "Each component of the pixel is boosted by the same factor so color and saturation is kept stable, that is the result is very true to the original color. However contrast-increasing curves can still lead to a slightly desaturated look. First the relative luminance value of a pixel is obtained, then the curve is applied to that value, the multiplication factor between before and after luminance is calculated, and then this factor is applied to each R, G and B component. The formula used to compute the luminance can be selected using the \"luminanceMath\" parameter.", "luminance"
enum MasterCurveModeEnum
{
    eMasterCurveModeStandard = 0,
    eMasterCurveModeWeightedStandard,
    eMasterCurveModeFilmLike,
    eMasterCurveModeLuminance,
    eMasterCurveModeComposed, // last: added in 1.2 (issue #290)
};
// the default Master Curve Mode of a major version: Composed from 2.0, Standard before
inline MasterCurveModeEnum
masterCurveModeDefault(unsigned int majorVersion)
{
    return (majorVersion >= 2) ? eMasterCurveModeComposed : eMasterCurveModeStandard;
}

#define kParamMasterOnAlpha "masterOnAlpha"
#define kParamMasterOnAlphaLabel "Master Curve on Alpha"
#define kParamMasterOnAlphaHint "When checked, the master curve is also combined with the alpha curve: alpha(master(x)) in Composed mode, alpha(x) + master(x) - x in the other modes. When unchecked, the alpha curve is used alone. Checked by default from version 2.0."

#define kParamLuminanceMathHint "Formula used to compute luminance from RGB values (only used by 'Set Master')."

#define kParamHasBackgroundInteract "hasBackgroundInteract"

#define kParamShowRamp "showRamp" // left here for backward compatibility, but replaced by kParamDisplay
//#define kParamShowRampLabel "Display Color Ramp"
//#define kParamShowRampHint "Display the color ramp under the curves."

#define kParamDisplay "backgroundDisplay"
#define kParamDisplayLabel "Display", "Display a color ramp or a histogram behind the curves."
#define kParamDisplayOptionNone "None", "No background display.", "none"
#define kParamDisplayOptionColorRamp "Color Ramp", "Display a color ramp.", "colorramp"
#define kParamDisplayOptionHistogram "RGB Histogram", "Display the input histogram. Press \"Refresh Histogram\" to recompute the histogram.", "histogram"
enum DisplayEnum
{
    eDisplayNone = 0,
    eDisplayColorRamp,
    eDisplayHistogram,
};
#define kParamDisplayDefault eDisplayColorRamp

#define kParamUpdateHistogram "updateHistogram"
#define kParamUpdateHistogramLabel "Update Histogram", "Update the histogram from the input at current time."

#define kParamRange "range"
#define kParamRangeLabel "Range"
#define kParamRangeHint "Expected range for input values. Within this range, a lookup table is used for faster computation."

#define kParamClampBlack "clampBlack"
#define kParamClampBlackLabel "Clamp Black"
#define kParamClampBlackHint "All colors below 0 on output are set to 0."

#define kParamClampWhite "clampWhite"
#define kParamClampWhiteLabel "Clamp White"
#define kParamClampWhiteHint "All colors above 1 on output are set to 1."

#define kCurveMaster 0
#define kCurveRed 1
#define kCurveGreen 2
#define kCurveBlue 3
#define kCurveAlpha 4
#define kCurveNb 5

// The order of the curves in the Luminance master curve mode (see luminanceModeColor())
enum class LuminanceOrder
{
    eGainThenChannel,  // version 1: gain * channel(x)
    eMasterThenChannel, // version 2: channel(gain * x), the order of the Composed mode
};

// The parameter values of a ColorLookupProcessor
struct ColorLookupProcessorArgs
{
    double rangeMin;
    double rangeMax;
    bool clampBlack;
    bool clampWhite;
    LuminanceMathEnum luminanceMath;
    bool masterOnAlpha;
    LuminanceOrder luminanceOrder;
};

class ColorLookupProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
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
    ColorLookupProcessorBase(ImageEffect &instance,
                             bool clampBlack,
                             bool clampWhite)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _doMasking(false)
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

    void setValues(bool premult,
                   int premultChannel,
                   double mix)
    {
        _premult = premult;
        _premultChannel = premultChannel;
        _mix = mix;
    }

protected:
    // clamp for integer PIX types
    template<class PIX>
    float clamp(float value,
                int maxValue) const
    {
        return (std::max)( 0.f, (std::min)( value, float(maxValue) ) );
    }

    // clamp for integer PIX types
    template<class PIX>
    double clamp(double value,
                 int maxValue) const
    {
        return (std::max)( 0., (std::min)( value, double(maxValue) ) );
    }
};


// floats don't clamp except if _clampBlack or _clampWhite
template<>
float
ColorLookupProcessorBase::clamp<float>(float value,
                                       int maxValue) const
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

template<>
double
ColorLookupProcessorBase::clamp<float>(double value,
                                       int maxValue) const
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

static inline int
componentToCurve(int comp)
{
    switch (comp) {
    case 0:

        return kCurveRed;
    case 1:

        return kCurveGreen;
    case 2:

        return kCurveBlue;
    case 3:

        return kCurveAlpha;
    default:

        return 0;
    }
}

// template to do the processing.
// nbValues is the number of values in the LUT minus 1. For integer types, it should be the same as
// maxValue
template <class PIX, int nComponents, int maxValue, int nbValues, MasterCurveModeEnum masterCurveMode>
class ColorLookupProcessor
    : public ColorLookupProcessorBase
{
public:
    // ctor
    ColorLookupProcessor(ImageEffect &instance,
                         const RenderArguments &args,
                         ParametricParam  *lookupTableParam,
                         const ColorLookupProcessorArgs& a)
        : ColorLookupProcessorBase(instance, a.clampBlack, a.clampWhite)
        , _lookupTableParam(lookupTableParam)
        , _rangeMin( (std::min)(a.rangeMin, a.rangeMax) )
        , _rangeMax( (std::max)(a.rangeMin, a.rangeMax) )
        , _luminanceMath(a.luminanceMath)
        , _masterOnAlpha(a.masterOnAlpha)
        , _luminanceOrder(a.luminanceOrder)
    {
        // build the LUT
        assert(_lookupTableParam);
        _time = args.time;
        if (_rangeMin == _rangeMax) {
            // avoid divisions by zero
            _rangeMax = _rangeMin + 1.;
        }
        assert( (PIX)maxValue == maxValue );
        // except for float, maxValue is the same as nbValues
        assert( maxValue == 1 || (maxValue == nbValues) );
        // FilmLike and Luminance apply the master curve separately: it has its own table
        const int nTables = separateMaster ? nComponents + 1 : nComponents;
        for (int component = 0; component < nTables; ++component) {
            _lookupTable[component].resize(nbValues + 1);
            const int lutIndex = curveIndex(component);
            for (int position = 0; position <= nbValues; ++position) {
                // position to evaluate the param at
                double parametricPos = _rangeMin + (_rangeMax - _rangeMin) * double(position) / nbValues;

                // set that in the lut
                _lookupTable[component][position] = (float)clamp<PIX>(curveValue(lutIndex, parametricPos), maxValue);
            }
        }
        // the constants that the curves keep beyond their control points, for the values outside the
        // LUT range (the LUT above is built from the host's values only)
        for (int curve = 0; curve < kCurveNb; ++curve) {
            findExtrapolation(curve);
        }
        for (int side = 0; side < 2; ++side) {
            const CurveExtrapolation& master = _extrapolation[kCurveMaster][side];
            if (masterCurveMode == eMasterCurveModeComposed && master.maxDistance > 0.) {
                // curve(master.value), from the host (on failure, curve(master(x)) is evaluated per value)
                try {
                    for (int curve = 0; curve < kCurveNb; ++curve) {
                        _composedConstant[curve][side] = _lookupTableParam->getValue(curve, _time, master.value);
                    }
                    _hasComposedConstant[side] = true;
                } catch (const OFX::Exception::Suite&) {
                    _hasComposedConstant[side] = false;
                }
            }
        }
        _useExtrapolation = true;
    }

private:
    // and do some processing
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(nComponents == 1 || nComponents == 3 || nComponents == 4);
        assert(_dstImg);
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                if (nComponents == 1) {
                    // Alpha: don't premult/unpremult, just apply curves
                    // normalize/denormalize properly
                    float a = srcPix ? (srcPix[0] / (float)maxValue) : 0.f;
                    tmpPix[0] = interpolate(0, a) * maxValue;
                    // ofxsMaskMix expects denormalized input
                    ofxsMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe, _maskClamp);
                    if ( !ofxsProcessChannelsAll(_process, nComponents) ) {
                        ofxsCopyBackUnprocessedChannels<PIX, nComponents>(srcPix, dstPix, _process);
                    }
               } else if (nComponents == 3) {
                    // RGB: don't premult/unpremult, just apply curves
                    float r = srcPix ? (srcPix[0] / (float)maxValue) : 0.f;
                    float g = srcPix ? (srcPix[1] / (float)maxValue) : 0.f;
                    float b = srcPix ? (srcPix[2] / (float)maxValue) : 0.f;
                    // normalize/denormalize properly
                    switch (masterCurveMode) {
                        case eMasterCurveModeStandard:
                        case eMasterCurveModeComposed: { // the tables combine the curves
                            tmpPix[0] = interpolate(0, r) * maxValue;
                            tmpPix[1] = interpolate(1, g) * maxValue;
                            tmpPix[2] = interpolate(2, b) * maxValue;
                            break;
                        }
                        case eMasterCurveModeWeightedStandard: {
                            // see https://github.com/Beep6581/RawTherapee/blob/3ff2519302e3bc529b111462a4697ac4dfba30c4/rtengine/curves.h#L1042

                            float r1 = interpolate(0, r);
                            float g1 = Triangle(r, r1, g);
                            float b1 = Triangle(r, r1, b);

                            float g2 = interpolate(1, g);
                            float r2 = Triangle(g, g2, r);
                            float b2 = Triangle(g, g2, b);

                            float b3 = interpolate(2, b);
                            float r3 = Triangle(b, b3, r);
                            float g3 = Triangle(b, b3, g);

                            r = (r1 * 0.50f + r2 * 0.25f + r3 * 0.25f);
                            g = (g1 * 0.25f + g2 * 0.50f + g3 * 0.25f);
                            b = (b1 * 0.25f + b2 * 0.25f + b3 * 0.50f);
                            tmpPix[0] = clamp<float>(r, 1) * maxValue;
                            tmpPix[1] = clamp<float>(g, 1) * maxValue;
                            tmpPix[2] = clamp<float>(b, 1) * maxValue;
                            break;
                        }
                        case eMasterCurveModeFilmLike: {
                            // see https://github.com/Beep6581/RawTherapee/blob/3ff2519302e3bc529b111462a4697ac4dfba30c4/rtengine/curves.h#L919
                            // and https://github.com/Beep6581/RawTherapee/blob/3ff2519302e3bc529b111462a4697ac4dfba30c4/rtengine/curves.h#L974
                            double rcoef = r < 1e-8 ? 1. : (interpolate(0, r) / r);
                            double gcoef = g < 1e-8 ? 1. : (interpolate(1, g) / g);
                            double bcoef = b < 1e-8 ? 1. : (interpolate(2, b) / b);
                            if (r >= g) {
                                if (g > b) {
                                    RGBTone (r, g, b);    // Case 1: r >= g >  b
                                } else if (b > r) {
                                    RGBTone (b, r, g);    // Case 2: b >  r >= g
                                } else if (b > g) {
                                    RGBTone (r, b, g);    // Case 3: r >= b >  g
                                } else {                           // Case 4: r >= g == b
                                    r = interpolate(nComponents, r); // master curve
                                    g = interpolate(nComponents, g); // master curve
                                    b = g;
                                }
                            } else {
                                if (r >= b) {
                                    RGBTone (g, r, b);    // Case 5: g >  r >= b
                                } else if (b >  g) {
                                    RGBTone (b, g, r);    // Case 6: b >  g >  r
                                } else {
                                    RGBTone (g, b, r);    // Case 7: g >= b >  r
                                }
                            }
                            tmpPix[0] = static_cast<float>( clamp<float>(rcoef * r, 1) * maxValue );
                            tmpPix[1] = static_cast<float>( clamp<float>(gcoef * g, 1) * maxValue );
                            tmpPix[2] = static_cast<float>( clamp<float>(bcoef * b, 1) * maxValue );
                            break;
                        }
                        case eMasterCurveModeLuminance: {
                            // see https://github.com/Beep6581/RawTherapee/blob/3ff2519302e3bc529b111462a4697ac4dfba30c4/rtengine/curves.h#L992
                            const std::array<float, 3> rgb = luminanceModeColor(r, g, b);
                            tmpPix[0] = rgb[0] * maxValue;
                            tmpPix[1] = rgb[1] * maxValue;
                            tmpPix[2] = rgb[2] * maxValue;
                            break;
                        }
                    }
                    // ofxsMaskMix expects denormalized input
                    ofxsMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe, _maskClamp);
                    if ( !ofxsProcessChannelsAll(_process, nComponents) ) {
                        ofxsCopyBackUnprocessedChannels<PIX, nComponents>(srcPix, dstPix, _process);
                    }
                } else {
                    //assert(nComponents == 4);
                    float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
                    ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert, _premultRule);
                    float r = unpPix[0];
                    float g = unpPix[1];
                    float b = unpPix[2];
                    // ofxsUnPremult outputs normalized data
                    switch (masterCurveMode) {
                        case eMasterCurveModeStandard:
                        case eMasterCurveModeComposed: { // the tables combine the curves
                            tmpPix[0] = interpolate(0, r);
                            tmpPix[1] = interpolate(1, g);
                            tmpPix[2] = interpolate(2, b);
                            tmpPix[3] = interpolate(3, unpPix[3]);
                            break;
                        }
                        case eMasterCurveModeWeightedStandard: {
                            // see https://github.com/Beep6581/RawTherapee/blob/3ff2519302e3bc529b111462a4697ac4dfba30c4/rtengine/curves.h#L1042

                            float r1 = interpolate(0, r);
                            float g1 = Triangle(r, r1, g);
                            float b1 = Triangle(r, r1, b);

                            float g2 = interpolate(1, g);
                            float r2 = Triangle(g, g2, r);
                            float b2 = Triangle(g, g2, b);

                            float b3 = interpolate(2, b);
                            float r3 = Triangle(b, b3, r);
                            float g3 = Triangle(b, b3, g);

                            r = (r1 * 0.50f + r2 * 0.25f + r3 * 0.25f);
                            g = (g1 * 0.25f + g2 * 0.50f + g3 * 0.25f);
                            b = (b1 * 0.25f + b2 * 0.25f + b3 * 0.50f);
                            tmpPix[0] = clamp<float>(r, 1);
                            tmpPix[1] = clamp<float>(g, 1);
                            tmpPix[2] = clamp<float>(b, 1);
                            tmpPix[3] = interpolate(3, unpPix[3]);
                            break;
                        }
                        case eMasterCurveModeFilmLike: {
                            // see https://github.com/Beep6581/RawTherapee/blob/3ff2519302e3bc529b111462a4697ac4dfba30c4/rtengine/curves.h#L919
                            // and https://github.com/Beep6581/RawTherapee/blob/3ff2519302e3bc529b111462a4697ac4dfba30c4/rtengine/curves.h#L974
                            double rcoef = r < 1e-8 ? 1. : (interpolate(0, r) / r);
                            double gcoef = g < 1e-8 ? 1. : (interpolate(1, g) / g);
                            double bcoef = b < 1e-8 ? 1. : (interpolate(2, b) / b);
                            if (r >= g) {
                                if (g > b) {
                                    RGBTone (r, g, b);    // Case 1: r >= g >  b
                                } else if (b > r) {
                                    RGBTone (b, r, g);    // Case 2: b >  r >= g
                                } else if (b > g) {
                                    RGBTone (r, b, g);    // Case 3: r >= b >  g
                                } else {                           // Case 4: r >= g == b
                                    r = interpolate(nComponents, r); // master curve
                                    g = interpolate(nComponents, g); // master curve
                                    b = g;
                                }
                            } else {
                                if (r >= b) {
                                    RGBTone (g, r, b);    // Case 5: g >  r >= b
                                } else if (b >  g) {
                                    RGBTone (b, g, r);    // Case 6: b >  g >  r
                                } else {
                                    RGBTone (g, b, r);    // Case 7: g >= b >  r
                                }
                            }
                            tmpPix[0] = static_cast<float>( clamp<float>(rcoef * r, 1) );
                            tmpPix[1] = static_cast<float>( clamp<float>(gcoef * g, 1) );
                            tmpPix[2] = static_cast<float>( clamp<float>(bcoef * b, 1) );
                            tmpPix[3] = interpolate(3, unpPix[3]);
                            break;
                        }
                        case eMasterCurveModeLuminance: {
                            // see https://github.com/Beep6581/RawTherapee/blob/3ff2519302e3bc529b111462a4697ac4dfba30c4/rtengine/curves.h#L992
                            const std::array<float, 3> rgb = luminanceModeColor(r, g, b);
                            tmpPix[0] = rgb[0];
                            tmpPix[1] = rgb[1];
                            tmpPix[2] = rgb[2];
                            tmpPix[3] = interpolate(3, unpPix[3]);
                            break;
                        }
                    }
                    if (!_process.a) {
                        // an unprocessed alpha is the source's: premultiply by it, so that the colour matches the
                        // output alpha
                        tmpPix[3] = unpPix[3];
                    }
                    // ofxsPremultMaskMixPix expects normalized input
                    ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                            _maskClamp, MixClampEnum::eMixClamp, _premultRule);
                    if ( !ofxsProcessChannelsAll(_process, nComponents) ) {
                        ofxsCopyBackUnprocessedChannels<PIX, nComponents>(srcPix, dstPix, _process);
                    }
                }
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    }

    // The colour given by the Luminance master curve mode, from normalized r, g, b, with the gain of
    // the master curve on the luminance l, master(l) / l, and the channel curves: version 2 applies
    // them in the order of the Composed mode, master then channel, channel(gain * x); version 1
    // applies the gain to the channel curves, gain * channel(x) (see LuminanceOrder).
    // Where l is small, the gain could be huge (or negative, for l <= 0): below the luminance
    // kLuminanceModeEpsilon, the result is t * withGain(l) + (1 - t) * perChannel, with
    // t = l / kLuminanceModeEpsilon, where perChannel is the master and channel curves applied to
    // each channel, in the same order (issue #411). It is continuous at kLuminanceModeEpsilon and at 0,
    // where it is perChannel, and bounded: t * master(l) / l = master(l) / kLuminanceModeEpsilon.
    // For a grey with identity channel curves, withGain(l) and perChannel are both master(l), so the
    // result is master(l) at all luminances.
    std::array<float, 3> luminanceModeColor(float r,
                                            float g,
                                            float b) const
    {
        constexpr double kLuminanceModeEpsilon = 1e-3;
        const bool masterFirst = (_luminanceOrder == LuminanceOrder::eMasterThenChannel);
        const double l = luminance(r, g, b, _luminanceMath);
        const std::array<float, 3> x = {r, g, b};
        // the result with the gain of the master curve at the luminance l (> 0)
        const auto withGain = [&]() {
            const double coef = interpolate(nComponents, static_cast<float>(l)) / l;
            std::array<float, 3> out;
            for (std::size_t c = 0; c < 3; ++c) {
                const int component = static_cast<int>(c);
                const double v = masterFirst ? interpolate( component, static_cast<float>(coef * x[c]) ) : ( coef * interpolate(component, x[c]) );
                out[c] = static_cast<float>( clamp<float>(v, 1) );
            }

            return out;
        };
        if (l >= kLuminanceModeEpsilon) {
            return withGain();
        }
        std::array<float, 3> perChannel;
        for (std::size_t c = 0; c < 3; ++c) {
            const int component = static_cast<int>(c);
            perChannel[c] = clamp<float>(masterFirst ? interpolate( component, interpolate(nComponents, x[c]) ) : interpolate( nComponents, interpolate(component, x[c]) ), 1);
        }
        if ( !(l > 0.) ) { // also for NaN
            return perChannel;
        }
        const double t = l / kLuminanceModeEpsilon;
        const std::array<float, 3> gained = withGain();
        std::array<float, 3> result;
        for (std::size_t c = 0; c < 3; ++c) {
            const double v = t * gained[c] + (1. - t) * perChannel[c];
            // a gain beyond the float range (a tiny l): the per-channel result
            result[c] = std::isfinite(v) ? static_cast<float>(v) : perChannel[c];
        }

        return result;
    }

    // on input to interpolate, value should be normalized to the [0-1] range
    float interpolate(int component,
                      float value) const
    {
        if ( (value < _rangeMin) || (_rangeMax < value) ) {
            // slow version
            return static_cast<float>( clamp<float>(curveValue(curveIndex(component), value), 1) );
        } else {
            double x = (value - _rangeMin) / (_rangeMax - _rangeMin);
            if (x <= 0.) {
                return _lookupTable[component][0];
            } else if (x >= 1.) {
                return _lookupTable[component][nbValues];
            }
            // a NaN value fails the tests above: convert to int only inside the LUT range (converting
            // NaN is undefined behaviour), with comparisons only
            const double xn = x * nbValues;
            int i = (xn > 0.) ? ( (xn < nbValues) ? (int)xn : nbValues - 1 ) : 0;
            i = (std::max)( 0, (std::min)(i, nbValues - 1) );
            double alpha = (std::max)( 0., (std::min)(x * nbValues - i, 1.) );
            float a = _lookupTable[component][i];
            float b = _lookupTable[component][i + 1];

            return static_cast<float>(a * (1. - alpha) + b * alpha);
        }
    }

private:
    // The constant that a curve keeps beyond one end of its control points. OFX leaves the curve there
    // to the host, so it is measured on the host's values, at each render: where the host's curve is
    // exactly constant, its value is used without a parametric suite call; anywhere else (a sloped
    // or any other extrapolation), there is no constant (maxDistance 0) and each value is the host's.
    struct CurveExtrapolation
    {
        double key = 0.;         // the first or the last key
        double value = 0.;       // the host's value at that key
        double maxDistance = 0.; // the curve is that value at every distance checked up to this one (0: no constant)
    };

    // The constant beyond the first (direction -1) or the last (direction 1) key of the curve:
    // maxDistance is the largest of the distances below up to which the host's value equals its
    // value at the key exactly, at every distance. A suite error ends the probe there.
    CurveExtrapolation extrapolationAt(int curve,
                                       double key,
                                       double direction) const
    {
        static constexpr double kDistances[] = {
            1e-3, 1e-2, 0.1, 0.5, 1., 3., 10., 30., 100., 300., 1e3, 3e3, 1e4, 3e4, 1e5, 3e5, 1e6
        };
        CurveExtrapolation e;
        e.key = key;
        try {
            e.value = _lookupTableParam->getValue(curve, _time, key);
            for (const double distance : kDistances) {
                const double x = key + direction * distance;
                if (x == key) { // a key too large for the distance to change it
                    break;
                }
                if ( !(_lookupTableParam->getValue(curve, _time, x) == e.value) ) { // also for NaN
                    break;
                }
                e.maxDistance = std::abs(x - key);
            }
        } catch (const OFX::Exception::Suite&) {
            // a host that refuses these positions: the distances checked so far only
        }

        return e;
    }

    // the constants of the curve beyond its first and last keys (none for a curve without control points)
    void findExtrapolation(int curve)
    {
        // the spec doesn't say that the control points are sorted
        double first = HUGE_VAL, last = -HUGE_VAL;
        try {
            const int n = _lookupTableParam->getNControlPoints(curve, _time);
            if (n <= 0) {
                return;
            }
            for (int i = 0; i < n; ++i) {
                const double key = _lookupTableParam->getNthControlPoint(curve, _time, i).first;
                first = (std::min)(first, key);
                last = (std::max)(last, key);
            }
        } catch (const OFX::Exception::Suite&) {
            return; // a host that can't list them: its values only
        }
        if ( !std::isfinite(first) || !std::isfinite(last) ) {
            return;
        }
        _extrapolation[curve][0] = extrapolationAt(curve, first, -1.);
        _extrapolation[curve][1] = extrapolationAt(curve, last, 1.);
    }

    // The side of the curve's keys where the curve is its constant at x (0 at or below the first key, 1
    // at or above the last one), or -1: between the keys, beyond maxDistance, a NaN or an infinite x,
    // or no constant (a curve without control points included).
    int extrapolationSide(int curve,
                          double x) const
    {
        if (!_useExtrapolation) {
            return -1;
        }
        const CurveExtrapolation& below = _extrapolation[curve][0];
        const CurveExtrapolation& above = _extrapolation[curve][1];
        if (x <= below.key) {
            return (below.maxDistance > 0. && below.key - x <= below.maxDistance) ? 0 : -1;
        }
        if (x >= above.key) {
            return (above.maxDistance > 0. && x - above.key <= above.maxDistance) ? 1 : -1;
        }

        return -1;
    }

    // The host's value of the curve at x, or its constant beyond the keys (see CurveExtrapolation).
    double curveAt(int curve,
                   double x) const
    {
        const int side = extrapolationSide(curve, x);
        if (side >= 0) {
            return _extrapolation[curve][side].value;
        }

        return _lookupTableParam->getValue(curve, _time, x);
    }

    // FilmLike and Luminance apply the master curve separately from the R, G and B curves
    static constexpr bool separateMaster = (masterCurveMode == eMasterCurveModeFilmLike ||
                                            masterCurveMode == eMasterCurveModeLuminance);

    // the curve of a component (nComponents: the master curve; an Alpha image has the alpha curve)
    static int curveIndex(int component)
    {
        return component == nComponents ? kCurveMaster :
               ( (nComponents == 1  && component == 0) ? kCurveAlpha :
                 componentToCurve(component) );
    }

    // The value at x of the curve lutIndex, combined with the master curve: in the Standard,
    // Weighted Standard and Composed modes for R, G and B, and for alpha with Master Curve on
    // Alpha. Composed gives curve(master(x)), the others curve(x) + master(x) - x.
    double curveValue(int lutIndex,
                      double x) const
    {
        const bool combine = (lutIndex == kCurveAlpha) ? _masterOnAlpha :
                             (lutIndex != kCurveMaster && !separateMaster);
        if (!combine) {
            return curveAt(lutIndex, x);
        }
        if (masterCurveMode == eMasterCurveModeComposed) {
            // where the master curve is constant beyond its keys, curve(master(x)) is a constant there too
            const int side = extrapolationSide(kCurveMaster, x);
            if (side >= 0 && _hasComposedConstant[side]) {
                return _composedConstant[lutIndex][side];
            }

            return curveAt( lutIndex, curveAt(kCurveMaster, x) );
        }
        const double master = curveAt(kCurveMaster, x);

        // the same rounding as before 1.2: curve(x) + (master(x) - x)
        return curveAt(lutIndex, x) + (master - x);
    }

    float Triangle(float a, float a1, float b) const
    {
        if (a != b) {
            float b1;
            float a2 = a1 - a;

            if (b < a) {
                // a == 0 is possible with negative (float) values: avoid 0/0
                b1 = (a != 0.f) ? (b + a2 *      b  /     a ) : (b + a2);
            } else       {
                // a == 1 is possible with values above 1 (float): avoid 0/0
                b1 = (a != 1.f) ? (b + a2 * (1.f - b) / (1.f - a)) : (b + a2);
            }

            return b1;
        }

        return a1;
    }

    void RGBTone (float& r, float& g, float& b) const
    {
        float rold = r, gold = g, bold = b;

        r = interpolate(nComponents, rold); // master curve
        b = interpolate(nComponents, bold); // master curve
        g = b + ((r - b) * (gold - bold) / (rold - bold));
    }

private:
    std::vector<float> _lookupTable[nComponents+1]; // for Film-Like and Luminance, a separate lookup table is used for master
    ParametricParam*  _lookupTableParam;
    double _time;
    double _rangeMin;
    double _rangeMax;
    LuminanceMathEnum _luminanceMath;
    bool _masterOnAlpha;
    LuminanceOrder _luminanceOrder;
    // the constants of the curves beyond their first ([0]) and last ([1]) keys, used once the LUT is built
    std::array<std::array<CurveExtrapolation, 2>, kCurveNb> _extrapolation;
    // Composed: curve(master) where the master curve is constant beyond its first ([0]) or last ([1]) key
    std::array<std::array<double, 2>, kCurveNb> _composedConstant = {};
    std::array<bool, 2> _hasComposedConstant = {false, false};
    bool _useExtrapolation = false;
};

#define HISTOGRAM_BINS 256

struct RGBAValues
{
    double r, g, b, a;
    RGBAValues(double v) : r(v), g(v), b(v), a(v) {}

    RGBAValues() : r(0), g(0), b(0), a(0) {}
};

struct Results
{
    Results()
    : rangemin(0.)
    , rangemax(0.)
    , histogram()
    , bins(0)
    , components(0)
    , hmax(0)
    {
    }

    double rangemin;
    double rangemax;
    std::vector<unsigned long> histogram;
    int bins;
    int components;
    unsigned long hmax;
};

class HistogramProcessorBase
: public ImageProcessor
{
protected:
    std::mutex _mutex; //< this is used so we can multi-thread the analysis and protect the shared results
    unsigned long _count;

public:
    HistogramProcessorBase(ImageEffect &instance)
    : ImageProcessor(instance)
    , _mutex()
    , _count(0)
    {
    }

    virtual ~HistogramProcessorBase()
    {
    }

    virtual void getResults(Results *results) const = 0;
};


template <class PIX, int nComponents, int maxValue>
class HistogramProcessor
: public HistogramProcessorBase
{
private:
    std::vector<unsigned long> _histogram;
    double _rangemin;
    double _rangemax;
    bool _premult;
    int _premultChannel;
    bool _premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
    PremultRuleEnum _premultRule; // the (un)premult rule of the render (ofxsMaskMix.h)

public:
    HistogramProcessor(ImageEffect &instance, double rangemin, double rangemax, bool premult, int premultChannel, bool premultInvert,
                       PremultRuleEnum premultRule)
    : HistogramProcessorBase(instance)
    , _histogram(HISTOGRAM_BINS * nComponents)
    , _rangemin(rangemin)
    , _rangemax(rangemax)
    , _premult(premult)
    , _premultChannel(premultChannel)
    , _premultInvert(premultInvert)
    , _premultRule(premultRule)
    {
    }

    ~HistogramProcessor()
    {
    }

    void getResults(Results *results) const OVERRIDE FINAL
    {
        results->rangemin = _rangemin;
        results->rangemax = _rangemax;
        results->histogram = _histogram;
        results->bins = HISTOGRAM_BINS;
        results->components = nComponents;
        unsigned long hmax = 0;
        // compute the max, excluding the first and last bins
        for (int c = 0; c < nComponents; ++c) {
            for (int i = 1; i < HISTOGRAM_BINS - 1; ++i) {
                unsigned long h = _histogram[c * HISTOGRAM_BINS + i];
                if (h > hmax) {
                    hmax = h;
                }
            }
        }
        results->hmax = hmax;
    }

private:

    void addResults(const std::vector<unsigned long>& histogram,
                    unsigned long count)
    {
        std::lock_guard<std::mutex> l(_mutex);
        assert(histogram.size() == _histogram.size());
        for (size_t i = 0; i < HISTOGRAM_BINS * nComponents; ++i) {
            _histogram[i] += histogram[i];
        }
        _count += count;
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        std::vector<unsigned long> histogram(HISTOGRAM_BINS * nComponents);
        unsigned long count = 0;
        assert(_dstImg->getBounds().x1 <= procWindow.x1 && procWindow.x2 <= _dstImg->getBounds().x2 &&
               _dstImg->getBounds().y1 <= procWindow.y1 && procWindow.y2 <= _dstImg->getBounds().y2);
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
                ofxsUnPremult<PIX, nComponents, maxValue>(dstPix, unpPix, _premult, _premultChannel, _premultInvert, _premultRule);

                for (int c = 0; c < (std::min)(nComponents, 3); ++c) {
                    // ofxsUnPremult stores the value of Alpha-only images in unpPix[3]
                    const float v = (nComponents == 1) ? unpPix[3] : unpPix[c];
                    int bin = 0;
                    if (v >= _rangemax) {
                        bin = HISTOGRAM_BINS - 1;
                    } else if (v >= _rangemin) {
                        bin = static_cast<int>( std::floor(HISTOGRAM_BINS * (v - _rangemin) / (_rangemax - _rangemin)) );
                    }
                    ++histogram[c * HISTOGRAM_BINS + bin];
                }
                dstPix += nComponents;
            }
            count += procWindow.x2 - procWindow.x1;
        }

        addResults(histogram, count);
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ColorLookupPlugin
    : public ImageEffect
{
public:
    ColorLookupPlugin(OfxImageEffectHandle handle,
                      unsigned majorVersion)
        : ImageEffect(handle)
        , _majorVersion(majorVersion)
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
        _hasBackgroundInteract = fetchBooleanParam(kParamHasBackgroundInteract);
        _lookupTable = fetchParametricParam(kParamLookupTable);
        _display = fetchChoiceParam(kParamDisplay);
        _updateHistogram = fetchPushButtonParam(kParamUpdateHistogram);
        _range = fetchDouble2DParam(kParamRange);
        assert(_hasBackgroundInteract && _lookupTable && _display && _updateHistogram && _range);
        _source = fetchRGBAParam(kParamSource);
        _target = fetchRGBAParam(kParamTarget);
        assert(_source && _target);
        _masterCurveMode = fetchChoiceParam(kParamMasterCurveMode);
        _masterOnAlpha = fetchBooleanParam(kParamMasterOnAlpha);
        assert(_masterCurveMode && _masterOnAlpha);
        _luminanceMath = fetchChoiceParam(kParamLuminanceMath);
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
        updateProcessAEnabled();

        bool hasBackgroundInteract = _hasBackgroundInteract->getValue();
        _display->setIsSecretAndDisabled(!hasBackgroundInteract);
        _updateHistogram->setIsSecret(!hasBackgroundInteract);
        if (hasBackgroundInteract) {
            DisplayEnum display = (DisplayEnum)_display->getValue();
            _updateHistogram->setEnabled(display == eDisplayHistogram);
        } else {
            _updateHistogram->setEnabled(false);
        }
    }

    void getHistogram(Results* histogram)
    {
        assert(histogram != NULL);
        std::lock_guard<std::mutex> l(_histogramMutex);
        *histogram = _histogram;
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

    // the channels to process at time: with ePremultRuleReference and (Un)premult on, alpha is not processed
    OfxsProcessChannels processedChannels(double time) const
    {
        OfxsProcessChannels process = _process.atTime(time);
        process.a = process.a && !ofxsPremultAlphaLeftOut(_premult, _premultRule, time);

        return process;
    }

    // with ePremultRuleReference, A is disabled while (Un)premult is on
    void updateProcessAEnabled()
    {
        ofxsPremultUpdateProcessAEnabled(_process.a, _premult, _premultRule);
    }

    template <int nComponents>
    void renderForComponents(const RenderArguments &args, BitDepthEnum dstBitDepth);

    template <int nComponents, MasterCurveModeEnum masterCurveMode>
    std::unique_ptr<ColorLookupProcessorBase> makeProcessor(BitDepthEnum dstBitDepth, const RenderArguments &args, const ColorLookupProcessorArgs &a);

    void setupAndProcess(ColorLookupProcessorBase &, const RenderArguments &args);

    virtual void changedParam(const InstanceChangedArgs &args,
                              const std::string &paramName) OVERRIDE FINAL;

    // methods related to Histogram

    void updateHistogram(const InstanceChangedArgs &args);

    /* set up and run a processor */
    void
    setupAndProcess(HistogramProcessorBase &processor,
                    const Image* srcImg,
                    const OfxRectI &analysisWindow,
                    const OfxPointD& rs,
                    Results *results)
    {
        // set the images
        processor.setDstImg( const_cast<Image*>(srcImg) ); // not a bug: we only set dst

        // set the render window
        processor.setRenderWindow(analysisWindow, rs);

        // Call the base class process member, this will call the derived templated process code
        processor.process();

        if ( !abort() ) {
            processor.getResults(results);
        }
    }

    // update image statistics
    void
    update(const Image* srcImg,
           double time,
           const OfxRectI &analysisWindow,
           const OfxPointD& renderScale)
    {
        // TODO: CHECK if checkDoubleAnalysis param is true and analysisWindow is the same as btmLeft/sizeAnalysis
        Results results;

        if ( !abort() ) {
            updateSub<HistogramProcessor>(srcImg, time, analysisWindow, renderScale, &results);
        }
        {
            std::lock_guard<std::mutex> l(_histogramMutex);
            _histogram = results; // uses default copy constructor
        }
    }

    template <template<class PIX, int nComponents, int maxValue> class Processor, class PIX, int nComponents, int maxValue>
    void updateSubComponentsDepth(const Image* srcImg,
                                  double time,
                                  const OfxRectI &analysisWindow,
                                  const OfxPointD& renderScale,
                                  Results* results)
    {
        double rangemin, rangemax;
        _range->getValueAtTime(time, rangemin, rangemax);
        bool premult;
        int premultChannel;
        _premult->getValueAtTime(time, premult);
        _premultChannel->getValueAtTime(time, premultChannel);
        Processor<PIX, nComponents, maxValue> fred( *this, rangemin, rangemax, premult, premultChannel, (_premultInvert && _premultInvert->getValueAtTime(time)),
                                                    _premultRule );
        setupAndProcess(fred, srcImg, analysisWindow, renderScale, results);
    }

    template <template<class PIX, int nComponents, int maxValue> class Processor, int nComponents>
    void updateSubComponents(const Image* srcImg,
                             double time,
                             const OfxRectI &analysisWindow,
                             const OfxPointD& renderScale,
                             Results* results)
    {
        BitDepthEnum srcBitDepth = srcImg->getPixelDepth();

        switch (srcBitDepth) {
            case eBitDepthUByte: {
                updateSubComponentsDepth<Processor, unsigned char, nComponents, 255>(srcImg, time, analysisWindow, renderScale, results);
                break;
            }
            case eBitDepthUShort: {
                updateSubComponentsDepth<Processor, unsigned short, nComponents, 65535>(srcImg, time, analysisWindow, renderScale, results);
                break;
            }
            case eBitDepthFloat: {
                updateSubComponentsDepth<Processor, float, nComponents, 1>(srcImg, time, analysisWindow, renderScale, results);
                break;
            }
            default:
                throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }

    template <template<class PIX, int nComponents, int maxValue> class Processor>
    void updateSub(const Image* srcImg,
                   double time,
                   const OfxRectI &analysisWindow,
                   const OfxPointD& renderScale,
                   Results* results)
    {
        PixelComponentEnum srcComponents  = srcImg->getPixelComponents();

        assert(srcComponents == ePixelComponentAlpha || srcComponents == ePixelComponentRGB || srcComponents == ePixelComponentRGBA);
        if (srcComponents == ePixelComponentAlpha) {
            updateSubComponents<Processor, 1>(srcImg, time, analysisWindow, renderScale, results);
        } else if (srcComponents == ePixelComponentRGBA) {
            updateSubComponents<Processor, 4>(srcImg, time, analysisWindow, renderScale, results);
        } else if (srcComponents == ePixelComponentRGB) {
            updateSubComponents<Processor, 3>(srcImg, time, analysisWindow, renderScale, results);
        } else {
            // coverity[dead_error_line]
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }


private:
    const unsigned _majorVersion;
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    BooleanParam* _hasBackgroundInteract;
    ParametricParam  *_lookupTable;
    ChoiceParam* _display;
    PushButtonParam* _updateHistogram;
    Double2DParam* _range;
    RGBAParam* _source;
    RGBAParam* _target;
    ChoiceParam* _masterCurveMode;
    BooleanParam* _masterOnAlpha;
    ChoiceParam* _luminanceMath;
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
    std::mutex _histogramMutex; //< this is used so we can multi-thread the analysis and protect the shared results
    Results _histogram;
};

void
ColorLookupPlugin::setupAndProcess(ColorLookupProcessorBase &processor,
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
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    bool premult;
    int premultChannel;
    _premult->getValueAtTime(time, premult);
    _premultChannel->getValueAtTime(time, premultChannel);
    double mix;
    _mix->getValueAtTime(time, mix);
    processor.setValues(premult, premultChannel, mix);
    processor.setProcessChannels( processedChannels(args.time) );
    processor.setPremultRule(_premultRule);
    processor.setMaskClamp(_maskClamp);
    processor.process();
} // ColorLookupPlugin::setupAndProcess

// a processor for the depth of the output (empty if it is not supported)
template <int nComponents, MasterCurveModeEnum masterCurveMode>
std::unique_ptr<ColorLookupProcessorBase>
ColorLookupPlugin::makeProcessor(BitDepthEnum dstBitDepth,
                                 const RenderArguments &args,
                                 const ColorLookupProcessorArgs &a)
{
    switch (dstBitDepth) {
        case eBitDepthUByte:
            return std::make_unique<ColorLookupProcessor<unsigned char, nComponents, 255, 255, masterCurveMode> >(*this, args, _lookupTable, a);
        case eBitDepthUShort:
            return std::make_unique<ColorLookupProcessor<unsigned short, nComponents, 65535, 65535, masterCurveMode> >(*this, args, _lookupTable, a);
        case eBitDepthFloat:
            return std::make_unique<ColorLookupProcessor<float, nComponents, 1, 1023, masterCurveMode> >(*this, args, _lookupTable, a);
        default:
            return nullptr;
    }
}

// the internal render function
template <int nComponents>
void
ColorLookupPlugin::renderForComponents(const RenderArguments &args,
                                       BitDepthEnum dstBitDepth)
{
    double rangeMin, rangeMax;
    const double time = args.time;

    _range->getValueAtTime(time, rangeMin, rangeMax);
    bool clampBlack = _clampBlack->getValueAtTime(time);
    bool clampWhite = _clampWhite->getValueAtTime(time);
    LuminanceMathEnum luminanceMath = (LuminanceMathEnum)_luminanceMath->getValueAtTime(time);
    MasterCurveModeEnum masterCurveMode = (MasterCurveModeEnum)_masterCurveMode->getValueAtTime(time);
    const bool masterOnAlpha = _masterOnAlpha->getValueAtTime(time);
    const ColorLookupProcessorArgs procArgs = {
        rangeMin, rangeMax, clampBlack, clampWhite, luminanceMath, masterOnAlpha,
        (_majorVersion >= 2) ? LuminanceOrder::eMasterThenChannel : LuminanceOrder::eGainThenChannel
    };
    std::unique_ptr<ColorLookupProcessorBase> proc;
    switch (masterCurveMode) {
        case eMasterCurveModeStandard:
            proc = makeProcessor<nComponents, eMasterCurveModeStandard>(dstBitDepth, args, procArgs);
            break;
        case eMasterCurveModeWeightedStandard:
            proc = makeProcessor<nComponents, eMasterCurveModeWeightedStandard>(dstBitDepth, args, procArgs);
            break;
        case eMasterCurveModeFilmLike:
            proc = makeProcessor<nComponents, eMasterCurveModeFilmLike>(dstBitDepth, args, procArgs);
            break;
        case eMasterCurveModeLuminance:
            proc = makeProcessor<nComponents, eMasterCurveModeLuminance>(dstBitDepth, args, procArgs);
            break;
        case eMasterCurveModeComposed:
            proc = makeProcessor<nComponents, eMasterCurveModeComposed>(dstBitDepth, args, procArgs);
            break;
    }
    if (!proc) {
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
    setupAndProcess(*proc, args);
}

void
ColorLookupPlugin::render(const RenderArguments &args)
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
    } else if (dstComponents == ePixelComponentXY) {
        renderForComponents<2>(args, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        renderForComponents<1>(args, dstBitDepth);
    }
}

bool
ColorLookupPlugin::isIdentity(const IsIdentityArguments &args,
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
ColorLookupPlugin::changedClip(const InstanceChangedArgs &args,
                               const std::string &clipName)
{
    // version 2: A is on by default, and connecting a premultiplied source no longer checks (Un)premult
    if (_premultRule == PremultRuleEnum::ePremultRuleLegacy) {
        ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
    }
}

void
ColorLookupPlugin::updateHistogram(const InstanceChangedArgs &args)
{
    auto_ptr<Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                             _srcClip->fetchImage(args.time) : 0 );
    if ( src.get() ) {
        checkBadRenderScale(src, args);
        InAnalysisScope inAnalysis(*this); // restored on exit or exception (issue #237)
        EditBlock eb(*this, "analyzeFrame");
        update(src.get(), args.time, src->getBounds(), args.renderScale);
    }
}

void
ColorLookupPlugin::changedParam(const InstanceChangedArgs &args,
                                const std::string &paramName)
{
    const double time = args.time;

    if ( paramName == kParamUpdateHistogram && _srcClip && _srcClip->isConnected() ) {
        updateHistogram(args);
    }
    if ( (paramName == kParamHasBackgroundInteract) || (paramName == kParamDisplay)) {
        bool hasBackgroundInteract = _hasBackgroundInteract->getValueAtTime(time);
        _display->setIsSecretAndDisabled(!hasBackgroundInteract);
        _updateHistogram->setIsSecret(!hasBackgroundInteract);
        if (!hasBackgroundInteract) {
            _updateHistogram->setEnabled(false);
        } else {
            DisplayEnum display = (DisplayEnum)_display->getValue();
            _updateHistogram->setEnabled(display == eDisplayHistogram);
            if ( (display == eDisplayHistogram) && _histogram.histogram.empty() ) {
                updateHistogram(args); // compute the histogram (which is not persistent)
            }
        }
    }
    if ( (paramName == kParamSetMaster) && (args.reason == eChangeUserEdit) ) {
        double source[4];
        double target[4];
        _source->getValueAtTime(time, source[0], source[1], source[2], source[3]);
        _target->getValueAtTime(time, target[0], target[1], target[2], target[3]);
        LuminanceMathEnum luminanceMath = (LuminanceMathEnum)_luminanceMath->getValueAtTime(time);
        double s = luminance(source[0], source[1], source[2], luminanceMath);
        double t = luminance(target[0], target[1], target[2], luminanceMath);
        _lookupTable->addControlPoint(kCurveMaster, // curve to set
                                      time,   // time, ignored in this case, as we are not adding a key
                                      s,   // parametric position
                                      t,   // value to be
                                      false);   // don't add a key
    }
    if ( ( (paramName == kParamSetRGB) || (paramName == kParamSetRGBA) || (paramName == kParamSetA) ) && (args.reason == eChangeUserEdit) ) {
        double source[4];
        double target[4];
        _source->getValueAtTime(time, source[0], source[1], source[2], source[3]);
        _target->getValueAtTime(time, target[0], target[1], target[2], target[3]);

        int cbegin = (paramName == kParamSetA) ? 3 : 0;
        int cend = (paramName == kParamSetRGB) ? 3 : 4;
        for (int c = cbegin; c < cend; ++c) {
            int curve = componentToCurve(c);
            _lookupTable->addControlPoint(curve, // curve to set
                                          time,   // time, ignored in this case, as we are not adding a key
                                          source[c],   // parametric position
                                          target[c],   // value to be
                                          false);   // don't add a key
        }
    }
#ifdef COLORLOOKUP_ADD
    if ( (paramName == kParamAddCtrlPts) && (args.reason == eChangeUserEdit) ) {
        for (int component = 0; component < kCurveNb; ++component) {
            int n = _lookupTable->getNControlPoints(component, time);
            if (n <= 1) {
                // less than two points: add the two default control points
                // add a control point at 0, value is 0
                _lookupTable->addControlPoint(component, // curve to set
                                              time,  // time, ignored in this case, as we are not adding a key
                                              0.0,  // parametric position, zero
                                              0.0,  // value to be, 0
                                              false);  // don't add a key
                // add a control point at 1, value is 1
                _lookupTable->addControlPoint(component, time, 1.0, 1.0, false);
            } else {
                std::pair<double, double> prev = _lookupTable->getNthControlPoint(component, time, 0);
                std::list<std::pair<double, double> > newCtrlPts;

                // compute new points, put them in a list
                for (int i = 1; i < n; ++i) {
                    std::pair<double, double> next = _lookupTable->getNthControlPoint(component, time, i);
                    if (prev.first != next.first) { // don't create additional points if there is no space for one
                        // create a new control point between two existing control points
                        double parametricPos = (prev.first + next.first) / 2.;
                        double parametricVal = _lookupTable->getValueAtTime(time, component, time, parametricPos);
                        newCtrlPts.push_back( std::make_pair(parametricPos, parametricVal) );
                    }
                    prev = next;
                }
                // now add the new points
                for (std::list<std::pair<double, double> >::const_iterator it = newCtrlPts.begin();
                     it != newCtrlPts.end();
                     ++it) {
                    _lookupTable->addControlPoint(component, // curve to set
                                                  time,   // time, ignored in this case, as we are not adding a key
                                                  it->first,   // parametric position
                                                  it->second,   // value to be, 0
                                                  false);
                }
            }
        }
    }
#endif
#ifdef COLORLOOKUP_RESET
    if ( (paramName == kParamResetCtrlPts) && (args.reason == eChangeUserEdit) ) {
        Message::MessageReplyEnum reply = sendMessage(Message::eMessageQuestion, "", "Delete all control points for all components?");
        // Nuke seems to always reply eMessageReplyOK, whatever the real answer was
        switch (reply) {
            case Message::eMessageReplyOK:
                sendMessage(Message::eMessageMessage, "", "OK");
                break;
            case Message::eMessageReplyYes:
                sendMessage(Message::eMessageMessage, "", "Yes");
                break;
            case Message::eMessageReplyNo:
                sendMessage(Message::eMessageMessage, "", "No");
                break;
            case Message::eMessageReplyFailed:
                sendMessage(Message::eMessageMessage, "", "Failed");
                break;
        }
        if (reply == Message::eMessageReplyYes) {
            for (int component = 0; component < kCurveNb; ++component) {
                _lookupTable->deleteControlPoint(component);
                // add a control point at 0, value is 0
                _lookupTable->addControlPoint(component, // curve to set
                                              time,  // time, ignored in this case, as we are not adding a key
                                              0.0,  // parametric position, zero
                                              0.0,  // value to be, 0
                                              false);  // don't add a key
                // add a control point at 1, value is 1
                lookupTable->addControlPoint(component, time, 1.0, 1.0, false);
            }
        }
    }
#endif
    if ( (paramName == kParamRange) && (args.reason == eChangeUserEdit) ) {
        double rmin, rmax;
        _range->getValueAtTime(time, rmin, rmax);
        if (rmax < rmin) {
            _range->setValue(rmax, rmin);
        }
    } else if (paramName == kParamPremult) {
        if (args.reason == eChangeUserEdit) {
            _premultChanged->setValue(true);
        }
        updateProcessAEnabled();
    }
} // changedParam

class ColorLookupInteract
    : public ParamInteract
{
public:
    ColorLookupInteract(OfxInteractHandle handle,
                        ImageEffect* effect,
                        const std::string& paramName)
        : ParamInteract(handle, effect)
    {
        _hasBackgroundInteract = effect->fetchBooleanParam(kParamHasBackgroundInteract);
        _display = effect->fetchChoiceParam(kParamDisplay);
        _updateHistogram = effect->fetchPushButtonParam(kParamUpdateHistogram);
        _lookupTableParam = effect->fetchParametricParam(paramName);
        _range = effect->fetchDouble2DParam(kParamRange);
        _masterCurveMode = effect->fetchChoiceParam(kParamMasterCurveMode);
        addParamToSlaveTo(_masterCurveMode);
        setColourPicking(true); // we always want colour picking if the host has it
        addParamToSlaveTo(_display);
        addParamToSlaveTo(_updateHistogram);
        addParamToSlaveTo(_hasBackgroundInteract);
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
        glBlendEquationSeparate = (PFNGLBLENDEQUATIONSEPARATEPROC)wglGetProcAddress("glBlendEquationSeparate");
        glBlendFuncSeparate = (PFNGLBLENDFUNCSEPARATEPROC)wglGetProcAddress("glBlendFuncSeparate");
#endif
    }

    virtual bool draw(const DrawArgs &args) OVERRIDE FINAL
    {
        const double time = args.time;
        bool hasBackgroundInteract = _hasBackgroundInteract->getValueAtTime(time);

        if (!hasBackgroundInteract) {
            _hasBackgroundInteract->setValue(true);
        }

        double rangeMin, rangeMax;

        _range->getValueAtTime(time, rangeMin, rangeMax);


        DisplayEnum display = (DisplayEnum)_display->getValueAtTime(time);

        if ( display == eDisplayColorRamp  ) {
            OfxStatus stat = kOfxStatOK;
            const int sliceWidth = 8;
            int nbValues = args.pixelScale.x > 0 ? static_cast<int>( std::ceil( (rangeMax - rangeMin) / (sliceWidth * args.pixelScale.x) ) ) : 1;
            if (nbValues > 0) {
                // let us draw one slice every 8 pixels
                const int nComponents = 3;
                GLfloat color[nComponents];
                // Composed applies the channel curves to the master curve; the other modes are drawn
                // with the additive combination of Standard
                const bool composed = (MasterCurveModeEnum)_masterCurveMode->getValueAtTime(time) == eMasterCurveModeComposed;
                glBegin(GL_TRIANGLE_STRIP);
                try { // getValue may throw
                    for (int position = 0; position <= nbValues; ++position) {
                        // position to evaluate the param at
                        double parametricPos = rangeMin + (rangeMax - rangeMin) * double(position) / nbValues;

                        for (int component = 0; component < nComponents; ++component) {
                            int lutIndex = componentToCurve(component); // special case for components == alpha only
                            // evaluate the parametric param
                            const double master = _lookupTableParam->getValue(kCurveMaster, time, parametricPos);
                            double value;
                            if (composed) {
                                value = _lookupTableParam->getValue(lutIndex, time, master);
                            } else {
                                value = _lookupTableParam->getValue(lutIndex, time, parametricPos);
                                value += master - parametricPos;
                            }
                            // set that in the lut
                            color[component] = (GLfloat)value;
                        }
                        glColor3f(color[0], color[1], color[2]);
                        glVertex2d(parametricPos, rangeMin);
                        glVertex2d(parametricPos, rangeMax);
                    }
                } catch (...) {
                    stat = kOfxStatFailed;
                }
                glEnd();
            }
            throwSuiteStatusException(stat);
        }

        if ( display == eDisplayHistogram  ) {
            Results histogram;
            ColorLookupPlugin* effect = dynamic_cast<ColorLookupPlugin*>(_effect);
            if (effect) {
                effect->getHistogram(&histogram); // copy the histogram
            }
            if (histogram.hmax > 0 && histogram.rangemin < histogram.rangemax && !histogram.histogram.empty()) {
                double binSize = (histogram.rangemax - histogram.rangemin) / HISTOGRAM_BINS;
                glEnable(GL_BLEND);
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
                if (glBlendEquationSeparate) {
                    glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
                }
                if (glBlendFuncSeparate) {
                    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE);
                }
#else
                glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
                glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE);
#endif
                for (int c = 0; c < 3; ++c) {
                    glBegin(GL_QUADS);
                    // use three colors with equal luminance (0.33), so that the blue is visible and their sum is white
                    // we divide by two to get 50% white.
                    switch (c) {
                        case 0:
                            glColor3d(kOfxsCurveColourRed.r / 2, kOfxsCurveColourRed.g / 2, kOfxsCurveColourRed.b / 2);
                            break;
                        case 1:
                            glColor3d(kOfxsCurveColourGreen.r / 2, kOfxsCurveColourGreen.g / 2, kOfxsCurveColourGreen.b / 2);
                            break;
                        case 2:
                            glColor3d(kOfxsCurveColourBlue.r / 2, kOfxsCurveColourBlue.g / 2, kOfxsCurveColourBlue.b / 2);
                            break;
                    }
                    for (unsigned int i = 0; i < HISTOGRAM_BINS; ++i) {
                        double binMinX = histogram.rangemin + i * binSize;
                        double binMaxX = binMinX + binSize;
                        double binY = histogram.histogram[c* HISTOGRAM_BINS + i] / (double)histogram.hmax;
                        glVertex2d(binMinX, 0);
                        glVertex2d(binMinX, binY);
                        glVertex2d(binMaxX, binY);
                        glVertex2d(binMaxX, 0);
                    }
                    glEnd(); // GL_QUADS
                }
            }
        }

        if (args.hasPickerColour) {
            //glEnable(GL_BLEND);
            //glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
            //glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE);
            glLineWidth(1.5);
            glBegin(GL_LINES);
            {
                // the colours of the curves (ofxsParamHelpers.h, shared with Crosstalk and Sampler)
                const OfxRGBColourD& red = kOfxsCurveColourRed;
                const OfxRGBColourD& green = kOfxsCurveColourGreen;
                const OfxRGBColourD& blue = kOfxsCurveColourBlue;
                const OfxRGBColourD& alpha = kOfxsCurveColourAlpha;
                glColor3d(red.r, red.g, red.b);
                glVertex2d(args.pickerColour.r, rangeMin);
                glVertex2d(args.pickerColour.r, rangeMax);
                glColor3d(green.r, green.g, green.b);
                glVertex2d(args.pickerColour.g, rangeMin);
                glVertex2d(args.pickerColour.g, rangeMax);
                glColor3d(blue.r, blue.g, blue.b);
                glVertex2d(args.pickerColour.b, rangeMin);
                glVertex2d(args.pickerColour.b, rangeMax);
                glColor3d(alpha.r, alpha.g, alpha.b);
                glVertex2d(args.pickerColour.a, rangeMin);
                glVertex2d(args.pickerColour.a, rangeMax);
            }
            glEnd();
        }

        return true;
    } // draw

    virtual ~ColorLookupInteract() {}

protected:
    BooleanParam* _hasBackgroundInteract;
    ChoiceParam* _display;
    PushButtonParam* _updateHistogram;
    ParametricParam* _lookupTableParam;
    Double2DParam* _range;
    ChoiceParam* _masterCurveMode;
private:
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
    PFNGLBLENDEQUATIONSEPARATEPROC glBlendEquationSeparate;
    PFNGLBLENDFUNCSEPARATEPROC glBlendFuncSeparate;
#endif
};

// We are lucky, there's only one lookupTable param, so we need only one interact
// descriptor. If there were several, be would have to use a template parameter,
// as in propTester.cpp
class ColorLookupInteractDescriptor
    : public DefaultParamInteractDescriptor<ColorLookupInteractDescriptor, ColorLookupInteract>
{
public:
    virtual void describe() OVERRIDE FINAL
    {
        setColourPicking(true);
    }
};

mDeclarePluginFactoryVersioned(ColorLookupPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
ColorLookupPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // version 1 (Standard mode and no master curve on alpha by default) is kept for existing projects
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    if (majorVersion >= kVersionPremultReference) {
        desc.setPluginDescription(kPluginDescription);
    } else {
        desc.setPluginDescription(kPluginDescription kParamPremultAutoDescription);
    }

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
ColorLookupPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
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
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    assert(dstClip);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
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
    ofxsProcessDescribeParams(desc, page);

    // define it
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamHasBackgroundInteract);
        param->setDefault(false);
        param->setIsSecretAndDisabled(true);
        param->setIsPersistent(true);
        param->setEvaluateOnChange(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamRange);
        param->setLabel(kParamRangeLabel);
        param->setDimensionLabels("min", "max");
        param->setHint(kParamRangeHint);
        param->setDefault(0., 1.);
        param->setDoubleType(eDoubleTypePlain);
        param->setDisplayRange(0., 0., 1., 1.);
        param->setUseHostNativeOverlayHandle(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ParametricParamDescriptor* param = desc.defineParametricParam(kParamLookupTable);
        assert(param);
        param->setLabel(kParamLookupTableLabel);
        param->setHint(kParamLookupTableHint);
        {
            ColorLookupInteractDescriptor* interact = new ColorLookupInteractDescriptor;
            param->setInteractDescriptor(interact);
        }

        // define it as three dimensional
        param->setDimension(kCurveNb);

        // label our dimensions are r/g/b
        param->setDimensionLabel("master", kCurveMaster);
        param->setDimensionLabel("red", kCurveRed);
        param->setDimensionLabel("green", kCurveGreen);
        param->setDimensionLabel("blue", kCurveBlue);
        param->setDimensionLabel("alpha", kCurveAlpha);

        // set the UI colour for each dimension
        const OfxRGBColourD master  = {0.9, 0.9, 0.9};
        // the colours of the curves (ofxsParamHelpers.h, shared with Crosstalk and Sampler)
        param->setUIColour( kCurveRed, kOfxsCurveColourRed );
        param->setUIColour( kCurveGreen, kOfxsCurveColourGreen );
        param->setUIColour( kCurveBlue, kOfxsCurveColourBlue );
        param->setUIColour( kCurveAlpha, kOfxsCurveColourAlpha );
        param->setUIColour( kCurveMaster, master );

        // set the min/max parametric range to 0..1
        param->setRange(0.0, 1.0);
        // set the default Y range to 0..1 for all dimensions
        param->setDimensionDisplayRange(0., 1., kCurveMaster);
        param->setDimensionDisplayRange(0., 1., kCurveRed);
        param->setDimensionDisplayRange(0., 1., kCurveGreen);
        param->setDimensionDisplayRange(0., 1., kCurveBlue);
        param->setDimensionDisplayRange(0., 1., kCurveAlpha);

        /*
           // set a default curve, this example sets identity
           for (int component = 0; component < 3; ++component) {
           // add a control point at 0, value is 0
           param->addControlPoint(component, // curve to set
           0.0,   // time, ignored in this case, as we are not adding a key
           0.0,   // parametric position, zero
           0.0,   // value to be, 0
           false);   // don't add a key
           // add a control point at 1, value is 1
           param->addControlPoint(component, 0.0, 1.0, 1.0, false);
           }
         */
        param->setIdentity();
        if (page) {
            page->addChild(*param);
        }
    }
    {
        // dummy parameter, for backward compat with version 1.0
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamShowRamp);
        param->setIsSecretAndDisabled(true);
        param->setEvaluateOnChange(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamDisplay);
        param->setLabelAndHint(kParamDisplayLabel);
        assert(param->getNOptions() == eDisplayNone);
        param->appendOption(kParamDisplayOptionNone);
        assert(param->getNOptions() == eDisplayColorRamp);
        param->appendOption(kParamDisplayOptionColorRamp);
        assert(param->getNOptions() == eDisplayHistogram);
        param->appendOption(kParamDisplayOptionHistogram);
        param->setDefault((int)kParamDisplayDefault);
        param->setEvaluateOnChange(false);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    {
        PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamUpdateHistogram);
        param->setLabelAndHint(kParamUpdateHistogramLabel);
    }
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamSource);
        param->setLabel(kParamSourceLabel);
        param->setHint(kParamSourceHint);
        param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0., 0., 0., 0., 4., 4., 4., 4.);
        param->setEvaluateOnChange(false);
        param->setIsPersistent(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamTarget);
        param->setLabel(kParamTargetLabel);
        param->setHint(kParamTargetHint);
        param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0., 0., 0., 0., 4., 4., 4., 4.);
        param->setEvaluateOnChange(false);
        param->setIsPersistent(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamSetMaster);
        param->setLabel(kParamSetMasterLabel);
        param->setHint(kParamSetMasterHint);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamSetRGB);
        param->setLabel(kParamSetRGBLabel);
        param->setHint(kParamSetRGBHint);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamSetRGBA);
        param->setLabel(kParamSetRGBALabel);
        param->setHint(kParamSetRGBAHint);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamSetA);
        param->setLabel(kParamSetALabel);
        param->setHint(kParamSetAHint);
        if (page) {
            page->addChild(*param);
        }
    }
#ifdef COLORLOOKUP_ADD
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamAddCtrlPts);
        param->setLabel(kParamAddCtrlPtsLabel, kParamAddCtrlPtsLabel, kParamAddCtrlPtsLabel);
        if (page) {
            page->addChild(*param);
        }
    }
#endif
#ifdef COLORLOOKUP_RESET
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamResetCtrlPts);
        param->setLabel(kParamResetCtrlPtsLabel, kParamResetCtrlPtsLabel, kParamResetCtrlPtsLabel);
        if (page) {
            page->addChild(*param);
        }
    }
#endif
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamMasterCurveMode);
        param->setLabelAndHint(kParamMasterCurveModeLabel);
        assert(param->getNOptions() == eMasterCurveModeStandard);
        param->appendOption(kParamMasterCurveModeOptionStandard);
        assert(param->getNOptions() == eMasterCurveModeWeightedStandard);
        param->appendOption(kParamMasterCurveModeOptionWeightedStandard);
        assert(param->getNOptions() == eMasterCurveModeFilmLike);
        param->appendOption(kParamMasterCurveModeOptionFilmLike);
        assert(param->getNOptions() == eMasterCurveModeLuminance);
        param->appendOption(kParamMasterCurveModeOptionLuminance);
        assert(param->getNOptions() == eMasterCurveModeComposed);
        param->appendOption(kParamMasterCurveModeOptionComposed);
        param->setAnimates(false);
        param->setDefault( (int)masterCurveModeDefault(majorVersion) );
    }
    {
        // added in 1.2 (issue #290): on from 2.0, as in the node of the same name; off in 1.2, so that
        // existing projects render the same
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamMasterOnAlpha);
        param->setLabel(kParamMasterOnAlphaLabel);
        param->setHint(kParamMasterOnAlphaHint);
        param->setDefault(majorVersion >= kPluginVersionMajor);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamLuminanceMath);
        param->setLabel(kParamLuminanceMathLabel);
        param->setHint(kParamLuminanceMathHint);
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

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams( desc, page, /*premultInvert=*/ true, ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
    ofxsMixDescribeParams(desc, page);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // >::describeInContext

template<unsigned int majorVersion>
ImageEffect*
ColorLookupPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                         ContextEnum /*context*/)
{
    return new ColorLookupPlugin(handle, majorVersion);
}

static ColorLookupPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
static ColorLookupPluginFactory<1> p1(kPluginIdentifier, kPluginVersionMajor1Minor); // obsolete
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
