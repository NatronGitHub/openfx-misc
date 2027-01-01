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
 * LensDistortion's analysis: its parameters, its buttons and its viewer overlay. The user draws lines over things that
 * are straight in the scene, and Snap to Edge moves their points to the edges, or Detect and Find Lines find them in the
 * image. Solve finds the coefficients that straighten them (Distortion.md, "Analysis"). The renders don't use it: they
 * read the coefficients.
 */

#ifndef openfx_misc_Distortion_LensAnalysis_h
#define openfx_misc_Distortion_LensAnalysis_h

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"

#include "DistortionModel.h"
#include "LensLines.h"
#include "LensLinesOverlay.h"
#include "LensModels.h"
#include "LensSolve.h"

class LensAnalysis;

// What the analysis needs from the plug-in
class LensAnalysisEffect
{
public:
    virtual ~LensAnalysisEffect() = default;

    // null in the versions without an analysis
    virtual LensAnalysis* getLensAnalysis() const = 0;

    // The chosen model. The analysis reads and sets its parameters by their names (LensModels::parameters())
    virtual LensModels::Model getLensModel() const = 0;

    // Its format at a render scale of 1, in pixels, and the pixel aspect ratio: pixels are the canonical coordinates with
    // x divided by it
    virtual OfxRectD getLensFormat(double time, double* par) = 0;

    // Whether the output is the corrected image
    virtual bool isLensUndistorted(double time) const = 0;

    // The clip that Detect, Find Lines and Snap to Edge read: null if it isn't connected
    virtual OFX::Clip* getLensSource() const = 0;
};

class LensAnalysis
{
public:
    enum ToolEnum
    {
        eToolSelect = 0,
        eToolAddLine,
        eToolAddPoint,
        eToolRemovePoint,
    };

    // Describes the Analysis page and the overlay's parameters
    static void describeInContext(OFX::ImageEffectDescriptor &desc);
    static void describeOverlay(OFX::ImageEffectDescriptor &desc);

    // effect and plugin are the same object, which owns this one
    LensAnalysis(OFX::ImageEffect& effect, LensAnalysisEffect& plugin);

    // Returns whether the parameter is one of the analysis
    bool changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName);

    // Enables the buttons that can be used
    void updateEnabled();

    // For the overlay:

    bool isShown() const { return _show->getValue(); }
    ToolEnum getTool() const;
    double getThreshold() const { return _threshold->getValue(); }

    // Whether Solve has run since Reset, even if it found no valid correction: the lines are shown with their errors
    bool isSolved() const;

    // The lines of all the frames. None if their text is damaged or comes from a later version
    const LensLines::Lines& getLines();
    LensLines::ParseStatus getStatus();

    // The error of each line with the current coefficients, in pixels: -1 with fewer than three points, and
    // infinity where the model folds the image
    std::vector<double> getErrors(const LensLines::Lines& lines, double time) const;

    LensLinesOverlay::View getView(double time) const;

    // Replaces the lines, in one undo step
    void setLines(const std::string& undoName, const LensLines::Lines& lines);

    // The selected points, none of which is on another frame than that of time: the user wouldn't see them
    LensLinesOverlay::Selection& selection(double time);
    void clearSelection();

    // The index of the line being drawn at time, if its tool is still chosen, else -1. Its next point goes at its end
    int getDrawing(double time);
    void setDrawing(int line) { _drawing = line; }

    bool hostDrawsSelectionRectangle() const { return _selectionRectangleState != nullptr; }

private:
    std::vector<double> getValues(LensModels::Model model, double time) const;
    void setCoefficients(LensModels::Model model, const std::vector<std::size_t>& indices, const std::vector<double>& values);
    std::unique_ptr<OFX::DistortionModel> newModel(double time, double* par) const;
    void readLines();
    void selectionRectangleChanged(double time);
    std::vector<LensSolve::Polyline> toPixels(const LensLines::Lines& lines, double par) const;
    std::string getProblemWithText();
    std::string getProblemWithSource() const;
    // What Solve needs besides the lines, and what it found
    struct Solving
    {
        LensModels::Model model;
        std::vector<std::size_t> indices; // of the parameters that are solved
        LensSolve::Problem problem; // from the current values
        double par;
        std::vector<LensSolve::Polyline> polylines;
        LensSolve::Solution solution;
    };

    Solving newSolving(double time) const;
    void applySolution(const LensLines::Lines& lines, const Solving& solving, std::vector<std::string> sentences);
    void solve(double time);
    std::vector<double> framesToRead(OFX::Clip& source, double time);
    LensLines::Lines linesBesides(const std::vector<double>& frames);
    void linesReplaced();
    void detect(double time, const OfxPointD& renderScale);
    void findLines(double time, const OfxPointD& renderScale);
    void snapToEdge(double time, const OfxPointD& renderScale);
    void reject(double time);
    void reset();

    OFX::ImageEffect& _effect;
    LensAnalysisEffect& _plugin;
    OFX::ChoiceParam* _tool;
    OFX::BooleanParam* _show;
    OFX::PushButtonParam* _clearFrame;
    OFX::PushButtonParam* _clearAll;
    OFX::ChoiceParam* _chart;
    OFX::DoubleParam* _spacing;
    OFX::DoubleParam* _sensitivity;
    OFX::ChoiceParam* _frames;
    OFX::IntParam* _frameStep;
    OFX::PushButtonParam* _detect;
    OFX::PushButtonParam* _findLines;
    OFX::PushButtonParam* _snap;
    OFX::BooleanParam* _solveCenter;
    OFX::PushButtonParam* _solve;
    OFX::PushButtonParam* _reject;
    OFX::DoubleParam* _threshold;
    OFX::PushButtonParam* _reset;
    OFX::DoubleParam* _error;
    OFX::StringParam* _result;
    OFX::StringParam* _linesText;
    OFX::IntParam* _selectionRectangleState = nullptr; // Natron's, else null
    int _selectionRectangleLastState = 0;
    LensLinesOverlay::Selection _selectionBase; // the selection when the host's rectangle started

    // the lines, as _linesText had them when they were last read
    std::string _text;
    LensLines::ParseStatus _status = LensLines::ParseStatus::eOk;
    LensLines::Lines _lines;
    LensLinesOverlay::Selection _selection;
    int _drawing = -1; // see getDrawing()
};

#endif // openfx_misc_Distortion_LensAnalysis_h
