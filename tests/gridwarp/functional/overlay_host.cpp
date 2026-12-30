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

// functional_gridwarp_overlay_{drawsuite,natron,opengl}: GridWarp's viewer overlay, driven as a host's viewer does it
// (draw, pen and key actions), on hostDemo's host classes with overlays (openfx/HostSupport/examples), which hostDemo
// itself doesn't have. GridWarp is loaded from the build tree.
//
// Usage: functional_gridwarp_overlay_host PLUGIN_DIRECTORY drawsuite [--time]|natron|opengl
// - drawsuite: a host with a DrawSuite and no selection rectangle: what is drawn, the selection, the drags and the
//   keys and edit blocks that they set, Auto Key, Auto Visible, Set Key and Delete Key, and which edits keep the grids
//   from following Divisions and the Source, also after an undo;
// - natron: a host that draws the selection rectangle and sends it to the plug-in;
// - opengl: a host with no DrawSuite, and no OpenGL context current: nothing is drawn, and the pen works.
// --time prints the time of the actions on two grids of 24 x 24 points.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "ofxCore.h"
#include "ofxDrawSuite.h"
#include "ofxImageEffect.h"
#include "ofxInteract.h"
#include "ofxKeySyms.h"
#include "ofxPixels.h"
#include "ofxNatron.h"

#include "ofxhBinary.h"
#include "ofxhPropertySuite.h"
#include "ofxhClip.h"
#include "ofxhParam.h"
#include "ofxhMemory.h"
#include "ofxhImageEffect.h"
#include "ofxhPluginAPICache.h"
#include "ofxhPluginCache.h"
#include "ofxhHost.h"
#include "ofxhImageEffectAPI.h"
#include "ofxhInteract.h"

#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoClipInstance.h"
#include "hostDemoParamInstance.h"

#include "SxCheck.h"

