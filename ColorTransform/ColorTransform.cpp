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
 * OFX ColorTransform plugin.
 */

#include <cmath>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h" // ofxsMaskRoDExcludesRenderWindow
#include "ofxsMacros.h"
#include "ofxsLut.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

// The hue of HSV, HSL and HSI is a fraction of the hue circle (OFXS_HUE_CIRCLE in SupportExt's ofxsLut.h).
#define kHueNote "For RGB in [0,1], H is in [0,1] (a fraction of the hue circle, not degrees; it can round to 1): red is 0, yellow 1/6, green 1/3, cyan 1/2, blue 2/3 and magenta 5/6."
#define kAsGivenRGBToNote \
    "The conversion uses the RGB values as they are given: no transfer function (gamma) is applied. " \
    "HSV and HSL are usually computed on display-referred values, e.g. sRGB-encoded ones: " \
    "on linear (scene-referred) values, the result has other hues and saturations. " \
    "To get the display-referred values, convert the input to the display colour space first (and back after the inverse conversion)."
#define kAsGivenToRGBNote \
    "The output RGB values are given as computed: no transfer function (gamma) is applied, " \
    "so they are in the colour encoding of the input of the forward conversion."
// the Transfer Function parameter (see kParamTransferFunction)
#define kTransferHSVHSLNote \
    "This is Transfer Function None, the default. With Transfer Function sRGB, linear RGB is encoded with the sRGB transfer function (IEC 61966-2-1) without clamping: " \
    "it is continued below 0 by its linear segment and above 1 by its power curve; " \
    "the colours whose largest and smallest components add up to less than 0 are converted negated, with a negative V or L, " \
    "and the HSL saturation is (max - min) / (max + min) where L is at most 0.5, (max - min) / (2 - max - min) elsewhere, not clamped " \
    "(the formula is chosen by the signed L; S is 1, and H 0, where they are not finite or 1/0)."
#define kTransferHSVHSLToRGBNote \
    "This is Transfer Function None, the default. With Transfer Function sRGB, the result is decoded to linear RGB with the inverse of the sRGB transfer function " \
    "(continued below 0 and above 1): the inverse of the forward conversion with Transfer Function sRGB."
#define kTransfer709Note \
    "With Transfer Function sRGB (Rec.709 is the default), linear RGB is encoded with the sRGB transfer function (IEC 61966-2-1) without clamping: " \
    "it is continued below 0 by its linear segment and above 1 by its power curve; " \
    "the matrix is the exact BT.709 one, Y' = 0.2126 R' + 0.7152 G' + 0.0722 B', Pb = (B' - Y') / 1.8556, Pr = (R' - Y') / 1.5748"
#define kTransfer709YCbCrNote kTransfer709Note \
    ", and Y'CbCr is Y' = 16/255 + (219/255) Y'(0-1), Cb = 0.5 + (224/255) Pb, Cr = 0.5 + (224/255) Pr (Cb and Cr centred on 0.5, not 128/255)."
#define kTransfer709ToRGBNote \
    "With Transfer Function sRGB (Rec.709 is the default), the inverse of the forward conversion with Transfer Function sRGB: " \
    "the matrix of that conversion, then the inverse of the sRGB transfer function (continued below 0 and above 1, no clamping)."

#define kPluginRGBToHSVName "RGBToHSV"
#define kPluginRGBToHSVDescription "Convert from RGB to the HSV color model (hue, saturation, value, as defined by A. R. Smith in 1978).\n" \
    kHueNote " V = max(R,G,B), in the units of RGB. S = (max(R,G,B) - min(R,G,B)) / max(R,G,B), in [0,1] for non-negative RGB (0 if V is 0).\n" \
    kAsGivenRGBToNote "\n" kTransferHSVHSLNote
#define kPluginRGBToHSVIdentifier "net.sf.openfx.RGBToHSV"

#define kPluginHSVToRGBName "HSVToRGB"
#define kPluginHSVToRGBDescription "Convert from the HSV color model (hue, saturation, value, as defined by A. R. Smith in 1978) to RGB: the inverse of RGBToHSV for RGB in [0,1]. " \
    "H is wrapped into the hue circle.\n" \
    kHueNote " V is in the units of RGB, S in [0,1].\n" \
    kAsGivenToRGBNote "\n" kTransferHSVHSLToRGBNote
#define kPluginHSVToRGBIdentifier "net.sf.openfx.HSVToRGB"

#define kPluginRGBToHSLName "RGBToHSL"
#define kPluginRGBToHSLDescription "Convert from RGB to the HSL color model (hue, saturation, lightness, as defined by Joblove and Greenberg in 1978).\n" \
    kHueNote " L = (max(R,G,B) + min(R,G,B)) / 2, in the units of RGB. S is in [0,1]: it is computed from the largest and smallest components clamped to [0,1].\n" \
    kAsGivenRGBToNote "\n" kTransferHSVHSLNote
#define kPluginRGBToHSLIdentifier "net.sf.openfx.RGBToHSL"

#define kPluginHSLToRGBName "HSLToRGB"
#define kPluginHSLToRGBDescription "Convert from the HSL color model (hue, saturation, lightness, as defined by Joblove and Greenberg in 1978) to RGB: the inverse of RGBToHSL for RGB in [0,1]. " \
    "H is wrapped into the hue circle.\n" \
    kHueNote " L is in the units of RGB, S in [0,1].\n" \
    kAsGivenToRGBNote "\n" kTransferHSVHSLToRGBNote
#define kPluginHSLToRGBIdentifier "net.sf.openfx.HSLToRGB"

#define kHSIAbout \
    "The HSI colour space (hue, saturation and intensity) attempts to produce a more intuitive representation of colour. The I axis represents the luminance information. The H and S axes are polar coordinates on the plane orthogonal to I. H is the angle, specified such that red is at zero, green at one third of the hue circle, and blue at two thirds. Hue thus represents what humans implicitly understand as colour. S is the magnitude of the colour vector projected in the plane orthogonal to I, and so represents the difference between pastel colours (low saturation) and vibrant colours (high saturation). The main drawback of this colour space is that hue is undefined if saturation is zero, making error propagation in transformations from the RGB colour space more complicated.\n" \
    "It should also be noted that, although the HSI colour space may be more intuitive, is not \"perceptual\", in the sense that small displacements of equal size in different parts of the colour space will be perceived by human observers as changes of different magnitude. Attempts have been made to define such colour spaces: CIE-LAB and CIE-LUV are two examples."

#define kPluginRGBToHSIName "RGBToHSI"
#define kPluginRGBToHSIDescription "Convert from RGB to the HSI color model (hue, saturation, intensity, as defined by Gonzalez and Woods in 1992).\n" \
    kHueNote " I = (R+G+B)/3, in the units of RGB. S = 1 - min(R,G,B)/I, in [0,1] for non-negative RGB (0 if I is 0).\n" \
    "The conversion uses the RGB values as they are given: no transfer function (gamma) is applied.\n" \
    kHSIAbout
#define kPluginRGBToHSIIdentifier "net.sf.openfx.RGBToHSI"

#define kPluginHSIToRGBName "HSIToRGB"
#define kPluginHSIToRGBDescription "Convert from the HSI color model (hue, saturation, intensity, as defined by Gonzalez and Woods in 1992) to RGB: the inverse of RGBToHSI for RGB in [0,1]. " \
    "H is wrapped into the hue circle.\n" \
    kHueNote " I is in the units of RGB, S in [0,1].\n" \
    kAsGivenToRGBNote "\n" \
    kHSIAbout
#define kPluginHSIToRGBIdentifier "net.sf.openfx.HSIToRGB"

// The transfer functions of the Y'CbCr, Y'PbPr and Y'UV conversions (SupportExt's ofxsLut.h):
// the 601 ones use sRGB, not the SMPTE ST 170M OETF (which is the BT.709 one).
// These conversions follow the standards cited in their descriptions. With Transfer Function sRGB,
// RGBToHSV, RGBToHSL, the 709 Y'CbCr and Y'PbPr conversions and their inverses match the
// colorspace conversion of the reference host (#296).
#define kEncodeSRGB "Linear RGB is first encoded to R'G'B' with the sRGB transfer function (IEC 61966-2-1; not the SMPTE ST 170M one, which is the Rec.709 one); negative values become 0."
#define kDecodeSRGB "R'G'B' is then decoded to linear RGB with the sRGB transfer function (IEC 61966-2-1); negative values become 0."
#define kEncodeRec709 "Linear RGB is first encoded to R'G'B' with the Rec.709 transfer function (the OETF of ITU-R BT.709-6, with the more precise constants of ITU-R BT.2020-2); negative values become 0."
#define kDecodeRec709 "R'G'B' is then decoded to linear RGB with the inverse of the Rec.709 OETF; negative values become 0."
#define kYCbCrRange "Y'CbCr is in the video (studio) range, as 8-bit code values divided by 255 (the quantization of ITU-R BT.601-7 and BT.709-6): Y' goes from 16/255 (black) to 235/255 (white), and Cb and Cr from 16/255 to 240/255, with 128/255 for neutral colours."
#define kYPbPrRange "Y' goes from 0 (black) to 1 (white), Pb and Pr from -0.5 to 0.5, with 0 for neutral colours."
#define kYUVRange "Y' goes from 0 (black) to 1 (white), U from -0.436 to 0.436 and V from -0.615 to 0.615, with 0 for neutral colours."
#define kMatrix601 "The matrix is the ITU-R BT.601-7 one (Kr = 0.299, Kb = 0.114)."
#define kMatrix709 "The matrix is the ITU-R BT.709-6 one (Kr = 0.2126, Kb = 0.0722)."

