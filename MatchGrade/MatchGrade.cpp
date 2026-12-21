/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2026 The Natron Developers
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
 * OFX MatchGrade plugin: matches the colours of the Source to those of the Target with a 3D LUT or
 * a CDL, computed from paired frames of a graded and an ungraded clip, or from frames of a
 * different clip.
 *
 * The algorithm is described in MatchGrade.md (next to this file); MatchGrade-compat.md lists what
 * a build with MATCHGRADE_NX_COMPAT defined does differently. The stored analysis and its block
 * are in MatchGradeAnalysis.h.
 */

#include <algorithm>
#include <cfloat> // DBL_MAX
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsAnalysisScope.h"
#include "ofxsCoords.h"
#include "ofxsFileOpen.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

#include "MatchGradeAlign.h"
#include "MatchGradeAnalysis.h"
#include "MatchGradeCore.h"
#include "MatchGradeUtil.h"
#include "MatchGradeExport.h"
#include "MatchGradePitie.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#ifndef MATCHGRADE_NO_PITIE
#define kHasPitie true
#define kPluginDescriptionPitie \
    "Match Different Clip (Pitié): the same goal, with the iterative distribution transfer of " \
    "Pitié, Kokaram and Dahyot (2007) along rotated axes, optionally followed by their " \
    "regraining, which keeps the Source's gradients.\n" \
    "\n"
#else
// OFX_LICENSE=COMMERCIAL builds leave out Match Different Clip (Pitié): its code (pitie.h) ports
// GPL-2.0 code (MatchGrade.md, section 12)
#define kHasPitie false
#define kPluginDescriptionPitie ""
#endif

#define kPluginName "MatchGrade"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Match the colours of one clip to another with a 3D LUT or a CDL.\n" \
    "\n" \
    "Match Graded Source: the Source is an ungraded clip and the Target the same shot after a " \
    "grade. The analysis pairs their pixels on the reference frames and computes the grade that " \
    "turns the Source into the Target, so that the same grade can be applied to other shots.\n" \
    "\n" \
    "Match Different Clip: the Target is another shot whose look the Source should take. The " \
    "analysis matches the colour distributions of the Source and Target reference frames, " \
    "iteratively along three axes of a working colourspace.\n" \
    "\n" \
    kPluginDescriptionPitie \
    "Add reference frames with Add Current Frame (to the Source's list, and in the Match " \
    "Different Clip tasks to the Target's), then press Analyze Reference Frames. The grade is " \
    "stored in the node and applied to every frame of the Source; it can be written to a file " \
    "(.csp or .cube for the 3D LUT, .cc, .ccc or .cdl for the CDL) and a .csp file can be read " \
    "back. In Auto-analyze Per Frame mode (Match Graded Source), each rendered frame is analysed " \
    "on its own.\n" \
    "\n" \
    "The Mask uses the alpha of the inputs to select the pixels that are analysed and, with Apply " \
    "Grade to Masked Region, the pixels that are graded. The output alpha is the Source's."

#define kPluginIdentifier "net.sf.openfx.MatchGrade"
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
// the Output follows the clip that it shows, whatever the Target is (getClipPreferences())
#define kSupportsMultipleClipPARs true
#define kSupportsMultipleClipDepths true
#define kRenderThreadSafety eRenderFullySafe

#define kClipSourceHint "The clip that is graded: in Match Graded Source, the ungraded shot; in the Match Different Clip tasks, the shot that takes the look of the Target."
#define kClipTarget "Target"
#define kClipTargetHint "The look to match: in Match Graded Source, the Source after a grade, frame for frame; in the Match Different Clip tasks, another shot."

#define kParamTask "matchGradeTask"
#define kParamTaskLabel "Task"
#define kParamTaskHint "What the Target is: the graded Source (paired frames), or a different clip whose look the Source takes."
#define kParamTaskOptionGraded "Match Graded Source", "The Target is the Source after a grade: the analysis pairs the pixels of the reference frames.", "matchgradedsource"
#define kParamTaskOptionDifferent "Match Different Clip", "The Target is a different clip: the analysis matches the colour distributions along three axes of a colourspace, iteratively.", "matchdifferentclip"
#define kParamTaskOptionPitie "Match Different Clip (Pitié)", "The Target is a different clip: the analysis matches the colour distributions along rotated axes (Pitié, Kokaram and Dahyot, 2007), with an optional regraining.", "matchdifferentclippitie"
enum TaskEnum
{
    eTaskGraded = 0,
    eTaskDifferent,
    eTaskPitie,
};

#define kParamAnalysisType "analysisType"
#define kParamAnalysisTypeLabel "Analysis"
#define kParamAnalysisTypeHint "One grade, computed from the reference frames and stored in the node, or a grade computed on each rendered frame, which is not stored (Match Graded Source only)."
#define kParamAnalysisTypeOptionRef "Analyze Reference Frames", "Analyze Reference Frames computes one grade from the reference frames, and the node applies it to every frame.", "analyzereferenceframes"
#define kParamAnalysisTypeOptionPerFrame "Auto-analyze Per Frame", "Each rendered frame is analysed on its own, and its grade rendered as a 3D LUT. The grade is not stored and cannot be exported.", "autoanalyzeperframe"
enum AnalysisTypeEnum
{
    eAnalysisTypeRef = 0,
    eAnalysisTypePerFrame,
};

#define kParamMask "mask"
#define kParamMaskLabel "Mask"
#define kParamMaskHint "Selects pixels with the alpha of the inputs: the analysis uses only the selected pixels, and with Apply Grade to Masked Region only they are graded. A selected pixel gets the full grade, whatever its alpha."
#define kParamMaskOptionNone "None", "Every pixel is analysed and graded.", "none"
#define kParamMaskOptionAlpha "Alpha", "Pixels whose alpha is above 0 are selected.", "alpha"
#define kParamMaskOptionInverted "Inverted Alpha", "Pixels whose alpha is 0 or below are selected.", "invertedalpha"
enum MaskEnum
{
    eMaskNone = 0,
    eMaskAlpha,
    eMaskInverted,
};

#define kParamApplyToMask "applyToMask"
#define kParamApplyToMaskLabel "Apply Grade to Masked Region"
#define kParamApplyToMaskHint "Grade only the pixels that the Mask selects; the others pass unchanged. When off, every pixel is graded."

#define kParamOutput "output"
#define kParamOutputLabel "Output"
#define kParamOutputHint "What the node outputs."
#define kParamOutputOptionMatched "Matched", "The Source with the grade applied.", "matched"
#define kParamOutputOptionSource "Source", "The Source, unchanged.", "source"
#define kParamOutputOptionTarget "Target", "The Target, unchanged.", "target"
enum OutputEnum
{
    eOutputMatched = 0,
    eOutputSource,
    eOutputTarget,
};

#define kParamAlign "alignTargetToSource"
#define kParamAlignLabel "Align Target to Source"
#define kParamAlignHint "Estimate the Scale and the Translation that put the Target onto the Source on the current frame, for a Target that was reframed or resized after the grade."

#define kParamAlignScale "alignScale"
#define kParamAlignScaleLabel "Scale"
#define kParamAlignScaleHint "The scale of the alignment, per axis: the Target pixel at (x, y) shows the Source content at (sx x + tx, sy y + ty). Scale and Translation apply to the analysis and to Show Aligned Target whenever they are not the identity."

#define kParamAlignTranslation "alignTranslation"
#define kParamAlignTranslationLabel "Translation"
#define kParamAlignTranslationHint "The translation of the alignment, in the Source's coordinates."

#define kParamAutoCrop "autoCrop"
#define kParamAutoCropLabel "Crop Target"
#define kParamAutoCropHint "Analyse only the area where the aligned Target covers the Source."

#define kParamShowAligned "showAlignedTarget"
#define kParamShowAlignedLabel "Show Aligned Target"
#define kParamShowAlignedHint "Output the Target, aligned onto the Source with the Scale and the Translation, to check the alignment."

#define kParamSourceRefFrames "sourceRefFrames"
#define kParamSourceRefFramesLabel "Source Reference Frames"
#define kParamSourceRefFramesHint "The Source frames that the analysis reads, separated by spaces. Their samples are pooled."

#define kParamAddSourceRefFrame "addSourceRefFrame"
#define kParamAddSourceRefFrameLabel "Add Current Frame"
#define kParamAddSourceRefFrameHint "Add the current frame to the Source reference frames."

#define kParamDeleteSourceRefFrame "deleteSourceRefFrame"
#define kParamDeleteSourceRefFrameLabel "Remove Current Frame"
#define kParamDeleteSourceRefFrameHint "Remove the current frame from the Source reference frames."

#define kParamTargetRefFrames "targetRefFrames"
#define kParamTargetRefFramesLabel "Target Reference Frames"
#define kParamTargetRefFramesHint "The Target frames that the analysis reads, separated by spaces (the Match Different Clip tasks). Their samples are pooled."

#define kParamAddTargetRefFrame "addTargetRefFrame"
#define kParamAddTargetRefFrameLabel "Add Current Frame"
#define kParamAddTargetRefFrameHint "Add the current frame to the Target reference frames."

#define kParamDeleteTargetRefFrame "deleteTargetRefFrame"
#define kParamDeleteTargetRefFrameLabel "Remove Current Frame"
#define kParamDeleteTargetRefFrameHint "Remove the current frame from the Target reference frames."

#define kParamTransform "transform"
#define kParamTransformLabel "Transform"
#define kParamTransformHint "The form of the grade that is applied and exported."
#define kParamTransformOptionLUT "3D LUT", "The table of the analysis, interpolated between its nodes.", "3dlut"
#define kParamTransformOptionCDL "CDL", "The slope, offset, power and saturation fitted to the table.", "cdl"
enum TransformEnum
{
    eTransformLUT = 0,
    eTransformCDL,
};

#define kParamPreLut "prelut"
#define kParamPreLutLabel "Pre LUT"
#define kParamPreLutHint "The 1D shaper of the table: its nodes are at equal steps in linear values, or in Cineon code values. Auto Detect chooses from the distribution of the Source's values; in Match Different Clip (Pitié), from the Working Space."
#define kParamPreLutOptionAuto "Auto Detect", "Logarithmic when the mean of R, G and B over the Source pixels of the reference frames, masked-out pixels included, is spread clearly more evenly in Cineon code values than in linear values; Linear otherwise. In Match Different Clip (Pitié): Logarithmic with the ACEScct Working Space, Linear with Linear.", "autodetect"
#define kParamPreLutOptionLinear "Linear", "Nodes at equal steps in linear values.", "linear"
#define kParamPreLutOptionLog "Logarithmic", "Nodes at equal steps in Cineon code values, for scene-linear images with highlights.", "logarithmic"
enum PreLutEnum
{
    ePreLutAuto = 0,
    ePreLutLinear,
    ePreLutLog,
};

#define kParamPreLutUsed "prelutUsed"
#define kParamPreLutUsedLabel "Pre LUT Used"
#define kParamPreLutUsedHint "The pre-LUT of the last analysis, Auto Detect's choice included."
#define kParamPreLutUsedOptionLinear "Linear", "", "linear"
#define kParamPreLutUsedOptionLog "Logarithmic", "", "logarithmic"
enum PreLutUsedEnum
{
    ePreLutUsedLinear = 0,
    ePreLutUsedLog,
};

#define kParamLutRes "lutres"
#define kParamLutResLabel "LUT Resolution"
#define kParamLutResHint "The number of nodes of the table along each axis."

#define kParamColorspace "colorspace"
#define kParamColorspaceLabel "Colourspace"
#define kParamColorspaceHint "The working space of Match Different Clip, whose three axes the distributions are matched along."
#define kParamColorspaceOptionRGB "RGB", "", "rgb"
#define kParamColorspaceOptionYUV "YUV", "", "yuv"
#define kParamColorspaceOptionLAB "LAB", "", "lab"
enum ColorspaceEnum
{
    eColorspaceRGB = 0,
    eColorspaceYUV,
    eColorspaceLAB,
};

#define kParamIterations "iterations"
#define kParamIterationsLabel "Iterations"
#define kParamIterationsHint "The number of passes of Match Different Clip."

#define kParamPitieIterations "pitieIterations"
#define kParamPitieIterationsLabel "Iterations (Pitié)"
#define kParamPitieIterationsHint "The number of iterations of the distribution transfer. 0 gives the identity."

#define kParamPitieRotations "pitieRotations"
#define kParamPitieRotationsLabel "Rotations"
#define kParamPitieRotationsHint "The axes of each iteration."
#define kParamPitieRotationsOptionOptimised "Optimised", "A fixed table of bases, chosen to cover the directions evenly.", "optimised"
#define kParamPitieRotationsOptionRandom "Random", "Six axes per iteration: the RGB axes and a fixed second basis, all six rotated together at random from the second iteration on, from the Seed.", "random"
enum PitieRotationsEnum
{
    ePitieRotationsOptimised = 0,
    ePitieRotationsRandom,
};

#define kParamPitieSeed "pitieSeed"
#define kParamPitieSeedLabel "Seed"
#define kParamPitieSeedHint "The state of the generator of the random rotations (Random only)."

#define kParamPitieRelaxation "pitieRelaxation"
#define kParamPitieRelaxationLabel "Relaxation"
#define kParamPitieRelaxationHint "The step of each iteration: 1 applies each 1D transfer in full, smaller values move part of the way."

#define kParamPitieBins "pitieBins"
#define kParamPitieBinsLabel "Bins"
#define kParamPitieBinsHint "The number of bins of each 1D transfer."

#define kParamPitieWorkingSpace "pitieWorkingSpace"
#define kParamPitieWorkingSpaceLabel "Working Space"
#define kParamPitieWorkingSpaceHint "The encoding that the transfer runs on."
#define kParamPitieWorkingSpaceOptionACEScct "ACEScct", "The ACEScct encoding, a logarithmic curve with a linear toe.", "acescct"
#define kParamPitieWorkingSpaceOptionLinear "Linear", "The values as they are.", "linear"
enum PitieWorkingSpaceEnum
{
    ePitieWorkingSpaceACEScct = 0,
    ePitieWorkingSpaceLinear,
};

#define kParamPitieApply "pitieApply"
#define kParamPitieApplyLabel "Apply"
#define kParamPitieApplyHint "How the transfer is applied."
#define kParamPitieApplyOptionLUT "3D LUT", "The transfer baked into the table.", "3dlut"
#define kParamPitieApplyOptionExact "Exact", "The transfer applied to each pixel.", "exact"
enum PitieApplyEnum
{
    ePitieApplyLUT = 0,
    ePitieApplyExact,
};

#define kParamPitieRegrain "pitieRegrain"
#define kParamPitieRegrainLabel "Regrain"
#define kParamPitieRegrainHint "Recover the gradients of the Source after the transfer, which removes the grain and the banding that the transfer can add."

#define kParamPitieSmoothness "pitieSmoothness"
#define kParamPitieSmoothnessLabel "Smoothness"
#define kParamPitieSmoothnessHint "The weight of the regraining's smoothness constraint. 0 outputs the graded frame unchanged."

#define kParamAnalyze "analyzeRefFrames"
#define kParamAnalyzeLabel "Analyze Reference Frames"
#define kParamAnalyzeHint "Compute the grade from the reference frames and store it in the node."

#define kParamSlope "slope"
#define kParamSlopeLabel "Slope"
#define kParamSlopeHint "The CDL slope, per channel. Recalculate CDL fits it to the table, unless it is locked."
#define kParamLockSlope "lockSlope"
#define kParamLockSlopeLabel "Lock"
#define kParamLockSlopeHint "Keep the slope when the CDL is fitted."

#define kParamOffset "offset"
#define kParamOffsetLabel "Offset"
#define kParamOffsetHint "The CDL offset, per channel. Recalculate CDL fits it to the table, unless it is locked."
#define kParamLockOffset "lockOffset"
#define kParamLockOffsetLabel "Lock"
#define kParamLockOffsetHint "Keep the offset when the CDL is fitted."

