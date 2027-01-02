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
 * The host of the tests of the viewer overlays: hostDemo's host classes (openfx/HostSupport/examples) with overlays, which
 * hostDemo itself doesn't have, and a viewer that records what is drawn and sends the pen and key actions.
 */

#ifndef openfx_misc_tests_common_OverlayHost_h
#define openfx_misc_tests_common_OverlayHost_h

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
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

namespace OverlayHost {
using SxCheck::check;
typedef OFX::Host::ImageEffect::ImageEffectPlugin Plugin;
typedef OFX::Host::ImageEffect::Descriptor Descriptor;

enum ModeEnum
{
    eModeDrawSuite, // a DrawSuite and no selection rectangle
    eModeNatron, // Natron 2.6: a DrawSuite, and it draws the selection rectangle and sends it to the plug-in
    eModeOpenGL, // DaVinci Resolve: no DrawSuite; and no OpenGL context current: nothing is drawn
};

// Counts the edit blocks, the changes and the messages of the plug-in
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

    OfxStatus editBegin(const std::string& name) override
    {
        lastBlock = name;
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
        if (param->getName() == refused) {
            dynamic_cast<MyHost::MyStringInstance&>(*param).set("");
        }
        if (notifies) {
            MyHost::MyEffectInstance::paramChangedByPlugin(param);
        }
    }

    OfxStatus vmessage(const char* /*type*/, const char* /*id*/, const char* format, va_list args) override
    {
        char text[2000];
        std::vsnprintf(text, sizeof(text), format, args);
        lastMessage = text;
        ++messages;

        return kOfxStatOK;
    }

    // the user cancels an analysis at its update number cancelAt
    bool progressUpdate(double t) override
    {
        MyHost::MyEffectInstance::progressUpdate(t);

        return ++updates != cancelAt;
    }

    // what the clip Source shows from now on, as hostDemo's -i; "none" disconnects it
    void setSource(const std::string& input)
    {
        MyHost::InputSpec spec;
        std::string error;
        check(MyHost::parseInputSpec(input, spec, error), "the input " + input + ": " + error);
        dynamic_cast<MyHost::MyClipInstance&>( *getClip(kOfxImageEffectSimpleSourceClipName) ).setInput(spec);
    }

    // as if the user changed the project: the clips get it from the clip preferences
    void setPixelAspectRatio(double v)
    {
        _par = v;
        getClipPreferences();
    }

    double getProjectPixelAspectRatio() const override { return (_par > 0.) ? _par : MyHost::MyEffectInstance::getProjectPixelAspectRatio(); }

    // an input whose format and region of definition are formatOrigin to formatOrigin + format, in canonical coordinates
    class Input
        : public MyHost::MyClipInstance
    {
    public:
        using MyHost::MyClipInstance::MyClipInstance;
        OfxRectD getRegionOfDefinition(OfxTime /*time*/) const override
        {
            const Effect& effect = *static_cast<const Effect*>(_effect);

            return {effect.formatOrigin.x, effect.formatOrigin.y, effect.formatOrigin.x + effect.format.x, effect.formatOrigin.y + effect.format.y};
        }
        OfxRectI getFormat() const override
        {
            const Effect& effect = *static_cast<const Effect*>(_effect);
            const double par = effect.getProjectPixelAspectRatio();
            const OfxPointD& o = effect.formatOrigin;
            const OfxPointD& format = effect.format;

            return { static_cast<int>( std::lround(o.x / par) ), static_cast<int>(o.y),
                     static_cast<int>( std::lround( (o.x + format.x) / par ) ), static_cast<int>(o.y + format.y) };
        }
    };

    OFX::Host::ImageEffect::ClipInstance* newClipInstance(OFX::Host::ImageEffect::Instance* plugin, OFX::Host::ImageEffect::ClipDescriptor* descriptor, int index) override
    {
        return descriptor->isOutput() ? MyHost::MyEffectInstance::newClipInstance(plugin, descriptor, index) : new Input(this, descriptor);
    }