namespace {
using SxCheck::check;
typedef OFX::Host::ImageEffect::ImageEffectPlugin Plugin;
typedef OFX::Host::ImageEffect::Descriptor Descriptor;

enum ModeEnum
{
    eModeDrawSuite,
    eModeNatron,
    eModeOpenGL,
};

// counts the edit blocks
class Effect
    : public MyHost::MyEffectInstance
{
public:
    Effect(Plugin* plugin,
           Descriptor& desc,
           const std::string& context)
        : MyHost::MyEffectInstance(plugin, desc, context)
    {
    }

    OfxStatus editBegin(const std::string& /*name*/) override
    {
        ++blocks;
        ++depth;

        return kOfxStatOK;
    }

    OfxStatus editEnd() override
    {
        --depth;

        return kOfxStatOK;
    }

    void paramChangedByPlugin(OFX::Host::Param::Instance* param) override
    {
        ++changes;
        changesOutOfBlock += (depth == 0);
        MyHost::MyEffectInstance::paramChangedByPlugin(param);
    }

    int blocks = 0, depth = 0, changes = 0, changesOutOfBlock = 0;
};

class Host
    : public MyHost::Host
{
public:
    explicit Host(ModeEnum mode)
        : _drawSuite(mode != eModeOpenGL)
    {
        _properties.setIntProperty(kOfxImageEffectPropSupportsOverlays, 1);
        _properties.setIntProperty(kOfxInteractHostPropSupportsKeyModifiers, 1);
        if (mode == eModeNatron) {
            _properties.setIntProperty(kNatronOfxHostIsNatron, 1);
        }
    }

    bool supportsDrawSuite() const override { return _drawSuite; }

    OFX::Host::ImageEffect::Instance* newInstance(void* /*clientData*/,
                                                  Plugin* plugin,
                                                  Descriptor& desc,
                                                  const std::string& context) override
    {
        return new Effect(plugin, desc, context);
    }

private:
    bool _drawSuite;
};

// A viewer: records what the overlay draws
class Overlay
    : public OFX::Host::ImageEffect::OverlayInteract
{
public:
    struct Primitive
    {
        OfxDrawPrimitive type;
        OfxRGBAColourF colour;
        std::vector<OfxPointD> points;
    };

    explicit Overlay(OFX::Host::ImageEffect::Instance& effect)
        : OFX::Host::ImageEffect::OverlayInteract(effect)
    {
    }

#ifdef kOfxInteractPropViewportSize // removed in OFX 1.4
    void getViewportSize(double &width, double &height) const override { width = 1000.; height = 800.; }
#endif
    void getPixelScale(double& x, double& y) const override { x = pixelScale.x; y = pixelScale.y; }
    double getScreenPixelRatio() const override { return 1.; }
    bool supportsKeyModifiers() const override { return true; }
    int getKeyModifiers() const override { return shift ? kOfxKeyModifierShift : 0; }
    void getBackgroundColour(double &r, double &g, double &b) const override { r = g = b = 0.; }
    bool getSuggestedColour(double& /*r*/, double& /*g*/, double& /*b*/) const override { return false; }
    OfxStatus swapBuffers() override { return kOfxStatOK; }
    OfxStatus redraw() override { ++redraws; return kOfxStatOK; }
    OfxStatus drawGetColour(OfxStandardColour /*c*/, OfxRGBAColourF* colour) override { *colour = {1.f, 1.f, 1.f, 1.f}; return kOfxStatOK; }
    OfxStatus drawSetColour(const OfxRGBAColourF* colour) override { _colour = *colour; return kOfxStatOK; }
    OfxStatus drawSetLineWidth(float /*width*/) override { return kOfxStatOK; }
    OfxStatus drawSetLineStipple(OfxDrawLineStipplePattern /*pattern*/) override { return kOfxStatOK; }
    OfxStatus drawText(const char* /*text*/, const OfxPointD* /*pos*/, int /*alignment*/) override { return kOfxStatOK; }
    OfxStatus drawPrimitive(OfxDrawPrimitive type, const OfxPointD* points, int count) override
    {
        primitives.push_back( {type, _colour, std::vector<OfxPointD>(points, points + count)} );

        return kOfxStatOK;
    }

    OfxStatus draw()
    {
        primitives.clear();

        return drawAction(time, renderScale, 0, &_picker);
    }

    // each returns true if the overlay trapped the event
    bool down(double x, double y) { return penDownAction(time, renderScale, 0, &_picker, {x, y}, {0, 0}, 1.) == kOfxStatOK; }
    bool motion(double x, double y) { return penMotionAction(time, renderScale, 0, &_picker, {x, y}, {0, 0}, 1.) == kOfxStatOK; }
    bool up(double x, double y) { return penUpAction(time, renderScale, 0, &_picker, {x, y}, {0, 0}, 0.) == kOfxStatOK; }
    void focusLost() { loseFocusAction(time, renderScale, 0, &_picker); }
    bool escape() { char s[1] = ""; return keyDownAction(time, renderScale, 0, &_picker, kOfxKey_Escape, s) == kOfxStatOK; }

    void click(double x, double y)
    {
        check(down(x, y), "the pen down of a click is trapped");
        check(up(x, y), "and its pen up");
    }

    void drag(double x, double y, double dx, double dy)
    {
        check(down(x, y), "the pen down of a drag is trapped");
        check(motion(x + dx / 3., y + dy / 2.), "and its motion");
        check(motion(x + dx, y + dy), "and its motion");
        check(up(x + dx, y + dy), "and its pen up");
    }

    int count(OfxDrawPrimitive type) const
    {
        return static_cast<int>( std::count_if(primitives.begin(), primitives.end(), [type](const Primitive& p) { return p.type == type; }) );
    }

    // the points drawn in a colour
    int count(float r, float g, float b) const
    {
        return static_cast<int>( std::count_if(primitives.begin(), primitives.end(), [=](const Primitive& p) {
            return p.type == kOfxDrawPrimitiveRectangle && p.colour.r == r && p.colour.g == g && p.colour.b == b;
        }) );
    }

    double time = 1.;
    OfxPointD renderScale = {1., 1.};
    OfxPointD pixelScale = {1., 1.};
    bool shift = false;
    int redraws = 0;
    std::vector<Primitive> primitives;

private:
    OfxRGBAColourF _colour = {0.f, 0.f, 0.f, 0.f};
    OfxRGBAColourD _picker = {-1., -1., -1., -1.};
};

struct Session
{
    explicit Session(Plugin* plugin,
                     const char* context = kOfxImageEffectContextGeneral)
        : instance( plugin->createInstance(context, nullptr) )
        , effect( dynamic_cast<Effect*>( instance.get() ) )
    {
        check(effect->createInstanceAction() == kOfxStatOK, "create the instance");
        overlay = std::make_unique<Overlay>(*effect);
        check(overlay->createInstanceAction() == kOfxStatOK, "create the overlay");
        effect->changes = effect->blocks = 0;
    }

    ~Session()
    {
        overlay.reset();
        effect->destroyInstanceAction();
    }

    template <class T>
    T& param(const std::string& name) const
    {
        T* p = dynamic_cast<T*>( effect->getParam(name) );
        if (!p) {
            std::printf( "no param %s\n", name.c_str() );
            std::exit(1);
        }

        return *p;
    }

