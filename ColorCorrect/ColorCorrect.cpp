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
 * OFX ColorCorrect plugin.
 */

#include <cmath>
#include <algorithm>
#include <cfloat> // DBL_MAX

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsLut.h"
#include "ofxsMacros.h"
#include "ofxsMerging.h" // MergeImages2D::MergeLimit
#include "ofxsNonFinite.h" // roundFromDouble
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "ColorCorrectOFX"
#define kPluginGrouping "Color"
#define kPluginDescription "Adjusts the saturation, contrast, gamma, gain and offset of an image.\n" \
    "The ranges of the shadows, midtones and highlights are controlled by the curves " \
    "in the \"Ranges\" tab.\n" \
    "The Contrast adjustment works using the formula: Output = (Input/0.18)^Contrast*0.18. " \
    "Negative values are multiplied by (0.18^(1-Contrast))^(1/Gamma). A negative Contrast makes the positive values 0.18^(1-Contrast). Gamma 0 gives 1 for positive values and keeps the negative ones, " \
    "and a Gamma between 0 and 0.001 gives the same output as 0.001 " \
    "(before version 3, Contrast and Gamma left the negative values unchanged, and Gamma 0 gave 0 below 1 and infinity above 1).\n" \
    "\n" \
    "See also: https://compositormathematic.wordpress.com/2013/07/06/gamma-contrast/"

#define kPluginIdentifier "net.sf.openfx.ColorCorrectPlugin"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: add range params
// version 2.2: gamma = 0 gives its limit (0 below 1, 1 at 1, +inf above 1) instead of dividing by zero, and a
//              result beyond the float range is +-inf (#661); NaN/inf-safe premultiply (SupportExt #73, #79);
//              a NaN value no longer converts NaN to int for the curve lookup (#178);
//              add the Mix Luminance and Test parameters (default 0 and off; a Mix Luminance below 0 is 0) (#289)
// version 3.0: Clamp Black is off by default (#272); Contrast and Gamma also change the negative values, and
//              a negative Contrast, Gamma 0, the negative gammas and the small gammas follow the reference (#289, see
//              contrastGammaV3()); the Rec. 709 Luminance Math has the weights 0.2125, 0.7154 and 0.0721 (see
//              colorCorrectLuminance()). Version 2.2 is kept, obsolete.
//              The (Un)premult rule of the reference host (SupportExt #414): with (Un)premult on, alpha is left
//              unprocessed even if A is checked (A is then disabled), and the colour is multiplied back by the input
//              alpha: black where it is 0 or less, processed as it is where it is 1 or more.
// #661, in the current minor versions: an infinite value gives no NaN in the luminance of the tone ranges, where
//      they are weighted, in Saturation, Gain and the Mix Luminance shift: the result is the limit of the formula
//      (a weight or a gain of 0 ignores it)
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult (off by default)
//      divides and re-multiplies by 1 - alpha
// in version 3.0 (not released yet, #557): the weight of the mask (after Invert Mask and Fringe) times Mix is
//      clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the effect
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 2 // the minor version of the obsolete version 2

// the first major version whose Clamp Black is off by default (issue #272)
static constexpr unsigned kVersionClampBlackOff = 3;
// the first major version whose Contrast and Gamma follow the tests/nuke reference outside (0, 1] (issue #289)
static constexpr unsigned kVersionContrastGamma = 3;
// the first major version whose Rec. 709 luminance has the weights of the tests/nuke reference
static constexpr unsigned kVersionReferenceRec709 = 3;
// the first major version with PremultRuleEnum::ePremultRuleReference
static constexpr unsigned kVersionPremultReference = 3;

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

////std strings because we need them in changedParam
static const std::string kGroupMaster = std::string("Master");
static const std::string kGroupShadows = std::string("Shadows");
static const std::string kGroupMidtones = std::string("Midtones");
static const std::string kGroupHighlights = std::string("Highlights");
static const std::string kParamEnable = std::string("Enable");
static const std::string kParamSaturation = std::string("Saturation");
static const std::string kParamContrast = std::string("Contrast");
static const std::string kParamGamma = std::string("Gamma");
static const std::string kParamGain = std::string("Gain");
static const std::string kParamOffset = std::string("Offset");

#ifdef OFX_EXTENSIONS_NATRON
#define kParamProcessR kNatronOfxParamProcessR
#define kParamProcessRLabel kNatronOfxParamProcessRLabel
#define kParamProcessRHint kNatronOfxParamProcessRHint
#define kParamProcessG kNatronOfxParamProcessG
#define kParamProcessGLabel kNatronOfxParamProcessGLabel
#define kParamProcessGHint kNatronOfxParamProcessGHint
#define kParamProcessB kNatronOfxParamProcessB
#define kParamProcessBLabel kNatronOfxParamProcessBLabel
#define kParamProcessBHint kNatronOfxParamProcessBHint
#define kParamProcessA kNatronOfxParamProcessA
#define kParamProcessALabel kNatronOfxParamProcessALabel
#define kParamProcessAHint kNatronOfxParamProcessAHint
#else
#define kParamProcessR      "processR"
#define kParamProcessRLabel "R"
#define kParamProcessRHint  "Process red channel."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G"
#define kParamProcessGHint  "Process green channel."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B"
#define kParamProcessBHint  "Process blue channel."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A"
#define kParamProcessAHint  "Process alpha channel."
#endif

#define kParamRange "range"
#define kParamRangeLabel "Range"
#define kParamRangeHint "Expected range for input values. Within this range, a lookup table is used for faster computation."

#define kParamColorCorrectToneRanges "toneRanges"
#define kParamColorCorrectToneRangesLabel "Tone Ranges"
#define kParamColorCorrectToneRangesHint "Tone ranges lookup table"
#define kParamColorCorrectToneRangesDim0 "Shadow"
#define kParamColorCorrectToneRangesDim1 "Highlight"

#define kParamLuminanceMathHint "Formula used to compute luminance from RGB values (used for saturation adjustments)."

#define kParamClampBlack "clampBlack"
#define kParamClampBlackLabel "Clamp Black"
#define kParamClampBlackHint "All colors below 0 on output are set to 0."

#define kParamClampWhite "clampWhite"
#define kParamClampWhiteLabel "Clamp White"
#define kParamClampWhiteHint "All colors above 1 on output are set to 1."

#define kParamMixLuminance "mixLuminance"
#define kParamMixLuminanceLabel "Mix Luminance"
#define kParamMixLuminanceHint "How much of the luminance of the input is kept after the color correction. " \
    "0 keeps the luminance of the corrected image, 1 gives the luminance of the input, and a value below 0 is 0. " \
    "The luminance is computed with the Luminance Math formula from the sRGB-encoded red, green and blue channels, " \
    "and the same value is added to the three sRGB-encoded channels of the corrected image."

