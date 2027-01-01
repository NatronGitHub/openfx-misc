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

// functional_lensdistortion_overlay_{drawsuite,natron,opengl}: the lines of LensDistortion's analysis, drawn and edited as
// in a host's viewer, and its buttons, on the host of tests/common/OverlayHost.h. LensDistortion is loaded from the build
// tree.
//
// Usage: functional_lensdistortion_overlay_host PLUGIN_DIRECTORY drawsuite|natron|opengl
// - drawsuite: a host without a selection rectangle: the tools, the keys and the selection, the undo steps, Solve, Reject
//   and Reset with a pixel aspect ratio and an offset of the format, Detect and Find Lines, the corrected image, and what is
//   refused;
// - natron: a host that draws the selection rectangle and has a viewer toolbar;
// - opengl: a host named DaVinciResolve, with no DrawSuite, and no OpenGL context current: nothing is drawn, the pen
//   works, and Detect and Find Lines refuse to read the image.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "tests/common/OverlayHost.h"

#include "Distortion/DistortionModel.h"
#include "Distortion/LensLines.h"

namespace {
using LensLines::Line;
using LensLines::Lines;
using OverlayHost::Effect;
using OverlayHost::is;
using OverlayHost::Overlay;
using OverlayHost::Plugin;
using SxCheck::check;

enum ToolEnum
{
    eToolSelect = 0,
    eToolAddLine,
    eToolAddPoint,
    eToolRemovePoint,
};

constexpr int kDirectionDistort = 0;

struct Session
    : public OverlayHost::Session<Effect>
{
    using OverlayHost::Session<Effect>::Session;

    void tool(ToolEnum t) const
    {
        const char* const ids[] = {"select", "addLine", "addPoint", "removePoint"};
        choose("analysisTool", t, ids[t]);
    }

    Lines lines() const
    {
        Lines l;
        check(LensLines::parse(text("analysisLines"), &l) == LensLines::ParseStatus::eOk, "the text of the lines");

        return l;
    }

    // as a script or the host's undo does it
    void setLines(const std::string& v) const
    {
        param<MyHost::MyStringInstance>("analysisLines").set( v.c_str() );
        changed("analysisLines");
    }

    void setLines(const Lines& l) const { setLines( LensLines::format(l) ); }

    void press(const char* button) const { changed(button); }
    bool enabled(const char* name) const { return effect->getParam(name)->getEnabled(); }

    void set(const std::string& name, double v) const { param<MyHost::MyDoubleInstance>(name).set(v); changed(name); }
    using OverlayHost::Session<Effect>::set;

    // Runs an action of the user, which is one undo step: one edit block, with all its changes in it
    template <class Action>
    void step(const std::string& what, const Action& action) const
    {
        effect->blocks = effect->changes = effect->changesOutOfBlock = 0;
        action();
        check(effect->blocks == 1 && effect->changes > 0 && effect->changesOutOfBlock == 0, what + " is one undo step");
    }

    // and one that changes no parameter
    template <class Action>
    void noStep(const std::string& what, const Action& action) const
    {
        effect->blocks = effect->changes = 0;
        action();
        check(effect->blocks == 0 && effect->changes == 0, what + " changes nothing");
    }
};

// the points drawn in the colours of the lines
int whitePoints(const Overlay& o) { return o.count(1.f, 1.f, 1.f); }
int greenPoints(const Overlay& o) { return o.count(0.2f, 1.f, 0.2f); }
int redPoints(const Overlay& o) { return o.count(1.f, 0.2f, 0.2f); }
int selectedPoints(const Overlay& o) { return o.count(1.f, 1.f, 0.f); }

bool
hasPoints(const Line& line,
          const std::vector<OfxPointD>& points)
{
    return line.points.size() == points.size() &&
           std::equal( points.begin(), points.end(), line.points.begin(), [](const OfxPointD& p, const OfxPointD& q) {
        return std::fabs(p.x - q.x) < 2e-3 && std::fabs(p.y - q.y) < 2e-3; // the text has 3 decimals
    } );
}

// Two horizontal lines on the frame 1 and one on the frame 2
Lines
someLines()
{
    Lines lines(3);
    lines[0].time = lines[1].time = 1.;
    lines[2].time = 2.;
    lines[0].points = { {100., 100.}, {200., 100.}, {300., 100.} };
    lines[1].points = { {100., 300.}, {200., 300.}, {300., 300.} };
    lines[2].points = { {500., 100.}, {500., 200.}, {500., 300.} };

    return lines;
}

// Add Line: each click is an undo step, a line ends with a key, and the undo of a click goes on with the line
void
testAddLine(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    s.tool(eToolAddLine);
    o.draw();
    check(o.primitives.empty(), "nothing is drawn without lines");
    s.step("the first point of a line", [&] { o.click(100., 100.); });
    s.step("the second one", [&] { o.click(200., 110.); });
    const std::string two = s.text("analysisLines");
    s.step("the third one, moved before the pen up,", [&] { o.drag(300., 100., 5., 10.); });
    check(s.lines().size() == 1 && s.lines()[0].time == 1. && hasPoints(s.lines()[0], { {100., 100.}, {200., 110.}, {305., 110.} }), "a line of three points, on its frame");
    o.motion(400., 200.);
    o.draw();
    check(whitePoints(o) == 3 && o.count(kOfxDrawPrimitiveLineStrip) == 2, "is drawn in white before a solve");
    check(o.count(kOfxDrawPrimitiveLines) == 1, "with a segment to the pen");
    s.noStep("the second click of a double click", [&] { o.click(306., 110.); });

    s.setLines(two); // the host's undo of the third click
    s.step("a click after an undo", [&] { o.click(310., 120.); });
    check(s.lines().size() == 1 && hasPoints(s.lines()[0], { {100., 100.}, {200., 110.}, {310., 120.} }), "goes on with the line");
    s.step("Backspace", [&] { check(o.key(kOfxKey_BackSpace), "is caught"); });
    check(s.text("analysisLines") == two, "and removes the last point");
    s.noStep("Enter", [&] { check(o.key(kOfxKey_Return), "is caught"); });
    o.draw();
    check(o.count(kOfxDrawPrimitiveLines) == 0, "and ends the line");
    check(!o.key(kOfxKey_Return), "Enter without a line being drawn is left to the host");

    o.time = 3.;
    s.step("a click on another frame", [&] { o.click(100., 100.); });
    check(s.lines().size() == 2 && s.lines()[1].time == 3., "starts a line there");
    o.time = 1.;
    s.tool(eToolAddLine); // ends the line
    s.step("a click elsewhere", [&] { o.click(400., 400.); });
    check(s.lines().size() == 3, "starts a line");
    s.step("Backspace on its only point", [&] { o.key(kOfxKey_BackSpace); });
    check(s.lines().size() == 2, "deletes it");
}

// Add Line on an end of a line starts another line there, with a point of its own: an edit of one line leaves the other
void
testSharedPoint(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    const std::vector<OfxPointD> first = someLines()[0].points;
    const auto isFirstKept = [&] { return hasPoints(s.lines()[0], first); };

    s.setLines( Lines( 1, someLines()[0]) );
    s.tool(eToolAddLine);
    s.step("a click near the last point of a line", [&] { o.click(303., 98.); });
    check(s.lines().size() == 2 && hasPoints(s.lines()[1], { {300., 100.} }) && isFirstKept(), "starts a line, exactly there");
    s.noStep("the second click of a double click", [&] { o.click(303., 98.); });
    s.step("the next click", [&] { o.click(310., 200.); });
    const std::string two = s.text("analysisLines");
    s.step("and the next one", [&] { o.click(320., 300.); });
    s.setLines(two); // the host's undo
    s.step("a click after an undo", [&] { o.click(330., 300.); });
    check(hasPoints(s.lines()[1], { {300., 100.}, {310., 200.}, {330., 300.} }) && isFirstKept(), "goes on with the new line");
    s.noStep("Escape", [&] { check(o.escape(), "is caught"); });
    s.step("a drag from the first point of a line", [&] { o.drag(100., 100., 2., 30.); });
    check(s.lines().size() == 3 && hasPoints(s.lines()[2], { {100., 100.} }) && isFirstKept(), "starts a line there too, and its point doesn't follow the pen");
    s.step("Backspace", [&] { o.key(kOfxKey_BackSpace); });
    check(s.lines().size() == 2 && isFirstKept(), "removes that point alone");
    s.step("a click in the middle of a line", [&] { o.click(202., 101.); });
    check(s.lines().size() == 3 && hasPoints(s.lines()[2], { {202., 101.} }), "starts a line under the pen");
    o.key(kOfxKey_BackSpace);

    // a line left with one point on the end of the other, which hides it: by Enter after the first click, and by an undo
    // after Enter. No second one is added there, and the other line is never the one that goes on or that is deleted
    const std::string drawn = s.text("analysisLines");
    for (const bool byUndo : {false, true}) {
        const std::string id = byUndo ? "a line left with one point by an undo: " : "a line ended after one point: ";
        const auto leaveOnePoint = [&] {
            s.setLines( Lines( 1, someLines()[0]) );
            s.tool(eToolAddLine);
            o.click(300., 100.);
            const std::string one = s.text("analysisLines");
            if (byUndo) {
                o.click(310., 200.);
            }
            o.key(kOfxKey_Return);
            if (byUndo) {
                s.setLines(one);
            }
        };
        leaveOnePoint();
        s.noStep(id + "a click there", [&] { o.click(301., 99.); });
        s.noStep(id + "a second click there", [&] { o.click(301., 99.); });
        s.step(id + "the next click", [&] { o.click(320., 200.); });
        check(s.lines().size() == 2 && hasPoints(s.lines()[1], { {300., 100.}, {320., 200.} }) && isFirstKept(), id + "goes on with it: " + s.text("analysisLines"));
        leaveOnePoint();
        s.tool(eToolRemovePoint);
        s.step(id + "Remove Point", [&] { o.click(300., 100.); });
        check(s.lines().size() == 1 && isFirstKept(), id + "deletes it alone");
        leaveOnePoint();
        s.tool(eToolSelect);
        o.click(300., 100.);
        s.step(id + "Select and Delete", [&] { o.key(kOfxKey_Delete); });
        check(s.lines().size() == 1 && isFirstKept(), id + "deletes it alone");
    }
    // the end of a line that is drawn up to such a point
    s.setLines("1 F 1 H 1 300 100");
    s.tool(eToolAddLine);
    o.click(100., 300.);
    o.click(300., 100.);
    s.noStep("the second click of a double click on a point of a line of one", [&] { o.click(300., 100.); });
    s.setLines(drawn);

    // the pen takes the point of the line that is selected
    s.tool(eToolSelect);
    const Lines lines = s.lines();
    o.click(320., 250.); // the second line
    s.noStep("a click on the shared point", [&] { o.click(300., 100.); });
    o.draw();
    check(selectedPoints(o) == 1, "selects one point");
    s.step("a drag of it", [&] { o.drag(300., 100., 0., -20.); });
    check(hasPoints(s.lines()[1], { {300., 80.}, {310., 200.}, {330., 300.} }) && isFirstKept(), "moves that of the selected line, alone");
    s.setLines(lines);
    o.click(150., 100.); // the first line
    o.click(300., 100.);
    o.motion(600., 600.); // the point under the pen is larger
    o.draw();
    const auto lastPoint = std::find_if(o.primitives.rbegin(), o.primitives.rend(), [](const Overlay::Primitive& p) { return p.type == kOfxDrawPrimitiveRectangle; });
    check(selectedPoints(o) == 1 && lastPoint != o.primitives.rend() && lastPoint->colour.g == 1.f && lastPoint->colour.b == 0.f, "the selected point is drawn over the other one");
    s.step("Delete", [&] { o.key(kOfxKey_Delete); });
    check(hasPoints(s.lines()[0], { {100., 100.}, {200., 100.} }) && hasPoints(s.lines()[1], lines[1].points), "deletes that of the selected line, alone");

    // to make a line longer: a point near its end, then a drag of the end
    s.setLines( Lines( 1, someLines()[0]) );
    s.tool(eToolAddPoint);
    s.step("Add Point", [&] { o.click(285., 100.); });
    s.tool(eToolSelect);
    s.step("a drag of the end", [&] { o.drag(300., 100., 100., 5.); });
    check(hasPoints(s.lines()[0], { {100., 100.}, {200., 100.}, {285., 100.}, {400., 105.} }), "makes the line longer, with one more point");
}

// Select: points, whole lines, the marquee, the drags and the keys
void
testSelect(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    check(!o.down(400., 400.), "a pen down on a frame without lines is left to the host");
    o.up(400., 400.);
    s.setLines( someLines() );
    s.noStep("a click on a point", [&] { o.click(200., 100.); });
    o.draw();
    check(selectedPoints(o) == 1 && whitePoints(o) == 5, "selects it, and the lines of the frame are drawn");
    s.noStep("a click on a line", [&] { o.click(150., 300.); });
    o.draw();
    check(selectedPoints(o) == 3, "selects its points, alone");
    o.shift = true;
    s.noStep("Shift and a click on a point", [&] { o.click(100., 100.); });
    o.shift = false;
    o.draw();
    check(selectedPoints(o) == 4, "adds it");
    s.step("a drag of the selection", [&] { o.drag(200., 300., 10., -20.); });
    check(hasPoints(s.lines()[0], { {110., 80.}, {200., 100.}, {300., 100.} }) && hasPoints(s.lines()[1], { {110., 280.}, {210., 280.}, {310., 280.} }), "moves all its points");
    s.noStep("Escape during a drag", [&] {
        o.down(210., 280.);
        o.motion(250., 250.);
        check(o.escape(), "is caught");
        o.up(250., 250.);
    });
    s.noStep("a marquee", [&] { o.drag(190., 90., 200., 20.); });
    o.draw();
    check(selectedPoints(o) == 2, "selects the points inside it");
    s.step("Delete", [&] { check(o.key(kOfxKey_Delete), "is caught"); });
    check(s.lines().size() == 2 && s.lines()[0].points.size() == 3, "a line left with one point is deleted");
    check(!o.key(kOfxKey_Delete), "Delete without a selection is left to the host");
    o.control = true;
    check(o.key(kOfxKey_a), "Control-A is caught");
    o.control = false;
    o.draw();
    check(selectedPoints(o) == 3, "and selects the lines of the frame");
    s.step("Delete", [&] { o.key(kOfxKey_BackSpace); });
    check(s.lines().size() == 1 && s.lines()[0].time == 2., "leaves the line of the other frame");

    // a selection doesn't go to another frame, where the user wouldn't see what an edit changes
    const auto samePoints = [](const Line& a, const Line& b) { return hasPoints(a, b.points); };
    s.setLines( someLines() );
    o.click(200., 100.);
    o.time = 2.;
    s.noStep("Delete on another frame than the selected point", [&] { check(!o.key(kOfxKey_Delete), "is left to the host"); });
    o.time = 1.;
    o.click(150., 300.);
    o.time = 2.;
    o.shift = true;
    s.step("Shift and a drag on another frame than the selected line", [&] { o.drag(500., 200., 10., 0.); });
    o.shift = false;
    o.time = 1.;
    const Lines after = s.lines();
    check(after.size() == 3 && samePoints(after[0], someLines()[0]) && samePoints(after[1], someLines()[1]) &&
          hasPoints(after[2], { {500., 100.}, {510., 200.}, {500., 300.} }), "moves the point of that frame, alone");
    o.draw();
    check(selectedPoints(o) == 0, "and nothing is selected any more on the first frame");

    // hidden lines don't take the pen
    s.setLines( someLines() );
    s.set("analysisShow", false);
    check(!o.down(200., 100.), "Show Lines off: the pen is left to the host");
    o.up(200., 100.);
    o.draw();
    check(o.primitives.empty(), "and nothing is drawn");
}

// Add Point and Remove Point
void
testPointTools(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    s.setLines( someLines() );
    s.tool(eToolAddPoint);
    s.step("Add Point", [&] { o.drag(150., 101., 0., 9.); });
    check(hasPoints(s.lines()[0], { {100., 100.}, {150., 110.}, {200., 100.}, {300., 100.} }), "inserts a point in the segment, where the pen goes up");
    s.tool(eToolRemovePoint);
    s.step("Remove Point", [&] { o.click(200., 100.); });
    check(hasPoints(s.lines()[0], { {100., 100.}, {150., 110.}, {300., 100.} }), "deletes the point");
    s.step("Clear Frame", [&] { s.press("analysisClearFrame"); });
    check(s.lines().size() == 1 && s.lines()[0].time == 2., "deletes the lines of the frame");
    s.noStep("Clear Frame without lines on it", [&] { s.press("analysisClearFrame"); });
    s.step("Clear All", [&] { s.press("analysisClearAll"); });
    check(s.text("analysisLines").empty(), "deletes all of them");
}

// The host doesn't render again when the lines or the other parameters of the analysis change
void
testEvaluate(Plugin* plugin)
{
    Session s(plugin);

    int count = 0;
    for ( const auto& p : s.effect->getParams() ) {
        const OFX::Host::Property::Set& props = p.second->getProperties();
        if (p.first.compare(0, 8, "analysis") == 0 && p.second->getType() != kOfxParamTypePushButton) {
            check(props.getIntProperty(kOfxParamPropEvaluateOnChange) == 0, p.first + " doesn't change the render");
            ++count;
        }
    }
    check(count == 12, "the parameters of the analysis");
}

// Straight lines of the scene, as a lens with k1, k2 and a center distorts them, over the format of the effect,
// or over a part of it from its corner
Lines
distortedLines(const Session& s,
               const OFX::DistortionModelNukeParams& params,
               double part = 1.)
{
    const double par = s.effect->getProjectPixelAspectRatio();
    const OfxPointD& o = s.effect->formatOrigin;
    const OfxPointD& size = s.effect->format;
    const OFX::DistortionModelNuke model({o.x / par, o.y, (o.x + size.x) / par, o.y + size.y}, par, params);
    Lines lines;
    // near the four edges, and one oblique
    const double ends[5][4] = { {0.1, 0.1, 0.9, 0.12}, {0.1, 0.9, 0.9, 0.88}, {0.08, 0.1, 0.1, 0.9}, {0.92, 0.1, 0.9, 0.9}, {0.1, 0.3, 0.8, 0.9} };
    for (const double* e : ends) {
        Line line;
        line.time = 1. + lines.size() % 2;
        for (int i = 0; i <= 6; ++i) {
            const double t = i / 6.;
            OfxPointD d;
            check(model.distortConverged( (o.x + part * size.x * (e[0] + t * (e[2] - e[0])) ) / par, o.y + part * size.y * (e[1] + t * (e[3] - e[1])), &d.x, &d.y ),
                  "the lens shows this point");
            line.points.push_back({d.x * par, d.y});
        }
        lines.push_back(line);
    }

    return lines;
}

// Solve finds the lens that distorted the lines, with a pixel aspect ratio that isn't 1 and a format that doesn't start
// at 0: the points are canonical and the lens is in pixels of the format. Then the undo, a bad line, Reject and Reset.
void
testSolve(Plugin* plugin)
{
    OFX::DistortionModelNukeParams lens;
    lens.k1 = 0.05;
    lens.k2 = 0.01;
    lens.cx = 0.04;
    lens.cy = -0.03;
    for (const double par : {1., 2.}) {
        Session s(plugin);
        Overlay& o = *s.overlay;
        s.effect->setPixelAspectRatio(par);
        s.effect->formatOrigin = {200., -100.};
        s.choose("direction", kDirectionDistort, "distort");
        const std::string with = " (pixel aspect ratio " + std::to_string( static_cast<int>(par) ) + ")";
        Lines lines = distortedLines(s, lens);
        check(!s.enabled("analysisSolve") && !s.enabled("analysisReject"), "Solve and Reject are disabled without lines");
        s.setLines(lines);
        check(s.enabled("analysisSolve") && !s.enabled("analysisReject"), "Solve is enabled with enough lines, not Reject before a solve");
        s.step("Solve", [&] { s.press("analysisSolve"); });
        const OfxPointD center = s.at("center");
        check(std::fabs(s.number("k1") - lens.k1) < 1e-3 && std::fabs(s.number("k2") - lens.k2) < 1e-3, "Solve finds K1 and K2: " + std::to_string( s.number("k1") ) + ", " + std::to_string( s.number("k2") ) + with);
        check(std::fabs(center.x - lens.cx) < 1e-3 && std::fabs(center.y - lens.cy) < 1e-3, "and the center: " + std::to_string(center.x) + ", " + std::to_string(center.y) + with);
        check(s.number("analysisError") < 0.01, "with no error left" + with);
        check(s.text("analysisResult").rfind("5 lines on 2 frames, error 0.00 px. ", 0) == 0, "Result: " + s.text("analysisResult"));
        check(s.effect->messages == 0, "without a message");
        check(s.text("analysisResult").find("Largest error: 0.00 px, frame ") != std::string::npos, "nor a line that is off");
        o.draw();
        check(greenPoints(o) == 3 * 7 && redPoints(o) == 0 && whitePoints(o) == 0, "the lines of the frame are good" + with);

        // the user moves a point of the top line away: the line turns red at once
        const OfxPointD p = s.lines()[0].points[3];
        s.set("analysisThreshold", 2.);
        s.step("a drag after a solve", [&] { o.drag(p.x, p.y, 0., 30.); });
        o.draw();
        check(redPoints(o) + selectedPoints(o) == 7 && greenPoints(o) == 14, "a line that a drag bends is bad" + with);
        check(s.text("analysisResult") == "Lines changed since the last solve.", "and Result says that the lines have changed");
        s.step("Reject", [&] { s.press("analysisReject"); });
        check(s.lines().size() == 4 && s.lines()[0].time == 2., "deletes that line, alone" + with);
        if (s.lines().size() != 4) {
            return;
        }
        s.noStep("Reject without bad lines", [&] { s.press("analysisReject"); });

        // Solve removes the keys: its values hold at all times
        s.param<MyHost::MyDoubleInstance>("k1").set(1., 0.5);
        s.param<MyHost::MyDoubleInstance>("k1").set(5., 0.7);
        s.step("Solve again", [&] { s.press("analysisSolve"); });
        double k1 = 0.;
        s.param<MyHost::MyDoubleInstance>("k1").get(5., k1);
        check(std::fabs(k1 - lens.k1) < 1e-3, "from animated coefficients" + with);

        s.step("Reset", [&] { s.press("analysisReset"); });
        check(s.number("k1") == 0. && s.number("k2") == 0. && is(s.at("center"), 0., 0.) && s.number("analysisError") == 0. && s.text("analysisResult").empty() &&
              s.lines().size() == 4, "clears the coefficients and the error, not the lines");
        o.draw();
        check(whitePoints(o) == 14 && greenPoints(o) == 0, "which are white again");

        // Solve Center off: Center keeps its value
        s.set("analysisSolveCenter", false);
        s.set("center", lens.cx, lens.cy);
        s.step("Solve without the center", [&] { s.press("analysisSolve"); });
        check(is(s.at("center"), lens.cx, lens.cy) && std::fabs(s.number("k1") - lens.k1) < 1e-3, "keeps the center" + with);

        // one point off: Result names its line, by its frame and its ends in pixels of the image (the points are canonical)
        lines[0].points[3].y += 30.;
        s.setLines(lines);
        s.step("Solve with a bad line", [&] { s.press("analysisSolve"); });
        const auto pixels = [par](const OfxPointD& q) {
            char text[64];
            std::snprintf(text, sizeof(text), "(%.0f, %.0f)", q.x / par, q.y);

            return std::string(text);
        };
        const std::string where = " px, frame 1, " + pixels( lines[0].points.front() ) + " to " + pixels( lines[0].points.back() ) + ".";
        check(s.text("analysisResult").find(where) != std::string::npos, "Result says where it is: " + s.text("analysisResult") + with);
        check(s.text("analysisResult").find(" off by more than 2 px. 5 lines on 2 frames, error ") != std::string::npos, "after a warning");
    }
}

// Result when the lines aren't enough: the warnings come first, each sentence after a separator that is a new line on
// Natron, whose label doesn't wrap
void
testWarnings(Plugin* plugin,
             const std::string& separator)
{
    Session s(plugin);
    s.choose("direction", kDirectionDistort, "distort");
    s.choose("lens", 1, "anamorphic");
    s.set("analysisSolveCenter", false);
    OFX::DistortionModelNukeParams lens;
    lens.k1 = 0.05;
    Lines lines = distortedLines(s, lens);
    lines.resize(3); // no oblique line
    s.setLines(lines);
    s.press("analysisSolve");
    const std::string text = s.text("analysisResult");
    check(text.rfind("Few lines: draw more, near the edges of the image." + separator + "Uncertain values: ", 0) == 0, "the warnings come first: " + text);
    check(text.find("Oblique lines help to tell them." + separator + "3 lines on 2 frames, error ") != std::string::npos &&
          text.find(" px." + separator + "Largest error: ") != std::string::npos, "then what Solve did: " + text);

    // enough lines, in a part of the image
    s.choose("lens", 0, "spherical");
    const std::string smallPart = "The lines cover a small part of the image: add some elsewhere.";
    for (double part : {1., 0.9, 0.4}) {
        s.setLines( distortedLines(s, lens, part) );
        s.press("analysisSolve");
        check( (s.text("analysisResult").rfind(smallPart, 0) == 0) == (part == 0.4), "the part of the image that the lines cover: " + s.text("analysisResult") );
    }

    // a model with many coefficients: their names take several lines
    s.choose("model", 3, "3deanamorphic6");
    s.setLines( distortedLines(s, lens) );
    s.press("analysisSolve");
    const std::string names = s.text("analysisResult");
    const std::size_t begin = names.find("Uncertain values: ");
    const std::size_t end = names.find("." + separator + "Oblique lines help to tell them.");
    check(begin != std::string::npos && end != std::string::npos && end > begin + 80 && names.substr(begin, 80).find("," + separator) != std::string::npos,
          "many uncertain values: " + names);
}

// The corrected image (Undistort, the default Direction): a line is drawn under the pen, and stored on the original image
void
testCorrectedImage(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    OFX::DistortionModelNukeParams lens;
    lens.k1 = 0.1;

    const double par = 2.;
    s.effect->setPixelAspectRatio(par);
    s.effect->formatOrigin = {200., -100.};
    s.set("k1", lens.k1);
    const OFX::DistortionModelNuke model({200. / par, -100., 968. / par, 476.}, par, lens);
    const auto stored = [&](double x, double y) {
        OfxPointD d;
        check(model.distortConverged(x / par, y, &d.x, &d.y), "the lens shows this point");

        return OfxPointD{d.x * par, d.y};
    };
    s.tool(eToolAddLine);
    o.click(250., -50.);
    o.click(500., -60.);
    o.click(900., -50.);
    check(hasPoints(s.lines()[0], { stored(250., -50.), stored(500., -60.), stored(900., -50.) }) && !hasPoints(s.lines()[0], { {250., -50.}, {500., -60.}, {900., -50.} }),
          "the points are those of the original image: " + s.text("analysisLines"));
    o.escape();
    o.motion(600., 200.);
    o.draw();
    int found = 0;
    for (const Overlay::Primitive& p : o.primitives) {
        if (p.type == kOfxDrawPrimitiveLineStrip) {
            for (const OfxPointD& q : p.points) {
                // the ends of the two segments; the text rounds the points to 3 decimals
                found += (std::fabs(q.y + 50.) < 0.01 && (std::fabs(q.x - 250.) < 0.01 || std::fabs(q.x - 900.) < 0.01)) || (std::fabs(q.x - 500.) < 0.01 && std::fabs(q.y + 60.) < 0.01);
            }
        }
    }
    check(found == 4, "and are drawn where the pen put them");
    s.tool(eToolSelect);
    o.drag(500., -60., 20., 30.);
    check(hasPoints(s.lines()[0], { stored(250., -50.), stored(520., -30.), stored(900., -50.) }), "a drag follows the pen there");

    // a strong barrel distortion bends the image inside a circle: no point can be put far outside it, where the inverse of
    // the model finds positions that are not in the image
    const struct
    {
        const char* name;
        int model;
        const char* id;
        const char* coefficient;
        double value;
        double radius; // in units of the height of the format
    } folded[] = {
        {"PFBarrel", 1, "pfbarrel", "pfC3", -0.3, 1.2},
        {"PanoTools", 7, "panotools", "pt_b", -0.3, 0.8},
    };
    for (const auto& f : folded) {
        Session t(plugin);
        t.choose("model", f.model, f.id);
        t.set(f.coefficient, f.value);
        t.tool(eToolAddLine);
        const OfxPointD c = {t.effect->format.x / 2., t.effect->format.y / 2.};
        t.step(std::string(f.name) + ": a click in the image", [&] { t.overlay->click(c.x + 50., c.y + 20.); });
        t.noStep(std::string(f.name) + ": a click beyond the fold", [&] { t.overlay->down(c.x + f.radius * t.effect->format.y, c.y); t.overlay->up(c.x + f.radius * t.effect->format.y, c.y); });
    }
}

// What is refused, and how the user knows
void
testRefusals(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    OFX::DistortionModelNukeParams lens;
    lens.k1 = 0.1;
    const Lines lines = distortedLines(s, lens);

    s.setLines(lines);
    // the coefficients, and so the lines that are needed, depend on the model
    const auto model = [&](int value) {
        s.param<MyHost::MyChoiceInstance>("model").set(value);
        s.changed("model");
    };
    s.setLines( Lines(lines.begin(), lines.begin() + 3) );
    model(3);
    check(!s.enabled("analysisSolve") && s.enabled("analysisSolveCenter"), "these lines are too few for the 20 coefficients of 3DE4 Anamorphic 6");
    model(5);
    check(!s.enabled("analysisSolveCenter"), "3DE4 Radial Standard has no center to solve");
    model(0);
    check(s.enabled("analysisSolve") && s.enabled("analysisSolveCenter"), "and they are enough for the first model");

    s.setLines( Lines( 1, lines[0]) );
    check(!s.enabled("analysisSolve"), "Solve is disabled with one line");
    s.noStep("a host that lets the user press it", [&] { s.press("analysisSolve"); });
    check(s.effect->messages == 1 && s.effect->lastMessage.find("more points are needed for this model, with at least two lines") != std::string::npos, "gets a message: " + s.effect->lastMessage);

    // lines bent beyond any lens: the coefficients stay, and the lines get their errors
    Lines bent;
    for (const double side : {-1., 1.}) {
        Line line;
        line.time = 1.;
        for (int i = 0; i < 9; ++i) {
            const double t = i / 4. - 1.;
            line.points.push_back({384. + 360. * t, 288. + side * (40. + (side > 0. ? 168. : 160.) * t * t)});
        }
        bent.push_back(line);
    }
    s.setLines(bent);
    s.param<MyHost::MyDoubleInstance>("analysisError").set(0.65); // of an earlier solve
    s.step("Solve without a solution", [&] { s.press("analysisSolve"); });
    check(s.effect->messages == 2 && s.effect->lastMessage.find("no valid correction") != std::string::npos, "gets a message: " + s.effect->lastMessage);
    check(s.number("k1") == 0. && s.number("k2") == 0., "and the coefficients stay");
    check(s.number("analysisError") > 50. && s.number("analysisError") < 61.42, "Solve Error is that of these coefficients: " + std::to_string( s.number("analysisError") ));
    check(s.text("analysisResult").rfind("No valid correction found. ", 0) == 0 && s.text("analysisResult").find(" px, frame 1, (22, 496) to (698, 496).") != std::string::npos,
          "Result names the least straight line, in pixels with an aspect ratio of 16/15: " + s.text("analysisResult"));
    o.draw();
    check(redPoints(o) == 18 && whitePoints(o) == 0 && s.enabled("analysisReject"), "the lines are red, and Reject is enabled");

    // the text of another version, or damaged
    s.setLines("2 something else");
    s.tool(eToolAddLine);
    s.noStep("a click on the lines of a later version", [&] { o.click(100., 100.); });
    check(s.effect->messages == 3 && s.text("analysisLines") == "2 something else", "gets a message, and they are kept");
    s.setLines("1 F");
    s.noStep("Solve on damaged lines", [&] { s.press("analysisSolve"); });
    check(s.effect->messages == 4 && s.effect->lastMessage.find("damaged") != std::string::npos, "gets a message: " + s.effect->lastMessage);
    s.noStep("Add Line on damaged lines", [&] { o.click(100., 100.); });
    check(s.effect->messages == 5 && s.effect->lastMessage.find("damaged") != std::string::npos && s.text("analysisLines") == "1 F", "gets a message, and they are kept");
}

// A host may refuse the lines, which the line being drawn doesn't outlive
void
testRefusedLines(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    s.effect->refused = "analysisLines";
    s.tool(eToolAddLine);
    o.click(100., 100.);
    check(s.text("analysisLines").empty(), "the host refuses the lines");
    check(!o.key(kOfxKey_BackSpace), "Backspace is left to the host: no line is being drawn");
    o.click(100., 100.);
    o.click(200., 100.);
    check(s.text("analysisLines").empty(), "the next clicks are refused too");
}

int
countDetected(const Lines& lines,
              double time)
{
    return static_cast<int>( std::count_if(lines.begin(), lines.end(), [time](const Line& l) { return l.detected && l.time == time; }) );
}

// Detect and Find Lines on a checkerboard without distortion (hostdemo_detect.py has distorted images): which lines they
// replace, Result, the undo steps and the cancel
void
testDetect(Plugin* plugin,
           const std::string& separator)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    s.effect->setSource("none");
    s.sourceConnected();
    check(!s.enabled("analysisDetect") && !s.enabled("analysisFindLines"), "Detect and Find Lines are disabled without a source");
    s.effect->setSource("checker:96");
    s.sourceConnected();
    check(s.enabled("analysisDetect") && s.enabled("analysisFindLines"), "and enabled with one");
    check(!s.enabled("analysisFrameStep"), "N is disabled with Current Frame");