    MyHost::MyDouble2DInstance& point(const std::string& name) const { return param<MyHost::MyDouble2DInstance>(name); }

    OfxPointD at(const std::string& name, double time = 1.) const
    {
        OfxPointD v;
        point(name).get(time, v.x, v.y);

        return v;
    }

    unsigned int keys(const std::string& name) const
    {
        unsigned int n = 0;
        point(name).getNumKeys(n);

        return n;
    }

    bool flag(const std::string& name) const
    {
        bool v = false;
        param<MyHost::MyBooleanInstance>(name).get(v);

        return v;
    }

    // as the user does it in the panel
    void changed(const std::string& name) const
    {
        effect->beginInstanceChangedAction(kOfxChangeUserEdited);
        effect->paramInstanceChangedAction(name, kOfxChangeUserEdited, overlay->time, overlay->renderScale);
        effect->endInstanceChangedAction(kOfxChangeUserEdited);
    }

    // the user sets Divisions: do the grids follow?
    bool follows(int divisions) const
    {
        int columns = 0;
        param<MyHost::MyIntegerInstance>("divisions").set(divisions);
        changed("divisions");
        param<MyHost::MyIntegerInstance>("gridColumns").get(columns);

        return columns == divisions;
    }

    // The undo of the first key of points, as Natron does it: the keys go one dimension at a time, and the param is
    // reported each time as changed by the user, the first time with a key left.
    void undoFirstKey(const std::vector<std::string>& names) const
    {
        for (const std::string& name : names) {
            changed(name);
            point(name).deleteKey(overlay->time);
            changed(name);
        }
    }

    void sourceConnected() const
    {
        effect->beginInstanceChangedAction(kOfxChangeUserEdited);
        effect->clipInstanceChangedAction(kOfxImageEffectSimpleSourceClipName, kOfxChangeUserEdited, overlay->time, overlay->renderScale);
        effect->endInstanceChangedAction(kOfxChangeUserEdited);
    }

    void set(const std::string& name, bool v) const { param<MyHost::MyBooleanInstance>(name).set(v); changed(name); }
    void set(const std::string& name, double x, double y) const { point(name).set(x, y); changed(name); }

    std::unique_ptr<OFX::Host::ImageEffect::Instance> instance;
    Effect* effect;
    std::unique_ptr<Overlay> overlay;
};

bool
is(const OfxPointD& p,
   double x,
   double y)
{
    return std::fabs(p.x - x) < 1e-6 && std::fabs(p.y - y) < 1e-6;
}

// the grid lines drawn with a vertex at (x, y): the row and the column of a grid point there
int
linesThrough(const Overlay& o,
             double x,
             double y)
{
    return static_cast<int>( std::count_if(o.primitives.begin(), o.primitives.end(), [=](const Overlay::Primitive& p) {
        return p.type == kOfxDrawPrimitiveLineStrip && std::any_of(p.points.begin(), p.points.end(), [=](const OfxPointD& q) { return is(q, x, y); });
    }) );
}

// The default grids: 5 x 5 points over the project, 768 x 576, so 192 x 144 apart. Point 12 is the centre one.
constexpr double kX = 384., kY = 288., kDX = 192.;

void
testDraw(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    check(o.draw() == kOfxStatOK, "draw");
    check(o.count(kOfxDrawPrimitiveLineStrip) == 10, "the destination grid alone is drawn, by default");
    check(o.count(kOfxDrawPrimitiveRectangle) == 25, "with its points");
    check(o.count(kOfxDrawPrimitiveLines) == 0, "and no tangent");
    check(o.count(float(2. / 3.), float(2. / 3.), 1.f) == 25, "in the destination's colour");
    s.set("sourceVisible", true);
    o.draw();
    check(o.count(kOfxDrawPrimitiveLineStrip) == 20 && o.count(kOfxDrawPrimitiveRectangle) == 50, "both grids");
    s.set("sourceVisible", false);
    s.set("destinationVisible", false);
    check(o.draw() == kOfxStatReplyDefault && o.primitives.empty(), "no grid");
    s.set("destinationVisible", true);

    // the overlay follows a point that a script or the user changes, and asks for its redraw
    const int redraws = o.redraws;
    s.set("destination_p12", 400., 300.);
    check(o.redraws > redraws, "a changed point redraws the overlay");
    o.draw();
    check(linesThrough(o, 400., 300.) == 2, "and is drawn at its new place");
}

void
testSelectionAndDrag(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    Effect& e = *s.effect;

    // hover
    check(!o.motion(kX + 50., kY + 50.) && o.redraws == 0, "a motion on nothing");
    check(!o.motion(kX + 3., kY) && o.redraws == 1, "a motion on a point redraws, and is not trapped");
    o.draw();
    check(o.count(0.f, 1.f, 0.f) == 1, "the point under the pen is green");

    // a click selects, and changes no param
    o.click(kX, kY);
    o.motion(10., 200.);
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 1, "a click selects a point");
    check(o.count(kOfxDrawPrimitiveLines) == 1 && o.count(kOfxDrawPrimitiveRectangle) == 29, "whose tangents are drawn");
    check(e.changes == 0 && e.blocks == 0, "a click changes no param");

