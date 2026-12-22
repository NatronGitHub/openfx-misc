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
 * OFX HSVTool plugin.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>
#include <limits>
#include <array>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsLut.h"
#include "ofxsMacros.h"
#include "ofxsRectangleInteract.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"
#include "ofxsNonFinite.h" // finiteSampleToFloat
#include "ofxsAnalysisScope.h" // InAnalysisScope
#include <mutex>

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "HSVToolOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Adjust hue, saturation and brightness, or perform color replacement.\n" \
    "\n" \
    "Color replacement:\n" \
    "Set the srcColor and dstColor parameters. The range of the replacement is determined by the three groups of parameters: Hue, Saturation and Brightness.\n" \
    "\n" \
    "Color adjust:\n" \
    "Use the Rotation of the Hue parameter and the Adjustment of the Saturation and Lightness. " \
    "The ranges and falloff parameters allow for more complex adjustments.\n" \
    "\n" \
    "Hue keyer:\n" \
    "Set the outputAlpha parameter (the last one) to All (the default is Hue), and use a viewer to display the Alpha channel. " \
    "First, set the Range parameter of the Hue parameter set and then work down the other Ranges parameters, tuning with the range Falloff and Adjustment parameters." \

// version 2 and later
#define kPluginDescriptionMasks \
    "\n" \
    "\n" \
    "Masks:\n" \
    "The HMask, SMask and BMask inputs restrict the hue, saturation and brightness adjustments, and Mask masks the whole effect."

#define kPluginIdentifier "net.sf.openfx.HSVToolPlugin"
// History:
// version 1.0: initial version
// version 1.1: wrap the rotated hue into the hue circle (some rotations gave magenta); NaN/inf-safe
//              premultiply (SupportExt #73, #79), and angles are no longer converted to int (#178); in the
//              filter and paint contexts, the Output components are those of Source (issue #190); a non-finite
//              Mask sample is made finite for the output alpha (issue #220);
//              with Output Alpha = Source, the output alpha of RGBA images is the source alpha, Premultiply no
//              longer blackens the image, and the colours are copied without adjustments (issue #322); new Set
//              Saturation and Set Brightness parameters, off by default (issue #293)
// version 2.0: Clamp Black is off by default, so that the default node keeps negative values (issue #272).
//              The adjustments are weighted by the coefficient that Output Alpha selects (the hue coefficient
//              with Output Alpha = Source), instead of min(all); the other ranges, rolloffs included, only
//              select the pixels that are adjusted. The adjusted brightness is clamped to zero, as the
//              saturation is (issue #293; in version 1.1, only with Set Brightness). Both versions: the
//              Saturation and Brightness Ranges may be negative, and the Saturation Range above 1; Src Color
//              and the rectangle analysis may set these ranges outside [0, 1] (issue #293). New optional HMask,
//              SMask and BMask mask inputs, each with its Invert, whose alpha scales the hue, saturation or
//              brightness range coefficient (issues #293, #495). A new Invert next to Output Alpha
//              (off by default) writes 1 minus the coefficient (issue #495). Both versions: the output alpha of
//              byte and short images is rounded, not truncated. With the full Hue Range, the Hue Range Rolloff
//              fades the hue coefficient from hue 0 to the rolloff (1 - hue / rolloff), and a negative one
//              shrinks the range, as the reference does. Both versions: a negative Saturation or Brightness
//              Range Rolloff shrinks its range at both ends (it was used as 0), as the reference does.
//              Version 1.1 is kept, obsolete.
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult (off by default)
//      divides and re-multiplies by 1 - alpha
// SupportExt #414, in version 2 (unreleased): the (un)premult rule of the reference host
//      (PremultRuleEnum::ePremultRuleReference): the colour is divided by the alpha only where it is in (0, 1);
//      with Output Alpha = Source, it is multiplied back by the input alpha, black where it is 0 or less, left
//      as it is where it is 1 or more, and the alpha is the input's; the other Output Alpha choices still write
//      their matte and leave the colour unpremultiplied
// in version 2.0 (not released yet, #557): the weight of the mask (after Invert Mask and Fringe) times Mix is
//      clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the effect, and
//      the output alpha of an Output Alpha other than Source is limited by the mask clamped to [0, 1]
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 2 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1
#define kVersionPremultReference 2 // the first major version with PremultRuleEnum::ePremultRuleReference

// the first major version whose Clamp Black is off by default (issue #272)
static constexpr unsigned kVersionClampBlackOff = 2;
// the first major version whose adjustments are weighted by the Output Alpha coefficient, and whose adjusted
// brightness is clamped to zero (issue #293)
static constexpr unsigned kVersionOutputAlphaWeight = 2;
// the first major version with the HMask, SMask and BMask inputs (issues #293, #495), and with the Invert
// of Output Alpha (issue #495)
static constexpr unsigned kVersionComponentMasks = 2;

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe


#define kGroupColorReplacement "colorReplacement"
#define kGroupColorReplacementLabel "Color Replacement"
#define kGroupColorReplacementHint "Easily replace a given color by another color by setting srcColor and dstColor. Set Src Color first, then Dst Color."
#define kParamSrcColor "srcColor"
#define kParamSrcColorLabel "Src Color"
#define kParamSrcColorHint "Source color for replacement. Changing this parameter sets the hue, saturation and brightness ranges for this color, and sets the fallofs to default values."
#define kParamDstColor "dstColor"
#define kParamDstColorLabel "Dst Color"
#define kParamDstColorHint "Destination color for replacement. Changing this parameter sets the hue rotation, and saturation and brightness adjustments. Should be set after Src Color."

#define kParamEnableRectangle "enableRectangle"
#define kParamEnableRectangleLabel "Src Analysis Rectangle"
#define kParamEnableRectangleHint "Enable the rectangle interact for analysis of Src and Dst colors and ranges."

#define kParamSetSrcFromRectangle "setSrcFromRectangle"
#define kParamSetSrcFromRectangleLabel "Set Src from Rectangle"
#define kParamSetSrcFromRectangleHint "Set the Src color and ranges and the adjustments from the colors of the source image within the selection rectangle and the Dst Color."

#define kGroupHue "hue"
#define kGroupHueLabel "Hue"
#define kGroupHueHint "Hue modification settings."
#define kParamHueRange "hueRange"
#define kParamHueRangeLabel "Hue Range"
#define kParamHueRangeHint "Range of color hues that are modified (in degrees). Red is 0, green is 120, blue is 240. The affected hue range is the smallest interval. For example, if the range is (12, 348), then the selected range is red plus or minus 12 degrees. Exception: if the range width is exactly 360, then all hues are modified."
#define kParamHueRotation "hueRotation"
#define kParamHueRotationLabel "Hue Rotation"
#define kParamHueRotationHint "Rotation of color hues (in degrees) within the range."
#define kParamHueRotationGain "hueRotationGain"
#define kParamHueRotationGainLabel "Hue Rotation Gain"
#define kParamHueRotationGainHint "Factor to be applied to the rotation of color hues (in degrees) within the range. A value of 0 will set all values within range to a constant (computed at the center of the range), and a value of 1 will add hueRotation to all values within range."
#define kParamHueRangeRolloff "hueRangeRolloff"
#define kParamHueRangeRolloffLabel "Hue Range Rolloff"
#define kParamHueRangeRolloffHint "Interval (in degrees) around Hue Range, where the hue coefficient decreases progressively to zero (see Output Alpha)."
#define kParamHueRangeRolloffHintFullRange " With the full Hue Range (e.g. 0 to 360), the coefficient goes from 1 at its end (e.g. hue 0) to 0 at the rolloff past it, and is 1 beyond; a negative rolloff shrinks the range at both ends."

// The HMask, SMask and BMask inputs: the alpha of each one scales the hue, saturation or brightness range
// coefficient
#define kClipComponentMaskHintSuffix " coefficient (see Output Alpha) is multiplied by the alpha of this input, or by 1 minus it if its Invert is checked. The alpha is not clamped: values below 0 or above 1 reverse or amplify the adjustments; outside the input image, it is 0. The ranges, rolloffs included, still select the pixels that are adjusted. When the input is not connected, the coefficient is not changed. The Mask input still masks the whole effect."
// the Saturation and Brightness coefficients weight the adjustments only when Output Alpha uses them
#define kClipComponentMaskHintOutputAlpha " This mask changes the render only when Output Alpha uses this coefficient (alone, in a min() combination, or min(all)): with the default Output Alpha (Hue), the adjustments are weighted by the hue coefficient only."
#define kParamComponentMaskInvertHintPrefix "When checked, the "
#define kParamComponentMaskInvertHintSuffix " coefficient is multiplied by 1 minus the alpha of the "
// hosts that always connect the mask clips (ofxsMaskIsAlwaysConnected): whether the input is used
#define kParamComponentMaskApplyHintSuffix " input is used. Off by default: on this host, the input always looks connected."

#define kClipHueMask "HMask"
#define kClipHueMaskHint "The hue" kClipComponentMaskHintSuffix
#define kParamHueMaskInvert "hueMaskInvert"
#define kParamHueMaskInvertLabel "Invert HMask"
#define kParamHueMaskInvertHint kParamComponentMaskInvertHintPrefix "hue" kParamComponentMaskInvertHintSuffix kClipHueMask " input."
#define kParamHueMaskApply "hueMaskApply"
#define kParamHueMaskApplyLabel "HMask"
#define kParamHueMaskApplyHint "When checked, the " kClipHueMask kParamComponentMaskApplyHintSuffix

#define kGroupSaturation "saturation"
#define kGroupSaturationLabel "Saturation"
#define kGroupSaturationHint "Saturation modification settings."
#define kParamSaturationRange "saturationRange"
#define kParamSaturationRangeLabel "Saturation Range"
#define kParamSaturationRangeHint "Range of color saturations that are modified."
#define kParamSaturationAdjustment "saturationAdjustment"
#define kParamSaturationAdjustmentLabel "Saturation Adjustment"
#define kParamSaturationAdjustmentHint "Adjustment of color saturations within the range. Saturation is clamped to zero to avoid color inversions."
#define kParamSaturationAdjustmentGain "saturationAdjustmentGain"
#define kParamSaturationAdjustmentGainLabel "Saturation Adjustment Gain"
#define kParamSaturationAdjustmentGainHint "Factor to be applied to the saturation adjustment within the range. A value of 0 will set all values within range to a constant (computed at the center of the range), and a value of 1 will add saturationAdjustment to all values within range."
#define kParamSaturationRangeRolloff "saturationRangeRolloff"
#define kParamSaturationRangeRolloffLabel "Saturation Range Rolloff"
#define kParamSaturationRangeRolloffHint "Interval around Saturation Range, in the same units as saturation, where the saturation coefficient decreases progressively to zero (see Output Alpha). A negative rolloff shrinks the range by its magnitude at both ends, without a progressive decrease."
#define kParamSetSaturation "setSaturation"
#define kParamSetSaturationLabel "Set Saturation"
#define kParamSetSaturationHintPrefix "When checked, the saturation of the colors within the range is set to Saturation Adjustment (the result is clamped to zero), instead of being offset by it, and Saturation Adjustment Gain is not used."
#define kParamSetSaturationHintV1 " In the rolloff, the saturation goes progressively from its value to Saturation Adjustment."
#define kParamSetSaturationHintV2 " Where the Output Alpha coefficient is between 0 and 1, the saturation goes progressively from its value to Saturation Adjustment."
#define kParamSetSaturationHintSuffix " Src and Dst Color then set Saturation Adjustment to the saturation of Dst Color."

#define kClipSaturationMask "SMask"
#define kClipSaturationMaskHint "The saturation" kClipComponentMaskHintSuffix kClipComponentMaskHintOutputAlpha
#define kParamSaturationMaskInvert "saturationMaskInvert"
#define kParamSaturationMaskInvertLabel "Invert SMask"
#define kParamSaturationMaskInvertHint kParamComponentMaskInvertHintPrefix "saturation" kParamComponentMaskInvertHintSuffix kClipSaturationMask " input."
#define kParamSaturationMaskApply "saturationMaskApply"
#define kParamSaturationMaskApplyLabel "SMask"
#define kParamSaturationMaskApplyHint "When checked, the " kClipSaturationMask kParamComponentMaskApplyHintSuffix