#define kParamTest "test"
#define kParamTestLabel "Test"
#define kParamTestHint "Replace the red, green and blue channels of the output with the tone range of each pixel. " \
    "Each tone range has a value: 0 for the shadows, 0.25 for the midtones and 1 for the highlights. " \
    "Red and blue are the value of the tone range with the largest weight, and green is the sum of the values times their weights, " \
    "so that a mixture of two tone ranges is green or magenta. " \
    "The tone ranges are set by the curves of the Ranges tab, and computed from the luminance of the input."

struct ColorControlValues
{
    double r;
    double g;
    double b;
    double a;

    ColorControlValues() : r(0.), g(0.), b(0.), a(0.) {}

    void getValueFrom(double time,
                      RGBAParam* p)
    {
        p->getValueAtTime(time, r, g, b, a);
    }

    void set(double r_,
             double g_,
             double b_,
             double a_)
    {
        r = r_;
        g = g_;
        b = b_;
        a = a_;
    }

    void set(double v)
    {
        r = g = b = a = v;
    }
};

struct ColorControlGroup
{
    ColorControlValues saturation;
    ColorControlValues contrast;
    ColorControlValues gamma;
    ColorControlValues gain;
    ColorControlValues offset;
};

// how Contrast and Gamma treat the values outside (0, 1], and the small gammas (see contrastGammaV2() and
// contrastGammaV3())
enum class ContrastGammaEnum
{
    eVersion2,
    eVersion3, // since kVersionContrastGamma
};

// The luminance with the Luminance Math formula, for the saturation and the tone ranges. With rec709Reference
// (version 3), Rec. 709 has the weights of the tests/nuke reference, 0.2125, 0.7154 and 0.0721, which round the
// ITU-R BT.709 weights differently; otherwise luminance() (0.2126729, 0.7151522, 0.0721750).
template<typename T>
T
colorCorrectLuminance(T r,
                      T g,
                      T b,
                      LuminanceMathEnum luminanceMath,
                      bool rec709Reference)
{
    if ( rec709Reference && (luminanceMath == eLuminanceMathRec709) ) {
        return (T)Color::rec709Luminance(r, g, b);
    }

    return luminance(r, g, b, luminanceMath);
}

// The luminance of (r0, g0, b0) as a MergeLimit, the limit where every infinite value is the same huge value (see
// RGBAPixel::saturated()): Maximum is one of the values, and the other formulas are linear, with the luminances of
// the primaries as coefficients (those of colorCorrectLuminance()). The values must not be NaN.
static MergeImages2D::MergeLimit
luminanceLimit(double r0,
               double g0,
               double b0,
               LuminanceMathEnum luminanceMath,
               bool rec709Reference)
{
    using MergeImages2D::MergeLimit;
    if (luminanceMath == eLuminanceMathMaximum) {
        return MergeLimit( luminance(r0, g0, b0, luminanceMath) );
    }

    return colorCorrectLuminance(1., 0., 0., luminanceMath, rec709Reference) * MergeLimit(r0) +
           colorCorrectLuminance(0., 1., 0., luminanceMath, rec709Reference) * MergeLimit(g0) +
           colorCorrectLuminance(0., 0., 1., luminanceMath, rec709Reference) * MergeLimit(b0);
}

template<bool processR, bool processG, bool processB, bool processA>
struct RGBAPixel
{
    double r, g, b, a;
    LuminanceMathEnum luminanceMath;
    bool rec709Reference; // see colorCorrectLuminance()
    ContrastGammaEnum contrastGamma;

    RGBAPixel(double r_,
              double g_,
              double b_,
              double a_,
              LuminanceMathEnum luminanceMath_,
              bool rec709Reference_,
              ContrastGammaEnum contrastGamma_)
        : r(r_)
        , g(g_)
        , b(b_)
        , a(a_)
        , luminanceMath(luminanceMath_)
        , rec709Reference(rec709Reference_)
        , contrastGamma(contrastGamma_)
    {
    }

    void applySMH(const ColorControlGroup& sValues,
                  double s_scale,
                  const ColorControlGroup& mValues,
                  double m_scale,
                  const ColorControlGroup& hValues,
                  double h_scale,
                  const ColorControlGroup& masterValues)
    {
        RGBAPixel s = *this;
        RGBAPixel m = *this;
        RGBAPixel h = *this;

        s.applyGroup(sValues);
        m.applyGroup(mValues);
        h.applyGroup(hValues);

        if (processR) {
            r = weighted(s.r, s_scale, m.r, m_scale, h.r, h_scale);
        }
        if (processG) {
            g = weighted(s.g, s_scale, m.g, m_scale, h.g, h_scale);
        }
        if (processB) {
            b = weighted(s.b, s_scale, m.b, m_scale, h.b, h_scale);
        }
        if (processA) {
            a = weighted(s.a, s_scale, m.a, m_scale, h.a, h_scale);
        }
        applyGroup(masterValues);
    }

private:
    // The sum of the shadows, midtones and highlights results weighted by their tone ranges. Where an infinite
    // result makes it a NaN (inf * 0 for a range of weight 0, or opposite infinities), it is the limit of the sum,
    // every infinite result being the same huge value (MergeLimit): a weight 0 ignores its range.
    static double weighted(double vS,
                           double wS,
                           double vM,
                           double wM,
                           double vH,
                           double wH)
    {
        const double v = vS * wS + vM * wM + vH * wH;
        if ( !MergeImages2D::mergeMadeNaN(v, vS, wS, vM, wM, vH, wH) ) {
            return v;
        }
        using MergeImages2D::MergeLimit;

        return ( MergeLimit(vS) * wS + MergeLimit(vM) * wM + MergeLimit(vH) * wH ).value();
    }

    // (1 - c) l + c v, the result of Saturation c of the value v of luminance l. Where an infinite input makes it a
    // NaN (0 inf with c = 0, or inf - inf, also in the luminance), it is the limit of the formula, every infinite
    // input (r0, g0, b0) being the same huge value (MergeLimit), as in the Saturation plug-in.
    double saturated(double result,
                     double c,
                     double v,
                     double r0,
                     double g0,
                     double b0) const
    {
        if ( !MergeImages2D::mergeMadeNaN(result, c, r0, g0, b0) ) {
            return result;
        }
        using MergeImages2D::MergeLimit;

        return ( (1. - c) * luminanceLimit(r0, g0, b0, luminanceMath, rec709Reference) + c * MergeLimit(v) ).value();
    }