#define kPluginRGBToYCbCr601Name "RGBToYCbCr601"
#define kPluginRGBToYCbCr601Description "Convert from linear RGB to the Y'CbCr color model (ITU-R BT.601).\n" \
    kEncodeSRGB " " kMatrix601 " " kYCbCrRange
#define kPluginRGBToYCbCr601Identifier "net.sf.openfx.RGBToYCbCr601"

#define kPluginYCbCrToRGB601Name "YCbCrToRGB601"
#define kPluginYCbCrToRGB601Description "Convert from the Y'CbCr color model (ITU-R BT.601) to linear RGB: the inverse of RGBToYCbCr601 for RGB in [0,1].\n" \
    kYCbCrRange " " kMatrix601 " " kDecodeSRGB
#define kPluginYCbCrToRGB601Identifier "net.sf.openfx.YCbCrToRGB601"

#define kPluginRGBToYCbCr709Name "RGBToYCbCr709"
#define kPluginRGBToYCbCr709Description "Convert from linear RGB to the Y'CbCr color model (ITU-R BT.709).\n" \
    kEncodeRec709 " " kMatrix709 " " kYCbCrRange "\n" kTransfer709YCbCrNote
#define kPluginRGBToYCbCr709Identifier "net.sf.openfx.RGBToYCbCr709"

#define kPluginYCbCrToRGB709Name "YCbCrToRGB709"
#define kPluginYCbCrToRGB709Description "Convert from the Y'CbCr color model (ITU-R BT.709) to linear RGB: the inverse of RGBToYCbCr709 for RGB in [0,1].\n" \
    kYCbCrRange " " kMatrix709 " " kDecodeRec709 "\n" kTransfer709ToRGBNote
#define kPluginYCbCrToRGB709Identifier "net.sf.openfx.YCbCrToRGB709"

#define kPluginRGBToYPbPr601Name "RGBToYPbPr601"
#define kPluginRGBToYPbPr601Description "Convert from linear RGB to the Y'PbPr color model (ITU-R BT.601).\n" \
    kEncodeSRGB " " kMatrix601 " " kYPbPrRange
#define kPluginRGBToYPbPr601Identifier "net.sf.openfx.RGBToYPbPr601"

#define kPluginYPbPrToRGB601Name "YPbPrToRGB601"
#define kPluginYPbPrToRGB601Description "Convert from the Y'PbPr color model (ITU-R BT.601) to linear RGB: the inverse of RGBToYPbPr601 for RGB in [0,1].\n" \
    kYPbPrRange " " kMatrix601 " " kDecodeSRGB
#define kPluginYPbPrToRGB601Identifier "net.sf.openfx.YPbPrToRGB601"

#define kPluginRGBToYPbPr709Name "RGBToYPbPr709"
#define kPluginRGBToYPbPr709DescriptionV1 "Convert from linear RGB to the Y'PbPr color model (ITU-R BT.709).\n" \
    kEncodeRec709 " " kMatrix709 " " kYPbPrRange
#define kPluginRGBToYPbPr709Description kPluginRGBToYPbPr709DescriptionV1 "\n" kTransfer709Note "."
#define kPluginRGBToYPbPr709Identifier "net.sf.openfx.RGBToYPbPr709"

#define kPluginYPbPrToRGB709Name "YPbPrToRGB709"
#define kPluginYPbPrToRGB709Description "Convert from the Y'PbPr color model (ITU-R BT.709) to linear RGB: the inverse of RGBToYPbPr709 for RGB in [0,1].\n" \
    kYPbPrRange " " kMatrix709 " " kDecodeRec709 "\n" kTransfer709ToRGBNote
#define kPluginYPbPrToRGB709Identifier "net.sf.openfx.YPbPrToRGB709"

#define kPluginRGBToYUV601Name "RGBToYUV601"
#define kPluginRGBToYUV601Description "Convert from linear RGB to the Y'UV color model (ITU-R BT.601).\n" \
    kEncodeSRGB " " kMatrix601 " " kYUVRange
#define kPluginRGBToYUV601Identifier "net.sf.openfx.RGBToYUV601"

#define kPluginYUVToRGB601Name "YUVToRGB601"
#define kPluginYUVToRGB601Description "Convert from the Y'UV color model (ITU-R BT.601) to linear RGB: the inverse of RGBToYUV601 for RGB in [0,1].\n" \
    kYUVRange " " kMatrix601 " " kDecodeSRGB
#define kPluginYUVToRGB601Identifier "net.sf.openfx.YUVToRGB601"

#define kPluginRGBToYUV709Name "RGBToYUV709"
#define kPluginRGBToYUV709Description "Convert from linear RGB to the Y'UV color model (ITU-R BT.709).\n" \
    kEncodeRec709 " " kMatrix709 " " kYUVRange
#define kPluginRGBToYUV709Identifier "net.sf.openfx.RGBToYUV709"

#define kPluginYUVToRGB709Name "YUVToRGB709"
#define kPluginYUVToRGB709Description "Convert from the Y'UV color model (ITU-R BT.709) to linear RGB: the inverse of RGBToYUV709 for RGB in [0,1].\n" \
    kYUVRange " " kMatrix709 " " kDecodeRec709
#define kPluginYUVToRGB709Identifier "net.sf.openfx.YUVToRGB709"

#define kPluginRGBToYIQName "RGBToYIQ"
#define kPluginRGBToYIQDescription "Convert from RGB to YIQ color model (NTSC 1953, FCC; assuming sRGB/Rec.709 primaries). RGB is gamma-compressed using the sRGB Opto-Electronic Transfer Function (OETF) before conversion. I and Q may be negative, so only floating-point images are supported."
#define kPluginRGBToYIQIdentifier "net.sf.openfx.RGBToYIQ"

#define kPluginYIQToRGBName "YIQToRGB"
#define kPluginYIQToRGBDescription "Convert from YIQ color model (NTSC 1953, FCC; assuming sRGB/Rec.709 primaries) to RGB. RGB is gamma-decompressed using the sRGB Electro-Optical Transfer Function (EOTF) after conversion. I and Q may be negative, so only floating-point images are supported."
#define kPluginYIQToRGBIdentifier "net.sf.openfx.YIQToRGB"

#define kPluginRGBToYDbDrName "RGBToYDbDr"
#define kPluginRGBToYDbDrDescription "Convert from RGB to YDbDr color model (SECAM; assuming sRGB/Rec.709 primaries). RGB is gamma-compressed using the sRGB Opto-Electronic Transfer Function (OETF) before conversion. Db and Dr may be negative, so only floating-point images are supported."
#define kPluginRGBToYDbDrIdentifier "net.sf.openfx.RGBToYDbDr"

#define kPluginYDbDrToRGBName "YDbDrToRGB"
#define kPluginYDbDrToRGBDescription "Convert from YDbDr color model (SECAM; assuming sRGB/Rec.709 primaries) to RGB. RGB is gamma-decompressed using the sRGB Electro-Optical Transfer Function (EOTF) after conversion. Db and Dr may be negative, so only floating-point images are supported."
#define kPluginYDbDrToRGBIdentifier "net.sf.openfx.YDbDrToRGB"


#define kPluginRGB709ToXYZName "RGB709ToXYZ"
#define kPluginRGB709ToXYZDescription "Convert from RGB (Rec.709 with D65 illuminant) to XYZ color model. X, Y and Z are in the same units as RGB."
#define kPluginRGB709ToXYZIdentifier "net.sf.openfx.RGB709ToXYZ"

#define kPluginXYZToRGB709Name "XYZToRGB709"
#define kPluginXYZToRGB709Description "Convert from XYZ color model to RGB (Rec.709 with D65 illuminant). X, Y and Z are in the same units as RGB."
#define kPluginXYZToRGB709Identifier "net.sf.openfx.XYZToRGB709"

#define kPluginRGB709ToLabName "RGB709ToLab"
#define kPluginRGB709ToLabDescription "Convert from RGB (Rec.709 with D65 illuminant) to the CIE L*a*b* color model. The L*a*b* coordinates are divided by 100 for better visualization."
#define kPluginRGB709ToLabIdentifier "net.sf.openfx.RGB709ToLab"

#define kPluginLabToRGB709Name "LabToRGB709"
#define kPluginLabToRGB709Description "Convert from the CIE L*a*b* color model to RGB (Rec.709 with D65 illuminant). The L*a*b* coordinates are divided by 100 for better visualization."
#define kPluginLabToRGB709Identifier "net.sf.openfx.LabToRGB709"

#define kPluginXYZToLabName "XYZToLab"
#define kPluginXYZToLabDescription "Convert from CIE XYZ color space to CIE L*a*b* color space. The L*a*b* coordinates are divided by 100 for better visualization."
#define kPluginXYZToLabIdentifier "net.sf.openfx.XYZToLab"

#define kPluginLabToXYZName "LabToXYZ"
#define kPluginLabToXYZDescription "Convert from CIE L*a*b* color space to CIE XYZ color space. The L*a*b* coordinates are divided by 100 for better visualization."
#define kPluginLabToXYZIdentifier "net.sf.openfx.LabToXYZ"

#define kPluginXYZToxyYName "XYZToxyY"
#define kPluginXYZToxyYDescription "Convert from CIE XYZ color space to CIE xyY color space."
#define kPluginXYZToxyYIdentifier "net.sf.openfx.XYZToxyY"

#define kPluginxyYToXYZName "xyYToXYZ"
#define kPluginxyYToXYZDescription "Convert from CIE xyY color space to CIE XYZ color space."
#define kPluginxyYToXYZIdentifier "net.sf.openfx.xyYToXYZ"