// The CDL defaults of a fresh node: the identity (MatchGrade.md, section 4.5).
#ifdef MATCHGRADE_NX_COMPAT
// MatchGrade-compat.md, section 2.1: the reference's defaults, slope 1, offset 1, power 0 and
// saturation 1, which would render as a constant; the default build uses the identity, what a user
// expects of a CDL that nothing has set. Natron saves only non-default values, so a node that was
// never analysed reads differently in the two builds (MatchGrade-compat.md, section 3).
#define kOffsetDefault 1.
#define kPowerDefault 0.
#else
#define kOffsetDefault 0.
#define kPowerDefault 1.
#endif

#define kParamPower "power"
#define kParamPowerLabel "Power"
#define kParamPowerHint "The CDL power, per channel. Recalculate CDL fits it to the table, unless it is locked."
#define kParamLockPower "lockPower"
#define kParamLockPowerLabel "Lock"
#define kParamLockPowerHint "Keep the power when the CDL is fitted."

#define kParamSaturation "saturation"
#define kParamSaturationLabel "Saturation"
#define kParamSaturationHint "The CDL saturation. Recalculate CDL fits it to the table, unless it is locked."
#define kParamLockSaturation "lockSaturation"
#define kParamLockSaturationLabel "Lock"
#define kParamLockSaturationHint "Keep the saturation when the CDL is fitted."

#define kParamCDLError "cdlError"
#define kParamCDLErrorLabel "cdlError"
#define kParamCDLErrorHint "The error of the CDL fit, per channel."

#define kParamCalculateCDL "calculateCDL"
#define kParamCalculateCDLLabel "Recalculate CDL"
#define kParamCalculateCDLHint "Fit the unlocked CDL terms to the table of the analysis."

#define kParamOutFile "outfile"
#define kParamOutFileLabel "Export File"
#define kParamOutFileHint "The file that Write writes. Its extension chooses the format: .csp or .cube for the 3D LUT, .cc, .ccc or .cdl for the CDL (Transform chooses which grade is offered)."

#define kParamWriteLut "writelut"
#define kParamWriteLutLabel "Write"
#define kParamWriteLutHint "Write the grade to the Export File."

#define kParamImportFile "importFile"
#define kParamImportFileLabel "Import File"
#define kParamImportFileHint "A .csp file to read back as the stored analysis."

#define kParamImportLut "importLut"
#define kParamImportLutLabel "Import"
#define kParamImportLutHint "Read the Import File as the stored analysis."

#define kParamStatus "status"
#define kParamStatusLabel "Status"
#define kParamStatusHint "What the node needs, or what its last analysis did."

// The stored analysis (MatchGrade.md, section 3): a Bytes parameter, or on hosts without one a
// string parameter holding the block in base64. Both have this name, and are hidden.
#define kParamAnalysis "analysis"
#define kParamAnalysisLabel "Analysis Data"
#define kParamAnalysisHint "The stored analysis."

#define kStatusNeedSourceFrame "Add a Source reference frame, then press Analyze Reference Frames."
#define kStatusNeedBothFrames "Add a Source and a Target reference frame, then press Analyze Reference Frames."
#define kStatusNeedAnalysis "Press Analyze Reference Frames."
#define kStatusNeedNewAnalysis "A parameter of the analysis changed: press Analyze Reference Frames for a new analysis."
#define kStatusPerFrame "Each rendered frame is analysed on its own."
#define kStatusCancelled "The analysis was cancelled."
#define kStatusNoSourceSample "The mask selects no pixel of the Source: the grade is the identity."
#define kStatusNoTargetSample "The mask selects no pixel of the Target: the grade is the identity."
#ifdef MATCHGRADE_NX_COMPAT
// MatchGrade-compat.md, section 2.8: Match Different Clip's table of an empty selection is NaN
#define kStatusNoSourceSampleNaN "The mask selects no pixel of the Source: every graded pixel is NaN."
#define kStatusNoTargetSampleNaN "The mask selects no pixel of the Target: every graded pixel is NaN."
// and of both selections empty: no table
#define kStatusNoSampleNoTable "The mask selects no pixel of either clip: no grade is stored."
#endif

// The reference frames: a list of frame numbers, separated by spaces (or commas), held in a string
// parameter. A frame is kept once; the list is sorted.
std::vector<int>
parseFrames(const std::string& text)
{
    std::set<int> frames;
    std::string token;
    std::istringstream in(text);
    std::string item;
    while (in >> item) {
        std::istringstream items(item);
        while ( std::getline(items, token, ',') ) {
            if ( token.empty() ) {
                continue;
            }
            char* end = NULL;
            const double v = std::strtod(token.c_str(), &end);
            if ( (end != token.c_str()) && (*end == '\0') && std::isfinite(v) && (std::fabs(v) < 1e9) ) {
                frames.insert( static_cast<int>( std::lround(v) ) );
            }
        }
    }

    return std::vector<int>( frames.begin(), frames.end() );
}

std::string
formatFrames(const std::vector<int>& frames)
{
    std::ostringstream out;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        out << (i ? " " : "") << frames[i];
    }

    return out.str();
}

// An image converted to float RGBA, with its bounds in pixels: the analyses read whole frames.
struct FloatImage
{
    OfxRectI bounds = {0, 0, 0, 0};
    std::vector<float> px; // 4 per pixel, alpha 1 for RGB images

    bool empty() const { return px.empty(); }
    float* at(int x,
              int y)
    {
        return &px[4 * ( static_cast<std::size_t>(y - bounds.y1) * (bounds.x2 - bounds.x1) + (x - bounds.x1) )];
    }
    const float* at(int x,
                    int y) const
    {
        return &px[4 * ( static_cast<std::size_t>(y - bounds.y1) * (bounds.x2 - bounds.x1) + (x - bounds.x1) )];
    }
};

template <class PIX, int maxValue>
float
toFloatValue(PIX v)
{
    return (maxValue == 1) ? static_cast<float>(v) : static_cast<float>(v) / maxValue;
}

template <class PIX, int maxValue>
PIX
fromFloatValue(float v)
{
    if (maxValue == 1) {
        return static_cast<PIX>(v);
    }
    // NaN and negative values give 0
    if ( !(v > 0.f) ) {
        return 0;
    }
    if (v >= 1.f) {
        return static_cast<PIX>(maxValue);
    }

    return static_cast<PIX>(v * maxValue + 0.5f);
}

template <class PIX, int maxValue>
void
convertImage(const Image& img,
             FloatImage* out)
{
    const int nc = img.getPixelComponentCount();
    out->bounds = img.getBounds();
    const OfxRectI& b = out->bounds;
    out->px.assign(4 * static_cast<std::size_t>(b.x2 - b.x1) * (b.y2 - b.y1), 0.f);
    for (int y = b.y1; y < b.y2; ++y) {
        for (int x = b.x1; x < b.x2; ++x) {
            const PIX* p = static_cast<const PIX*>( img.getPixelAddress(x, y) );
            float* d = out->at(x, y);
            if (!p) {
                continue;
            }
            if (nc == 1) {
                d[3] = toFloatValue<PIX, maxValue>(p[0]);
                continue;
            }
            for (int c = 0; c < 3; ++c) {
                d[c] = toFloatValue<PIX, maxValue>(p[c]);
            }
            d[3] = (nc == 4) ? toFloatValue<PIX, maxValue>(p[3]) : 1.f;
        }
    }
}

FloatImage
toFloat(const Image* img)
{
    FloatImage out;
    if (!img) {
        return out;
    }
    const OfxRectI& b = img->getBounds();
    if ( (b.x2 <= b.x1) || (b.y2 <= b.y1) ) {
        return out;
    }
    switch ( img->getPixelDepth() ) {
    case eBitDepthUByte:
        convertImage<unsigned char, 255>(*img, &out);
        break;
    case eBitDepthUShort:
        convertImage<unsigned short, 65535>(*img, &out);
        break;
    case eBitDepthFloat:
        convertImage<float, 1>(*img, &out);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrImageFormat);
    }

    return out;
}

// The mask test of MatchGrade.md, section 4.3: binary; a NaN alpha is never selected.
bool
maskSelects(MaskEnum mask,
            float alpha)
{
    switch (mask) {
    case eMaskNone:
        return true;
    case eMaskAlpha:
        return alpha > 0.f;
    case eMaskInverted:
        // alpha 0 or below, as the reference does; a NaN alpha is selected by neither test
        return alpha <= 0.f;
    }

    return true;
}

// The value of img at (px, py), in its pixel coordinates (pixel centres at i + 1/2), with the Keys
// filter. Returns false where its 4 x 4 support leaves the image's bounds.
bool
keysSample(const FloatImage& img,
           double px,
           double py,
           float out[4])
{
    const double u = px - 0.5;
    const double v = py - 0.5;
    if ( !std::isfinite(u) || !std::isfinite(v) ) {
        return false;
    }
    const double fu = std::floor(u);
    const double fv = std::floor(v);
    if ( (fu - 1 < img.bounds.x1) || (fu + 2 >= img.bounds.x2) || (fv - 1 < img.bounds.y1) || (fv + 2 >= img.bounds.y2) ) {
        return false;
    }
    const int i0 = static_cast<int>(fu);
    const int j0 = static_cast<int>(fv);
    double wx[4], wy[4];
    for (int k = 0; k < 4; ++k) {
        wx[k] = MatchGrade::keys(u - (i0 - 1 + k));
        wy[k] = MatchGrade::keys(v - (j0 - 1 + k));
    }
    double acc[4] = {0., 0., 0., 0.};
    for (int l = 0; l < 4; ++l) {
        for (int k = 0; k < 4; ++k) {
            const float* p = img.at(i0 - 1 + k, j0 - 1 + l);
            const double w = wx[k] * wy[l];
            for (int c = 0; c < 4; ++c) {
                acc[c] += w * p[c];
            }
        }
    }
    for (int c = 0; c < 4; ++c) {
        out[c] = static_cast<float>(acc[c]);
    }

    return true;
}

// How the Target pairs with the Source (MatchGrade.md, sections 5.1 and 10), in pixels at the
// images' render scale: the Target pixel at p shows the Source content at s p + t.
struct Pairing
{
    MaskEnum mask = eMaskNone;
    bool align = false;
    double s[2] = {1., 1.};
    double t[2] = {0., 0.};
    bool crop = false;
    OfxRectI cropRect = {0, 0, 0, 0}; // in Source pixels
};

// The crop of the alignment's step 12: the transformed Target box and the Source's format,
// inset by the filter's support of 2 pixels and rounded inwards.
OfxRectI
alignedCrop(const Pairing& pairing,
            const OfxRectI& targetBox,
            const OfxRectI& sourceFormat)
{
    const double qx0 = pairing.s[0] * targetBox.x1 + pairing.t[0];
    const double qx1 = pairing.s[0] * targetBox.x2 + pairing.t[0];
    const double qy0 = pairing.s[1] * targetBox.y1 + pairing.t[1];
    const double qy1 = pairing.s[1] * targetBox.y2 + pairing.t[1];
    OfxRectI r;
    r.x1 = static_cast<int>( std::ceil(std::max<double>(sourceFormat.x1, std::min(qx0, qx1) ) + 2.) );
    r.x2 = static_cast<int>( std::floor(std::min<double>(sourceFormat.x2, std::max(qx0, qx1) ) - 2.) );
    r.y1 = static_cast<int>( std::ceil(std::max<double>(sourceFormat.y1, std::min(qy0, qy1) ) + 2.) );
    r.y2 = static_cast<int>( std::floor(std::min<double>(sourceFormat.y2, std::max(qy0, qy1) ) - 2.) );

    return r;
}

// An image for the alignment's estimate (MatchGradeAlign.h): its colours, rows from the bottom.
MatchGrade::AlignImage
toAlignImage(const FloatImage& img)
{
    MatchGrade::AlignImage a;
    a.width = img.bounds.x2 - img.bounds.x1;
    a.height = img.bounds.y2 - img.bounds.y1;
    a.x1 = img.bounds.x1;
    a.y1 = img.bounds.y1;
    a.rgb.resize(3 * static_cast<std::size_t>(a.width) * a.height);
    for (std::size_t i = 0; i < static_cast<std::size_t>(a.width) * a.height; ++i) {
        for (int c = 0; c < 3; ++c) {
            a.rgb[3 * i + c] = img.px[4 * i + c];
        }
    }

    return a;
}

// The Target's content box of the alignment's step 2, in pixels, for Crop Target (MatchGrade.md,
// the alignment's step 12); the Target's bounds when it has no detail. sourceFormat gives the
// Source's size for the analysis level of step 1.
OfxRectI
targetContentBox(const FloatImage& tgt,
                 const OfxRectI& sourceFormat)
{
    if ( tgt.empty() ) {
        return tgt.bounds;
    }
    const int maxDim = std::max( std::max(sourceFormat.x2 - sourceFormat.x1, sourceFormat.y2 - sourceFormat.y1),
                                 std::max(tgt.bounds.x2 - tgt.bounds.x1, tgt.bounds.y2 - tgt.bounds.y1) );
    int box[4];
    if ( !MatchGrade::alignContentBox(toAlignImage(tgt), maxDim, box) ) {
        return tgt.bounds;
    }
    const OfxRectI r = { tgt.bounds.x1 + box[0], tgt.bounds.y1 + box[1], tgt.bounds.x1 + box[2], tgt.bounds.y1 + box[3] };

    return r;
}

// The Target as the analysis sees it at the Source pixel (x, y): the pixel at the same
// coordinates, or the aligned Target. Returns false where the Target has no data.
bool
targetAt(const FloatImage& tgt,
         const Pairing& pairing,
         int x,
         int y,
         float out[4])
{
    if (!pairing.align) {
        if ( (x < tgt.bounds.x1) || (x >= tgt.bounds.x2) || (y < tgt.bounds.y1) || (y >= tgt.bounds.y2) ) {
            return false;
        }
        const float* p = tgt.at(x, y);
        std::copy(p, p + 4, out);

        return true;
    }
    if ( pairing.crop && ( (x < pairing.cropRect.x1) || (x >= pairing.cropRect.x2) || (y < pairing.cropRect.y1) || (y >= pairing.cropRect.y2) ) ) {
        return false;
    }
    // at each Source pixel centre q, the Target at (q - t) / s
    const double px = (x + 0.5 - pairing.t[0]) / pairing.s[0];
    const double py = (y + 0.5 - pairing.t[1]) / pairing.s[1];

    return keysSample(tgt, px, py, out);
}

bool
finite3(const float* v)
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

bool
inside(const OfxRectI& r,
       int x,
       int y)
{
    return (x >= r.x1) && (x < r.x2) && (y >= r.y1) && (y < r.y2);
}

// How the samples of an analysis are read: the default build's rules, or the reference's
// (MatchGrade-compat.md, sections 2.6 and 2.7) in the compatibility build, for the reference's
// tasks (not Match Different Clip (Pitié)).
struct SampleRules
{
    bool keepNonFinite = false;   // section 2.6
    bool border = false;          // section 2.7
    OfxRectI format = {0, 0, 0, 0}; // the clip's format, for the border
};

SampleRules
sampleRules(bool referenceTask,
            const OfxRectI& format)
{
    SampleRules r;
#ifdef MATCHGRADE_NX_COMPAT
    r.keepNonFinite = referenceTask;
    r.border = referenceTask;
    r.format = format;
#else
    (void)referenceTask;
    (void)format;
#endif

    return r;
}

// The pixels that an analysis reads from an image. In the compatibility build, an image whose
// region of definition is smaller than its format gets a one-pixel border of transparent black,
// which the reference samples and counts in N (MatchGrade-compat.md, section 2.7).
OfxRectI
sampledRegion(const FloatImage& img,
              const SampleRules& rules)
{
    OfxRectI b = img.bounds;
    const OfxRectI& f = rules.format;
    if ( rules.border && (b.x1 >= f.x1) && (b.x2 <= f.x2) && (b.y1 >= f.y1) && (b.y2 <= f.y2) &&
         ( (b.x1 > f.x1) || (b.x2 < f.x2) || (b.y1 > f.y1) || (b.y2 < f.y2) ) ) {
        b.x1 -= 1;
        b.y1 -= 1;
        b.x2 += 1;
        b.y2 += 1;
    }

    return b;
}