    // c v, the Gain c of the value v: a gain of 0 gives 0 for an infinite value too (0 inf would be NaN)
    static double gained(double v,
                         double c)
    {
        const double result = v * c;

        return MergeImages2D::mergeMadeNaN(result, v, c) ? 0. : result;
    }

    void applySaturation(const ColorControlValues &c)
    {
        if (!(processR && c.r != 1.) &&
            !(processG && c.g != 1.) &&
            !(processB && c.b != 1.)) {

            return;
        }
        const double r0 = r;
        const double g0 = g;
        const double b0 = b;
        const double l = colorCorrectLuminance(r0, g0, b0, luminanceMath, rec709Reference);
        if (processR && c.r != 1.) {
            r = saturated( (1.f - c.r) * l + c.r * r0, c.r, r0, r0, g0, b0 );
        }
        if (processG && c.g != 1.) {
            g = saturated( (1.f - c.g) * l + c.g * g0, c.g, g0, r0, g0, b0 );
        }
        if (processB && c.b != 1.) {
            b = saturated( (1.f - c.b) * l + c.b * b0, c.b, b0, r0, g0, b0 );
        }
    }

    void applyContrastGamma(const ColorControlValues &c,
                            const ColorControlValues &gm)
    {
        // See https://compositormathematic.wordpress.com/2013/07/06/gamma-contrast/
        // 0.18 is the value that a (maybe) correctly exposed grey card is in sRGB
        // colour space. A grey card is a piece of card who’s surface is specially
        // designed to reflect 18% of the light that hits it. It’s used in
        // photography alongside a light meter to judge the correct exposure of a
        // scene. The argument is that for some reason 18% is the value of middle
        // grey, and all fingers seem to point to a photographer named Ansel
        // Adams who somehow convinced the people at Kodak of this. You can read
        // about it here: http://bythom.com/graycards.htm. People in the know say
        // that this value of 18% is about 1/2 a stop wrong, and it should be more
        // like 12%. It would also seem that the people making grey cards aren’t
        // talking to the people making light meters.

        if ( processR && (c.r != 1. || gm.r != 1.) ) {
            r = contrastGammaOf(r, c.r, gm.r);
        }
        if ( processG && (c.g != 1. || gm.g != 1.) ) {
            g = contrastGammaOf(g, c.g, gm.g);
        }
        if ( processB && (c.b != 1. || gm.b != 1.) ) {
            b = contrastGammaOf(b, c.b, gm.b);
        }
        if ( processA && (c.a != 1. || gm.a != 1.) ) {
            a = contrastGammaOf(a, c.a, gm.a);
        }
    }

    // Contrast and Gamma of one channel value, by the version
    double contrastGammaOf(double v,
                           double contrast,
                           double gamma) const
    {
        return (contrastGamma == ContrastGammaEnum::eVersion2) ? contrastGammaV2(v, contrast, gamma) : contrastGammaV3(v, contrast, gamma);
    }

    // Version 2: Contrast then Gamma, ((v / 0.18)^contrast * 0.18)^(1 / gamma), for v > 0; the other values are
    // unchanged; Gamma 0 gives 0 below 1, 1 at 1, +inf above 1 (see gammaFunc())
    static double contrastGammaV2(double v,
                                  double contrast,
                                  double gamma)
    {
        if (v > 0) {
            if (contrast != 1.) {
                v = std::pow(v / 0.18, contrast) * 0.18;
            }
            // pow may underflow to 0, which Gamma keeps
            return (v > 0 && gamma != 1.) ? gammaFunc(v, gamma) : v;
        }

        return v;
    }

    // Version 3, the tests/nuke reference: as version 2 for v > 0 (but a negative contrast gives 0.18^(1 - contrast)
    // before Gamma), negative values are multiplied by
    // (0.18^(1 - contrast))^(1 / gamma), Gamma 0 gives 1 for positive values and keeps the negative ones, a gamma
    // in (0, 0.001) is 0.001; a result beyond the float range is +-inf, and infinite or NaN values are kept
    static double contrastGammaV3(double v,
                                  double contrast,
                                  double gamma)
    {
        if ( !std::isfinite(v) || (v == 0.) ) {
            return v;
        }
        // the exponent of Gamma (1 / gamma), as in the tests/nuke reference: 0 for a gamma <= 0 (the positive
        // values become 1, the negative ones are unchanged), at most 1000
        const double exponent = (gamma > 0.) ? 1. / (std::max)(gamma, kGammaMin) : 0.;
        if (v > 0) {
            if (contrast != 1.) {
                // as in the tests/nuke reference, a negative Contrast makes the positive values 0.18^(1 - contrast)
                // ((v / 0.18)^contrast * 0.18 with the exponent of v at 0); computed as one power, so that a large
                // Contrast does not underflow to 0 * inf (an overflow is +inf)
                v = (contrast < 0.) ? std::pow(0.18, 1. - contrast) : std::pow(v / 0.18, contrast) * 0.18;
            }

            // pow of a positive value, maybe +inf, is never NaN; pow(0, 0) (contrast underflow, gamma 0) and
            // pow(inf, 0) (contrast overflow, gamma 0) are 1
            return std::pow(v, exponent);
        }
        // v < 0: the factor is positive, maybe +inf, so that the product is in [-inf, 0]
        const double factor = std::pow(std::pow(0.18, 1. - contrast), exponent);

        return v * factor;
    }

    // the smallest gamma (version 3): smaller ones give the same output, as in the tests/nuke reference
    static constexpr double kGammaMin = 0.001;

    void applyGain(const ColorControlValues &c)
    {
        if (processR && c.r != 1.) {
            r = gained(r, c.r);
        }
        if (processG && c.g != 1.) {
            g = gained(g, c.g);
        }
        if (processB && c.b != 1.) {
            b = gained(b, c.b);
        }
        if (processA && c.a != 1.) {
            a = gained(a, c.a);
        }
    }

    // pow(v, 1/gamma) for v > 0. gamma = 0 would divide by zero: use the limit when gamma -> 0+
    // (0 below 1, 1 at 1, and +inf above 1). A small gamma may overflow to +inf too (pow of a
    // positive value is never NaN): the weights of the tone ranges, Saturation and Gain give the
    // limits of their formulas where an infinite value would make a NaN, and so do premultiply
    // and mix (SupportExt)
    static double gammaFunc(double v,
                            double gamma)
    {
        if (gamma == 0.) {
            return v < 1. ? 0. : (v == 1. ? 1. : HUGE_VAL);
        }

        return std::pow(v, 1. / gamma);
    }