    // a drag: one block, at pen up
    o.time = 5.;
    check(o.down(kX + 2., kY), "a pen down near the point");
    check(o.motion(kX + 12., kY + 5.), "its motion");
    check(e.changes == 0 && is(s.at("destination_p12"), kX, kY), "the params don't change during the drag");
    o.draw();
    check(linesThrough(o, kX + 10., kY + 5.) == 2 && linesThrough(o, kX, kY) == 0, "the drag is drawn");
    check(o.up(kX + 12., kY + 5.), "its pen up");
    check(e.blocks == 1 && e.depth == 0 && e.changesOutOfBlock == 0, "a drag is one edit block");
    check(is(s.at("destination_p12", 5.), kX + 10., kY + 5.), "the point moved by the pen's motion");
    check(is(s.at("source_p12", 5.), kX, kY), "the hidden source grid didn't");
    check(is(s.at("destination_e12", 5.), kDX / 3., 0.), "nor the tangents");
    for (const char* suffix : {"p", "n", "s", "e", "w"}) {
        check(s.keys(std::string("destination_") + suffix + "12") == 1, "Auto Key keys the point and its tangents");
        check(s.keys(std::string("destination_") + suffix + "13") == 0, "and no other point");
    }

    // shift-click adds and removes; a drag of one moves all
    o.shift = true;
    o.click(kX + kDX, kY);
    o.click(kX - kDX, kY);
    o.click(kX - kDX, kY);
    o.shift = false;
    e.blocks = 0;
    o.drag(kX + kDX, kY, -20., 30.);
    check(e.blocks == 1, "a drag of two points is one edit block");
    check(is(s.at("destination_p12", 5.), kX - 10., kY + 35.) && is(s.at("destination_p13", 5.), kX + kDX - 20., kY + 30.), "both points moved");
    check(is(s.at("destination_p11", 5.), kX - kDX, kY), "the point removed from the selection didn't");
    // the pen up may bring the last position
    o.down(kX - 10., kY + 35.);
    o.up(kX, kY + 35.);
    check(is(s.at("destination_p12", 5.), kX, kY + 35.), "a pen up elsewhere, with no motion");

    // the point under the pen is green, the other selected points are orange
    o.click(kX, kY + 35.);
    o.draw();
    check(o.count(0.f, 1.f, 0.f) == 1 && o.count(1.f, 0.75f, 0.f) == 0, "a click on one of two selected points selects it alone");
    o.shift = true;
    o.click(kX + kDX - 10., kY + 30.);
    o.motion(10., 200.);
    o.shift = false;
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 2, "a shift-click adds");

    // the focus is lost during a drag
    e.changes = 0;
    o.down(kX, kY + 35.);
    o.motion(kX + 50., kY + 50.);
    const int redraws = o.redraws;
    o.focusLost();
    check(o.redraws > redraws, "the loss of the focus during a drag redraws the overlay");
    o.draw();
    check(linesThrough(o, kX, kY + 35.) == 2, "without the drag");
    check(o.up(kX + 50., kY + 50.) && e.changes == 0, "the pen up that follows is trapped, and changes no param");

    // Escape
    o.down(kX, kY + 35.);
    o.motion(kX + 50., kY + 50.);
    check(o.escape(), "Escape is trapped during a drag");
    check(o.up(kX + 50., kY + 50.), "and so is its pen up");
    check(e.changes == 0 && is(s.at("destination_p12", 5.), kX, kY + 35.), "Escape cancels a drag");
    check(o.escape(), "Escape clears the selection");
    check(!o.escape(), "Escape is left to the host when nothing is selected");
    o.motion(10., 200.);
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 0, "nothing is selected");

    // a tangent of a selected point; without Auto Key
    s.set("autoKey", false);
    o.click(0., 0.);
    o.drag(kDX / 3., 0., 5., 40.);
    check(is(s.at("destination_e0"), kDX / 3. + 5., 40.) && is(s.at("destination_p0"), 0., 0.), "a tangent is dragged alone");
    check(s.keys("destination_e0") == 0 && s.keys("destination_p0") == 0, "without Auto Key, a static param stays static");
    o.time = 9.;
    o.drag(kX, kY + 35., 1., 1.);
    check(s.keys("destination_p12") == 2 && s.keys("destination_e12") == 1, "without Auto Key, an animated param gets a key");

    // locked
    s.set("destinationLocked", true);
    check(!o.down(kX + 1., kY + 36.) && !o.up(kX + 1., kY + 36.), "a locked grid takes no pen down");
}