const float kTransparentBlack[4] = {0.f, 0.f, 0.f, 0.f};

// Adds one reference frame's samples (MatchGrade.md, sections 5.1 and 5.2).
void
addGradedSamples(const FloatImage& src,
                 const FloatImage& tgt,
                 const Pairing& pairing,
                 const SampleRules& rules,
                 MatchGrade::GradedSamples* samples)
{
    const OfxRectI b = sampledRegion(src, rules);
    const OfxRectI tb = sampledRegion(tgt, rules);
    if (samples->domain.empty() && samples->pairs.empty() && (samples->firstFramePixels == 0)) {
        // the threshold's N: the first reference frame's region of definition
        samples->firstFramePixels = static_cast<std::size_t>(b.x2 - b.x1) * (b.y2 - b.y1);
    }
    for (int y = b.y1; y < b.y2; ++y) {
        for (int x = b.x1; x < b.x2; ++x) {
            const float* s = inside(src.bounds, x, y) ? src.at(x, y) : kTransparentBlack;
            if ( !rules.keepNonFinite && !finite3(s) ) {
                continue;
            }
            samples->domain.insert(samples->domain.end(), s, s + 3);
            if ( !maskSelects(pairing.mask, s[3]) ) {
                continue;
            }
            float t[4];
            if ( !targetAt(tgt, pairing, x, y, t) ) {
                if ( pairing.align || !inside(tb, x, y) ) {
                    continue;
                }
                std::copy(kTransparentBlack, kTransparentBlack + 4, t); // the Target's border
            }
            if ( !rules.keepNonFinite && !finite3(t) ) {
                continue;
            }
            samples->pairs.insert(samples->pairs.end(), s, s + 3);
            samples->pairs.insert(samples->pairs.end(), t, t + 3);
        }
    }
    MatchGrade::endReferenceFrame(samples);
}

// Adds one frame of one clip to the samples of Match Different Clip (MatchGrade.md, section 6.1):
// the mask reads the clip's own alpha. Returns the number of pixels read.
std::size_t
addClipSamples(const FloatImage& img,
               MaskEnum mask,
               const SampleRules& rules,
               MatchGrade::ClipSamples* samples)
{
    const OfxRectI b = sampledRegion(img, rules);
    for (int y = b.y1; y < b.y2; ++y) {
        for (int x = b.x1; x < b.x2; ++x) {
            const float* p = inside(img.bounds, x, y) ? img.at(x, y) : kTransparentBlack;
            if ( !rules.keepNonFinite && !finite3(p) ) {
                continue;
            }
            samples->domain.insert(samples->domain.end(), p, p + 3);
            if ( maskSelects(mask, p[3]) ) {
                samples->selected.insert(samples->selected.end(), p, p + 3);
            }
        }
    }

    return static_cast<std::size_t>(b.x2 - b.x1) * (b.y2 - b.y1);
}

// The colours that Auto Detect reads: in the compatibility build, the samples may hold
// non-finite values (MatchGrade-compat.md, section 2.6), which Auto Detect leaves out (a choice
// of the plug-in: the reference's rule for them is not measured).
std::vector<float>
finiteColours(const std::vector<float>& colours)
{
    std::vector<float> out;
    out.reserve( colours.size() );
    for (std::size_t i = 0; i + 2 < colours.size(); i += 3) {
        if ( finite3(&colours[i]) ) {
            out.insert(out.end(), &colours[i], &colours[i] + 3);
        }
    }

    return out;
}

bool
detectLog(const std::vector<float>& colours,
          const SampleRules& rules)
{
    return rules.keepNonFinite ? MatchGrade::autoDetectLog( finiteColours(colours) ) : MatchGrade::autoDetectLog(colours);
}

// Auto Detect on the first count floats of domain (MatchGrade::autoDetectSampleCount).
bool
detectLogFirst(const std::vector<float>& domain,
               std::size_t count)
{
    const SampleRules rules = sampleRules( true, OfxRectI() );

    return (count == domain.size()) ? detectLog(domain, rules) :
           detectLog(std::vector<float>(domain.begin(), domain.begin() + count), rules);
}

// The parameters that the per-frame analysis depends on (MatchGrade.md, section 9).
struct PerFrameKey
{
    double time = 0.;
    double scale[2] = {0., 0.};
    int n = 0;
    int preLut = 0;
    int mask = 0;
    double s[2] = {0., 0.};
    double t[2] = {0., 0.};
    bool crop = false;
    unsigned long long hash = 0;

    bool operator==(const PerFrameKey& o) const
    {
        return time == o.time && scale[0] == o.scale[0] && scale[1] == o.scale[1] && n == o.n && preLut == o.preLut &&
               mask == o.mask && s[0] == o.s[0] && s[1] == o.s[1] && t[0] == o.t[0] && t[1] == o.t[1] && crop == o.crop && hash == o.hash;
    }
};

// FNV-1a of an image's bounds and pixels.
unsigned long long
imageHash(const FloatImage& img,
          unsigned long long h)
{
    auto add = [&h](const void* data, std::size_t size) {
        const unsigned char* b = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            h = (h ^ b[i]) * 1099511628211ull;
        }
    };
    add( &img.bounds, sizeof img.bounds );
    if ( !img.px.empty() ) {
        add( img.px.data(), img.px.size() * sizeof(float) );
    }

    return h;
}

// The Matched colour of x: the CDL if cdl is not NULL, else the exact Pitié transport if exact is
// not NULL, else the table (MatchGrade.md, sections 4 and 12.6).
void
gradeColour(const double x[3],
            double y[3],
            const MatchGrade::Lut* lut,
            const MatchGrade::CDL* cdl,
            const MatchGrade::PitieTransport* exact)
{
    if (cdl) {
        cdl->apply(x, y);
    } else if (exact) {
        exact->apply(x, y);
    } else {
        lut->apply(x, y);
    }
}

// The Matched colour of a Source pixel of colour rgb and alpha alpha into y, if the mask selects it
// and there is a transform; false if the pixel stays unchanged (MatchGrade.md, section 4.3).
bool
gradePixel(const float rgb[3],
           float alpha,
           float y[3],
           const MatchGrade::Lut* lut,
           const MatchGrade::CDL* cdl,
           const MatchGrade::PitieTransport* exact,
           MaskEnum mask)
{
    if ( (!lut && !cdl && !exact) || !maskSelects(mask, alpha) ) {
        return false;
    }
    const double xin[3] = { rgb[0], rgb[1], rgb[2] };
    double yout[3];
    gradeColour(xin, yout, lut, cdl, exact);
    for (int c = 0; c < 3; ++c) {
        y[c] = static_cast<float>(yout[c]);
    }

    return true;
}

// Whether a graded pixel gets alpha 0 instead of the Source's: only with MATCHGRADE_NX_COMPAT, when
// the table grades it (MatchGrade-compat.md, section 2.4: the reference's 3D LUT does, which breaks
// the compositing that follows; the default build keeps the Source's alpha with either transform).
bool
gradedAlphaIsZero(const MatchGrade::CDL* cdl,
                  const MatchGrade::PitieTransport* exact)
{
#ifdef MATCHGRADE_NX_COMPAT
    return !cdl && !exact;
#else
    (void)cdl;
    (void)exact;

    return false;
#endif
}

// Grades in place the pixels of frame inside window, as renderMatched() renders them, for a Source
// that a host left in other components or another depth than the Output's (MatchGrade.md, section
// 4.3): a converted Source is masked with its own alpha, 1 for RGB. False if aborted.
bool
gradeFrame(FloatImage* frame,
           const OfxRectI& window,
           const MatchGrade::Lut* lut,
           const MatchGrade::CDL* cdl,
           const MatchGrade::PitieTransport* exact,
           MaskEnum mask,
           const std::function<bool()>& aborted)
{
    if ( frame->empty() || (!lut && !cdl && !exact) ) {
        return true;
    }
    const OfxRectI& b = frame->bounds;
    const int x1 = (std::max)(window.x1, b.x1), x2 = (std::min)(window.x2, b.x2);
    const int y1 = (std::max)(window.y1, b.y1), y2 = (std::min)(window.y2, b.y2);
    for (int y = y1; y < y2; ++y) {
        if ( aborted() ) {
            return false;
        }
        for (int x = x1; x < x2; ++x) {
            float* v = frame->at(x, y);
            if ( gradePixel(v, v[3], v, lut, cdl, exact, mask) && gradedAlphaIsZero(cdl, exact) ) {
                v[3] = 0.f;
            }
        }
    }

    return true;
}

// What a regrained frame depends on (MatchGrade.md, section 12.7): the frame, the analysis and
// the render parameters of the graded frame.
struct RegrainKey
{
    double time = 0.;
    double scale[2] = {0., 0.};
    std::shared_ptr<const MatchGrade::Analysis> analysis; // kept alive, compared by address
    double smoothness = 0.;
    bool exact = false;
    bool cdl = false;
    double terms[10] = {}; // the CDL's slope, offset, power and saturation, when cdl is set
    int mask = 0;
    unsigned long long hash = 0;

    bool operator==(const RegrainKey& o) const
    {
        return time == o.time && scale[0] == o.scale[0] && scale[1] == o.scale[1] && analysis == o.analysis &&
               smoothness == o.smoothness && exact == o.exact && cdl == o.cdl && std::equal(terms, terms + 10, o.terms) &&
               mask == o.mask && hash == o.hash;
    }
};

class MatchGradePlugin
    : public ImageEffect
{
public:
    MatchGradePlugin(OfxImageEffectHandle handle);

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime
#ifdef OFX_EXTENSIONS_NUKE
    , int& view
    , std::string& plane
#endif
    ) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
#ifdef MATCHGRADE_NX_COMPAT
    virtual void beginEdit() OVERRIDE FINAL;
#endif
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    template <class PIX, int nComponents, int maxValue>
    void renderForDepth(const RenderArguments &args, Image* dst);
    // The Matched output: the CDL if cdl is not NULL, else the exact transport if exact is not NULL,
    // else the table, or the input unchanged if all three are NULL (MatchGrade.md, sections 4 and
    // 12.6).
    template <class PIX, int nComponents, int maxValue>
    void renderMatched(const RenderArguments &args, Image* dst, const Image* src, const MatchGrade::Lut* lut,
                       const MatchGrade::CDL* cdl, const MatchGrade::PitieTransport* exact, MaskEnum mask);
    // The render window of a whole frame computed in float.
    template <class PIX, int nComponents, int maxValue>
    void renderFrame(const RenderArguments &args, Image* dst, const FloatImage& frame);
    // Regrain (section 12.7): the whole Source frame graded and regrained, cached per frame and per
    // analysis; NULL if the render was aborted.
    std::shared_ptr<const FloatImage> regrainedFrame(const RenderArguments &args, const Image* src,
                                                     const std::shared_ptr<const MatchGrade::Analysis>& analysis,
                                                     const MatchGrade::Lut* lut, const MatchGrade::CDL* cdl,
                                                     const MatchGrade::PitieTransport* exact, MaskEnum mask,
                                                     double smoothness);
    // Whether the render regrains the Source frame (section 12.7).
    bool regrains(double time) const;
    // Show Aligned Target (MatchGrade.md, section 10).
    template <class PIX, int nComponents, int maxValue>
    void renderAligned(const RenderArguments &args, Image* dst, const FloatImage& tgt, const Pairing& p);
    bool showsAlignedTarget(double time) const;

    // Align Target to Source (MatchGrade.md, section 10), on the current frame.
    void alignTarget(double time);
    // Analyze Reference Frames (MatchGrade.md, sections 5, 7 and 8).
    void analyze(double time);
    // The outcome of the sample collection: the samples are ready, the user cancelled, or the
    // analysis is refused (with the reason in the status line).
    enum class SamplesStatus { eOK, eCancelled, eRefused };
    // Moves the host's progress bar to done (0 to 1); true if the user cancelled: the host's
    // reply to progressUpdate, or the abort query.
    bool cancelled(double done);
    SamplesStatus gradedSamples(const std::vector<int>& frames, MatchGrade::GradedSamples* samples, std::string* reason);
    bool differentSamples(const std::vector<int>& sourceFrames, MatchGrade::DifferentSamples* samples);
    void analyzeDifferent(double time, const std::vector<int>& sourceFrames);
    void analyzePitie(double time, const std::vector<int>& sourceFrames);
    void storeAnalysis(const MatchGrade::Analysis& a);
    // Write and Import (MatchGrade.md, section 11).
    void writeExport(double time);
    void importCsp(double time);
    // The CDL fit with the current locks, written to the CDL parameters and cdlError (section 8).
    void fitAndSetCDL(double time);
    MatchGrade::CDL cdlAt(double time) const;
    // Auto-analyze Per Frame (section 9): the table of the rendered frame, or NULL.
    std::shared_ptr<const MatchGrade::Lut> perFrameLut(const RenderArguments& args, const Image* src);

    OfxRectI clipFormat(Clip* clip, double time) const;
    OfxRectI scaledFormat(const RenderArguments& args) const;
    Pairing pairing(double time, const OfxPointD& renderScale) const;

    // The panel states (MatchGrade.md, section 1.1): what is shown and what can be used.
    // updatePanel applies them when the build's rule says so (MatchGrade-compat.md, section 2.17).
    void updatePanel();
    void applyPanelStates();
    // The status line before any analysis, from the reference frames.
    std::string idleStatus() const;
    void setStatus(const std::string& text);

    // The stored analysis, read from its parameter.
    std::vector<unsigned char> storedBlock() const;
    // Reads the stored analysis into _analysis; a bad block is ignored, with a message.
    void loadAnalysis();
    bool isAnalysed() const;
    bool analysisIsLog() const;

    bool perFrame() const;
    // Tiles off while the render analyses or regrains the whole frame.
    void updateTiles();

    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_tgtClip;
    ChoiceParam* _task;
    ChoiceParam* _analysisType;
    ChoiceParam* _mask;
    BooleanParam* _applyToMask;
    ChoiceParam* _output;
    PushButtonParam* _align;
    Double2DParam* _alignScale;
    Double2DParam* _alignTranslation;
    BooleanParam* _autoCrop;
    BooleanParam* _showAligned;
    StringParam* _sourceRefFrames;
    PushButtonParam* _addSourceRefFrame;
    PushButtonParam* _deleteSourceRefFrame;
    StringParam* _targetRefFrames;
    PushButtonParam* _addTargetRefFrame;
    PushButtonParam* _deleteTargetRefFrame;
    ChoiceParam* _transform;
    ChoiceParam* _preLut;
    ChoiceParam* _preLutUsed;
    IntParam* _lutRes;
    ChoiceParam* _colorspace;
    IntParam* _iterations;
    IntParam* _pitieIterations;
    ChoiceParam* _pitieRotations;
    IntParam* _pitieSeed;
    DoubleParam* _pitieRelaxation;
    IntParam* _pitieBins;
    ChoiceParam* _pitieWorkingSpace;
    ChoiceParam* _pitieApply;
    BooleanParam* _pitieRegrain;
    DoubleParam* _pitieSmoothness;
    PushButtonParam* _analyze;
    RGBParam* _slope;
    BooleanParam* _lockSlope;
    RGBParam* _offset;
    BooleanParam* _lockOffset;
    RGBParam* _power;
    BooleanParam* _lockPower;
    DoubleParam* _saturation;
    BooleanParam* _lockSaturation;
    RGBParam* _cdlError;
    PushButtonParam* _calculateCDL;
    StringParam* _outFile;
    PushButtonParam* _writeLut;
    StringParam* _importFile;
    PushButtonParam* _importLut;
    StringParam* _status;
    BytesParam* _analysisBytes;    // the stored analysis, on hosts with Bytes params
    StringParam* _analysisString;  // else, in base64

    mutable std::mutex _analysisMutex;
    std::shared_ptr<const MatchGrade::Analysis> _analysis; // never null; empty before any analysis
    std::shared_ptr<const MatchGrade::Lut> _lut;           // its table, NULL before any analysis
    std::shared_ptr<const MatchGrade::PitieTransport> _transport; // its Pitié transport, or NULL

    std::mutex _regrainMutex;       // the last regrained frame (section 12.7)
    bool _regrainValid = false;
    RegrainKey _regrainKey;
    std::shared_ptr<const FloatImage> _regrained;

    std::mutex _perFrameMutex;      // the last per-frame analysis
    bool _perFrameValid = false;
