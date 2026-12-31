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
//   keys and edit blocks that they set, Auto Key, Auto Visible, Set Key and Delete Key, which edits keep the grids
//   from following the Source, also after an undo, and what Divisions does to edited and animated grids,
//   the tools, Ripple, and the labels of the points;
// - natron: a host that draws the selection rectangle and sends it to the plug-in, and has a viewer toolbar;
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
#include <functional>
#include <map>
#include <memory>
#include <numeric>
#include <random>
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

#include "Distortion/GridWarpMesh.h"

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

// A param linked to another node's: it keeps its value
class LinkedInteger
    : public MyHost::MyIntegerInstance
{
public:
    using MyHost::MyIntegerInstance::MyIntegerInstance;
    OfxStatus set(int /*v*/) override { return kOfxStatOK; }
    OfxStatus set(OfxTime /*time*/, int /*v*/) override { return kOfxStatOK; }
};

class LinkedString
    : public MyHost::MyStringInstance
{
public:
    using MyHost::MyStringInstance::MyStringInstance;
    OfxStatus set(const char* /*v*/) override { return kOfxStatOK; }
    OfxStatus set(OfxTime /*time*/, const char* /*v*/) override { return kOfxStatOK; }
};

// The coordinates of a point that have an expression
enum ExpressionEnum
{
    eExpressionNone = 0,
    eExpressionX = 1,
    eExpressionY = 2,
    eExpressionBoth = eExpressionX | eExpressionY,
};

// A position with the expressions x = 384 + 2 frame or y = 288. As in Natron, two keys that are not there are reported: with
// an expression on x, instead of the real ones, or, in later versions (keysShown), with any expression, only if there are none
class ExpressionPoint
    : public MyHost::MyDouble2DInstance
{
public:
    ExpressionPoint(MyHost::MyEffectInstance* effect,
                    const std::string& name,
                    OFX::Host::Param::Descriptor& descriptor,
                    ExpressionEnum expression,
                    bool keysShown)
        : MyHost::MyDouble2DInstance(effect, name, descriptor)
        , _expression(expression)
        , _keysShown(keysShown)
    {
    }

    OfxStatus get(double& x, double& y) override { return get(0., x, y); }
    OfxStatus get(OfxTime time, double& x, double& y) override
    {
        const OfxStatus stat = MyHost::MyDouble2DInstance::get(time, x, y);
        x = (_expression & eExpressionX) ? 384. + 2. * time : x;
        y = (_expression & eExpressionY) ? 288. : y;

        return stat;
    }
    OfxStatus getNumKeys(unsigned int& n) const override
    {
        n = 2;

        return madeUpKeys() ? kOfxStatOK : MyHost::MyDouble2DInstance::getNumKeys(n);
    }
    OfxStatus getKeyTime(int nth, OfxTime& time) const override
    {
        time = nth;

        return madeUpKeys() ? kOfxStatOK : MyHost::MyDouble2DInstance::getKeyTime(nth, time);
    }

private:
    bool madeUpKeys() const
    {
        unsigned int n = 0;
        MyHost::MyDouble2DInstance::getNumKeys(n);

        return _keysShown ? (n == 0) : ( (_expression & eExpressionX) != 0 );
    }

    const ExpressionEnum _expression;
    const bool _keysShown;
};

// A position whose keys are changed while the effect renders. As in Natron, the values are up to date at once, but the keys
// that are reported stay those of before the render until it ends.
class RenderedPoint
    : public MyHost::MyDouble2DInstance
{
public:
    using MyHost::MyDouble2DInstance::MyDouble2DInstance;

    void setRendering(bool rendering)
    {
        _rendering = false;
        _keys.clear();
        unsigned int n = 0;
        getNumKeys(n);
        for (unsigned int i = 0; i < n; ++i) {
            OfxTime time = 0.;
            getKeyTime(static_cast<int>(i), time);
            _keys.push_back(time);
        }
        _rendering = rendering;
    }

    OfxStatus getNumKeys(unsigned int& n) const override
    {
        n = static_cast<unsigned int>( _keys.size() );

        return _rendering ? kOfxStatOK : MyHost::MyDouble2DInstance::getNumKeys(n);
    }
    OfxStatus getKeyTime(int nth, OfxTime& time) const override
    {
        if (!_rendering) {
            return MyHost::MyDouble2DInstance::getKeyTime(nth, time);
        }
        time = _keys.at(nth);

        return kOfxStatOK;
    }

private:
    bool _rendering = false;
    std::vector<double> _keys; // at the start of the render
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
        if (notifies) {
            MyHost::MyEffectInstance::paramChangedByPlugin(param);
        }
    }

    OFX::Host::Param::Instance* newParam(const std::string& name, OFX::Host::Param::Descriptor& descriptor) override
    {
        if ( linkedSize && (name == "gridColumns" || name == "gridRows") ) {
            return new LinkedInteger(this, name, descriptor);
        }
        if (linkedSize && name == "gridLayout") {
            return new LinkedString(this, name, descriptor);
        }
        if (expression != eExpressionNone && name == "destination_p12") {
            return new ExpressionPoint(this, name, descriptor, expression, keysShown);
        }
        if (name == "destination_p12") {
            return new RenderedPoint(this, name, descriptor);
        }

        return MyHost::MyEffectInstance::newParam(name, descriptor);
    }

    OfxStatus vmessage(const char* /*type*/, const char* /*id*/, const char* /*format*/, va_list /*args*/) override
    {
        ++messages;

        return kOfxStatOK;
    }

    // an input whose format is 0 to format, in canonical coordinates
    class Input
        : public MyHost::MyClipInstance
    {
    public:
        using MyHost::MyClipInstance::MyClipInstance;
        OfxRectI getFormat() const override
        {
            const OfxPointD& format = static_cast<const Effect*>(_effect)->format;

            return {0, 0, static_cast<int>( std::lround( format.x / _effect->getProjectPixelAspectRatio() ) ), static_cast<int>(format.y)};
        }
    };

    OFX::Host::ImageEffect::ClipInstance* newClipInstance(OFX::Host::ImageEffect::Instance* plugin, OFX::Host::ImageEffect::ClipDescriptor* descriptor, int index) override
    {
        return descriptor->isOutput() ? MyHost::MyEffectInstance::newClipInstance(plugin, descriptor, index) : new Input(this, descriptor);
    }

    static bool linkedSize; // of the next instances, as expression
    static ExpressionEnum expression;
    static bool keysShown;
    // false for a host that doesn't tell the plug-in about the plug-in's own changes: a slide of Divisions is much faster
    bool notifies = true;
    OfxPointD format = {768., 576.};
    int messages = 0;
    int blocks = 0, depth = 0, changes = 0, changesOutOfBlock = 0;
};

bool Effect::linkedSize = false;
ExpressionEnum Effect::expression = eExpressionNone;
bool Effect::keysShown = false;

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
            _properties.setIntProperty(kOfxPropVersion, 2, 0);
            _properties.setIntProperty(kOfxPropVersion, 6, 1);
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

    struct Text
    {
        std::string text;
        OfxPointD position;
        OfxRGBAColourF colour;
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
    OfxStatus drawText(const char* text, const OfxPointD* pos, int /*alignment*/) override
    {
        texts.push_back( {text, *pos, _colour} );

        return kOfxStatOK;
    }

    OfxStatus drawPrimitive(OfxDrawPrimitive type, const OfxPointD* points, int count) override
    {
        primitives.push_back( {type, _colour, std::vector<OfxPointD>(points, points + count)} );

        return kOfxStatOK;
    }

    OfxStatus draw()
    {
        primitives.clear();
        texts.clear();

        return drawAction(time, renderScale, 0, &_picker);
    }

    // each returns true if the overlay trapped the event
    bool down(double x, double y) { return penDownAction(time, renderScale, 0, &_picker, {x, y}, {0, 0}, 1.) == kOfxStatOK; }
    bool motion(double x, double y) { return penMotionAction(time, renderScale, 0, &_picker, {x, y}, {0, 0}, 1.) == kOfxStatOK; }
    bool up(double x, double y) { return penUpAction(time, renderScale, 0, &_picker, {x, y}, {0, 0}, 0.) == kOfxStatOK; }
    void focusLost() { loseFocusAction(time, renderScale, 0, &_picker); }
    bool key(int symbol) { char s[1] = ""; return keyDownAction(time, renderScale, 0, &_picker, symbol, s) == kOfxStatOK; }
    bool repeat(int symbol) { char s[1] = ""; return keyRepeatAction(time, renderScale, 0, &_picker, symbol, s) == kOfxStatOK; }
    bool escape() { return key(kOfxKey_Escape); }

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
    std::vector<Text> texts;

private:
    OfxRGBAColourF _colour = {0.f, 0.f, 0.f, 0.f};
    OfxRGBAColourD _picker = {-1., -1., -1., -1.};
};