    // one line drawn by hand and one detected on each of the frames 1 and 2
    Lines before = someLines();
    before.push_back(before[2]);
    before[1].detected = before[3].detected = true;
    s.setLines(before);
    for (const char* button : {"analysisDetect", "analysisFindLines"}) {
        s.effect->updates = 0;
        s.effect->cancelAt = 1;
        s.noStep(std::string("a cancelled ") + button, [&] { s.press(button); });
        check(s.effect->messages == 0 && s.effect->updates == 1, "and says nothing");
    }
    // inside a frame, where the host is asked every 50 ms: a fast machine may end before
    for (const char* button : {"analysisDetect", "analysisFindLines"}) {
        s.effect->updates = 0;
        s.effect->cancelAt = 2;
        s.press(button);
        const bool isUnchanged = s.lines().size() == before.size() && s.text("analysisResult").empty();
        check( s.effect->messages == 0 && (s.effect->updates < 2 || (s.effect->updates == 2 && isUnchanged) ), std::string(button) + " cancelled inside a frame" );
        s.setLines(before);
        s.press("analysisReset");
    }
    s.effect->cancelAt = 0;
    s.step("Detect", [&] { s.press("analysisDetect"); });
    const Lines after = s.lines();
    const int detected = countDetected(after, 1.);
    check(after.size() == 3 + static_cast<std::size_t>(detected) && detected > 15, "replaces the detected lines of the frame, alone");
    check(after.size() > 3 && hasPoints(after[0], before[0].points) && hasPoints(after[1], before[2].points) && hasPoints(after[2], before[3].points), "and keeps the others");
    const std::string result = s.text("analysisResult");
    check(result.rfind("Detected ", 0) == 0 && result.find(std::to_string(detected) + " lines on 1 frame.") == result.size() - std::to_string(detected).size() - 18, "Result: " + result);
    check(!s.enabled("analysisReject") && s.enabled("analysisSolve"), "the lines are not solved yet");
    o.draw();
    check(greenPoints(o) + redPoints(o) == 0, "so they have no error");

