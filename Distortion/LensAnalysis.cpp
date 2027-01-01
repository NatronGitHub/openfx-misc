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
 * LensDistortion's analysis, see LensAnalysis.h.
 */

#ifdef __APPLE__
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION // Yes, we are still doing OpenGL 2.1
#endif
#endif

#include "LensAnalysis.h"

#include "EdgeDetector.h"
#include "LensChart.h"
#include "LensFindLines.h"
#include "LensSource.h"

#include <algorithm>
#include <cassert>
#include <cfloat> // DBL_MAX
#include <chrono>
#include <climits> // INT_MAX
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

#include "ofxKeySyms.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

#include "ofxsAnalysisScope.h"
#include "ofxsCoords.h"
#include "ofxsGenerator.h"
#include "ofxsMacros.h"
#include "ofxsOverlayDraw.h"
#include "ofxsParamHelpers.h"

using namespace OFX;
using EditBlock = OFX::ParamSet::EditBlock;
using LensLines::Line;
using LensLines::Lines;
using LensLines::ParseStatus;
using LensLinesOverlay::Hit;
using LensLinesOverlay::Selection;
using LensLinesOverlay::ShownLine;
using LensLinesOverlay::View;

#define kPageAnalysis "Analysis"

#define kParamAnalysisTool "analysisTool"
#define kParamAnalysisToolLabel "Tool", "What a click in the viewer does to the lines of the analysis. Draw lines over things that are straight in the scene, then press Solve."
#define kParamAnalysisToolOptionSelect "Select", "Click a point, or a line between its points, to select it, with Shift to add it to the selection or take it out. Drag to move the selection, or drag a rectangle to select the points inside it. Delete or Backspace deletes the selected points.", "select"
#define kParamAnalysisToolOptionAddLine "Add Line", "Click points along something straight, three or more from one end to the other. Enter or Escape ends the line, Backspace removes its last point. A click on the end of another line starts the new line at that same place.", "addLine"
#define kParamAnalysisToolOptionAddPoint "Add Point", "Click a line between two points to insert a point there, and drag to move it.", "addPoint"
#define kParamAnalysisToolOptionRemovePoint "Remove Point", "Click a point to delete it. A line left with one point is deleted.", "removePoint"

#define kParamAnalysisShow "analysisShow"
#define kParamAnalysisShowLabel "Show Lines", "Show the lines of the current frame in the viewer: white before Solve, then green if their error is within Threshold, and red above it. When off, the tools do nothing."

#define kParamAnalysisClearFrame "analysisClearFrame"
#define kParamAnalysisClearFrameLabel "Clear Frame", "Delete the lines of the current frame."

#define kParamAnalysisClearAll "analysisClearAll"
#define kParamAnalysisClearAllLabel "Clear All", "Delete the lines of all the frames."

#define kParamAnalysisChart "analysisChart"
#define kParamAnalysisChartLabel "Chart", "The chart that Detect looks for, filmed with the lens. It must be flat. Let it fill the image up to its edges, where the distortion is the largest. It may be tilted, or partly hidden."
#define kParamAnalysisChartOptionCheckerboard "Checkerboard", "Squares, dark and light in turn.", "checkerboard"
#define kParamAnalysisChartOptionDots "Dots", "Dots in rows and columns, dark on light or light on dark.", "dots"
#define kParamAnalysisChartOptionLines "Lines", "A grid of thin lines, dark on light or light on dark.", "lines"

#define kParamAnalysisSpacing "analysisSpacing"
#define kParamAnalysisSpacingLabel "Spacing", "The smallest distance between two neighboring points of the chart, in pixels of the source: a value helps Detect when it finds nothing, or only a part of the chart. 0 tries all the sizes."
#define kParamAnalysisSpacingDefault 0.
#define kParamAnalysisSpacingSliderMax 200.

#define kParamAnalysisSensitivity "analysisSensitivity"
#define kParamAnalysisSensitivityLabel "Sensitivity", "How faint the points of the chart may be for Detect, and the edges for Find Lines and Snap to Edge: higher finds more of them in a dark or a soft image, and lower is faster where there is a lot of detail."
#define kParamAnalysisSensitivityDefault 0.5

#define kParamAnalysisFrames "analysisFrames"
#define kParamAnalysisFramesLabel "Frames", "The frames that Detect and Find Lines read. Several ones help when the camera or the chart moves, so that the lines cover more of the image: all of them are solved together, as the distortion of one lens. They must have the same focal length."
#define kParamAnalysisFramesOptionCurrent "Current Frame", "The frame of the viewer.", "current"
#define kParamAnalysisFramesOptionStep "Every N Frames", "The current frame, then one frame every N up to the end of the source.", "step"

#define kParamAnalysisFrameStep "analysisFrameStep"
#define kParamAnalysisFrameStepLabel "N", "With Every N Frames, the number of frames from one that is read to the next."
#define kParamAnalysisFrameStepDefault 5
#define kParamAnalysisFrameStepSliderMax 50

#define kParamAnalysisDetect "analysisDetect"
#define kParamAnalysisDetectLabel "Detect", "Find the chart in the source, and make lines of its rows, its columns and its diagonals. They replace the lines that Detect or Find Lines made on the same frames, even those that were edited since; the lines drawn by hand are kept. Then press Solve."

#define kParamAnalysisFindLines "analysisFindLines"
#define kParamAnalysisFindLinesLabel "Find Lines", "Find the long straight edges of an ordinary shot, such as those of buildings or of a room, and solve. It makes lines of the longest ones, which replace those that Detect or Find Lines made on the same frames, even those that were edited since, and solves them with all the other lines. Look at the result: a long edge that is curved in the scene bends it. Press Reject with a low Threshold, or delete its line, then press Solve."

#define kParamAnalysisSnap "analysisSnap"
#define kParamAnalysisSnapLabel "Snap to Edge", "Move the points of the lines drawn by hand to the nearest edge of the image, across their line, by 5 pixels of the source at most. It moves those of the lines with a selected point, or of all the lines of the current frame if nothing is selected. All the points of a line go to the same side of something thin. An edge must have its bright side on the same side all along: the points on its other parts stay. A point without a clear edge stays too, and so does a line of four points or more that its edges would make less smooth. Then press Solve. Use it on lines along an edge, such as the side of a wall, not on those that join separate things, such as the corners of windows."

#define kParamAnalysisSolveCenter "analysisSolveCenter"
#define kParamAnalysisSolveCenterLabel "Solve Center", "Solve finds the center of the distortion too: Center, the lens center offset of the 3DE models, or d and e of PanoTools. When off, it keeps its value: use it when the lines cover a small part of the image. The Radial Standard model has U and V instead, which are always solved."

#define kParamAnalysisSolve "analysisSolve"
#define kParamAnalysisSolveLabel "Solve", "Find the coefficients that make all the lines of all the frames straight, and set them without animation. The search starts from the current ones and from the defaults, and keeps the best result. It needs at least two lines of three points or more, and as many points beyond two per line as there are coefficients; lines of two points are ignored. With an anamorphic lens, 3DE Classic and the 3DE4 anamorphic models, draw at least two oblique lines too: horizontal and vertical ones alone don't determine all the coefficients. Result tells which values are uncertain. Squeeze, Twist, Lens Rotation and the camera of the 3DE models (field of view, focal length, filmback, pixel aspect) change how lines bend but are not solved: set them before Solve, from what is known of the lens. What keeps straight lines straight, such as Scale, is not solved either."

#define kParamAnalysisReject "analysisReject"
#define kParamAnalysisRejectLabel "Reject", "Delete the lines whose error is above Threshold, on all the frames. Then press Solve again."

#define kParamAnalysisThreshold "analysisThreshold"
#define kParamAnalysisThresholdLabel "Threshold", "The largest error of a good line: the RMS distance of its points to a straight line, in pixels of the source."
#define kParamAnalysisThresholdDefault 10.
#define kParamAnalysisThresholdSliderMax 20.

#define kParamAnalysisReset "analysisReset"
#define kParamAnalysisResetLabel "Reset", "Set the coefficients that Solve finds back to their defaults, and clear the error. The lines are kept."

#define kParamAnalysisError "analysisError"
#define kParamAnalysisErrorLabel "Solve Error", "The RMS distance of the points to their straight lines after the last Solve or Find Lines, in pixels of the source. If Solve finds no valid correction, it is that of the current coefficients, without the lines that they fold."

#define kParamAnalysisResult "analysisResult"
#define kParamAnalysisResultLabel "Result", "What the last of Solve, Detect, Find Lines and Snap to Edge did, with the Model and the Lens that were chosen then. After a change of these, the lines take the colours of the new ones: press Solve again. Other values than an uncertain one make the lines as straight: to find it, draw lines where there are none."

#define kParamAnalysisLines "analysisLines"
#define kParamAnalysisLinesLabel "Lines", "The lines of the analysis."

#define kResultLinesChanged "Lines changed since the last solve."
// the start of Result after the buttons that change the lines and don't solve
#define kResultDetected "Detected "
#define kResultMoved "Moved "

// the frames that Detect and Find Lines read
enum FramesEnum
{
    eFramesCurrent = 0,
    eFramesStep,
};

// Below this part of the image, the correction may be far off where there are no lines (LensAnalysis.md, section 4.3)
constexpr double kMinCoverage = 0.25;

// Find Lines keeps at most this many points of edges for all the frames, 64 MB. A busy 4K image has ten times less
constexpr std::size_t kMaxEdgePoints = 4000000;

// the sizes of the overlay, in screen pixels: the points, the one under the pen, the area around a point that takes the
// pen (GridWarp's), the lines, and those that don't count or aren't there yet
constexpr double kOverlayPointSize = 5.;
constexpr double kOverlayHoverPointSize = 9.;
constexpr double kOverlayTolerance = 6.;
constexpr double kOverlayLineWidth = 1.5;
constexpr double kOverlayThinLineWidth = 0.75;
constexpr OfxRGBColourD kColourUnsolved = {1., 1., 1.};
constexpr OfxRGBColourD kColourGood = {0.2, 1., 0.2};
constexpr OfxRGBColourD kColourBad = {1., 0.2, 0.2};
constexpr OfxRGBColourD kColourSelected = {1., 1., 0.};
constexpr OfxRGBColourD kColourMarquee = {0.8, 0.8, 0.8};

// "3 lines", "1 line"
static std::string
counted(int n,
        const std::string& what)
{
    return std::to_string(n) + ' ' + what + ( (n == 1) ? "" : "s" );
}