#ifdef MATCHGRADE_NX_COMPAT
    bool _edited = false; // a begin-edit action came (MatchGrade-compat.md, section 2.17)
#endif
    PerFrameKey _perFrameKey;
    std::shared_ptr<const MatchGrade::Lut> _perFrameLut;
};

MatchGradePlugin::MatchGradePlugin(OfxImageEffectHandle handle)
    : ImageEffect(handle)
    , _dstClip(fetchClip(kOfxImageEffectOutputClipName))
    , _srcClip(fetchClip(kOfxImageEffectSimpleSourceClipName))
    , _tgtClip(fetchClip(kClipTarget))
    , _task(fetchChoiceParam(kParamTask))
    , _analysisType(fetchChoiceParam(kParamAnalysisType))
    , _mask(fetchChoiceParam(kParamMask))
    , _applyToMask(fetchBooleanParam(kParamApplyToMask))
    , _output(fetchChoiceParam(kParamOutput))
    , _align(fetchPushButtonParam(kParamAlign))
    , _alignScale(fetchDouble2DParam(kParamAlignScale))
    , _alignTranslation(fetchDouble2DParam(kParamAlignTranslation))
    , _autoCrop(fetchBooleanParam(kParamAutoCrop))
    , _showAligned(fetchBooleanParam(kParamShowAligned))
    , _sourceRefFrames(fetchStringParam(kParamSourceRefFrames))
    , _addSourceRefFrame(fetchPushButtonParam(kParamAddSourceRefFrame))
    , _deleteSourceRefFrame(fetchPushButtonParam(kParamDeleteSourceRefFrame))
    , _targetRefFrames(fetchStringParam(kParamTargetRefFrames))
    , _addTargetRefFrame(fetchPushButtonParam(kParamAddTargetRefFrame))
    , _deleteTargetRefFrame(fetchPushButtonParam(kParamDeleteTargetRefFrame))
    , _transform(fetchChoiceParam(kParamTransform))
    , _preLut(fetchChoiceParam(kParamPreLut))
    , _preLutUsed(fetchChoiceParam(kParamPreLutUsed))
    , _lutRes(fetchIntParam(kParamLutRes))
    , _colorspace(fetchChoiceParam(kParamColorspace))
    , _iterations(fetchIntParam(kParamIterations))
    , _pitieIterations(fetchIntParam(kParamPitieIterations))
    , _pitieRotations(fetchChoiceParam(kParamPitieRotations))
    , _pitieSeed(fetchIntParam(kParamPitieSeed))
    , _pitieRelaxation(fetchDoubleParam(kParamPitieRelaxation))
    , _pitieBins(fetchIntParam(kParamPitieBins))
    , _pitieWorkingSpace(fetchChoiceParam(kParamPitieWorkingSpace))
    , _pitieApply(fetchChoiceParam(kParamPitieApply))
    , _pitieRegrain(fetchBooleanParam(kParamPitieRegrain))
    , _pitieSmoothness(fetchDoubleParam(kParamPitieSmoothness))
    , _analyze(fetchPushButtonParam(kParamAnalyze))
    , _slope(fetchRGBParam(kParamSlope))
    , _lockSlope(fetchBooleanParam(kParamLockSlope))
    , _offset(fetchRGBParam(kParamOffset))
    , _lockOffset(fetchBooleanParam(kParamLockOffset))
    , _power(fetchRGBParam(kParamPower))
    , _lockPower(fetchBooleanParam(kParamLockPower))
    , _saturation(fetchDoubleParam(kParamSaturation))
    , _lockSaturation(fetchBooleanParam(kParamLockSaturation))
    , _cdlError(fetchRGBParam(kParamCDLError))
    , _calculateCDL(fetchPushButtonParam(kParamCalculateCDL))
    , _outFile(fetchStringParam(kParamOutFile))
    , _writeLut(fetchPushButtonParam(kParamWriteLut))
    , _importFile(fetchStringParam(kParamImportFile))
    , _importLut(fetchPushButtonParam(kParamImportLut))
    , _status(fetchStringParam(kParamStatus))
    , _analysisBytes(NULL)
    , _analysisString(NULL)
    , _analysis(std::make_shared<const MatchGrade::Analysis>())
{
    assert( _dstClip && _srcClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                                     _dstClip->getPixelComponents() == ePixelComponentRGBA) );
    if (getParamType(kParamAnalysis) == eBytesParam) {
        _analysisBytes = fetchBytesParam(kParamAnalysis);
    } else {
        _analysisString = fetchStringParam(kParamAnalysis);
    }
    loadAnalysis();
    // The default build applies the panel states when the node is made, so that a node made by a
    // script has the panel of a node made from the menu (MatchGrade.md, section 1.1); the
    // compatibility build waits for the first begin-edit action (updatePanel).
    updatePanel();
    updateTiles();
}

void
MatchGradePlugin::updateTiles()
{
    // The per-frame analysis and the regraining work on the whole frame: with tiles, every render
    // call would convert, hash and analyse or regrain the whole frame again. "V1.4: It is now possible (defined) to
    // change OfxImageEffectPropSupportsTiles in Instance Changed" (ofxImageEffect.h); on older
    // hosts the instance keeps the descriptor's value.
    const bool whole = perFrame() || ( kHasPitie && (_task->getValue() == eTaskPitie) && _pitieRegrain->getValue() );
    setSupportsTiles(kSupportsTiles && !whole);
}

void
MatchGradePlugin::updatePanel()
{
#ifdef MATCHGRADE_NX_COMPAT
    // MatchGrade-compat.md, section 2.17: the reference sets the panel states only once its panel
    // has been opened, so a node made by a script keeps every parameter enabled and visible. The
    // states follow the panel, from the first kOfxActionBeginInstanceEdit on, even after the last
    // editor closes, whatever the change's reason; the default build applies them from the start,
    // since they depend only on the parameter values.
    if (!_edited) {
        return;
    }
#endif
    applyPanelStates();
}

#ifdef MATCHGRADE_NX_COMPAT
void
MatchGradePlugin::beginEdit()
{
    _edited = true;
    applyPanelStates();
}
#endif

std::vector<unsigned char>
MatchGradePlugin::storedBlock() const
{
    std::vector<unsigned char> block;
    if (_analysisBytes) {
        _analysisBytes->getValue(block);
    } else if (_analysisString) {
        std::string text;
        _analysisString->getValue(text);
        if ( !MatchGrade::base64Decode(text, &block) ) {
            block.assign(1, 0); // not base64: refused as a bad magic
        }
    }

    return block;
}

void
MatchGradePlugin::loadAnalysis()
{
    const std::vector<unsigned char> block = storedBlock();
    auto a = std::make_shared<MatchGrade::Analysis>();
    MatchGrade::ParseStatus s = MatchGrade::parse(block.data(), block.size(), a.get());
    std::shared_ptr<MatchGrade::PitieTransport> transport;
    if ( kHasPitie && (s == MatchGrade::ParseStatus::eOK) && !a->transport.empty() ) {
        // the Pitié transport (MatchGrade.md, section 12.5); a build without the task applies the
        // table alone
        transport = std::make_shared<MatchGrade::PitieTransport>();
        if ( !transport->decode(a->transport) ) {
            s = MatchGrade::ParseStatus::eBadValue;
            transport.reset();
        }
    }
    if ( (s == MatchGrade::ParseStatus::eOK) || (s == MatchGrade::ParseStatus::eEmpty) ) {
        clearPersistentMessage();
    } else {
        // the node renders as if it had never been analysed (MatchGrade.md, sections 3 and 4.4)
        *a = MatchGrade::Analysis();
        setPersistentMessage( Message::eMessageWarning, "", MatchGrade::parseStatusMessage(s) );
    }
    std::shared_ptr<const MatchGrade::Lut> lut;
    if ( !a->empty() ) {
        lut = std::make_shared<const MatchGrade::Lut>(*a);
    }
    std::lock_guard<std::mutex> lock(_analysisMutex);
    _analysis = std::move(a);
    _lut = std::move(lut);
    _transport = std::move(transport);
}

bool
MatchGradePlugin::isAnalysed() const
{
    std::lock_guard<std::mutex> lock(_analysisMutex);

    return !_analysis->empty();
}

bool
MatchGradePlugin::analysisIsLog() const
{
    std::lock_guard<std::mutex> lock(_analysisMutex);

    return _analysis->log;
}

bool
MatchGradePlugin::perFrame() const
{
    return (_task->getValue() == eTaskGraded) && (_analysisType->getValue() == eAnalysisTypePerFrame);
}

std::string
MatchGradePlugin::idleStatus() const
{
    if ( perFrame() ) {
        return kStatusPerFrame;
    }
    std::string text;
    _sourceRefFrames->getValue(text);
    const bool hasSource = !parseFrames(text).empty();
    _targetRefFrames->getValue(text);
    const bool hasTarget = !parseFrames(text).empty();
    if (_task->getValue() == eTaskGraded) {
        return hasSource ? kStatusNeedAnalysis : kStatusNeedSourceFrame;
    }

    return (hasSource && hasTarget) ? kStatusNeedAnalysis : kStatusNeedBothFrames;
}

void
MatchGradePlugin::setStatus(const std::string& text)
{
    std::string old;
    _status->getValue(old);
    if (old != text) {
        _status->setValue(text);
    }
}

void
MatchGradePlugin::applyPanelStates()
{
    const TaskEnum task = static_cast<TaskEnum>( _task->getValue() );
    const bool different = (task != eTaskGraded);
    const bool perFrameMode = perFrame();
    std::string text;
    _sourceRefFrames->getValue(text);
    const bool hasSource = !parseFrames(text).empty();
    _targetRefFrames->getValue(text);
    const bool hasTarget = !parseFrames(text).empty();
    const bool framesOK = hasSource && (!different || hasTarget);
    const bool analysed = isAnalysed();
    // Auto Detect is compatible with any analysis; Linear and Logarithmic with the one that used
    // them (Pre LUT Used).
    const PreLutEnum preLut = static_cast<PreLutEnum>( _preLut->getValue() );
    const bool preLutOK = (preLut == ePreLutAuto) || ( (preLut == ePreLutLog) == analysisIsLog() );
    const bool cdlShown = (_transform->getValue() == eTransformCDL) && !perFrameMode;
    const bool cdlEnabled = perFrameMode || ( analysed && preLutOK && (!different || hasTarget) );

    // what the reference frames enable
    _transform->setEnabled(framesOK);
    _preLut->setEnabled(framesOK || perFrameMode);
    _lutRes->setEnabled(framesOK || perFrameMode);
    _colorspace->setEnabled(framesOK);
    _iterations->setEnabled(framesOK);
    _analyze->setEnabled(framesOK);

    // the Mask
    _applyToMask->setIsSecret(_mask->getValue() == eMaskNone);

    // the task
    _analysisType->setEnabled(!different);
    _colorspace->setIsSecret(task != eTaskDifferent);
    _iterations->setIsSecret(task != eTaskDifferent);
    Param* const pitie[] = {
        _pitieIterations, _pitieRotations, _pitieSeed, _pitieRelaxation, _pitieBins, _pitieWorkingSpace,
        _pitieApply, _pitieRegrain, _pitieSmoothness,
    };
    for (Param* p : pitie) {
        p->setIsSecret(!kHasPitie || task != eTaskPitie);
    }
    Param* const alignment[] = { _align, _alignScale, _alignTranslation, _autoCrop, _showAligned };
    for (Param* p : alignment) {
        p->setIsSecret(different);
    }

    // the reference frames, hidden in Auto-analyze Per Frame
    _sourceRefFrames->setIsSecret(perFrameMode);
    _addSourceRefFrame->setIsSecret(perFrameMode);
    _deleteSourceRefFrame->setIsSecret(perFrameMode);
    _targetRefFrames->setIsSecret(perFrameMode || !different);
    _addTargetRefFrame->setIsSecret(perFrameMode || !different);
    _deleteTargetRefFrame->setIsSecret(perFrameMode || !different);
    _transform->setIsSecret(perFrameMode);
    _analyze->setIsSecret(perFrameMode);
    _preLutUsed->setIsSecret(perFrameMode);

    // the CDL
    struct Term
    {
        Param* term;
        BooleanParam* lock;
    };
    const Term terms[] = {
        { _slope, _lockSlope }, { _offset, _lockOffset }, { _power, _lockPower }, { _saturation, _lockSaturation },
    };
    for (const Term& t : terms) {
        t.term->setIsSecret(!cdlShown);
        t.lock->setIsSecret(!cdlShown);
        t.term->setEnabled( cdlEnabled && !t.lock->getValue() );
        t.lock->setEnabled(cdlEnabled);
    }
    _cdlError->setIsSecret(!cdlShown);
    _calculateCDL->setIsSecret(!cdlShown);
    _calculateCDL->setEnabled(cdlEnabled);

    // the export controls
    _outFile->setIsSecret(perFrameMode);
    _writeLut->setIsSecret(perFrameMode);
    _outFile->setEnabled(analysed);
    _writeLut->setEnabled(analysed);
} // MatchGradePlugin::applyPanelStates

void
MatchGradePlugin::changedParam(const InstanceChangedArgs &args,
                               const std::string &paramName)
{
    if (args.reason == eChangeTime) {
        return;
    }
    if (paramName == kParamAnalysis) {
        loadAnalysis();
    } else if (paramName == kParamAnalyze) {
        analyze(args.time);
        updatePanel();

        return;
    } else if (paramName == kParamAlign) {
        alignTarget(args.time);

        return;
    } else if (paramName == kParamCalculateCDL) {
        fitAndSetCDL(args.time);

        return;
    } else if (paramName == kParamWriteLut) {
        writeExport(args.time);

        return;
    } else if (paramName == kParamImportLut) {
        importCsp(args.time);
        updatePanel();

        return;
    } else if ( (paramName == kParamAddSourceRefFrame) || (paramName == kParamDeleteSourceRefFrame) ||
                (paramName == kParamAddTargetRefFrame) || (paramName == kParamDeleteTargetRefFrame) ) {
        const bool source = (paramName == kParamAddSourceRefFrame) || (paramName == kParamDeleteSourceRefFrame);
        const bool add = (paramName == kParamAddSourceRefFrame) || (paramName == kParamAddTargetRefFrame);
        StringParam* const list = source ? _sourceRefFrames : _targetRefFrames;
        std::string text;
        list->getValue(text);
        std::vector<int> frames = parseFrames(text);
        const int frame = static_cast<int>( std::lround(args.time) );
        const auto it = std::lower_bound(frames.begin(), frames.end(), frame);
        if ( add && ( ( it == frames.end() ) || (*it != frame) ) ) {
            frames.insert(it, frame);
        } else if ( !add && ( it != frames.end() ) && (*it == frame) ) {
            frames.erase(it);
        }
        const std::string newText = formatFrames(frames);
        if (newText != text) {
            list->setValue(newText); // changedParam(list) follows
        }

        return;
    }

    // the status line
    if (paramName == kParamStatus) {
        return;
    }
    const bool configures =
        (paramName == kParamTask) || (paramName == kParamSourceRefFrames) || (paramName == kParamTargetRefFrames) ||
        (paramName == kParamPreLut) || (paramName == kParamLutRes) || (paramName == kParamColorspace) ||
        (paramName == kParamIterations) || (paramName == kParamAlignScale) || (paramName == kParamAlignTranslation) ||
        (paramName == kParamAutoCrop) || (paramName == kParamPitieIterations) || (paramName == kParamPitieRotations) ||
        (paramName == kParamPitieSeed) || (paramName == kParamPitieRelaxation) || (paramName == kParamPitieBins) ||
        (paramName == kParamPitieWorkingSpace) || (paramName == kParamMask);
    if ( perFrame() ) {
        setStatus(kStatusPerFrame);
    } else if ( !isAnalysed() ) {
        setStatus( idleStatus() );
    } else if (configures) {
        setStatus(kStatusNeedNewAnalysis);
    }

    updatePanel();
    updateTiles();
} // MatchGradePlugin::changedParam