    void applyOffset(const ColorControlValues &c)
    {
        if (processR && c.r != 0.) {
            r = r + c.r;
        }
        if (processG && c.g != 0.) {
            g = g + c.g;
        }
        if (processB && c.b != 0.) {
            b = b + c.b;
        }
        if (processA && c.a != 0.) {
            a = a + c.a;
        }
    }

    void applyGroup(const ColorControlGroup& group)
    {
        applySaturation(group.saturation);
        applyContrastGamma(group.contrast, group.gamma);
        applyGain(group.gain);
        applyOffset(group.offset);
    }
};

class ColorCorrecterBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _premult;
    int _premultChannel;
    bool _premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
    PremultRuleEnum _premultRule; // the (un)premult rule (ofxsMaskMix.h)
    bool _doMasking;
    const bool _clampBlack;
    const bool _clampWhite;
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)
    bool _processR, _processG, _processB, _processA;

public:
    ColorCorrecterBase(ImageEffect &instance,
                       bool clampBlack,
                       bool clampWhite,
                       const RenderArguments & /*args*/)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
        , _doMasking(false)
        , _clampBlack(clampBlack)
        , _clampWhite(clampWhite)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
        , _processR(false)
        , _processG(false)
        , _processB(false)
        , _processA(false)
        , _luminanceMath(eLuminanceMathRec709)
        , _mixLuminance(0.)
        , _test(false)
        , _contrastGamma(ContrastGammaEnum::eVersion3)
        , _rec709Reference(true)
    {
    }

    void setSrcImg(const Image *v) {_srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe) {_maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }


    void setPremultInvert(bool v) { _premultInvert = v; }

    void setPremultRule(PremultRuleEnum v) { _premultRule = v; }

    void setMaskClamp(MaskClampEnum v) { _maskClamp = v; }

    void doMasking(bool v) {_doMasking = v; }

    void setColorControlValues(const ColorControlGroup& master,
                               const ColorControlGroup& shadow,
                               const ColorControlGroup& midtone,
                               const ColorControlGroup& highlights,
                               LuminanceMathEnum luminanceMath,
                               bool premult,
                               int premultChannel,
                               double mix,
                               bool processR,
                               bool processG,
                               bool processB,
                               bool processA,
                               double mixLuminance,
                               bool test,
                               ContrastGammaEnum contrastGamma,
                               bool rec709Reference)
    {
        _masterValues = master;
        _shadowValues = shadow;
        _midtoneValues = midtone;
        _highlightsValues = highlights;
        _luminanceMath = luminanceMath;
        _premult = premult;
        _premultChannel = premultChannel;
        _mix = mix;
        _processR = processR;
        _processG = processG;
        _processB = processB;
        _processA = processA;
        _mixLuminance = mixLuminance;
        _test = test;
        _contrastGamma = contrastGamma;
        _rec709Reference = rec709Reference;
    }


protected:
    // clamp for integer PIX types
    template<class PIX>
    double clamp(double value,
                 int maxValue) const
    {
        return (std::max)( 0., (std::min)( value, double(maxValue) ) );
    }

protected:
    ColorControlGroup _masterValues;
    ColorControlGroup _shadowValues;
    ColorControlGroup _midtoneValues;
    ColorControlGroup _highlightsValues;
    LuminanceMathEnum _luminanceMath;
    double _mixLuminance; // 0: the corrected luminance, 1: the input luminance
    bool _test; // show the tone ranges instead of the corrected colors
    ContrastGammaEnum _contrastGamma;
    bool _rec709Reference; // see colorCorrectLuminance()
};

// floats don't clamp except if _clampBlack or _clampWhite
template<>
double
ColorCorrecterBase::clamp<float>(double value,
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

// template to do the processing.
// nbValues is the number of values in the LUT minus 1. For integer types, it should be the same as
// maxValue
template <class PIX, int nComponents, int maxValue, int nbValues>
class ColorCorrecter
    : public ColorCorrecterBase
{
public:
    ColorCorrecter(ImageEffect &instance,
                   const RenderArguments &args,
                   ParametricParam  *lookupTableParam,
                   double rangeMin,
                   double rangeMax,
                   bool clampBlack,
                   bool clampWhite)
        : ColorCorrecterBase(instance, clampBlack, clampWhite, args)
        , _lookupTableParam(lookupTableParam)
        , _rangeMin( (std::min)(rangeMin, rangeMax) )
        , _rangeMax( (std::max)(rangeMin, rangeMax) )
    {
        _time = args.time;
        // build the LUT
        if (_rangeMin == _rangeMax) {
            // avoid divisions by zero
            _rangeMax = _rangeMin + 1.;
        }
        assert( (PIX)maxValue == maxValue );
        // except for float, maxValue is the same as nbValues
        assert( maxValue == 1 || (maxValue == nbValues) );
        for (int curve = 0; curve < 2; ++curve) {
            _lookupTable[curve].resize(nbValues + 1);
            for (int position = 0; position <= nbValues; ++position) {
                // position to evaluate the param at
                double parametricPos = _rangeMin + (_rangeMax - _rangeMin) * double(position) / nbValues;

                // evaluate the parametric param
                double value = lookupTableValue(curve, parametricPos);
                // set that in the lut
                _lookupTable[curve][position] = (float)clamp<PIX>(value, maxValue);
            }
        }
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        ofxsProcessRGBA<nComponents>(*this, _processR, _processG, _processB, _processA, procWindow, rs);
    } // multiThreadProcessImages

public:
    // called by ofxsProcessRGBA()
    template<bool processR, bool processG, bool processB, bool processA>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        assert( (!processR && !processG && !processB) || (nComponents == 3 || nComponents == 4) );
        assert( !processA || (nComponents == 1 || nComponents == 4) );
        assert(nComponents == 3 || nComponents == 4);
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert, _premultRule);
                double t_r = unpPix[0];
                double t_g = unpPix[1];
                double t_b = unpPix[2];
                double t_a = unpPix[3];
                colorTransform<processR, processG, processB, processA>(&t_r, &t_g, &t_b, &t_a);
                // a result beyond the float range is +-inf
                tmpPix[0] = roundFromDouble<float>(t_r);
                tmpPix[1] = roundFromDouble<float>(t_g);
                tmpPix[2] = roundFromDouble<float>(t_b);
                tmpPix[3] = roundFromDouble<float>(t_a);
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        _maskClamp, MixClampEnum::eMixClamp, _premultRule);
                // copy back original values from unprocessed channels
                ofxsCopyBackUnprocessedChannels<PIX, nComponents, processR, processG, processB, processA>(srcPix, dstPix);
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // process