// v with at most decimals decimals, in the C locale
static std::string
rounded(double v,
        int decimals)
{
    std::ostringstream os;

    os.imbue( std::locale::classic() );
    os << std::fixed << std::setprecision(decimals) << v;

    return os.str();
}

////////////////////////////////////////////////////////////////////////////////
// the parameters and the buttons

LensAnalysis::LensAnalysis(ImageEffect& effect,
                           LensAnalysisEffect& plugin)
    : _effect(effect)
    , _plugin(plugin)
    , _tool( effect.fetchChoiceParam(kParamAnalysisTool) )
    , _show( effect.fetchBooleanParam(kParamAnalysisShow) )
    , _clearFrame( effect.fetchPushButtonParam(kParamAnalysisClearFrame) )
    , _clearAll( effect.fetchPushButtonParam(kParamAnalysisClearAll) )
    , _chart( effect.fetchChoiceParam(kParamAnalysisChart) )
    , _spacing( effect.fetchDoubleParam(kParamAnalysisSpacing) )
    , _sensitivity( effect.fetchDoubleParam(kParamAnalysisSensitivity) )
    , _frames( effect.fetchChoiceParam(kParamAnalysisFrames) )
    , _frameStep( effect.fetchIntParam(kParamAnalysisFrameStep) )
    , _detect( effect.fetchPushButtonParam(kParamAnalysisDetect) )
    , _findLines( effect.fetchPushButtonParam(kParamAnalysisFindLines) )
    , _snap( effect.fetchPushButtonParam(kParamAnalysisSnap) )
    , _solveCenter( effect.fetchBooleanParam(kParamAnalysisSolveCenter) )
    , _solve( effect.fetchPushButtonParam(kParamAnalysisSolve) )
    , _reject( effect.fetchPushButtonParam(kParamAnalysisReject) )
    , _threshold( effect.fetchDoubleParam(kParamAnalysisThreshold) )
    , _reset( effect.fetchPushButtonParam(kParamAnalysisReset) )
    , _error( effect.fetchDoubleParam(kParamAnalysisError) )
    , _result( effect.fetchStringParam(kParamAnalysisResult) )
    , _linesText( effect.fetchStringParam(kParamAnalysisLines) )
{
#ifdef OFX_EXTENSIONS_NATRON
    if ( effect.paramExists(kNatronOfxParamSelectionRectangleState) ) {
        _selectionRectangleState = effect.fetchIntParam(kNatronOfxParamSelectionRectangleState);
    }
#endif
}

LensAnalysis::ToolEnum
LensAnalysis::getTool() const
{
    return ofxsChoiceToEnum(_tool->getValue(), eToolRemovePoint).value_or(eToolSelect);
}

bool
LensAnalysis::isSolved() const
{
    const std::string result = _result->getValue();
    const bool isOfLines = (result.rfind(kResultDetected, 0) == 0) || (result.rfind(kResultMoved, 0) == 0);

    return !result.empty() && ( !isOfLines || (result.find(kResultLinesChanged) != std::string::npos) );
}

// Reads the lines again if their text has changed: by setLines(), by the host's undo, by a script. The selection and the
// line being drawn are kept if they still fit, e.g. after the undo of a click of Add Line.
void
LensAnalysis::readLines()
{
    const std::string text = _linesText->getValue();

    if (text == _text) {
        return;
    }
    const std::size_t count = _lines.size();
    _text = text;
    _status = LensLines::parse(text, &_lines);
    if ( !LensLinesOverlay::fits(_selection, _lines) ) {
        clearSelection();
    }
    if (_lines.size() != count) {
        _drawing = -1;
    }
}

const Lines&
LensAnalysis::getLines()
{
    readLines();

    return _lines;
}

ParseStatus
LensAnalysis::getStatus()
{
    readLines();

    return _status;
}

Selection&
LensAnalysis::selection(double time)
{
    readLines();
    for (std::size_t l = 0; l < _selection.size(); ++l) {
        if ( !LensLinesOverlay::isOnFrame(_lines[l].time, time) ) {
            _selection[l].assign(_selection[l].size(), false);
        }
    }

    return _selection;
}

void
LensAnalysis::clearSelection()
{
    _selection = LensLinesOverlay::emptySelection(_lines);
}

int
LensAnalysis::getDrawing(double time)
{
    readLines();
    // the host may have refused or changed the line
    const bool exists = (_drawing >= 0) && ( _drawing < static_cast<int>( _lines.size() ) ) && !_lines[_drawing].points.empty();
    if ( !exists || (getTool() != eToolAddLine) || !LensLinesOverlay::isOnFrame(_lines[_drawing].time, time) ) {
        _drawing = -1;
    }

    return _drawing;
}

