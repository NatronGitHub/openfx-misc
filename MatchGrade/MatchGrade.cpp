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
#include <cstdlib>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

#include "MatchGradeAnalysis.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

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
    "Match Different Clip (Pitié): the same goal, with the iterative distribution transfer of " \
    "Pitié, Kokaram and Dahyot (2007) along rotated axes, optionally followed by their " \
    "regraining, which keeps the Source's gradients.\n" \
    "\n" \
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
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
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
#define kParamMaskOptionInverted "Inverted Alpha", "Pixels whose alpha is below 1 are selected.", "invertedalpha"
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
#define kParamAlignScaleHint "The scale of the alignment, per axis: a Source pixel at (x, y) is paired with the Target pixel at (x sx + tx, y sy + ty)."

#define kParamAlignTranslation "alignTranslation"
#define kParamAlignTranslationLabel "Translation"
#define kParamAlignTranslationHint "The translation of the alignment, in Source pixels."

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
#define kParamPreLutHint "The 1D shaper of the table: its nodes are at equal steps in linear values, or in Cineon code values. Auto Detect chooses from the range of the Source."
#define kParamPreLutOptionAuto "Auto Detect", "Logarithmic when the Source holds values above 1, Linear otherwise.", "autodetect"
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
#define kParamPitieRotationsOptionRandom "Random", "Six random axes per iteration, from the Seed.", "random"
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

    // The panel states (MatchGrade.md, section 1.1): what is shown and what can be used.
    void updatePanel();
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
    // script has the panel of a node made from the menu (MatchGrade.md, section 1.1).
    updatePanel();
}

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
    const MatchGrade::ParseStatus s = MatchGrade::parse(block.data(), block.size(), a.get());
    if ( (s == MatchGrade::ParseStatus::eOK) || (s == MatchGrade::ParseStatus::eEmpty) ) {
        clearPersistentMessage();
    } else {
        // the node renders as if it had never been analysed (MatchGrade.md, sections 3 and 4.4)
        *a = MatchGrade::Analysis();
        setPersistentMessage( Message::eMessageWarning, "", MatchGrade::parseStatusMessage(s) );
    }
    std::lock_guard<std::mutex> lock(_analysisMutex);
    _analysis = std::move(a);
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
MatchGradePlugin::updatePanel()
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
        p->setIsSecret(task != eTaskPitie);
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
} // MatchGradePlugin::updatePanel

void
MatchGradePlugin::changedParam(const InstanceChangedArgs &args,
                               const std::string &paramName)
{
    if (args.reason == eChangeTime) {
        return;
    }
    if (paramName == kParamAnalysis) {
        loadAnalysis();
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
    if ( !perFrame() && !isAnalysed() ) {
        // before any analysis, the Matched output is the Source (MatchGrade.md, section 4.4)
        identityClip = _srcClip;

        return true;
    }

    return false;
}

void
MatchGradePlugin::render(const RenderArguments &args)
{
    // The application of the analysis (MatchGrade.md, section 4) is not written yet: the render
    // passes the Source through, as before any analysis.
    std::unique_ptr<Image> dst( _dstClip->fetchImage(args.time) );
    if ( !dst ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    const BitDepthEnum dstBitDepth = dst->getPixelDepth();
    const PixelComponentEnum dstComponents = dst->getPixelComponents();
    if ( (dstBitDepth != eBitDepthFloat) || ( (dstComponents != ePixelComponentRGB) && (dstComponents != ePixelComponentRGBA) ) ) {
        throwSuiteStatusException(kOfxStatErrFormat);
    }
    std::unique_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->fetchImage(args.time) : NULL );
    if (src) {
        checkBadRenderScaleOrField(src, args);
    }
    if ( src && ( (src->getPixelDepth() != dstBitDepth) || (src->getPixelComponents() != dstComponents) ) ) {
        throwSuiteStatusException(kOfxStatErrImageFormat);
    }
    const int nComponents = (dstComponents == ePixelComponentRGBA) ? 4 : 3;
    const OfxRectI& w = args.renderWindow;
    for (int y = w.y1; y < w.y2; ++y) {
        if ( abort() ) {
            return;
        }
        float* d = static_cast<float*>( dst->getPixelAddress(w.x1, y) );
        if (!d) {
            continue;
        }
        for (int x = w.x1; x < w.x2; ++x, d += nComponents) {
            const float* s = src ? static_cast<const float*>( src->getPixelAddress(x, y) ) : NULL;
            for (int c = 0; c < nComponents; ++c) {
                d[c] = s ? s[c] : 0.f;
            }
        }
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
        assert(param->getNOptions() == eTaskPitie);
        param->appendOption(kParamTaskOptionPitie);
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
        param->setDoubleType(eDoubleTypePlain);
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
        defineRGB(desc, page, kParamSlope, kParamSlopeLabel, kParamSlopeHint, 1., 0., 4.)->setLayoutHint(eLayoutHintNoNewLine, 1);
        defineBoolean(desc, page, kParamLockSlope, kParamLockSlopeLabel, kParamLockSlopeHint, false)->setEvaluateOnChange(false);
        defineRGB(desc, page, kParamOffset, kParamOffsetLabel, kParamOffsetHint, 0., -1., 1.)->setLayoutHint(eLayoutHintNoNewLine, 1);
        defineBoolean(desc, page, kParamLockOffset, kParamLockOffsetLabel, kParamLockOffsetHint, false)->setEvaluateOnChange(false);
        defineRGB(desc, page, kParamPower, kParamPowerLabel, kParamPowerHint, 1., 0., 4.)->setLayoutHint(eLayoutHintNoNewLine, 1);
        defineBoolean(desc, page, kParamLockPower, kParamLockPowerLabel, kParamLockPowerHint, false)->setEvaluateOnChange(false);
        defineDouble(desc, page, kParamSaturation, kParamSaturationLabel, kParamSaturationHint, 1., -DBL_MAX, DBL_MAX, 0., 4.)->setLayoutHint(eLayoutHintNoNewLine, 1);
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