    // an image at half the resolution gives the same positions
    const auto setScale = [&](double scale) {
        o.renderScale = {scale, scale};
        s.effect->setRenderState( o.renderScale, s.effect->getProjectPixelRect(o.renderScale), {} );
    };
    setScale(0.5);
    s.press("analysisDetect");
    setScale(1.);
    s.effect->clearRenderState();
    const Lines half = s.lines();
    double farthest = (half.size() == after.size()) ? 0. : 1e9;
    for (std::size_t l = 3; l < after.size() && farthest < 1e9; ++l) {
        for (const auto& ends : { std::make_pair(after[l].points.front(), half[l].points.front()), std::make_pair(after[l].points.back(), half[l].points.back()) }) {
            farthest = std::max( farthest, std::hypot(ends.first.x - ends.second.x, ends.first.y - ends.second.y) );
        }
    }
    check(farthest < 0.5, "a proxy gives the same lines: " + std::to_string(farthest) + " pixels");
    s.setLines(after);
    s.press("analysisReset");
    s.press("analysisDetect");

    s.step("Solve", [&] { s.press("analysisSolve"); });
    check(s.effect->messages == 0 && s.text("analysisResult").find("The lines are already straight.") != std::string::npos, "the chart isn't distorted: " + s.text("analysisResult"));
    s.step("Detect after Solve", [&] { s.press("analysisDetect"); });
    check(s.text("analysisResult") == result + separator + "Lines changed since the last solve.", "Result: " + s.text("analysisResult"));
    check(s.lines().size() == after.size(), "the same lines again");