#define kPluginGrouping "Color/Transform"

// history:
// 1.0 initial version
//     (later, plugins were named more consistently and a few conversions were added, without changing the version)
// 1.1 HSVToRGB, HSLToRGB, HSIToRGB wrap the hue into the hue circle (bug fix: HSV and HSL gave
//     magenta for hues in [-1, -5/6) mod 1, and HSI was not periodic for out-of-range hues);
//     RGBToHSL takes the hue from the unclamped channels and the saturation from the colour
//     clamped to [0,1] (bug fix #399: (2, 0.5, 0) gave H 0.917, not 0.042, and the grey (2, 2, 2) gave S 1);
//     all conversions released as 1.0, including version 1 of the signedOutput() conversions
//     (kept for backward compatibility): NaN/inf-safe premultiply (SupportExt #73, #79); a Mask input and the
//     Mask and Mix parameters (the defaults keep the output) (#296);
//     RGBToHSV, HSVToRGB, RGBToHSL, HSLToRGB, RGBToYCbCr709, YCbCrToRGB709 and YPbPrToRGB709 (and RGBToYPbPr709 2.0):
//     a Transfer Function parameter (#296), whose default (None for HSV and HSL, Rec.709 for the 709 conversions)
//     keeps the output; sRGB gives the conventions of the reference host's colorspace conversion (see
//     kTransferHSVHSLNote and kTransfer709Note)
// 1.0 RGBToYIQ, YIQToRGB, RGBToYDbDr, YDbDrToRGB: initial version (with the Mask input and Mix, see 1.1)
// 2.0 RGBToYPbPr601, RGBToYPbPr709, RGBToYUV601, RGBToYUV709, RGB709ToLab, XYZToLab only:
//     only support float images, because their output may be negative (version 1 clamps negative
//     values to 0 on 8-bit and 16-bit images); NaN/inf-safe premultiply (SupportExt #73, #79); a Mask input and
//     the Mask and Mix parameters (#296). The other conversions stayed at version 1 until the (un)premult 2.0 below.
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// 2.0 the conversions with Unpremult or Premult (fromRGB() and toRGB(); the signedOutput() conversions in their
//     version 2, unreleased, and RGBToYIQ, YIQToRGB, RGBToYDbDr, YDbDrToRGB in their version 1, unreleased, in
//     place): the (un)premult rule of the reference host (SupportExt #414). Unpremult divides the colour by alpha
//     only where it is in (0, 1) (no FLT_EPSILON threshold) and keeps it elsewhere; Premult multiplies it by the
//     input alpha where it is in (0, 1), gives black where it is 0 or less, and keeps it where it is 1 or more.
//     Version 1 divided by any alpha above FLT_EPSILON (above 1 too) and multiplied by any alpha >= 0.
// #557, in all the versions (no release had the Mask input): the weight of the mask (after Invert Mask and Fringe)
//     times Mix is clamped to [0, 1], as in the reference host: a mask outside [0, 1] does not extrapolate the effect
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.
#define kPluginNewVersionMinor 0 // minor version of the conversions added after version 1.0 was released (YIQ, YDbDr)
#define kPluginSignedOutputVersionMajor 2 // version of the conversions with a signed output (see signedOutput())
#define kPluginPremultReferenceVersionMajor 2 // version of the conversions with (un)premult and ePremultRuleReference
#define kPluginPremultReferenceVersionMinor 0
#define kPluginSignedOutputVersionMinor 0

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamPremultRGBToXXXLabel "Unpremult"
#define kParamPremultRGBToXXXHint \
    "Divide the image by the alpha channel before processing. " \
    "Use if the input images are premultiplied."

#define kParamPremultXXXToRGBLabel "Premult"
#define kParamPremultXXXToRGBHint \
    "Multiply the image by the alpha channel after processing. " \
    "Use to get premultiplied output images."
// the hints of the versions with PremultRuleEnum::ePremultRuleReference
#define kParamPremultRGBToXXXHintReference \
    "Divide the color by the alpha channel before processing, where alpha is between 0 and 1; elsewhere the " \
    "color is converted as it is. The alpha itself is left unchanged. Use if the input images are premultiplied."
#define kParamPremultXXXToRGBHintReference \
    "Multiply the color by the alpha channel after processing: the color is black where alpha is 0 or less, " \
    "and left as it is where alpha is 1 or more. The alpha itself is left unchanged. " \
    "Use to get premultiplied output images."

// The Transfer Function: the default keeps the conventions of the conversion; sRGB gives the conventions of
// the reference host's colorspace conversion (#296)
#define kParamTransferFunction "transferFunction"
#define kParamTransferFunctionLabel "Transfer Function"
#define kParamTransferFunctionHint \
    "The conventions of the conversion. The default keeps the ones in the description; sRGB gives the conventions " \
    "for linear RGB with the sRGB transfer function without clamping: for HSV and HSL, negated colours where max + min is negative and an unclamped HSL saturation; for the 709 conversions, the exact BT.709 matrix and Cb/Cr centred on 0.5 (see the description)."
#define kParamTransferFunctionOptionNone "None", "RGB is converted as given (the conventions in the description).", "none"
#define kParamTransferFunctionOptionRec709 "Rec.709", "Linear RGB and R'G'B' are related by the Rec.709 transfer function (the conventions in the description).", "rec709"
#define kParamTransferFunctionOptionSRGB "sRGB", "Linear RGB and R'G'B' are related by the sRGB transfer function, without clamping, with the conventions in the description for this option.", "srgb"

enum TransferFunctionEnum
{
    eTransferFunctionDefault = 0, // None (HSV, HSL) or Rec.709 (the 709 conversions): the conventions of the description
    eTransferFunctionSRGB, // the conventions of the reference host's colorspace conversion
};


enum ColorTransformEnum
{
    eColorTransformRGBToHSV,
    eColorTransformHSVToRGB,
    eColorTransformRGBToHSL,
    eColorTransformHSLToRGB,
    eColorTransformRGBToHSI,
    eColorTransformHSIToRGB,
    eColorTransformRGBToYCbCr601,
    eColorTransformYCbCrToRGB601,
    eColorTransformRGBToYCbCr709,
    eColorTransformYCbCrToRGB709,
    eColorTransformRGBToYPbPr601,
    eColorTransformYPbPrToRGB601,
    eColorTransformRGBToYPbPr709,
    eColorTransformYPbPrToRGB709,
    eColorTransformRGBToYUV601,
    eColorTransformYUVToRGB601,
    eColorTransformRGBToYUV709,
    eColorTransformYUVToRGB709,
    eColorTransformRGBToYIQ,
    eColorTransformYIQToRGB,
    eColorTransformRGBToYDbDr,
    eColorTransformYDbDrToRGB,
    eColorTransformRGB709ToXYZ,
    eColorTransformXYZToRGB709,
    eColorTransformRGB709ToLab,
    eColorTransformLabToRGB709,
    eColorTransformXYZToLab,
    eColorTransformLabToXYZ,
    eColorTransformXYZToxyY,
    eColorTransformxyYToXYZ,
};

#define toRGB(e)   ( (e) == eColorTransformHSVToRGB || \
                     (e) == eColorTransformHSLToRGB || \
                     (e) == eColorTransformHSIToRGB || \
                     (e) == eColorTransformYCbCrToRGB601 || \
                     (e) == eColorTransformYCbCrToRGB709 || \
                     (e) == eColorTransformYPbPrToRGB601 || \
                     (e) == eColorTransformYPbPrToRGB709 || \
                     (e) == eColorTransformYUVToRGB601 || \
                     (e) == eColorTransformYUVToRGB709 || \
                     (e) == eColorTransformYIQToRGB || \
                     (e) == eColorTransformYDbDrToRGB || \
                     (e) == eColorTransformXYZToRGB709 || \
                     (e) == eColorTransformLabToRGB709 )

#define fromRGB(e) ( !toRGB(e) && ( (e) != eColorTransformXYZToLab ) && ( (e) != eColorTransformLabToXYZ ) && ( (e) != eColorTransformXYZToxyY ) && ( (e) != eColorTransformxyYToXYZ ) )

// conversions whose output components are signed, even for an input in the [0,1] range
// (Pb, Pr, U, V, a* and b*), which is not representable in 8-bit or 16-bit images
#define signedOutput(e) ( (e) == eColorTransformRGBToYPbPr601 || \
                          (e) == eColorTransformRGBToYPbPr709 || \
                          (e) == eColorTransformRGBToYUV601 || \
                          (e) == eColorTransformRGBToYUV709 || \
                          (e) == eColorTransformRGB709ToLab || \
                          (e) == eColorTransformXYZToLab )

// RGBToHSV, HSVToRGB, RGBToHSL and HSLToRGB
constexpr bool
isHSVHSL(ColorTransformEnum e)
{
    return (e == eColorTransformRGBToHSV) || (e == eColorTransformHSVToRGB) ||
           (e == eColorTransformRGBToHSL) || (e == eColorTransformHSLToRGB);
}

// The conversions with the Transfer Function parameter (of the given major version): the HSV and HSL ones,
// and the 709 Y'CbCr and Y'PbPr ones (RGBToYPbPr709 2 only: version 1 is obsolete)
constexpr bool
hasTransferFunction(ColorTransformEnum e,
                    unsigned int majorVersion)
{
    return isHSVHSL(e) ||
           (e == eColorTransformRGBToYCbCr709) || (e == eColorTransformYCbCrToRGB709) ||
           (e == eColorTransformYPbPrToRGB709) ||
           ( (e == eColorTransformRGBToYPbPr709) && (majorVersion >= kPluginSignedOutputVersionMajor) );
}