bool
MatchGradePlugin::isIdentity(const IsIdentityArguments &args,
                             Clip * &identityClip,
                             double & /*identityTime*/
#ifdef OFX_EXTENSIONS_NUKE
                             , int& /*view*/
                             , std::string& /*plane*/
#endif
                             )
{
    const OutputEnum output = static_cast<OutputEnum>( _output->getValueAtTime(args.time) );
    if (output == eOutputSource) {
        identityClip = _srcClip;

        return true;
    }
    if (output == eOutputTarget) {
        identityClip = _tgtClip;

        return true;
    }
    if ( showsAlignedTarget(args.time) ) {
        return false;
    }
#ifndef MATCHGRADE_NX_COMPAT
    if ( !perFrame() && !isAnalysed() ) {
        // before any analysis, the Matched output is the Source (MatchGrade.md, section 4.4)
        identityClip = _srcClip;

        return true;
    }
#endif

    return false;
}

// The Source's format, in pixels at render scale 1 (the Natron extension), else its region of
// definition.
OfxRectI
MatchGradePlugin::clipFormat(Clip* clip,
                             double time) const
{
    OfxRectI r = {0, 0, 0, 0};
#ifdef OFX_EXTENSIONS_NATRON
    clip->getFormat(r);
#endif
    if ( (r.x2 <= r.x1) || (r.y2 <= r.y1) ) {
        const OfxRectD rod = clip->getRegionOfDefinition(time);
        const double par = clip->getPixelAspectRatio();
        const OfxPointD scale = {1., 1.};
        Coords::toPixelEnclosing(rod, scale, par, &r);
    }

    return r;
}

Pairing
MatchGradePlugin::pairing(double time,
                          const OfxPointD& renderScale) const
{
    Pairing p;
    p.mask = static_cast<MaskEnum>( _mask->getValueAtTime(time) );
    double sx, sy, tx, ty;
    _alignScale->getValueAtTime(time, sx, sy);
    _alignTranslation->getValueAtTime(time, tx, ty);
    // the alignment applies when it is not the identity
    p.align = (sx != 1.) || (sy != 1.) || (tx != 0.) || (ty != 0.);
    // Translation is canonical: pixels at the render scale, along x divided by the Source's
    // pixel aspect ratio
    const double par = ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : 1.;
    p.s[0] = sx;
    p.s[1] = sy;
    p.t[0] = tx * renderScale.x / ( (par > 0.) ? par : 1. );
    p.t[1] = ty * renderScale.y;
    p.crop = p.align && _autoCrop->getValueAtTime(time);

    return p;
}

namespace {
// The whole frame of a clip, for the analyses and the alignment. Outside a render, a fetch without
// a region may give less: "If the region parameter is not set, then the region fetched will be at
// least the Region of Interest the effect has previously specified, clipped the clip's Region of
// Definition" (ofxImageEffect.h, clipGetImage).
Image*
fetchWholeImage(Clip* clip,
                double time)
{
    return clip->fetchImage( time, clip->getRegionOfDefinition(time) );
}
} // namespace

// Collects the samples of Match Graded Source on the given frames, at render scale 1 (an analysis)
// or on the given images (the per-frame analysis). A refused analysis sets reason.
MatchGradePlugin::SamplesStatus
MatchGradePlugin::gradedSamples(const std::vector<int>& frames,
                                MatchGrade::GradedSamples* samples,
                                std::string* reason)
{
    if ( !_tgtClip || !_tgtClip->isConnected() ) {
        *reason = "The analysis needs a Target.";

        return SamplesStatus::eRefused;
    }
    const OfxPointD one = {1., 1.};
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if ( cancelled( double(i) / frames.size() ) ) {
            return SamplesStatus::eCancelled;
        }
        const int frame = frames[i];
        const double time = frame;
        Pairing p = pairing(time, one);
        if (!p.align) {
            const OfxRectI fs = clipFormat(_srcClip, time);
            const OfxRectI ft = clipFormat(_tgtClip, time);
            if ( (fs.x1 != ft.x1) || (fs.x2 != ft.x2) || (fs.y1 != ft.y1) || (fs.y2 != ft.y2) ) {
                *reason = "The Source and the Target have different formats: use Align Target to Source, or reformat the Target.";

                return SamplesStatus::eRefused;
            }
        }
        std::unique_ptr<const Image> s( fetchWholeImage(_srcClip, time) );
        std::unique_ptr<const Image> t( fetchWholeImage(_tgtClip, time) );
        const FloatImage src = toFloat( s.get() );
        const FloatImage tgt = toFloat( t.get() );
        if ( src.empty() ) {
            continue;
        }
        if (p.crop) {
            const OfxRectI fs = clipFormat(_srcClip, time);
            p.cropRect = alignedCrop( p, targetContentBox(tgt, fs), fs );
        }
        addGradedSamples( src, tgt, p, sampleRules( true, clipFormat(_srcClip, time) ), samples );
    }
    if ( samples->pairs.empty() ) {
        *reason = "No Source sample is selected: check the Mask and the reference frames.";

        return SamplesStatus::eRefused;
    }

    return SamplesStatus::eOK;
}

bool
MatchGradePlugin::cancelled(double done)
{
    // ofxProgress.h, progressUpdate: kOfxStatReplyNo "the progress object was successfully
    // updated and the task should abort"
    return !progressUpdate( std::min(std::max(done, 0.), 1.) ) || abort();
}

void
MatchGradePlugin::storeAnalysis(const MatchGrade::Analysis& a)
{
    const std::vector<unsigned char> block = MatchGrade::serialize(a);
    if (_analysisBytes) {
        _analysisBytes->setValue(block);
    } else if (_analysisString) {
        _analysisString->setValue( MatchGrade::base64Encode( block.data(), block.size() ) );
    }
    loadAnalysis(); // also done by changedParam on hosts that report the plug-in's own edits
}

void
setRGB(RGBParam* param,
       double time,
       const double v[3])
{
    if (param->getNumKeys() > 0) {
        param->setValueAtTime(time, v[0], v[1], v[2]);
    } else {
        param->setValue(v[0], v[1], v[2]);
    }
}

void
getRGB(RGBParam* param,
       double time,
       double v[3])
{
    param->getValueAtTime(time, v[0], v[1], v[2]);
}

MatchGrade::CDL
MatchGradePlugin::cdlAt(double time) const
{
    MatchGrade::CDL cdl;
    getRGB(_slope, time, cdl.slope);
    getRGB(_offset, time, cdl.offset);
    getRGB(_power, time, cdl.power);
    cdl.saturation = _saturation->getValueAtTime(time);

    return cdl;
}

void
MatchGradePlugin::fitAndSetCDL(double time)
{
    std::shared_ptr<const MatchGrade::Analysis> a;
    {
        std::lock_guard<std::mutex> lock(_analysisMutex);
        a = _analysis;
    }
    MatchGrade::CDLLocks locks;
    locks.slope = _lockSlope->getValue();
    locks.offset = _lockOffset->getValue();
    locks.power = _lockPower->getValue();
    locks.saturation = _lockSaturation->getValue();
    MatchGrade::CDL cdl = cdlAt(time);
    double error[3];
    MatchGrade::fitCDL(*a, locks, &cdl, error);
    // set(f, values): runs the parameter change f. In the compatibility build, the fit on a table
    // with a non-finite node returns a NaN saturation and a NaN cdlError (MatchGrade-compat.md,
    // section 2.6), which a host may refuse (hostDemo answers kOfxStatErrValue): the parameter then
    // keeps its previous value, so that the analysis still stores its table and sets the status.
    auto set = [](const std::function<void()>& f,
                  std::initializer_list<double> values) {
#ifdef MATCHGRADE_NX_COMPAT
        bool finite = true;
        for (double v : values) {
            finite = finite && std::isfinite(v);
        }
        if (!finite) {
            try {
                f();
            } catch (const OFX::Exception::Suite&) {
                // refused by the host: the previous value stays
            }

            return;
        }
#else
        (void)values;
#endif
        f();
    };
    if (!locks.slope) {
        set([&] { setRGB(_slope, time, cdl.slope); }, {cdl.slope[0], cdl.slope[1], cdl.slope[2]});
    }
    if (!locks.offset) {
        set([&] { setRGB(_offset, time, cdl.offset); }, {cdl.offset[0], cdl.offset[1], cdl.offset[2]});
    }
    if (!locks.power) {
        set([&] { setRGB(_power, time, cdl.power); }, {cdl.power[0], cdl.power[1], cdl.power[2]});
    }
    if (!locks.saturation) {
        set([&] {
            if (_saturation->getNumKeys() > 0) {
                _saturation->setValueAtTime(time, cdl.saturation);
            } else {
                _saturation->setValue(cdl.saturation);
            }
        }, {cdl.saturation});
    }
    set([&] { _cdlError->setValue(error[0], error[1], error[2]); }, {error[0], error[1], error[2]});
}

void
MatchGradePlugin::alignTarget(double time)
{
    if ( !_srcClip || !_srcClip->isConnected() || !_tgtClip || !_tgtClip->isConnected() ) {
        setStatus("Align Target to Source needs a Source and a Target.");

        return;
    }
    std::unique_ptr<const Image> s( fetchWholeImage(_srcClip, time) );
    std::unique_ptr<const Image> t( fetchWholeImage(_tgtClip, time) );
    const FloatImage src = toFloat( s.get() );
    const FloatImage tgt = toFloat( t.get() );
    if ( src.empty() || tgt.empty() ) {
        setStatus("Align Target to Source needs a Source and a Target image at this frame.");

        return;
    }
    const OfxRectI fs = clipFormat(_srcClip, time);
    const int format[4] = { fs.x1, fs.y1, fs.x2, fs.y2 };
    MatchGrade::AlignResult r;
    {
        ProgressScope progress(*this, "MatchGrade: aligning the Target to the Source");
        r = MatchGrade::alignImages(toAlignImage(src), toAlignImage(tgt), format, [this](double done) { return cancelled(done); });
    }
    if ( !r.ok && (r.reason == "cancelled") ) {
        setStatus("The alignment was cancelled.");

        return;
    }
    if (!r.ok) {
        // the parameters keep their values (MatchGrade.md, section 10)
        setStatus("Align Target to Source failed: " + r.reason + ".");

        return;
    }
    // Translation is canonical: pixels along x times the Source's pixel aspect ratio
    const double par = _srcClip->getPixelAspectRatio();
    _alignScale->setValue(r.s[0], r.s[1]);
    _alignTranslation->setValue(r.t[0] * ( (par > 0.) ? par : 1. ), r.t[1]);
    char buf[256];
    std::snprintf(buf, sizeof buf, "Aligned: Scale %.6g, %.6g, Translation %.6g, %.6g.%s", r.s[0], r.s[1],
                  r.t[0] * ( (par > 0.) ? par : 1. ), r.t[1], isAnalysed() ? " Press Analyze Reference Frames for a new analysis." : "");
    setStatus(buf);
    updatePanel();
} // MatchGradePlugin::alignTarget