private:

    template<bool processR, bool processG, bool processB, bool processA>
    void colorTransform(double *r,
                        double *g,
                        double *b,
                        double *a)
    {
        double lIn = colorCorrectLuminance(*r, *g, *b, _luminanceMath, _rec709Reference);
        if ( MergeImages2D::mergeMadeNaN(lIn, *r, *g, *b) ) {
            // opposite infinities (inf - inf): the limit, as in Saturation
            lIn = luminanceLimit(*r, *g, *b, _luminanceMath, _rec709Reference).value();
        }
        const float l = roundFromDouble<float>(lIn);
        double s_scale = interpolate(0, l);
        double h_scale = interpolate(1, l);
        double m_scale = 1.f - s_scale - h_scale;

        RGBAPixel<processR, processG, processB, processA> p(*r, *g, *b, *a, _luminanceMath, _rec709Reference, _contrastGamma);
        p.applySMH(_shadowValues, s_scale,
                   _midtoneValues, m_scale,
                   _highlightsValues, h_scale,
                   _masterValues);
        if ( (_mixLuminance != 0.) &&
             std::isfinite(*r) && std::isfinite(*g) && std::isfinite(*b) &&
             !std::isnan(p.r) && !std::isnan(p.g) && !std::isnan(p.b) ) {
            // (an infinite or NaN input, or a NaN result, gives no shift)
            // shift the sRGB-encoded r, g and b by the same value, as in the tests/nuke reference: all the
            // Luminance Math formulas of the encoded values are then shifted by that value (their weights
            // sum to 1, or the maximum), so that 1 gives the luminance of the encoded input
            // (luminance(), not colorCorrectLuminance(): the tests/nuke reference's Mix Luminance has these weights)
            const double lEnc = luminance( toSRGB(*r), toSRGB(*g), toSRGB(*b), _luminanceMath );
            const double eR = toSRGB(p.r); // +-inf for +-inf
            const double eG = toSRGB(p.g);
            const double eB = toSRGB(p.b);
            if ( std::isfinite(eR) && std::isfinite(eG) && std::isfinite(eB) ) {
                const double shift = _mixLuminance * ( lEnc - luminance(eR, eG, eB, _luminanceMath) );
                p.r = fromSRGB(eR + shift);
                p.g = fromSRGB(eG + shift);
                p.b = fromSRGB(eB + shift);
            } else {
                // an infinite result: the limit of the shift, every infinite value being the same huge value
                // (MergeLimit), as in Saturation (fromSRGB gives +-inf for +-inf)
                using MergeImages2D::MergeLimit;
                const MergeLimit shift = _mixLuminance * ( lEnc - luminanceLimit(eR, eG, eB, _luminanceMath, false) );
                p.r = fromSRGB( (MergeLimit(eR) + shift).value() );
                p.g = fromSRGB( (MergeLimit(eG) + shift).value() );
                p.b = fromSRGB( (MergeLimit(eB) + shift).value() );
            }
        }
        if (_test) {
            testColor(s_scale, h_scale, &p.r, &p.g, &p.b);
        }
        if (processR) {
            *r = clamp<float>(p.r, 1);
        }
        if (processG) {
            *g = clamp<float>(p.g, 1);
        }
        if (processB) {
            *b = clamp<float>(p.b, 1);
        }
        if (processA) {
            *a = clamp<float>(p.a, 1);
        }
    }

    // the Test values of the tone ranges, as in the tests/nuke reference
    static constexpr double kTestShadows = 0.;
    static constexpr double kTestMidtones = 0.25;
    static constexpr double kTestHighlights = 1.;

    // the Test color of the tone range weights: red and blue are the Test value of the range with the
    // largest weight, green is the sum of the Test values times the weights
    static void testColor(double s_scale,
                          double h_scale,
                          double *r,
                          double *g,
                          double *b)
    {
        const double s = ofxsClamp(s_scale, 0, 1);
        const double h = ofxsClamp(h_scale, 0, 1);
        const double m = ofxsClamp(1. - s - h, 0, 1);
        *r = *b = (h >= m && h >= s) ? kTestHighlights : (m >= s ? kTestMidtones : kTestShadows);
        *g = kTestMidtones * m + kTestHighlights * h;
    }

    // the sRGB encoding (IEC 61966-2-1), whose linear part also encodes the negative values: SupportExt's
    // to_func_srgb and from_func_srgb (ofxsLut.h) clamp the negative values to 0, and work in float
    // TODO: move toSRGB() and fromSRGB() to SupportExt (ofxsLut.h), as double versions that keep the negative values
    static double toSRGB(double v)
    {
        return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1. / 2.4) - 0.055;
    }

    // the sRGB decoding, the inverse of toSRGB, not capped: beyond the float range, the output is +inf, as in
    // gammaFunc
    static double fromSRGB(double v)
    {
        return v <= 0.04045 ? v / 12.92 : std::pow( (v + 0.055) / 1.055, 2.4 );
    }

    double lookupTableValue(int curve, double parametricPos) const
    {
        double value;
        if (_lookupTableParam) {
            value = _lookupTableParam->getValue(curve, _time, parametricPos);
        } else if (curve == 0) {
            if (parametricPos <= 0.) {
                value = 1.;
            } else if (parametricPos < 0.09) {
                double x = parametricPos / 0.09;
                x = -2 * x * x * x + 3 * x * x; // cubic
                value = 1. - x;
            } else {
                value = 0.;
            }
        } else {
            assert(curve == 1);
            if (parametricPos <= 0.5) {
                value = 0.;
            } else if (parametricPos >= 1.) {
                value = 1.;
            } else {
                double x = (parametricPos - 0.5) / 0.5;
                x = -2 * x * x * x + 3 * x * x; // cubic
                value = x;
            }
        }
        return value;
    }
    // on input to interpolate, value should be normalized to the [0-1] range
    float interpolate(int component,
                      float value) const
    {
        if ( (value < _rangeMin) || (_rangeMax < value) ) {
            // slow version
            double ret = lookupTableValue(component, value);

            return static_cast<float>( clamp<float>(ret, 1) );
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

            return static_cast<float>(a * (1.f - alpha) + b * alpha);
        }
    }

    std::vector<float> _lookupTable[2];
    ParametricParam*  _lookupTableParam;
    double _time;
    double _rangeMin;
    double _rangeMax;
};

struct ColorControlParamGroup
{
    ColorControlParamGroup()
        : enable(NULL)
        , saturation(NULL)
        , contrast(NULL)
        , gamma(NULL)
        , gain(NULL)
        , offset(NULL) {}