#define kGroupBrightness "brightness"
#define kGroupBrightnessLabel "Brightness"
#define kGroupBrightnessHint "Brightness modification settings."
#define kParamBrightnessRange "brightnessRange"
#define kParamBrightnessRangeLabel "Brightness Range"
#define kParamBrightnessRangeHint "Range of color brightness that are modified."
#define kParamBrightnessAdjustment "brightnessAdjustment"
#define kParamBrightnessAdjustmentLabel "Brightness Adjustment"
#define kParamBrightnessAdjustmentHint "Adjustment of color brightness within the range."
#define kParamBrightnessAdjustmentHintClamp " Brightness is clamped to zero."
#define kParamBrightnessAdjustmentGain "brightnessAdjustmentGain"
#define kParamBrightnessAdjustmentGainLabel "Brightness Adjustment Gain"
#define kParamBrightnessAdjustmentGainHint "Factor to be applied to the brightness adjustment within the range. A value of 0 will set all values within range to a constant (computed at the center of the range), and a value of 1 will add brightnessAdjustment to all values within range."
#define kParamBrightnessRangeRolloff "brightnessRangeRolloff"
#define kParamBrightnessRangeRolloffLabel "Brightness Range Rolloff"
#define kParamBrightnessRangeRolloffHint "Interval around Brightness Range, in the same units as brightness, where the brightness coefficient decreases progressively to zero (see Output Alpha). A negative rolloff shrinks the range by its magnitude at both ends, without a progressive decrease."
#define kParamSetBrightness "setBrightness"
#define kParamSetBrightnessLabel "Set Brightness"
#define kParamSetBrightnessHintPrefix "When checked, the brightness of the colors within the range is set to Brightness Adjustment (the result is clamped to zero), instead of being offset by it, and Brightness Adjustment Gain is not used."
#define kParamSetBrightnessHintV1 " In the rolloff, the brightness goes progressively from its value to Brightness Adjustment."
#define kParamSetBrightnessHintV2 " Where the Output Alpha coefficient is between 0 and 1, the brightness goes progressively from its value to Brightness Adjustment."
#define kParamSetBrightnessHintSuffix " Src and Dst Color then set Brightness Adjustment to the brightness of Dst Color."

#define kClipBrightnessMask "BMask"
#define kClipBrightnessMaskHint "The brightness" kClipComponentMaskHintSuffix kClipComponentMaskHintOutputAlpha
#define kParamBrightnessMaskInvert "brightnessMaskInvert"
#define kParamBrightnessMaskInvertLabel "Invert BMask"
#define kParamBrightnessMaskInvertHint kParamComponentMaskInvertHintPrefix "brightness" kParamComponentMaskInvertHintSuffix kClipBrightnessMask " input."
#define kParamBrightnessMaskApply "brightnessMaskApply"
#define kParamBrightnessMaskApplyLabel "BMask"
#define kParamBrightnessMaskApplyHint "When checked, the " kClipBrightnessMask kParamComponentMaskApplyHintSuffix

#define kParamClampBlack "clampBlack"
#define kParamClampBlackLabel "Clamp Black"
#define kParamClampBlackHint "All colors below 0 on output are set to 0."

#define kParamClampWhite "clampWhite"
#define kParamClampWhiteLabel "Clamp White"
#define kParamClampWhiteHint "All colors above 1 on output are set to 1."

#define kParamOutputAlpha "outputAlpha"
#define kParamOutputAlphaLabel "Output Alpha"
#define kParamOutputAlphaHint "Output alpha channel. This can either be the source alpha, one of the coefficients for hue, saturation, brightness, or a combination of those. If it is not source alpha, the output image is unpremultiplied, even if the input is premultiplied."
#define kParamOutputAlphaHintWeight "\nThe adjustments are weighted by the selected coefficient (by the Hue coefficient with Source). A pixel is adjusted only if it is within all three ranges, rolloffs included: with Hue, for example, the saturation and brightness rolloffs only select the pixels, and the adjustments are not reduced there."
#define kParamOutputAlphaInvert "outputAlphaInvert"
#define kParamOutputAlphaInvertLabel "Invert"
#define kParamOutputAlphaInvertHint "When checked, the alpha written by Output Alpha is 1 minus the selected coefficient: a matte of everything outside the chosen ranges. The adjustments are not changed. No effect with Output Alpha = Source."
#define kParamOutputAlphaOptionSource "Source", "Alpha channel is kept unmodified.", "source"
#define kParamOutputAlphaOptionHue "Hue", "Set Alpha to the Hue modification mask.", "hue"
#define kParamOutputAlphaOptionSaturation "Saturation", "Set Alpha to the Saturation modification mask.", "saturation"
#define kParamOutputAlphaOptionBrightness "Brightness", "Alpha is set to the Brightness mask.", "brightness"
#define kParamOutputAlphaOptionHueSaturation "min(Hue,Saturation)", "Alpha is set to min(Hue mask,Saturation mask)", "minhuesaturation"
#define kParamOutputAlphaOptionHueBrightness "min(Hue,Brightness)", "Alpha is set to min(Hue mask,Brightness mask)", "minhuebrightness"
#define kParamOutputAlphaOptionSaturationBrightness "min(Saturation,Brightness)", "Alpha is set to min(Saturation mask,Brightness mask)", "minsaturationbrightness"
#define kParamOutputAlphaOptionAll "min(all)", "Alpha is set to min(Hue mask,Saturation mask,Brightness mask)", "min"

enum OutputAlphaEnum
{
    eOutputAlphaSource,
    eOutputAlphaHue,
    eOutputAlphaSaturation,
    eOutputAlphaBrightness,
    eOutputAlphaHueSaturation,
    eOutputAlphaHueBrightness,
    eOutputAlphaSaturationBrightness,
    eOutputAlphaAll,
};

// Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
#define kParamDefaultsNormalised "defaultsNormalised"

// to compute the rolloff for a default distribution, we approximate the gaussian with a piecewise linear function
// f(0) = 1, f'(0) = 0
// f(sigma*0.5*sqrt(12)) = 1/2, f'(sigma*0.5*sqrt(12)) = g'(sigma) (g is exp(-x^2/(2*sigma^2)))
// f(inf) = 0, f'(inf) = 0
//#define GAUSSIAN_ROLLOFF 0.8243606354 // exp(1/2)/2
//#define GAUSSIAN_RANGE 1.7320508075 // 0.5*sqrt(12)

// minimum S and V components to take hue into account (hue is too noisy below these values)
#define MIN_SATURATION 0.1
#define MIN_VALUE 0.1

// default fraction of the min-max interval to use as rolloff after rectangle analysis
#define DEFAULT_RECTANGLE_ROLLOFF 0.5

static bool gHostSupportsDefaultCoordinateSystem = true; // for kParamDefaultsNormalised

/* algorithm:
   - convert to HSV
   - compute H, S, and V coefficients: 1 within range, dropping to 0 at range+-rolloff
   - if min(h,s,v) is 0 (the pixel is outside one of the ranges), don't change anything.
   - else, adjust hue by hueRotation*coeff, etc., where coeff is the coefficient that Output Alpha
     selects (version 2; Hue for Source), or min(h,s,v) (version 1)
   - convert back to RGB

   - when setting srcColor: compute hueRange, satRange, valRange (as empty ranges), set rolloffs to (50,0.3,0.3)
   - when setting dstColor: compute hueRotation, satAdjust and valAdjust
 */
// The Src and Dst values of adjustmentTo(), as distinct types so that they cannot be swapped (I.4, I.24)
struct SrcValue
{
    double value;
};

struct DstValue
{
    double value;
};

struct HSVToolValues
{
    double hueRange[2];
    double hueRangeWithRolloff[2];
    double hueRotation;
    double hueMean;
    double hueRotationGain;
    double hueRolloff;
    double satRange[2];
    double satAdjust;
    double satAdjustGain;
    double satRolloff;
    bool setSat; // Set Saturation: satAdjust is the saturation within the range, not an offset
    double valRange[2];
    double valAdjust;
    double valAdjustGain;
    double valRolloff;
    bool setVal; // Set Brightness: valAdjust is the brightness within the range, not an offset
    // the adjustments are weighted by the Output Alpha coefficient (outputAlphaCoeff()), not by min(all)
    bool weightByOutputAlpha;
    // the adjusted brightness is clamped to zero
    bool clampBrightness;
    // with the full hue range, the Hue Range Rolloff still applies (see hueFullRangeCoeff())
    bool rolloffWithFullRange;
    // the hue range is the full circle (set by setValues())
    bool hueFullRange;
    // with the full hue range, its end (Hue Range's second value) modulo 360 (set by setValues())
    double hueFullRangeEnd;
    HSVToolValues()
    {
        hueRange[0] = hueRange[1] = 0.;
        hueRangeWithRolloff[0] = hueRangeWithRolloff[1] = 0.;
        hueRotation = 0.;
        hueMean = 0.;
        hueRotationGain = 1.;
        hueRolloff = 0.;
        satRange[0] = satRange[1] = 0.;
        satAdjust = 0.;
        satAdjustGain = 1.;
        satRolloff = 0.;
        setSat = false;
        valRange[0] = valRange[1] = 0.;
        valAdjust = 0.;
        valAdjustGain = 1.;
        valRolloff = 0.;
        setVal = false;
        weightByOutputAlpha = false;
        clampBrightness = false;
        rolloffWithFullRange = false;
        hueFullRange = false;
        hueFullRangeEnd = 0.;
    }

    // true if hsvtool() changes the hue, saturation or brightness of the pixels whose range
    // coefficient is not 0; false if it copies every pixel (before the clamps)
    bool adjustsColor() const
    {
        return (hueRotation != 0.) || (hueRotationGain != 1.) ||
               setSat || (satAdjust != 0.) || (satAdjustGain != 1.) ||
               setVal || (valAdjust != 0.) || (valAdjustGain != 1.);
    }
};

//
static inline
double
normalizeAngle(double a)
{
    // no int conversion (undefined beyond the int range); the same result inside it
    // (+ 0.: subtract +0, not -0, when the floor is -0, so that -0 stays -0 as before)
    a -= 360. * std::floor(a / 360) + 0.;
    // beyond about 1e15, the result may be outside [0,360] (and NaN gives NaN): fold it, with
    // comparisons only (unchanged in the normal range, -0 included)
    if ( !( (a >= 0.) && (a <= 360.) ) ) {
        a = 0.;
    }

    return a;
}

static inline
double
normalizeAngleSigned(double a)
{
    return normalizeAngle(a + 180.) - 180.;
}

static inline
bool
angleWithinRange(double h,
                 double h0,
                 double h1)
{
    // h comes from a pixel, and is NaN for a NaN pixel: every comparison is false, so a NaN h is not
    // within the range
    assert(0 <= h0 && h0 <= 360 && 0 <= h1 && h1 <= 360);

    return ( ( h1 < h0 && (h <= h1 || h0 <= h) ) ||
             (h0 <= h && h <= h1) );
}

// the hue coefficient with the full hue range (version 2), h being the hue from the end of the range (0 to
// 360): a positive rolloff r fades the coefficient from 1 at the end to 0 at r (1 - h / r, for every h if r
// is 360 or more), and the other hues keep 1; a negative rolloff shrinks the range to [-r, 360 + r] (empty
// if r < -180; only h = 180 at r = -180), without a fade
static inline
double
hueFullRangeCoeff(double h,
                  double rolloff)
{
    // a NaN h fails every comparison: 0, as outside the range
    if (rolloff > 0.) {
        if ( (0. <= h) && (h < rolloff) ) {
            return 1. - h / rolloff;
        }

        return (h >= rolloff) ? 1. : 0.;
    }
    if (rolloff < 0.) {
        return ( (-rolloff <= h) && (h <= 360. + rolloff) ) ? 1. : 0.;
    }

    return (h == h) ? 1. : 0.;
}

// the hue, saturation and brightness range coefficients of a pixel: 1 within the range, going to 0 in the rolloff
// (multiplied by the HMask, SMask and BMask inputs, see hsvtool())
struct RangeCoeffs
{
    float h;
    float s;
    float v;
    // the pixel is within all three ranges, rolloffs included, before the masks: min(all) is 0 otherwise
    bool selected = true;

    float all() const { return selected ? (std::min)((std::min)(h, s), v) : 0.f; }
};

// The HMask, SMask and BMask inputs: for each coefficient, whether its input is used (connected), its
// Alpha image (NULL if the host gives none: the input is then 0 everywhere), and whether it is inverted
struct ComponentMasks
{
    std::array<bool, 3> enabled = {false, false, false};
    std::array<const Image*, 3> image = {nullptr, nullptr, nullptr};
    std::array<bool, 3> invert = {false, false, false};

    bool any() const { return enabled[0] || enabled[1] || enabled[2]; }
};