    s.press("analysisReset");
    s.press("analysisDetect");
    s.step("Clear Frame", [&] { s.press("analysisClearFrame"); });
    check(s.text("analysisResult").empty() && s.lines().size() == 2, "Result doesn't speak of lines that are no longer there");

    // Find Lines also solves, in the same step
    s.set("k1", 0.01);
    s.step("Find Lines", [&] { s.press("analysisFindLines"); });
    const int found = countDetected(s.lines(), 1.);
    check(found >= 10 && s.lines().size() == 2 + static_cast<std::size_t>(found) && hasPoints(s.lines()[0], before[2].points), "adds its lines: " + std::to_string(found));
    check(s.text("analysisResult").find("Found " + std::to_string(found) + " lines on 1 frame." + separator) != std::string::npos, "Result: " + s.text("analysisResult"));
    check(s.number("k1") == 0. && s.effect->messages == 0, "and the coefficients of straight edges are the defaults");

    s.setLines("damaged");
    for (const char* button : {"analysisDetect", "analysisFindLines", "analysisSnap"}) {
        s.effect->messages = 0;
        s.noStep(std::string(button) + " with damaged lines", [&] { s.press(button); });
        check(s.effect->messages == 1 && s.effect->lastMessage.find("damaged") != std::string::npos, "says why: " + s.effect->lastMessage);
    }
}