    BooleanParam* enable;
    RGBAParam* saturation;
    RGBAParam* contrast;
    RGBAParam* gamma;
    RGBAParam* gain;
    RGBAParam* offset;
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ColorCorrectPlugin
    : public ImageEffect
{
public:

    enum ColorCorrectGroupType
    {
        eGroupMaster = 0,
        eGroupShadow,
        eGroupMidtone,
        eGroupHighlight
    };

    /** @brief ctor */
    ColorCorrectPlugin(OfxImageEffectHandle handle,
                       bool supportsParametricParameter,
                       unsigned int majorVersion)
        : ImageEffect(handle)
        , _supportsParametricParameter(supportsParametricParameter)
        , _contrastGamma(majorVersion >= kVersionContrastGamma ? ContrastGammaEnum::eVersion3 : ContrastGammaEnum::eVersion2)
        , _rec709Reference(majorVersion >= kVersionReferenceRec709)
        , _premultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) )
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) )
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _processR(NULL)
        , _processG(NULL)
        , _processB(NULL)
        , _processA(NULL)
        , _range(NULL)
        , _rangesParam(NULL)
        , _luminanceMath(NULL)
        , _clampBlack(NULL)
        , _clampWhite(NULL)
        , _premult(NULL)
        , _premultChannel(NULL)
        , _premultInvert(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _maskFringe(NULL)
        , _premultChanged(NULL)
        , _mixLuminance(NULL)
        , _test(NULL)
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
        fetchColorControlGroup(kGroupMaster, &_masterParamsGroup);
        fetchColorControlGroup(kGroupShadows, &_shadowsParamsGroup);
        fetchColorControlGroup(kGroupMidtones, &_midtonesParamsGroup);
        fetchColorControlGroup(kGroupHighlights, &_highlightsParamsGroup);
        _range = fetchDouble2DParam(kParamRange);
        assert(_range);
        if (_supportsParametricParameter) {
            _rangesParam = fetchParametricParam(kParamColorCorrectToneRanges);
            assert(_rangesParam);
        }
        _luminanceMath = fetchChoiceParam(kParamLuminanceMath);
        assert(_luminanceMath);
        _clampBlack = fetchBooleanParam(kParamClampBlack);
        _clampWhite = fetchBooleanParam(kParamClampWhite);
        assert(_clampBlack && _clampWhite);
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
        _mixLuminance = fetchDoubleParam(kParamMixLuminance);
        _test = fetchBooleanParam(kParamTest);
        assert(_mixLuminance && _test);

        _processR = fetchBooleanParam(kNatronOfxParamProcessR);
        _processG = fetchBooleanParam(kNatronOfxParamProcessG);
        _processB = fetchBooleanParam(kNatronOfxParamProcessB);
        _processA = fetchBooleanParam(kNatronOfxParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        updateProcessAEnabled();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(ColorCorrecterBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    // with ePremultRuleReference and (Un)premult on, alpha is not processed: A is disabled
    bool alphaLeftOut(double time) const
    {
        return (_premultRule == PremultRuleEnum::ePremultRuleReference) && _premult->getValueAtTime(time);
    }

    void updateProcessAEnabled()
    {
        if (_premultRule == PremultRuleEnum::ePremultRuleReference) {
            _processA->setEnabled( !_premult->getValue() );
        }
    }
    void fetchColorControlGroup(const std::string& groupName,
                                ColorControlParamGroup* group)
    {
        assert(group);
        group->enable = (groupName == kGroupMaster) ? 0 : fetchBooleanParam(groupName  + kParamEnable);
        group->saturation = fetchRGBAParam(groupName  + kParamSaturation);
        group->contrast = fetchRGBAParam(groupName +  kParamContrast);
        group->gamma = fetchRGBAParam(groupName  + kParamGamma);
        group->gain = fetchRGBAParam(groupName + kParamGain);
        group->offset = fetchRGBAParam(groupName + kParamOffset);
        assert(group->saturation && group->contrast && group->gamma && group->gain && group->offset);
    }

    void getColorCorrectGroupValues(double time, ColorControlGroup* groupValues, ColorCorrectGroupType type);

    ColorControlParamGroup& getGroup(ColorCorrectGroupType type)
    {
        switch (type) {
        case eGroupMaster:

            return _masterParamsGroup;
        case eGroupShadow:

            return _shadowsParamsGroup;
        case eGroupMidtone:

            return _midtonesParamsGroup;
        case eGroupHighlight:

            return _highlightsParamsGroup;
        default:
            assert(false);
            return _masterParamsGroup;
            break;
        }
    }

private:
    bool _supportsParametricParameter;
    const ContrastGammaEnum _contrastGamma;
    const bool _rec709Reference; // see colorCorrectLuminance()
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    ColorControlParamGroup _masterParamsGroup;
    ColorControlParamGroup _shadowsParamsGroup;
    ColorControlParamGroup _midtonesParamsGroup;
    ColorControlParamGroup _highlightsParamsGroup;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    Double2DParam* _range;
    ParametricParam* _rangesParam;
    ChoiceParam* _luminanceMath;
    BooleanParam* _clampBlack;
    BooleanParam* _clampWhite;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert; // NULL if there is none (kParamPremultInvert is opt-in)
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    BooleanParam* _premultChanged; // set to true the first time the user connects src
    DoubleParam* _mixLuminance;
    BooleanParam* _test;
};


void
ColorCorrectPlugin::getColorCorrectGroupValues(double time,
                                               ColorControlGroup* groupValues,
                                               ColorCorrectGroupType type)
{
    ColorControlParamGroup& group = getGroup(type);
    bool enable = true;

    if (group.enable) {
        group.enable->getValueAtTime(time, enable);
    }
    if (enable) {
        groupValues->saturation.getValueFrom(time, group.saturation);
        groupValues->contrast.getValueFrom(time, group.contrast);
        groupValues->gamma.getValueFrom(time, group.gamma);
        groupValues->gain.getValueFrom(time, group.gain);
        groupValues->offset.getValueFrom(time, group.offset);
    } else {
        groupValues->saturation.set(1.);
        groupValues->contrast.set(1.);
        groupValues->gamma.set(1.);
        groupValues->gain.set(1.);
        groupValues->offset.set(0.);
    }
}

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
ColorCorrectPlugin::setupAndProcess(ColorCorrecterBase &processor,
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
    if ( mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
    }
    if (doMasking) {
        bool maskInvert = _maskInvert->getValueAtTime(time);
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)) );
    }

    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setPremultInvert( (_premultInvert && _premultInvert->getValueAtTime(args.time)) );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    ColorControlGroup masterValues, shadowValues, midtoneValues, highlightValues;
    getColorCorrectGroupValues(time, &masterValues,    eGroupMaster);
    getColorCorrectGroupValues(time, &shadowValues,    eGroupShadow);
    getColorCorrectGroupValues(time, &midtoneValues,   eGroupMidtone);
    getColorCorrectGroupValues(time, &highlightValues, eGroupHighlight);
    LuminanceMathEnum luminanceMath = (LuminanceMathEnum)_luminanceMath->getValueAtTime(time);
    bool premult = _premult ? _premult->getValueAtTime(time) : false;
    int premultChannel = (premult && _premultChannel) ? _premultChannel->getValueAtTime(time) : 3;
    double mix = _mix->getValueAtTime(time);
    bool processR = _processR->getValueAtTime(time);
    bool processG = _processG->getValueAtTime(time);
    bool processB = _processB->getValueAtTime(time);
    const bool processA = _processA->getValueAtTime(time) && !alphaLeftOut(time);
    processor.setPremultRule(_premultRule);
    processor.setMaskClamp(_maskClamp);
    // the hard minimum, for hosts that don't enforce it (NaN gives 0 too)
    double mixLuminance = (std::max)( 0., _mixLuminance->getValueAtTime(time) );
    bool test = _test->getValueAtTime(time);

    processor.setColorControlValues(masterValues, shadowValues, midtoneValues, highlightValues, luminanceMath, premult, premultChannel, mix,
                                    processR, processG, processB, processA, mixLuminance, test, _contrastGamma,
                                    _rec709Reference);
    processor.process();
} // ColorCorrectPlugin::setupAndProcess