    // false for a host that doesn't tell the plug-in about the plug-in's own changes: a slide of GridWarp's Divisions is much faster
    bool notifies = true;
    std::string refused; // the name of a string param that this host empties when the plug-in sets it
    OfxPointD format = {768., 576.};
    OfxPointD formatOrigin = {0., 0.};
    int messages = 0;
    std::string lastMessage;
    std::string lastBlock; // the name of the last edit block
    int blocks = 0, depth = 0, changes = 0, changesOutOfBlock = 0;
    int updates = 0, cancelAt = 0; // of the progress

private:
    double _par = 0.; // or 0: hostDemo's, 16/15
};

// EffectT, derived from Effect, is the class of the instances
template <class EffectT>
class Host
    : public MyHost::Host
{
public:
    explicit Host(ModeEnum mode)
        : _drawSuite(mode != eModeOpenGL)
    {
        _properties.setIntProperty(kOfxImageEffectPropSupportsOverlays, 1);
        _properties.setIntProperty(kOfxInteractHostPropSupportsKeyModifiers, 1);
        if (mode == eModeOpenGL) {
            _properties.setStringProperty(kOfxPropName, "DaVinciResolve");
        }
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
        return new EffectT(plugin, desc, context);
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
    int getKeyModifiers() const override { return (shift ? kOfxKeyModifierShift : 0) | (control ? kOfxKeyModifierControl : 0); }
    void getBackgroundColour(double &r, double &g, double &b) const override { r = g = b = 0.; }
    bool getSuggestedColour(double& r, double& g, double& b) const override
    {
        r = suggestedColour.r;
        g = suggestedColour.g;
        b = suggestedColour.b;

        return suggestsColour;
    }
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
    bool control = false;
    bool suggestsColour = false; // whether the host suggests suggestedColour
    OfxRGBColourD suggestedColour = {0., 0., 0.};
    int redraws = 0;
    std::vector<Primitive> primitives;
    std::vector<Text> texts;

private:
    OfxRGBAColourF _colour = {0.f, 0.f, 0.f, 0.f};
    OfxRGBAColourD _picker = {-1., -1., -1., -1.};
};

inline bool
is(const OfxPointD& p,
   double x,
   double y)
{
    return std::fabs(p.x - x) < 1e-6 && std::fabs(p.y - y) < 1e-6;
}

// An instance of the plug-in and its viewer
template <class EffectT>
struct Session
{
    explicit Session(Plugin* plugin,
                     const char* context = kOfxImageEffectContextGeneral)
        : instance( plugin->createInstance(context, nullptr) )
        , effect( dynamic_cast<EffectT*>( instance.get() ) )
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

    double number(const std::string& name) const
    {
        double v = 0.;
        param<MyHost::MyDoubleInstance>(name).get(v);

        return v;
    }

    std::string text(const std::string& name) const
    {
        std::string v;
        param<MyHost::MyStringInstance>(name).get(v);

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
    EffectT* effect;
    std::unique_ptr<Overlay> overlay;
};

// Runs the tests of the plug-in id, loaded from the directory, on a Host<EffectT>. Returns the exit status of main().
template <class EffectT, class Tests>
int
run(const std::string& name,
    ModeEnum mode,
    const char* directory,
    const char* id,
    const Tests& tests)
{
    Host<EffectT> host(mode);
    OFX::Host::PluginCache::useStdOFXPluginsLocation(false); // an installed plug-in of a higher version would be chosen
    OFX::Host::PluginCache* cache = OFX::Host::PluginCache::getPluginCache();
    cache->setCacheVersion(name);
    cache->addFileToPath(directory);
    OFX::Host::ImageEffect::PluginCache effects(&host); // outlives the plug-in cache's content
    effects.registerInCache(*cache);
    cache->scanPluginFiles();
    if ( Plugin* plugin = effects.getPluginById(id) ) {
        tests(plugin);
    } else {
        check(false, std::string("no ") + id + " in " + directory);
    }
    OFX::Host::PluginCache::clearPluginCache();

    return SxCheck::summary( name.c_str() );
}

// The mode of the command line: false if it is none
inline bool
modeFromName(const std::string& name,
             ModeEnum* mode)
{
    *mode = (name == "drawsuite") ? eModeDrawSuite : (name == "natron") ? eModeNatron : eModeOpenGL;

    return name == "drawsuite" || name == "natron" || name == "opengl";
}
} // namespace OverlayHost

#endif // openfx_misc_tests_common_OverlayHost_h