// Snap to Edge on the same checkerboard, whose sides are every 96 pixels: which points move, the undo step and Result
void
testSnap(Plugin* plugin,
         const std::string& separator)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    const double par = s.effect->getProjectPixelAspectRatio();
    const auto line = [par](double time, const std::vector<OfxPointD>& pixels) {
        Line l;
        l.time = time;
        for (const OfxPointD& p : pixels) {
            l.points.push_back({p.x * par, p.y});
        }

        return l;
    };
    // along a side, in the middle of squares of the same colour, and in the middle of a row of squares
    const std::vector<OfxPointD> nearSide = { {194., 144.}, {190.5, 336.}, {195., 528.} };
    Lines before = { line(1., nearSide), line( 1., { {100., 240.}, {300., 240.}, {500., 240.} } ), line(1., nearSide), line(2., nearSide) };
    before[2].detected = true;

    s.effect->setSource("none");
    s.sourceConnected();
    s.setLines(before);
    check(!s.enabled("analysisSnap"), "Snap to Edge is disabled without a source");
    s.effect->setSource("checker:96");
    s.sourceConnected();
    check(s.enabled("analysisSnap"), "and enabled with one and lines");
    s.setLines( Lines( 1, before[2]) );
    check(!s.enabled("analysisSnap"), "but not with detected lines alone");
    s.setLines(before);

    const auto isSnapped = [&](const Line& l) {
        return l.points.size() == 3 && std::all_of( l.points.begin(), l.points.end(), [&](const OfxPointD& p) { return std::fabs(p.x / par - 192.) < 0.02; } ) &&
               std::fabs(l.points[0].y - 144.) < 0.2 && std::fabs(l.points[1].y - 336.) < 0.2 && std::fabs(l.points[2].y - 528.) < 0.2;
    };
    const auto isKept = [&](std::size_t l) { return hasPoints(s.lines()[l], before[l].points); };
    s.effect->updates = 0;
    s.effect->cancelAt = 1;
    s.noStep("a cancelled Snap to Edge", [&] { s.press("analysisSnap"); });
    s.effect->cancelAt = 0;
    s.step("Snap to Edge", [&] { s.press("analysisSnap"); });
    check(isSnapped(s.lines()[0]), "moves the points to the side of the squares: " + s.text("analysisLines"));
    check(isKept(1) && isKept(2) && isKept(3), "but not those far from an edge, those of Detect or those of another frame");
    check(s.text("analysisResult") == "Moved 3 of 6 points to an edge.", "Result: " + s.text("analysisResult"));
    check(!s.enabled("analysisReject"), "the lines are not solved yet");
    o.draw();
    check(greenPoints(o) + redPoints(o) == 0, "so they have no error");

    // an image at half the resolution
    s.setLines(before);
    const auto setScale = [&](double scale) {
        o.renderScale = {scale, scale};
        s.effect->setRenderState( o.renderScale, s.effect->getProjectPixelRect(o.renderScale), {} );
    };
    setScale(0.5);
    s.press("analysisSnap");
    setScale(1.);
    s.effect->clearRenderState();
    check(isSnapped(s.lines()[0]), "a proxy gives the same positions: " + s.text("analysisLines"));

    // the lines with a selected point
    s.setLines(before);
    o.click(300. * par, 240.);
    s.noStep("with a point of the line far from the edges selected", [&] { s.press("analysisSnap"); });
    check(s.effect->messages == 1 && s.effect->lastMessage.find("no clear edge near the points") != std::string::npos, "says so: " + s.effect->lastMessage);
    Lines apart = before; // the detected line first: the pen takes its point
    std::swap(apart[0], apart[2]);
    s.setLines(apart);
    o.click(194. * par, 144.);
    s.noStep("with a point of a detected line selected", [&] { s.press("analysisSnap"); });
    check(s.effect->messages == 2 && s.effect->lastMessage.find("the selected lines come from the image already") != std::string::npos, "says so: " + s.effect->lastMessage);
    s.setLines( Lines( {before[0], before[1], before[3]} ) );
    o.click(194. * par, 144.);
    s.step("with one point selected", [&] { s.press("analysisSnap"); });
    check(isSnapped(s.lines()[0]) && s.text("analysisResult") == "Moved 3 of 3 points to an edge.", "moves all the points of its line: " + s.text("analysisResult"));
    o.draw();
    check(selectedPoints(o) == 1, "and the point stays selected");

    o.time = 3.;
    s.noStep("on a frame without lines", [&] { s.press("analysisSnap"); });
    check(s.effect->messages == 3 && s.effect->lastMessage.find("no line drawn by hand on this frame") != std::string::npos, "says so: " + s.effect->lastMessage);
    o.time = 1.;

    // the other half of these points have a side with the opposite colours: the line would be a zigzag
    const Line alternating = line( 1., { {196.5, 144.}, {196.5, 240.}, {196.5, 336.}, {196.5, 432.} } );
    s.setLines( Lines(1, alternating) );
    s.noStep("on a line that it would make less smooth", [&] { s.press("analysisSnap"); });
    check(s.effect->messages == 4 && s.effect->lastMessage.find("don't follow the lines") != std::string::npos, "says so: " + s.effect->lastMessage);
    s.setLines( Lines( {alternating, before[0]} ) );
    s.step("with another line", [&] { s.press("analysisSnap"); });
    check(hasPoints(s.lines()[0], alternating.points) && isSnapped(s.lines()[1]), "leaves that line, and moves the other one");
    check(s.text("analysisResult") == "Moved 3 of 7 points to an edge." + separator + "1 line stays as it was: the edges near it don't follow it.", "Result: " + s.text("analysisResult"));
    s.setLines( Lines( {before[0], before[1], before[3]} ) );

    // after Solve, the lines keep their errors
    s.press("analysisDetect");
    s.press("analysisSolve");
    s.step("Snap to Edge after Solve", [&] { s.press("analysisSnap"); });
    check(s.text("analysisResult") == "Moved 3 of 6 points to an edge." + separator + "Lines changed since the last solve.", "Result: " + s.text("analysisResult"));
    check(s.enabled("analysisReject"), "and Reject stays enabled");
}