// conversions with signed components (I, Q, Db, Dr) on input or output, which were
// added after the signedOutput() conversions became float-only: they only have a
// version 1, and it only supports float images
#define floatOnlyAllVersions(e) ( (e) == eColorTransformRGBToYIQ || \
                             (e) == eColorTransformYIQToRGB || \
                             (e) == eColorTransformRGBToYDbDr || \
                             (e) == eColorTransformYDbDrToRGB )

// The first major version of a conversion with Unpremult or Premult that uses PremultRuleEnum::ePremultRuleReference:
// 1 for the conversions that no release shipped (YIQ, YDbDr), 2 for the others
constexpr unsigned int
premultReferenceMajor(ColorTransformEnum e)
{
    return floatOnlyAllVersions(e) ? 1 : kPluginPremultReferenceVersionMajor;
}

// YIQ (NTSC 1953, FCC), applied to gamma-compressed R'G'B'.
// The precise form is used: U = 0.492111(B'-Y') and V = 0.877283(R'-Y') rotated by 33 degrees
// (the rounded 1953 formula I = 0.74(R'-Y') - 0.27(B'-Y'), Q = 0.48(R'-Y') + 0.41(B'-Y') differs by < 0.005).
// Forward coefficients from https://en.wikipedia.org/wiki/YIQ (FCC NTSC standard);
// the inverse is the exact (double-precision) inverse of the forward matrix.
static inline void
rgb_to_yiq(float r, float g, float b, float *y, float *i, float *q)
{
    *y = 0.299f    * r + 0.587f    * g + 0.114f    * b;
    *i = 0.595716f * r - 0.274453f * g - 0.321263f * b;
    *q = 0.211456f * r - 0.522591f * g + 0.311135f * b;
}

static inline void
yiq_to_rgb(float y, float i, float q, float *r, float *g, float *b)
{
    *r = y + 0.9562957198f * i + 0.6210244165f * q;
    *g = y - 0.2721220993f * i - 0.6473805968f * q;
    *b = y - 1.1069890167f * i + 1.7046149984f * q;
}

// YDbDr (SECAM), applied to gamma-compressed R'G'B'.
// Forward coefficients from https://en.wikipedia.org/wiki/YDbDr (SECAM standard);
// the inverse is the exact (double-precision) inverse of the forward matrix.
static inline void
rgb_to_ydbdr(float r, float g, float b, float *y, float *db, float *dr)
{
    *y  =  0.299f * r + 0.587f * g + 0.114f * b;
    *db = -0.450f * r - 0.883f * g + 1.333f * b;
    *dr = -1.333f * r + 1.116f * g + 0.217f * b;
}

static inline void
ydbdr_to_rgb(float y, float db, float dr, float *r, float *g, float *b)
{
    *r = y + 0.0000923037f * db - 0.5259126307f * dr;
    *g = y - 0.1291328989f * db + 0.2678993282f * dr;
    *b = y + 0.6646790600f * db - 0.0000792025f * dr;
}

// With Transfer Function sRGB, RGBToHSV and RGBToHSL convert the colours whose largest and smallest
// components add up to less than 0 negated (as the tests/nuke reference)
static inline bool
isConvertedNegated(float r,
                   float g,
                   float b)
{
    return ( (std::max)((std::max)(r, g), b) + (std::min)((std::min)(r, g), b) ) < 0.f;
}

// The saturation delta / den of RGBToHSV and RGBToHSL with Transfer Function sRGB, for delta > 0: 1
// where it is 1/0 or not finite (an infinite component), instead of inf or NaN.
static inline float
saturationOf(float delta,
             float den)
{
    return ( std::isfinite(delta) && std::isfinite(den) && (den != 0.f) ) ? (delta / den) : 1.f;
}

// RGBToHSV with Transfer Function sRGB (on the encoded R'G'B'): the formulas of Color::rgb_to_hsv,
// except for the colours whose largest and smallest components add up to less than 0: those are
// converted negated, and V is negated, as in the tests/nuke reference. HSVToRGB (Color::hsv_to_rgb,
// linear in V) inverts both. S is 1, and H 0, where they are not finite (an infinite component).
static inline void
rgbToHSVSigned(float r,
               float g,
               float b,
               float *h,
               float *s,
               float *v)
{
    const bool negated = isConvertedNegated(r, g, b);
    if (negated) {
        r = -r;
        g = -g;
        b = -b;
    }
    const float maxv = (std::max)((std::max)(r, g), b);
    const float minv = (std::min)((std::min)(r, g), b);
    const float delta = maxv - minv;
    *v = negated ? -maxv : maxv;
    if ( !(delta > 0.f) ) { // a grey (or NaN); maxv > 0 below, since maxv + minv >= 0
        *h = 0.f;
        *s = 0.f;

        return;
    }
    *s = saturationOf(delta, maxv);
    *h = Color::hueOf(r, g, b, maxv, delta);
}

// RGBToHSL with Transfer Function sRGB (on the encoded R'G'B'), as in the tests/nuke reference: the
// colours whose largest and smallest components add up to less than 0 are converted negated, and L is
// negated; S = (max - min) / (max + min) where L <= 0.5, (max - min) / (2 - max - min) elsewhere, not
// clamped (1 where that is 1/0: L is then 0 or 1, and HSLToRGB gives the same colour for any S; and 1
// where it is not finite, with an infinite component).
// The formula is chosen by the signed L: for a negated colour (L < 0), it is always the first one,
// (max - min) / (max + min) of the negated colour, even where its L (-L) is above 0.5; Color::hsl_to_rgb
// chooses its formula by the same signed L, and inverts it.
static inline void
rgbToHSLSigned(float r,
               float g,
               float b,
               float *h,
               float *s,
               float *l)
{
    const bool negated = isConvertedNegated(r, g, b);
    if (negated) {
        r = -r;
        g = -g;
        b = -b;
    }
    const float maxv = (std::max)((std::max)(r, g), b);
    const float minv = (std::min)((std::min)(r, g), b);
    const float delta = maxv - minv;
    *l = negated ? -(maxv + minv) / 2 : (maxv + minv) / 2;
    if ( !(delta > 0.f) ) { // a grey (or NaN)
        *h = 0.f;
        *s = 0.f;

        return;
    }
    const float sden = (*l <= 0.5f) ? (maxv + minv) : ( 2.f - (maxv + minv) ); // by the signed L, see above
    *s = saturationOf(delta, sden);
    *h = Color::hueOf(r, g, b, maxv, delta);
}

// R'G'B' to Y'CbCr in the video range with Cb and Cr centred on 0.5 (the exact BT.709 matrix), and its
// inverse (Transfer Function sRGB; the default uses Color::rgb_to_ycbcr709: rounded coefficients, Cb and
// Cr centred on 128/255)
static inline void
rgbToYCbCrCentred(float r,
                  float g,
                  float b,
                  float *y,
                  float *cb,
                  float *cr)
{
    float y1, pb, pr;
    Color::rgbToYPbPr709Exact(r, g, b, &y1, &pb, &pr);
    *y = 16.f / 255.f + (219.f / 255.f) * y1;
    *cb = 0.5f + (224.f / 255.f) * pb;
    *cr = 0.5f + (224.f / 255.f) * pr;
}

static inline void
yCbCrCentredToRGB(float y,
                  float cb,
                  float cr,
                  float *r,
                  float *g,
                  float *b)
{
    Color::yPbPrToRGB709Exact( (y - 16.f / 255.f) * (255.f / 219.f), (cb - 0.5f) * (255.f / 224.f), (cr - 0.5f) * (255.f / 224.f), r, g, b );
}

// encode the RGB of pix (its first 3 components) to R'G'B', or decode R'G'B' to RGB, with Color::encodeSRGB()
static inline void
encodeSRGB3(float (&pix)[4])
{
    for (int c = 0; c < 3; ++c) {
        pix[c] = Color::encodeSRGB(pix[c]);
    }
}

static inline void
decodeSRGB3(float (&pix)[4])
{
    for (int c = 0; c < 3; ++c) {
        pix[c] = Color::decodeSRGB(pix[c]);
    }
}

class ColorTransformProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
    bool _premult;
    int _premultChannel;
    PremultRuleEnum _premultRule; // the (un)premult rule (ofxsMaskMix.h)
    double _mix;
    TransferFunctionEnum _transferFunction; // eTransferFunctionDefault for the conversions without the parameter

public:

    ColorTransformProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _doMasking(false)
        , _maskInvert(false)
        , _maskFringe(false)
        , _premult(false)
        , _premultChannel(3)
        , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
        , _mix(1.)
        , _transferFunction(eTransferFunctionDefault)
    {
    }

    void setSrcImg(const Image *v) {_srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe)
    {
        _maskImg = v;
        _maskInvert = maskInvert; _maskFringe = maskFringe;
        _doMasking = true;
    }

    void setValues(bool premult,
                   int premultChannel,
                   double mix)
    {
        _premult = premult;
        _premultChannel = premultChannel;
        _mix = mix;
    }

    void setTransferFunction(TransferFunctionEnum transferFunction) { _transferFunction = transferFunction; }

    void setPremultRule(PremultRuleEnum premultRule) { _premultRule = premultRule; }

private:
};