void
testBothGrids(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    s.set("sourceVisible", true);
    o.motion(kX, kY);
    o.draw();
    check(o.count(0.f, 1.f, 0.f) == 2, "the pen on a point at the same place in both grids: both are green");
    o.drag(kX, kY, 10., 20.);
    check(is(s.at("source_p12"), kX + 10., kY + 20.) && is(s.at("destination_p12"), kX + 10., kY + 20.), "a point at the same place in both grids moves in both");
    s.set("sourceLocked", true);
    o.drag(kX + 10., kY + 20., 30., 0.);
    check(is(s.at("source_p12"), kX + 10., kY + 20.) && is(s.at("destination_p12"), kX + 40., kY + 20.), "with the source locked, in the destination alone");
}

// points selected in the destination alone, then the source shown
void
testSelectionThenBothGrids(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    o.click(kX, kY);
    o.shift = true;
    o.click(kX + kDX, kY);
    o.shift = false;
    s.set("sourceVisible", true);
    o.drag(kX, kY, 10., 20.);
    for (const char* grid : {"source", "destination"}) {
        const std::string p = std::string(grid) + "_p1";
        check(is(s.at(p + "2"), kX + 10., kY + 20.) && is(s.at(p + "3"), kX + kDX + 10., kY + 20.), "a drag moves the selected points in both grids");
    }

    s.set("sourceVisible", false);
    o.escape();
    o.click(0., 0.);
    s.set("sourceVisible", true);
    o.shift = true;
    o.click(0., 0.);
    o.shift = false;
    o.motion(50., 50.);
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 0, "a shift-click removes a point selected in one of the grids");
}

// the grid transform, the pixel aspect ratio, the zoom and the render scale
void
testTransform(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    s.set("sourceTranslate", 100., 50.);
    s.set("sourceScale", 2., 0.5); // about the centre of the format; the destination follows (Use Source Transform)
    o.pixelScale = {2., 1.};
    o.renderScale = {0.5, 0.5};
    o.click(kX, kY);
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 0, "the point is not where its param is");
    o.drag(kX + 100. + 10., kY + 50., 20., 10.); // 5 screen pixels away
    check(is(s.at("destination_p12"), kX + 10., kY + 20.), "the drag goes through the inverse of the transform");
    o.drag(kX + 120. + 2. * kDX / 3., kY + 60., 6., 3.);
    check(is(s.at("destination_e12"), kDX / 3. + 3., 6.), "the drag of a tangent too");
    s.param<MyHost::MyDouble3DInstance>("sourceMatrix1").set(0., 0., 0.);
    s.changed("sourceMatrix1");
    check(o.draw() == kOfxStatOK, "a transform with no inverse is drawn");
    check(!o.down(0., kY + 50.), "and takes no pen down");
}

void
testMarquee(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    // around the points 12 and 13, from the bottom right to the top left
    check(o.down(kX + kDX + 20., kY - 20.), "a pen down on an empty place starts a rectangle");
    check(o.motion(kX - 20., kY + 20.), "its motion");
    o.draw();
    check(o.count(kOfxDrawPrimitiveLineLoop) == 1, "the rectangle is drawn");
    check(o.count(1.f, 0.75f, 0.f) == 2, "the points inside are selected at once");
    check(o.up(kX - 20., kY + 20.), "its pen up");
    o.shift = true;
    o.down(-20., -20.);
    o.motion(20., 20.);
    o.up(20., 20.);
    o.shift = false;
    o.draw();
    check(o.count(kOfxDrawPrimitiveLineLoop) == 0 && o.count(1.f, 0.75f, 0.f) == 3, "with shift, the rectangle adds");
    o.down(50., 50.);
    o.motion(-20., -20.);
    check(o.escape(), "Escape during a rectangle");
    o.up(-20., -20.);
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 0, "gives back the selection it started with");
    o.down(-20., -20.);
    o.up(20., 20.);
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 1, "a pen up elsewhere, with no motion, ends the rectangle there");
    s.set("destinationVisible", false);
    check(!o.down(50., 50.), "with no grid, the pen down is left to the host");
}