// Natron's selection rectangle (ofxNatron.h, extension 7) selects, and its viewer toolbar has the parameters of the lines
void
testNatron(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    const auto state = [&s](int v, double x1, double y1, double x2, double y2) {
        s.effect->setSelectionRectangleState(x1, y1, x2, y2);
        s.param<MyHost::MyIntegerInstance>(kNatronOfxParamSelectionRectangleState).set(v);
        s.changed(kNatronOfxParamSelectionRectangleState);
    };
    const auto rectangle = [&](double x1, double y1, double x2, double y2) {
        check(!o.down(x1, y1), "a pen down on an empty place is left to the host");
        state(0, 0., 0., 0., 0.);
        state(1, x1, y1, (x1 + x2) / 2., y2);
        state(1, x1, y1, x2, y2);
        state(2, x1, y1, x2, y2);
        check(!o.up(x2, y2), "and so is its pen up");
        o.draw();
    };

    s.setLines( someLines() );
    s.noStep("the host's rectangle", [&] { rectangle(90., 90., 210., 110.); });
    check(selectedPoints(o) == 2, "selects");
    o.shift = true;
    rectangle(290., 290., 310., 310.);
    check(selectedPoints(o) == 3, "with shift, it adds");
    o.shift = false;
    rectangle(400., 400., 420., 420.);
    check(selectedPoints(o) == 0, "an empty one clears the selection");

    const OFX::Host::Property::Set& props = s.effect->getDescriptor().getProps();
    std::string toolbar;
    for (int i = 0; i < props.getDimension(kNatronOfxImageEffectPropInViewerContextParamsOrder); ++i) {
        toolbar += props.getStringProperty(kNatronOfxImageEffectPropInViewerContextParamsOrder, i) + ' ';
    }
    check(toolbar == "analysisTool analysisShow analysisSolve ", "the viewer toolbar: " + toolbar);
}