// the values of the HMask, SMask and BMask inputs at a pixel, which multiply the range coefficients
struct ComponentMaskScale
{
    float h = 1.f;
    float s = 1.f;
    float v = 1.f;
};

// the range coefficient that Output Alpha selects; for Source (which writes no coefficient), the hue
// coefficient, the default choice
static inline
float
outputAlphaCoeff(OutputAlphaEnum outputAlpha,
                 const RangeCoeffs& k)
{
    switch (outputAlpha) {
    case eOutputAlphaSource:
    case eOutputAlphaHue:
        return k.h;
    case eOutputAlphaSaturation:
        return k.s;
    case eOutputAlphaBrightness:
        return k.v;
    case eOutputAlphaHueSaturation:
        return (std::min)(k.h, k.s);
    case eOutputAlphaHueBrightness:
        return (std::min)(k.h, k.v);
    case eOutputAlphaSaturationBrightness:
        return (std::min)(k.s, k.v);
    case eOutputAlphaAll:
        break;
    }

    return k.all();
}

// Exponentiation by squaring
// works with positive or negative integer exponents
template<typename T>
T
ipow(T base,
     int exp)
{
    T result = T(1);

    if (exp >= 0) {
        while (exp) {
            if (exp & 1) {
                result *= base;
            }
            exp >>= 1;
            base *= base;
        }
    } else {
        exp = -exp;
        while (exp) {
            if (exp & 1) {
                result /= base;
            }
            exp >>= 1;
            base *= base;
        }
    }

    return result;
}

static double
ffloor(double val,
       int decimals)
{
    int p = ipow(10, decimals);

    return std::floor(val * p) / p;
}

static double
fround(double val,
       int decimals)
{
    int p = ipow(10, decimals);

    return std::floor(val * p + 0.5) / p;
}

static double
fceil(double val,
      int decimals)
{
    int p = ipow(10, decimals);

    return std::ceil(val * p) / p;
}

// returns:
// - 0 if outside of [h0, h1]
// - 0 at h0
// - 1 at h1
// - linear from h0 to h1
static inline
double
angleCoeff01(double h,
             double h0,
             double h1)
{
    assert(0 <= h0 && h0 <= 360 && 0 <= h1 && h1 <= 360); // not h, which may be NaN (see angleWithinRange())
    if ( h1 == (h0 + 360.) ) {
        // interval is the whole hue circle
        return 1.;
    }
    if ( !angleWithinRange(h, h0, h1) ) {
        return 0.;
    }
    if (h1 == h0) {
        return 1.;
    }
    if (h1 < h0) {
        h1 += 360;
        if (h < h0) {
            h += 360;
        }
    }
    assert(h0 <= h && h <= h1);

    return (h - h0) / (h1 - h0);
}

// returns:
// - 0 if outside of [h0, h1]
// - 1 at h0
// - 0 at h1
// - linear from h0 to h1
static inline
double
angleCoeff10(double h,
             double h0,
             double h1)
{
    assert(0 <= h0 && h0 <= 360 && 0 <= h1 && h1 <= 360); // not h, which may be NaN (see angleWithinRange())
    if ( !angleWithinRange(h, h0, h1) ) {
        return 0.;
    }
    if (h1 == h0) {
        return 1.;
    }
    if (h1 < h0) {
        h1 += 360;
        if (h < h0) {
            h += 360;
        }
    }
    assert(h0 <= h && h <= h1);

    return (h1 - h) / (h1 - h0);
}

class HSVToolProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    OutputAlphaEnum _outputAlpha;
    bool _outputAlphaInvert;
    bool _premult;
    int _premultChannel;
    bool _premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
    PremultRuleEnum _premultRule; // the (un)premult rule (ofxsMaskMix.h)
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)
    ComponentMasks _componentMasks;

public:

    HSVToolProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _outputAlpha(eOutputAlphaSource)
        , _outputAlphaInvert(false)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
        , _componentMasks()
        , _adjustsColor(false)
        , _clampBlack(true)
        , _clampWhite(true)
    {
        assert( angleWithinRange(0, 350, 10) );
        assert( angleWithinRange(0, 0, 10) );
        assert( !angleWithinRange(0, 5, 10) );
        assert( !angleWithinRange(0, 10, 350) );
        assert( angleWithinRange(0, 10, 0) );
        assert( angleWithinRange(0, 10, 5) );
        assert(normalizeAngle(-10) == 350);
        assert(normalizeAngle(-370) == 350);
        assert(normalizeAngle(-730) == 350);
        assert(normalizeAngle(370) == 10);
        assert(normalizeAngle(10) == 10);
        assert(normalizeAngle(730) == 10);
    }

    void setSrcImg(const Image *v) {_srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }


    void setPremultInvert(bool v) { _premultInvert = v; }

    void setPremultRule(PremultRuleEnum v) { _premultRule = v; }

    void setMaskClamp(MaskClampEnum v) { _maskClamp = v; }

    void doMasking(bool v) {_doMasking = v; }

    void setComponentMasks(const ComponentMasks& masks) { _componentMasks = masks; }

    void setOutputAlphaInvert(bool v) { _outputAlphaInvert = v; }

    void setValues(const HSVToolValues& values,
                   bool clampBlack,
                   bool clampWhite,
                   OutputAlphaEnum outputAlpha,
                   bool premult,
                   int premultChannel,
                   double mix)
    {
        _values = values;
        // set the intervals
        // the hue interval is from the right of h0 to the left of h1
        double h0 = _values.hueRange[0];
        double h1 = _values.hueRange[1];
        if ( h1 == (h0 + 360.) ) {
            // special case: select any hue (useful to rotate all colors)
            _values.hueRange[0] = 0.;
            _values.hueRange[1] = 360.;
            _values.hueFullRange = true;
            _values.hueFullRangeEnd = normalizeAngle(h1);
            if (!_values.rolloffWithFullRange) {
                _values.hueRolloff = 0.;
            }
            _values.hueRangeWithRolloff[0] = 0.;
            _values.hueRangeWithRolloff[1] = 360.;
            _values.hueMean = 0.;
        } else {
            h0 = normalizeAngle(h0);
            h1 = normalizeAngle(h1);
            if (h1 < h0) {
                std::swap(h0, h1);
            }
            // take the smallest of both angles
            if ( (h1 - h0) > 180. ) {
                std::swap(h0, h1);
            }
            assert (0 <= h0 && h0 <= 360 && 0 <= h1 && h1 <= 360);
            _values.hueRange[0] = h0;
            _values.hueRange[1] = h1;
            // set strict bounds on rolloff
            if (_values.hueRolloff < 0.) {
                _values.hueRolloff = 0.;
            } else if (_values.hueRolloff >= 180.) {
                _values.hueRolloff = 180.;
            }
            _values.hueRangeWithRolloff[0] = normalizeAngle(h0 - _values.hueRolloff);
            _values.hueRangeWithRolloff[1] = normalizeAngle(h1 + _values.hueRolloff);
            _values.hueMean = normalizeAngle(h0 + normalizeAngleSigned(h1 - h0) / 2);
        }
        if (_values.satRange[1] < _values.satRange[0]) {
            std::swap(_values.satRange[0], _values.satRange[1]);
        }
        if (_values.valRange[1] < _values.valRange[0]) {
            std::swap(_values.valRange[0], _values.valRange[1]);
        }
        _adjustsColor = _values.adjustsColor();
        _clampBlack = clampBlack;
        _clampWhite = clampWhite;
        _outputAlpha = outputAlpha;
        _premult = premult;
        _premultChannel = premultChannel;
        _mix = mix;
    } // setValues

    // returns the range coefficients of the pixel, multiplied by maskScale (the values of the HMask, SMask
    // and BMask inputs, 1 where the input is not used)
    RangeCoeffs hsvtool(float r,
                        float g,
                        float b,
                        const ComponentMaskScale& maskScale,
                        float *rout,
                        float *gout,
                        float *bout)
    {
        float h, s, v;
        RangeCoeffs k{};

        Color::rgb_to_hsv(r, g, b, &h, &s, &v);

        h *= 360. / OFXS_HUE_CIRCLE;
        const double h0 = _values.hueRange[0];
        const double h1 = _values.hueRange[1];
        const double h0mrolloff = _values.hueRangeWithRolloff[0];
        const double h1prolloff = _values.hueRangeWithRolloff[1];
        // the affected
        if (_values.hueFullRange && _values.rolloffWithFullRange) {
            // the hue from the end of the range, in [0, 360] (NaN stays NaN)
            double hFromEnd = h - _values.hueFullRangeEnd;
            if (hFromEnd < 0.) {
                hFromEnd += 360.;
            }
            k.h = (float)hueFullRangeCoeff(hFromEnd, _values.hueRolloff);
        } else if ( angleWithinRange(h, h0, h1) ) {
            k.h = 1.f;
        } else {
            double c0 = 0.;
            double c1 = 0.;
            // check if we are in the rolloff area
            if ( angleWithinRange(h, h0mrolloff, h0) ) {
                c0 = angleCoeff01(h, h0mrolloff, h0);
            }
            if ( angleWithinRange(h, h1, h1prolloff) ) {
                c1 = angleCoeff10(h, h1, h1prolloff);
            }
            k.h = (float)(std::max)(c0, c1);
        }
        const double s0 = _values.satRange[0];
        const double s1 = _values.satRange[1];
        const double s0mrolloff = s0 - _values.satRolloff;
        const double s1prolloff = s1 + _values.satRolloff;
        if (_values.satRolloff < 0.) {
            // a negative rolloff shrinks the range by its magnitude at both ends, without a fade (empty if it is
            // more than half of the range), as the reference does
            k.s = ( (s0mrolloff <= s) && (s <= s1prolloff) ) ? 1.f : 0.f;
        } else if ( (s0 <= s) && (s <= s1) ) {
            k.s = 1.f;
        } else if ( (s0mrolloff <= s) && (s <= s0) ) {
            k.s = (float)(s - s0mrolloff) / (float)_values.satRolloff;
        } else if ( (s1 <= s) && (s <= s1prolloff) ) {
            k.s = (float)(s1prolloff - s) / (float)_values.satRolloff;
        } else {
            k.s = 0.f;
        }
        const double v0 = _values.valRange[0];
        const double v1 = _values.valRange[1];
        const double v0mrolloff = v0 - _values.valRolloff;
        const double v1prolloff = v1 + _values.valRolloff;
        if (_values.valRolloff < 0.) {
            // a negative rolloff shrinks the range, as the saturation's
            k.v = ( (v0mrolloff <= v) && (v <= v1prolloff) ) ? 1.f : 0.f;
        } else if ( (v0 <= v) && (v <= v1) ) {
            k.v = 1.f;
        } else if ( (v0mrolloff <= v) && (v <= v0) ) {
            k.v = (float)(v - v0mrolloff) / (float)_values.valRolloff;
        } else if ( (v1 <= v) && (v <= v1prolloff) ) {
            k.v = (float)(v1prolloff - v) / (float)_values.valRolloff;
        } else {
            k.v = 0.f;
        }
        // a NaN h, s or v (from a NaN pixel) fails every range test above and gives a coefficient
        // of 0, so coeffAll is 0 and the pixel is left unchanged (NaN)
        const float coeffAll = k.all();
        // the masks scale the coefficients, but only the ranges select the pixels (coeffAll above): min(all)
        // stays 0 for an unselected pixel, even if a masked coefficient is negative
        k.selected = (coeffAll > 0.f);
        k.h *= maskScale.h;
        k.s *= maskScale.s;
        k.v *= maskScale.v;
        // the weight of the adjustments: the Output Alpha coefficient (version 2; the hue coefficient for
        // Source), or min(all) (version 1, which has no masks: coeffAll). Only the pixels within all three
        // ranges (coeffAll > 0) are adjusted.
        const float coeff = _values.weightByOutputAlpha ? outputAlphaCoeff(_outputAlpha, k) : k.all();
        // without adjustments, copy the pixel: the HSV round trip is not exact (isIdentity relies on this).
        // A selected pixel whose masked weight is 0 still goes through the round trip and the clamps of the
        // saturation and brightness, which matches the tests/nuke reference (a negative colour becomes black)
        if ( (coeffAll <= 0.) || !_adjustsColor ) {
            *rout = r;
            *gout = g;
            *bout = b;
        } else {
            //h += coeff * (float)_values.hueRotation;
            h += coeff * ( (float)_values.hueRotation + (_values.hueRotationGain - 1.) * normalizeAngleSigned(h - _values.hueMean) );
            if (_values.setSat) {
                // Set Saturation: from s (coeff 0) to satAdjust (coeff 1)
                s += coeff * ( (float)_values.satAdjust - s );
            } else {
                s += coeff * ( (float)_values.satAdjust + (_values.satAdjustGain - 1.) * (s - (s0 + s1) / 2) );
            }
            if (s < 0) {
                s = 0;
            }
            if (_values.setVal) {
                // Set Brightness: from v (coeff 0) to valAdjust (coeff 1)
                v += coeff * ( (float)_values.valAdjust - v );
            } else {
                v += coeff * ( (float)_values.valAdjust + (_values.valAdjustGain - 1.) * (v - (v0 + v1) / 2) );
            }
            if (_values.clampBrightness && (v < 0) ) {
                v = 0;
            }
            h *= OFXS_HUE_CIRCLE / 360.;
            Color::hsv_to_rgb(h, s, v, rout, gout, bout, true);
        }
        if (_clampBlack) {
            *rout = (std::max)(0.f, *rout);
            *gout = (std::max)(0.f, *gout);
            *bout = (std::max)(0.f, *bout);
        }
        if (_clampWhite) {
            *rout = (std::min)(1.f, *rout);
            *gout = (std::min)(1.f, *gout);
            *bout = (std::min)(1.f, *bout);
        }

        return k;
    } // hsvtool