template <class PIX, int nComponents, int maxValue, ColorTransformEnum transform>
class ColorTransformProcessor
    : public ColorTransformProcessorBase
{
public:
    ColorTransformProcessor(ImageEffect &instance)
        : ColorTransformProcessorBase(instance)
    {
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(nComponents == 3 || nComponents == 4);
        assert(_dstImg);
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        const bool dounpremult = _premult && fromRGB(transform);
        const bool dopremult = _premult && toRGB(transform);
        // Transfer Function sRGB: the conventions of the reference host's colorspace conversion
        const bool colorspaceSRGB = (_transferFunction == eTransferFunctionSRGB);

        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, dounpremult, _premultChannel, false, _premultRule);
                switch (transform) {
                case eColorTransformRGBToHSV:
                    // HSV, HSL and HSI are computed on the values as given, with no transfer
                    // function: as Alvy Ray Smith said in his paper,
                    // "We shall assume that an RGB monitor is a linear device"
                    // (see https://github.com/NatronGitHub/Natron/issues/286).
                    // The descriptions tell users to convert to display-referred values first.
                    // Reference:
                    // "Color gamut transform pairs", Alvy Ray Smith, Proceeding SIGGRAPH '78
                    // https://doi.org/10.1145/800248.807361
                    // http://www.icst.pku.edu.cn/F/course/ImageProcessing/2018/resource/Color78.pdf
                    // With Transfer Function sRGB, linear RGB is encoded first, as the tests/nuke reference (#296).
                    if (colorspaceSRGB) {
                        encodeSRGB3(unpPix);
                        rgbToHSVSigned(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    } else {
                        Color::rgb_to_hsv(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    }
                    break;

                case eColorTransformHSVToRGB:
                    Color::hsv_to_rgb(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2], true);
                    // values as given, see the comment above (decoded with Transfer Function sRGB)
                    if (colorspaceSRGB) {
                        decodeSRGB3(tmpPix);
                    }
                    break;

                case eColorTransformRGBToHSL:
                    // values as given, see the comment above
                    // fixedOutOfRange: the hue comes from the unclamped channels, the saturation
                    // from the colour clamped to [0,1] (#399)
                    if (colorspaceSRGB) {
                        encodeSRGB3(unpPix);
                        rgbToHSLSigned(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    } else {
                        Color::rgb_to_hsl(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2], /*fixedOutOfRange*/ true);
                    }
                    break;

                case eColorTransformHSLToRGB:
                    Color::hsl_to_rgb(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2], true);
                    // values as given, see the comment above (decoded with Transfer Function sRGB)
                    if (colorspaceSRGB) {
                        decodeSRGB3(tmpPix);
                    }
                    break;

                case eColorTransformRGBToHSI:
                    // values as given, see the comment above
                    Color::rgb_to_hsi(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformHSIToRGB:
                    Color::hsi_to_rgb(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2], true);
                    // values as given, see the comment above
                    break;


                case eColorTransformRGBToYCbCr601:
                    unpPix[0] = Color::to_func_srgb(unpPix[0]);
                    unpPix[1] = Color::to_func_srgb(unpPix[1]);
                    unpPix[2] = Color::to_func_srgb(unpPix[2]);
                    Color::rgb_to_ycbcr601(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformYCbCrToRGB601:
                    Color::ycbcr_to_rgb601(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    tmpPix[0] = Color::from_func_srgb(tmpPix[0]);
                    tmpPix[1] = Color::from_func_srgb(tmpPix[1]);
                    tmpPix[2] = Color::from_func_srgb(tmpPix[2]);
                    break;

                case eColorTransformRGBToYCbCr709:
                    if (colorspaceSRGB) {
                        encodeSRGB3(unpPix);
                        rgbToYCbCrCentred(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    } else {
                        unpPix[0] = Color::to_func_Rec709(unpPix[0]);
                        unpPix[1] = Color::to_func_Rec709(unpPix[1]);
                        unpPix[2] = Color::to_func_Rec709(unpPix[2]);
                        Color::rgb_to_ycbcr709(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    }
                    break;

                case eColorTransformYCbCrToRGB709:
                    if (colorspaceSRGB) {
                        yCbCrCentredToRGB(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                        decodeSRGB3(tmpPix);
                    } else {
                        Color::ycbcr_to_rgb709(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                        tmpPix[0] = Color::from_func_Rec709(tmpPix[0]);
                        tmpPix[1] = Color::from_func_Rec709(tmpPix[1]);
                        tmpPix[2] = Color::from_func_Rec709(tmpPix[2]);
                    }
                    break;

                case eColorTransformRGBToYPbPr601:
                    unpPix[0] = Color::to_func_srgb(unpPix[0]);
                    unpPix[1] = Color::to_func_srgb(unpPix[1]);
                    unpPix[2] = Color::to_func_srgb(unpPix[2]);
                    Color::rgb_to_ypbpr601(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformYPbPrToRGB601:
                    Color::ypbpr_to_rgb601(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    tmpPix[0] = Color::from_func_srgb(tmpPix[0]);
                    tmpPix[1] = Color::from_func_srgb(tmpPix[1]);
                    tmpPix[2] = Color::from_func_srgb(tmpPix[2]);
                    break;

                case eColorTransformRGBToYPbPr709:
                    if (colorspaceSRGB) {
                        encodeSRGB3(unpPix);
                        Color::rgbToYPbPr709Exact(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    } else {
                        unpPix[0] = Color::to_func_Rec709(unpPix[0]);
                        unpPix[1] = Color::to_func_Rec709(unpPix[1]);
                        unpPix[2] = Color::to_func_Rec709(unpPix[2]);
                        Color::rgb_to_ypbpr709(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    }
                    break;

                case eColorTransformYPbPrToRGB709:
                    if (colorspaceSRGB) {
                        Color::yPbPrToRGB709Exact(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                        decodeSRGB3(tmpPix);
                    } else {
                        Color::ypbpr_to_rgb709(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                        tmpPix[0] = Color::from_func_Rec709(tmpPix[0]);
                        tmpPix[1] = Color::from_func_Rec709(tmpPix[1]);
                        tmpPix[2] = Color::from_func_Rec709(tmpPix[2]);
                    }
                    break;

                case eColorTransformRGBToYUV601:
                    unpPix[0] = Color::to_func_srgb(unpPix[0]);
                    unpPix[1] = Color::to_func_srgb(unpPix[1]);
                    unpPix[2] = Color::to_func_srgb(unpPix[2]);
                    Color::rgb_to_yuv601(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformYUVToRGB601:
                    Color::yuv_to_rgb601(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    tmpPix[0] = Color::from_func_srgb(tmpPix[0]);
                    tmpPix[1] = Color::from_func_srgb(tmpPix[1]);
                    tmpPix[2] = Color::from_func_srgb(tmpPix[2]);
                    break;

                case eColorTransformRGBToYUV709:
                    unpPix[0] = Color::to_func_Rec709(unpPix[0]);
                    unpPix[1] = Color::to_func_Rec709(unpPix[1]);
                    unpPix[2] = Color::to_func_Rec709(unpPix[2]);
                    Color::rgb_to_yuv709(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformYUVToRGB709:
                    Color::yuv_to_rgb709(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    tmpPix[0] = Color::from_func_Rec709(tmpPix[0]);
                    tmpPix[1] = Color::from_func_Rec709(tmpPix[1]);
                    tmpPix[2] = Color::from_func_Rec709(tmpPix[2]);
                    break;

                case eColorTransformRGBToYIQ:
                    unpPix[0] = Color::to_func_srgb(unpPix[0]);
                    unpPix[1] = Color::to_func_srgb(unpPix[1]);
                    unpPix[2] = Color::to_func_srgb(unpPix[2]);
                    rgb_to_yiq(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformYIQToRGB:
                    yiq_to_rgb(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    tmpPix[0] = Color::from_func_srgb(tmpPix[0]);
                    tmpPix[1] = Color::from_func_srgb(tmpPix[1]);
                    tmpPix[2] = Color::from_func_srgb(tmpPix[2]);
                    break;

                case eColorTransformRGBToYDbDr:
                    unpPix[0] = Color::to_func_srgb(unpPix[0]);
                    unpPix[1] = Color::to_func_srgb(unpPix[1]);
                    unpPix[2] = Color::to_func_srgb(unpPix[2]);
                    rgb_to_ydbdr(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformYDbDrToRGB:
                    ydbdr_to_rgb(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    tmpPix[0] = Color::from_func_srgb(tmpPix[0]);
                    tmpPix[1] = Color::from_func_srgb(tmpPix[1]);
                    tmpPix[2] = Color::from_func_srgb(tmpPix[2]);
                    break;

                case eColorTransformRGB709ToXYZ:
                    Color::rgb709_to_xyz(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformXYZToRGB709:
                    Color::xyz_to_rgb709(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformRGB709ToLab:
                    Color::rgb709_to_lab(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    tmpPix[0] /= 100;
                    tmpPix[1] /= 100;
                    tmpPix[2] /= 100;
                    break;

                case eColorTransformLabToRGB709:
                    unpPix[0] *= 100;
                    unpPix[1] *= 100;
                    unpPix[2] *= 100;
                    Color::lab_to_rgb709(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformXYZToLab:
                    Color::xyz_to_lab(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    tmpPix[0] /= 100;
                    tmpPix[1] /= 100;
                    tmpPix[2] /= 100;
                    break;

                case eColorTransformLabToXYZ:
                    unpPix[0] *= 100;
                    unpPix[1] *= 100;
                    unpPix[2] *= 100;
                    Color::lab_to_xyz(unpPix[0], unpPix[1], unpPix[2], &tmpPix[0], &tmpPix[1], &tmpPix[2]);
                    break;

                case eColorTransformXYZToxyY: {
                    float X = unpPix[0];
                    float Y = unpPix[1];
                    float Z = unpPix[2];
                    float XYZ = X + Y + Z;
                    float invXYZ = XYZ <= 0 ? 0. : (1. / XYZ);
                    tmpPix[0] = X * invXYZ;
                    tmpPix[1] = Y * invXYZ;
                    tmpPix[2] = Y;
                    break;
                }
                case eColorTransformxyYToXYZ: {
                    float x = unpPix[0];
                    float y = unpPix[1];
                    float Y = unpPix[2];
                    float invy = (y <= 0) ? 0. : (1 / y);
                    tmpPix[0] = x * Y * invy;
                    tmpPix[1] = Y;
                    tmpPix[2] = (1 - x - y) * Y * invy;
                    break;
                }
                } // switch
                tmpPix[3] = unpPix[3];
                // with ePremultRuleReference, Premult multiplies by the alpha of srcPix, the input pixel, whose
                // alpha the conversion copies (only toRGB() conversions premultiply, and they don't unpremultiply)
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, dopremult, _premultChannel, false, x, y, srcPix, _doMasking, _maskImg, static_cast<float>(_mix), _maskInvert, dstPix, _maskFringe,
                                                                        MaskClampEnum::eMaskClampWeight, MixClampEnum::eMixClamp, _premultRule);
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // multiThreadProcessImages
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
template <ColorTransformEnum transform>
class ColorTransformPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    ColorTransformPlugin(OfxImageEffectHandle handle,
                         unsigned int majorVersion)
        : ImageEffect(handle)
        , _premultRule( ofxsPremultRuleFromMajor( majorVersion, premultReferenceMajor(transform) ) )
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _premult(NULL)
        , _premultChannel(NULL)
        , _premultChanged(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _maskFringe(NULL)
        , _transferFunction(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );
        if ( fromRGB(transform) || toRGB(transform) ) {
            _premult = fetchBooleanParam(kParamPremult);
            _premultChannel = fetchChoiceParam(kParamPremultChannel);
            assert(_premult && _premultChannel);
            _premultChanged = fetchBooleanParam(kParamPremultChanged);
            assert(_premultChanged);
        }
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = ( paramExists(kParamMaskFringe) ? fetchBooleanParam(kParamMaskFringe) : NULL );
        assert(_mix && _maskInvert);
        if ( hasTransferFunction(transform, majorVersion) ) {
            _transferFunction = fetchChoiceParam(kParamTransferFunction);
            assert(_transferFunction);
        }
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(ColorTransformProcessorBase &, const RenderArguments &args);

    /** @brief get the clip preferences */
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

private:
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultChanged; // set to true the first time the user connects src
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    ChoiceParam* _transferFunction; // NULL for the conversions without it (see hasTransferFunction())
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
template <ColorTransformEnum transform>
void
ColorTransformPlugin<transform>::setupAndProcess(ColorTransformProcessorBase &processor,
                                                 const RenderArguments &args)
{
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );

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
                                    _srcClip->fetchImage(args.time) : 0 );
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

    const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(args.time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(args.time) : 0);
    if ( mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(args.time), (_maskFringe && _maskFringe->getValueAtTime(args.time)) );
    }

    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    bool premult = false;
    if (_premult) {
        _premult->getValueAtTime(args.time, premult);
    }
    int premultChannel = 3;
    if (_premultChannel) {
        _premultChannel->getValueAtTime(args.time, premultChannel);
    }

    processor.setValues( premult, premultChannel, _mix->getValueAtTime(args.time) );
    processor.setPremultRule(_premultRule);
    if (_transferFunction) {
        processor.setTransferFunction( static_cast<TransferFunctionEnum>( _transferFunction->getValueAtTime(args.time) ) );
    }
    processor.process();
} // >::setupAndProcess

template <ColorTransformEnum transform>
bool
ColorTransformPlugin<transform>::isIdentity(const IsIdentityArguments &args,
                                            Clip * &identityClip,
                                            double & /*identityTime*/
                                            , int& /*view*/, std::string& /*plane*/)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    if (ofxsMixClamped(_mix->getValueAtTime(args.time), MixClampEnum::eMixClamp) == 0.) {
        identityClip = _srcClip;

        return true;
    }
    // the shared helper also skips this test on hosts without multi-resolution (#240)
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

// the overridden render function
template <ColorTransformEnum transform>
void
ColorTransformPlugin<transform>::render(const RenderArguments &args)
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
            ColorTransformProcessor<unsigned char, 4, 255, transform> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            ColorTransformProcessor<unsigned short, 4, 65535, transform> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            ColorTransformProcessor<float, 4, 1, transform> fred(*this);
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
            ColorTransformProcessor<unsigned char, 3, 255, transform> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            ColorTransformProcessor<unsigned short, 3, 65535, transform> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            ColorTransformProcessor<float, 3, 1, transform> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // >::render

/* Override the clip preferences */
template <ColorTransformEnum transform>
void
ColorTransformPlugin<transform>::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    if ( ( fromRGB(transform) || toRGB(transform) ) &&
         _srcClip &&
         ( !_srcClip->isConnected() || (_srcClip->getPixelComponents() ==  ePixelComponentRGBA) ) ) {
        bool premult;
        _premult->getValue(premult);
        // set the premultiplication of _dstClip
        if ( fromRGB(transform) ) {
            // HSV is always unpremultiplied
            clipPreferences.setOutputPremultiplication(eImageUnPreMultiplied);
        } else {
            // RGB
            clipPreferences.setOutputPremultiplication(premult ? eImagePreMultiplied : eImageUnPreMultiplied);
        }
    }
}

template <ColorTransformEnum transform>
void
ColorTransformPlugin<transform>::changedClip(const InstanceChangedArgs &args,
                                             const std::string &clipName)
{
    // only the conversions from or to RGB have the (Un)premult params
    if ( fromRGB(transform) || toRGB(transform) ) {
        ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
    }
}

template <ColorTransformEnum transform>
void
ColorTransformPlugin<transform>::changedParam(const InstanceChangedArgs &args,
                                              const std::string &paramName)
{
    if ( ( fromRGB(transform) || toRGB(transform) ) && (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        _premultChanged->setValue(true);
    }
}

//mDeclarePluginFactory(ColorTransformPluginFactory, {ofxsThreadSuiteCheck();}, {});
// each major version needs its own factory class, see mDeclarePluginFactoryVersioned
template <ColorTransformEnum transform, unsigned int majorVersion>
class ColorTransformPluginFactory
    : public PluginFactoryHelper<ColorTransformPluginFactory<transform, majorVersion> >
{
public:
    ColorTransformPluginFactory(const std::string& id,
                                unsigned int verMin) : PluginFactoryHelper<ColorTransformPluginFactory<transform, majorVersion> >(id, majorVersion, verMin) {}

    virtual void load() OVERRIDE FINAL {ofxsThreadSuiteCheck();};
    //virtual void unload() OVERRIDE FINAL {};
    virtual void describe(ImageEffectDescriptor &desc) OVERRIDE FINAL;
    virtual void describeInContext(ImageEffectDescriptor &desc, ContextEnum context) OVERRIDE FINAL;
    virtual ImageEffect* createInstance(OfxImageEffectHandle handle, ContextEnum context) OVERRIDE FINAL;
};

template <ColorTransformEnum transform, unsigned int majorVersion>
void
ColorTransformPluginFactory<transform, majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    switch (transform) {
    case eColorTransformRGBToHSV:
        desc.setLabel(kPluginRGBToHSVName);
        desc.setPluginDescription(kPluginRGBToHSVDescription);
        break;

    case eColorTransformHSVToRGB:
        desc.setLabel(kPluginHSVToRGBName);
        desc.setPluginDescription(kPluginHSVToRGBDescription);
        break;

    case eColorTransformRGBToHSL:
        desc.setLabel(kPluginRGBToHSLName);
        desc.setPluginDescription(kPluginRGBToHSLDescription);
        break;

    case eColorTransformHSLToRGB:
        desc.setLabel(kPluginHSLToRGBName);
        desc.setPluginDescription(kPluginHSLToRGBDescription);
        break;

    case eColorTransformRGBToHSI:
        desc.setLabel(kPluginRGBToHSIName);
        desc.setPluginDescription(kPluginRGBToHSIDescription);
        break;

    case eColorTransformHSIToRGB:
        desc.setLabel(kPluginHSIToRGBName);
        desc.setPluginDescription(kPluginHSIToRGBDescription);
        break;

    case eColorTransformRGBToYCbCr601:
        desc.setLabel(kPluginRGBToYCbCr601Name);
        desc.setPluginDescription(kPluginRGBToYCbCr601Description);
        break;

    case eColorTransformYCbCrToRGB601:
        desc.setLabel(kPluginYCbCrToRGB601Name);
        desc.setPluginDescription(kPluginYCbCrToRGB601Description);
        break;

    case eColorTransformRGBToYCbCr709:
        desc.setLabel(kPluginRGBToYCbCr709Name);
        desc.setPluginDescription(kPluginRGBToYCbCr709Description);
        break;

    case eColorTransformYCbCrToRGB709:
        desc.setLabel(kPluginYCbCrToRGB709Name);
        desc.setPluginDescription(kPluginYCbCrToRGB709Description);
        break;

    case eColorTransformRGBToYPbPr601:
        desc.setLabel(kPluginRGBToYPbPr601Name);
        desc.setPluginDescription(kPluginRGBToYPbPr601Description);
        break;

    case eColorTransformYPbPrToRGB601:
        desc.setLabel(kPluginYPbPrToRGB601Name);
        desc.setPluginDescription(kPluginYPbPrToRGB601Description);
        break;

    case eColorTransformRGBToYPbPr709:
        desc.setLabel(kPluginRGBToYPbPr709Name);
        // version 1 (obsolete) has no Transfer Function
        desc.setPluginDescription( hasTransferFunction(transform, majorVersion) ? kPluginRGBToYPbPr709Description : kPluginRGBToYPbPr709DescriptionV1 );
        break;

    case eColorTransformYPbPrToRGB709:
        desc.setLabel(kPluginYPbPrToRGB709Name);
        desc.setPluginDescription(kPluginYPbPrToRGB709Description);
        break;

    case eColorTransformRGBToYUV601:
        desc.setLabel(kPluginRGBToYUV601Name);
        desc.setPluginDescription(kPluginRGBToYUV601Description);
        break;

    case eColorTransformYUVToRGB601:
        desc.setLabel(kPluginYUVToRGB601Name);
        desc.setPluginDescription(kPluginYUVToRGB601Description);
        break;

    case eColorTransformRGBToYUV709:
        desc.setLabel(kPluginRGBToYUV709Name);
        desc.setPluginDescription(kPluginRGBToYUV709Description);
        break;

    case eColorTransformYUVToRGB709:
        desc.setLabel(kPluginYUVToRGB709Name);
        desc.setPluginDescription(kPluginYUVToRGB709Description);
        break;

    case eColorTransformRGBToYIQ:
        desc.setLabel(kPluginRGBToYIQName);
        desc.setPluginDescription(kPluginRGBToYIQDescription);
        break;

    case eColorTransformYIQToRGB:
        desc.setLabel(kPluginYIQToRGBName);
        desc.setPluginDescription(kPluginYIQToRGBDescription);
        break;

    case eColorTransformRGBToYDbDr:
        desc.setLabel(kPluginRGBToYDbDrName);
        desc.setPluginDescription(kPluginRGBToYDbDrDescription);
        break;

    case eColorTransformYDbDrToRGB:
        desc.setLabel(kPluginYDbDrToRGBName);
        desc.setPluginDescription(kPluginYDbDrToRGBDescription);
        break;

    case eColorTransformRGB709ToXYZ:
        desc.setLabel(kPluginRGB709ToXYZName);
        desc.setPluginDescription(kPluginRGB709ToXYZDescription);
        break;

    case eColorTransformXYZToRGB709:
        desc.setLabel(kPluginXYZToRGB709Name);
        desc.setPluginDescription(kPluginXYZToRGB709Description);
        break;

    case eColorTransformRGB709ToLab:
        desc.setLabel(kPluginRGB709ToLabName);
        desc.setPluginDescription(kPluginRGB709ToLabDescription);
        break;

    case eColorTransformLabToRGB709:
        desc.setLabel(kPluginLabToRGB709Name);
        desc.setPluginDescription(kPluginLabToRGB709Description);
        break;

    case eColorTransformXYZToLab:
        desc.setLabel(kPluginXYZToLabName);
        desc.setPluginDescription(kPluginXYZToLabDescription);
        break;

    case eColorTransformLabToXYZ:
        desc.setLabel(kPluginLabToXYZName);
        desc.setPluginDescription(kPluginLabToXYZDescription);
        break;

    case eColorTransformXYZToxyY:
        desc.setLabel(kPluginXYZToxyYName);
        desc.setPluginDescription(kPluginXYZToxyYDescription);
        break;

    case eColorTransformxyYToXYZ:
        desc.setLabel(kPluginxyYToXYZName);
        desc.setPluginDescription(kPluginxyYToXYZDescription);
        break;
    } // switch
    desc.setPluginGrouping(kPluginGrouping);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    //desc.addSupportedContext(eContextPaint);
    if ( ( signedOutput(transform) && (majorVersion >= kPluginSignedOutputVersionMajor) ) || floatOnlyAllVersions(transform) ) {
        // the output may be negative: only support float images
        desc.addSupportedBitDepth(eBitDepthFloat);
    } else {
        // version 1 of signedOutput() conversions clamps negative values to 0 on 8-bit and 16-bit images
        desc.addSupportedBitDepth(eBitDepthUByte);
        desc.addSupportedBitDepth(eBitDepthUShort);
        desc.addSupportedBitDepth(eBitDepthFloat);
        if ( signedOutput(transform) ) {
            desc.setIsObsolete(true);
        }
    }
    if ( ( fromRGB(transform) || toRGB(transform) ) && ( majorVersion < premultReferenceMajor(transform) ) ) {
        // version 1, with the former (un)premult rule
        desc.setIsObsolete(true);
    }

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
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentRGB);
#endif
} // >::describe

template <ColorTransformEnum transform, unsigned int majorVersion>
void
ColorTransformPluginFactory<transform, majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                          ContextEnum context)
{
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
    if ( hasTransferFunction(transform, majorVersion) ) {
        // before Unpremult, as the input colorspace of the reference host's colorspace conversion
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamTransferFunction);
        param->setLabel(kParamTransferFunctionLabel);
        param->setHint(kParamTransferFunctionHint);
        assert(param->getNOptions() == eTransferFunctionDefault);
        if ( isHSVHSL(transform) ) {
            param->appendOption(kParamTransferFunctionOptionNone);
        } else {
            param->appendOption(kParamTransferFunctionOptionRec709);
        }
        assert(param->getNOptions() == eTransferFunctionSRGB);
        param->appendOption(kParamTransferFunctionOptionSRGB);
        param->setDefault(eTransferFunctionDefault);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    if ( fromRGB(transform) || toRGB(transform) ) {
        {
            BooleanParamDescriptor* param = desc.defineBooleanParam(kParamPremult);
            const bool reference = ( majorVersion >= premultReferenceMajor(transform) );
            if ( fromRGB(transform) ) {
                param->setLabel(kParamPremultRGBToXXXLabel);
                param->setHint(reference ? kParamPremultRGBToXXXHintReference : kParamPremultRGBToXXXHint);
            } else {
                param->setLabel(kParamPremultXXXToRGBLabel);
                param->setHint(reference ? kParamPremultXXXToRGBHintReference : kParamPremultXXXToRGBHint);
            }
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
            param->setAnimates(false);
            desc.addClipPreferencesSlaveParam(*param);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            // not yet implemented, for future use (whenever deep compositing is supported)
            ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamPremultChannel);
            param->setLabel(kParamPremultChannelLabel);
            param->setHint(kParamPremultChannelHint);
            param->appendOption(kParamPremultChannelR);
            param->appendOption(kParamPremultChannelG);
            param->appendOption(kParamPremultChannelB);
            param->appendOption(kParamPremultChannelA);
            param->setDefault(3); // alpha
            param->setIsSecretAndDisabled(true); // not yet implemented
            if (page) {
                page->addChild(*param);
            }
        }

        ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
    }
    // the mask and mix (issue #296; matches tests/nuke)
    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/ true);
} // >::describeInContext

template <ColorTransformEnum transform, unsigned int majorVersion>
ImageEffect*
ColorTransformPluginFactory<transform, majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                       ContextEnum /*context*/)
{
    return new ColorTransformPlugin<transform>(handle, majorVersion);
}

// The signedOutput() conversions also register their version 1 (p*v1, obsolete, supports
// 8-bit and 16-bit images), so that old projects render the same; so do the other conversions with Unpremult or
// Premult (p*v1, obsolete, the former (un)premult rule), except YIQ and YDbDr, which no release shipped.

// RGBtoHSV
static ColorTransformPluginFactory<eColorTransformRGBToHSV, kPluginPremultReferenceVersionMajor> p1(kPluginRGBToHSVIdentifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToHSV, 1> p1v1(kPluginRGBToHSVIdentifier, kPluginVersionMinor);
// HSVtoRGB
static ColorTransformPluginFactory<eColorTransformHSVToRGB, kPluginPremultReferenceVersionMajor> p2(kPluginHSVToRGBIdentifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformHSVToRGB, 1> p2v1(kPluginHSVToRGBIdentifier, kPluginVersionMinor);
// RGBtoHSL
static ColorTransformPluginFactory<eColorTransformRGBToHSL, kPluginPremultReferenceVersionMajor> p3(kPluginRGBToHSLIdentifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToHSL, 1> p3v1(kPluginRGBToHSLIdentifier, kPluginVersionMinor);
// HSLtoRGB
static ColorTransformPluginFactory<eColorTransformHSLToRGB, kPluginPremultReferenceVersionMajor> p4(kPluginHSLToRGBIdentifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformHSLToRGB, 1> p4v1(kPluginHSLToRGBIdentifier, kPluginVersionMinor);
// RGBtoHSI
static ColorTransformPluginFactory<eColorTransformRGBToHSI, kPluginPremultReferenceVersionMajor> p5(kPluginRGBToHSIIdentifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToHSI, 1> p5v1(kPluginRGBToHSIIdentifier, kPluginVersionMinor);
// HSItoRGB
static ColorTransformPluginFactory<eColorTransformHSIToRGB, kPluginPremultReferenceVersionMajor> p6(kPluginHSIToRGBIdentifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformHSIToRGB, 1> p6v1(kPluginHSIToRGBIdentifier, kPluginVersionMinor);
// RGBToYCbCr601
static ColorTransformPluginFactory<eColorTransformRGBToYCbCr601, kPluginPremultReferenceVersionMajor> p7(kPluginRGBToYCbCr601Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToYCbCr601, 1> p7v1(kPluginRGBToYCbCr601Identifier, kPluginVersionMinor);
// YCbCrToRGB601
static ColorTransformPluginFactory<eColorTransformYCbCrToRGB601, kPluginPremultReferenceVersionMajor> p8(kPluginYCbCrToRGB601Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformYCbCrToRGB601, 1> p8v1(kPluginYCbCrToRGB601Identifier, kPluginVersionMinor);
// RGBToYCbCr709
static ColorTransformPluginFactory<eColorTransformRGBToYCbCr709, kPluginPremultReferenceVersionMajor> p17(kPluginRGBToYCbCr709Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToYCbCr709, 1> p17v1(kPluginRGBToYCbCr709Identifier, kPluginVersionMinor);
// YCbCrToRGB709
static ColorTransformPluginFactory<eColorTransformYCbCrToRGB709, kPluginPremultReferenceVersionMajor> p18(kPluginYCbCrToRGB709Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformYCbCrToRGB709, 1> p18v1(kPluginYCbCrToRGB709Identifier, kPluginVersionMinor);
// RGBToYPbPr601
static ColorTransformPluginFactory<eColorTransformRGBToYPbPr601, kPluginSignedOutputVersionMajor> p9(kPluginRGBToYPbPr601Identifier, kPluginSignedOutputVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToYPbPr601, 1> p9v1(kPluginRGBToYPbPr601Identifier, kPluginVersionMinor);
// YPbPrToRGB601
static ColorTransformPluginFactory<eColorTransformYPbPrToRGB601, kPluginPremultReferenceVersionMajor> p10(kPluginYPbPrToRGB601Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformYPbPrToRGB601, 1> p10v1(kPluginYPbPrToRGB601Identifier, kPluginVersionMinor);
// RGBToYPbPr709
static ColorTransformPluginFactory<eColorTransformRGBToYPbPr709, kPluginSignedOutputVersionMajor> p15(kPluginRGBToYPbPr709Identifier, kPluginSignedOutputVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToYPbPr709, 1> p15v1(kPluginRGBToYPbPr709Identifier, kPluginVersionMinor);
// YPbPrToRGB709
static ColorTransformPluginFactory<eColorTransformYPbPrToRGB709, kPluginPremultReferenceVersionMajor> p16(kPluginYPbPrToRGB709Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformYPbPrToRGB709, 1> p16v1(kPluginYPbPrToRGB709Identifier, kPluginVersionMinor);
// RGBToYUV601
static ColorTransformPluginFactory<eColorTransformRGBToYUV601, kPluginSignedOutputVersionMajor> p19(kPluginRGBToYUV601Identifier, kPluginSignedOutputVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToYUV601, 1> p19v1(kPluginRGBToYUV601Identifier, kPluginVersionMinor);
// YUVToRGB601
static ColorTransformPluginFactory<eColorTransformYUVToRGB601, kPluginPremultReferenceVersionMajor> p20(kPluginYUVToRGB601Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformYUVToRGB601, 1> p20v1(kPluginYUVToRGB601Identifier, kPluginVersionMinor);
// RGBToYUV709
static ColorTransformPluginFactory<eColorTransformRGBToYUV709, kPluginSignedOutputVersionMajor> p21(kPluginRGBToYUV709Identifier, kPluginSignedOutputVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGBToYUV709, 1> p21v1(kPluginRGBToYUV709Identifier, kPluginVersionMinor);
// YUVToRGB709
static ColorTransformPluginFactory<eColorTransformYUVToRGB709, kPluginPremultReferenceVersionMajor> p22(kPluginYUVToRGB709Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformYUVToRGB709, 1> p22v1(kPluginYUVToRGB709Identifier, kPluginVersionMinor);
// RGBToYIQ
static ColorTransformPluginFactory<eColorTransformRGBToYIQ, kPluginVersionMajor> p27(kPluginRGBToYIQIdentifier, kPluginNewVersionMinor);
// YIQToRGB
static ColorTransformPluginFactory<eColorTransformYIQToRGB, kPluginVersionMajor> p28(kPluginYIQToRGBIdentifier, kPluginNewVersionMinor);
// RGBToYDbDr
static ColorTransformPluginFactory<eColorTransformRGBToYDbDr, kPluginVersionMajor> p29(kPluginRGBToYDbDrIdentifier, kPluginNewVersionMinor);
// YDbDrToRGB
static ColorTransformPluginFactory<eColorTransformYDbDrToRGB, kPluginVersionMajor> p30(kPluginYDbDrToRGBIdentifier, kPluginNewVersionMinor);
// RGB709ToXYZ
static ColorTransformPluginFactory<eColorTransformRGB709ToXYZ, kPluginPremultReferenceVersionMajor> p11(kPluginRGB709ToXYZIdentifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGB709ToXYZ, 1> p11v1(kPluginRGB709ToXYZIdentifier, kPluginVersionMinor);
// XYZToRGB709
static ColorTransformPluginFactory<eColorTransformXYZToRGB709, kPluginPremultReferenceVersionMajor> p12(kPluginXYZToRGB709Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformXYZToRGB709, 1> p12v1(kPluginXYZToRGB709Identifier, kPluginVersionMinor);
// RGB709ToLab
static ColorTransformPluginFactory<eColorTransformRGB709ToLab, kPluginSignedOutputVersionMajor> p13(kPluginRGB709ToLabIdentifier, kPluginSignedOutputVersionMinor);
static ColorTransformPluginFactory<eColorTransformRGB709ToLab, 1> p13v1(kPluginRGB709ToLabIdentifier, kPluginVersionMinor);
// LabToRGB709
static ColorTransformPluginFactory<eColorTransformLabToRGB709, kPluginPremultReferenceVersionMajor> p14(kPluginLabToRGB709Identifier, kPluginPremultReferenceVersionMinor);
static ColorTransformPluginFactory<eColorTransformLabToRGB709, 1> p14v1(kPluginLabToRGB709Identifier, kPluginVersionMinor);
// XYZToLab
static ColorTransformPluginFactory<eColorTransformXYZToLab, kPluginSignedOutputVersionMajor> p23(kPluginXYZToLabIdentifier, kPluginSignedOutputVersionMinor);
static ColorTransformPluginFactory<eColorTransformXYZToLab, 1> p23v1(kPluginXYZToLabIdentifier, kPluginVersionMinor);
// LabToXYZ
static ColorTransformPluginFactory<eColorTransformLabToXYZ, kPluginVersionMajor> p24(kPluginLabToXYZIdentifier, kPluginVersionMinor);
// XYZToxyY
static ColorTransformPluginFactory<eColorTransformXYZToxyY, kPluginVersionMajor> p25(kPluginXYZToxyYIdentifier, kPluginVersionMinor);
// xyYToXYZ
static ColorTransformPluginFactory<eColorTransformxyYToXYZ, kPluginVersionMajor> p26(kPluginxyYToXYZIdentifier, kPluginVersionMinor);

mRegisterPluginFactoryInstance(p1)
mRegisterPluginFactoryInstance(p1v1)
mRegisterPluginFactoryInstance(p2)
mRegisterPluginFactoryInstance(p2v1)
mRegisterPluginFactoryInstance(p3)
mRegisterPluginFactoryInstance(p3v1)
mRegisterPluginFactoryInstance(p4)
mRegisterPluginFactoryInstance(p4v1)
mRegisterPluginFactoryInstance(p5)
mRegisterPluginFactoryInstance(p5v1)
mRegisterPluginFactoryInstance(p6)
mRegisterPluginFactoryInstance(p6v1)
mRegisterPluginFactoryInstance(p7)
mRegisterPluginFactoryInstance(p7v1)
mRegisterPluginFactoryInstance(p8)
mRegisterPluginFactoryInstance(p8v1)
mRegisterPluginFactoryInstance(p9)
mRegisterPluginFactoryInstance(p9v1)
mRegisterPluginFactoryInstance(p10)
mRegisterPluginFactoryInstance(p10v1)
mRegisterPluginFactoryInstance(p11)
mRegisterPluginFactoryInstance(p11v1)
mRegisterPluginFactoryInstance(p12)
mRegisterPluginFactoryInstance(p12v1)
mRegisterPluginFactoryInstance(p13)
mRegisterPluginFactoryInstance(p13v1)
mRegisterPluginFactoryInstance(p14)
mRegisterPluginFactoryInstance(p14v1)
mRegisterPluginFactoryInstance(p15)
mRegisterPluginFactoryInstance(p15v1)
mRegisterPluginFactoryInstance(p16)
mRegisterPluginFactoryInstance(p16v1)
mRegisterPluginFactoryInstance(p17)
mRegisterPluginFactoryInstance(p17v1)
mRegisterPluginFactoryInstance(p18)
mRegisterPluginFactoryInstance(p18v1)
mRegisterPluginFactoryInstance(p19)
mRegisterPluginFactoryInstance(p19v1)
mRegisterPluginFactoryInstance(p20)
mRegisterPluginFactoryInstance(p20v1)
mRegisterPluginFactoryInstance(p21)
mRegisterPluginFactoryInstance(p21v1)
mRegisterPluginFactoryInstance(p22)
mRegisterPluginFactoryInstance(p22v1)
mRegisterPluginFactoryInstance(p23)
mRegisterPluginFactoryInstance(p23v1)
mRegisterPluginFactoryInstance(p24)
mRegisterPluginFactoryInstance(p25)
mRegisterPluginFactoryInstance(p26)
mRegisterPluginFactoryInstance(p27)
mRegisterPluginFactoryInstance(p28)
mRegisterPluginFactoryInstance(p29)
mRegisterPluginFactoryInstance(p30)

OFXS_NAMESPACE_ANONYMOUS_EXIT