void
testKeysAndButtons(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    Effect& e = *s.effect;

    o.time = 1.;
    s.changed("destinationSetKey");
    check(e.blocks == 1 && e.changesOutOfBlock == 0, "Set Key is one edit block");
    check(s.keys("destination_p0") == 1 && s.keys("destination_w24") == 1, "Set Key keys the whole grid");
    check(s.keys("destination_p25") == 0 && s.keys("source_p0") == 0, "and neither the unused points nor the other grid");
    o.time = 11.;
    o.drag(kX, kY, 10., 0.);
    check(s.keys("destination_p12") == 2, "a drag at another time adds a key");
    check(is(s.at("destination_p12", 1.), kX, kY) && is(s.at("destination_p12", 11.), kX + 10., kY), "and keeps the first one");
    s.changed("destinationDeleteKey");
    check(s.keys("destination_p12") == 1 && s.keys("destination_p0") == 1, "Delete Key deletes the keys of the current time only");
    check(is(s.at("destination_p12", 11.), kX, kY), "the point is back at its other key");
    o.motion(0., 0.);
    o.time = 1.;
    s.changed("destinationDeleteKey");
    check(s.keys("destination_p12") == 0 && is(s.at("destination_p12"), kX, kY), "the last key leaves its value");
}

// the grids follow Divisions, then a new Source: the selection is cleared
void
testRebuiltGrids(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    o.click(0., 0.);
    s.param<MyHost::MyIntegerInstance>("divisions").set(3);
    s.changed("divisions");
    o.motion(50., 50.);
    o.draw();
    check(o.count(kOfxDrawPrimitiveRectangle) == 9 && o.count(1.f, 0.75f, 0.f) == 0, "Divisions");
    o.click(0., 0.);
    const int redraws = o.redraws;
    s.sourceConnected();
    check(o.redraws > redraws, "a new Source redraws the overlay");
    o.motion(50., 50.);
    o.draw();
    check(o.count(kOfxDrawPrimitiveRectangle) == 9 && o.count(1.f, 0.75f, 0.f) == 0, "a new Source");
    // the host may send these changes from its undo and redo, where an edit block would be a new undo step
    check(s.effect->changes > 0 && s.effect->blocks == 0, "without an edit block");
}

// the grids follow Divisions and a new Source again once no point is keyed nor moved
void
testUndoneEdits(Plugin* plugin)
{
    const std::vector<std::string> point12 = {"destination_p12", "destination_n12", "destination_s12", "destination_e12", "destination_w12"};
    {
        Session s(plugin);
        s.overlay->drag(kX, kY, 10., 20.);
        check(!s.follows(7), "after a drag with Auto Key, Divisions has no effect");
        // a host that gives the point its old value back
        s.undoFirstKey(point12);
        s.set("destination_p12", kX, kY);
        check(s.keys("destination_p12") == 0 && s.follows(7), "after its undo, the grids follow Divisions");
        check(is(s.at("destination_p24"), kX, kY), "with the points of the new grid");
    }
    {
        // a host that leaves the point where it was dragged: the grid is still edited, until the point is put back
        Session s(plugin);
        s.overlay->drag(kX, kY, 10., 20.);
        s.undoFirstKey(point12);
        s.point("destination_p12").set(kX + 10., kY + 20.);
        s.changed("destination_p12");
        check(!s.follows(7) && is(s.at("destination_p12"), kX + 10., kY + 20.), "after an undo that leaves the point there, Divisions has no effect");
        s.sourceConnected();
        check(is(s.at("destination_p12"), kX + 10., kY + 20.), "nor has a new Source");
        s.set("destination_p12", kX, kY);
        check(s.follows(7), "the point put back, the grids follow Divisions");
    }
    {
        Session s(plugin);
        s.changed("destinationSetKey");
        check(!s.follows(7), "after Set Key, Divisions has no effect");
        std::vector<std::string> all;
        for (int k = 0; k < 25; ++k) {
            for (const char* suffix : {"p", "n", "s", "e", "w"}) {
                all.push_back( std::string("destination_") + suffix + std::to_string(k) );
            }
        }
        s.undoFirstKey(all);
        check(s.follows(7), "after its undo, the grids follow Divisions");
    }
    {
        // a whole grid moved is an edit too, though it is still regular
        Session s(plugin);
        Overlay& o = *s.overlay;
        s.set("autoKey", false);
        o.down(-20., -20.);
        o.motion(800., 600.);
        o.up(800., 600.);
        o.drag(kX, kY, 10., 20.);
        check(is(s.at("destination_p0"), 10., 20.) && !s.follows(7), "after a drag of the whole grid, Divisions has no effect");
        s.changed("destinationResizeToImage");
        check(is(s.at("destination_p0"), 0., 0.) && s.follows(7), "after Resize to Image, the grids follow Divisions");
    }
}