private:
    HSVToolValues _values;
    bool _adjustsColor; // _values.adjustsColor()
    bool _clampBlack;
    bool _clampWhite;
};


template <class PIX, int nComponents, int maxValue>
class HSVToolProcessor
    : public HSVToolProcessorBase
{
public:
    HSVToolProcessor(ImageEffect &instance)
        : HSVToolProcessorBase(instance)
    {
    }

private:
    // the values of the HMask, SMask and BMask inputs at a pixel, 1 where they are not used: the alpha
    // sample as it is, not clamped, and finite (a NaN sample gives 0); 0 outside the image
    ComponentMaskScale componentMaskScale(int x,
                                          int y) const
    {
        ComponentMaskScale scale;
        if ( !_componentMasks.any() ) {
            return scale;
        }
        const std::array<float*, 3> coeffs = {&scale.h, &scale.s, &scale.v};
        for (int i = 0; i < 3; ++i) {
            if (!_componentMasks.enabled[i]) {
                continue;
            }
            const Image* img = _componentMasks.image[i];
            const PIX *maskPix = img ? static_cast<const PIX *>( img->getPixelAddress(x, y) ) : nullptr;
            const float value = maskPix ? finiteSampleToFloat<PIX, maxValue>(*maskPix) : 0.f;
            *coeffs[i] = _componentMasks.invert[i] ? 1.f - value : value;
        }

        return scale;
    }

public:

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(nComponents == 3 || nComponents == 4);
        assert(_dstImg);
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        // only premultiply output if keeping the source alpha
        const bool premultOut = _premult && (_outputAlpha == eOutputAlphaSource);
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert, _premultRule);
                const RangeCoeffs k = hsvtool(unpPix[0], unpPix[1], unpPix[2], componentMaskScale(x, y), &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                // keep the source alpha (replaced below if Output Alpha is not Source): ofxsPremultMaskMixPix
                // premultiplies by tmpPix[3] (with ePremultRuleReference, by the alpha of srcPix, the pixel that
                // was unpremultiplied, and writes it) and mixes it into the output alpha
                tmpPix[3] = unpPix[3];
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, premultOut, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        _maskClamp, MixClampEnum::eMixClamp, _premultRule);
                // if output alpha is not source alpha, set it to the right value
                if ( (nComponents == 4) && (_outputAlpha != eOutputAlphaSource) ) {
                    float a = outputAlphaCoeff(_outputAlpha, k);
                    if (_outputAlphaInvert) {
                        a = 1.f - a;
                    }
                    if (_doMasking) {
                        // the weight of the mask (after Invert Mask and Fringe, Mix not applied), clamped to [0, 1]
                        // with eMaskClampWeight; a non-finite float mask sample is made finite (NaN gives 0, +-inf
                        // gives +-FLT_MAX), so that the output alpha is finite (issue #220)
                        const float maskScale = ofxsMaskMixWeight<PIX, maxValue>(x, y, true, _maskImg, 1.f, _maskInvert, _maskFringe, _maskClamp);
                        a = (std::min)(a, maskScale);
                    }
                    // rounded for byte and short images (a is in [0,1] there: the masks are integer samples,
                    // or 1 minus one, or 1)
                    dstPix[3] = ofxsClampIfInt<PIX, maxValue>(maxValue * a, 0, maxValue);
                }

                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // multiThreadProcessImages
};

typedef struct HSVColor
{
    HSVColor() : h(0), s(0), v(0) {}

    double h, s, v;
} HSVColor;
typedef struct HSVColorF
{
    HSVColorF() : h(0), s(0), v(0) {}

    float h, s, v;
} HSVColorF;


class HueMeanProcessorBase
    : public ImageProcessor
{
protected:
    std::mutex _mutex; //< this is used so we can multi-thread the analysis and protect the shared results
    unsigned long _count;
    double _sumsinh, _sumcosh;

public:
    HueMeanProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _mutex()
        , _count(0)
        , _sumsinh(0.)
        , _sumcosh(0.)
    {
    }

    ~HueMeanProcessorBase()
    {
    }

    double getResult()
    {
        if (_count <= 0) {
            return 0;
        } else {
            double meansinh = _sumsinh / _count;
            double meancosh = _sumcosh / _count;

            // angle mean and sdev from https://en.wikipedia.org/wiki/Directional_statistics#Measures_of_location_and_spread
            return normalizeAngle(std::atan2(meansinh, meancosh) * 180 / OFXS_PI);
            //*huesdev = std::sqrt((std::max)(0., -std::log(meansinh*meansinh+meancosh*meancosh)))*180/OFXS_PI;
        }
    }

protected:
    void addResults(double sumsinh,
                    double sumcosh,
                    unsigned long count)
    {
        std::lock_guard<std::mutex> l(_mutex);
        _sumsinh += sumsinh;
        _sumcosh += sumcosh;
        _count += count;
    }
};

template <class PIX, int nComponents, int maxValue>
class HueMeanProcessor
    : public HueMeanProcessorBase
{
public:
    HueMeanProcessor(ImageEffect &instance)
        : HueMeanProcessorBase(instance)
    {
    }

    ~HueMeanProcessor()
    {
    }

private:

    void pixToHSV(const PIX *p,
                  HSVColorF* hsv)
    {
        if ( (nComponents == 4) || (nComponents == 3) ) {
            float r, g, b;
            r = p[0] / (float)maxValue;
            g = p[1] / (float)maxValue;
            b = p[2] / (float)maxValue;
            Color::rgb_to_hsv(r, g, b, &hsv->h, &hsv->s, &hsv->v);
            hsv->h *= 360 / OFXS_HUE_CIRCLE;
        } else {
            *hsv = HSVColorF();
        }
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        double sumsinh = 0.;
        double sumcosh = 0.;
        unsigned long count = 0;

        assert(_dstImg->getBounds().x1 <= procWindow.x1 && procWindow.y2 <= _dstImg->getBounds().y2 &&
               _dstImg->getBounds().y1 <= procWindow.y1 && procWindow.y2 <= _dstImg->getBounds().y2);
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            // partial sums to avoid underflows
            double sumsinhLine = 0.;
            double sumcoshLine = 0.;

            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                HSVColorF hsv;
                pixToHSV(dstPix, &hsv);
                if ( (hsv.s > MIN_SATURATION) && (hsv.v > MIN_VALUE) ) {
                    // only take into account pixels that really have a hue
                    sumsinhLine += std::sin(hsv.h * OFXS_PI / 180);
                    sumcoshLine += std::cos(hsv.h * OFXS_PI / 180);
                    ++count;
                }

                dstPix += nComponents;
            }
            sumsinh += sumsinhLine;
            sumcosh += sumcoshLine;
        }

        addResults(sumsinh, sumcosh, count);
    }
};

class HSVRangeProcessorBase
    : public ImageProcessor
{
protected:
    std::mutex _mutex; //< this is used so we can multi-thread the analysis and protect the shared results
    float _hmean;

private:
    float _dhmin; // -180..180
    float _dhmax; // -180..180
    float _smin;
    float _smax;
    float _vmin;
    float _vmax;

public:
    HSVRangeProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _mutex()
        , _hmean(0.f)
        , _dhmin(FLT_MAX)
        , _dhmax(-FLT_MAX)
        , _smin(FLT_MAX)
        , _smax(-FLT_MAX)
        , _vmin(FLT_MAX)
        , _vmax(-FLT_MAX)
    {
    }

    ~HSVRangeProcessorBase()
    {
    }

    void setHueMean(float hmean)
    {
        _hmean = hmean;
    }

    void getResults(HSVColor *hsvmin,
                    HSVColor *hsvmax)
    {
        if (_dhmax - _dhmin > 179.9) {
            // more than half circle, take the full circle
            hsvmin->h = 0.;
            hsvmax->h = 360.;
        } else {
            hsvmin->h = normalizeAngle(_hmean + _dhmin);
            hsvmax->h = normalizeAngle(_hmean + _dhmax);
        }
        hsvmin->s = _smin;
        hsvmax->s = _smax;
        hsvmin->v = _vmin;
        hsvmax->v = _vmax;
    }

protected:
    void addResults(const float dhmin,
                    const float dhmax,
                    const float smin,
                    const float smax,
                    const float vmin,
                    const float vmax)
    {
        std::lock_guard<std::mutex> l(_mutex);
        if (dhmin < _dhmin) { _dhmin = dhmin; }
        if (dhmax > _dhmax) { _dhmax = dhmax; }
        if (smin < _smin) { _smin = smin; }
        if (smax > _smax) { _smax = smax; }
        if (vmin < _vmin) { _vmin = vmin; }
        if (vmax > _vmax) { _vmax = vmax; }
    }
};