void
testOpenGL(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    check(!s.effect->isOverlayInteractV2(), "the V1 overlay is used");
    s.setLines( someLines() );
    o.draw();
    check(o.primitives.empty(), "a V1 overlay doesn't use the DrawSuite");
    s.step("a drag", [&] { o.drag(200., 100., 10., 20.); });
    check(hasPoints(s.lines()[0], { {100., 100.}, {210., 120.}, {300., 100.} }), "moves the point");

    // DaVinci Resolve gives garbage for an image to a button press (README-hosts.txt)
    s.effect->setSource("checker:96");
    s.sourceConnected();
    for (const char* button : {"analysisDetect", "analysisFindLines", "analysisSnap"}) {
        s.effect->messages = s.effect->updates = 0;
        s.noStep(button, [&] { s.press(button); });
        check(s.effect->messages == 1 && s.effect->updates == 0 && s.effect->lastMessage.find("does not give the image") != std::string::npos,
              "says why: " + s.effect->lastMessage);
    }
}

void
runTests(Plugin* plugin,
         const std::string& mode)
{
    if (mode == "natron") {
        testNatron(plugin);
        testWarnings(plugin, "<br>");
        testDetect(plugin, "<br>");
        testSnap(plugin, "<br>");
        testAddLine(plugin);
        testSharedPoint(plugin);
    } else if (mode == "opengl") {
        testOpenGL(plugin);
    } else {
        testAddLine(plugin);
        testSharedPoint(plugin);
        testSelect(plugin);
        testPointTools(plugin);
        testEvaluate(plugin);
        testSolve(plugin);
        testWarnings(plugin, " ");
        testDetect(plugin, " ");
        testSnap(plugin, " ");
        testCorrectedImage(plugin);
        testRefusals(plugin);
        testRefusedLines(plugin);
    }
}
} // namespace

int
main(int argc,
     char* argv[])
{
    const std::string mode = (argc > 2) ? argv[2] : "";
    OverlayHost::ModeEnum hostMode;
    if ( !OverlayHost::modeFromName(mode, &hostMode) ) {
        std::fprintf(stderr, "usage: %s PLUGIN_DIRECTORY drawsuite|natron|opengl\n", argv[0]);

        return 2;
    }

    return OverlayHost::run<Effect>( "functional_lensdistortion_overlay_" + mode, hostMode, argv[1], "net.sf.openfx.LensDistortion",
                                     [&](Plugin* plugin) { runTests(plugin, mode); } );
}