// the overridden render function
void
ColorCorrectPlugin::render(const RenderArguments &args)
{
    //std::cout << "render!\n";
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(dstComponents == ePixelComponentRGB || dstComponents == ePixelComponentRGBA);
    double rangeMin, rangeMax;
    const double time = args.time;

    _range->getValueAtTime(time, rangeMin, rangeMax);
    bool clampBlack = _clampBlack->getValueAtTime(time);
    bool clampWhite = _clampWhite->getValueAtTime(time);

    if (dstComponents == ePixelComponentRGBA) {
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            ColorCorrecter<unsigned char, 4, 255, 255> fred(*this, args, _rangesParam, rangeMin, rangeMax, clampBlack, clampWhite);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            ColorCorrecter<unsigned short, 4, 65535, 65535> fred(*this, args, _rangesParam, rangeMin, rangeMax, clampBlack, clampWhite);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            ColorCorrecter<float, 4, 1, 1023> fred(*this, args, _rangesParam, rangeMin, rangeMax, clampBlack, clampWhite);
            setupAndProcess(fred, args);
            break;
        }
        default:
            //std::cout << "depth usupported\n";
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    } else {
        assert(dstComponents == ePixelComponentRGB);
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            ColorCorrecter<unsigned char, 3, 255, 255> fred(*this, args, _rangesParam, rangeMin, rangeMax, clampBlack, clampWhite);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            ColorCorrecter<unsigned short, 3, 65535, 65535> fred(*this, args, _rangesParam, rangeMin, rangeMax, clampBlack, clampWhite);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            ColorCorrecter<float, 3, 1, 1023> fred(*this, args, _rangesParam, rangeMin, rangeMax, clampBlack, clampWhite);
            setupAndProcess(fred, args);
            break;
        }
        default:
            //std::cout << "components usupported\n";
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
    //std::cout << "render! OK\n";
} // ColorCorrectPlugin::render

static bool
groupIsIdentity(const ColorControlGroup& group)
{
    return (group.saturation.r == 1. &&
            group.saturation.g == 1. &&
            group.saturation.b == 1. &&
            group.saturation.a == 1. &&
            group.contrast.r == 1. &&
            group.contrast.g == 1. &&
            group.contrast.b == 1. &&
            group.contrast.a == 1. &&
            group.gamma.r == 1. &&
            group.gamma.g == 1. &&
            group.gamma.b == 1. &&
            group.gamma.a == 1. &&
            group.gain.r == 1. &&
            group.gain.g == 1. &&
            group.gain.b == 1. &&
            group.gain.a == 1. &&
            group.offset.r == 0. &&
            group.offset.g == 0. &&
            group.offset.b == 0. &&
            group.offset.a == 0.);
}

bool
ColorCorrectPlugin::isIdentity(const IsIdentityArguments &args,
                               Clip * &identityClip,
                               double & /*identityTime*/
                            , int& /*view*/, std::string& /*plane*/)
{
    //std::cout << "isIdentity!\n";
    double mix;

    _mix->getValueAtTime(args.time, mix);

    if (ofxsMixClamped(mix, MixClampEnum::eMixClamp) == 0. /*|| (!processR && !processG && !processB && !processA)*/) {
        identityClip = _srcClip;

        return true;
    }

    {
        bool processR;
        bool processG;
        bool processB;
        bool processA;
        _processR->getValueAtTime(args.time, processR);
        _processG->getValueAtTime(args.time, processG);
        _processB->getValueAtTime(args.time, processB);
        _processA->getValueAtTime(args.time, processA);
        if ( alphaLeftOut(args.time) ) {
            processA = false;
        }
        if (!processR && !processG && !processB && !processA) {
            identityClip = _srcClip;

            return true;
        }
    }

    bool clampBlack, clampWhite;
    _clampBlack->getValueAtTime(args.time, clampBlack);
    _clampWhite->getValueAtTime(args.time, clampWhite);
    if ( clampBlack || clampWhite || _test->getValueAtTime(args.time) ) {
        return false;
    }

    ColorControlGroup masterValues, shadowValues, midtoneValues, highlightValues;
    getColorCorrectGroupValues(args.time, &masterValues,    eGroupMaster);
    getColorCorrectGroupValues(args.time, &shadowValues,    eGroupShadow);
    getColorCorrectGroupValues(args.time, &midtoneValues,   eGroupMidtone);
    getColorCorrectGroupValues(args.time, &highlightValues, eGroupHighlight);
    if ( groupIsIdentity(masterValues) &&
         groupIsIdentity(shadowValues) &&
         groupIsIdentity(midtoneValues) &&
         groupIsIdentity(highlightValues) ) {
        identityClip = _srcClip;

        //std::cout << "isIdentity! true\n";
        return true;
    }

    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    //std::cout << "isIdentity! false\n";
    return false;
} // ColorCorrectPlugin::isIdentity