template <class PIX, int nComponents, int maxValue>
class HSVRangeProcessor
    : public HSVRangeProcessorBase
{
public:
    HSVRangeProcessor(ImageEffect &instance)
        : HSVRangeProcessorBase(instance)
    {
    }

    ~HSVRangeProcessor()
    {
    }

private:

    void pixToHSV(const PIX *p,
                  HSVColorF* hsv)
    {
        if ( (nComponents == 4) || (nComponents == 3) ) {
            float r, g, b;
            r = p[0] / (float)maxValue;
            g = p[1] / (float)maxValue;
            b = p[2] / (float)maxValue;
            Color::rgb_to_hsv(r, g, b, &hsv->h, &hsv->s, &hsv->v);
            hsv->h *= 360 / OFXS_HUE_CIRCLE;
        } else {
            *hsv = HSVColorF();
        }
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(_dstImg->getBounds().x1 <= procWindow.x1 && procWindow.y2 <= _dstImg->getBounds().y2 &&
               _dstImg->getBounds().y1 <= procWindow.y1 && procWindow.y2 <= _dstImg->getBounds().y2);
        float dhmin = 0.;
        float dhmax = 0.;
        float smin = FLT_MAX;
        float smax = -FLT_MAX;
        float vmin = FLT_MAX;
        float vmax = -FLT_MAX;
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                HSVColorF hsv;
                pixToHSV(dstPix, &hsv);
                if ( (hsv.s > MIN_SATURATION) && (hsv.v > MIN_VALUE) ) {
                    float dh = normalizeAngleSigned(hsv.h - _hmean); // relative angle with hmean
                    if (dh < dhmin) { dhmin = dh; }
                    if (dh > dhmax) { dhmax = dh; }
                }
                if (hsv.s < smin) { smin = hsv.s; }
                if (hsv.s > smax) { smax = hsv.s; }
                if (hsv.v < vmin) { vmin = hsv.v; }
                if (hsv.v > vmax) { vmax = hsv.v; }

                dstPix += nComponents;
            }
        }

        addResults(dhmin, dhmax, smin, smax, vmin, vmax);
    }
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class HSVToolPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    HSVToolPlugin(OfxImageEffectHandle handle,
                  unsigned majorVersion)
        : ImageEffect(handle)
        , _majorVersion(majorVersion)
        , _premultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) )
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) )
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _btmLeft(NULL)
        , _size(NULL)
        , _enableRectangle(NULL)
        , _setSrcFromRectangle(NULL)
        , _hiDPI(NULL)
        , _srcColor(NULL)
        , _dstColor(NULL)
        , _hueRange(NULL)
        , _hueRotation(NULL)
        , _hueRotationGain(NULL)
        , _hueRangeRolloff(NULL)
        , _hueMaskClip(NULL)
        , _hueMaskApply(NULL)
        , _hueMaskInvert(NULL)
        , _saturationRange(NULL)
        , _saturationAdjustment(NULL)
        , _saturationAdjustmentGain(NULL)
        , _saturationRangeRolloff(NULL)
        , _setSaturation(NULL)
        , _saturationMaskClip(NULL)
        , _saturationMaskApply(NULL)
        , _saturationMaskInvert(NULL)
        , _brightnessRange(NULL)
        , _brightnessAdjustment(NULL)
        , _brightnessAdjustmentGain(NULL)
        , _brightnessRangeRolloff(NULL)
        , _setBrightness(NULL)
        , _brightnessMaskClip(NULL)
        , _brightnessMaskApply(NULL)
        , _brightnessMaskInvert(NULL)
        , _clampBlack(NULL)
        , _clampWhite(NULL)
        , _outputAlpha(NULL)
        , _outputAlphaInvert(NULL)
        , _premult(NULL)
        , _premultChannel(NULL)
        , _premultInvert(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _maskFringe(NULL)
        , _premultChanged(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);

        _btmLeft = fetchDouble2DParam(kParamRectangleInteractBtmLeft);
        _size = fetchDouble2DParam(kParamRectangleInteractSize);
        _enableRectangle = fetchBooleanParam(kParamEnableRectangle);
        assert(_btmLeft && _size && _enableRectangle);
        _setSrcFromRectangle = fetchPushButtonParam(kParamSetSrcFromRectangle);
        assert(_setSrcFromRectangle);
        if ( paramExists(kParamHiDPI) ) {
            _hiDPI = fetchBooleanParam(kParamHiDPI);
            assert(_hiDPI);
        }
        _srcColor = fetchRGBParam(kParamSrcColor);
        _dstColor = fetchRGBParam(kParamDstColor);
        _hueRange = fetchDouble2DParam(kParamHueRange);
        _hueRotation = fetchDoubleParam(kParamHueRotation);
        _hueRotationGain = fetchDoubleParam(kParamHueRotationGain);
        _hueRangeRolloff = fetchDoubleParam(kParamHueRangeRolloff);
        _saturationRange = fetchDouble2DParam(kParamSaturationRange);
        _saturationAdjustment = fetchDoubleParam(kParamSaturationAdjustment);
        _saturationAdjustmentGain = fetchDoubleParam(kParamSaturationAdjustmentGain);
        _saturationRangeRolloff = fetchDoubleParam(kParamSaturationRangeRolloff);
        _setSaturation = fetchBooleanParam(kParamSetSaturation);
        assert(_setSaturation);
        _brightnessRange = fetchDouble2DParam(kParamBrightnessRange);
        _brightnessAdjustment = fetchDoubleParam(kParamBrightnessAdjustment);
        _brightnessAdjustmentGain = fetchDoubleParam(kParamBrightnessAdjustmentGain);
        _brightnessRangeRolloff = fetchDoubleParam(kParamBrightnessRangeRolloff);
        _setBrightness = fetchBooleanParam(kParamSetBrightness);
        assert(_setBrightness);
        if (_majorVersion >= kVersionComponentMasks) {
            _hueMaskClip = fetchClip(kClipHueMask);
            _hueMaskInvert = fetchBooleanParam(kParamHueMaskInvert);
            _saturationMaskClip = fetchClip(kClipSaturationMask);
            _saturationMaskInvert = fetchBooleanParam(kParamSaturationMaskInvert);
            _brightnessMaskClip = fetchClip(kClipBrightnessMask);
            _brightnessMaskInvert = fetchBooleanParam(kParamBrightnessMaskInvert);
            assert(_hueMaskClip && _hueMaskInvert && _saturationMaskClip && _saturationMaskInvert &&
                   _brightnessMaskClip && _brightnessMaskInvert);
            if ( paramExists(kParamHueMaskApply) ) {
                _hueMaskApply = fetchBooleanParam(kParamHueMaskApply);
                _saturationMaskApply = fetchBooleanParam(kParamSaturationMaskApply);
                _brightnessMaskApply = fetchBooleanParam(kParamBrightnessMaskApply);
                assert(_hueMaskApply && _saturationMaskApply && _brightnessMaskApply);
            }
        }
        assert(_srcColor && _dstColor &&
               _hueRange && _hueRotation && _hueRotationGain && _hueRangeRolloff &&
               _saturationRange && _saturationAdjustment && _saturationAdjustmentGain && _saturationRangeRolloff &&
               _brightnessRange && _brightnessAdjustment && _brightnessAdjustmentGain && _brightnessRangeRolloff);
        _clampBlack = fetchBooleanParam(kParamClampBlack);
        _clampWhite = fetchBooleanParam(kParamClampWhite);
        assert(_clampBlack && _clampWhite);
        _outputAlpha = fetchChoiceParam(kParamOutputAlpha);
        if (_majorVersion >= kVersionComponentMasks) {
            _outputAlphaInvert = fetchBooleanParam(kParamOutputAlphaInvert);
            assert(_outputAlphaInvert);
        }
        assert(_outputAlpha);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = ( paramExists(kParamPremultInvert) ? fetchBooleanParam(kParamPremultInvert) : NULL );
        assert(_premult && _premultChannel);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = ( paramExists(kParamMaskFringe) ? fetchBooleanParam(kParamMaskFringe) : NULL );
        assert(_mix && _maskInvert);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);


        // honor kParamDefaultsNormalised
        if ( paramExists(kParamDefaultsNormalised) ) {
            // Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
            // handle these ourselves!
            BooleanParam* param = fetchBooleanParam(kParamDefaultsNormalised);
            assert(param);
            bool normalised = param->getValue();
            if (normalised) {
                OfxPointD size = getProjectExtent();
                OfxPointD origin = getProjectOffset();
                OfxPointD p;
                // we must denormalise all parameters for which setDefaultCoordinateSystem(eCoordinatesNormalised) couldn't be done
                //EditBlock eb(*this, kParamDefaultsNormalised);
                p = _btmLeft->getValue();
                _btmLeft->setValue(p.x * size.x + origin.x, p.y * size.y + origin.y);
                p = _size->getValue();
                _size->setValue(p.x * size.x, p.y * size.y);
                param->setValue(false);
            }
        }

        // finally...
        syncPrivateData();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(HSVToolProcessorBase &, const RenderArguments &args);

    /* the hue, saturation and brightness parameters at time, as render() uses them */
    HSVToolValues getValuesAtTime(double time) const;

    /* which of the HMask, SMask and BMask inputs are used at time, and their Invert (none before version 2);
       the images are not fetched */
    ComponentMasks getComponentMasksAtTime(double time) const;

    // The Saturation or Brightness Adjustment that takes the value of the Src Color (from) to the one of
    // the Dst Color (to): the Dst value itself with Set Saturation or Set Brightness (setValue), the offset
    // otherwise.
    static double adjustmentTo(bool setValue,
                               SrcValue from,
                               DstValue to)
    {
        return setValue ? to.value : (to.value - from.value);
    }

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        // update visibility
        bool enableRectangle = _enableRectangle->getValue();
        _btmLeft->setIsSecretAndDisabled(!enableRectangle);
        _size->setIsSecretAndDisabled(!enableRectangle);
        _setSrcFromRectangle->setIsSecretAndDisabled(!enableRectangle);
        if (_hiDPI) {
            _hiDPI->setIsSecretAndDisabled(!enableRectangle);
        }
        _srcColor->setEnabled(!enableRectangle);
    }

    // compute computation window in srcImg
    bool computeWindow(const Image* srcImg,
                       const OfxPointD& renderScale,
                       double time, OfxRectI *analysisWindow);

    // update image statistics
    void setSrcFromRectangle(const Image* srcImg, double time, const OfxRectI& analysisWindow, const OfxPointD& rs);

    void setSrcFromRectangleProcess(HueMeanProcessorBase &huemeanprocessor, HSVRangeProcessorBase &rangeprocessor, const Image* srcImg, double /*time*/, const OfxRectI &analysisWindow, const OfxPointD& renderScale, double *hmean, HSVColor *hsvmin, HSVColor *hsvmax);

    template <class PIX, int nComponents, int maxValue>
    void setSrcFromRectangleComponentsDepth(const Image* srcImg,
                                            double time,
                                            const OfxRectI &analysisWindow,
                                            const OfxPointD& renderScale,
                                            double *hmean,
                                            HSVColor *hsvmin,
                                            HSVColor *hsvmax)
    {
        HueMeanProcessor<PIX, nComponents, maxValue> fred1(*this);
        HSVRangeProcessor<PIX, nComponents, maxValue> fred2(*this);
        setSrcFromRectangleProcess(fred1, fred2, srcImg, time, analysisWindow, renderScale, hmean, hsvmin, hsvmax);
    }

    template <int nComponents>
    void setSrcFromRectangleComponents(const Image* srcImg,
                                       double time,
                                       const OfxRectI &analysisWindow,
                                       const OfxPointD& renderScale,
                                       double *hmean,
                                       HSVColor *hsvmin,
                                       HSVColor *hsvmax)
    {
        BitDepthEnum srcBitDepth = srcImg->getPixelDepth();

        switch (srcBitDepth) {
        case eBitDepthUByte: {
            setSrcFromRectangleComponentsDepth<unsigned char, nComponents, 255>(srcImg, time, analysisWindow, renderScale, hmean, hsvmin, hsvmax);
            break;
        }
        case eBitDepthUShort: {
            setSrcFromRectangleComponentsDepth<unsigned short, nComponents, 65535>(srcImg, time, analysisWindow, renderScale, hmean, hsvmin, hsvmax);
            break;
        }
        case eBitDepthFloat: {
            setSrcFromRectangleComponentsDepth<float, nComponents, 1>(srcImg, time, analysisWindow, renderScale, hmean, hsvmin, hsvmax);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    const unsigned _majorVersion;
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    Double2DParam* _btmLeft;
    Double2DParam* _size;
    BooleanParam* _enableRectangle;
    PushButtonParam* _setSrcFromRectangle;
    BooleanParam* _hiDPI;
    RGBParam *_srcColor;
    RGBParam *_dstColor;
    Double2DParam *_hueRange;
    DoubleParam *_hueRotation;
    DoubleParam *_hueRotationGain;
    DoubleParam *_hueRangeRolloff;
    Clip *_hueMaskClip; // NULL before version 2
    BooleanParam *_hueMaskApply; // NULL before version 2, or if the host does not always connect mask clips
    BooleanParam *_hueMaskInvert; // NULL before version 2
    Double2DParam *_saturationRange;
    DoubleParam *_saturationAdjustment;
    DoubleParam *_saturationAdjustmentGain;
    DoubleParam *_saturationRangeRolloff;
    BooleanParam *_setSaturation;
    Clip *_saturationMaskClip; // NULL before version 2
    BooleanParam *_saturationMaskApply; // NULL before version 2, or if the host does not always connect mask clips
    BooleanParam *_saturationMaskInvert; // NULL before version 2
    Double2DParam *_brightnessRange;
    DoubleParam *_brightnessAdjustment;
    DoubleParam *_brightnessAdjustmentGain;
    DoubleParam *_brightnessRangeRolloff;
    BooleanParam *_setBrightness;
    Clip *_brightnessMaskClip; // NULL before version 2
    BooleanParam *_brightnessMaskApply; // NULL before version 2, or if the host does not always connect mask clips
    BooleanParam *_brightnessMaskInvert; // NULL before version 2
    BooleanParam *_clampBlack;
    BooleanParam *_clampWhite;
    ChoiceParam *_outputAlpha;
    BooleanParam *_outputAlphaInvert; // NULL before version 2
    BooleanParam *_premult;
    ChoiceParam *_premultChannel;
    BooleanParam *_premultInvert; // NULL if there is none (kParamPremultInvert is opt-in)
    DoubleParam *_mix;
    BooleanParam *_maskApply;
    BooleanParam *_maskInvert;
    BooleanParam *_maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    BooleanParam* _premultChanged; // set to true the first time the user connects src
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

HSVToolValues
HSVToolPlugin::getValuesAtTime(double time) const
{
    HSVToolValues values;
    _hueRange->getValueAtTime(time, values.hueRange[0], values.hueRange[1]);
    values.hueRangeWithRolloff[0] = values.hueRangeWithRolloff[1] = 0; // set in setValues()
    values.hueRotation = _hueRotation->getValueAtTime(time);
    values.hueRotationGain = _hueRotationGain->getValueAtTime(time);
    values.hueMean = 0; // set in setValues()
    values.hueRolloff = _hueRangeRolloff->getValueAtTime(time);
    _saturationRange->getValueAtTime(time, values.satRange[0], values.satRange[1]);
    values.satAdjust = _saturationAdjustment->getValueAtTime(time);
    values.satAdjustGain = _saturationAdjustmentGain->getValueAtTime(time);
    values.satRolloff = _saturationRangeRolloff->getValueAtTime(time);
    values.setSat = _setSaturation->getValueAtTime(time);
    _brightnessRange->getValueAtTime(time, values.valRange[0], values.valRange[1]);
    values.valAdjust = _brightnessAdjustment->getValueAtTime(time);
    values.valAdjustGain = _brightnessAdjustmentGain->getValueAtTime(time);
    values.valRolloff = _brightnessRangeRolloff->getValueAtTime(time);
    values.setVal = _setBrightness->getValueAtTime(time);
    values.weightByOutputAlpha = (_majorVersion >= kVersionOutputAlphaWeight);
    // Set Brightness (new in version 1.1) always clamps; the offset clamps from version 2 on
    values.clampBrightness = values.setVal || (_majorVersion >= kVersionOutputAlphaWeight);
    values.rolloffWithFullRange = (_majorVersion >= kVersionOutputAlphaWeight);

    return values;
}

ComponentMasks
HSVToolPlugin::getComponentMasksAtTime(double time) const
{
    ComponentMasks masks;
    if (_majorVersion < kVersionComponentMasks) {
        return masks;
    }
    Clip* const clips[3] = {_hueMaskClip, _saturationMaskClip, _brightnessMaskClip};
    BooleanParam* const applies[3] = {_hueMaskApply, _saturationMaskApply, _brightnessMaskApply};
    BooleanParam* const inverts[3] = {_hueMaskInvert, _saturationMaskInvert, _brightnessMaskInvert};
    for (int i = 0; i < 3; ++i) {
        masks.enabled[i] = ( !applies[i] || applies[i]->getValueAtTime(time) ) && clips[i]->isConnected();
        masks.invert[i] = inverts[i]->getValueAtTime(time);
    }

    return masks;
}

/* set up and run a processor */
void
HSVToolPlugin::setupAndProcess(HSVToolProcessorBase &processor,
                               const RenderArguments &args)
{
    const double time = args.time;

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

    OutputAlphaEnum outputAlpha = (OutputAlphaEnum)_outputAlpha->getValueAtTime(time);
    if (outputAlpha != eOutputAlphaSource) {
        if (dstComponents != ePixelComponentRGBA) {
            setPersistentMessage(Message::eMessageError, "", "OFX Host dit not take into account output components");
            throwSuiteStatusException(kOfxStatErrImageFormat);

            return;
        }
    }

    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                    _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        // set the components of _dstClip
        if ( (srcBitDepth != dstBitDepth) || ( (outputAlpha == eOutputAlphaSource) && (srcComponents != dstComponents) ) ) {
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

    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setPremultInvert( (_premultInvert && _premultInvert->getValueAtTime(args.time)) );
    processor.setPremultRule(_premultRule);
    processor.setMaskClamp(_maskClamp);
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    const HSVToolValues values = getValuesAtTime(time);

    bool clampBlack, clampWhite;
    _clampBlack->getValueAtTime(time, clampBlack);
    _clampWhite->getValueAtTime(time, clampWhite);

    bool premult;
    int premultChannel;
    _premult->getValueAtTime(time, premult);
    _premultChannel->getValueAtTime(time, premultChannel);
    double mix;
    _mix->getValueAtTime(time, mix);

    processor.setValues(values, clampBlack, clampWhite, outputAlpha, premult, premultChannel, mix);
    // the HMask, SMask and BMask images, owned here until the processing ends
    ComponentMasks componentMasks = getComponentMasksAtTime(time);
    std::array<auto_ptr<const Image>, 3> componentMaskImages;
    if ( componentMasks.any() ) {
        Clip* const clips[3] = {_hueMaskClip, _saturationMaskClip, _brightnessMaskClip};
        for (int i = 0; i < 3; ++i) {
            if (componentMasks.enabled[i]) {
                componentMaskImages[i].reset( clips[i]->fetchImage(time) );
                if ( componentMaskImages[i].get() ) {
                    checkBadRenderScaleOrField(componentMaskImages[i], args);
                    if ( (componentMaskImages[i]->getPixelDepth() != dstBitDepth) ||
                         (componentMaskImages[i]->getPixelComponents() != ePixelComponentAlpha) ) {
                        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
                        throwSuiteStatusException(kOfxStatFailed);
                    }
                }
                componentMasks.image[i] = componentMaskImages[i].get();
            }
        }
    }
    processor.setComponentMasks(componentMasks);
    processor.setOutputAlphaInvert( _outputAlphaInvert && _outputAlphaInvert->getValueAtTime(time) );
    processor.process();
} // HSVToolPlugin::setupAndProcess

// the overridden render function
void
HSVToolPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(dstComponents == ePixelComponentRGB || dstComponents == ePixelComponentRGBA);
    if (dstComponents == ePixelComponentRGBA) {
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            HSVToolProcessor<unsigned char, 4, 255> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            HSVToolProcessor<unsigned short, 4, 65535> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            HSVToolProcessor<float, 4, 1> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    } else {
        assert(dstComponents == ePixelComponentRGB);
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            HSVToolProcessor<unsigned char, 3, 255> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            HSVToolProcessor<unsigned short, 3, 65535> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            HSVToolProcessor<float, 3, 1> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // HSVToolPlugin::render

bool
HSVToolPlugin::isIdentity(const IsIdentityArguments &args,
                          Clip * &identityClip,
                          double & /*identityTime*/
                          , int& /*view*/, std::string& /*plane*/)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return false;
    }
    const double time = args.time;

    // With an Output Alpha other than Source, render() sets the alpha of RGBA images to the range
    // coefficient (also where mix or the mask is 0), and the output is unpremultiplied: this is not
    // the source alpha, whatever the ranges.
    const OutputAlphaEnum outputAlpha = (OutputAlphaEnum)_outputAlpha->getValueAtTime(time);
    if ( (outputAlpha != eOutputAlphaSource) && (_dstClip->getPixelComponents() == ePixelComponentRGBA) ) {
        return false;
    }

    // From here on, render() keeps the source alpha, and the output is the source where mix or the
    // mask is 0.
    const double mix = _mix->getValueAtTime(time);
    if (ofxsMixClamped(mix, MixClampEnum::eMixClamp) == 0.) {
        identityClip = _srcClip;

        return true;
    }

    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        // the mask is 0 in the render window
        identityClip = _srcClip;

        return true;
    }

    // render() clamps the (unpremultiplied) colours. Byte and short samples are in [0,1], and so are
    // their unpremultiplied values, except above 1 where a colour exceeds its alpha: only clamping
    // float images, or Clamp White with Premultiply on, may change them.
    const bool floatImage = (_srcClip->getPixelDepth() == eBitDepthFloat);
    const bool clampBlack = _clampBlack->getValueAtTime(time);
    const bool clampWhite = _clampWhite->getValueAtTime(time);
    const bool premult = _premult->getValueAtTime(time);
    if ( (clampBlack && floatImage) || ( clampWhite && (floatImage || premult) ) ) {
        return false;
    }

    // Without adjustments, hsvtool() copies every pixel (the range coefficients do not matter). With
    // Premultiply, the unpremultiply/premultiply round trip is taken as a copy, as in the other masked
    // plug-ins: it differs only by rounding, where alpha is 0 but the colour is not (which is not a
    // premultiplied colour), and, in version 1, where 0 < alpha <= FLT_EPSILON (ofxsUnPremult does not
    // unpremultiply there, but the colour is premultiplied again).
    if ( !getValuesAtTime(time).adjustsColor() ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
} // HSVToolPlugin::isIdentity

bool
HSVToolPlugin::computeWindow(const Image* srcImg,
                             const OfxPointD& renderScale,
                             double time,
                             OfxRectI *analysisWindow)
{
    OfxRectD regionOfInterest;
    bool enableRectangle = _enableRectangle->getValueAtTime(time);

    if (!enableRectangle && _srcClip) {
        return false; // no analysis in this case
        /*
           // use the src region of definition as rectangle, but avoid infinite rectangle
           regionOfInterest = _srcClip->getRegionOfDefinition(time);
           OfxPointD size = getProjectSize();
           OfxPointD offset = getProjectOffset();
           if (regionOfInterest.x1 <= kOfxFlagInfiniteMin) {
            regionOfInterest.x1 = offset.x;
           }
           if (regionOfInterest.x2 >= kOfxFlagInfiniteMax) {
            regionOfInterest.x2 = offset.x + size.x;
           }
           if (regionOfInterest.y1 <= kOfxFlagInfiniteMin) {
            regionOfInterest.y1 = offset.y;
           }
           if (regionOfInterest.y2 >= kOfxFlagInfiniteMax) {
            regionOfInterest.y2 = offset.y + size.y;
           }
         */
    } else {
        _btmLeft->getValueAtTime(time, regionOfInterest.x1, regionOfInterest.y1);
        _size->getValueAtTime(time, regionOfInterest.x2, regionOfInterest.y2);
        regionOfInterest.x2 += regionOfInterest.x1;
        regionOfInterest.y2 += regionOfInterest.y1;
    }
    Coords::toPixelEnclosing(regionOfInterest,
                             renderScale,
                             srcImg->getPixelAspectRatio(),
                             analysisWindow);

    return Coords::rectIntersection(*analysisWindow, srcImg->getBounds(), analysisWindow);
}

void
HSVToolPlugin::setSrcFromRectangle(const Image* srcImg,
                                   double time,
                                   const OfxRectI &analysisWindow,
                                   const OfxPointD& rs)
{
    double hmean = 0.;
    HSVColor hsvmin, hsvmax;
    PixelComponentEnum srcComponents  = srcImg->getPixelComponents();

    assert(srcComponents == ePixelComponentAlpha || srcComponents == ePixelComponentRGB || srcComponents == ePixelComponentRGBA);
    if (srcComponents == ePixelComponentAlpha) {
        setSrcFromRectangleComponents<1>(srcImg, time, analysisWindow, rs, &hmean, &hsvmin, &hsvmax);
    } else if (srcComponents == ePixelComponentRGBA) {
        setSrcFromRectangleComponents<4>(srcImg, time, analysisWindow, rs, &hmean, &hsvmin, &hsvmax);
    } else if (srcComponents == ePixelComponentRGB) {
        setSrcFromRectangleComponents<3>(srcImg, time, analysisWindow, rs, &hmean, &hsvmin, &hsvmax);
    } else {
        // coverity[dead_error_line]
        throwSuiteStatusException(kOfxStatErrUnsupported);

        return;
    }

    if ( abort() ) {
        return;
    }

    float h = normalizeAngle(hmean);
    float s = (hsvmin.s + hsvmax.s) / 2;
    float v = (hsvmin.v + hsvmax.v) / 2;
    float r = 0.f;
    float g = 0.f;
    float b = 0.f;
    Color::hsv_to_rgb(h * OFXS_HUE_CIRCLE / 360., s, v, &r, &g, &b, true);
    double tor, tog, tob;
    _dstColor->getValueAtTime(time, tor, tog, tob);
    float toh, tos, tov;
    Color::rgb_to_hsv( (float)tor, (float)tog, (float)tob, &toh, &tos, &tov );
    double dh = normalizeAngleSigned(toh * 360. / OFXS_HUE_CIRCLE - h);
    // range is from mean+sdev*(GAUSSIAN_RANGE-GAUSSIAN_ROLLOFF) to mean+sdev*(GAUSSIAN_RANGE+GAUSSIAN_ROLLOFF)
    EditBlock eb(*this, "setSrcFromRectangle");
    _srcColor->setValue( fround(r, 4), fround(g, 4), fround(b, 4) );
    _hueRange->setValue( ffloor(hsvmin.h, 2), fceil(hsvmax.h, 2) );
    double hrange = hsvmax.h - hsvmin.h;
    if (hrange < 0) {
        hrange += 360.;
    }
    double hrolloff = (std::min)(hrange * DEFAULT_RECTANGLE_ROLLOFF, (360 - hrange) / 2);
    _hueRangeRolloff->setValue( ffloor(hrolloff, 2) );
    if (tov != 0.) { // no need to rotate if target color is black
        _hueRotation->setValue( fround(dh, 2) );
    }
    _saturationRange->setValue( ffloor(hsvmin.s, 4), fceil(hsvmax.s, 4) );
    _saturationRangeRolloff->setValue( ffloor( (hsvmax.s - hsvmin.s) * DEFAULT_RECTANGLE_ROLLOFF, 4 ) );
    if (tov != 0.) { // no need to adjust saturation if target color is black
        _saturationAdjustment->setValue( fround(adjustmentTo( _setSaturation->getValueAtTime(time), SrcValue{s}, DstValue{tos} ), 4) );
    }
    _brightnessRange->setValue( ffloor(hsvmin.v, 4), fceil(hsvmax.v, 4) );
    _brightnessRangeRolloff->setValue( ffloor( (hsvmax.v - hsvmin.v) * DEFAULT_RECTANGLE_ROLLOFF, 4 ) );
    _brightnessAdjustment->setValue( fround(adjustmentTo( _setBrightness->getValueAtTime(time), SrcValue{v}, DstValue{tov} ), 4) );
} // HSVToolPlugin::setSrcFromRectangle

/* set up and run a processor */
void
HSVToolPlugin::setSrcFromRectangleProcess(HueMeanProcessorBase &huemeanprocessor,
                                          HSVRangeProcessorBase &hsvrangeprocessor,
                                          const Image* srcImg,
                                          double /*time*/,
                                          const OfxRectI &analysisWindow,
                                          const OfxPointD& renderScale,
                                          double *hmean,
                                          HSVColor *hsvmin,
                                          HSVColor *hsvmax)
{
    // set the images
    huemeanprocessor.setDstImg( const_cast<Image*>(srcImg) ); // not a bug: we only set dst

    // set the render window
    huemeanprocessor.setRenderWindow(analysisWindow, renderScale);

    // Call the base class process member, this will call the derived templated process code
    huemeanprocessor.process();

    if ( abort() ) {
        return;
    }

    *hmean = huemeanprocessor.getResult();

    // set the images
    hsvrangeprocessor.setDstImg( const_cast<Image*>(srcImg) ); // not a bug: we only set dst

    // set the render window
    hsvrangeprocessor.setRenderWindow(analysisWindow, renderScale);
    hsvrangeprocessor.setHueMean(*hmean);


    // Call the base class process member, this will call the derived templated process code
    hsvrangeprocessor.process();

    if ( abort() ) {
        return;
    }
    hsvrangeprocessor.getResults(hsvmin, hsvmax);
}

void
HSVToolPlugin::changedParam(const InstanceChangedArgs &args,
                            const std::string &paramName)
{
    const double time = args.time;

    if ( (paramName == kParamSrcColor) && (args.reason == eChangeUserEdit) ) {
        // - when setting srcColor: compute hueRange, satRange, valRange (as empty ranges), set rolloffs to (50,0.3,0.3)
        double r, g, b;
        _srcColor->getValueAtTime(time, r, g, b);
        float h, s, v;
        Color::rgb_to_hsv( (float)r, (float)g, (float)b, &h, &s, &v );
        h *= 360. / OFXS_HUE_CIRCLE;
        double tor, tog, tob;
        _dstColor->getValueAtTime(time, tor, tog, tob);
        float toh, tos, tov;
        Color::rgb_to_hsv( (float)tor, (float)tog, (float)tob, &toh, &tos, &tov );
        toh *= 360. / OFXS_HUE_CIRCLE;
        double dh = normalizeAngleSigned(toh - h);
        EditBlock eb(*this, "setSrc");
        _hueRange->setValue(h, h);
        _hueRangeRolloff->setValue(50.);
        if (tov != 0.) { // no need to rotate if target color is black
            _hueRotation->setValue(dh);
        }
        _saturationRange->setValue(s, s);
        _saturationRangeRolloff->setValue(0.3);
        if (tov != 0.) { // no need to adjust saturation if target color is black
            _saturationAdjustment->setValue( adjustmentTo( _setSaturation->getValueAtTime(time), SrcValue{s}, DstValue{tos} ) );
        }
        _brightnessRange->setValue(v, v);
        _brightnessRangeRolloff->setValue(0.3);
        _brightnessAdjustment->setValue( adjustmentTo( _setBrightness->getValueAtTime(time), SrcValue{v}, DstValue{tov} ) );
    } else if (paramName == kParamEnableRectangle) {
        // update visibility
        bool enableRectangle = _enableRectangle->getValueAtTime(time);
        _btmLeft->setIsSecretAndDisabled(!enableRectangle);
        _size->setIsSecretAndDisabled(!enableRectangle);
        _setSrcFromRectangle->setIsSecretAndDisabled(!enableRectangle);
        _srcColor->setEnabled(!enableRectangle);
    } else if ( (paramName == kParamSetSrcFromRectangle) && (args.reason == eChangeUserEdit) ) {
        auto_ptr<Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                  _srcClip->fetchImage(args.time) : 0 );
        if ( src.get() ) {
            checkBadRenderScale(src, args);
            OfxRectI analysisWindow;
            bool intersect = computeWindow(src.get(), args.renderScale, args.time, &analysisWindow);
            if (intersect) {
                InAnalysisScope inAnalysis(*this); // restored on exit or exception (issue #237)
                setSrcFromRectangle(src.get(), args.time, analysisWindow, args.renderScale);
            }
        }
    } else if ( (paramName == kParamDstColor) && (args.reason == eChangeUserEdit) ) {
        // - when setting dstColor: compute hueRotation, satAdjust and valAdjust
        double r, g, b;
        _srcColor->getValueAtTime(time, r, g, b);
        float h, s, v;
        Color::rgb_to_hsv( (float)r, (float)g, (float)b, &h, &s, &v );
        h *= 360. / OFXS_HUE_CIRCLE;
        double tor, tog, tob;
        _dstColor->getValueAtTime(time, tor, tog, tob);
        float toh, tos, tov;
        Color::rgb_to_hsv( (float)tor, (float)tog, (float)tob, &toh, &tos, &tov );
        toh *= 360. / OFXS_HUE_CIRCLE;
        double dh = normalizeAngleSigned(toh - h);
        EditBlock eb(*this, "setDst");
        if (tov != 0.) { // no need to adjust hue or saturation if target color is black
            _hueRotation->setValue(dh);
            _saturationAdjustment->setValue( adjustmentTo( _setSaturation->getValueAtTime(time), SrcValue{s}, DstValue{tos} ) );
        }
        _brightnessAdjustment->setValue( adjustmentTo( _setBrightness->getValueAtTime(time), SrcValue{v}, DstValue{tov} ) );
    } else if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        _premultChanged->setValue(true);
    }
} // HSVToolPlugin::changedParam

void
HSVToolPlugin::changedClip(const InstanceChangedArgs &args,
                           const std::string &clipName)
{
    ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
}

/* Override the clip preferences */
void
HSVToolPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // set the components of _dstClip
    OutputAlphaEnum outputAlpha = (OutputAlphaEnum)_outputAlpha->getValue();

    if (outputAlpha != eOutputAlphaSource) {
        // output must be RGBA, output image is unpremult
        if (getContext() == eContextGeneral) {
            // in the filter and paint contexts, the clip components cannot be changed: Output has
            // the components of Source, which is RGBA (see describeInContext)
            clipPreferences.setClipComponents(*_dstClip, ePixelComponentRGBA);
            clipPreferences.setClipComponents(*_srcClip, ePixelComponentRGBA);
        }
        clipPreferences.setOutputPremultiplication(eImageUnPreMultiplied);
    }
}

