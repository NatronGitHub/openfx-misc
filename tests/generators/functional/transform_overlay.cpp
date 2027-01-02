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

// functional_generators_transform_{drawsuite,natron,opengl}: when SectorStar and NoiseOFX show the handles of their
// transform, on the host of tests/common/OverlayHost.h. The plug-ins are loaded from the build tree.
//
// Usage: functional_generators_transform PLUGIN_DIRECTORY drawsuite|natron|opengl
// - natron: the transform is on a page, and its handles are shown while the page is enabled: Natron enables the page of the
//   open tab only. Opening a tab sets no param;
// - drawsuite, opengl: the transform is in a group, folded at first. Its handles follow the folds that the host tells of,
//   and Show Interact, for a host that tells of none. With opengl, no OpenGL context is current: nothing is drawn, and the
//   pen tells whether the handles are there.
// In all of them, the handles of the area (and of NoiseOFX's ramp) don't depend on it. NoiseOFX's color is on a page or in
// a group too.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "tests/common/OverlayHost.h"

namespace {
using SxCheck::check;
using OverlayHost::Plugin;

// Counts how many times the plug-in clears its message
class Effect
    : public OverlayHost::Effect
{
public:
    using OverlayHost::Effect::Effect;
    OfxStatus clearPersistentMessage() override
    {
        ++clears;

        return OverlayHost::Effect::clearPersistentMessage();
    }

    int clears = 0;
};

typedef OverlayHost::Session<Effect> Session;

const char* const kSectorStar = "net.sf.openfx.SectorStar";
const char* const kNoise = "net.sf.openfx.NoisePlugin";
const char* const kPage = "transformPage";
const char* const kGroup = "transformGroup";
const char* const kShowInteract = "transformInteractOpen";

int
property(const Session& s,
         const char* param,
         const char* name)
{
    return s.effect->getParam(param)->getProperties().getIntProperty(name);
}

// Whether a drag from a position is trapped and moves the param moved (put back after it)
bool
drags(const Session& s,
      const OfxPointD& from,
      const char* moved)
{
    const OfxPointD before = s.at(moved);
    const bool down = s.overlay->down(from.x, from.y);
    s.overlay->motion(from.x + 20., from.y + 10.);
    s.overlay->up(from.x + 20., from.y + 10.);
    const OfxPointD after = s.at(moved);
    const bool changed = (after.x != before.x) || (after.y != before.y);
    check(down == changed, std::string("the pen down is trapped only if the drag sets ") + moved);
    s.point(moved).set(before.x, before.y);

    return changed;
}

void
checkTransform(const Session& s,
               bool draws,
               bool shown,
               const std::string& when)
{
    s.overlay->draw();
    if (draws) {
        check(s.overlay->primitives.empty() != shown, when + (shown ? ": the handles are drawn" : ": nothing is drawn"));
    }
    check(drags(s, s.at("transformCenter"), "transformTranslate") == shown, when + (shown ? ": the pen moves them" : ": the pen moves nothing"));
}

// Whether something is drawn in a colour
bool
drawsIn(const Session& s,
        const OfxRGBColourD& c)
{
    s.overlay->draw();

    return std::any_of(s.overlay->primitives.begin(), s.overlay->primitives.end(), [&c](const OverlayHost::Overlay::Primitive& p) {
        return (p.colour.r == float(c.r)) && (p.colour.g == float(c.g)) && (p.colour.b == float(c.b));
    });
}

// The handles of the transform, shown, are yellow, and those of the area light grey, unless the host suggests a colour
void
checkColours(const Session& s)
{
    const OfxRGBColourD yellow = {1., 1., 0.}, grey = {0.8, 0.8, 0.8}, blue = {0., 0.25, 1.};
    check(drawsIn(s, yellow) && !drawsIn(s, grey), "the transform's handles are yellow");
    MyHost::MyChoiceInstance& extent = s.param<MyHost::MyChoiceInstance>("extent");
    int before = 0;
    extent.get(before);
    extent.set(1); // Size
    s.changed("extent");
    check(drawsIn(s, yellow) && drawsIn(s, grey), "the area's are light grey");
    s.overlay->suggestsColour = true;
    s.overlay->suggestedColour = blue;
    check(drawsIn(s, blue) && !drawsIn(s, yellow) && !drawsIn(s, grey), "the host's suggested colour wins");
    s.overlay->suggestsColour = false;
    extent.set(before);
    s.changed("extent");
}

// The handles of the area, and of the ramp of NoiseOFX, with those of the transform hidden
void
checkOthers(const Session& s,
            bool noise)
{
    s.param<MyHost::MyChoiceInstance>("extent").set(1); // Size
    s.changed("extent");
    s.point("bottomLeft").set(200., 150.);
    s.point("size").set(300., 200.);
    check(drags(s, {200., 150.}, "bottomLeft"), "the area's handles, without the transform's");
    if (noise) {
        s.param<MyHost::MyChoiceInstance>("ramp").set(1); // Linear
        s.point("p0").set(600., 500.);
        check(drags(s, {600., 500.}, "p0"), "the ramp's handles, without the transform's");
    }
}

// The params of NoiseOFX's color: on a page in Natron, in a group, unfolded at first, in the other hosts
void
checkColor(const Session& s,
           bool page)
{
    check( (s.effect->getParam("colorPage") != nullptr) == page && (s.effect->getParam("colorGroup") == nullptr) == page,
           page ? "a page for the color, no group" : "a group for the color, no page" );
    if (!page) {
        check(property(s, "colorGroup", kOfxParamPropGroupOpen) == 1, "the color's group is unfolded at first");
    }
    for (const char* name : {"ramp", "color", "p1", "color0", "p0"}) {
        const std::string parent = s.effect->getParam(name)->getProperties().getStringProperty(kOfxParamPropParent);
        check(parent == (page ? "" : "colorGroup"), std::string(name) + ": in the color's group, if there is one");
        if ( page && s.effect->getParam("colorPage") ) {
            const auto& props = s.effect->getParam("colorPage")->getProperties();
            bool found = false;
            for (int i = 0; i < props.getDimension(kOfxParamPropPageChild); ++i) {
                found = found || (props.getStringProperty(kOfxParamPropPageChild, i) == name);
            }
            check(found, std::string(name) + ": on the color's page");
        }
    }
}

// The error of NoiseOFX's last render (a missing mask channel) stays when a tab or a group opens or closes, which renders
// nothing, and a param that may fix it clears it
void
checkClears(const Session& s,
            bool noise,
            const std::vector<std::string>& pagesAndGroups)
{
    if (!noise) {
        return;
    }
    s.effect->clears = 0;
    for (const std::string& name : pagesAndGroups) {
        s.changed(name);
        s.changed(name);
    }
    s.changed(kShowInteract);
    check(s.effect->clears == 0, "a tab, a group or Show Interact doesn't clear the error message");
    s.changed("maskInvert");
    check(s.effect->clears > 0, "the params of the mask do");
}

void
testPage(const Session& s,
         bool noise)
{
    check(s.effect->getParam(kGroup) == nullptr, "no group");
    if ( !s.effect->getParam(kPage) ) {
        check(false, "a page");

        return;
    }
    check(property(s, kShowInteract, kOfxParamPropSecret) == 1, "Show Interact is hidden");
    // as Natron does when the user clicks a tab
    const auto openTab = [&s](bool transform) {
        s.effect->getParam(kPage)->getProperties().setIntProperty(kOfxParamPropEnabled, transform);
        s.changed(kPage);
    };
    openTab(false);
    checkTransform(s, true, false, "first tab");
    s.effect->changes = 0;
    openTab(true);
    check(s.effect->changes == 0, "opening a tab sets no param");
    checkTransform(s, true, true, "Transform tab");
    checkColours(s);
    openTab(false);
    checkTransform(s, true, false, "first tab again");
    check(!s.overlay->motion(s.at("transformCenter").x, s.at("transformCenter").y), "first tab: a pen motion over them is not trapped");
    const int redraws = s.overlay->redraws;
    s.overlay->motion(s.at("transformCenter").x + 1., s.at("transformCenter").y);
    check(s.overlay->redraws == redraws, "and redraws nothing");
    // the tab closed during a drag: the drag ends there, whether or not the pen moves before its button is released
    for (bool interactive : {true, false}) {
        for (bool moves : {true, false}) {
            const std::string drag = std::string("drag interrupted") + (interactive ? ", interactive" : "") + (moves ? ", pen moved" : "") + ": ";
            s.set("transformInteractive", interactive);
            openTab(true);
            const OfxPointD center = s.at("transformCenter"), before = s.at("transformTranslate");
            check(s.overlay->down(center.x, center.y), drag + "the pen down is trapped");
            check(s.overlay->motion(center.x + 20., center.y + 10.), drag + "the pen motion is trapped");
            const OfxPointD moved = s.at("transformTranslate");
            check(OverlayHost::is(moved, before.x, before.y) != interactive, drag + "the drag sets the translate at once only if interactive");
            openTab(false);
            if (moves) {
                s.overlay->motion(center.x + 40., center.y + 30.);
                check(OverlayHost::is(s.at("transformTranslate"), moved.x, moved.y), drag + "no motion on the first tab");
            }
            s.overlay->up(center.x + 40., center.y + 30.);
            check(OverlayHost::is(s.at("transformTranslate"), moved.x, moved.y), drag + "the pen up sets nothing");
            openTab(true);
            s.overlay->motion(center.x + 60., center.y + 50.);
            check(OverlayHost::is(s.at("transformTranslate"), moved.x, moved.y), drag + "it doesn't go on");
            s.point("transformTranslate").set(before.x, before.y);
        }
    }
    openTab(false);
    checkClears(s, noise, {"Controls", kPage, "colorPage"});
    checkOthers(s, noise);
}

void
testGroup(Session& s,
          bool noise,
          bool draws)
{
    check(s.effect->getParam(kPage) == nullptr, "no page");
    check(property(s, kGroup, kOfxParamPropGroupOpen) == 0, "the group is folded at first");
    // a project saved with the handles shown, loaded by a host that says whether the group is unfolded
    const auto reload = [&s](bool unfolded) {
        s.overlay.reset();
        s.effect->destroyInstanceAction();
        s.param<MyHost::MyBooleanInstance>(kShowInteract).set(true);
        s.effect->getParam(kGroup)->getProperties().setIntProperty(kOfxParamPropGroupOpen, unfolded);
        check(s.effect->createInstanceAction() == kOfxStatOK, "create the instance again");
        s.overlay = std::make_unique<OverlayHost::Overlay>(*s.effect);
        check(s.overlay->createInstanceAction() == kOfxStatOK, "and the overlay");
    };
    check(property(s, kShowInteract, kOfxParamPropSecret) == 0 && property(s, kShowInteract, kOfxParamPropEnabled) == 1, "Show Interact is there");
    check(property(s, kShowInteract, kOfxParamPropEvaluateOnChange) == 0, "and renders nothing");
    std::vector<std::string> slaves;
    s.overlay->getSlaveToParam(slaves);
    check(std::find(slaves.begin(), slaves.end(), kShowInteract) != slaves.end(), "and redraws the overlay");
    checkTransform(s, draws, false, "created");
    s.changed(kGroup);
    checkTransform(s, draws, true, "unfolded");
    if (draws) {
        checkColours(s);
    }
    s.changed(kGroup);
    checkTransform(s, draws, false, "folded");
    // unchecked by the user in the unfolded group: folding it doesn't check it
    s.changed(kGroup);
    s.set(kShowInteract, false);
    s.changed(kGroup);
    checkTransform(s, draws, false, "unchecked, then folded");
    // a host that unfolded the group without telling: the user sees Show Interact, so the next change is a fold
    s.set(kShowInteract, true);
    s.changed(kGroup);
    checkTransform(s, draws, false, "Show Interact checked, then folded");
    s.changed(kGroup);
    checkTransform(s, draws, true, "and unfolded again");
    s.changed(kGroup);
    // a reset in the folded group unchecks Show Interact: the next change is still an unfold
    s.set(kShowInteract, false);
    s.changed(kGroup);
    checkTransform(s, draws, true, "Show Interact unchecked by a reset, then unfolded");
    s.changed(kGroup);
    checkTransform(s, draws, false, "and folded");
    // a host that doesn't tell of the folds
    s.set(kShowInteract, true);
    checkTransform(s, draws, true, "Show Interact checked");
    s.set(kShowInteract, false);
    checkTransform(s, draws, false, "Show Interact unchecked");
    checkClears(s, noise, {kGroup, "colorGroup", "Controls"});
    // a host that restores the folds of a project, and says so: the next change is a fold
    reload(true);
    checkTransform(s, draws, true, "loaded unfolded");
    s.changed(kGroup);
    checkTransform(s, draws, false, "loaded unfolded, then folded");
    // a project saved with the handles shown: they are there when it is loaded, with the group folded, and the folds give
    // the state of the group
    reload(false);
    checkTransform(s, draws, true, "loaded");
    s.changed(kGroup);
    checkTransform(s, draws, true, "loaded, then unfolded");
    s.changed(kGroup);
    checkTransform(s, draws, false, "loaded, unfolded, then folded");
    checkOthers(s, noise);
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
    int status = 0;
    for (const char* id : {kSectorStar, kNoise}) {
        const bool noise = (id == kNoise);
        std::printf("%s\n", id);
        status |= OverlayHost::run<Effect>("functional_generators_transform_" + mode, hostMode, argv[1], id, [&](Plugin* plugin) {
            Session s(plugin);
            if (noise) {
                checkColor(s, hostMode == OverlayHost::eModeNatron);
            }
            if (hostMode == OverlayHost::eModeNatron) {
                testPage(s, noise);
            } else {
                testGroup(s, noise, hostMode != OverlayHost::eModeOpenGL);
            }
        });
    }

    return status;
}