void
LensAnalysis::setLines(const std::string& undoName,
                       const Lines& lines)
{
    {
        // one undo step, on the hosts that group the changes of a block
        EditBlock eb(_effect, undoName, EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
        _linesText->setValue( LensLines::format(lines) );
        const std::string result = isSolved() ? kResultLinesChanged : "";
        if (_result->getValue() != result) {
            _result->setValue(result);
        }
    }
    readLines();
    updateEnabled(); // some hosts don't send instanceChanged for a plug-in's own changes
    _effect.redrawOverlays();
}

std::vector<LensSolve::Polyline>
LensAnalysis::toPixels(const Lines& lines,
                       double par) const
{
    std::vector<LensSolve::Polyline> polylines;

    for (const Line& line : lines) {
        LensSolve::Polyline polyline;
        for (const OfxPointD& p : line.points) {
            polyline.push_back( {p.x / par, p.y} );
        }
        polylines.push_back( std::move(polyline) );
    }

    return polylines;
}

// Whether all[i] and all[i + 1] are the two values of a 2D parameter
static bool
isPair(const std::vector<LensModels::Parameter>& all,
       std::size_t i)
{
    return ( i + 1 < all.size() ) && (all[i + 1].dimension == 1);
}

// The values at time of all the parameters of the model, in the order of LensModels::parameters()
std::vector<double>
LensAnalysis::getValues(LensModels::Model model,
                        double time) const
{
    const std::vector<LensModels::Parameter>& all = LensModels::parameters(model);
    std::vector<double> values;

    while ( values.size() < all.size() ) {
        const std::size_t i = values.size();
        if ( isPair(all, i) ) {
            const OfxPointD v = _effect.fetchDouble2DParam(all[i].name)->getValueAtTime(time);
            values.insert( values.end(), {v.x, v.y} );
        } else {
            values.push_back( _effect.fetchDoubleParam(all[i].name)->getValueAtTime(time) );
        }
    }

    return values;
}

// Sets the parameters that LensModels::solved() gave, without keys. Both values of a 2D parameter are solved, or none
void
LensAnalysis::setCoefficients(LensModels::Model model,
                              const std::vector<std::size_t>& indices,
                              const std::vector<double>& values)
{
    const std::vector<LensModels::Parameter>& all = LensModels::parameters(model);

    assert( indices.size() == values.size() );
    for (std::size_t k = 0; k < indices.size(); ++k) {
        const std::size_t i = indices[k];
        if ( isPair(all, i) ) {
            assert( ( k + 1 < indices.size() ) && (indices[k + 1] == i + 1) );
            Double2DParam* const param = _effect.fetchDouble2DParam(all[i].name);
            param->deleteAllKeys();
            param->setValue(values[k], values[k + 1]);
            ++k;
        } else {
            DoubleParam* const param = _effect.fetchDoubleParam(all[i].name);
            param->deleteAllKeys();
            param->setValue(values[k]);
        }
    }
}

// The model with the parameters at time, as the render has it
std::unique_ptr<DistortionModel>
LensAnalysis::newModel(double time,
                       double* par) const
{
    const LensModels::Model model = _plugin.getLensModel();
    const OfxRectD format = _plugin.getLensFormat(time, par);

    return LensModels::newModel( model, format, *par, getValues(model, time) );
}

std::vector<double>
LensAnalysis::getErrors(const Lines& lines,
                        double time) const
{
    double par;
    const std::unique_ptr<DistortionModel> model = newModel(time, &par);

    return LensSolve::lineErrors( *model, toPixels(lines, par) );
}

View
LensAnalysis::getView(double time) const
{
    if ( !_plugin.isLensUndistorted(time) ) {
        return LensLinesOverlay::identityView();
    }
    double par;
    const std::shared_ptr<const DistortionModel> model = newModel(time, &par);
    View view;
    view.toScreen = [model, par](const OfxPointD& d, OfxPointD* u) {
        const bool converged = model->undistortConverged(d.x / par, d.y, &u->x, &u->y);
        u->x *= par;

        return converged;
    };
    view.fromScreen = [model, par](const OfxPointD& u, OfxPointD* d) {
        // beyond a fold, nothing of the image is there, but the inverse may find a position
        const OfxPointD v = {u.x / par, u.y};
        const bool found = model->distortConverged(v.x, v.y, &d->x, &d->y) && LensSolve::isOnImageBranch(*model, *d, v);
        d->x *= par;

        return found;
    };

    return view;
}

// Clear Frame and Reject don't look at the frame or at the errors: the host doesn't tell the plug-in when they change
void
LensAnalysis::updateEnabled()
{
    readLines();
    const LensModels::Model model = _plugin.getLensModel();
    const std::size_t coefficients = LensModels::solved( model, _solveCenter->getValue() ).size();
    const bool readable = (_status == ParseStatus::eOk);
    _clearFrame->setEnabled( !_lines.empty() );
    _clearAll->setEnabled( !_text.empty() );
    // enabled on lines that can't be read, to say so
    _solve->setEnabled( !readable || (LensSolve::missingPoints( coefficients, toPixels(_lines, 1.) ) == 0) );
    _reject->setEnabled( isSolved() && !_lines.empty() );
    const bool hasSource = (_plugin.getLensSource() != nullptr);
    _detect->setEnabled(hasSource);
    _findLines->setEnabled(hasSource);
    _snap->setEnabled( hasSource && std::any_of(_lines.begin(), _lines.end(), [](const Line& line) { return !line.detected; }) );
    _frameStep->setEnabled(_frames->getValue() == eFramesStep);
    _solveCenter->setEnabled( LensModels::solved(model, true).size() > LensModels::solved(model, false).size() );
}

// Why Solve can't read the lines, else ""
std::string
LensAnalysis::getProblemWithText()
{
    readLines();
    switch (_status) {
    case ParseStatus::eDamaged:

        return "the lines saved in this node are damaged. Press Clear All, and draw them again.";
    case ParseStatus::eNewerFormat:

        return "the lines were saved by a later version of this plug-in, which is needed to use them.";
    case ParseStatus::eOk:
        break;
    }

    return "";
}

// The RMS error over the points of the lines, as LensSolve::Solution::error, but without the lines that the coefficients
// fold: a parameter can't be infinite, and describeWorstLine() names one of them
static double
totalError(const std::vector<LensSolve::Polyline>& polylines,
           const std::vector<double>& errors)
{
    double sum = 0.;
    std::size_t count = 0;

    for (std::size_t l = 0; l < errors.size(); ++l) {
        if ( std::isfinite(errors[l]) && (errors[l] >= 0.) ) {
            sum += errors[l] * errors[l] * static_cast<double>( polylines[l].size() );
            count += polylines[l].size();
        }
    }

    return (count > 0) ? std::sqrt( sum / static_cast<double>(count) ) : 0.;
}

// Result: one sentence on each line on Natron, whose label takes rich text but doesn't wrap. The other hosts show a
// single line
static std::string
joined(const std::vector<std::string>& sentences)
{
    const std::string separator = getImageEffectHostDescription()->isNatron ? "<br>" : " ";
    std::string text;

    for (const std::string& sentence : sentences) {
        text += (text.empty() ? "" : separator) + sentence;
    }

    return text;
}

// The line with the largest error, for the user to find it: its frame and its ends, in pixels of the original image.
// Nothing if no line has an error
static std::vector<std::string>
describeWorstLine(const Lines& lines,
                  const std::vector<LensSolve::Polyline>& polylines,
                  const std::vector<double>& errors)
{
    const auto worst = std::max_element( errors.begin(), errors.end() );

    if ( ( worst == errors.end() ) || (*worst < 0.) ) {
        return {};
    }
    const std::size_t l = static_cast<std::size_t>( worst - errors.begin() );
    const auto position = [](const OfxPointD& p) { return '(' + rounded(p.x, 0) + ", " + rounded(p.y, 0) + ')'; };
    std::ostringstream os;
    os.imbue( std::locale::classic() );
    os << "Largest error: " << ( std::isfinite(*worst) ? rounded(*worst, 2) + " px" : "a fold of the image" ) << ", frame " << lines[l].time <<
        ", " << position( polylines[l].front() ) << " to " << position( polylines[l].back() ) << '.';

    return { os.str() };
}

// Whether some terms of the model bend horizontal and vertical lines as others do
static bool
needsObliqueLines(LensModels::Model model)
{
    return (model == LensModels::Model::eAnamorphic) || (model == LensModels::Model::e3DEClassic) ||
           (model == LensModels::Model::e3DEAnamorphic4) || (model == LensModels::Model::e3DEAnamorphic6);
}

// The area of the box around the points that were used, on all the frames, relative to that of the format
static double
coverageOf(const std::vector<LensSolve::Polyline>& polylines,
           const OfxRectD& format)
{
    constexpr double infinity = std::numeric_limits<double>::infinity();
    OfxRectD box = {infinity, infinity, -infinity, -infinity};

    for (const LensSolve::Polyline& polyline : polylines) {
        if (polyline.size() < 3) {
            continue; // not used
        }
        for (const OfxPointD& p : polyline) {
            box = { (std::min)(box.x1, p.x), (std::min)(box.y1, p.y), (std::max)(box.x2, p.x), (std::max)(box.y2, p.y) };
        }
    }

    return (box.x2 - box.x1) * (box.y2 - box.y1) / ( (format.x2 - format.x1) * (format.y2 - format.y1) );
}

// What the user should know before trusting a solution: it comes first in Result. coverage: coverageOf() the lines
static std::vector<std::string>
getWarnings(const LensSolve::Solution& solution,
            double coverage,
            LensModels::Model model,
            const std::vector<std::size_t>& indices,
            double threshold)
{
    std::vector<std::string> warnings;
    const int bad = static_cast<int>( std::count_if(solution.lineErrors.begin(), solution.lineErrors.end(), [threshold](double e) { return e > threshold; }) );

    if (bad > 0) {
        std::ostringstream os;
        os.imbue( std::locale::classic() );
        os << counted(bad, "line") << ( (bad == 1) ? " is" : " are" ) << " off by more than " << threshold << " px.";
        warnings.push_back( os.str() );
    }
    if (solution.linesUsed < 4) {
        warnings.push_back("Few lines: draw more, near the edges of the image.");
    }
    // the coefficients are not determined in both cases, and this says why
    if (solution.throughCenter) {
        warnings.push_back("Lines through the center don't show distortion.");
        warnings.push_back("Draw some near the edges of the image.");

        return warnings;
    }
    if ( (solution.linesUsed >= 4) && (coverage < kMinCoverage) ) {
        warnings.push_back("The lines cover a small part of the image: add some elsewhere.");
    }
    if (solution.straight) {
        warnings.push_back("The lines are already straight.");

        return warnings;
    }
    std::vector<std::string> unknown;
    for (std::size_t p = 0; p < indices.size(); ++p) {
        if (!solution.determined[p]) {
            unknown.push_back(LensModels::parameters(model)[indices[p]].label);
        }
    }
    if ( !unknown.empty() ) {
        std::string text = (unknown.size() == 1) ? "Uncertain value:" : "Uncertain values:";
        for (std::size_t i = 0; i < unknown.size(); ++i) {
            if (text.size() > 60) { // the models with many coefficients: about the width of Natron's panel
                warnings.push_back(text);
                text.clear();
            }
            text += ( text.empty() ? "" : " " ) + unknown[i] + ( (i + 1 < unknown.size()) ? ',' : '.' );
        }
        warnings.push_back(text);
        if ( needsObliqueLines(model) ) {
            warnings.push_back("Oblique lines help to tell them.");
        }
    }

    return warnings;
}

LensAnalysis::Solving
LensAnalysis::newSolving(double time) const
{
    Solving s;
    const bool solveCenter = _solveCenter->getValue();

    s.model = _plugin.getLensModel();
    s.indices = LensModels::solved(s.model, solveCenter);
    const OfxRectD format = _plugin.getLensFormat(time, &s.par);
    s.problem = LensModels::problem(s.model, format, s.par, getValues(s.model, time), solveCenter);

    return s;
}

// The number of frames that have a line that isn't left out
static int
countFrames(const Lines& lines,
            const std::vector<double>& errors)
{
    std::vector<double> frames;

    for (std::size_t l = 0; l < lines.size(); ++l) {
        const double frame = lines[l].time;
        if ( (errors[l] >= 0.) &&
             std::none_of(frames.begin(), frames.end(), [frame](double f) { return LensLinesOverlay::isOnFrame(f, frame); }) ) {
            frames.push_back(frame);
        }
    }

    return static_cast<int>( frames.size() );
}

// Sets the coefficients, the error and Result, in the edit block of the caller. sentences: what the button did before,
// which goes after the warnings
void
LensAnalysis::applySolution(const Lines& lines,
                            const Solving& solving,
                            std::vector<std::string> sentences)
{
    const LensSolve::Solution& solution = solving.solution;
    const std::vector<std::string> warnings = getWarnings( solution, coverageOf(solving.polylines, solving.problem.format), solving.model, solving.indices, getThreshold() );
    const std::vector<std::string> worst = describeWorstLine(lines, solving.polylines, solution.lineErrors);

    sentences.insert( sentences.begin(), warnings.begin(), warnings.end() );
    sentences.push_back( counted(solution.linesUsed, "line") + " on " + counted(countFrames(lines, solution.lineErrors), "frame") +
                         ", error " + rounded(solution.error, 2) + " px." );
    sentences.insert( sentences.end(), worst.begin(), worst.end() );
    setCoefficients(solving.model, solving.indices, solution.values);
    _error->setValue(solution.error);
    _result->setValue( joined(sentences) );
}

void
LensAnalysis::solve(double time)
{
    const auto fail = [this](const std::string& why) {
        _effect.sendMessage(Message::eMessageError, "", "Solve: " + why);
    };
    const std::string unreadable = getProblemWithText();
    if ( !unreadable.empty() ) {
        return fail(unreadable);
    }
    Solving solving = newSolving(time);
    solving.polylines = toPixels(_lines, solving.par);
    const int missing = LensSolve::missingPoints(solving.indices.size(), solving.polylines);
    if (missing > 0) {
        return fail( counted(missing, "more point") + ( (missing == 1) ? " is" : " are" ) + " needed for this model, with at least two lines of three points or more." );
    }
    solving.solution = LensSolve::solve(solving.problem, solving.polylines);
    if (solving.solution.status != LensSolve::Status::eSolved) {
        // the coefficients stay, and the lines are shown with their errors, which may tell the wrong one
        {
            EditBlock eb(_effect, "Solve", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
            _error->setValue( totalError(solving.polylines, solving.solution.lineErrors) );
            std::vector<std::string> sentences = { "No valid correction found.", "The errors are those of the current coefficients." };
            const std::vector<std::string> worst = describeWorstLine(_lines, solving.polylines, solving.solution.lineErrors);
            sentences.insert( sentences.end(), worst.begin(), worst.end() );
            _result->setValue( joined(sentences) );
        }

        return fail("no valid correction found. Check that each line follows something straight, and that the model fits this lens. "
                    "Result tells which line is the least straight.");
    }
    EditBlock eb(_effect, "Solve", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
    applySolution(_lines, solving, {});
}

////////////////////////////////////////////////////////////////////////////////
// the lines that the image gives

namespace {
// Shows the progress of an analysis, and tells whether the user cancelled it. Some hosts redraw their window at each
// call, so it calls them a few times per second only
class Progress
{
public:
    Progress(ImageEffect& effect,
             const std::string& message)
        : _effect(effect)
        , _inAnalysis(effect)
        , _scope(effect, message)
    {
    }

    bool isCancelled(double done)
    {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

        if ( _isStarted && (now - _last < std::chrono::milliseconds(50)) ) {
            return false;
        }
        _isStarted = true;
        _last = now;

        return !_effect.progressUpdate( (std::min)( (std::max)(done, 0.), 1. ) ) || _effect.abort();
    }

private:
    ImageEffect& _effect;
    InAnalysisScope _inAnalysis;
    ProgressScope _scope;
    std::chrono::steady_clock::time_point _last;
    bool _isStarted = false;
};
} // namespace

// Why Detect, Find Lines and Snap to Edge can't read the image, or nothing
std::string
LensAnalysis::getProblemWithSource() const
{
    if ( !_plugin.getLensSource() ) {
        return "connect the source first.";
    }
    if (getImageEffectHostDescription()->hostName.compare(0, 14, "DaVinciResolve") == 0) {
        // the images fetched from a button press have the right bounds but garbage content there (README-hosts.txt), as
        // for GenerateLUT: the lens found in them would be wrong without a word
        return "this host does not give the image of the source to a button press. Draw lines instead.";
    }

    return "";
}

std::vector<double>
LensAnalysis::framesToRead(Clip& source,
                           double time)
{
    return LensSource::frames( _effect, source, time, (_frames->getValue() == eFramesStep) ? _frameStep->getValue() : 0 );
}

// The lines that stay when the image gives those of frames: the ones drawn by hand, and those of the other frames
Lines
LensAnalysis::linesBesides(const std::vector<double>& frames)
{
    Lines kept;

    for (const Line& line : getLines()) {
        if ( !line.detected || std::none_of(frames.begin(), frames.end(), [&line](double f) { return LensLinesOverlay::isOnFrame(line.time, f); }) ) {
            kept.push_back(line);
        }
    }

    return kept;
}

// After a change of all the lines, where a place in them means nothing
void
LensAnalysis::linesReplaced()
{
    readLines();
    clearSelection();
    _drawing = -1;
}

// "1 frame", or "2 of 3 frames" if some gave nothing
static std::string
describeFrames(int found,
               std::size_t read)
{
    const int n = static_cast<int>(read);

    return (found == n) ? counted(n, "frame") : ( std::to_string(found) + " of " + counted(n, "frame") );
}

void
LensAnalysis::detect(double time,
                     const OfxPointD& renderScale)
{
    const auto fail = [this](const std::string& why) {
        _effect.sendMessage(Message::eMessageError, "", "Detect: " + why);
    };
    const std::string unreadable = getProblemWithText();
    if ( !unreadable.empty() ) {
        return fail(unreadable);
    }
    const std::string noImage = getProblemWithSource();
    if ( !noImage.empty() ) {
        return fail(noImage);
    }
    Clip& source = *_plugin.getLensSource();
    LensChart::Options options;
    options.type = ofxsChoiceToEnum(_chart->getValue(), LensChart::Type::eLines).value_or(LensChart::Type::eCheckerboard);
    options.sensitivity = _sensitivity->getValue();
    const double spacing = _spacing->getValue();
    double par;
    const OfxRectD format = _plugin.getLensFormat(time, &par);
    const std::vector<double> frames = framesToRead(source, time);
    Lines lines = linesBesides(frames);
    const std::size_t kept = lines.size();
    std::size_t points = 0;
    int images = 0;
    int charts = 0;
    {
        Progress progress(_effect, "Detecting the chart...");
        for (std::size_t f = 0; f < frames.size(); ++f) {
            const double done = static_cast<double>(f) / static_cast<double>( frames.size() );
            bool isCancelled = progress.isCancelled(done);
            if (isCancelled) {
                return;
            }
            const std::optional<LensSource::Luminance> image = LensSource::fetch(source, frames[f], renderScale, format);
            if (!image) {
                continue;
            }
            ++images;
            options.spacing = spacing * image->scale;
            const std::optional<LensChart::Chart> chart = LensChart::detect({image->pixels.data(), image->width, image->height, image->width}, options, [&] {
                isCancelled = isCancelled || progress.isCancelled(done);

                return isCancelled;
            });
            if (isCancelled) {
                return;
            }
            if (!chart) {
                continue;
            }
            ++charts;
            points += chart->points.size();
            for (const std::vector<OfxPointD>& polyline : chart->lines) {
                Line line;
                line.time = frames[f];
                line.detected = true;
                for (const OfxPointD& p : polyline) {
                    const OfxPointD q = image->sourcePosition(p.x, p.y);
                    line.points.push_back({q.x * par, q.y});
                }
                lines.push_back( std::move(line) );
            }
        }
    }
    if (images == 0) {
        return fail("the source has no image here.");
    }
    if (charts == 0) {
        return fail("no chart found. Check Chart, or try another Spacing or Sensitivity.");
    }
    std::vector<std::string> sentences = { kResultDetected + counted(static_cast<int>(points), "point") + ", " +
                                           counted(static_cast<int>(lines.size() - kept), "line") + " on " + describeFrames(charts, frames.size()) + '.' };
    if ( isSolved() ) {
        sentences.push_back(kResultLinesChanged);
    }
    {
        EditBlock eb(_effect, "Detect a chart", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
        _linesText->setValue( LensLines::format(lines) );
        _result->setValue( joined(sentences) );
    }
    linesReplaced();
}

// The edges of an image, in pixels of the source at a render scale of 1
static std::vector<EdgeDetector::Curve>
findEdges(const LensSource::Luminance& image,
          double sensitivity,
          const std::function<bool()>& aborted)
{
    std::vector<EdgeDetector::Curve> curves = LensFindLines::findEdges({image.pixels.data(), image.width, image.height, image.width}, sensitivity, aborted);
    for (EdgeDetector::Curve& curve : curves) {
        for (EdgeDetector::Point& p : curve.points) {
            const OfxPointD q = image.sourcePosition(p.x, p.y);
            p = {q.x, q.y};
        }
    }

    return curves;
}

void
LensAnalysis::findLines(double time,
                        const OfxPointD& renderScale)
{
    const auto fail = [this](const std::string& why) {
        _effect.sendMessage(Message::eMessageError, "", "Find Lines: " + why);
    };
    const std::string unreadable = getProblemWithText();
    if ( !unreadable.empty() ) {
        return fail(unreadable);
    }
    const std::string noImage = getProblemWithSource();
    if ( !noImage.empty() ) {
        return fail(noImage);
    }
    Clip& source = *_plugin.getLensSource();
    Solving solving = newSolving(time);
    const std::vector<double> frames = framesToRead(source, time);
    LensFindLines::Result found;
    Lines lines = linesBesides(frames);
    std::vector<double> framesFound;
    bool hasImage = false;
    {
        static constexpr double reading = 0.7; // the part of the progress for the images
        Progress progress(_effect, "Finding lines...");
        std::vector<std::vector<EdgeDetector::Curve>> edges;
        for (double frame : frames) {
            const double done = reading * static_cast<double>( edges.size() ) / static_cast<double>( frames.size() );
            bool isCancelled = progress.isCancelled(done);
            if (isCancelled) {
                return;
            }
            const std::optional<LensSource::Luminance> image = LensSource::fetch(source, frame, renderScale, solving.problem.format);
            hasImage = hasImage || image;
            edges.push_back( image ? findEdges( *image, _sensitivity->getValue(), [&] {
                                          isCancelled = isCancelled || progress.isCancelled(done);

                                          return isCancelled;
                                      } )
                             : std::vector<EdgeDetector::Curve>() );
            LensFindLines::keepLongEdges( solving.problem.format, kMaxEdgePoints / frames.size(), &edges.back() );
            if (isCancelled) {
                return;
            }
        }
        found = LensFindLines::find( solving.problem, edges, [&progress](double done) { return progress.isCancelled( reading + (1. - reading) * done ); } );
        for (const LensFindLines::Line& l : found.lines) {
            Line line;
            line.time = frames[l.image];
            line.detected = true;
            for (const OfxPointD& p : l.points) {
                line.points.push_back({p.x * solving.par, p.y});
            }
            lines.push_back( std::move(line) );
            if ( std::find( framesFound.begin(), framesFound.end(), frames[l.image] ) == framesFound.end() ) {
                framesFound.push_back(frames[l.image]);
            }
        }
        if (found.status == LensFindLines::Status::eFound) {
            // all the lines, from the coefficients that the found ones gave
            for (std::size_t i = 0; i < found.values.size(); ++i) {
                solving.problem.coefficients[i].start = found.values[i];
            }
            solving.polylines = toPixels(lines, solving.par);
            solving.solution = LensSolve::solve( solving.problem, solving.polylines, LensSolve::Search::eBest, [&progress] { return progress.isCancelled(1.); } );
        }
    }
    // the messages come after the progress bar has gone
    if (!hasImage) {
        return fail("the source has no image here.");
    }
    switch (found.status) {
    case LensFindLines::Status::eFound:
        break;
    case LensFindLines::Status::eAborted:

        return;
    case LensFindLines::Status::eNotEnough:

        return fail("not enough straight edges found. Try a higher Sensitivity, or draw lines instead.");
    case LensFindLines::Status::eNoSolution:

        return fail("no valid correction found for the edges of this image. Check that the model fits this lens, or draw lines instead.");
    }
    if (solving.solution.status == LensSolve::Status::eAborted) {
        return;
    }
    if (solving.solution.status != LensSolve::Status::eSolved) {
        return fail("no valid correction found with the lines already there. Check the lines drawn by hand and those of the other frames.");
    }
    {
        EditBlock eb(_effect, "Find lines", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
        _linesText->setValue( LensLines::format(lines) );
        applySolution( lines, solving, { "Found " + counted(static_cast<int>( found.lines.size() ), "line") + " on " +
                                         describeFrames(static_cast<int>( framesFound.size() ), frames.size() ) + '.' } );
    }
    linesReplaced();
}

void
LensAnalysis::snapToEdge(double time,
                         const OfxPointD& renderScale)
{
    const auto fail = [this](const std::string& why) {
        _effect.sendMessage(Message::eMessageError, "", "Snap to Edge: " + why);
    };
    const std::string unreadable = getProblemWithText();
    if ( !unreadable.empty() ) {
        return fail(unreadable);
    }
    const std::string noImage = getProblemWithSource();
    if ( !noImage.empty() ) {
        return fail(noImage);
    }
    Lines lines = getLines();
    const Selection& selected = selection(time);
    const bool all = LensLinesOverlay::isEmpty(selected);
    std::vector<std::size_t> snapped; // the lines whose points move
    int count = 0;
    for (std::size_t l = 0; l < lines.size(); ++l) {
        const bool isChosen = all ? LensLinesOverlay::isOnFrame(lines[l].time, time) : ( std::find(selected[l].begin(), selected[l].end(), true) != selected[l].end() );
        if (isChosen && !lines[l].detected) {
            snapped.push_back(l);
            count += static_cast<int>( lines[l].points.size() );
        }
    }
    if ( snapped.empty() ) {
        return fail(all ? "no line drawn by hand on this frame." : "the selected lines come from the image already. Select lines drawn by hand, or nothing.");
    }
    double par;
    const OfxRectD format = _plugin.getLensFormat(time, &par);
    std::optional<LensSource::Luminance> image;
    std::vector<EdgeDetector::Curve> edges;
    {
        Progress progress(_effect, "Looking for edges...");
        bool isCancelled = progress.isCancelled(0.);
        if (isCancelled) {
            return;
        }
        image = LensSource::fetch( *_plugin.getLensSource(), time, renderScale, format );
        if (image) {
            edges = findEdges( *image, _sensitivity->getValue(), [&] {
                isCancelled = isCancelled || progress.isCancelled(0.);

                return isCancelled;
            } );
        }
        if (isCancelled) {
            return;
        }
    }
    if (!image) {
        return fail("the source has no image here.");
    }
    int moved = 0;
    int left = 0; // the lines that the edges would make less smooth
    for (std::size_t l : snapped) {
        LensSolve::Polyline points = toPixels({lines[l]}, par).front();
        const LensFindLines::Snap snap = LensFindLines::snapLine(edges, &points);
        moved += snap.moved;
        left += snap.isLeft;
        for (std::size_t i = 0; i < points.size(); ++i) {
            lines[l].points[i] = {points[i].x * par, points[i].y};
        }
    }
    if ( (moved == 0) && (left > 0) ) {
        return fail("the edges near the points don't follow the lines. Move the points by hand.");
    }
    if (moved == 0) {
        return fail("no clear edge near the points. Try a higher Sensitivity, or move them by hand.");
    }
    std::vector<std::string> sentences = { kResultMoved + std::to_string(moved) + " of " + counted(count, "point") + " to an edge." };
    if (left > 0) {
        sentences.push_back( counted(left, "line") + ( (left == 1) ? " stays as it was: the edges near it don't follow it." : " stay as they were: the edges near them don't follow them." ) );
    }
    if ( isSolved() ) {
        sentences.push_back(kResultLinesChanged);
    }
    EditBlock eb(_effect, "Snap to edge", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
    _linesText->setValue( LensLines::format(lines) );
    _result->setValue( joined(sentences) );
}

void
LensAnalysis::reject(double time)
{
    const Lines& lines = getLines();
    const std::vector<double> errors = getErrors(lines, time);
    const double threshold = getThreshold();
    Lines kept;

    for (std::size_t l = 0; l < lines.size(); ++l) {
        if ( !(errors[l] > threshold) ) {
            kept.push_back(lines[l]);
        }
    }
    if ( isSolved() && ( kept.size() < lines.size() ) ) {
        setLines("Reject lines", kept);
    }
}

void
LensAnalysis::reset()
{
    const LensModels::Model model = _plugin.getLensModel();
    const std::vector<std::size_t> indices = LensModels::solved( model, _solveCenter->getValue() );
    std::vector<double> defaults;

    for (std::size_t i : indices) {
        defaults.push_back(LensModels::parameters(model)[i].defaultValue);
    }
    EditBlock eb(_effect, "Reset lens", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
    setCoefficients(model, indices, defaults);
    _error->setValue(0.);
    _result->setValue("");
}

// Natron's selection rectangle (ofxNatron.h, extension 7), as in GridWarpPlugin::selectionRectangleChanged(): the state
// is 0 for a pen down on an empty place, 1 while the rectangle changes and 2 at its end
void
LensAnalysis::selectionRectangleChanged(double time)
{
#ifdef OFX_EXTENSIONS_NATRON
    if ( !isShown() || (getTool() != eToolSelect) ) {
        return;
    }
    const int state = _selectionRectangleState->getValue();
    readLines();
    if (state == 0) {
        if ( !_effect.isShiftDown() ) {
            clearSelection();
        }
    } else {
        if ( (_selectionRectangleLastState != 1) || !LensLinesOverlay::fits(_selectionBase, _lines) ) {
            _selectionBase = selection(time);
        }
        const OfxRectD r = _effect.getSelectionRectangle();
        _selection = LensLinesOverlay::marqueeSelection( LensLinesOverlay::showLines( _lines, time, getView(time), {1., 1.} ),
                                                         _selectionBase, {r.x1, r.y1}, {r.x2, r.y2} );
    }
    _selectionRectangleLastState = state;
    _effect.redrawOverlays();
#else
    (void)time;
#endif
}

// No edit block and no change of a param but for a button: the other changes also come from the host's undo and redo,
// where a change would be a new undo step
bool
LensAnalysis::changedParam(const InstanceChangedArgs &args,
                           const std::string &paramName)
{
#ifdef OFX_EXTENSIONS_NATRON
    if (paramName == kNatronOfxParamSelectionRectangleState) {
        selectionRectangleChanged(args.time);

        return true;
    }
#endif
    if (paramName.compare(0, 8, "analysis") != 0) {
        return false;
    }
    if (paramName == kParamAnalysisSolve) {
        solve(args.time);
    } else if (paramName == kParamAnalysisDetect) {
        detect(args.time, args.renderScale);
    } else if (paramName == kParamAnalysisFindLines) {
        findLines(args.time, args.renderScale);
    } else if (paramName == kParamAnalysisSnap) {
        snapToEdge(args.time, args.renderScale);
    } else if (paramName == kParamAnalysisReject) {
        reject(args.time);
    } else if (paramName == kParamAnalysisReset) {
        reset();
    } else if (paramName == kParamAnalysisClearAll) {
        setLines("Clear all lines", Lines());
    } else if (paramName == kParamAnalysisClearFrame) {
        Lines kept = getLines();
        kept.erase( std::remove_if(kept.begin(), kept.end(), [&args](const Line& line) { return LensLinesOverlay::isOnFrame(line.time, args.time); }),
                    kept.end() );
        if ( kept.size() < getLines().size() ) {
            setLines("Clear the lines of the frame", kept);
        }
    } else if ( (paramName == kParamAnalysisTool) || (paramName == kParamAnalysisShow) ) {
        _drawing = -1;
    }
    updateEnabled();
    _effect.redrawOverlays();

    return true;
}

////////////////////////////////////////////////////////////////////////////////
// the overlay

namespace {
// The viewer overlay: the generators' rectangle, which takes the pen first where it is shown, and the lines.
//
// A pen down makes the edit on a copy of the lines, which the overlay draws and the pen moves until the pen up sets the
// parameter: each edit is one undo step.
//
// A pen down on an empty place is left to a host that has its own selection rectangle (Natron, which also has its menu
// and its color pickers there), and to all the hosts on a frame without lines.
class LensAnalysisInteract
    : public GeneratorInteract
{
public:
    LensAnalysisInteract(OfxInteractHandle handle,
                         ImageEffect* effect)
        : GeneratorInteract(handle, effect)
        , _effect(effect)
        , _analysis(dynamic_cast<LensAnalysisEffect&>(*effect).getLensAnalysis())
        , _hiDPI( effect->fetchBooleanParam(kParamHiDPI) )
        , _drawMode( ofxsOverlayDrawModeForNewInteract() )
    {
        assert(_analysis);
        addParamToSlaveTo( effect->fetchChoiceParam(kParamAnalysisTool) );
        addParamToSlaveTo( effect->fetchBooleanParam(kParamAnalysisShow) );
        addParamToSlaveTo( effect->fetchDoubleParam(kParamAnalysisThreshold) );
        addParamToSlaveTo( effect->fetchStringParam(kParamAnalysisResult) );
        addParamToSlaveTo( effect->fetchStringParam(kParamAnalysisLines) );
    }

    bool draw(const DrawArgs &args) OVERRIDE FINAL;
    bool penMotion(const PenArgs &args) OVERRIDE FINAL;
    bool penDown(const PenArgs &args) OVERRIDE FINAL;
    bool penUp(const PenArgs &args) OVERRIDE FINAL;
    bool keyDown(const KeyArgs &args) OVERRIDE FINAL;
    void loseFocus(const FocusArgs &args) OVERRIDE FINAL;

private:
    enum StateEnum
    {
        eStateIdle = 0,
        eStateEditing, // _edit
        eStateMarquee, // our selection rectangle
    };

    // An edit, from its pen down to its pen up
    struct Edit
    {
        const char* undoName = "";
        Lines before; // at the pen down
        Lines base; // with the point that the pen down added or removed
        Lines lines; // with the moves
        Selection moving; // the points of base that follow the pen
        View view;
        bool changed = false; // there is something to set
        Hit click; // the selected point or line that a click, without a move, selects alone
        int drawing = -1; // the line being drawn after the edit, or -1
    };

    bool penDownAddLine(const PenArgs &args, const std::vector<ShownLine>& shown);
    bool penDownSelect(const PenArgs &args, const std::vector<ShownLine>& shown);
    void startEdit(const char* undoName, Lines&& base, const View& view, bool changed);
    void movePen(const PenArgs &args);
    void commit(double time);
    void cancel(double time);
    bool deletePoints(double time);
    Hit hit(const std::vector<ShownLine>& shown, const PenArgs &args) const;
    void drawLines(OverlayDraw& d, const std::vector<ShownLine>& shown, const Selection& selection, const std::vector<double>& errors, double l,
                   double screenPixelRatio) const;
    void drawPoints(OverlayDraw& d, const std::vector<ShownLine>& shown, const Selection& selection, const std::vector<double>& errors, double l,
                    double screenPixelRatio) const;
    void drawNextSegment(OverlayDraw& d, const std::vector<ShownLine>& shown, double time, double l) const;
    void drawError(OverlayDraw& d, double error, const OfxPointD& pixelScale, double screenPixelRatio) const;
    OfxRGBColourD lineColour(double error) const;

    ImageEffect* _effect;
    LensAnalysis* _analysis;
    BooleanParam* _hiDPI;
    OverlayDrawModeEnum _drawMode; // set by the descriptor that created the interact, see ofxsOverlayDraw.h
    StateEnum _state = eStateIdle;
    bool _penDownTrapped = false; // the last pen down was trapped: so is its pen up
    Edit _edit;
    Hit _hover; // under the pen
    bool _penInside = false; // _pen is where the pen is: false until its first motion, and once the focus is lost
    OfxPointD _penDown = {0., 0.};
    OfxPointD _pen = {0., 0.};
    Selection _marqueeBase; // the selection when the marquee started
    std::string _refusal; // why the last pen down did nothing: shown at its pen up, which a dialog would take from the host
};

// White before a solve and for a line without an error (two points), green or red after
OfxRGBColourD
LensAnalysisInteract::lineColour(double error) const
{
    return (error < 0.) ? kColourUnsolved : (error > _analysis->getThreshold()) ? kColourBad : kColourGood;
}

// What the pen can take with the current tool. Of the points at the same place, as where a line starts on the end of
// another one, it is one that is alone in its line, or that of the line being drawn, or the one that is selected, or else
// that of the selected line
Hit
LensAnalysisInteract::hit(const std::vector<ShownLine>& shown,
                          const PenArgs &args) const
{
    const LensAnalysis::ToolEnum tool = _analysis->getTool();
    const int drawing = _analysis->getDrawing(args.time);
    Selection preferred = _analysis->selection(args.time);
    if (drawing >= 0) {
        preferred[drawing].assign(preferred[drawing].size(), true);
    }
    const Hit point = LensLinesOverlay::hitPoint(shown, preferred, _pen, args.pixelScale, kOverlayTolerance);

    if ( point.valid() || (tool == LensAnalysis::eToolAddLine) || (tool == LensAnalysis::eToolRemovePoint) ) {
        return point;
    }

    return LensLinesOverlay::hitSegment(shown, _pen, args.pixelScale, kOverlayTolerance);
}

static void
setColour(OverlayDraw& d,
          const OfxRGBColourD& colour,
          double l)
{
    d.glColor3d(colour.r * l, colour.g * l, colour.b * l);
}

// One pass of draw(): l is 1 for the drawing and 0 for its shadow
void
LensAnalysisInteract::drawLines(OverlayDraw& d,
                                const std::vector<ShownLine>& shown,
                                const Selection& selection,
                                const std::vector<double>& errors,
                                double l,
                                double screenPixelRatio) const
{
    for (std::size_t s = 0; s < shown.size(); ++s) {
        const bool counts = shown[s].points.size() >= 3;
        const std::size_t line = shown[s].line;
        d.glLineWidth( static_cast<float>( (counts ? kOverlayLineWidth : kOverlayThinLineWidth) * screenPixelRatio ) );
        for (std::size_t i = 0; i < shown[s].segments.size(); ++i) {
            // an edit that adds or removes a point has cleared the selection
            const bool selected = (line < selection.size()) && (i + 1 < selection[line].size()) && selection[line][i] && selection[line][i + 1];
            setColour(d, selected ? kColourSelected : lineColour(errors[s]), l);
            d.glBegin(GL_LINE_STRIP);
            for (const OfxPointD& p : shown[s].segments[i]) {
                d.glVertex2d(p.x, p.y);
            }
            d.glEnd();
        }
    }
}

void
LensAnalysisInteract::drawPoints(OverlayDraw& d,
                                 const std::vector<ShownLine>& shown,
                                 const Selection& selection,
                                 const std::vector<double>& errors,
                                 double l,
                                 double screenPixelRatio) const
{
    // the one under the pen goes over the others, and the selected ones over those at the same place
    for (const auto& pass : { std::make_pair(false, false), std::make_pair(false, true), std::make_pair(true, false), std::make_pair(true, true) }) {
        const bool hovered = pass.first;
        d.glPointSize( static_cast<float>( (hovered ? kOverlayHoverPointSize : kOverlayPointSize) * screenPixelRatio ) );
        d.glBegin(GL_POINTS);
        for (std::size_t s = 0; s < shown.size(); ++s) {
            const std::size_t line = shown[s].line;
            for (std::size_t i = 0; i < shown[s].points.size(); ++i) {
                const OfxPointD& p = shown[s].points[i];
                const bool isHovered = (_hover.line == shown[s].line) && ( _hover.point == static_cast<int>(i) );
                const bool selected = (line < selection.size()) && (i < selection[line].size()) && selection[line][i];
                if ( std::isnan(p.x) || (isHovered != hovered) || (selected != pass.second) ) {
                    continue;
                }
                setColour(d, selected ? kColourSelected : lineColour(errors[s]), l);
                d.glVertex2d(p.x, p.y);
            }
        }
        d.glEnd();
    }
}

// From the end of the line being drawn to the pen
void
LensAnalysisInteract::drawNextSegment(OverlayDraw& d,
                                      const std::vector<ShownLine>& shown,
                                      double time,
                                      double l) const
{
    const int drawing = _analysis->getDrawing(time);

    for (const ShownLine& s : shown) {
        if ( (s.line != drawing) || s.points.empty() ) {
            continue;
        }
        const OfxPointD& end = s.points.back();
        if ( std::isnan(end.x) ) {
            continue;
        }
        setColour(d, kColourUnsolved, l);
        d.glBegin(GL_LINES);
        d.glVertex2d(end.x, end.y);
        d.glVertex2d(_pen.x, _pen.y);
        d.glEnd();
    }
}

// The error of the line under the pen, next to the pen, in white on dark. The width of the text is an estimate, as in
// GridWarp's labels.
void
LensAnalysisInteract::drawError(OverlayDraw& d,
                                double error,
                                const OfxPointD& pixelScale,
                                double screenPixelRatio) const
{
    const std::string label = std::isfinite(error) ? rounded(error, 1) + " px" : "beyond a fold";
    const bool large = screenPixelRatio >= 1.5;
    const TextRenderer::Font font = large ? TextRenderer::FONT_HELVETICA_18 : TextRenderer::FONT_HELVETICA_12;
    const double fontScale = (large ? 1.5 : 1.) / screenPixelRatio;
    // in screen pixels
    constexpr double kMargin = 4., kOffset = 12.;
    const double x1 = _pen.x + kOffset * pixelScale.x;
    const double x2 = x1 + (7. * fontScale * static_cast<double>( label.size() ) + 2. * kMargin) * pixelScale.x;
    const double y1 = _pen.y + kOffset * pixelScale.y;
    const double y2 = y1 + 15. * fontScale * pixelScale.y;

    d.glColor4f(0.f, 0.f, 0.f, 0.6f);
    d.glBegin(GL_POLYGON);
    d.glVertex2d(x1, y1);
    d.glVertex2d(x2, y1);
    d.glVertex2d(x2, y2);
    d.glVertex2d(x1, y2);
    d.glEnd();
    d.glColor3d(1., 1., 1.);
    d.bitmapString( x1 + kMargin * pixelScale.x, y1 + 4. * fontScale * pixelScale.y, label.c_str(), font );
}

bool
LensAnalysisInteract::draw(const DrawArgs &args)
{
    const bool rectangle = GeneratorInteract::draw(args);
    OverlayDraw d(args, _drawMode); // OpenGL in V1 draws, the DrawSuite in V2 draws
    if ( !d.canDraw() || !_analysis->isShown() ) {
        return rectangle;
    }
    const bool editing = (_state == eStateEditing);
    const Lines& lines = editing ? _edit.lines : _analysis->getLines();
    const std::vector<ShownLine> shown = LensLinesOverlay::showLines(lines, args.time, editing ? _edit.view : _analysis->getView(args.time), args.pixelScale);
    if ( shown.empty() ) {
        return rectangle;
    }
    const Selection& selection = _analysis->selection(args.time);
    std::vector<double> errors(shown.size(), -1.);
    if ( _analysis->isSolved() ) {
        Lines frame;
        for (const ShownLine& s : shown) {
            frame.push_back(lines[s.line]);
        }
        errors = _analysis->getErrors(frame, args.time);
    }

    // how much to translate GL_PROJECTION to get exactly one pixel on screen (0 for a degenerate viewport or projection)
    OfxPointD shadow;
    {
        GLdouble projection[16];
        d.glGetDoublev(GL_PROJECTION_MATRIX, projection);
        GLint viewport[4];
        d.glGetIntegerv(GL_VIEWPORT, viewport);
        const double denx = projection[0] * viewport[2];
        const double deny = projection[5] * viewport[3];
        shadow.x = (denx != 0.) ? 2. / denx : 0.;
        shadow.y = (deny != 0.) ? 2. / deny : 0.;
    }
    double screenPixelRatio = _hiDPI->getValue() ? 2. : 1.;
#ifdef OFX_EXTENSIONS_NATRON
    screenPixelRatio *= OverlayDraw::hostScreenPixelRatio(args); // 1 if the host does not set it
#endif
    screenPixelRatio = d.overlayScreenPixelRatio(screenPixelRatio); // DrawSuite: 1

    d.glEnable(GL_LINE_SMOOTH);
    d.glEnable(GL_BLEND);
    d.glHint(GL_LINE_SMOOTH_HINT, GL_DONT_CARE);
    d.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    // l = 0: the shadow, l = 1: the drawing. With the DrawSuite, no shadow (the host's job).
    for (int l = d.usesDrawSuite() ? 1 : 0; l < 2; ++l) {
        if ( !d.usesDrawSuite() ) {
            const int direction = (l == 0) ? 1 : -1;
            d.glMatrixMode(GL_PROJECTION);
            d.glTranslated(direction * shadow.x, -direction * shadow.y, 0);
            d.glMatrixMode(GL_MODELVIEW);
        }
        drawLines(d, shown, selection, errors, l, screenPixelRatio);
        d.glLineWidth( static_cast<float>(kOverlayThinLineWidth * screenPixelRatio) );
        if (!editing && _penInside) {
            drawNextSegment(d, shown, args.time, l);
        }
        drawPoints(d, shown, selection, errors, l, screenPixelRatio);
        if (_state == eStateMarquee) {
            setColour(d, kColourMarquee, l);
            d.glBegin(GL_LINE_LOOP);
            d.glVertex2d(_penDown.x, _penDown.y);
            d.glVertex2d(_pen.x, _penDown.y);
            d.glVertex2d(_pen.x, _pen.y);
            d.glVertex2d(_penDown.x, _pen.y);
            d.glEnd();
        }
    }
    for (std::size_t s = 0; s < shown.size(); ++s) {
        if ( (shown[s].line == _hover.line) && (errors[s] >= 0.) ) {
            drawError(d, errors[s], args.pixelScale, screenPixelRatio);
        }
    }

    return true;
}

void
LensAnalysisInteract::startEdit(const char* undoName,
                                Lines&& base,
                                const View& view,
                                bool changed)
{
    _state = eStateEditing;
    _edit = Edit();
    _edit.undoName = undoName;
    _edit.before = _analysis->getLines();
    _edit.lines = base;
    _edit.base = std::move(base);
    _edit.moving = LensLinesOverlay::emptySelection(_edit.base);
    _edit.view = view;
    _edit.changed = changed;
}

// The pen, at a pen motion or at a pen up elsewhere, which comes without a motion on some hosts
void
LensAnalysisInteract::movePen(const PenArgs &args)
{
    if ( (args.penPosition.x == _pen.x) && (args.penPosition.y == _pen.y) ) {
        return;
    }
    _pen = args.penPosition;
    if (_state == eStateEditing) {
        Lines moved = _edit.base;
        if ( !LensLinesOverlay::isEmpty(_edit.moving) &&
             LensLinesOverlay::movePoints(_edit.moving, _edit.view, {_pen.x - _penDown.x, _pen.y - _penDown.y}, &moved) ) {
            _edit.lines = std::move(moved);
            _edit.changed = true;
            _edit.click = Hit();
        }
    } else if (_state == eStateMarquee) {
        const std::vector<ShownLine> shown = LensLinesOverlay::showLines(_analysis->getLines(), args.time, _analysis->getView(args.time), args.pixelScale);
        if ( LensLinesOverlay::fits( _marqueeBase, _analysis->getLines() ) ) {
            _analysis->selection(args.time) = LensLinesOverlay::marqueeSelection(shown, _marqueeBase, _penDown, _pen);
        }
    }
}

bool
LensAnalysisInteract::penMotion(const PenArgs &args)
{
    const bool wasInside = _penInside;
    const OfxPointD previous = _pen;
    movePen(args);
    _penInside = true;
    if (_state != eStateIdle) {
        _effect->redrawOverlays();

        return true;
    }
    if ( GeneratorInteract::penMotion(args) ) {
        return true;
    }
    if ( !_analysis->isShown() ) {
        return false;
    }
    const std::vector<ShownLine> shown = LensLinesOverlay::showLines(_analysis->getLines(), args.time, _analysis->getView(args.time), args.pixelScale);
    const Hit hover = hit(shown, args);
    // the segment of the line being drawn and the error follow the pen
    const bool follows = (_analysis->getDrawing(args.time) >= 0) || ( hover.valid() && _analysis->isSolved() );
    const bool moved = !wasInside || (previous.x != _pen.x) || (previous.y != _pen.y);
    if ( (hover != _hover) || (follows && moved) ) {
        _hover = hover;
        _effect->redrawOverlays();
    }

    return false;
}

bool
LensAnalysisInteract::penDownAddLine(const PenArgs &args,
                                     const std::vector<ShownLine>& shown)
{
    switch ( _analysis->getStatus() ) {
    case ParseStatus::eOk:
        break;
    case ParseStatus::eDamaged:
        _refusal = "The lines saved in this node are damaged. Press Clear All, and draw them again.";

        return true;
    case ParseStatus::eNewerFormat:
        _refusal = "The lines of this node were saved by a later version of this plug-in. To draw others in their place, press Clear All first.";

        return true;
    }
    const View view = _analysis->getView(args.time);
    int drawing = _analysis->getDrawing(args.time);
    Lines base = _analysis->getLines();
    const Hit h = hit(shown, args);
    const bool starts = (drawing < 0);
    if ( h.valid() && !starts ) {
        const OfxPointD& taken = base[h.line].points[h.point];
        const OfxPointD& last = base[drawing].points.back();
        if ( (taken.x == last.x) && (taken.y == last.y) ) {
            return true; // the second click of a double click: a second point there would say nothing
        }
    }
    if ( h.valid() && starts && (base[h.line].points.size() == 1) ) {
        // a line that was ended after its first point: goes on with it, since another one there would hide it
        _analysis->clearSelection();
        _analysis->setDrawing(h.line);

        return true;
    }
    const bool isLast = h.valid() && ( h.point + 1 == static_cast<int>( base[h.line].points.size() ) );
    const bool sharesPoint = starts && ( isLast || (h.point == 0) ); // with the end of another line
    if (starts) {
        drawing = static_cast<int>( base.size() );
        Line line;
        line.time = args.time;
        if (sharesPoint) {
            line.points.push_back(base[h.line].points[h.point]);
        }
        base.push_back(line);
    }
    if ( !sharesPoint && !LensLinesOverlay::addPoint(drawing, view, _pen, &base) ) {
        return true; // the original image has nothing there
    }
    _analysis->clearSelection();
    startEdit("Add a point to a line", std::move(base), view, /*changed=*/ true);
    _edit.moving[drawing].back() = !sharesPoint; // that point stays exactly there, even if the pen moves a little
    _edit.drawing = drawing;

    return true;
}

bool
LensAnalysisInteract::penDownSelect(const PenArgs &args,
                                    const std::vector<ShownLine>& shown)
{
    const Hit h = hit(shown, args);
    const bool shift = _effect->isShiftDown();
    Selection& selection = _analysis->selection(args.time);

    if ( !h.valid() ) {
        if ( _analysis->hostDrawsSelectionRectangle() || shown.empty() ) {
            return false;
        }
        if (!shift) {
            _analysis->clearSelection();
        }
        _marqueeBase = selection;
        _state = eStateMarquee;

        return true;
    }
    const bool wasSelected = LensLinesOverlay::isSelected(selection, h);
    if (shift && wasSelected) {
        LensLinesOverlay::select(&selection, h, false);

        return true;
    }
    if (!shift && !wasSelected) {
        _analysis->clearSelection();
    }
    LensLinesOverlay::select(&selection, h, true);
    startEdit("Move points of lines", Lines( _analysis->getLines() ), _analysis->getView(args.time), /*changed=*/ false);
    _edit.moving = selection;
    if (!shift) {
        _edit.click = h;
    }

    return true;
}

bool
LensAnalysisInteract::penDown(const PenArgs &args)
{
    // the host may not have sent the last pen up
    _state = eStateIdle;
    _refusal.clear();
    _penDownTrapped = false;
    _penDown = _pen = args.penPosition;
    _penInside = true;
    if ( GeneratorInteract::penDown(args) ) {
        return true;
    }
    if ( !_analysis->isShown() ) {
        return false;
    }
    const View view = _analysis->getView(args.time);
    const std::vector<ShownLine> shown = LensLinesOverlay::showLines(_analysis->getLines(), args.time, view, args.pixelScale);
    switch ( _analysis->getTool() ) {
    case LensAnalysis::eToolSelect:
        _penDownTrapped = penDownSelect(args, shown);
        break;
    case LensAnalysis::eToolAddLine:
        _penDownTrapped = penDownAddLine(args, shown);
        break;
    case LensAnalysis::eToolAddPoint: {
        const Hit h = hit(shown, args);
        Lines base = _analysis->getLines();
        // not on a point: the line has one there
        if ( (h.segment < 0) || !LensLinesOverlay::insertPoint(h, view, _pen, &base) ) {
            break;
        }
        _analysis->clearSelection();
        startEdit("Insert a point", std::move(base), view, /*changed=*/ true);
        _edit.moving[h.line][h.segment + 1] = true;
        _penDownTrapped = true;
        break;
    }
    case LensAnalysis::eToolRemovePoint: {
        const Hit h = hit(shown, args);
        if ( !h.valid() ) {
            break;
        }
        Lines base = _analysis->getLines();
        Selection removed = LensLinesOverlay::emptySelection(base);
        LensLinesOverlay::select(&removed, h, true);
        LensLinesOverlay::removePoints(removed, &base);
        _analysis->clearSelection();
        startEdit("Remove a point", std::move(base), view, /*changed=*/ true);
        _penDownTrapped = true;
        break;
    }
    }
    _hover = Hit(); // until the next motion: the lines may have changed
    if (_penDownTrapped) {
        _effect->redrawOverlays();
    }

    return _penDownTrapped;
}

// The end of an edit, unless the lines have changed since its pen down
void
LensAnalysisInteract::commit(double time)
{
    const auto samePoints = [](const Line& a, const Line& b) {
        return a.time == b.time && std::equal( a.points.begin(), a.points.end(), b.points.begin(), b.points.end(),
                                               [](const OfxPointD& p, const OfxPointD& q) { return p.x == q.x && p.y == q.y; } );
    };
    const Lines& lines = _analysis->getLines();

    if ( !std::equal(lines.begin(), lines.end(), _edit.before.begin(), _edit.before.end(), samePoints) ) {
        return;
    }
    if (_edit.changed) {
        _analysis->setLines(_edit.undoName, _edit.lines);
        _analysis->setDrawing(_edit.drawing);
    } else if ( _edit.click.valid() ) {
        // at the pen up: the pen down may have started a move of the whole selection
        _analysis->clearSelection();
        LensLinesOverlay::select(&_analysis->selection(time), _edit.click, true);
    }
}

bool
LensAnalysisInteract::penUp(const PenArgs &args)
{
    const bool trapped = _penDownTrapped;

    _penDownTrapped = false;
    if (!trapped) {
        _pen = args.penPosition;

        return GeneratorInteract::penUp(args);
    }
    movePen(args);
    const bool editing = (_state == eStateEditing);
    _state = eStateIdle;
    if (editing) {
        commit(args.time);
    }
    _effect->redrawOverlays();
    if ( !_refusal.empty() ) {
        const std::string refusal = _refusal;
        _refusal.clear();
        _effect->sendMessage(Message::eMessageError, "", refusal);
    }

    return true;
}

// Cancels an edit or a marquee, whose pen up is still to come
void
LensAnalysisInteract::cancel(double time)
{
    if ( (_state == eStateMarquee) && LensLinesOverlay::fits( _marqueeBase, _analysis->getLines() ) ) {
        _analysis->selection(time) = _marqueeBase;
    }
    _state = eStateIdle;
    _effect->redrawOverlays();
}

// Delete: the last point of the line being drawn, else the selected points. false if there is none.
bool
LensAnalysisInteract::deletePoints(double time)
{
    Lines lines = _analysis->getLines();
    const int drawing = _analysis->getDrawing(time);

    if (drawing >= 0) {
        std::vector<OfxPointD>& points = lines[drawing].points;
        points.pop_back();
        const bool empty = points.empty();
        if (empty) {
            lines.erase(lines.begin() + drawing);
        }
        _analysis->setLines("Remove the last point", lines);
        _analysis->setDrawing(empty ? -1 : drawing);

        return true;
    }
    if ( LensLinesOverlay::isEmpty( _analysis->selection(time) ) ) {
        return false;
    }
    LensLinesOverlay::removePoints(_analysis->selection(time), &lines);
    _analysis->setLines("Delete points of lines", lines);
    _analysis->clearSelection();

    return true;
}

bool
LensAnalysisInteract::keyDown(const KeyArgs &args)
{
    GeneratorInteract::keyDown(args); // the modifiers, which are not caught
    if ( !_analysis->isShown() ) {
        return false;
    }
    const bool drawing = _analysis->getDrawing(args.time) >= 0;
    bool caught = false;
    switch (args.keySymbol) {
    case kOfxKey_Escape:
        if (_state != eStateIdle) {
            cancel(args.time);

            return true;
        }
        [[fallthrough]];
    case kOfxKey_Return:
    case kOfxKey_KP_Enter:
        if ( drawing && (_state == eStateIdle) ) {
            _analysis->setDrawing(-1);
            caught = true;
        }
        break;
    case kOfxKey_BackSpace:
    case kOfxKey_Delete:
    case kOfxKey_KP_Delete:
        caught = (_state == eStateIdle) && deletePoints(args.time);
        break;
    case kOfxKey_a:
    case kOfxKey_A:
        // Cmd is Control or Meta, depending on the host
        if ( (_state == eStateIdle) && (_analysis->getTool() == LensAnalysis::eToolSelect) && ( _effect->isControlDown() || _effect->isMetaDown() ) ) {
            const Lines& lines = _analysis->getLines();
            Selection& selection = _analysis->selection(args.time);
            for (std::size_t l = 0; l < lines.size(); ++l) {
                if ( LensLinesOverlay::isOnFrame(lines[l].time, args.time) ) {
                    selection[l].assign(selection[l].size(), true);
                    caught = true;
                }
            }
        }
        break;
    default:
        break;
    }
    if (caught) {
        _hover = Hit(); // the lines may have changed
        _effect->redrawOverlays();
    }

    return caught;
}

// The host may never send the pen up of a drag
void
LensAnalysisInteract::loseFocus(const FocusArgs &args)
{
    GeneratorInteract::loseFocus(args);
    if (_state != eStateIdle) {
        cancel(args.time);
    }
    if (_penInside) {
        _penInside = false;
        _hover = Hit();
        _effect->redrawOverlays();
    }
}

class LensAnalysisOverlayDescriptor
    : public DefaultEffectOverlayDescriptorV2<LensAnalysisOverlayDescriptor, LensAnalysisInteract>
{
};
} // namespace

////////////////////////////////////////////////////////////////////////////////
// the description

void
LensAnalysis::describeOverlay(ImageEffectDescriptor &desc)
{
    ofxsSetOverlayInteractDescriptorV2(desc, new LensAnalysisOverlayDescriptor); // V2, and V1 with OpenGL (hasOpenGLDraw)
}

static void
defineButton(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint)
{
    PushButtonParamDescriptor* param = desc.definePushButtonParam(name);

    param->setLabelAndHint(label, hint);
    if (page) {
        page->addChild(*param);
    }
}

static void
defineBoolean(ImageEffectDescriptor &desc,
              PageParamDescriptor* page,
              const char* name,
              const char* label,
              const char* hint)
{
    BooleanParamDescriptor* param = desc.defineBooleanParam(name);

    param->setLabelAndHint(label, hint);
    param->setDefault(true);
    param->setAnimates(false);
    param->setEvaluateOnChange(false);
    if (page) {
        page->addChild(*param);
    }
}

static DoubleParamDescriptor*
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint,
             double defaultValue,
             double sliderMax)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);

    param->setLabelAndHint(label, hint);
    param->setRange(0., DBL_MAX);
    param->setDisplayRange(0., sliderMax);
    param->setDefault(defaultValue);
    param->setAnimates(false);
    param->setEvaluateOnChange(false);
    if (page) {
        page->addChild(*param);
    }

    return param;
}

// Natron shows these above the viewer too. The row ends with a button, as Natron loses the label of the last param of a
// row. Natron 2.5 repeats the first param of the list instead of showing the others: it gets that one alone.
static void
describeViewerToolbar(ImageEffectDescriptor &desc)
{
#ifdef OFX_EXTENSIONS_NATRON
    const ImageEffectHostDescription& host = *getImageEffectHostDescription();
    if (!host.isNatron) {
        return;
    }
    const bool firstOnly = (host.versionMajor < 2) || ( (host.versionMajor == 2) && (host.versionMinor < 6) );
    const char* const items[3][2] = { {kParamAnalysisTool, "Tool"}, {kParamAnalysisShow, "Show Lines"}, {kParamAnalysisSolve, ""} };
    for (int i = 0; i < (firstOnly ? 1 : 3); ++i) {
        ParamDescriptor* param = desc.getParamDescriptor(items[i][0]);
        assert(param);
        param->setInViewportLabel(items[i][1]);
        param->getPropertySet().propSetInt(kNatronOfxParamPropInViewerContextLayoutHint, kNatronOfxParamPropInViewerContextLayoutHintNormal, false);
        param->getPropertySet().propSetInt(kNatronOfxParamPropInViewerContextLayoutPadWidth, 10, false);
        desc.addInViewportParam(items[i][0]);
    }
    // the host's selection rectangle: only on Natron, as other hosts would show or save this param
    IntParamDescriptor* param = desc.defineIntParam(kNatronOfxParamSelectionRectangleState);
    param->setDefault(0);
    param->setRange(0, 2);
    param->setDisplayRange(0, 2);
    param->setIsSecret(true);
    param->setAnimates(false);
    param->setEvaluateOnChange(false);
    param->setIsPersistent(false);
    param->setCanUndo(false);
#else
    (void)desc;
#endif
}

void
LensAnalysis::describeInContext(ImageEffectDescriptor &desc)
{
    PageParamDescriptor* page = desc.definePageParam(kPageAnalysis);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamAnalysisTool);
        param->setLabelAndHint(kParamAnalysisToolLabel);
        assert(param->getNOptions() == eToolSelect);
        param->appendOption(kParamAnalysisToolOptionSelect);
        assert(param->getNOptions() == eToolAddLine);
        param->appendOption(kParamAnalysisToolOptionAddLine);
        assert(param->getNOptions() == eToolAddPoint);
        param->appendOption(kParamAnalysisToolOptionAddPoint);
        assert(param->getNOptions() == eToolRemovePoint);
        param->appendOption(kParamAnalysisToolOptionRemovePoint);
        param->setDefault(eToolSelect);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    defineBoolean(desc, page, kParamAnalysisShow, kParamAnalysisShowLabel);
    defineButton(desc, page, kParamAnalysisClearFrame, kParamAnalysisClearFrameLabel);
    defineButton(desc, page, kParamAnalysisClearAll, kParamAnalysisClearAllLabel);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamAnalysisChart);
        param->setLabelAndHint(kParamAnalysisChartLabel);
        assert( param->getNOptions() == static_cast<int>(LensChart::Type::eCheckerboard) );
        param->appendOption(kParamAnalysisChartOptionCheckerboard);
        assert( param->getNOptions() == static_cast<int>(LensChart::Type::eDots) );
        param->appendOption(kParamAnalysisChartOptionDots);
        assert( param->getNOptions() == static_cast<int>(LensChart::Type::eLines) );
        param->appendOption(kParamAnalysisChartOptionLines);
        param->setDefault( static_cast<int>(LensChart::Type::eCheckerboard) );
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    defineDouble(desc, page, kParamAnalysisSpacing, kParamAnalysisSpacingLabel, kParamAnalysisSpacingDefault, kParamAnalysisSpacingSliderMax);
    defineDouble(desc, page, kParamAnalysisSensitivity, kParamAnalysisSensitivityLabel, kParamAnalysisSensitivityDefault, 1.)->setRange(0., 1.);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamAnalysisFrames);
        param->setLabelAndHint(kParamAnalysisFramesLabel);
        assert(param->getNOptions() == eFramesCurrent);
        param->appendOption(kParamAnalysisFramesOptionCurrent);
        assert(param->getNOptions() == eFramesStep);
        param->appendOption(kParamAnalysisFramesOptionStep);
        param->setDefault(eFramesCurrent);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamAnalysisFrameStep);
        param->setLabelAndHint(kParamAnalysisFrameStepLabel);
        param->setRange(1, INT_MAX);
        param->setDisplayRange(1, kParamAnalysisFrameStepSliderMax);
        param->setDefault(kParamAnalysisFrameStepDefault);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    defineButton(desc, page, kParamAnalysisDetect, kParamAnalysisDetectLabel);
    defineButton(desc, page, kParamAnalysisFindLines, kParamAnalysisFindLinesLabel);
    defineButton(desc, page, kParamAnalysisSnap, kParamAnalysisSnapLabel);
    defineBoolean(desc, page, kParamAnalysisSolveCenter, kParamAnalysisSolveCenterLabel);
    defineButton(desc, page, kParamAnalysisSolve, kParamAnalysisSolveLabel);
    defineButton(desc, page, kParamAnalysisReject, kParamAnalysisRejectLabel);
    defineDouble(desc, page, kParamAnalysisThreshold, kParamAnalysisThresholdLabel, kParamAnalysisThresholdDefault, kParamAnalysisThresholdSliderMax);
    defineButton(desc, page, kParamAnalysisReset, kParamAnalysisResetLabel);
    defineDouble(desc, page, kParamAnalysisError, kParamAnalysisErrorLabel, 0., kParamAnalysisThresholdSliderMax)->setEnabled(false); // read-only
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamAnalysisResult);
        param->setLabelAndHint(kParamAnalysisResultLabel);
        // Some hosts don't show the changes of a label, or don't save them (README-hosts.txt): there, a field that the
        // user can't edit
        const bool isNatron = getImageEffectHostDescription()->isNatron;
        param->setStringType(isNatron ? eStringTypeLabel : eStringTypeSingleLine);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        param->setEnabled(isNatron); // Natron draws a disabled label in black, which is hard to read
        if (page) {
            page->addChild(*param);
        }
    }
    hiDPIDescribeParams(desc, nullptr, page);
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamAnalysisLines);
        param->setLabelAndHint(kParamAnalysisLinesLabel);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        param->setIsSecretAndDisabled(true);
        if (page) {
            page->addChild(*param);
        }
    }
    describeViewerToolbar(desc);
}