class HSVToolInteract
    : public RectangleInteract
{
public:

    HSVToolInteract(OfxInteractHandle handle,
                    ImageEffect* effect)
        : RectangleInteract(handle, effect)
        , _enableRectangle(NULL)
    {
        _enableRectangle = effect->fetchBooleanParam(kParamEnableRectangle);
        addParamToSlaveTo(_enableRectangle);
    }

private:

    // overridden functions from Interact to do things
    virtual bool draw(const DrawArgs &args) OVERRIDE FINAL
    {
        bool enableRectangle = _enableRectangle->getValueAtTime(args.time);

        if (enableRectangle) {
            return RectangleInteract::draw(args);
        }

        return false;
    }

    virtual bool penMotion(const PenArgs &args) OVERRIDE FINAL
    {
        bool enableRectangle = _enableRectangle->getValueAtTime(args.time);

        if (enableRectangle) {
            return RectangleInteract::penMotion(args);
        }
        // the rectangle is hidden: give the cursor back, or a resize cursor could stick
        releaseCursor();

        return false;
    }

    virtual bool penDown(const PenArgs &args) OVERRIDE FINAL
    {
        bool enableRectangle = _enableRectangle->getValueAtTime(args.time);

        if (enableRectangle) {
            return RectangleInteract::penDown(args);
        }

        return false;
    }

    virtual bool penUp(const PenArgs &args) OVERRIDE FINAL
    {
        bool enableRectangle = _enableRectangle->getValueAtTime(args.time);

        if (enableRectangle) {
            return RectangleInteract::penUp(args);
        }
        // the rectangle was turned off during the drag (if any): abandon it
        abandonDrag();

        return false;
    }

    //virtual bool keyDown(const KeyArgs &args) OVERRIDE;
    //virtual bool keyUp(const KeyArgs & args) OVERRIDE;
    //virtual void loseFocus(const FocusArgs &args) OVERRIDE FINAL;


    BooleanParam* _enableRectangle;
};