// the points are not in the panel, but the host's curve editor can edit their keys: secret and enabled. The other
// internal params are disabled too: only the plug-in and scripts set them.
void
testHiddenParams(Plugin* plugin)
{
    Session s(plugin);
    const auto is = [&s](const std::string& name, bool secret, bool enabled) {
        const OFX::Host::Param::Instance* p = s.effect->getParam(name);

        return p && p->getSecret() == secret && p->getEnabled() == enabled;
    };

    for (const std::string grid : {"source", "destination"}) {
        bool points = is(grid + "Points", true, true);
        for (int k = 0; k < 24 * 24; ++k) {
            for (const char* suffix : {"_p", "_n", "_s", "_e", "_w"}) {
                points = points && is(grid + suffix + std::to_string(k), true, true);
            }
        }
        check(points, "the points of the " + grid + " grid are secret and enabled");
        check(is(grid + "FitBottomLeft", true, false) && is(grid + "FitTopRight", true, false), "its fit is secret and disabled");
    }
    check(is("gridColumns", true, false) && is("gridRows", true, false), "so are the numbers of points");
}

void
testAutoVisible(Plugin* plugin)
{
    Session s(plugin);
    const auto output = [&s](int option, bool source, bool destination) {
        if ( MyHost::MyChoiceInstance* p = dynamic_cast<MyHost::MyChoiceInstance*>( s.effect->getParam("output") ) ) {
            p->set(option);
        } else {
            const char* const ids[5] = {"source", "sourceWarped", "destination", "destinationWarped", "morph"};
            s.param<MyHost::MyStrChoiceInstance>("output").set(ids[option]);
        }
        s.changed("output");
        check( s.flag("sourceVisible") == source && s.flag("destinationVisible") == destination, "Auto Visible, output " + std::to_string(option) );
    };

    output(0, true, false);
    output(1, false, true);
    output(2, false, true);
    output(3, true, false);
    output(4, true, true);
    s.set("autoVisible", false);
    output(0, true, true);
    s.set("autoVisible", true);
    check(s.flag("sourceVisible") && !s.flag("destinationVisible"), "Auto Visible, turned on");
    check(s.effect->blocks == 0, "Auto Visible makes no edit block: the host's undo and redo change Output too");
}

// a transition is a morph: both grids are shown
void
testTransition(Plugin* plugin)
{
    Session s(plugin, kOfxImageEffectContextTransition);
    Overlay& o = *s.overlay;

    o.draw();
    check(o.count(kOfxDrawPrimitiveLineStrip) == 20, "a transition shows both grids");
    s.set("sourceVisible", false);
    o.drag(kX, kY, 10., 20.);
    check(is(s.at("destination_p12"), kX + 10., kY + 20.) && is(s.at("source_p12"), kX, kY), "a drag in a transition");
}

// the selection rectangle of the host: ofxNatron.h, extension 7
void
testHostRectangle(Plugin* plugin)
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

    rectangle(kX - 20., kY - 20., kX + kDX + 20., kY + 20.);
    check(o.count(1.f, 0.75f, 0.f) == 2, "the host's rectangle selects");
    o.shift = true;
    rectangle(-20., -20., 20., 20.);
    check(o.count(1.f, 0.75f, 0.f) == 3, "with shift, it adds");
    o.shift = false;
    o.drag(kX, kY, 7., 8.);
    check(is(s.at("destination_p13"), kX + kDX + 7., kY + 8.) && is(s.at("destination_p0"), 7., 8.), "the selection is dragged");
    rectangle(50., 50., 60., 60.);
    check(o.count(1.f, 0.75f, 0.f) == 0, "an empty rectangle clears the selection");
}

void
testOpenGL(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    check(!s.effect->isOverlayInteractV2(), "the V1 overlay is used");
    o.draw();
    check(o.primitives.empty(), "a V1 overlay doesn't use the DrawSuite");
    o.drag(kX, kY, 10., 20.);
    check(is(s.at("destination_p12"), kX + 10., kY + 20.), "a drag");
}