namespace {
// The file name of path without its directories, and its extension in lower case (without the dot).
void
splitPath(const std::string& path,
          std::string* base,
          std::string* ext)
{
    const std::size_t slash = path.find_last_of("/\\");
    std::string name = (slash == std::string::npos) ? path : path.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    ext->clear();
    if ( (dot != std::string::npos) && (dot > 0) ) {
        *ext = name.substr(dot + 1);
        for (char& c : *ext) {
            if ( (c >= 'A') && (c <= 'Z') ) {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        name.resize(dot);
    }
    *base = name;
}

bool
writeFile(const std::string& path,
          const std::string& text)
{
    std::FILE* f = OFX::fopen_utf8(path.c_str(), "wb"); // "\n" line ends on every platform
    if (!f) {
        return false;
    }
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();

    return (std::fclose(f) == 0) && ok;
}
} // namespace

// Write (MatchGrade.md, section 11): Transform chooses the grade, the extension the format.
void
MatchGradePlugin::writeExport(double time)
{
    std::shared_ptr<const MatchGrade::Analysis> a;
    {
        std::lock_guard<std::mutex> lock(_analysisMutex);
        a = _analysis;
    }
    if ( a->empty() ) {
        setStatus("Write needs an analysis: press Analyze Reference Frames first.");

        return;
    }
    std::string path;
    _outFile->getValue(path);
    if ( path.empty() ) {
        setStatus("Write needs an Export File.");

        return;
    }
    std::string base, ext;
    splitPath(path, &base, &ext);
    const bool cdl = (_transform->getValue() == eTransformCDL);
    std::string text;
    bool resampled = false;
    if (!cdl && (ext == "csp") ) {
        text = MatchGrade::writeCsp(*a, base);
    } else if (!cdl && (ext == "cube") ) {
        text = MatchGrade::writeCube(*a, base, &resampled);
    } else if ( cdl && ( (ext == "cc") || (ext == "ccc") || (ext == "cdl") ) ) {
        const MatchGrade::CdlFile kind = (ext == "cc") ? MatchGrade::CdlFile::eCC :
                                         (ext == "ccc") ? MatchGrade::CdlFile::eCCC : MatchGrade::CdlFile::eCDL;
        text = MatchGrade::writeCdl(cdlAt(time), base, kind);
    } else {
        setStatus(cdl ? "With Transform set to CDL, the Export File must end in .cc, .ccc or .cdl." :
                  "With Transform set to 3D LUT, the Export File must end in .csp or .cube.");

        return;
    }
    if ( !writeFile(path, text) ) {
        setStatus("Could not write " + path + ".");

        return;
    }
    if (resampled) {
        setStatus("Wrote " + path + ": the Logarithmic table was resampled onto a grid evenly spaced in linear values, so the dark values lose precision (the .csp keeps them).");
    } else {
        setStatus("Wrote " + path + ".");
    }
} // MatchGradePlugin::writeExport

// Import (MatchGrade.md, section 11): a .csp as the stored analysis. A file that cannot be read
// leaves the stored analysis as it was.
void
MatchGradePlugin::importCsp(double time)
{
    std::string path;
    _importFile->getValue(path);
    if ( path.empty() ) {
        setStatus("Import needs an Import File.");

        return;
    }
    std::string text;
    if ( !OFX::read_file_utf8(path.c_str(), "rb", &text) ) {
        setStatus("Could not read " + path + ".");

        return;
    }
    MatchGrade::CspImport imported;
    if ( !MatchGrade::readCsp(text, &imported) ) {
        setStatus("Could not import " + path + ": " + imported.error + ".");

        return;
    }
    const MatchGrade::Analysis& a = imported.analysis;
    storeAnalysis(a);
    _preLutUsed->setValue(a.log ? ePreLutUsedLog : ePreLutUsedLinear);
    fitAndSetCDL(time);
    char buf[128];
    std::snprintf(buf, sizeof buf, "a %s table, LUT Resolution %d", a.log ? "Logarithmic" : "Linear", a.n);
    std::string status = "Imported " + path + ": " + buf;
    if (imported.withWeights) {
        status += ", with its weights.";
    } else if (imported.fromPlugin) {
        status += ". Its weights are missing or damaged: it loads as a fixed grade, every node trusted.";
    } else {
        status += ", a fixed grade from another tool: every node is trusted, and Analyze Reference Frames replaces it.";
    }
    if (imported.resampled) {
        status += " Its pre-LUT of more than two points was resampled onto an evenly spaced grid, which changes the grade between its points.";
    }
    setStatus(status);
} // MatchGradePlugin::importCsp

void
MatchGradePlugin::analyze(double time)
{
    const TaskEnum task = static_cast<TaskEnum>( _task->getValue() );
    std::string text;
    _sourceRefFrames->getValue(text);
    const std::vector<int> frames = parseFrames(text);
    if (task == eTaskDifferent) {
        analyzeDifferent(time, frames);

        return;
    }
    if (task == eTaskPitie) {
        if (kHasPitie) {
            analyzePitie(time, frames);
        } else {
            setStatus("Match Different Clip (Pitié) is not part of this build.");
        }

        return;
    }
    if ( frames.empty() ) {
        setStatus(kStatusNeedSourceFrame);

        return;
    }
    MatchGrade::GradedSamples samples;
    std::string error;
    SamplesStatus st;
    {
        ProgressScope progress(*this, "MatchGrade: analysing the reference frames");
        st = gradedSamples(frames, &samples, &error);
    }
    if (st == SamplesStatus::eCancelled) {
        // a cancelled analysis keeps the previous one (MatchGrade.md, section 4.4)
        setStatus(kStatusCancelled);

        return;
    }
    if (st == SamplesStatus::eRefused) {
        // a failed analysis gives the identity, as before any analysis (MatchGrade.md, section 4.4)
        storeAnalysis( MatchGrade::Analysis() );
        setStatus(error);

        return;
    }
    const PreLutEnum preLut = static_cast<PreLutEnum>( _preLut->getValue() );
    const bool log = (preLut == ePreLutAuto) ? detectLogFirst( samples.domain, MatchGrade::autoDetectSampleCount(samples) ) :
                     (preLut == ePreLutLog);
    std::size_t trusted = 0;
    const MatchGrade::Analysis a = MatchGrade::analyzeGraded(samples, _lutRes->getValue(), log, &trusted);
    storeAnalysis(a);
    _preLutUsed->setValue(log ? ePreLutUsedLog : ePreLutUsedLinear);
    fitAndSetCDL(time);
    setStatus( MatchGrade::analysisSummary("Match Graded Source", a, trusted) );
} // MatchGradePlugin::analyze

// The samples of both Match Different Clip tasks (MatchGrade.md, sections 6.1 and 12.1): false,
// with the status line set, if the analysis cannot run.
bool
MatchGradePlugin::differentSamples(const std::vector<int>& sourceFrames,
                                   MatchGrade::DifferentSamples* samples)
{
    std::string text;
    _targetRefFrames->getValue(text);
    const std::vector<int> targetFrames = parseFrames(text);
    if ( sourceFrames.empty() || targetFrames.empty() ) {
        setStatus(kStatusNeedBothFrames);

        return false;
    }
    if ( !_tgtClip || !_tgtClip->isConnected() ) {
        storeAnalysis( MatchGrade::Analysis() );
        setStatus("The analysis needs a Target.");

        return false;
    }
    ProgressScope progress(*this, "MatchGrade: analysing the reference frames");
    // the progress: the frames read so far, of both clips
    const double total = double( sourceFrames.size() + targetFrames.size() );
    std::size_t done = 0;
    for (int pass = 0; pass < 2; ++pass) {
        Clip* clip = pass ? _tgtClip : _srcClip;
        const std::vector<int>& frames = pass ? targetFrames : sourceFrames;
        MatchGrade::ClipSamples& clipSamples = pass ? samples->target : samples->source;
        // the frames in increasing order, each from its bottom row (section 12.1's order)
        for (int frame : frames) {
            if ( cancelled(done++ / total) ) {
                setStatus(kStatusCancelled);

                return false;
            }
            std::unique_ptr<const Image> img( fetchWholeImage(clip, frame) );
            const FloatImage f = toFloat( img.get() );
            if ( f.empty() ) {
                continue;
            }
            const SampleRules rules = sampleRules( _task->getValue() == eTaskDifferent, clipFormat(clip, frame) );
            const std::size_t pixels = addClipSamples(f, static_cast<MaskEnum>( _mask->getValueAtTime(frame) ), rules, &clipSamples);
            MatchGrade::endReferenceFrame(&clipSamples);
            if ( !pass && (samples->firstFramePixels == 0) ) {
                samples->firstFramePixels = pixels;
            }
        }
    }

    return true;
}

void
MatchGradePlugin::analyzeDifferent(double time,
                                   const std::vector<int>& sourceFrames)
{
    MatchGrade::DifferentSamples samples;
    if ( !differentSamples(sourceFrames, &samples) ) {
        return;
    }
    const PreLutEnum preLut = static_cast<PreLutEnum>( _preLut->getValue() );
    // Auto Detect looks at the Source alone (MatchGrade.md, sections 6.5 and 7)
    const bool log = (preLut == ePreLutAuto) ?
                     detectLogFirst( samples.source.domain, MatchGrade::autoDetectSampleCount(samples.source) ) :
                     (preLut == ePreLutLog);
    const int n = _lutRes->getValue();
    if ( samples.source.selected.empty() || samples.target.selected.empty() ) {
        // the identity table, and the reason (section 6.6)
#ifdef MATCHGRADE_NX_COMPAT
        if ( samples.source.selected.empty() && samples.target.selected.empty() ) {
            // MatchGrade-compat.md, section 2.8: with both selections empty, the reference stores
            // no table at all, so the node renders as before any analysis (section 2.2)
            storeAnalysis( MatchGrade::Analysis() );
            setStatus(kStatusNoSampleNoTable);

            return;
        }
        // MatchGrade-compat.md, section 2.8: with one selection empty, the reference stores a NaN
        // table, so that every graded pixel is NaN; the default build stores the identity and says
        // why
        MatchGrade::Analysis nanTable = MatchGrade::identityDifferent(samples, n, log);
        std::fill( nanTable.values.begin(), nanTable.values.end(), std::numeric_limits<float>::quiet_NaN() );
        storeAnalysis(nanTable);
        _preLutUsed->setValue(log ? ePreLutUsedLog : ePreLutUsedLinear);
        fitAndSetCDL(time);
        setStatus(samples.source.selected.empty() ? kStatusNoSourceSampleNaN : kStatusNoTargetSampleNaN);
#else
        storeAnalysis( MatchGrade::identityDifferent(samples, n, log) );
        _preLutUsed->setValue(log ? ePreLutUsedLog : ePreLutUsedLinear);
        fitAndSetCDL(time);
        setStatus(samples.source.selected.empty() ? kStatusNoSourceSample : kStatusNoTargetSample);
#endif

        return;
    }
    MatchGrade::Colourspace space = MatchGrade::Colourspace::eRGB;
    switch ( _colorspace->getValue() ) {
    case eColorspaceYUV:
        space = MatchGrade::Colourspace::eYUV;
        break;
    case eColorspaceLAB:
        space = MatchGrade::Colourspace::eLAB;
        break;
    default:
        break;
    }
    std::size_t trusted = 0;
    const MatchGrade::Analysis a = MatchGrade::analyzeDifferent(samples, n, log, space, _iterations->getValue(), &trusted);
    storeAnalysis(a);
    _preLutUsed->setValue(log ? ePreLutUsedLog : ePreLutUsedLinear);
    fitAndSetCDL(time);
    setStatus( MatchGrade::analysisSummary("Match Different Clip", a, trusted) );
} // MatchGradePlugin::analyzeDifferent

void
MatchGradePlugin::analyzePitie(double time,
                               const std::vector<int>& sourceFrames)
{
    MatchGrade::DifferentSamples samples;
    if ( !differentSamples(sourceFrames, &samples) ) {
        return;
    }
    MatchGrade::PitieSettings settings;
    settings.iterations = _pitieIterations->getValue();
    settings.random = (_pitieRotations->getValue() == ePitieRotationsRandom);
    settings.seed = static_cast<std::uint64_t>( std::max(_pitieSeed->getValue(), 0) );
    settings.relaxation = _pitieRelaxation->getValue();
    settings.bins = _pitieBins->getValue();
    settings.acescct = (_pitieWorkingSpace->getValue() == ePitieWorkingSpaceACEScct);
    // Auto Detect: the log pre-LUT with ACEScct, the linear one with Linear (section 12.5)
    const PreLutEnum preLut = static_cast<PreLutEnum>( _preLut->getValue() );
    const bool log = (preLut == ePreLutAuto) ? settings.acescct : (preLut == ePreLutLog);
    MatchGrade::Analysis a;
    MatchGrade::PitieStatus st;
    {
        ProgressScope progress(*this, "MatchGrade: matching the colour distributions");
        st = MatchGrade::analyzePitie(samples, _lutRes->getValue(), log, settings, [this](double done) { return cancelled(done); }, &a);
    }
    if (st == MatchGrade::PitieStatus::eAborted) {
        setStatus(kStatusCancelled);

        return;
    }
    if (st != MatchGrade::PitieStatus::eOK) {
        storeAnalysis( MatchGrade::Analysis() );
        setStatus("The distribution transfer refused its parameters.");

        return;
    }
    storeAnalysis(a);
    _preLutUsed->setValue(log ? ePreLutUsedLog : ePreLutUsedLinear);
    fitAndSetCDL(time);
    if ( samples.source.selected.empty() || samples.target.selected.empty() ) {
        setStatus(samples.source.selected.empty() ? kStatusNoSourceSample : kStatusNoTargetSample);
    } else {
        setStatus( MatchGrade::analysisSummary( "Match Different Clip (Pitié)", a, a.nodeCount() ) );
    }
} // MatchGradePlugin::analyzePitie

std::shared_ptr<const MatchGrade::Lut>
MatchGradePlugin::perFrameLut(const RenderArguments& args,
                              const Image* srcImg)
{
    // one analysis of the rendered frame (MatchGrade.md, section 9), on the images at the render
    // scale; the threshold's N is the Source's pixel count at that scale
    if ( !_tgtClip || !_tgtClip->isConnected() ) {
        return std::shared_ptr<const MatchGrade::Lut>();
    }
    PerFrameKey key;
    key.time = args.time;
    key.scale[0] = args.renderScale.x;
    key.scale[1] = args.renderScale.y;
    key.n = _lutRes->getValueAtTime(args.time);
    key.preLut = _preLut->getValueAtTime(args.time);
    Pairing p = pairing(args.time, args.renderScale);
    key.mask = p.mask;
    key.s[0] = p.s[0];
    key.s[1] = p.s[1];
    key.t[0] = p.t[0];
    key.t[1] = p.t[1];
    key.crop = p.crop;
    std::unique_ptr<const Image> t( _tgtClip->fetchImage(args.time) );
    const FloatImage src = toFloat(srcImg);
    const FloatImage tgt = toFloat( t.get() );
    // the images are part of the key: the inputs may change at the same time
    key.hash = imageHash(src, imageHash(tgt, 14695981039346656037ull) );
    std::lock_guard<std::mutex> lock(_perFrameMutex);
    if (_perFrameValid && (_perFrameKey == key) ) {
        return _perFrameLut;
    }
    std::shared_ptr<const MatchGrade::Lut> lut;
    bool sameFormat = true;
    if (!p.align) {
        const OfxRectI fs = clipFormat(_srcClip, args.time);
        const OfxRectI ft = clipFormat(_tgtClip, args.time);
        sameFormat = (fs.x1 == ft.x1) && (fs.x2 == ft.x2) && (fs.y1 == ft.y1) && (fs.y2 == ft.y2);
    }
    if ( sameFormat && !src.empty() ) {
        if (p.crop) {
            const OfxRectI fs = scaledFormat(args);
            p.cropRect = alignedCrop( p, targetContentBox(tgt, fs), fs );
        }
        MatchGrade::GradedSamples samples;
        const SampleRules rules = sampleRules( true, scaledFormat(args) );
        addGradedSamples(src, tgt, p, rules, &samples);
        if ( !samples.pairs.empty() ) {
            const bool log = (key.preLut == ePreLutAuto) ? detectLog(samples.domain, rules) : (key.preLut == ePreLutLog);
            lut = std::make_shared<const MatchGrade::Lut>( MatchGrade::analyzeGraded(samples, key.n, log, NULL) );
        }
    }
    _perFrameKey = key;
    _perFrameLut = lut;
    _perFrameValid = true;

    return lut;
} // MatchGradePlugin::perFrameLut

OfxRectI
MatchGradePlugin::scaledFormat(const RenderArguments& args) const
{
    OfxRectI fs = clipFormat(_srcClip, args.time);
    fs.x1 = static_cast<int>( std::floor(fs.x1 * args.renderScale.x) );
    fs.x2 = static_cast<int>( std::ceil(fs.x2 * args.renderScale.x) );
    fs.y1 = static_cast<int>( std::floor(fs.y1 * args.renderScale.y) );
    fs.y2 = static_cast<int>( std::ceil(fs.y2 * args.renderScale.y) );

    return fs;
}

bool
MatchGradePlugin::showsAlignedTarget(double time) const
{
    return (_task->getValue() == eTaskGraded) && _showAligned->getValueAtTime(time);
}

bool
MatchGradePlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                        OfxRectD &rod)
{
    if (_output->getValueAtTime(args.time) == eOutputTarget) {
        // the identity on the Target: the host's default would be the Source's RoD, "the union of
        // the RoDs of all the non optional input clips and the 'Source' input clip"
        // (ofxImageEffect.h, kOfxImageEffectActionGetRegionOfDefinition)
        if ( !_tgtClip || !_tgtClip->isConnected() ) {
            return false;
        }
        rod = _tgtClip->getRegionOfDefinition(args.time);

        return true;
    }
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    rod = _srcClip->getRegionOfDefinition(args.time);

    return true;
}

// The depth of a clip as MatchGrade reads it: its own, or float for one that it doesn't read (half).
BitDepthEnum
readDepth(const Clip& clip)
{
    const BitDepthEnum depth = clip.getUnmappedPixelDepth();

    return ( (depth == eBitDepthUByte) || (depth == eBitDepthUShort) ) ? depth : eBitDepthFloat;
}

// On a host that supports multiple clip depths and pixel aspect ratios, the Output has the components,
// depth, pixel aspect ratio and premultiplication of the clip that it shows (the Target with Output set
// to Target, else the Source), so that connecting a Target never changes the format of the Matched
// output (only the grade that the analysis measures on it), and the Target keeps its own depth: the
// analyses, the alignment and the per-frame table read it in float (toFloat()), at its own pixel aspect
// ratio (the pairing is in pixels: Align Target to Source finds the scale between the two grids). On
// another host, the spec's single depth and pixel aspect ratio mapping applies, but the components and
// the premultiplication are still set.
// https://openfx.readthedocs.io/en/main/Reference/ofxClipPreferences.html: with
// kOfxImageEffectPropSupportsMultipleClipDepths 0, "the host will transparently map all of an effect's
// input and output clips to a single depth", "the deepest depth of any input clip", and likewise for the
// pixel aspect ratios ("the smallest on all the inputs"); "If *both* the plugin and host set this to 1,
// then the plugin can [...] specify how the host is to map each clip, including the output clip". In the
// general context, "The output clip has its default components set to be: RGBA if any of the inputs is
// RGBA", but "all input clips may be remapped, as can the output clip". The plug-in sets the
// premultiplication of the output, since the host's default comes from all the inputs.
void
MatchGradePlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    const ImageEffectHostDescription& host = *getImageEffectHostDescription();
    if ( host.supportsMultipleClipDepths && _tgtClip && _tgtClip->isConnected() ) {
        clipPreferences.setClipBitDepth( *_tgtClip, readDepth(*_tgtClip) );
    }
    const bool showsTarget = (_output->getValue() == eOutputTarget) && _tgtClip && _tgtClip->isConnected();
    Clip* shown = showsTarget ? _tgtClip : _srcClip;
    if ( !shown || !shown->isConnected() ) {
        return;
    }
    // the shown clip's own components, or RGBA, to which the host maps the others (the inputs take RGB
    // and RGBA); MatchGrade has only the general context
    const PixelComponentEnum comps = (shown->getUnmappedPixelComponents() == ePixelComponentRGB) ?
                                     ePixelComponentRGB : ePixelComponentRGBA;
    clipPreferences.setClipComponents(*shown, comps);
    clipPreferences.setClipComponents(*_dstClip, comps);
    // the shown clip's premultiplication (the Matched output's alpha is the Source's): an RGB output is opaque
    clipPreferences.setOutputPremultiplication( (comps == ePixelComponentRGB) ? eImageOpaque : shown->getPreMultiplication() );
    if (host.supportsMultipleClipDepths) {
        const BitDepthEnum depth = readDepth(*shown);
        clipPreferences.setClipBitDepth(*shown, depth);
        clipPreferences.setClipBitDepth(*_dstClip, depth);
    }
    if (host.supportsMultipleClipPARs) {
        clipPreferences.setPixelAspectRatio( *_dstClip, shown->getPixelAspectRatio() );
    }
}