class HSVToolOverlayDescriptor
    : public DefaultEffectOverlayDescriptorV2<HSVToolOverlayDescriptor, HSVToolInteract>
{
};

mDeclarePluginFactoryVersioned(HSVToolPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
HSVToolPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(majorVersion >= kVersionComponentMasks ? kPluginDescription kPluginDescriptionMasks kParamPremultAutoDescription : kPluginDescription kParamPremultAutoDescription);
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    ofxsSetOverlayInteractDescriptorV2(desc, new HSVToolOverlayDescriptor);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentRGBA);
#endif
}

// The Invert of the HMask, SMask or BMask input (and, on hosts that always connect the mask clips, whether
// the input is used), the last parameters of their group, in the reference param order
// (tests/nuke/test_param_order.py, issues #293 and #495)
static void
describeComponentMask(ImageEffectDescriptor &desc,
                      PageParamDescriptor *page,
                      GroupParamDescriptor *group,
                      const char* applyName,
                      const char* applyLabel,
                      const char* applyHint,
                      const char* invertName,
                      const char* invertLabel,
                      const char* invertHint)
{
    if ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) ) {
        BooleanParamDescriptor *param = desc.defineBooleanParam(applyName);
        param->setLabel(applyLabel);
        param->setHint(applyHint);
        param->setDefault(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(invertName);
        param->setLabel(invertLabel);
        param->setHint(invertHint);
        param->setDefault(false);
        param->setAnimates(true);
        param->setLayoutHint(eLayoutHintDivider); // last parameter in the group
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

template<unsigned int majorVersion>
void
HSVToolPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                      ContextEnum context)
{
    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    if (context == eContextGeneral) {
        // The Output Alpha parameter needs an RGBA Output. In the filter and paint contexts, "a plugin
        // cannot change the component type of the Output clip, it will always be the same as the
        // Source clip" (ofxImageEffectContexts.rst): Source is RGBA there, and the host maps an RGB
        // input to RGBA ("it must map the clip to RGBA in a manner that is transparent to the
        // plugin", ofxClipPreferences.rst).
        srcClip->addSupportedComponent(ePixelComponentRGB);
    }
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    if (majorVersion >= kVersionComponentMasks) {
        // the HMask, SMask and BMask inputs, after the existing clips
        const char* const names[3] = {kClipHueMask, kClipSaturationMask, kClipBrightnessMask};
        const char* const hints[3] = {kClipHueMaskHint, kClipSaturationMaskHint, kClipBrightnessMaskHint};
        for (int i = 0; i < 3; ++i) {
            ClipDescriptor *clip = desc.defineClip(names[i]);
            clip->setHint(hints[i]);
            clip->addSupportedComponent(ePixelComponentAlpha);
            clip->setTemporalClipAccess(false);
            clip->setOptional(true);
            clip->setSupportsTiles(kSupportsTiles);
            clip->setIsMask(true);
        }
    }

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    {
        GroupParamDescriptor *group = desc.defineGroupParam(kGroupColorReplacement);
        if (group) {
            group->setLabel(kGroupColorReplacementLabel);
            group->setHint(kGroupColorReplacementHint);
            group->setEnabled(true);
            if (page) {
                page->addChild(*group);
            }
        }

        // enableRectangle
        {
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamEnableRectangle);
            param->setLabel(kParamEnableRectangleLabel);
            param->setHint(kParamEnableRectangleHint);
            param->setDefault(false);
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }

        // btmLeft
        {
            Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractBtmLeft);
            param->setLabel(kParamRectangleInteractBtmLeftLabel);
            param->setDoubleType(eDoubleTypeXYAbsolute);
            if ( param->supportsDefaultCoordinateSystem() ) {
                param->setDefaultCoordinateSystem(eCoordinatesNormalised); // no need of kParamDefaultsNormalised
            } else {
                gHostSupportsDefaultCoordinateSystem = false; // no multithread here, see kParamDefaultsNormalised
            }
            param->setDefault(0.25, 0.25);
            param->setDisplayRange(0, 0, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
            param->setIncrement(1.);
            param->setHint(kParamRectangleInteractBtmLeftHint);
            param->setDigits(0);
            param->setEvaluateOnChange(false);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }

        // size
        {
            Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractSize);
            param->setLabel(kParamRectangleInteractSizeLabel);
            param->setDoubleType(eDoubleTypeXY);
            if ( param->supportsDefaultCoordinateSystem() ) {
                param->setDefaultCoordinateSystem(eCoordinatesNormalised); // no need of kParamDefaultsNormalised
            } else {
                gHostSupportsDefaultCoordinateSystem = false; // no multithread here, see kParamDefaultsNormalised
            }
            param->setDefault(0.5, 0.5);
            param->setRange(0., 0., DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0, 0, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
            param->setIncrement(1.);
            param->setDimensionLabels(kParamRectangleInteractSizeDim1, kParamRectangleInteractSizeDim2);
            param->setHint(kParamRectangleInteractSizeHint);
            param->setDigits(0);
            param->setEvaluateOnChange(false);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }

        // HiDPI
        hiDPIDescribeParams(desc, group, page);

        {
            PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamSetSrcFromRectangle);
            param->setLabel(kParamSetSrcFromRectangleLabel);
            param->setHint(kParamSetSrcFromRectangleHint);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            RGBParamDescriptor *param = desc.defineRGBParam(kParamSrcColor);
            param->setLabel(kParamSrcColorLabel);
            param->setHint(kParamSrcColorHint);
            param->setEvaluateOnChange(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            RGBParamDescriptor *param = desc.defineRGBParam(kParamDstColor);
            param->setLabel(kParamDstColorLabel);
            param->setHint(kParamDstColorHint);
            param->setEvaluateOnChange(false);
            param->setLayoutHint(eLayoutHintDivider); // last parameter in the group
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }

    {
        GroupParamDescriptor *group = desc.defineGroupParam(kGroupHue);
        if (group) {
            group->setLabel(kGroupHueLabel);
            group->setHint(kGroupHueHint);
            group->setEnabled(true);
            if (page) {
                page->addChild(*group);
            }
        }

        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamHueRange);
            param->setLabel(kParamHueRangeLabel);
            param->setHint(kParamHueRangeHint);
            param->setDimensionLabels("", ""); // the two values have the same meaning (they just define a range)
            param->setDefault(0., 360.);
            param->setDisplayRange(0., 0., 360., 360.);
            param->setDoubleType(eDoubleTypeAngle);
            param->setUseHostNativeOverlayHandle(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamHueRotation);
            param->setLabel(kParamHueRotationLabel);
            param->setHint(kParamHueRotationHint);
            param->setDisplayRange(-180., 180.);
            param->setDoubleType(eDoubleTypeAngle);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamHueRotationGain);
            param->setLabel(kParamHueRotationGainLabel);
            param->setHint(kParamHueRotationGainHint);
            param->setDisplayRange(0., 2.);
            param->setDefault(1.);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamHueRangeRolloff);
            param->setLabel(kParamHueRangeRolloffLabel);
            param->setHint( (majorVersion >= kVersionOutputAlphaWeight) ?
                            kParamHueRangeRolloffHint kParamHueRangeRolloffHintFullRange : kParamHueRangeRolloffHint );
            param->setRange(-DBL_MAX, DBL_MAX);
            param->setDisplayRange(0., 180.);
            param->setDoubleType(eDoubleTypeAngle);
            if (majorVersion < kVersionComponentMasks) {
                param->setLayoutHint(eLayoutHintDivider); // last parameter in the group
            }
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        if (majorVersion >= kVersionComponentMasks) {
            describeComponentMask(desc, page, group, kParamHueMaskApply, kParamHueMaskApplyLabel, kParamHueMaskApplyHint,
                                  kParamHueMaskInvert, kParamHueMaskInvertLabel, kParamHueMaskInvertHint);
        }
    }

    {
        GroupParamDescriptor *group = desc.defineGroupParam(kGroupSaturation);
        if (group) {
            group->setLabel(kGroupSaturationLabel);
            group->setHint(kGroupSaturationHint);
            group->setEnabled(true);
            if (page) {
                page->addChild(*group);
            }
        }

        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamSaturationRange);
            param->setLabel(kParamSaturationRangeLabel);
            param->setHint(kParamSaturationRangeHint);
            param->setDimensionLabels("", ""); // the two values have the same meaning (they just define a range)
            param->setDefault(0., 1.);
            param->setDoubleType(eDoubleTypePlain);
            // negative colours have a negative saturation or brightness, and colours outside [0,1] a
            // saturation above 1: the range is not limited (issue #293)
            param->setRange( -std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(),
                             std::numeric_limits<double>::max(), std::numeric_limits<double>::max() );
            param->setDisplayRange(0., 0., 1, 1);
            param->setUseHostNativeOverlayHandle(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSaturationAdjustment);
            param->setLabel(kParamSaturationAdjustmentLabel);
            param->setHint(kParamSaturationAdjustmentHint);
            param->setRange(-DBL_MAX, DBL_MAX);
            param->setDisplayRange(-1., 1.);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSaturationAdjustmentGain);
            param->setLabel(kParamSaturationAdjustmentGainLabel);
            param->setHint(kParamSaturationAdjustmentGainHint);
            param->setDisplayRange(0., 2.);
            param->setDefault(1.);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSaturationRangeRolloff);
            param->setLabel(kParamSaturationRangeRolloffLabel);
            param->setHint(kParamSaturationRangeRolloffHint);
            param->setRange(-DBL_MAX, DBL_MAX);
            param->setDisplayRange(0., 1.);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            // after the rolloff, as in the node of the same name (issue #293)
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamSetSaturation);
            param->setLabel(kParamSetSaturationLabel);
            param->setHint( (majorVersion >= kVersionOutputAlphaWeight) ?
                            kParamSetSaturationHintPrefix kParamSetSaturationHintV2 kParamSetSaturationHintSuffix :
                            kParamSetSaturationHintPrefix kParamSetSaturationHintV1 kParamSetSaturationHintSuffix );
            param->setDefault(false);
            param->setAnimates(true);
            if (majorVersion < kVersionComponentMasks) {
                param->setLayoutHint(eLayoutHintDivider); // last parameter in the group
            }
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        if (majorVersion >= kVersionComponentMasks) {
            describeComponentMask(desc, page, group, kParamSaturationMaskApply, kParamSaturationMaskApplyLabel, kParamSaturationMaskApplyHint,
                                  kParamSaturationMaskInvert, kParamSaturationMaskInvertLabel, kParamSaturationMaskInvertHint);
        }
    }

    {
        GroupParamDescriptor *group = desc.defineGroupParam(kGroupBrightness);
        if (group) {
            group->setLabel(kGroupBrightnessLabel);
            group->setHint(kGroupBrightnessHint);
            group->setEnabled(true);
            if (page) {
                page->addChild(*group);
            }
        }

        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamBrightnessRange);
            param->setLabel(kParamBrightnessRangeLabel);
            param->setHint(kParamBrightnessRangeHint);
            param->setDimensionLabels("", ""); // the two values have the same meaning (they just define a range)
            param->setDefault(0., 1.);
            param->setDoubleType(eDoubleTypePlain);
            // negative colours have a negative brightness: the range is not limited (issue #293)
            param->setRange( -std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(),
                             std::numeric_limits<double>::max(), std::numeric_limits<double>::max() );
            param->setDisplayRange(0., 0., 1, 1);
            param->setUseHostNativeOverlayHandle(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamBrightnessAdjustment);
            param->setLabel(kParamBrightnessAdjustmentLabel);
            param->setHint( (majorVersion >= kVersionOutputAlphaWeight) ? kParamBrightnessAdjustmentHint kParamBrightnessAdjustmentHintClamp : kParamBrightnessAdjustmentHint );
            param->setDisplayRange(-1., 1.);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamBrightnessAdjustmentGain);
            param->setLabel(kParamBrightnessAdjustmentGainLabel);
            param->setHint(kParamBrightnessAdjustmentGainHint);
            param->setDisplayRange(0., 2.);
            param->setDefault(1.);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamBrightnessRangeRolloff);
            param->setLabel(kParamBrightnessRangeRolloffLabel);
            param->setHint(kParamBrightnessRangeRolloffHint);
            param->setRange(-DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0., 1.);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        {
            // after the rolloff, as in the node of the same name (issue #293)
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamSetBrightness);
            param->setLabel(kParamSetBrightnessLabel);
            param->setHint( (majorVersion >= kVersionOutputAlphaWeight) ?
                            kParamSetBrightnessHintPrefix kParamSetBrightnessHintV2 kParamSetBrightnessHintSuffix :
                            kParamSetBrightnessHintPrefix kParamSetBrightnessHintV1 kParamSetBrightnessHintSuffix );
            param->setDefault(false);
            param->setAnimates(true);
            if (majorVersion < kVersionComponentMasks) {
                param->setLayoutHint(eLayoutHintDivider); // last parameter in the group
            }
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        if (majorVersion >= kVersionComponentMasks) {
            describeComponentMask(desc, page, group, kParamBrightnessMaskApply, kParamBrightnessMaskApplyLabel, kParamBrightnessMaskApplyHint,
                                  kParamBrightnessMaskInvert, kParamBrightnessMaskInvertLabel, kParamBrightnessMaskInvertHint);
        }
    }

    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampBlack);
        param->setLabel(kParamClampBlackLabel);
        param->setHint(kParamClampBlackHint);
        param->setDefault(majorVersion < kVersionClampBlackOff);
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
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutputAlpha);
        param->setLabel(kParamOutputAlphaLabel);
        param->setHint( (majorVersion >= kVersionOutputAlphaWeight) ? kParamOutputAlphaHint kParamOutputAlphaHintWeight : kParamOutputAlphaHint );
        assert(param->getNOptions() == (int)eOutputAlphaSource);
        param->appendOption(kParamOutputAlphaOptionSource);
        assert(param->getNOptions() == (int)eOutputAlphaHue);
        param->appendOption(kParamOutputAlphaOptionHue);
        assert(param->getNOptions() == (int)eOutputAlphaSaturation);
        param->appendOption(kParamOutputAlphaOptionSaturation);
        assert(param->getNOptions() == (int)eOutputAlphaBrightness);
        param->appendOption(kParamOutputAlphaOptionBrightness);
        assert(param->getNOptions() == (int)eOutputAlphaHueSaturation);
        param->appendOption(kParamOutputAlphaOptionHueSaturation);
        assert(param->getNOptions() == (int)eOutputAlphaHueBrightness);
        param->appendOption(kParamOutputAlphaOptionHueBrightness);
        assert(param->getNOptions() == (int)eOutputAlphaSaturationBrightness);
        param->appendOption(kParamOutputAlphaOptionSaturationBrightness);
        assert(param->getNOptions() == (int)eOutputAlphaAll);
        param->appendOption(kParamOutputAlphaOptionAll);
        param->setDefault( (int)eOutputAlphaHue );
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (majorVersion >= kVersionComponentMasks) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= kVersionComponentMasks) {
        // after Output Alpha, in the reference param order (tests/nuke/test_param_order.py, issue #495)
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamOutputAlphaInvert);
        param->setLabel(kParamOutputAlphaInvertLabel);
        param->setHint(kParamOutputAlphaInvertHint);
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

    // Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
    if (!gHostSupportsDefaultCoordinateSystem) {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamDefaultsNormalised);
        param->setDefault(true);
        param->setEvaluateOnChange(false);
        param->setIsSecretAndDisabled(true);
        param->setIsPersistent(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
} // HSVToolPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
HSVToolPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                   ContextEnum /*context*/)
{
    return new HSVToolPlugin(handle, majorVersion);
}

static HSVToolPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
// version 1: Clamp Black is on by default
static HSVToolPluginFactory<1> p_v1(kPluginIdentifier, kPluginVersionMinorV1);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p_v1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