bool
is(const OfxPointD& p,
   double x,
   double y)
{
    return std::fabs(p.x - x) < 1e-6 && std::fabs(p.y - y) < 1e-6;
}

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

    int integer(const std::string& name) const
    {
        int v = 0;
        param<MyHost::MyIntegerInstance>(name).get(v);

        return v;
    }

    std::string layout() const
    {
        std::string v;
        param<MyHost::MyStringInstance>("gridLayout").get(v);

        return v;
    }

    // the user sets Divisions
    void setDivisions(int divisions) const
    {
        param<MyHost::MyIntegerInstance>("divisions").set(divisions);
        changed("divisions");
        check(integer("gridColumns") == divisions && integer("gridRows") == divisions, "both grids have Divisions points");
    }

    // the user sets Divisions: is it a new regular grid?
    bool rebuilds(int divisions) const
    {
        setDivisions(divisions);
        const std::string last = std::to_string(divisions * divisions - 1);

        return layout().empty() && is(at("destination_p0"), 0., 0.) && is(at("destination_p" + last), 768., 576.) &&
               keys("destination_p0") == 0 && keys("destination_e" + last) == 0;
    }

    // the slot of each point, row by row
    std::vector<int> slots() const
    {
        return GridWarpMesh::layoutFromString(layout(), integer("gridColumns"), integer("gridRows"), 24 * 24).slots;
    }

    // the param of the point (i, j): p, n, s, e or w
    std::string name(const std::string& grid, const char* what, int i, int j) const
    {
        return grid + "_" + what + std::to_string(slots()[j * integer("gridColumns") + i]);
    }

    GridWarpMesh::Grid grid(const std::string& name, double time = 1.) const
    {
        GridWarpMesh::Grid g;
        g.cols = integer("gridColumns");
        g.rows = integer("gridRows");
        for (int slot : slots()) {
            const auto get = [&](const char* what) {
                const OfxPointD v = at(name + "_" + what + std::to_string(slot), time);

                return GridWarpMesh::Point{v.x, v.y};
            };
            g.pts.push_back( {get("p"), get("n"), get("s"), get("e"), get("w")} );
        }

        return g;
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

    // the option of a choice param, or of a string choice param, whose host has them
    void choose(const std::string& name, int option, const char* id) const
    {
        if ( MyHost::MyChoiceInstance* p = dynamic_cast<MyHost::MyChoiceInstance*>( effect->getParam(name) ) ) {
            p->set(option);
        } else {
            param<MyHost::MyStrChoiceInstance>(name).set(id);
        }
        changed(name);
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

// The largest distance between the points and tangents of two grids of the same size (infinite if they aren't)
double
difference(const GridWarpMesh::Grid& a,
           const GridWarpMesh::Grid& b)
{
    if (a.cols != b.cols || a.rows != b.rows) {
        return INFINITY;
    }
    double d = 0.;
    for (size_t k = 0; k < a.pts.size(); ++k) {
        const GridWarpMesh::Point* p[2][5];
        int g = 0;
        for (const GridWarpMesh::Grid* grid : {&a, &b}) {
            const GridWarpMesh::GridPoint& q = grid->pts[k];
            const GridWarpMesh::Point* all[5] = {&q.p, &q.n, &q.s, &q.e, &q.w};
            std::copy(all, all + 5, p[g++]);
        }
        for (int i = 0; i < 5; ++i) {
            d = (std::max)( d, std::hypot(p[0][i]->x - p[1][i]->x, p[0][i]->y - p[1][i]->y) );
        }
    }

    return d;
}

// the grids are rebuilt by Divisions and follow a new Source again once no point is keyed nor moved
void
testUndoneEdits(Plugin* plugin)
{
    const std::vector<std::string> point12 = {"destination_p12", "destination_n12", "destination_s12", "destination_e12", "destination_w12"};
    {
        Session s(plugin);
        s.overlay->drag(kX, kY, 10., 20.);
        // a host that gives the point its old value back
        s.undoFirstKey(point12);
        s.set("destination_p12", kX, kY);
        check(s.keys("destination_p12") == 0 && s.rebuilds(7), "after the undo of a drag, Divisions rebuilds the grids");
        check(is(s.at("destination_p24"), kX, kY), "with the points of the new grid");
    }
    {
        // a host that leaves the point where it was dragged: the grid is still edited, until the point is put back
        Session s(plugin);
        s.overlay->drag(kX, kY, 10., 20.);
        s.undoFirstKey(point12);
        s.point("destination_p12").set(kX + 10., kY + 20.);
        s.changed("destination_p12");
        s.sourceConnected();
        check(is(s.at("destination_p12"), kX + 10., kY + 20.), "after an undo that leaves the point there, a new Source has no effect");
        s.set("destination_p12", kX, kY);
        check(s.rebuilds(7), "the point put back, Divisions rebuilds the grids");
    }
    {
        Session s(plugin);
        s.changed("destinationSetKey");
        std::vector<std::string> all;
        for (int k = 0; k < 25; ++k) {
            for (const char* suffix : {"p", "n", "s", "e", "w"}) {
                all.push_back( std::string("destination_") + suffix + std::to_string(k) );
            }
        }
        s.undoFirstKey(all);
        check(s.rebuilds(7), "after the undo of Set Key, Divisions rebuilds the grids");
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
        s.sourceConnected();
        check(is(s.at("destination_p0"), 10., 20.), "after a drag of the whole grid, a new Source has no effect");
        s.changed("destinationResizeToImage");
        check(is(s.at("destination_p0"), 0., 0.) && s.rebuilds(7), "after Resize to Image, Divisions rebuilds the grids");
    }
}

// What the host's undo knows: the points of both grids, their fit, and the numbers. As in Natron, the undo of an edit
// block sets the params that the block changed, and that of Divisions only sets it: the plug-in does the rest.
typedef std::map< std::string, std::vector<double> > Snapshot;

Snapshot
snapshot(const Session& s)
{
    Snapshot all;
    const auto add = [&](const std::string& name) {
        std::vector<double>& v = all[name];
        const MyHost::MyDouble2DInstance& p = s.point(name);
        for (unsigned int i = 0; i < s.keys(name); ++i) {
            OfxTime t = 0.;
            p.getKeyTime(static_cast<int>(i), t);
            const OfxPointD at = s.at(name, t);
            v.insert( v.end(), {t, at.x, at.y} );
        }
        if ( v.empty() ) {
            const OfxPointD at = s.at(name);
            v = {at.x, at.y};
        }
    };
    for (const std::string grid : {"source", "destination"}) {
        for (const char* suffix : {"_p", "_n", "_s", "_e", "_w"}) {
            for (int k = 0; k < 24 * 24; ++k) {
                add(grid + suffix + std::to_string(k));
            }
        }
        add(grid + "FitBottomLeft");
        add(grid + "FitTopRight");
    }
    for (const char* name : {"gridColumns", "gridRows", "gridDivisions", "divisions"}) {
        if ( s.effect->getParam(name) ) {
            all[name] = {static_cast<double>( s.integer(name) )};
        }
    }
    const std::string layout = s.layout();
    all["gridLayout"].assign( layout.begin(), layout.end() );

    return all;
}

// sets the params that differ between two snapshots
void
undo(const Session& s,
     const Snapshot& from,
     const Snapshot& to)
{
    for (const auto& p : to) {
        const std::vector<double>& v = p.second;
        if (from.at(p.first) == v) {
            continue;
        }
        if (p.first == "gridLayout") {
            s.param<MyHost::MyStringInstance>(p.first).set( std::string( v.begin(), v.end() ).c_str() );
        } else if (v.size() == 1) {
            s.param<MyHost::MyIntegerInstance>(p.first).set( static_cast<int>(v[0]) );
        } else {
            s.point(p.first).deleteAllKeys();
            for (size_t i = 0; i + 2 < v.size(); i += 3) {
                s.point(p.first).set(v[i], v[i + 1], v[i + 2]);
            }
            if (v.size() == 2) {
                s.point(p.first).set(v[0], v[1]);
            }
        }
    }
    s.changed("gridColumns");
}

// both grids bent, the destination keyed: every point at 1 and 11, and the point 12 at 21 too
void
bend(Session& s)
{
    for (const std::string grid : {"source", "destination"}) {
        for (int k = 0; k < 25; ++k) {
            int i = 0;
            for (const char* suffix : {"_p", "_n", "_s", "_e", "_w"}) {
                const std::string name = grid + suffix + std::to_string(k);
                const OfxPointD v = s.at(name);
                const double x = v.x + 12. * std::sin(1. + 3. * k + 5. * i), y = v.y + 12. * std::cos(2. + 7. * k + 3. * i);
                if (grid == "source") {
                    s.point(name).set(x, y);
                } else {
                    s.point(name).set(1., x, y);
                    s.point(name).set(11., 1.1 * x, y + 5.);
                    if (k == 12) {
                        s.point(name).set(21., x - 9., y);
                    }
                }
                ++i;
            }
        }
    }
    s.changed("source_p0");
    s.effect->changes = s.effect->blocks = 0;
}

// every point of the source moved, and one of the destination; or both grids bent, with keys
void
editGrids(Session& s,
          bool keyed)
{
    if (keyed) {
        bend(s);

        return;
    }
    for (int k = 0; k < 25; ++k) {
        const std::string name = "source_p" + std::to_string(k);
        const OfxPointD v = s.at(name);
        s.point(name).set(v.x + k, v.y - 2. * k);
    }
    s.set("destination_p12", 390., 280.);
}

// Divisions on edited grids: resampled, at all times, and back
void
testDivisions(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    const std::vector<double> halves = {0., 0.5, 1., 1.5, 2., 2.5, 3., 3.5, 4.};

    bend(s);
    o.draw(); // the overlay reads Divisions
    const GridWarpMesh::Grid source = s.grid("source");
    GridWarpMesh::Grid destination[4];
    const double times[4] = {1., 6., 11., 21.}; // 6 is between keys
    for (int t = 0; t < 4; ++t) {
        destination[t] = s.grid("destination", times[t]);
    }
    const auto original = [&](const std::string& what) {
        double d = difference(s.grid("source"), source);
        for (int t = 0; t < 4; ++t) {
            d = (std::max)( d, difference(s.grid("destination", times[t]), destination[t]) );
        }
        check(d == 0. && s.layout().empty() && s.keys("destination_e12") == 3 && s.keys("destination_e0") == 2 && s.keys("source_p0") == 0, what);
    };

    s.setDivisions(9);
    check(difference( s.grid("source"), GridWarpMesh::resampled(source, halves, halves) ) < 1e-9, "Divisions cuts an edited grid");
    for (int t = 0; t < 4; ++t) {
        check(difference( s.grid("destination", times[t]), GridWarpMesh::resampled(destination[t], halves, halves) ) < 1e-9,
              "and an animated one, at the time " + std::to_string(times[t]));
    }
    check(s.name("destination", "p", 4, 4) == "destination_p12" && s.keys("destination_p12") == 3, "a point that stays keeps its param and its keys");
    check(s.keys( s.name("destination", "e", 3, 4) ) == 3 && s.keys( s.name("destination", "e", 1, 0) ) == 2, "a new point is keyed where a point around it is");
    check(s.keys( s.name("source", "e", 3, 4) ) == 0, "and not where none is");
    check(s.effect->blocks == 0, "without an edit block: the host's undo and redo change Divisions too");
    const GridWarpMesh::Grid nine = s.grid("destination", 6.);
    const std::string layout = s.layout();
    s.changed("divisions");
    check(s.layout() == layout, "a host that has set the grids itself, and then reports Divisions, changes nothing");
    s.setDivisions(5);
    original("the previous Divisions gives the previous grids back");
    s.setDivisions(9);
    check(difference(s.grid("destination", 6.), nine) == 0., "and the next one, the resampled ones");

    // from the edited grids, not from a resampling of them
    s.setDivisions(4);
    s.setDivisions(17);
    std::vector<double> quarters;
    for (int i = 0; i <= 16; ++i) {
        quarters.push_back(i / 4.);
    }
    check(difference( s.grid("source"), GridWarpMesh::resampled(source, quarters, quarters) ) < 1e-9, "after other numbers, the grid is cut from the edited one");
    for (int divisions : {4, 9, 5}) {
        s.setDivisions(divisions); // as an undo of each
    }
    original("all undone");

    // the undo of Restore Defaults: the host sets everything, then reports all the params
    const Snapshot before = snapshot(s);
    s.set("source_p3", 300., 10.);
    s.setDivisions(9);
    s.changed("divisions");
    undo(s, snapshot(s), before);
    s.changed("divisions");
    check(snapshot(s) == before, "all set by the host, Divisions included");

    // too many points for the slots of the old ones to stay free
    s.setDivisions(20);
    check(difference(s.grid("source", 1.), source) == INFINITY, "20 x 20 points");
    s.setDivisions(19);
    o.draw();
    s.set("destination_p0", -50., -60.); // edited: the next one starts from there
    const GridWarpMesh::Grid edited = s.grid("destination");
    s.setDivisions(20);
    s.setDivisions(19);
    check(difference(s.grid("destination"), edited) < 1e-9, "back from more points than there are free params");
}

// The host may merge the changes of a slider or of the arrow keys into one undo step, which goes back to the first number
// at once; a typed number is a step of its own
void
testMergedDivisions(Plugin* plugin)
{
    for (const bool keyed : {false, true}) {
        const std::string what = keyed ? ", with keys" : "";
        Session s(plugin);
        editGrids(s, keyed);
        // typed 9, then a slide to 12, then one down to 4 and up to 7
        std::vector<Snapshot> states(1, snapshot(s));
        const std::vector< std::vector<int> > steps = {{9}, {10, 11, 12}, {11, 10, 9, 8, 7, 6, 5, 4, 5, 6, 7}};
        const std::vector<int> numbers = {5, 9, 12, 7};
        for (const std::vector<int>& step : steps) {
            for (int divisions : step) {
                s.setDivisions(divisions);
            }
            states.push_back( snapshot(s) );
        }
        for (int round = 0; round < 2; ++round) {
            for (size_t i = numbers.size() - 1; i > 0; --i) {
                s.setDivisions(numbers[i - 1]);
                check(snapshot(s) == states[i - 1], "the undo of a merged step, to " + std::to_string(numbers[i - 1]) + what);
            }
            for (size_t i = 1; i < numbers.size(); ++i) {
                s.setDivisions(numbers[i]);
                check(snapshot(s) == states[i], "its redo, to " + std::to_string(numbers[i]) + what);
            }
        }
    }
}

// Numbers of Divisions that drop lines lead different grids to the same smaller one: an undo gives those that it came from
void
testDivisionsAndLostEdits(Plugin* plugin)
{
    const auto move = [](Session& s, const char* name, double x) {
        const OfxPointD v = s.at(name);
        s.set(name, v.x + x, v.y);
    };
    const auto both = [](const Session& s) { return std::make_pair( s.grid("source"), s.grid("destination") ); };
    const auto is = [](const Session& s, const std::pair<GridWarpMesh::Grid, GridWarpMesh::Grid>& grids) {
        return difference(s.grid("source"), grids.first) == 0. && difference(s.grid("destination"), grids.second) == 0.;
    };
    {
        // an edit between two visits of 3, which has no trace of it; then a slide
        Session s(plugin);
        move(s, "destination_p12", 20.);
        s.setDivisions(3);
        s.setDivisions(5);
        move(s, "destination_p6", 61.);
        const auto edited = both(s);
        s.setDivisions(4);
        s.setDivisions(3);
        const auto three = both(s);
        for (int round = 0; round < 2; ++round) {
            s.setDivisions(5);
            check(is(s, edited), "the undo of a slide keeps the edit before it");
            s.setDivisions(3);
            check(is(s, three), "and its redo");
        }
    }
    {
        // the edit is undone: its grids don't come back
        Session s(plugin);
        move(s, "destination_p12", 20.);
        const auto first = both(s);
        s.setDivisions(3);
        const auto three = both(s);
        s.setDivisions(5);
        move(s, "destination_p6", 61.);
        s.setDivisions(3);
        s.setDivisions(5);
        move(s, "destination_p6", -61.);
        for (int round = 0; round < 2; ++round) {
            s.setDivisions(3);
            check(is(s, three), "Divisions 3 again, after an edit that was undone");
            s.setDivisions(5);
            check(is(s, first), "its undo doesn't bring the edit back");
        }
    }
    {
        // regular grids that were fitted to another format
        Session s(plugin);
        s.setDivisions(9);
        const auto nine = both(s);
        s.setDivisions(5);
        s.effect->format = {960., 540.};
        s.changed("destinationResizeToImage");
        s.effect->format = {768., 576.};
        const auto fitted = both(s);
        for (int n = 6; n <= 9; ++n) {
            s.setDivisions(n);
        }
        for (int round = 0; round < 2; ++round) {
            s.setDivisions(5);
            check(is(s, fitted), "the undo of a slide keeps the format of the destination");
            s.setDivisions(9);
            check(is(s, nine), "and its redo");
        }
    }
    {
        // two edits, each lost in 3, in two slides: all undone, one step after the other
        Session s(plugin);
        move(s, "destination_p12", 20.);
        const auto first = both(s);
        s.setDivisions(3);
        s.setDivisions(9);
        const auto nine = both(s);
        move(s, "destination_p10", 30.);
        const auto edited = both(s);
        s.setDivisions(5);
        s.setDivisions(3);
        s.setDivisions(9);
        check(is(s, edited), "the second slide undone");
        move(s, "destination_p10", -30.);
        check(is(s, nine), "the edit undone");
        s.setDivisions(5);
        check(is(s, first), "the first slide undone gives its own grids back, not those that the second one went through");
    }
}

// Divisions of a grid that already has that number of lines: nothing changes, and nor does its undo
void
testDivisionsOfSubdivided(Plugin* plugin)
{
    Session s(plugin);

    bend(s);
    s.setDivisions(9);
    s.set("source_p0", 3., 4.);
    // as Natron's Restore Defaults and its undo leave it: 9 x 9 points, for a Divisions of 5
    for (const char* name : {"divisions", "gridDivisions"}) {
        if ( s.effect->getParam(name) ) {
            s.param<MyHost::MyIntegerInstance>(name).set(5);
        }
    }
    s.changed("source_p0");
    const GridWarpMesh::Grid source = s.grid("source");
    s.setDivisions(9);
    check(difference(s.grid("source"), source) == 0., "a grid that has Divisions lines stays");
    s.param<MyHost::MyIntegerInstance>("divisions").set(5);
    s.changed("divisions");
    check(difference(s.grid("source"), source) == 0., "and the undo leaves it too");
}

// Regular grids are over the format of the Source, which may have changed since they had this number of points; not one
// that was over another format
void
testDivisionsAndFormat(Plugin* plugin)
{
    const auto over = [](Session& s, const char* grid, double x, double y, int n) {
        return difference( s.grid(grid), GridWarpMesh::defaultGrid({0., 0., x, y}, n, n) ) < 1e-9;
    };
    {
        Session s(plugin);
        s.setDivisions(9);
        s.effect->format = {960., 540.};
        s.setDivisions(5);
        check(over(s, "source", 960., 540., 5) && over(s, "destination", 960., 540., 5), "the previous Divisions, over the new format");
        s.setDivisions(9);
        check(over(s, "source", 960., 540., 9) && over(s, "destination", 960., 540., 9), "and the next one");
    }
    {
        Session s(plugin);
        s.effect->format = {960., 540.};
        s.changed("destinationResizeToImage");
        s.effect->format = {768., 576.};
        const Snapshot before = snapshot(s);
        s.setDivisions(9);
        check(over(s, "destination", 768., 576., 9), "Divisions rebuilds both grids over the Source");
        s.setDivisions(5);
        check(snapshot(s) == before && over(s, "destination", 960., 540., 5), "its undo gives a grid over another format back");
    }
    {
        Session s(plugin);
        s.set("destination_p12", 390., 280.);
        const GridWarpMesh::Grid edited = s.grid("destination");
        s.setDivisions(9);
        s.effect->format = {960., 540.};
        s.setDivisions(5);
        check(difference(s.grid("destination"), edited) == 0. && over(s, "source", 768., 576., 5), "edited grids don't follow the format");
    }
}

// the host refuses a new number of points (in Natron, a clone): no point changes
void
testLinkedSize(Plugin* plugin)
{
    Effect::linkedSize = true;
    Session s(plugin);
    Effect::linkedSize = false;
    const auto refused = [&s](const std::string& what, const auto& f) {
        const Snapshot before = snapshot(s);
        f();
        Snapshot after = snapshot(s);
        for (const char* name : {"divisions", "gridDivisions"}) {
            if ( after.count(name) ) {
                after[name] = before.at(name);
            }
        }
        check(after == before, what + " changes nothing if the number of points is linked");
    };
    const auto divisions = [&s](int n) {
        s.param<MyHost::MyIntegerInstance>("divisions").set(n);
        s.changed("divisions");
    };

    refused("Divisions, on a regular grid,", [&] { divisions(9); });
    divisions(5);
    bend(s);
    refused("Divisions", [&] { divisions(9); });
    refused("its undo", [&] { divisions(5); });
    // (between two points of the bottom row, then on the column 1)
    Overlay& o = *s.overlay;
    GridWarpMesh::Point net[4][4];
    GridWarpMesh::bezierPatchNet(s.grid("destination"), 1, 0, net);
    const GridWarpMesh::Point p = GridWarpMesh::bezierPatchPoint(net, 0.5, 0.), q = GridWarpMesh::bezierPatchPoint(net, 0., 0.5);
    s.choose("tool", 1, "insert");
    refused("Insert", [&] { o.click(p.x, p.y); });
    s.choose("tool", 2, "delete");
    refused("Delete", [&] { o.click(q.x, q.y); });
    s.changed("subdivide");
    divisions(9); // more points than the grids have
    s.choose("tool", 3, "drawBoundary");
    refused("Draw Boundary", [&] { o.down(500., 100.); o.up(300., 400.); });
}

// Insert: a click on a line, at all times
void
testInsert(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    bend(s);
    s.choose("tool", 1, "insert");
    o.time = 6.; // between keys: the current time plays no part
    const GridWarpMesh::Grid source = s.grid("source", 6.), destination = s.grid("destination", 6.), later = s.grid("destination", 16.);
    // on the bottom row of the destination, between the columns 1 and 2
    GridWarpMesh::Point net[4][4];
    GridWarpMesh::bezierPatchNet(destination, 1, 0, net);
    const GridWarpMesh::Point p = GridWarpMesh::bezierPatchPoint(net, 0.3, 0.);
    check(!o.motion(p.x, p.y), "a motion on a line");
    o.draw();
    check(o.count(kOfxDrawPrimitiveLineStrip) == 11 && linesThrough(o, p.x, p.y) == 1, "shows the line to insert");
    check(s.effect->changes == 0, "and changes nothing");
    o.click(p.x, p.y);
    const std::vector<double> u = {0., 1., 1.3, 2., 3., 4.}, v = {0., 1., 2., 3., 4.};
    check(s.integer("gridColumns") == 6 && s.integer("gridRows") == 5, "a click on a row inserts a column");
    check(difference( s.grid("destination", 6.), GridWarpMesh::resampled(destination, u, v) ) < 1e-6, "at the pen, in the destination");
    check(difference( s.grid("destination", 16.), GridWarpMesh::resampled(later, u, v) ) < 1e-6, "at another time too");
    check(difference( s.grid("source", 6.), GridWarpMesh::resampled(source, u, v) ) < 1e-6, "and at the same place of the hidden source");
    check(s.effect->blocks == 1 && s.effect->changesOutOfBlock == 0, "in one edit block");
    check(s.name("destination", "p", 3, 2) == "destination_p12" && s.keys("destination_p12") == 3 && s.keys("destination_e12") == 3, "a point that stays keeps its param and its keys");
    check(s.keys( s.name("destination", "p", 2, 0) ) == 2 && s.keys( s.name("destination", "n", 2, 2) ) == 3, "the new points have the keys of their neighbours");
    check(s.keys( s.name("source", "p", 2, 0) ) == 0, "and none where the neighbours have none");
    o.draw();
    check(o.count(kOfxDrawPrimitiveLineStrip) == 11 && o.count(kOfxDrawPrimitiveRectangle) == 30, "the new line is drawn");

    // a row, by a click on a column
    s.effect->blocks = 0;
    GridWarpMesh::bezierPatchNet(s.grid("destination", 6.), 0, 3, net);
    const GridWarpMesh::Point q = GridWarpMesh::bezierPatchPoint(net, 0., 0.5);
    o.click(q.x, q.y);
    check(s.integer("gridColumns") == 6 && s.integer("gridRows") == 6 && s.effect->blocks == 1, "a click on a column inserts a row");

    // elsewhere, locked, full
    const GridWarpMesh::Point corner = s.grid("destination", 6.).pts[0].p;
    check(!o.down(corner.x, corner.y) && !o.up(corner.x, corner.y), "nothing at a point");
    s.set("destinationLocked", true);
    s.effect->changes = 0;
    GridWarpMesh::bezierPatchNet(s.grid("destination", 6.), 0, 0, net);
    const GridWarpMesh::Point r = GridWarpMesh::bezierPatchPoint(net, 0.5, 0.);
    check(o.down(r.x, r.y) && s.effect->messages == 0, "the pen down on a locked grid");
    check(o.up(r.x, r.y) && s.effect->messages == 1 && s.effect->changes == 0, "says that it is locked, at the pen up");
    Session full(plugin);
    full.choose("tool", 1, "insert");
    for (int i = 0; i < 25; ++i) {
        const GridWarpMesh::Grid g = full.grid("destination");
        int widest = 0;
        for (int c = 1; c + 1 < g.cols; ++c) {
            if (g.pts[c + 1].p.x - g.pts[c].p.x > g.pts[widest + 1].p.x - g.pts[widest].p.x) {
                widest = c;
            }
        }
        full.overlay->click( (g.pts[widest].p.x + g.pts[widest + 1].p.x) / 2., 0. );
    }
    check(full.integer("gridColumns") == 24 && full.effect->blocks == 19 && full.effect->messages == 6, "at most 24 columns, and a message past them");
    full.overlay->motion(12., 0.);
    check(full.overlay->draw() == kOfxStatOK && full.overlay->count(kOfxDrawPrimitiveLineStrip) == 29, "and no preview past them");
}

// The undo of Restore Defaults brings back an inserted line, and Divisions (5), which is reported too
void
testInsertThenDefaults(Plugin* plugin)
{
    Session s(plugin);

    bend(s);
    s.choose("tool", 1, "insert");
    const Snapshot defaults = snapshot( Session(plugin) );
    GridWarpMesh::Point net[4][4];
    GridWarpMesh::bezierPatchNet(s.grid("destination"), 1, 0, net);
    const GridWarpMesh::Point p = GridWarpMesh::bezierPatchPoint(net, 0.3, 0.);
    s.overlay->click(p.x, p.y);
    const Snapshot inserted = snapshot(s);
    check(s.integer("gridColumns") == 6, "an inserted column");
    undo(s, inserted, defaults);
    s.changed("divisions");
    undo(s, snapshot(s), inserted);
    s.changed("divisions");
    check(snapshot(s) == inserted, "Restore Defaults, undone, brings the inserted column back");
}

// the params of the points that the grids have
Snapshot
points(const Session& s)
{
    const Snapshot all = snapshot(s);
    Snapshot used;
    const std::vector<int> slots = s.slots();
    for (const std::string grid : {"source_", "destination_"}) {
        for (const char* what : {"p", "n", "s", "e", "w"}) {
            for (int slot : slots) {
                used.insert( *all.find( grid + what + std::to_string(slot) ) );
            }
        }
    }
    used.insert( *all.find("gridLayout") );

    return used;
}

// A tool, then a slide of Divisions that the host merges into one undo step: undone, redone, twice
void
undoToolAndMergedDivisions(Plugin* plugin,
                           const std::string& name,
                           const std::function<void(Session&)>& tool)
{
    for (const bool keyed : {false, true}) {
        Session s(plugin);
        const auto divisions = [&s](int n) {
            s.param<MyHost::MyIntegerInstance>("divisions").set(n);
            s.changed("divisions");
        };
        editGrids(s, keyed);
        const Snapshot before = snapshot(s);
        tool(s);
        const Snapshot after = snapshot(s);
        check(before != after, name + " edits the grids");
        for (int last : {7, 12, 14, 20}) {
            const std::string what = name + ", then Divisions up to " + std::to_string(last) + (keyed ? ", with keys" : "") + ": ";
            s.effect->notifies = (last == 7);
            for (int n = 6; n <= last; ++n) {
                s.setDivisions(n);
            }
            const Snapshot end = points(s);
            for (int round = 0; round < 2; ++round) {
                divisions(5);
                check(snapshot(s) == after, what + "Divisions undone at once");
                undo(s, after, before);
                check(snapshot(s) == before, what + "the tool undone");
                undo(s, before, after);
                divisions(last);
                check(points(s) == end, what + "both redone"); // the unused params may keep what they had before the tool
            }
            divisions(5); // where the next slide starts
        }
    }
}

// a tool of the viewer, from a pen down to a pen up
std::function<void(Session&)>
penTool(int option,
        const char* id,
        const OfxPointD& from,
        const OfxPointD& to)
{
    return [=](Session& s) {
        s.choose("tool", option, id);
        s.overlay->down(from.x, from.y);
        s.overlay->up(to.x, to.y);
    };
}

// the lines that Insert added come back with the number shown; a cut at that number needs an edit under another one
void
testInsertThenSameDivisions(Plugin* plugin)
{
    Session s(plugin);

    penTool(1, "insert", {240., 0.}, {240., 0.})(s);
    check(s.integer("gridColumns") == 6, "an inserted column");
    const Snapshot inserted = snapshot(s);
    s.setDivisions(6);
    s.param<MyHost::MyIntegerInstance>("divisions").set(5);
    s.changed("divisions");
    check(snapshot(s) == inserted, "is there again with the number shown");
    s.setDivisions(6);
    s.set("destination_p0", -5., -5.);
    s.setDivisions(5);
    check(s.integer("gridColumns") == 5 && s.integer("gridRows") == 5, "and cut, after an edit under another number");
}

// Insert next to a point with an expression: the new one doesn't follow it, but is right at the current time
void
testInsertNextToExpression(Plugin* plugin)
{
    Effect::expression = eExpressionBoth;
    Session s(plugin);
    Effect::expression = eExpressionNone;
    Overlay& o = *s.overlay;

    s.choose("tool", 1, "insert");
    o.time = 50.;
    const GridWarpMesh::Grid grid = s.grid("destination", 50.);
    GridWarpMesh::Point net[4][4];
    GridWarpMesh::bezierPatchNet(grid, 2, 2, net);
    const GridWarpMesh::Point p = GridWarpMesh::bezierPatchPoint(net, 0.5, 0.);
    o.click(p.x, p.y);
    check(s.integer("gridColumns") == 6, "a column next to a point with an expression");
    const OfxPointD at = s.at(s.name("destination", "p", 3, 2), 50.);
    check(std::hypot(at.x - p.x, at.y - p.y) < 1e-3, "is where it was inserted, at the current time: " + std::to_string(at.x));
}

// Delete: a click on a line; after an Insert, it gives the grids back
void
testDelete(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    bend(s);
    o.time = 6.;
    const GridWarpMesh::Grid source = s.grid("source", 6.), destination = s.grid("destination", 6.), later = s.grid("destination", 16.);
    // the middle of the cell (i, j)'s bottom edge (row) or left one
    const auto edge = [&s](int i, int j, bool row) {
        GridWarpMesh::Point net[4][4];
        GridWarpMesh::bezierPatchNet(s.grid("destination", 6.), i, j, net);

        return row ? GridWarpMesh::bezierPatchPoint(net, 0.4, 0.) : GridWarpMesh::bezierPatchPoint(net, 0., 0.4);
    };
    for (const bool row : {true, false}) {
        const GridWarpMesh::Point p = row ? edge(1, 2, true) : edge(2, 0, false); // the row is in the first cell
        s.choose("tool", 1, "insert");
        o.click(p.x, p.y);
        s.choose("tool", 2, "delete");
        // the line that was inserted
        const GridWarpMesh::Point q = row ? edge(2, 0, false) : edge(0, 1, true);
        s.effect->blocks = 0;
        o.motion(q.x, q.y);
        o.draw();
        check(o.count(kOfxDrawPrimitiveLineStrip) == 12, "a motion on a line shows the line to delete");
        o.click(q.x, q.y);
        check(s.effect->blocks == 1 && s.effect->changesOutOfBlock == 0, "a click deletes it, in one edit block");
        const double d = (std::max)( difference(s.grid("source", 6.), source), (std::max)( difference(s.grid("destination", 6.), destination), difference(s.grid("destination", 16.), later) ) );
        check(d < 1e-6 && s.layout().empty(), "Delete after Insert gives both grids back, at all times: " + std::to_string(d));
        check(s.keys("destination_e12") == 3 && s.keys("source_e12") == 0, "with their keys");
    }

    // the last column: the others don't change
    const GridWarpMesh::Point r = edge(3, 1, false);
    o.click(r.x, r.y);
    check(s.integer("gridColumns") == 4 && s.keys("destination_p3") == 2, "a column is deleted; its params keep their keys");
    const GridWarpMesh::Grid four = s.grid("destination", 6.);
    check(four.at(3, 1).p.x == destination.at(4, 1).p.x && four.at(2, 1).w.x == destination.at(2, 1).w.x, "the other points stay");

    s.set("sourceLocked", true);
    const GridWarpMesh::Point t = edge(1, 1, false);
    s.effect->changes = 0;
    check(o.down(t.x, t.y) && s.effect->messages == 0 && o.up(t.x, t.y) && s.effect->messages == 1, "a message, while a grid is locked");
    check(s.integer("gridColumns") == 4 && s.effect->changes == 0, "and nothing is deleted");
    s.set("sourceLocked", false);
    for (int i = 0; i < 3; ++i) {
        const GridWarpMesh::Point e = edge(0, 1, false);
        o.click(e.x, e.y);
    }
    check(s.integer("gridColumns") == 2 && s.effect->messages == 2, "2 columns remain, with a message");
}

// The points beside a deleted line, where its tangents were edited: they share the curve by their distances to it, at
// any time
void
testDeleteEdited(Plugin* plugin)
{
    const auto deleteColumn2 = [](Session& s) {
        s.choose("tool", 2, "delete");
        s.overlay->click(384., 50.); // between the points 2 and 7
        check(s.integer("gridColumns") == 4, "the column 2 is deleted");
    };
    for (double length : {32., 5., 1., 0.06, 0.05, 0.0001, 0.}) {
        Session s(plugin);
        s.set("destination_w12", -length, 0.);
        deleteColumn2(s);
        check(is(s.at("destination_e11"), 128., 0.) && is(s.at("destination_w13"), -128., 0.), "a tangent of length " + std::to_string(length) + " doesn't stretch the others");
        check(is(s.at("destination_e6"), 128., 0.), "nor on the other rows");
    }
    {
        // a point next to its neighbour: the tangents are not longer than the distance between those that they join
        Session s(plugin);
        s.set("destination_p12", 193., 288.);
        deleteColumn2(s);
        check(is(s.at("destination_e11"), 384., 0.), "a tangent is at most as long as the distance");
    }
    {
        // turned, and almost 0
        Session s(plugin);
        s.set("destination_w12", 0., -0.05);
        deleteColumn2(s);
        check(is(s.at("destination_e11"), 128., 0.) && is(s.at("destination_w13"), -128., 0.), "nor does one that was turned");
    }
    {
        // almost 0 at a key, and as in the regular grid at the other
        Session s(plugin);
        s.point("destination_w12").set(1., -0.05, 0.);
        s.point("destination_w12").set(11., -64., 0.);
        s.point("destination_e11").set(1., 64., 0.);
        s.point("destination_e11").set(11., 64., 0.);
        s.changed("destination_w12");
        deleteColumn2(s);
        check(is(s.at("destination_e11", 1.), 128., 0.) && is(s.at("destination_e11", 11.), 128., 0.), "nor one that is almost 0 at one of its keys");
    }
    std::vector<GridWarpMesh::Grid> results;
    for (double time : {1., 11.}) {
        Session s(plugin);
        s.point("destination_w12").set(1., -16., 0.);
        s.point("destination_w12").set(11., -64., 0.);
        s.changed("destination_w12");
        s.overlay->time = time;
        deleteColumn2(s);
        results.push_back( s.grid("destination") );
    }
    check(difference(results[0], results[1]) == 0., "the same from any frame");
}

// Divisions may take the slots of the points that a tool removed: its undo gives them back, for the undo of the tool
void
undoDivisionsAndTool(Plugin* plugin,
                     int option,
                     const char* id,
                     const OfxPointD& from,
                     const OfxPointD& to)
{
    for (const bool keyed : {false, true}) {
        Session s(plugin);
        s.effect->notifies = false;
        Overlay& o = *s.overlay;
        editGrids(s, keyed);
        std::vector<Snapshot> states(1, snapshot(s));
        s.choose("tool", option, id);
        o.down(from.x, from.y);
        o.up(to.x, to.y);
        states.push_back( snapshot(s) );
        check(states[0] != states[1], std::string(id) + " edits the grids");
        const std::vector<int> divisions = {5, 7, 20, 19, 9};
        for (size_t i = 1; i < divisions.size(); ++i) {
            s.setDivisions(divisions[i]);
            states.push_back( snapshot(s) );
        }
        for (int round = 0; round < 2; ++round) {
            bool undone = true, redone = true;
            for (size_t i = divisions.size() - 1; i > 0; --i) {
                s.param<MyHost::MyIntegerInstance>("divisions").set(divisions[i - 1]);
                s.changed("divisions");
                undone = undone && snapshot(s) == states[i];
            }
            undo(s, states[1], states[0]);
            check(undone && snapshot(s) == states[0], std::string(id) + ", then Divisions: all undone" + (keyed ? ", with keys" : ""));
            undo(s, states[0], states[1]);
            for (size_t i = 1; i < divisions.size(); ++i) {
                s.setDivisions(divisions[i]);
                redone = redone && snapshot(s) == states[i + 1];
            }
            check(redone, "and redone");
        }
    }
}

// the Subdivide buttons, on the whole grids and on the selection
void
testSubdivide(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    const std::vector<double> all = {0., 1., 2., 3., 4.}, halves = {0., 0.5, 1., 1.5, 2., 2.5, 3., 3.5, 4.};

    bend(s);
    const GridWarpMesh::Grid source = s.grid("source", 6.), destination = s.grid("destination", 6.);
    o.time = 6.;
    s.changed("subdivideRows");
    check(s.effect->blocks == 1 && s.effect->changesOutOfBlock == 0, "Subdivide Rows is one edit block");
    check(difference( s.grid("destination", 6.), GridWarpMesh::resampled(destination, all, halves) ) < 1e-9, "with nothing selected, all the rows are subdivided");
    check(difference( s.grid("source", 6.), GridWarpMesh::resampled(source, all, halves) ) < 1e-9, "in both grids");

    // the points (1, 2) and (3, 4) selected: the columns 1 to 3 and the rows 2 to 4
    const GridWarpMesh::Grid g = s.grid("destination", 6.);
    o.click(g.at(1, 2).p.x, g.at(1, 2).p.y);
    o.shift = true;
    o.click(g.at(3, 4).p.x, g.at(3, 4).p.y);
    o.shift = false;
    s.changed("subdivide");
    check(difference( s.grid("destination", 6.), GridWarpMesh::resampled(g, {0., 1., 1.5, 2., 2.5, 3., 4.}, {0., 1., 2., 2.5, 3., 3.5, 4., 5., 6., 7., 8.}) ) < 1e-6,
          "with points selected, between them only");
    o.motion(-100., -100.);
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 2, "they are still selected");
    s.changed("subdivideColumns");
    check(s.integer("gridColumns") == 11 && s.integer("gridRows") == 11, "again, columns only");
    s.effect->blocks = 0;
    o.escape();
    s.changed("subdivideColumns");
    s.changed("subdivideColumns");
    check(s.integer("gridColumns") == 21 && s.effect->blocks == 1, "more than 24 columns are refused");
    s.set("sourceLocked", true);
    s.changed("subdivideRows");
    check(s.integer("gridRows") == 21, "one grid may be locked: its lines keep their shape");
    s.set("destinationLocked", true);
    s.effect->changes = 0;
    s.changed("subdivideRows");
    check(s.effect->changes == 0, "not both");
    undoToolAndMergedDivisions(plugin, "subdivide", [](Session& t) { t.changed("subdivide"); });
}

// Draw Boundary: a drag replaces both grids
void
testDrawBoundary(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    bend(s);
    o.time = 6.;
    s.set("sourceTranslate", 100., 50.); // both grids are moved
    s.choose("tool", 3, "drawBoundary");
    check(o.down(500., 100.), "a pen down anywhere starts the rectangle");
    check(o.motion(300., 400.), "its motion");
    o.draw();
    check(o.count(kOfxDrawPrimitiveLineLoop) == 1, "the rectangle is drawn");
    s.effect->changes = 0;
    check(o.escape() && o.up(300., 400.) && s.effect->changes == 0, "Escape cancels it");
    o.click(500., 100.);
    check(s.effect->changes == 0, "a click draws nothing");
    o.down(500., 100.);
    check(o.up(300., 400.), "the end of the rectangle");
    check(s.effect->blocks == 1 && s.effect->changesOutOfBlock == 0, "one edit block");
    const GridWarpMesh::Grid expected = GridWarpMesh::defaultGrid({200., 50., 400., 350.}, 5, 5);
    check(difference(s.grid("source"), expected) < 1e-9 && difference(s.grid("destination"), expected) < 1e-9, "both grids are regular over it, on the screen");
    check(s.keys( s.name("destination", "p", 2, 2) ) == 0 && s.keys("destination_p12") == 3, "without keys; the params of the old points keep theirs");
    s.setDivisions(9);
    check(difference( s.grid("source"), GridWarpMesh::defaultGrid({200., 50., 400., 350.}, 9, 9) ) < 1e-9, "Divisions keeps the rectangle");
    s.set("destinationLocked", true);
    s.effect->changes = 0;
    check(o.down(500., 100.) && s.effect->messages == 0 && o.up(300., 400.), "while a grid is locked, the pen is not left to the host");
    check(s.effect->messages == 1 && s.effect->changes == 0, "which would draw its rectangle: a message says why");
}

// The host's undo stack: the values of all the params around an edit, or the two numbers of a change of Divisions, which
// may be merged from several
struct UndoStep
{
    int divisions[2];
    Snapshot params[2]; // empty for Divisions
};

// The keys of a point in a snapshot, by time (one at time 0 if it has none)
std::map<double, OfxPointD>
keysOf(const std::vector<double>& v)
{
    std::map<double, OfxPointD> keys;
    for (size_t i = 0; i + 2 < v.size(); i += 3) {
        keys[v[i]] = {v[i + 1], v[i + 2]};
    }
    if (v.size() == 2) {
        keys[0.] = {v[0], v[1]};
    }

    return keys;
}

// The options of Ripple Range
const char* const kRippleRanges[4] = {"all", "fromStart", "toEnd", "range"};

void
setRipple(const Session& s,
          int range,
          int from = 0,
          int to = 0)
{
    s.param<MyHost::MyIntegerInstance>("rippleFrom").set(from);
    s.param<MyHost::MyIntegerInstance>("rippleTo").set(to);
    s.choose("rippleRange", range, kRippleRanges[range]);
    s.set("ripple", true);
}

// Is each param after an edit as it should be? The param name moved by delta at time, and at its other keys in the range; with
// Auto Key, the other params of its point are keyed at time.
bool
rippled(const Session& s,
        const Snapshot& before,
        const std::string& name,
        const OfxPointD& delta,
        const std::map<std::string, OfxPointD>& atTime, // the values before of the params of the point, at time
        int range,
        int from,
        int to)
{
    const double time = s.overlay->time;
    const Snapshot after = snapshot(s);
    for (const auto& p : before) {
        const auto point = atTime.find(p.first);
        if ( point == atTime.end() ) {
            if (after.at(p.first) != p.second) {
                return false;
            }
            continue;
        }
        std::map<double, OfxPointD> expected = keysOf(p.second);
        if (p.second.size() == 2) {
            expected.clear();
        }
        const bool moved = (p.first == name);
        for (auto& key : expected) {
            const double t = key.first;
            if ( moved && ( (range == 0) || (range == 1 && t < time) || (range == 2 && t > time) || (range == 3 && t >= (std::min)(from, to) && t <= (std::max)(from, to)) ) ) {
                key.second = {key.second.x + delta.x, key.second.y + delta.y};
            }
        }
        expected[time] = {point->second.x + (moved ? delta.x : 0.), point->second.y + (moved ? delta.y : 0.)};
        const std::map<double, OfxPointD> now = keysOf( after.at(p.first) );
        if ( after.at(p.first).size() == 2 || !std::equal(now.begin(), now.end(), expected.begin(), expected.end(), [](const auto& a, const auto& b) {
            return a.first == b.first && is(a.second, b.second.x, b.second.y);
        }) ) {
            return false;
        }
    }

    return true;
}

// The values at the overlay's time of the params of the point of name, a param of it
std::map<std::string, OfxPointD>
pointParams(const Session& s,
            const std::string& name)
{
    std::map<std::string, OfxPointD> all;
    const size_t kind = name.find('_') + 1;
    for (char c : {'p', 'n', 's', 'e', 'w'}) {
        std::string other = name;
        other[kind] = c;
        all[other] = s.at(other, s.overlay->time);
    }

    return all;
}

// Random edits, slides and typed numbers of Divisions, undos and redos: each undo and redo gives the grids that were there.
// Four of the seeds of main() fail if the plug-in looks for the nearest grids of a number, instead of the last ones on the
// way back; 66 and 278 fit a regular grid to another format.
// With ripple, there are also drags with Ripple, at random frames and ranges, each checked key by key. The seeds of main()
// fail if From Start changes the keys after the current frame, and 45 and 93 if Range leaves its first frame out.
void
testRandomEdits(Plugin* plugin,
                const std::vector<int>& seeds,
                bool ripple = false)
{
    for (int seed : seeds) {
        std::mt19937 generator(seed);
        const auto random = [&generator](int first, int last) { return first + static_cast<int>( generator() % static_cast<unsigned int>(last - first + 1) ); };
        const bool keyed = (seed % 4 == 1), regular = (seed % 4 == 2);
        std::string log = "seed " + std::to_string(seed) + ":";
        Session s(plugin);
        s.effect->notifies = ( seed == seeds.front() ); // both kinds of hosts
        Overlay& o = *s.overlay;
        if (!regular) {
            editGrids(s, keyed);
        }
        const auto grids = [&s] {
            std::vector<GridWarpMesh::Grid> all;
            for (double time : {1., 6., 11.}) {
                all.push_back( s.grid("source", time) );
                all.push_back( s.grid("destination", time) );
            }

            return all;
        };
        const auto divisions = [&s](int n) {
            s.param<MyHost::MyIntegerInstance>("divisions").set(n);
            s.changed("divisions");
        };
        std::vector<UndoStep> steps;
        std::vector< std::vector<GridWarpMesh::Grid> > states(1, grids()); // before each step, and after the last one
        size_t done = 0; // the steps that are not undone
        double worst = 0.;
        const auto compare = [&] { // with the grids that were there after as many steps
            const std::vector<GridWarpMesh::Grid> now = grids();
            for (size_t i = 0; i < now.size(); ++i) {
                const double d = difference(now[i], states[done][i]);
                if ( (d > 0.) && (worst == 0.) ) {
                    log += " <- " + std::to_string(d) + " pixels off";
                }
                worst = (std::max)(worst, d);
            }
        };
        const auto back = [&](bool redo) {
            const UndoStep& step = steps[redo ? done : done - 1];
            if ( step.params[0].empty() ) {
                divisions(step.divisions[redo]);
                log += (redo ? " redo " : " undo ") + std::to_string(step.divisions[redo]);
            } else {
                undo(s, step.params[!redo], step.params[redo]);
                log += redo ? " redo" : " undo";
            }
            done = redo ? done + 1 : done - 1;
            compare();
        };
        const auto edit = [&](const std::string& name, const std::function<void()>& f) {
            UndoStep step{ {0, 0}, {snapshot(s), {}} };
            f();
            step.params[1] = snapshot(s);
            if (step.params[1] == step.params[0]) {
                return;
            }
            log += " " + name;
            steps.resize(done);
            states.resize(done + 1);
            steps.push_back( std::move(step) );
            states.push_back( grids() );
            ++done;
        };
        for (int i = 0; i < 24 && worst == 0.; ++i) {
            const int cols = s.integer("gridColumns"), rows = s.integer("gridRows"), n = s.integer("divisions"), action = random(0, ripple ? 27 : 19);
            if (action > 19) {
                const std::string grid = (random(0, 3) < (keyed ? 1 : 2)) ? "source" : "destination";
                const std::string name = s.name( grid, "p", random(0, cols - 1), random(0, rows - 1) );
                const int range = random(0, 3), from = random(0, 12), to = random(0, 12);
                const OfxPointD delta = {static_cast<double>( random(-20, 20) ), static_cast<double>( random(1, 20) )};
                s.set("sourceVisible", grid == "source");
                s.set("destinationVisible", grid == "destination");
                s.choose("tool", 0, "edit");
                o.escape();
                o.time = random(1, 11);
                const OfxPointD p = s.at(name, o.time);
                const GridWarpMesh::Grid shown = s.grid(grid, o.time);
                const auto close = [&p](const GridWarpMesh::GridPoint& q) { return std::hypot(q.p.x - p.x, q.p.y - p.y) < 10.; };
                if (std::count_if(shown.pts.begin(), shown.pts.end(), close) == 1) {
                    setRipple(s, range, from, to);
                    edit("ripple " + name + " at " + std::to_string( static_cast<int>(o.time) ) + ' ' + kRippleRanges[range], [&] {
                        const Snapshot before = snapshot(s);
                        const auto atTime = pointParams(s, name);
                        o.drag(p.x, p.y, delta.x, delta.y);
                        check(rippled(s, before, name, delta, atTime, range, from, to), "a drag with Ripple, " + log);
                    });
                    s.set("ripple", false);
                }
                o.time = 1.;
                s.set("sourceVisible", false);
                s.set("destinationVisible", true);
            } else if (action < 7) {
                // a typed number, or a slide with up to 3 legs
                UndoStep step{ {n, n}, {} };
                const bool typed = (action < 3);
                for (int leg = typed ? 1 : random(1, 3); leg > 0; --leg) {
                    const int to = random(3, 10);
                    while (step.divisions[1] != to) {
                        step.divisions[1] = typed ? to : step.divisions[1] + (to > step.divisions[1] ? 1 : -1);
                        divisions(step.divisions[1]);
                    }
                    log += (typed ? " type " : " slide ") + std::to_string(to);
                }
                steps.resize(done);
                states.resize(done + 1);
                if (step.divisions[1] == n) {
                    compare(); // a slide that came back: the host's undo of it changes nothing
                    continue;
                }
                steps.push_back( std::move(step) );
                states.push_back( grids() );
                ++done;
            } else if (action < 11) {
                const std::string grid = random(0, 1) ? "source" : "destination";
                const int c = random(0, cols - 1), r = random(0, rows - 1);
                const std::string name = s.name(grid, random(0, 3) ? "p" : "e", c, r);
                edit("move " + name, [&] {
                    const OfxPointD v = s.at(name, 1.);
                    if (s.keys(name) > 0) {
                        s.point(name).set(1., v.x + random(1, 9), v.y);
                    } else {
                        s.set(name, v.x + random(1, 9), v.y);
                    }
                    s.changed(name);
                });
            } else if (action < 13) {
                // Insert or Delete, at a place of the bottom row or of the left column
                const bool row = random(0, 1);
                const int cell = random(0, (row ? cols : rows) - 2);
                GridWarpMesh::Point net[4][4];
                GridWarpMesh::bezierPatchNet(s.grid("destination"), row ? cell : 0, row ? 0 : cell, net);
                const GridWarpMesh::Point p = GridWarpMesh::bezierPatchPoint(net, row ? 0.3 : 0., row ? 0. : 0.3);
                const bool insert = (action == 11);
                edit(insert ? "insert" : "delete", [&] { penTool(insert ? 1 : 2, insert ? "insert" : "delete", {p.x, p.y}, {p.x, p.y})(s); });
            } else if (action == 13) {
                edit("boundary", [&] { penTool(3, "drawBoundary", {500., 100.}, {300., 400.})(s); });
            } else if (action == 14) {
                o.escape();
                if (cols + rows < 16) {
                    edit("subdivide", [&] { s.changed("subdivide"); });
                }
            } else if (action == 15) {
                if (regular) {
                    edit("resize", [&] {
                        s.effect->format = {960., 540.};
                        s.changed("destinationResizeToImage");
                        s.effect->format = {768., 576.};
                    });
                } else {
                    s.effect->format.x = random(0, 1) ? 960. : 768.; // edited grids don't follow it
                }
            } else {
                const bool redo = (action > 17);
                for (int k = random(1, 4); k > 0 && (redo ? done < steps.size() : done > 0) && worst == 0.; --k) {
                    back(redo);
                }
            }
        }
        while (done > 0 && worst == 0.) {
            back(false);
        }
        while (done < steps.size() && worst == 0.) {
            back(true);
        }
        check(worst == 0., "random edits undone and redone, " + log);
    }
}

// Ripple: the edits of the viewer change the other keys too
void
testRipple(Plugin* plugin)
{
    const std::string name = "destination_p12", east = "destination_e12";
    Session s(plugin);
    Overlay& o = *s.overlay;
    const auto red = [](const Overlay::Primitive& p) { return p.colour.r == 1.f && p.colour.g == 0.2f && p.colour.b == 0.2f; };
    const auto outlines = [&] {
        o.draw();

        return std::count_if(o.primitives.begin(), o.primitives.end(), [&](const Overlay::Primitive& p) {
            return p.type == kOfxDrawPrimitiveLineLoop && red(p) && is(p.points[0], -5., -5.) && is(p.points[2], 773., 581.);
        });
    };
    const auto enabled = [&s](const char* param) { return s.effect->getParam(param)->getEnabled(); };

    // the sign in the viewer, and the params of the range
    o.click(kX, kY);
    o.motion(10., 200.);
    check(outlines() == 0 && o.count(1.f, 0.75f, 0.f) == 1, "no sign without Ripple");
    check(!enabled("rippleRange") && !enabled("rippleFrom"), "nor a range");
    setRipple(s, 0);
    check(outlines() == 1 && o.count(1.f, 0.2f, 0.2f) == 0 && o.count(1.f, 0.75f, 0.f) == 1, "the outline of Ripple, and the selected point as before");
    check(enabled("rippleRange") && !enabled("rippleFrom") && !enabled("rippleTo"), "with All, a range without From and To");
    setRipple(s, 3);
    check(enabled("rippleFrom") && enabled("rippleTo"), "with Range, From and To");
    const char* tools[] = {"edit", "insert", "delete", "drawBoundary"};
    for (int tool : {1, 2, 3, 0}) {
        s.choose("tool", tool, tools[tool]);
        check(outlines() == 1, std::string("the outline of Ripple with the tool ") + tools[tool]);
    }
    for (const char* param : {"destinationVisible", "destinationLocked"}) {
        const bool locked = (std::string(param) == "destinationLocked");
        s.set(param, locked);
        check(outlines() == 1, std::string("the outline of Ripple with ") + (locked ? "locked" : "hidden") + " grids");
        s.set(param, !locked);
    }
    // during a drag too
    o.down(kX, kY);
    o.motion(kX + 9., kY);
    check(outlines() == 1 && o.count(1.f, 0.2f, 0.2f) == 0 && o.count(0.f, 1.f, 0.f) == 1, "the outline of Ripple during a drag, and the point green under the pen");
    o.escape();
    o.up(kX + 9., kY);

    // keys at 1, 11 and 21, and one at 11 on a tangent
    const auto key = [&](const Session& to) {
        to.point(name).set(1., kX, kY);
        to.point(name).set(11., kX + 30., kY - 10.);
        to.point(name).set(21., kX - 20., kY + 40.);
        to.point(east).set(11., 60., 9.);
        to.changed(name);
    };
    key(s);
    struct Case
    {
        int range, from, to;
        double time;
    };
    for (const Case& c : {Case{0, 0, 0, 6.}, Case{0, 0, 0, 11.}, Case{1, 0, 0, 11.}, Case{2, 0, 0, 11.}, Case{2, 0, 0, 25.},
                          Case{3, 11, 21, 1.}, Case{3, 6, 1, 6.}, Case{3, 100, 200, 11.}}) {
        const std::string what = std::string(kRippleRanges[c.range]) + " at " + std::to_string(c.time);
        o.time = c.time;
        setRipple(s, c.range, c.from, c.to);
        const Snapshot before = snapshot(s);
        const auto atTime = pointParams(s, name);
        const OfxPointD p = s.at(name, c.time);
        s.effect->blocks = s.effect->changesOutOfBlock = 0;
        o.drag(p.x, p.y, 5., 7.);
        check(rippled(s, before, name, {5., 7.}, atTime, c.range, c.from, c.to), "Ripple, " + what);
        check(s.effect->blocks == 1 && s.effect->changesOutOfBlock == 0, "in one edit block, " + what);
    }

    // a tangent
    o.time = 11.;
    setRipple(s, 0);
    {
        const Snapshot before = snapshot(s);
        const auto atTime = pointParams(s, name);
        const OfxPointD p = s.at(name, 11.), e = s.at(east, 11.);
        o.drag(p.x + e.x, p.y + e.y, -4., 30.);
        check(rippled(s, before, east, {-4., 30.}, atTime, 0, 0, 0), "a tangent ripples to its own keys");
    }

    // the keypad, and the transform handle, which moves each point by the same offset at all its keys
    {
        Session t(plugin);
        Overlay& v = *t.overlay;
        key(t);
        setRipple(t, 0);
        v.click(kX, kY);
        v.key(kOfxKey_KP_8);
        check(is(t.at(name, 1.), kX, kY + 1.) && is(t.at(name, 21.), kX - 20., kY + 41.), "a nudge ripples");
        v.key(kOfxKey_KP_2);
        v.shift = true;
        v.click(kX + kDX, kY);
        v.shift = false;
        const double cx = kX + kDX / 2.;
        check(v.down(cx, kY + 45.) && v.motion(cx - 45., kY) && v.up(cx - 45., kY), "a quarter of a turn");
        check(is(t.at(name, 1.), cx, kY - kDX / 2.) && is(t.at(name, 11.), cx + 30., kY - 10. - kDX / 2.), "moves each key by the same offset");
        const OfxPointD e = t.at(east, 1.), before = {60., 9.}, after = t.at(east, 11.);
        check(is(e, -9., 60.) && is(after, before.x + (e.x - 60.), before.y + (e.y - 9.)), "and the keys of the tangents by theirs");
        check(t.keys("destination_p13") == 1, "a point without keys gets the one of Auto Key");
    }

    // without Auto Key: a param without keys changes at all times, and one with keys gets one
    {
        Session t(plugin);
        key(t);
        t.set("autoKey", false);
        setRipple(t, 2);
        t.overlay->time = 6.;
        const OfxPointD p = t.at(name, 6.);
        t.overlay->drag(p.x, p.y, 5., 7.);
        check(t.keys(name) == 4 && is(t.at(name, 1.), kX, kY) && is(t.at(name, 11.), kX + 35., kY - 3.), "Ripple without Auto Key");
        check(t.keys(east) == 1, "which keys no other param");
        t.overlay->drag(kX + kDX, kY, 5., 7.);
        check(t.keys("destination_p13") == 0 && is(t.at("destination_p13"), kX + kDX + 5., kY + 7.), "a point without keys");
    }

    // the two grids: the points at the same place, each with its keys, but not of a locked grid
    for (const bool locked : {false, true}) {
        Session t(plugin);
        key(t);
        t.point("source_p12").set(1., kX, kY);
        t.point("source_p12").set(5., 1., 2.);
        t.set("sourceVisible", true);
        t.set("sourceLocked", locked);
        setRipple(t, 0);
        t.overlay->drag(kX, kY, 5., 7.);
        check(is(t.at(name, 21.), kX - 15., kY + 47.), "a point of two grids ripples in the first");
        check(is( t.at("source_p12", 5.), locked ? 1. : 6., locked ? 2. : 9. ), locked ? "not in the locked one" : "and in the other");
    }

    // all the keys of the point removed, and those at times set, moving by step at each frame
    const auto rekey = [&](const Session& to, const std::vector<double>& times, const OfxPointD& step) {
        for (const char* what : {"p", "n", "s", "e", "w"}) {
            to.point(std::string("destination_") + what + "12").deleteAllKeys();
        }
        to.point(name).set(kX, kY);
        for (double time : times) {
            to.point(name).set(time, kX + step.x * time, kY + step.y * time);
        }
        to.changed(name);
        to.overlay->escape(); // nothing is selected
    };

    // while the host renders, it still reports the keys of before the edit; the keys at 0 and 1 are those of the user
    Session rendered(plugin);
    for (const bool zeroOne : {false, true}) {
        const std::vector<double> times = zeroOne ? std::vector<double>{0., 1.} : std::vector<double>{1., 11., 21.};
        const std::string what = zeroOne ? ", keys at 0 and 1" : "";
        for (const OfxPointD& d : {OfxPointD{5., 7.}, OfxPointD{5., 0.}, OfxPointD{0., 7.}}) {
            for (const bool rendering : {false, true}) {
                if ( zeroOne && rendering && (d.x == 0.) ) {
                    continue; // these keys can't be told from those of an expression
                }
                const Session& t = rendered;
                rekey(t, times, {10., -1.});
                setRipple(t, 0);
                t.overlay->time = 6.;
                const OfxPointD p = t.at(name, 6.);
                t.param<RenderedPoint>(name).setRendering(rendering);
                t.overlay->drag(p.x, p.y, d.x, d.y);
                t.param<RenderedPoint>(name).setRendering(false);
                bool all = is(t.at(name, 6.), p.x + d.x, p.y + d.y) && t.keys(name) == times.size() + 1;
                for (double time : times) {
                    all = all && is(t.at(name, time), kX + 10. * time + d.x, kY - time + d.y);
                }
                check(all, "Ripple by " + std::to_string(d.x) + ", " + std::to_string(d.y) + (rendering ? " during a render" : "") + what);
            }
        }
    }

    // an expression: the two keys that the host reports aren't changed
    {
        Effect::expression = eExpressionBoth;
        Session t(plugin);
        Effect::expression = eExpressionNone;
        setRipple(t, 0);
        const OfxPointD p = t.at(name, 1.);
        t.effect->changes = 0;
        t.overlay->drag(p.x, p.y, 5., 7.);
        check(t.effect->changes == 5, "with an expression, one change for each param of the point: " + std::to_string(t.effect->changes));
    }
    // on x alone, a vertical edit: the keys of y are hidden, so none of them ripples; on y alone, x ripples and y doesn't
    for (const ExpressionEnum expression : {eExpressionX, eExpressionY}) {
        Effect::expression = expression;
        Session t(plugin);
        Effect::expression = eExpressionNone;
        for (int time : {10, 20, 30}) {
            t.point(name).set(time, kX, 280. + time);
        }
        t.changed(name);
        setRipple(t, 0);
        t.overlay->time = 20.;
        const OfxPointD p = t.at(name, 20.);
        t.effect->changes = 0;
        if (expression == eExpressionX) {
            t.overlay->click(p.x, p.y);
            t.overlay->key(kOfxKey_KP_8);
            check(is(t.at(name, 20.), p.x, p.y + 1.) && is(t.at(name, 10.), 404., 290.) && is(t.at(name, 0.), 384., 290.), "an expression on x: the other keys stay");
            check(t.effect->changes == 5, "and none is added: " + std::to_string(t.effect->changes));
            t.overlay->time = 1.; // where the host reports a key
            const OfxPointD q = t.at(name, 1.);
            t.effect->changes = 0;
            t.overlay->drag(q.x, q.y, 5., 7.);
            check(t.effect->changes == 5, "nor by a drag at one of the two keys that are not there: " + std::to_string(t.effect->changes));
        } else {
            t.overlay->drag(p.x, p.y, 5., 7.);
            check(is(t.at(name, 20.), kX + 5., 288.) && is(t.at(name, 10.), kX + 5., 288.) && is(t.at(name, 30.), kX + 5., 288.), "an expression on y: x ripples");
        }
    }
    // where the host makes keys up only if there are none: none is added at 0 and 1, and the real ones ripple
    const std::vector< std::vector<double> > keyLists = { {}, {10., 20.}, {0., 1.} };
    for (const ExpressionEnum expression : {eExpressionX, eExpressionY, eExpressionBoth}) {
        Effect::expression = expression;
        Effect::keysShown = true;
        Session t(plugin);
        Effect::expression = eExpressionNone;
        Effect::keysShown = false;
        for (const std::vector<double>& times : keyLists) {
            for (const double time : {6., 1.}) {
                if ( (times == keyLists[2]) && (time == 1.) ) {
                    continue; // the host reports 0 and 1 before and after the edit, as if they were made up
                }
                for (const OfxPointD& d : {OfxPointD{5., 7.}, OfxPointD{5., 0.}, OfxPointD{0., 7.}}) {
                    rekey(t, times, {0., 0.});
                    setRipple(t, 0);
                    t.overlay->time = time;
                    const OfxPointD p = t.at(name, time);
                    std::vector<OfxPointD> before;
                    for (double key : times) {
                        before.push_back( t.at(name, key) );
                    }
                    t.overlay->drag(p.x, p.y, d.x, d.y);
                    const std::string what = "expression " + std::to_string(expression) + ", " + std::to_string( times.size() ) + " keys from " +
                                             ( times.empty() ? "none" : std::to_string(times[0]) ) + ", by " + std::to_string(d.x) + ", " + std::to_string(d.y) + " at " + std::to_string(time);
                    check(t.keys(name) == times.size() + 1, "no key is made up: " + what + ": " + std::to_string( t.keys(name) ) + " keys");
                    const double dx = (expression & eExpressionX) ? 0. : d.x, dy = (expression & eExpressionY) ? 0. : d.y;
                    for (size_t i = 0; i < times.size(); ++i) {
                        check(is(t.at(name, times[i]), before[i].x + dx, before[i].y + dy), "the other keys ripple: " + what);
                    }
                }
            }
        }
    }
}

// Label Points: the columns and rows of the selected points
void
testLabels(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    o.click(kX, kY);
    o.draw();
    check(o.texts.empty(), "no label without Label Points");
    s.set("labelPoints", true);
    o.draw();
    check(o.texts.size() == 1 && o.texts[0].text == "3,3", "the label of the selected point alone");
    const auto dark = [](const Overlay::Primitive& p) { return p.type == kOfxDrawPrimitivePolygon && p.colour.r == 0.f && p.colour.a > 0.5f; };
    const auto box = std::find_if(o.primitives.begin(), o.primitives.end(), dark);
    check(box != o.primitives.end() && box->points.size() == 4, "on a dark box");
    if ( box != o.primitives.end() && !o.texts.empty() ) {
        const OfxPointD& p = o.texts[0].position;
        check(box->points[0].x < p.x && p.x + 15. < box->points[2].x && box->points[0].y < p.y && p.y < box->points[2].y, "which holds it");
        check(box->points[0].x > kX + 5. && box->points[0].y > kY + 5. && o.texts[0].colour.r == 1.f, "beside the point, in white");
    }
    // it follows a drag, before the params change
    const OfxPointD before = o.texts.empty() ? OfxPointD{0., 0.} : o.texts[0].position;
    o.down(kX, kY);
    o.motion(kX + 32., kY - 8.);
    o.draw();
    check(o.texts.size() == 1 && o.texts[0].text == "3,3" && is(o.texts[0].position, before.x + 32., before.y - 8.), "during a drag");
    o.escape();
    o.up(kX + 32., kY - 8.);
    // the place in the grid, not the number of the point's param, which differs after an insertion
    const auto labelAfter = [&](const std::function<void(Session&)>& tool) {
        tool(s);
        s.choose("tool", 0, "edit");
        o.escape();
        o.click(kX, kY);
        o.draw();

        return o.texts.size() == 1 ? o.texts[0].text : std::string();
    };
    check(labelAfter( penTool(1, "insert", {240., 0.}, {240., 0.}) ) == "4,3", "the label after a column is inserted on the left");
    check(labelAfter( penTool(2, "delete", {240., 72.}, {240., 72.}) ) == "3,3", "and after it is deleted");
    // in the source grid too, moved by its transform; the source's below, not over the destination's
    s.set("sourceVisible", true);
    s.set("sourceTranslate", 32., 0.);
    o.escape();
    o.click(kX + 32., kY);
    o.draw();
    check(o.texts.size() == 2 && o.texts[0].text == "3,3" && o.texts[1].text == "3,3", "in both grids");
    check(o.texts.size() == 2 && o.texts[0].position.y < kY - 8. && o.texts[1].position.y > kY + 8., "on two sides of the points");
    o.pixelScale = {4., 4.};
    o.draw();
    check(o.texts.size() == 2 && o.texts[1].position.y > kY + 32., "as far on the screen when zoomed out");
    // at the top and the bottom of the image, both labels are inside it, one past the other
    o.pixelScale = {1., 1.};
    s.set("sourceTranslate", 0., 0.);
    const auto labels = [&](double y) {
        o.escape();
        o.click(kX, y);
        o.draw();
        std::vector<double> at;
        for (const auto& text : o.texts) {
            at.push_back(text.position.y - y);
        }

        return at;
    };
    std::vector<double> at = labels(576.);
    check(at.size() == 2 && at[0] < -8. && at[1] < at[0] - 14., "both labels below a point at the top");
    at = labels(0.);
    check(at.size() == 2 && at[1] > 8. && at[0] > at[1] + 14., "both above a point at the bottom");
    // a point of the destination alone, though both grids are shown: no gap for a label that isn't there
    s.set("source_p22", kX, 500.);
    at = labels(576.);
    check(at.size() == 1 && at[0] < -8. && at[0] > -24., "the label of one point of two grids, next to it");
    s.set("sourceVisible", false);
    at = labels(576.);
    check(at.size() == 1 && at[0] < -8. && at[0] > -24., "the label of one grid, next to its point");
    // at the right edge of the image, on the left of the point; the next column has room on its right
    for (const double x : {768., 768. - kDX}) {
        o.escape();
        o.click(x, kY);
        o.draw();
        const auto label = std::find_if(o.primitives.begin(), o.primitives.end(), dark);
        const bool drawn = o.texts.size() == 1 && label != o.primitives.end();
        check(drawn && ( (x == 768.) ? (label->points[1].x < x - 5. && label->points[0].x > x - 120.) : (label->points[0].x > x + 5.) ), "a label at x = " + std::to_string(x));
        check(drawn && o.texts[0].position.x > label->points[0].x && o.texts[0].position.x + 15. < label->points[1].x && o.texts[0].text == ( (x == 768.) ? "5,3" : "4,3" ), "its text in the box");
    }
}

// the box around two selected points or more
void
testTransformHandle(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    o.click(kX, kY);
    o.motion(10., 200.);
    o.draw();
    const int lines = o.count(kOfxDrawPrimitiveLines), points = o.count(kOfxDrawPrimitiveRectangle);
    o.shift = true;
    o.click(kX + kDX, kY); // the points 12 and 13: the box is 20 pixels around them
    o.shift = false;
    o.motion(10., 200.);
    o.draw();
    check(o.count(kOfxDrawPrimitiveLines) > lines && o.count(kOfxDrawPrimitiveRectangle) == points + 4 + 10, "two selected points have a box with 10 handles");
    const auto grey = [](const Overlay::Primitive& p) { return p.colour.r == 0.8f && p.colour.g == 0.8f && p.colour.b == 0.8f; };
    check(!o.primitives.empty() && grey( o.primitives.front() ) && !grey( o.primitives.back() ), "drawn under the points, which the pen takes first");
    s.set("transformHandle", false);
    o.draw();
    check(o.count(kOfxDrawPrimitiveRectangle) == points + 4, "not without Transform Handle");
    s.set("transformHandle", true);

    // turned to the left by a quarter of a turn, about (480, 288), by the handle 45 pixels above
    const double cx = kX + kDX / 2.;
    o.time = 5.;
    s.effect->blocks = 0;
    check(o.down(cx, kY + 45.) && o.motion(cx - 45., kY), "a drag of the rotation handle");
    o.draw();
    check(linesThrough(o, cx, kY - kDX / 2.) == 2 && s.effect->changes == 0, "is drawn");
    o.up(cx - 45., kY);
    check(s.effect->blocks == 1 && s.effect->changesOutOfBlock == 0, "one edit block");
    check(is(s.at("destination_p12"), cx, kY - kDX / 2.) && is(s.at("destination_p13"), cx, kY + kDX / 2.), "the points turn");
    check(is(s.at("destination_e12"), 0., kDX / 3.) && is(s.at("destination_n13"), -48., 0.), "and their tangents");
    check(s.keys("destination_w13") == 1 && s.keys("destination_p11") == 0, "Auto Key keys them");

    // scaled by 2 along y, by the handle above, 20 pixels away; without Auto Key: the animated params get a key
    s.set("autoKey", false);
    o.time = 9.;
    const double top = kDX / 2. + 20.;
    o.drag(cx, kY + top, 30., top);
    check(is(s.at("destination_p13", 9.), cx, kY + kDX) && is(s.at("destination_e12", 9.), 0., 2. * kDX / 3.), "a scale along y");
    check(is(s.at("destination_n13", 9.), -48., 0.) && s.keys("destination_n13") == 2, "without Auto Key, all the params of the points are set");
    // moved by the centre: the tangents are not
    o.drag(cx, kY, 5., 6.);
    check(is(s.at("destination_p13", 9.), cx + 5., kY + kDX + 6.) && is(s.at("destination_e12", 9.), 0., 2. * kDX / 3.), "a move");
    s.effect->changes = 0;
    o.click(cx + 5., kY + 6.);
    check(s.effect->changes == 0, "a click on a handle changes nothing");
    o.motion(10., 200.);
    o.draw();
    check(o.count(1.f, 0.75f, 0.f) == 2, "nor the selection");
}

// The centre of the box is taken after a point or a tangent at the same place. What is green under the pen is what it takes
void
testBoxCenter(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    const std::string left = "destination_p12", right = "destination_p13", east = "destination_e12";
    const double cx = kX + kDX / 2.;
    const auto onlyGreen = [&](double x, double y) { // seen there, over what else is at that place, and nowhere else
        o.draw();
        bool seen = false, elsewhere = false;
        for (const Overlay::Primitive& p : o.primitives) {
            if (p.type != kOfxDrawPrimitiveRectangle) {
                continue;
            }
            const bool green = p.colour.r == 0.f && p.colour.g == 1.f && p.colour.b == 0.f;
            if ( is( {(p.points[0].x + p.points[1].x) / 2., (p.points[0].y + p.points[1].y) / 2.}, x, y ) ) {
                seen = green;
            } else {
                elsewhere = elsewhere || green;
            }
        }

        return seen && !elsewhere;
    };

    s.set("autoKey", false);
    o.click(kX, kY);
    o.shift = true;
    o.click(kX + kDX, kY);
    o.shift = false;

    // no tangent there
    o.motion(cx + 3., kY);
    check(onlyGreen(cx, kY), "the centre is green under the pen");
    o.down(cx + 3., kY);
    o.motion(cx + 8., kY + 6.);
    check(onlyGreen(cx + 5., kY + 6.), "and during a drag");
    o.up(cx + 8., kY + 6.);
    check(is(s.at(left), kX + 5., kY + 6.) && is(s.at(right), kX + kDX + 5., kY + 6.) && is(s.at(east), kDX / 3., 0.), "which moves the points");
    o.drag(cx + 5., kY + 6., -5., -6.);

    // the end of a tangent at the centre, or beside it: taken first, even where the pen is nearer to the centre
    struct Case { double end, pen; }; // from the centre
    for (const Case& c : {Case{0., 0.}, Case{0., 3.}, Case{4., 0.}}) {
        const double x = cx + c.end, pen = cx + c.pen;
        s.set(east, x - kX, 0.);
        o.motion(pen, kY);
        check(onlyGreen(x, kY), "the tangent over the centre is green under the pen");
        o.down(pen, kY);
        o.motion(pen + 5., kY + 20.);
        check(onlyGreen(x + 5., kY + 20.), "and during a drag");
        o.up(pen + 5., kY + 20.);
        check(is(s.at(east), x + 5. - kX, 20.), "which bends the curve");
        check(is(s.at(left), kX, kY) && is(s.at(right), kX + kDX, kY) && is(s.at("destination_w13"), -kDX / 3., 0.), "and moves nothing else");
    }
    s.set(east, kDX / 2., 0.);
    o.drag(kX, kY, 5., 6.);
    check(is(s.at(left), kX + 5., kY + 6.) && is(s.at(right), kX + kDX + 5., kY + 6.) && is(s.at(east), kDX / 2., 0.), "a drag of a selected point moves them all");
    o.drag(kX + 5., kY + 6., -5., -6.);

    // a point at the centre of the box around its neighbours: the pen takes it, not the centre
    s.set(east, kDX / 3., 0.);
    o.escape();
    o.click(kX - kDX, kY);
    o.shift = true;
    o.click(kX + kDX, kY);
    o.shift = false;
    o.motion(kX, kY);
    o.draw();
    check(o.count(0.f, 1.f, 0.f) == 1, "a point under the pen, green");
    o.drag(kX, kY, 5., 6.);
    check(is(s.at(left), kX + 5., kY + 6.) && is(s.at(right), kX + kDX, kY), "is taken alone, as it wasn't selected");
}

// the keypad moves the selected points; the project's pixels are 16/15 wide
void
testNudge(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;
    const double par = 768. / 720.;

    check(!o.key(kOfxKey_KP_4), "with nothing selected, the keypad is left to the host");
    s.set("sourceVisible", true);
    s.set("sourceScale", 2., 2.); // on the screen, not in the params: both grids are moved
    o.click(kX, kY);
    check(o.key(kOfxKey_KP_6) && is(s.at("destination_p12"), kX + par / 2., kY), "6 moves by a pixel to the right");
    check(is(s.at("source_p12"), kX + par / 2., kY), "in both grids");
    check(s.effect->blocks == 1 && s.effect->changesOutOfBlock == 0 && s.keys("destination_e12") == 1, "in one edit block, with Auto Key");
    o.shift = true;
    check(o.key(kOfxKey_KP_8) && o.repeat(kOfxKey_KP_Up), "8, with shift, and held");
    o.shift = false;
    check(is(s.at("destination_p12"), kX + par / 2., kY + 10.), "moves by 10 pixels each time");
    o.key(kOfxKey_KP_2);
    o.key(kOfxKey_KP_4);
    check(is(s.at("destination_p12"), kX, kY + 9.5), "2 and 4 move down and to the left");
    check(!o.key(kOfxKey_4) && !o.key(kOfxKey_Left), "the digits and the arrows are left to the host");
    s.set("sourceLocked", true);
    s.set("destinationLocked", true);
    check(!o.key(kOfxKey_KP_4), "and the keypad, when the grids are locked");
}

// a tangent of length 0 has a handle, 12 pixels away
void
testZeroTangent(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    s.set("sourceVisible", true);
    s.set("source_e12", 0., 0.);
    s.set("destination_e12", 0., 0.);
    o.click(kX, kY);
    s.effect->changes = 0;
    o.click(kX + 12., kY);
    check(s.effect->changes == 0 && is(s.at("destination_e12"), 0., 0.), "a click on it doesn't change it");
    o.drag(kX + 12., kY, 20., 5.);
    check(is(s.at("destination_e12"), 32., 5.) && is(s.at("source_e12"), 32., 5.), "a drag gives it the length that is shown, in both grids");
    check(is(s.at("destination_p12"), kX, kY), "and doesn't move the point");
}

// the grids get fewer points between a pen down and its pen up
void
testChangeDuringDrag(Plugin* plugin)
{
    for (const bool moved : {false, true}) {
        Session s(plugin);
        Overlay& o = *s.overlay;
        o.down(kX + 2. * kDX, 576.); // the point 24
        s.setDivisions(3);
        s.effect->changes = 0;
        if (moved) {
            o.motion(kX, kY);
        }
        check(o.up(moved ? kX : kX + 2. * kDX, moved ? kY : 576.), "the pen up is still trapped");
        check(s.effect->changes == 0, "a drag in a grid that has changed sets nothing");
        o.motion(10., 200.);
        o.draw();
        check(o.count(kOfxDrawPrimitiveRectangle) == 9 && o.count(1.f, 0.75f, 0.f) == 0, "and selects nothing");
    }
}

// On a host that doesn't tell the plug-in about the plug-in's own changes, the grids are drawn as the last edit left them
void
testDrawAfterEdit(Plugin* plugin)
{
    Session s(plugin);
    Overlay& o = *s.overlay;

    s.effect->notifies = false;
    o.drag(kX, kY, 9., 0.);
    o.draw();
    check(linesThrough(o, kX + 9., kY) == 2 && linesThrough(o, kX, kY) == 0, "a point is drawn at its new place after a drag");
    penTool(1, "insert", {240., 0.}, {240., 0.})(s);
    o.escape();
    o.draw();
    check(o.count(kOfxDrawPrimitiveRectangle) == 30, "and a column after it is inserted");
}

// ... or as many points, in other rows and columns, or fewer under a pen that doesn't move
void
testLinesChanged(Plugin* plugin)
{
    const auto size = [](Session& s, int cols, int rows) {
        s.param<MyHost::MyIntegerInstance>("gridColumns").set(cols);
        s.param<MyHost::MyIntegerInstance>("gridRows").set(rows);
        s.param<MyHost::MyStringInstance>("gridLayout").set("");
        s.changed("gridColumns");
        s.changed("destinationResizeToImage");
        s.changed("sourceResizeToImage");
    };
    {
        Session s(plugin);
        Overlay& o = *s.overlay;
        size(s, 6, 5);
        o.down(768., 576.);
        size(s, 5, 6);
        o.motion(700., 500.);
        s.effect->changes = 0;
        check(o.up(700., 500.) && s.effect->changes == 0, "a drag sets nothing if the rows and columns have changed");
        o.motion(10., 200.);
        o.draw();
        size(s, 6, 5);
        o.escape();
        o.down(0., 144.); // the point 6
        size(s, 5, 6);
        o.up(0., 144.);
        o.motion(10., 200.);
        o.draw();
        check(o.count(1.f, 0.75f, 0.f) == 0, "and a click selects nothing");
    }
    for (const bool insert : {true, false}) {
        Session s(plugin);
        Overlay& o = *s.overlay;
        size(s, 9, 9);
        s.choose("tool", insert ? 1 : 2, insert ? "insert" : "delete");
        o.motion(insert ? 720. : 672., insert ? 0. : 36.); // the last cell of the bottom row, or the column 7
        o.draw();
        check(o.count(kOfxDrawPrimitiveLineStrip) == 19, "the line under the pen");
        size(s, 3, 3);
        o.draw();
        check(o.count(kOfxDrawPrimitiveLineStrip) == 6, "isn't drawn once the grid has fewer");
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
    check(is("gridColumns", true, false) && is("gridRows", true, false) && is("gridLayout", true, false) && is("gridDivisions", true, false), "so are the numbers of points and their layout");
}

void
testAutoVisible(Plugin* plugin)
{
    Session s(plugin);
    const auto output = [&s](int option, bool source, bool destination) {
        const char* const ids[5] = {"source", "sourceWarped", "destination", "destinationWarped", "morph"};
        s.choose("output", option, ids[option]);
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

// the params that Natron shows above the viewer: they exist, in two rows
void
testViewerToolbar(Plugin* plugin)
{
    for (const char* context : {kOfxImageEffectContextGeneral, kOfxImageEffectContextTransition}) {
        const Session s(plugin, context);
        const OFX::Host::Property::Set& props = s.effect->getDescriptor().getProps();
        const int count = props.getDimension(kNatronOfxImageEffectPropInViewerContextParamsOrder);
        const bool transition = std::strcmp(context, kOfxImageEffectContextTransition) == 0;
        check(count == (transition ? 16 : 18), "the params of the viewer toolbar");
        std::string ends;
        for (int i = 0; i < count; ++i) {
            const std::string name = props.getStringProperty(kNatronOfxImageEffectPropInViewerContextParamsOrder, i);
            const OFX::Host::Param::Instance* p = s.effect->getParam(name);
            check(p && !p->getSecret(), name + " is in the panel too");
            if (p && p->getProperties().getIntProperty(kNatronOfxParamPropInViewerContextLayoutHint) == kNatronOfxParamPropInViewerContextLayoutHintAddNewLine) {
                ends += name + ' ';
            }
        }
        check(ends == "subdivide ", "its first row ends at " + ends);
    }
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
    s.set("labelPoints", true);
    std::printf( "  draw, all the points selected and labelled: %.3f\n", ms(20, [&](int) { o.draw(); }) );
    check(o.texts.size() == 2 * 24 * 24, "all the points are labelled");
    s.set("labelPoints", false);
    std::printf( "  pen motion, all the points selected: %.3f\n", ms(20, [&](int i) { o.motion(kX + i, kY + 0.5 * i); }) );
    o.down(3., 4.);
    std::printf( "  pen down on a point: %.3f\n", ms(20, [&](int) { o.escape(); o.down(3., 4.); }) );
    std::printf( "  pen motion, a drag of all the points: %.3f\n", ms(20, [&](int i) { o.motion(4. + i, 5.); }) );
    std::printf( "  draw during that drag: %.3f\n", ms(20, [&](int) { o.draw(); }) );
    std::printf( "  pen up, which sets 5760 params: %.3f\n", ms(1, [&](int) { o.up(30., 5.); }) );
    check(s.keys("source_w575") == 1 && s.keys("destination_p0") == 1, "all the points are keyed");
}

// Keys on all the points, and more changes of Divisions than the plug-in keeps the grids of: it keeps the first ones, and
// makes the others again
void
testForgottenDivisions(Plugin* plugin)
{
    Session s(plugin);
    for (const std::string grid : {"source", "destination"}) {
        for (int k = 0; k < 25; ++k) {
            for (const char* suffix : {"_p", "_n", "_s", "_e", "_w"}) {
                const std::string name = grid + suffix + std::to_string(k);
                const OfxPointD v = s.at(name);
                for (int t = 1; t <= 300; ++t) {
                    s.point(name).set(t, v.x + std::sin(0.1 * t + k), v.y + std::cos(0.2 * t + k));
                }
            }
        }
    }
    s.changed("source_p0");
    const GridWarpMesh::Grid first = s.grid("destination", 50.);
    const std::vector<int> divisions = {5, 20, 6, 19, 18, 17, 16, 15};
    std::vector<GridWarpMesh::Grid> grids;
    double slowest = 0.;
    for (size_t i = 1; i < divisions.size(); ++i) {
        grids.push_back( s.grid("destination", 50.) );
        const auto start = std::chrono::steady_clock::now();
        s.setDivisions(divisions[i]);
        slowest = (std::max)( slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() );
    }
    std::printf("  a change of Divisions, up to 20, with 300 keys on each param: at most %.1f ms\n", slowest);
    for (size_t i = divisions.size() - 1; i > 0; --i) {
        s.setDivisions(divisions[i - 1]);
        const double d = difference(s.grid("destination", 50.), grids[i - 1]);
        std::printf("  back to %d: %g pixels from the grid before\n", divisions[i - 1], d);
        check(d < 1e-9, "Divisions back to " + std::to_string(divisions[i - 1]));
    }
    for (int n : {14, 20, 13, 19, 12, 18, 11}) {
        s.setDivisions(n);
    }
    s.setDivisions(5);
    check(difference(s.grid("destination", 50.), first) == 0., "the first grid again, after other numbers");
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
        testDivisions(plugin);
        testMergedDivisions(plugin);
        testDivisionsAndLostEdits(plugin);
        testDivisionsOfSubdivided(plugin);
        testDivisionsAndFormat(plugin);
        testLinkedSize(plugin);
        testInsert(plugin);
        testInsertThenDefaults(plugin);
        testInsertThenSameDivisions(plugin);
        undoToolAndMergedDivisions(plugin, "insert", [](Session& s) {
            GridWarpMesh::Point net[4][4];
            GridWarpMesh::bezierPatchNet(s.grid("destination"), 1, 0, net);
            const GridWarpMesh::Point p = GridWarpMesh::bezierPatchPoint(net, 0.3, 0.);
            penTool(1, "insert", {p.x, p.y}, {p.x, p.y})(s);
        });
        testInsertNextToExpression(plugin);
        testDelete(plugin);
        testDeleteEdited(plugin);
        undoDivisionsAndTool(plugin, 2, "delete", {384., 50.}, {384., 50.});
        undoToolAndMergedDivisions(plugin, "delete", penTool(2, "delete", {384., 50.}, {384., 50.}));
        undoDivisionsAndTool(plugin, 3, "drawBoundary", {500., 100.}, {300., 400.});
        undoToolAndMergedDivisions(plugin, "drawBoundary", penTool(3, "drawBoundary", {500., 100.}, {300., 400.}));
        testSubdivide(plugin);
        testDrawBoundary(plugin);
        testRandomEdits(plugin, {29, 61, 66, 83, 144, 278});
        testRandomEdits(plugin, {6, 29, 45, 77, 93}, /*ripple=*/ true);
        testRipple(plugin);
        testLabels(plugin);
        testTransformHandle(plugin);
        testBoxCenter(plugin);
        testNudge(plugin);
        testZeroTangent(plugin);
        testChangeDuringDrag(plugin);
        testDrawAfterEdit(plugin);
        testLinesChanged(plugin);
        testHiddenParams(plugin);
        testAutoVisible(plugin);
        testTransition(plugin);
        if ( (argc > 3) && (std::strcmp(argv[3], "--time") == 0) ) {
            std::vector<int> seeds(300);
            std::iota(seeds.begin(), seeds.end(), 0);
            testRandomEdits(plugin, seeds);
            testRandomEdits(plugin, seeds, /*ripple=*/ true);
            timeActions(plugin);
            testForgottenDivisions(plugin);
        }
    } else if (mode == "natron") {
        testHostRectangle(plugin);
        // the tools take the pen before the host's rectangle
        testInsert(plugin);
        testDelete(plugin);
        testSubdivide(plugin);
        testDrawBoundary(plugin);
        testTransformHandle(plugin);
        testBoxCenter(plugin);
        testNudge(plugin);
        testZeroTangent(plugin);
        testViewerToolbar(plugin);
    } else {
        testOpenGL(plugin);
    }
    OFX::Host::PluginCache::clearPluginCache();

    return SxCheck::summary( ("functional_gridwarp_overlay_" + mode).c_str() );
}