void
MatchGradePlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                       RegionOfInterestSetter &rois)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    const bool frame = perFrame();
    if ( frame || regrains(args.time) ) {
        // the per-frame analysis and the regraining read the whole frame
        rois.setRegionOfInterest( *_srcClip, _srcClip->getRegionOfDefinition(args.time) );
    }
    if ( !_tgtClip || !_tgtClip->isConnected() ) {
        return;
    }
    if ( frame || showsAlignedTarget(args.time) ) {
        rois.setRegionOfInterest( *_tgtClip, _tgtClip->getRegionOfDefinition(args.time) );
    } else if (_output->getValueAtTime(args.time) != eOutputTarget) {
        // the Matched render reads no Target pixel: "The default RoI is simply the value passed in
        // on the kOfxImageEffectPropRegionOfInterest inArgs property set" (ofxImageEffect.h)
        const OfxRectD empty = {0., 0., 0., 0.};
        rois.setRegionOfInterest(*_tgtClip, empty);
    }
}

template <class PIX, int nComponents, int maxValue>
void
MatchGradePlugin::renderMatched(const RenderArguments &args,
                                Image* dst,
                                const Image* src,
                                const MatchGrade::Lut* lut,
                                const MatchGrade::CDL* cdl,
                                const MatchGrade::PitieTransport* exact,
                                MaskEnum mask)
{
    const OfxRectI& w = args.renderWindow;
    for (int y = w.y1; y < w.y2; ++y) {
        if ( abort() ) {
            return;
        }
        PIX* d = static_cast<PIX*>( dst->getPixelAddress(w.x1, y) );
        if (!d) {
            continue;
        }
        for (int x = w.x1; x < w.x2; ++x, d += nComponents) {
            const PIX* s = src ? static_cast<const PIX*>( src->getPixelAddress(x, y) ) : NULL;
            if (!s) {
                std::fill(d, d + nComponents, PIX(0));
                continue;
            }
            const float alpha = (nComponents == 4) ? toFloatValue<PIX, maxValue>(s[3]) : 1.f;
            const float rgb[3] = {
                toFloatValue<PIX, maxValue>(s[0]), toFloatValue<PIX, maxValue>(s[1]), toFloatValue<PIX, maxValue>(s[2]),
            };
            float graded[3];
            if ( !gradePixel(rgb, alpha, graded, lut, cdl, exact, mask) ) {
                // not selected, or the identity: unchanged
                std::copy(s, s + nComponents, d);
                continue;
            }
            for (int c = 0; c < 3; ++c) {
                d[c] = fromFloatValue<PIX, maxValue>(graded[c]);
            }
            if (nComponents == 4) {
                // the output alpha is the Source's (MatchGrade-compat.md, section 2.4, for the compat build)
                d[3] = gradedAlphaIsZero(cdl, exact) ? PIX(0) : s[3];
            }
        }
    }
}

template <class PIX, int nComponents, int maxValue>
void
MatchGradePlugin::renderAligned(const RenderArguments &args,
                                Image* dst,
                                const FloatImage& tgt,
                                const Pairing& p)
{
    const OfxRectI& w = args.renderWindow;
    for (int y = w.y1; y < w.y2; ++y) {
        if ( abort() ) {
            return;
        }
        PIX* d = static_cast<PIX*>( dst->getPixelAddress(w.x1, y) );
        if (!d) {
            continue;
        }
        for (int x = w.x1; x < w.x2; ++x, d += nComponents) {
            float v[4];
            Pairing q = p;
            q.align = true; // the Target transformed onto the Source's grid, even at the identity
            if ( tgt.empty() || !targetAt(tgt, q, x, y, v) ) {
                std::fill(d, d + nComponents, PIX(0)); // black, alpha 0
                continue;
            }
            for (int c = 0; c < nComponents; ++c) {
                d[c] = fromFloatValue<PIX, maxValue>(v[c]);
            }
        }
    }
}

template <class PIX, int nComponents, int maxValue>
void
MatchGradePlugin::renderForDepth(const RenderArguments &args,
                                 Image* dst)
{
    const OutputEnum output = static_cast<OutputEnum>( _output->getValueAtTime(args.time) );
    if (output != eOutputMatched) {
        // Source or Target, unchanged (also done by isIdentity)
        Clip* clip = (output == eOutputSource) ? _srcClip : _tgtClip;
        std::unique_ptr<const Image> img( ( clip && clip->isConnected() ) ? clip->fetchImage(args.time) : NULL );
        if ( img && ( (img->getPixelDepth() != dst->getPixelDepth()) || (img->getPixelComponents() != dst->getPixelComponents()) ) ) {
            // the Output has the shown clip's depth and components (getClipPreferences()), but a host
            // may keep others: the image is converted
            renderFrame<PIX, nComponents, maxValue>( args, dst, toFloat( img.get() ) );

            return;
        }
        renderMatched<PIX, nComponents, maxValue>(args, dst, img.get(), NULL, NULL, NULL, eMaskNone);

        return;
    }
    if ( showsAlignedTarget(args.time) ) {
        std::unique_ptr<const Image> t( ( _tgtClip && _tgtClip->isConnected() ) ? _tgtClip->fetchImage(args.time) : NULL );
        const FloatImage tgt = toFloat( t.get() );
        Pairing p = pairing(args.time, args.renderScale);
        if (p.crop) {
            const OfxRectI fs = scaledFormat(args);
            p.cropRect = alignedCrop( p, targetContentBox(tgt, fs), fs );
        }
        renderAligned<PIX, nComponents, maxValue>(args, dst, tgt, p);

        return;
    }
#ifdef MATCHGRADE_NX_COMPAT
    if ( !perFrame() && !isAnalysed() ) {
        // MatchGrade-compat.md, section 2.2: before any analysis the reference renders transparent
        // black, with either Transform, the same defect as the lost alpha of section 2.4; the
        // default build passes the Source through, as a failed analysis does
        renderMatched<PIX, nComponents, maxValue>(args, dst, NULL, NULL, NULL, NULL, eMaskNone);

        return;
    }
#endif
    std::unique_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->fetchImage(args.time) : NULL );
    // the Output has the Source's depth and components (getClipPreferences()), but a host may keep
    // others: the Source is then converted, and the output rendered from float (renderFrame())
    bool convert = false;
    if (src) {
        checkBadRenderScaleOrField(src, args);
        convert = (src->getPixelDepth() != dst->getPixelDepth()) || (src->getPixelComponents() != dst->getPixelComponents());
    }
    const MaskEnum mask = _applyToMask->getValueAtTime(args.time) ? static_cast<MaskEnum>( _mask->getValueAtTime(args.time) ) : eMaskNone;
    std::shared_ptr<const MatchGrade::Analysis> analysis;
    std::shared_ptr<const MatchGrade::Lut> lut;
    std::shared_ptr<const MatchGrade::PitieTransport> transport;
    MatchGrade::CDL cdl;
    bool useCDL = false;
    if ( perFrame() ) {
        lut = perFrameLut( args, src.get() ); // per-frame mode renders the table
    } else {
        std::lock_guard<std::mutex> lock(_analysisMutex);
        analysis = _analysis;
        lut = _lut;
        transport = _transport;
    }
    // before any analysis, the Source with either Transform, as isIdentity says (section 4.4)
    if ( !perFrame() && analysis && !analysis->empty() && (_transform->getValueAtTime(args.time) == eTransformCDL) ) {
        cdl = cdlAt(args.time);
        useCDL = true;
    }
    if (!lut && !useCDL) {
        // nothing to apply: the Source (before any analysis, or a per-frame analysis without a sample)
        if (convert) {
            renderFrame<PIX, nComponents, maxValue>( args, dst, toFloat( src.get() ) );
        } else {
            renderMatched<PIX, nComponents, maxValue>(args, dst, src.get(), NULL, NULL, NULL, eMaskNone);
        }

        return;
    }
    // Match Different Clip (Pitié)'s Apply (section 12.6): Exact applies the stored transport, with
    // Transform set to 3D LUT; an analysis without a transport applies its table
    const bool pitie = kHasPitie && !perFrame() && (_task->getValue() == eTaskPitie);
    const MatchGrade::PitieTransport* exact =
        (pitie && !useCDL && (_pitieApply->getValueAtTime(args.time) == ePitieApplyExact) ) ? transport.get() : NULL;
    if ( src && regrains(args.time) ) {
        const std::shared_ptr<const FloatImage> frame =
            regrainedFrame( args, src.get(), analysis, lut.get(), useCDL ? &cdl : NULL, exact, mask,
                            _pitieSmoothness->getValueAtTime(args.time) );
        if (frame) {
            renderFrame<PIX, nComponents, maxValue>(args, dst, *frame);
        }

        return;
    }
    if (convert) {
        FloatImage frame = toFloat( src.get() );
        if ( !gradeFrame(&frame, args.renderWindow, lut.get(), useCDL ? &cdl : NULL, exact, mask, [this] { return abort(); }) ) {
            return;
        }
        renderFrame<PIX, nComponents, maxValue>(args, dst, frame);

        return;
    }
    renderMatched<PIX, nComponents, maxValue>(args, dst, src.get(), lut.get(), useCDL ? &cdl : NULL, exact, mask);
} // MatchGradePlugin::renderForDepth

bool
MatchGradePlugin::regrains(double time) const
{
    // Smoothness 0 bypasses the whole regraining stage (section 12.7)
    return kHasPitie && !perFrame() && (_task->getValue() == eTaskPitie) && _pitieRegrain->getValueAtTime(time) &&
           (_pitieSmoothness->getValueAtTime(time) > 0.);
}

std::shared_ptr<const FloatImage>
MatchGradePlugin::regrainedFrame(const RenderArguments &args,
                                 const Image* srcImg,
                                 const std::shared_ptr<const MatchGrade::Analysis>& analysis,
                                 const MatchGrade::Lut* lut,
                                 const MatchGrade::CDL* cdl,
                                 const MatchGrade::PitieTransport* exact,
                                 MaskEnum mask,
                                 double smoothness)
{
    const FloatImage src = toFloat(srcImg);
    if ( src.empty() ) {
        return std::make_shared<const FloatImage>(src);
    }
    RegrainKey key;
    key.time = args.time;
    key.scale[0] = args.renderScale.x;
    key.scale[1] = args.renderScale.y;
    key.analysis = analysis;
    key.smoothness = smoothness;
    key.exact = (exact != NULL);
    key.cdl = (cdl != NULL);
    if (cdl) {
        for (int c = 0; c < 3; ++c) {
            key.terms[c] = cdl->slope[c];
            key.terms[3 + c] = cdl->offset[c];
            key.terms[6 + c] = cdl->power[c];
        }
        key.terms[9] = cdl->saturation;
    }
    key.mask = mask;
    key.hash = imageHash(src, 14695981039346656037ull);
    // one computation per frame: the other render threads of the frame wait for it
    std::lock_guard<std::mutex> lock(_regrainMutex);
    if (_regrainValid && (_regrainKey == key) ) {
        return _regrained;
    }

    // the graded frame I_R, rows from the top as regrain.m's images (section 12.7)
    const OfxRectI& b = src.bounds;
    const int w = b.x2 - b.x1;
    const int h = b.y2 - b.y1;
    const std::size_t count = static_cast<std::size_t>(w) * h;
    std::vector<float> i0(3 * count), ir(3 * count);
    std::vector<char> selected(count);
    for (int r = 0; r < h; ++r) {
        if ( abort() ) {
            return std::shared_ptr<const FloatImage>();
        }
        for (int x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(r) * w + x;
            const float* s = src.at(b.x1 + x, b.y2 - 1 - r);
            selected[i] = maskSelects(mask, s[3]);
            const double xin[3] = { s[0], s[1], s[2] };
            double yout[3] = { s[0], s[1], s[2] };
            if (selected[i]) {
                gradeColour(xin, yout, lut, cdl, exact);
            }
            for (int c = 0; c < 3; ++c) {
                i0[3 * i + c] = s[c];
                ir[3 * i + c] = static_cast<float>(yout[c]);
            }
        }
    }
    std::vector<float> j;
    if (MatchGrade::regrainFrame(i0, ir, w, h, smoothness, [this] { return abort(); }, &j) != MatchGrade::PitieStatus::eOK) {
        return std::shared_ptr<const FloatImage>();
    }
    // the pixels that the mask leaves out pass unchanged (section 4.3); the alpha is the Source's
    auto out = std::make_shared<FloatImage>(src);
    for (int r = 0; r < h; ++r) {
        for (int x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(r) * w + x;
            if (selected[i]) {
                float* d = out->at(b.x1 + x, b.y2 - 1 - r);
                d[0] = j[3 * i];
                d[1] = j[3 * i + 1];
                d[2] = j[3 * i + 2];
            }
        }
    }
    _regrainKey = key;
    _regrained = out;
    _regrainValid = true;

    return out;
} // MatchGradePlugin::regrainedFrame

template <class PIX, int nComponents, int maxValue>
void
MatchGradePlugin::renderFrame(const RenderArguments &args,
                              Image* dst,
                              const FloatImage& frame)
{
    const OfxRectI& w = args.renderWindow;
    const OfxRectI& b = frame.bounds;
    for (int y = w.y1; y < w.y2; ++y) {
        PIX* d = static_cast<PIX*>( dst->getPixelAddress(w.x1, y) );
        if (!d) {
            continue;
        }
        for (int x = w.x1; x < w.x2; ++x, d += nComponents) {
            if ( frame.empty() || (x < b.x1) || (x >= b.x2) || (y < b.y1) || (y >= b.y2) ) {
                std::fill(d, d + nComponents, PIX(0));
                continue;
            }
            const float* v = frame.at(x, y);
            for (int c = 0; c < nComponents; ++c) {
                d[c] = fromFloatValue<PIX, maxValue>(v[c]);
            }
        }
    }
}