// two grids of 24 x 24 points
void
timeActions(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    const auto ms = [](int n, const auto& f) {
        double best = INFINITY;
        for (int i = 0; i < n; ++i) {
            const auto start = std::chrono::steady_clock::now();
            f(i);
            best = (std::min)( best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() );
        }

        return best;
    };

    for (const char* name : {"gridColumns", "gridRows"}) {
        s.param<MyHost::MyIntegerInstance>(name).set(24);
        s.changed(name);
    }
    s.changed("sourceResizeToImage");
    s.changed("destinationResizeToImage");
    s.set("sourceVisible", true);
    s.set("sourceTranslate", 3., 4.); // both grids are moved
    std::printf("%s", "24 x 24 points, both grids (the fastest of 20, but the pen up, in ms):\n");
    std::printf( "  draw, after a change of the params: %.3f\n", ms(20, [&](int i) { s.set("autoKey", i % 2 == 0); o.draw(); }) );
    s.set("autoKey", true);
    std::printf( "  draw: %.3f\n", ms(20, [&](int) { o.draw(); }) );
    check(o.count(kOfxDrawPrimitiveRectangle) == 2 * 24 * 24, "all the points are drawn");
    std::printf( "  pen motion, nothing taken: %.3f\n", ms(20, [&](int i) { o.motion(kX + i, kY + 0.5 * i); }) );
    o.down(-5., -5.);
    o.motion(800., 600.);
    o.up(800., 600.);
    std::printf( "  draw, all the points selected: %.3f\n", ms(20, [&](int) { o.draw(); }) );
    std::printf( "  pen motion, all the points selected: %.3f\n", ms(20, [&](int i) { o.motion(kX + i, kY + 0.5 * i); }) );
    o.down(3., 4.);
    std::printf( "  pen down on a point: %.3f\n", ms(20, [&](int) { o.escape(); o.down(3., 4.); }) );
    std::printf( "  pen motion, a drag of all the points: %.3f\n", ms(20, [&](int i) { o.motion(4. + i, 5.); }) );
    std::printf( "  draw during that drag: %.3f\n", ms(20, [&](int) { o.draw(); }) );
    std::printf( "  pen up, which sets 5760 params: %.3f\n", ms(1, [&](int) { o.up(30., 5.); }) );
    check(s.keys("source_w575") == 1 && s.keys("destination_p0") == 1, "all the points are keyed");
}
} // namespace

int
main(int argc,
     char* argv[])
{
    const std::string mode = (argc > 2) ? argv[2] : "";
    if (mode != "drawsuite" && mode != "natron" && mode != "opengl") {
        std::fprintf(stderr, "usage: %s PLUGIN_DIRECTORY drawsuite [--time]|natron|opengl\n", argv[0]);

        return 2;
    }
    Host host( (mode == "drawsuite") ? eModeDrawSuite : (mode == "natron") ? eModeNatron : eModeOpenGL );
    OFX::Host::PluginCache* cache = OFX::Host::PluginCache::getPluginCache();
    cache->setCacheVersion("gridwarpOverlay");
    cache->addFileToPath(argv[1]);
    OFX::Host::ImageEffect::PluginCache effects(&host); // outlives the plug-in cache's content
    effects.registerInCache(*cache);
    cache->scanPluginFiles();
    Plugin* plugin = effects.getPluginById("net.sf.openfx.GridWarp");
    if (!plugin) {
        std::printf("FAIL: no net.sf.openfx.GridWarp in %s\n", argv[1]);
        OFX::Host::PluginCache::clearPluginCache();

        return 1;
    }
    if (mode == "drawsuite") {
        testDraw(plugin);
        testSelectionAndDrag(plugin);
        testBothGrids(plugin);
        testSelectionThenBothGrids(plugin);
        testTransform(plugin);
        testMarquee(plugin);
        testKeysAndButtons(plugin);
        testRebuiltGrids(plugin);
        testUndoneEdits(plugin);
        testHiddenParams(plugin);
        testAutoVisible(plugin);
        testTransition(plugin);
        if ( (argc > 3) && (std::strcmp(argv[3], "--time") == 0) ) {
            timeActions(plugin);
        }
    } else if (mode == "natron") {
        testHostRectangle(plugin);
    } else {
        testOpenGL(plugin);
    }
    OFX::Host::PluginCache::clearPluginCache();

    return SxCheck::summary( ("functional_gridwarp_overlay_" + mode).c_str() );
}