void
ColorCorrectPlugin::changedClip(const InstanceChangedArgs &args,
                                const std::string &clipName)
{
    ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
}

void
ColorCorrectPlugin::changedParam(const InstanceChangedArgs &args,
                                 const std::string &paramName)
{
    const double time = args.time;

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
}

mDeclarePluginFactoryVersioned(ColorCorrectPluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
ColorCorrectPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    //std::cout << "describe!\n";
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription kParamPremultAutoDescription);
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
    //std::cout << "describe! OK\n";

#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

static void
defineRGBAScaleParam(ImageEffectDescriptor &desc,
                     const std::string &name,
                     const std::string &label,
                     const std::string &hint,
                     GroupParamDescriptor *parent,
                     PageParamDescriptor* page,
                     double def,
                     double min,
                     double max)
{
    RGBAParamDescriptor *param = desc.defineRGBAParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def, def, def, def);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
    param->setDisplayRange(min, min, min, min, max, max, max, max);
    if (parent) {
        param->setParent(*parent);
    }
    if (page) {
        page->addChild(*param);
    }
}

static void
defineColorGroup(const std::string& groupName,
                 const std::string& hint,
                 PageParamDescriptor* page,
                 ImageEffectDescriptor &desc,
                 bool open)
{
    GroupParamDescriptor* group = desc.defineGroupParam(groupName);

    if (group) {
        group->setLabel(groupName);
        group->setHint(hint);
        group->setOpen(open);
        if (page) {
            page->addChild(*group);
        }
    }

    if (groupName != kGroupMaster) {
        BooleanParamDescriptor *param = desc.defineBooleanParam(groupName + kParamEnable);
        param->setLabel(kParamEnable);
        param->setHint("When checked, " + groupName + " correction is enabled.");
        param->setDefault(true);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    defineRGBAScaleParam(desc, groupName + kParamSaturation, kParamSaturation, hint, group, page, 1, 0, 4);
    defineRGBAScaleParam(desc, groupName + kParamContrast,   kParamContrast,   hint, group, page, 1, 0, 4);
    defineRGBAScaleParam(desc, groupName + kParamGamma,      kParamGamma,      hint, group, page, 1, 0.2, 5);
    defineRGBAScaleParam(desc, groupName + kParamGain,       kParamGain,       hint, group, page, 1, 0, 4);
    defineRGBAScaleParam(desc, groupName + kParamOffset,     kParamOffset,     hint, group, page, 0, -1, 1);
}

template<unsigned int majorVersion>
void
ColorCorrectPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                           ContextEnum context)
{
    //std::cout << "describeInContext!\n";
    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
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

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessR);
        param->setLabel(kParamProcessRLabel);
        param->setHint(kParamProcessRHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessG);
        param->setLabel(kParamProcessGLabel);
        param->setHint(kParamProcessGHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessB);
        param->setLabel(kParamProcessBLabel);
        param->setHint(kParamProcessBHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessA);
        param->setLabel(kParamProcessALabel);
        param->setHint(kParamProcessAHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }

    defineColorGroup(kGroupMaster, "", page, desc, true);
    defineColorGroup(kGroupShadows, "", page, desc, false);
    defineColorGroup(kGroupMidtones, "", page, desc, false);
    defineColorGroup(kGroupHighlights, "", page, desc, false);
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamTest);
        param->setLabel(kParamTestLabel);
        param->setHint(kParamTestHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        PageParamDescriptor* ranges = desc.definePageParam("Ranges");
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
            if (ranges) {
                ranges->addChild(*param);
            }
        }
        // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
        const bool supportsParametricParameter = getImageEffectHostDescription()->supportsParametricParameter;
        if (supportsParametricParameter) {
            ParametricParamDescriptor* param = desc.defineParametricParam(kParamColorCorrectToneRanges);
            assert(param);
            param->setLabel(kParamColorCorrectToneRangesLabel);
            param->setHint(kParamColorCorrectToneRangesHint);
            
            // define it as two dimensional
            param->setDimension(2);
            
            param->setDimensionLabel(kParamColorCorrectToneRangesDim0, 0);
            param->setDimensionLabel(kParamColorCorrectToneRangesDim1, 1);
            
            // set the UI colour for each dimension
            const OfxRGBColourD shadow   = {0.6, 0.4, 0.6};
            const OfxRGBColourD highlight  =  {0.8, 0.7, 0.6};
            param->setUIColour( 0, shadow );
            param->setUIColour( 1, highlight );
            
            // set the min/max parametric range to 0..1
            param->setRange(0.0, 1.0);
            // set the default Y range to 0..1 for all dimensions
            param->setDimensionDisplayRange(0., 1., 0);
            param->setDimensionDisplayRange(0., 1., 1);
            
            param->addControlPoint(0, // curve to set
                                   0.0,         // time, ignored in this case, as we are not adding a key
                                   0.0,         // parametric position, zero
                                   1.0,         // value to be, 0
                                   false);         // don't add a key
            param->addControlPoint(0, 0.0, 0.09, 0.0, false);
            
            param->addControlPoint(1, 0.0, 0.5, 0.0, false);
            param->addControlPoint(1, 0.0, 1.0, 1.0, false);
            if (ranges) {
                ranges->addChild(*param);
            }
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamLuminanceMath);
        param->setLabel(kParamLuminanceMathLabel);
        param->setHint(kParamLuminanceMathHint);
        assert(param->getNOptions() == eLuminanceMathRec709);
        if (majorVersion >= kVersionReferenceRec709) {
            param->appendOption(kParamLuminanceMathOptionRec709Weights);
        } else {
            param->appendOption(kParamLuminanceMathOptionRec709);
        }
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

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams( desc, page, /*premultInvert=*/ true, ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamMixLuminance);
        param->setLabel(kParamMixLuminanceLabel);
        param->setHint(kParamMixLuminanceHint);
        param->setDefault(0.);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    ofxsMixDescribeParams(desc, page);
    //std::cout << "describeInCotext! OK\n";

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // ColorCorrectPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
ColorCorrectPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                        ContextEnum /*context*/)
{
    // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
    const bool supportsParametricParameter = getImageEffectHostDescription()->supportsParametricParameter;

    return new ColorCorrectPlugin(handle, supportsParametricParameter, majorVersion);
}

static ColorCorrectPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
// version 2: Clamp Black is on by default, and Contrast leaves negative values unchanged
static ColorCorrectPluginFactory<2> p_v2(kPluginIdentifier, kPluginVersionMinorV2);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p_v2)

OFXS_NAMESPACE_ANONYMOUS_EXIT