void
MatchGradePlugin::render(const RenderArguments &args)
{
    std::unique_ptr<Image> dst( _dstClip->fetchImage(args.time) );
    if ( !dst ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    const BitDepthEnum depth = dst->getPixelDepth();
    const PixelComponentEnum components = dst->getPixelComponents();
    if (components == ePixelComponentRGBA) {
        switch (depth) {
        case eBitDepthUByte:
            renderForDepth<unsigned char, 4, 255>( args, dst.get() );
            break;
        case eBitDepthUShort:
            renderForDepth<unsigned short, 4, 65535>( args, dst.get() );
            break;
        case eBitDepthFloat:
            renderForDepth<float, 4, 1>( args, dst.get() );
            break;
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    } else if (components == ePixelComponentRGB) {
        switch (depth) {
        case eBitDepthUByte:
            renderForDepth<unsigned char, 3, 255>( args, dst.get() );
            break;
        case eBitDepthUShort:
            renderForDepth<unsigned short, 3, 65535>( args, dst.get() );
            break;
        case eBitDepthFloat:
            renderForDepth<float, 3, 1>( args, dst.get() );
            break;
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    } else {
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
} // MatchGradePlugin::render


mDeclarePluginFactory(MatchGradePluginFactory, {ofxsThreadSuiteCheck();}, {});

void
MatchGradePluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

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
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

template <class D>
D*
place(D* param,
      PageParamDescriptor* page,
      const char* label,
      const char* hint)
{
    param->setLabel(label);
    param->setHint(hint);
    if (page) {
        page->addChild(*param);
    }

    return param;
}

ChoiceParamDescriptor*
defineChoice(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint)
{
    ChoiceParamDescriptor* param = place(desc.defineChoiceParam(name), page, label, hint);
    param->setAnimates(false);

    return param;
}

BooleanParamDescriptor*
defineBoolean(ImageEffectDescriptor &desc,
              PageParamDescriptor* page,
              const char* name,
              const char* label,
              const char* hint,
              bool def)
{
    BooleanParamDescriptor* param = place(desc.defineBooleanParam(name), page, label, hint);
    param->setDefault(def);
    param->setAnimates(false);

    return param;
}

PushButtonParamDescriptor*
defineButton(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint)
{
    return place(desc.definePushButtonParam(name), page, label, hint);
}

IntParamDescriptor*
defineInt(ImageEffectDescriptor &desc,
          PageParamDescriptor* page,
          const char* name,
          const char* label,
          const char* hint,
          int def,
          int min,
          int max,
          int displayMin,
          int displayMax)
{
    IntParamDescriptor* param = place(desc.defineIntParam(name), page, label, hint);
    param->setDefault(def);
    param->setRange(min, max);
    param->setDisplayRange(displayMin, displayMax);
    param->setAnimates(false);

    return param;
}

DoubleParamDescriptor*
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint,
             double def,
             double min,
             double max,
             double displayMin,
             double displayMax)
{
    DoubleParamDescriptor* param = place(desc.defineDoubleParam(name), page, label, hint);
    param->setDefault(def);
    param->setRange(min, max);
    param->setDisplayRange(displayMin, displayMax);

    return param;
}

RGBParamDescriptor*
defineRGB(ImageEffectDescriptor &desc,
          PageParamDescriptor* page,
          const char* name,
          const char* label,
          const char* hint,
          double def,
          double displayMin,
          double displayMax)
{
    RGBParamDescriptor* param = place(desc.defineRGBParam(name), page, label, hint);
    param->setDefault(def, def, def);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(displayMin, displayMin, displayMin, displayMax, displayMax, displayMax);

    return param;
}

StringParamDescriptor*
defineString(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint,
             StringTypeEnum type)
{
    StringParamDescriptor* param = place(desc.defineStringParam(name), page, label, hint);
    param->setStringType(type);
    param->setAnimates(false);

    return param;
}

void
MatchGradePluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                           ContextEnum /*context*/)
{
    {
        ClipDescriptor* clip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
        clip->setHint(kClipSourceHint);
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->addSupportedComponent(ePixelComponentRGB);
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(false);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kClipTarget);
        clip->setHint(kClipTargetHint);
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->addSupportedComponent(ePixelComponentRGB);
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(true);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kOfxImageEffectOutputClipName);
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->addSupportedComponent(ePixelComponentRGB);
        clip->setSupportsTiles(kSupportsTiles);
    }

    PageParamDescriptor* page = desc.definePageParam("Controls");

    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamTask, kParamTaskLabel, kParamTaskHint);
        assert(param->getNOptions() == eTaskGraded);
        param->appendOption(kParamTaskOptionGraded);
        assert(param->getNOptions() == eTaskDifferent);
        param->appendOption(kParamTaskOptionDifferent);
        if (kHasPitie) {
            assert(param->getNOptions() == eTaskPitie);
            param->appendOption(kParamTaskOptionPitie);
        }
        param->setDefault(eTaskGraded);
    }
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamAnalysisType, kParamAnalysisTypeLabel, kParamAnalysisTypeHint);
        assert(param->getNOptions() == eAnalysisTypeRef);
        param->appendOption(kParamAnalysisTypeOptionRef);
        assert(param->getNOptions() == eAnalysisTypePerFrame);
        param->appendOption(kParamAnalysisTypeOptionPerFrame);
        param->setDefault(eAnalysisTypeRef);
    }
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamMask, kParamMaskLabel, kParamMaskHint);
        assert(param->getNOptions() == eMaskNone);
        param->appendOption(kParamMaskOptionNone);
        assert(param->getNOptions() == eMaskAlpha);
        param->appendOption(kParamMaskOptionAlpha);
        assert(param->getNOptions() == eMaskInverted);
        param->appendOption(kParamMaskOptionInverted);
        param->setDefault(eMaskNone);
    }
    defineBoolean(desc, page, kParamApplyToMask, kParamApplyToMaskLabel, kParamApplyToMaskHint, true);
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamOutput, kParamOutputLabel, kParamOutputHint);
        assert(param->getNOptions() == eOutputMatched);
        param->appendOption(kParamOutputOptionMatched);
        assert(param->getNOptions() == eOutputSource);
        param->appendOption(kParamOutputOptionSource);
        assert(param->getNOptions() == eOutputTarget);
        param->appendOption(kParamOutputOptionTarget);
        param->setDefault(eOutputMatched);
        // the Output takes the components, depth and pixel aspect ratio of the clip it shows
        desc.addClipPreferencesSlaveParam(*param);
    }
    defineButton(desc, page, kParamAlign, kParamAlignLabel, kParamAlignHint);
    {
        Double2DParamDescriptor* param = place(desc.defineDouble2DParam(kParamAlignScale), page, kParamAlignScaleLabel, kParamAlignScaleHint);
        param->setDoubleType(eDoubleTypeScale);
        param->setDefault(1., 1.);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0.1, 0.1, 10., 10.);
        param->setAnimates(false);
    }
    {
        Double2DParamDescriptor* param = place(desc.defineDouble2DParam(kParamAlignTranslation), page, kParamAlignTranslationLabel, kParamAlignTranslationHint);
        param->setDoubleType(eDoubleTypeXY); // canonical, an offset
        param->setDefaultCoordinateSystem(eCoordinatesCanonical);
        param->setDefault(0., 0.);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(-1000., -1000., 1000., 1000.);
        param->setAnimates(false);
    }
    defineBoolean(desc, page, kParamAutoCrop, kParamAutoCropLabel, kParamAutoCropHint, false)->setEvaluateOnChange(false);
    defineBoolean(desc, page, kParamShowAligned, kParamShowAlignedLabel, kParamShowAlignedHint, false);
    defineString(desc, page, kParamSourceRefFrames, kParamSourceRefFramesLabel, kParamSourceRefFramesHint, eStringTypeSingleLine)->setEvaluateOnChange(false);
    {
        PushButtonParamDescriptor* param = defineButton(desc, page, kParamAddSourceRefFrame, kParamAddSourceRefFrameLabel, kParamAddSourceRefFrameHint);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    defineButton(desc, page, kParamDeleteSourceRefFrame, kParamDeleteSourceRefFrameLabel, kParamDeleteSourceRefFrameHint);
    defineString(desc, page, kParamTargetRefFrames, kParamTargetRefFramesLabel, kParamTargetRefFramesHint, eStringTypeSingleLine)->setEvaluateOnChange(false);
    {
        PushButtonParamDescriptor* param = defineButton(desc, page, kParamAddTargetRefFrame, kParamAddTargetRefFrameLabel, kParamAddTargetRefFrameHint);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    defineButton(desc, page, kParamDeleteTargetRefFrame, kParamDeleteTargetRefFrameLabel, kParamDeleteTargetRefFrameHint);
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamTransform, kParamTransformLabel, kParamTransformHint);
        assert(param->getNOptions() == eTransformLUT);
        param->appendOption(kParamTransformOptionLUT);
        assert(param->getNOptions() == eTransformCDL);
        param->appendOption(kParamTransformOptionCDL);
        param->setDefault(eTransformLUT);
    }
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamPreLut, kParamPreLutLabel, kParamPreLutHint);
        assert(param->getNOptions() == ePreLutAuto);
        param->appendOption(kParamPreLutOptionAuto);
        assert(param->getNOptions() == ePreLutLinear);
        param->appendOption(kParamPreLutOptionLinear);
        assert(param->getNOptions() == ePreLutLog);
        param->appendOption(kParamPreLutOptionLog);
        param->setDefault(ePreLutAuto);
    }
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamPreLutUsed, kParamPreLutUsedLabel, kParamPreLutUsedHint);
        assert(param->getNOptions() == ePreLutUsedLinear);
        param->appendOption(kParamPreLutUsedOptionLinear);
        assert(param->getNOptions() == ePreLutUsedLog);
        param->appendOption(kParamPreLutUsedOptionLog);
        param->setDefault(ePreLutUsedLinear);
        param->setEnabled(false); // read-only: set by the analysis
        param->setEvaluateOnChange(false);
    }
    defineInt(desc, page, kParamLutRes, kParamLutResLabel, kParamLutResHint, 32, MatchGrade::kLutResMin, MatchGrade::kLutResMax, 8, 64);
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamColorspace, kParamColorspaceLabel, kParamColorspaceHint);
        assert(param->getNOptions() == eColorspaceRGB);
        param->appendOption(kParamColorspaceOptionRGB);
        assert(param->getNOptions() == eColorspaceYUV);
        param->appendOption(kParamColorspaceOptionYUV);
        assert(param->getNOptions() == eColorspaceLAB);
        param->appendOption(kParamColorspaceOptionLAB);
        param->setDefault(eColorspaceRGB);
        param->setEvaluateOnChange(false);
    }
    defineInt(desc, page, kParamIterations, kParamIterationsLabel, kParamIterationsHint, 6, 0, 100, 0, 20)->setEvaluateOnChange(false);
    defineInt(desc, page, kParamPitieIterations, kParamPitieIterationsLabel, kParamPitieIterationsHint, 10, 0, 50, 0, 30)->setEvaluateOnChange(false);
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamPitieRotations, kParamPitieRotationsLabel, kParamPitieRotationsHint);
        assert(param->getNOptions() == ePitieRotationsOptimised);
        param->appendOption(kParamPitieRotationsOptionOptimised);
        assert(param->getNOptions() == ePitieRotationsRandom);
        param->appendOption(kParamPitieRotationsOptionRandom);
        param->setDefault(ePitieRotationsOptimised);
        param->setEvaluateOnChange(false);
    }
    defineInt(desc, page, kParamPitieSeed, kParamPitieSeedLabel, kParamPitieSeedHint, 0, 0, 2147483647, 0, 2147483647)->setEvaluateOnChange(false);
    {
        DoubleParamDescriptor* param = defineDouble(desc, page, kParamPitieRelaxation, kParamPitieRelaxationLabel, kParamPitieRelaxationHint, 1., 0., 1., 0., 1.);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
    }
    defineInt(desc, page, kParamPitieBins, kParamPitieBinsLabel, kParamPitieBinsHint, 300, 16, 4096, 64, 1024)->setEvaluateOnChange(false);
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamPitieWorkingSpace, kParamPitieWorkingSpaceLabel, kParamPitieWorkingSpaceHint);
        assert(param->getNOptions() == ePitieWorkingSpaceACEScct);
        param->appendOption(kParamPitieWorkingSpaceOptionACEScct);
        assert(param->getNOptions() == ePitieWorkingSpaceLinear);
        param->appendOption(kParamPitieWorkingSpaceOptionLinear);
        param->setDefault(ePitieWorkingSpaceACEScct);
        param->setEvaluateOnChange(false);
    }
    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, kParamPitieApply, kParamPitieApplyLabel, kParamPitieApplyHint);
        assert(param->getNOptions() == ePitieApplyLUT);
        param->appendOption(kParamPitieApplyOptionLUT);
        assert(param->getNOptions() == ePitieApplyExact);
        param->appendOption(kParamPitieApplyOptionExact);
        param->setDefault(ePitieApplyLUT);
    }
    defineBoolean(desc, page, kParamPitieRegrain, kParamPitieRegrainLabel, kParamPitieRegrainHint, false);
    defineDouble(desc, page, kParamPitieSmoothness, kParamPitieSmoothnessLabel, kParamPitieSmoothnessHint, 1., 0., 100., 0., 5.)->setAnimates(false);
    defineButton(desc, page, kParamAnalyze, kParamAnalyzeLabel, kParamAnalyzeHint);
    {
        defineRGB(desc, page, kParamSlope, kParamSlopeLabel, kParamSlopeHint, 1., 0., 1.)->setLayoutHint(eLayoutHintNoNewLine, 1);
        defineBoolean(desc, page, kParamLockSlope, kParamLockSlopeLabel, kParamLockSlopeHint, false)->setEvaluateOnChange(false);
        defineRGB(desc, page, kParamOffset, kParamOffsetLabel, kParamOffsetHint, kOffsetDefault, 0., 1.)->setLayoutHint(eLayoutHintNoNewLine, 1);
        defineBoolean(desc, page, kParamLockOffset, kParamLockOffsetLabel, kParamLockOffsetHint, false)->setEvaluateOnChange(false);
        defineRGB(desc, page, kParamPower, kParamPowerLabel, kParamPowerHint, kPowerDefault, 0., 1.)->setLayoutHint(eLayoutHintNoNewLine, 1);
        defineBoolean(desc, page, kParamLockPower, kParamLockPowerLabel, kParamLockPowerHint, false)->setEvaluateOnChange(false);
        defineDouble(desc, page, kParamSaturation, kParamSaturationLabel, kParamSaturationHint, 1., -DBL_MAX, DBL_MAX, 0., 1.)->setLayoutHint(eLayoutHintNoNewLine, 1);
        defineBoolean(desc, page, kParamLockSaturation, kParamLockSaturationLabel, kParamLockSaturationHint, false)->setEvaluateOnChange(false);
    }
    {
        RGBParamDescriptor* param = defineRGB(desc, page, kParamCDLError, kParamCDLErrorLabel, kParamCDLErrorHint, 0., 0., 1.);
        param->setEnabled(false); // read-only: set by the fit
        param->setEvaluateOnChange(false);
        param->setAnimates(false);
    }
    defineButton(desc, page, kParamCalculateCDL, kParamCalculateCDLLabel, kParamCalculateCDLHint);
    {
        StringParamDescriptor* param = defineString(desc, page, kParamOutFile, kParamOutFileLabel, kParamOutFileHint, eStringTypeFilePath);
        param->setFilePathExists(false);
        param->setEvaluateOnChange(false);
    }
    defineButton(desc, page, kParamWriteLut, kParamWriteLutLabel, kParamWriteLutHint);
    {
        StringParamDescriptor* param = defineString(desc, page, kParamImportFile, kParamImportFileLabel, kParamImportFileHint, eStringTypeFilePath);
        param->setFilePathExists(true);
        param->setEvaluateOnChange(false);
    }
    defineButton(desc, page, kParamImportLut, kParamImportLutLabel, kParamImportLutHint);
    {
        StringParamDescriptor* param = defineString(desc, page, kParamStatus, kParamStatusLabel, kParamStatusHint, eStringTypeLabel);
        param->setDefault(kStatusNeedSourceFrame);
        param->setEvaluateOnChange(false);
    }
    // The stored analysis: last, hidden.
    if ( BytesParamDescriptor* bytes = desc.defineBytesParam(kParamAnalysis) ) {
        place(bytes, page, kParamAnalysisLabel, kParamAnalysisHint);
        bytes->setIsSecret(true);
        bytes->setAnimates(false);
    } else {
        StringParamDescriptor* param = defineString(desc, page, kParamAnalysis, kParamAnalysisLabel, kParamAnalysisHint, eStringTypeSingleLine);
        param->setIsSecret(true);
    }
} // MatchGradePluginFactory::describeInContext

ImageEffect*
MatchGradePluginFactory::createInstance(OfxImageEffectHandle handle,
                                        ContextEnum /*context*/)
{
    return new MatchGradePlugin(handle);
}

static MatchGradePluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
