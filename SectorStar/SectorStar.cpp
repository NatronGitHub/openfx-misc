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
 * OFX SectorStar plugin: a sector star test chart, each pixel the exact mean of the chart over the
 * pixel (SupportExt's ofxsSectorStar.h).
 */

#include <algorithm> // std::min, std::max
#include <cmath>
#include <cfloat> // DBL_MAX, FLT_MIN

#include "ofxsThreadSuite.h"
#include "ofxsProcessing.H"
#include "ofxsMacros.h"
#include "ofxsGenerator.h"
#include "ofxsMaskMix.h" // ofxsClampIfInt
#include "ofxsMatrix2D.h"
#include "ofxsTransformInteract.h"
#include "ofxsCoords.h"
#include "ofxsNonFinite.h" // roundFromDouble
#include "ofxsSectorStar.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "SectorStar"
#define kPluginGrouping "Draw"
#define kPluginDescription \
    "Generate a sector star test chart: a disc divided into Cycles periods of a pattern that depends only on the angle, a sinusoid or a square wave, between Color 0 (the troughs) and Color 1 (the crests), over Background.\n" \
    "\n" \
    "Each pixel is the exact mean of the chart over the pixel's area (a box filter), computed in double precision, under any Transform, pixel aspect ratio and render scale: there is no aliasing from point sampling, and a pixel at render scale 1/2 is the mean of the four pixels it covers at full scale. The chart is the ground truth for a resolution measurement, or for comparing a filter's output with the exact answer.\n" \
    "\n" \
    "At a distance r from the center, the pattern has Cycles / (2 pi r) cycles per unit (canonical coordinates, before the Transform): its frequency rises towards the center, where it is above the Nyquist limit of half a cycle per pixel inside a radius of Cycles / pi pixels. There the box-filtered chart still shows moire patterns, as an ideal sensor with a 100 percent fill factor would. The center disc (Center Radius), filled with the mean of the two colors, hides most of that area.\n" \
    "\n" \
    "The sinusoid is linear in the output values: the output is not encoded with a transfer function. Charts for the ISO 12233 resolution method use 144 cycles (or 72), a sinusoid in linear reflectance and a center marker of 1/20 of the diameter (Center Radius 0.05); the analysis linearizes the image first.\n" \
    "\n" \
    "With Rotate 0, a crest (Color 1) is centered on the positive x axis. In the general context, when From Source is checked (it is checked by default), Frame Range takes the frame range of Source, or 1-1 without a connected Source; when it is unchecked, Frame Range sets the frame range."
#define kPluginIdentifier "net.sf.openfx.SectorStar"
// history:
// 1.0 initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

// The default of From Source, next to Frame Range (general context): checked, the frame range is Source's, 1-1 without
// it (ofxsGenerator.h); version 1 is the first one, so it is checked
constexpr GeneratorFrameRangeEnum kFrameRangeDefault = GeneratorFrameRangeEnum::eGeneratorFrameRangeFromSource;

#define kSupportsByte true
#define kSupportsUShort true
#define kSupportsHalf false
#define kSupportsFloat true

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
// true: GeneratorPlugin sets the output depth from "Output Bit Depth", which the OFX spec
// allows only if host and plugin both declare 1; the Source clip's images are never fetched
#define kSupportsMultipleClipDepths true
#define kRenderThreadSafety eRenderFullySafe

#define kParamWaveform "waveform"
#define kParamWaveformLabel "Waveform"
#define kParamWaveformHint "The pattern along a circle about the center."
#define kParamWaveformOptionSine "Sine", "A sinusoid: one frequency on each circle.", "sine"
#define kParamWaveformOptionSquare "Square", "A square wave: sectors of Color 0 and Color 1 (a binary star).", "square"
enum WaveformEnum
{
    eWaveformSine = 0,
    eWaveformSquare,
};

#define kParamCycles "cycles"
#define kParamCyclesLabel "Cycles"
#define kParamCyclesHint "The number of periods of the pattern around the circle (a crest and a trough each). The ISO 12233 resolution method uses 144 or 72. The render time grows with Cycles: where the pattern is finer than the pixels (inside a radius of about Cycles / 8 pixels), each pixel costs about Cycles operations."
#define kParamCyclesDefault 144

#define kParamRadius "radius"
#define kParamRadiusLabel "Radius"
#define kParamRadiusHint "The radius of the star, in canonical coordinates (pixels at full scale, times the pixel aspect ratio horizontally), before the Transform. Background is drawn outside it. A new instance gets 0.4 times the project height; resetting the parameter gives 0.4."
#define kParamRadiusDefault 0.4 // a new instance gets 0.4 times the project height (the constructor converts it); a reset gives 0.4

// Set at the instance creation, then cleared: Radius still has its default, 0.4, which the constructor multiplies by
// the project height. Radius has no normalised default (kOfxParamPropDefaultCoordinateSystem), since Natron converts
// a 1D normalised default by the project width whatever its double type (README-hosts.txt): this works the same on
// every host.
#define kParamRadiusDefaultNormalised "radiusDefaultNormalised"

#define kParamCenterRadius "centerRadius"
#define kParamCenterRadiusLabel "Center Radius"
#define kParamCenterRadiusHint "The radius of the center disc, as a fraction of Radius: the disc is filled with the mean of Color 0 and Color 1, and hides the center, where the pattern is finer than the pixels. 0.05 gives a disc of 1/20 of the star's diameter; 0 none."
#define kParamCenterRadiusDefault 0.05

#define kParamColor0 "color0"
#define kParamColor0Label "Color 0"
#define kParamColor0Hint "The color of the troughs of the pattern."

#define kParamColor1 "color1"
#define kParamColor1Label "Color 1"
#define kParamColor1Hint "The color of the crests of the pattern."

#define kParamBackground "background"
#define kParamBackgroundLabel "Background"
#define kParamBackgroundHint "The color outside Radius. Its alpha can be 0 for a transparent surround."

#define kParamTransformGroup "transformGroup"
#define kParamTransformGroupLabel "Transform"

// The values of a render: the chart (in canonical coordinates before the Transform), the pixel-to-chart
// map and the colors.
struct StarValues
{
    SectorStar::Params color1; // the weight of Color 1: (1 + s) / 2 inside the star, 1/2 in the center disc, 0 outside
    SectorStar::Params inside; // the weight of the star, 1 inside Radius and 0 outside
    double A[2][3] = { { 0., 0., 0. }, { 0., 0., 0. } }; // chart = A (x + 0.5, y + 0.5, 1) at the pixel (x, y)
    bool empty = true; // no star (Radius 0, a degenerate Transform): Background everywhere
    double c0[4] = { 0., 0., 0., 0. };
    double c1[4] = { 0., 0., 0., 0. };
    double bg[4] = { 0., 0., 0., 0. };
};

class SectorStarProcessorBase
    : public ImageProcessor
{
protected:
    StarValues _v;

public:
    SectorStarProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
    {
    }

    void setValues(const StarValues& v)
    {
        _v = v;
    }
};

template <class PIX, int nComponents, int maxValue>
class SectorStarProcessor
    : public SectorStarProcessorBase
{
public:
    SectorStarProcessor(ImageEffect &instance)
        : SectorStarProcessorBase(instance)
    {
    }

private:
    // the RGBA index of the component k
    static int rgbaIndex(int k)
    {
        return (nComponents == 1) ? 3 : k;
    }

    void multiThreadProcessImages(const OfxRectI& procWindow,
                                  const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        const double (&A)[2][3] = _v.A;
        // the pixel's footprint in chart coordinates: the parallelogram spanned by e1 and e2
        const double e1[2] = { A[0][0], A[1][0] };
        const double e2[2] = { A[0][1], A[1][1] };
        // the radius of a disc that contains the footprint, about its center
        const double rad = 0.5 * std::hypot( std::abs(e1[0]) + std::abs(e2[0]), std::abs(e1[1]) + std::abs(e2[1]) );
        const double rMax = _v.inside.rMax;
        const double rMin = _v.inside.rMin;
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            const double yc = y + 0.5;
            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                double w1 = 0.; // the weight of Color 1
                double win = 0.; // the weight of the star (Color 0 and Color 1), the rest is Background
                if (!_v.empty) {
                    const double xc = x + 0.5;
                    const double cx = A[0][0] * xc + A[0][1] * yc + A[0][2];
                    const double cy = A[1][0] * xc + A[1][1] * yc + A[1][2];
                    const double dist = std::hypot(cx - _v.inside.cx, cy - _v.inside.cy);
                    if (dist + rad < rMin) {
                        // inside the center disc: the mean of the colors
                        w1 = 0.5;
                        win = 1.;
                    } else if ( !(dist - rad > rMax) ) {
                        w1 = SectorStar::meanOverParallelogram(_v.color1, cx, cy, e1, e2);
                        // the footprint straddles the circle of radius rMax: the fraction inside it
                        win = (dist + rad < rMax) ? 1. : SectorStar::meanOverParallelogram(_v.inside, cx, cy, e1, e2);
                    }
                }
                const double w0 = win - w1;
                const double wb = 1. - win;
                for (int k = 0; k < nComponents; ++k) {
                    const int c = rgbaIndex(k);
                    const double out = w0 * _v.c0[c] + w1 * _v.c1[c] + wb * _v.bg[c];
                    // the float range at the store (converting a double beyond it to float is undefined)
                    dstPix[k] = ofxsClampIfInt<PIX, maxValue>(roundFromDouble<float>(out * maxValue), 0, maxValue);
                }
                dstPix += nComponents;
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class SectorStarPlugin
    : public GeneratorPlugin
{
public:
    SectorStarPlugin(OfxImageEffectHandle handle)
        : GeneratorPlugin(handle, true, kSupportsByte, kSupportsUShort, kSupportsHalf, kSupportsFloat)
    {
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        _waveform = fetchChoiceParam(kParamWaveform);
        _cycles = fetchIntParam(kParamCycles);
        _radius = fetchDoubleParam(kParamRadius);
        _centerRadius = fetchDoubleParam(kParamCenterRadius);
        _color0 = fetchRGBAParam(kParamColor0);
        _color1 = fetchRGBAParam(kParamColor1);
        _background = fetchRGBAParam(kParamBackground);
        assert(_waveform && _cycles && _radius && _centerRadius && _color0 && _color1 && _background);
        _translate = fetchDouble2DParam(kParamTransformTranslate);
        _rotate = fetchDoubleParam(kParamTransformRotate);
        _scale = fetchDouble2DParam(kParamTransformScale);
        _scaleUniform = fetchBooleanParam(kParamTransformScaleUniform);
        _skewX = fetchDoubleParam(kParamTransformSkewX);
        _skewY = fetchDoubleParam(kParamTransformSkewY);
        _skewOrder = fetchChoiceParam(kParamTransformSkewOrder);
        _center = fetchDouble2DParam(kParamTransformCenter);
        assert(_translate && _rotate && _scale && _scaleUniform && _skewX && _skewY && _skewOrder && _center);
        // on a host that ignores normalised defaults: the untouched default center (the project's center) in canonical
        // coordinates
        ofxsTransformDenormaliseDefaults(*this);
        // on every host, a new instance's Radius: 0.4 times the project height (kParamRadiusDefaultNormalised)
        BooleanParam* radiusDefaultNormalised = fetchBooleanParam(kParamRadiusDefaultNormalised);
        assert(radiusDefaultNormalised);
        if ( radiusDefaultNormalised->getValue() ) {
            if (_radius->getNumKeys() == 0) {
                _radius->setValue(_radius->getValue() * getProjectSize().y);
            }
            radiusDefaultNormalised->setValue(false);
        }
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    virtual Clip* getSrcClip() const OVERRIDE FINAL
    {
        return _srcClip;
    }

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(SectorStarProcessorBase &, const RenderArguments &args);

    void getStarValues(double time, const OfxPointD& renderScale, double par, StarValues* v);

    Clip* _srcClip = NULL;
    ChoiceParam* _waveform = NULL;
    IntParam* _cycles = NULL;
    DoubleParam* _radius = NULL;
    DoubleParam* _centerRadius = NULL;
    RGBAParam* _color0 = NULL;
    RGBAParam* _color1 = NULL;
    RGBAParam* _background = NULL;
    Double2DParam* _translate = NULL;
    DoubleParam* _rotate = NULL;
    Double2DParam* _scale = NULL;
    BooleanParam* _scaleUniform = NULL;
    DoubleParam* _skewX = NULL;
    DoubleParam* _skewY = NULL;
    ChoiceParam* _skewOrder = NULL;
    Double2DParam* _center = NULL;
};

// The chart is in canonical coordinates mapped through the inverse of the Transform: the star is
// centered at Center, and Translate moves it. The output pixel (x, y) at render scale renderScale is
// the canonical box [x, x + 1] * par / renderScale.x by [y, y + 1] / renderScale.y.
void
SectorStarPlugin::getStarValues(double time,
                                const OfxPointD& renderScale,
                                double par,
                                StarValues* v)
{
    _color0->getValueAtTime(time, v->c0[0], v->c0[1], v->c0[2], v->c0[3]);
    _color1->getValueAtTime(time, v->c1[0], v->c1[1], v->c1[2], v->c1[3]);
    _background->getValueAtTime(time, v->bg[0], v->bg[1], v->bg[2], v->bg[3]);

    const OfxPointD translate = _translate->getValueAtTime(time);
    const OfxPointD center = _center->getValueAtTime(time);
    OfxPointD scale = _scale->getValueAtTime(time);
    if ( _scaleUniform->getValueAtTime(time) ) {
        scale.y = scale.x;
    }
    const double rads = ofxsToRadians( _rotate->getValueAtTime(time) );
    const double skewX = _skewX->getValueAtTime(time);
    const double skewY = _skewY->getValueAtTime(time);
    const bool skewOrderYX = (_skewOrder->getValueAtTime(time) == 1);
    const double radius = _radius->getValueAtTime(time);

    SectorStar::Params p;
    p.binary = (_waveform->getValueAtTime(time) == (int)eWaveformSquare);
    // (the param's range is [1, 100000]: a smaller value from a host that ignores it is 1)
    p.cycles = (std::max)(_cycles->getValueAtTime(time), 1);
    p.phase = 0.;
    p.rMax = radius;
    // (the param's range is [0, 1]: a value beyond it, or NaN, from a host that ignores it is clamped, NaN to 0)
    const double centerRadius = _centerRadius->getValueAtTime(time);
    p.rMin = ( (centerRadius > 0.) ? (std::min)(centerRadius, 1.) : 0. ) * radius;
    p.cx = center.x;
    p.cy = center.y;
    p.mean = 0.5;
    p.amplitude = 0.5;
    p.inner = 0.5;
    p.outer = 0.;
    v->color1 = p;
    p.binary = false;
    p.cycles = 1; // the amplitude is 0: only the areas count, and one cycle costs the least
    p.mean = 1.;
    p.amplitude = 0.;
    p.inner = 1.;
    p.outer = 0.;
    v->inside = p;

    // pixel (at the render scale) -> canonical -> chart
    const Matrix3x3 m = ofxsMatInverseTransformCanonical(translate.x, translate.y, scale.x, scale.y, skewX, skewY, skewOrderYX, rads, center.x, center.y) *
                        ofxsMatScale(Coords::parOrOne(par) / renderScale.x, 1. / renderScale.y);
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 3; ++j) {
            v->A[i][j] = m.m[3 * i + j];
        }
    }
    const double det = v->A[0][0] * v->A[1][1] - v->A[0][1] * v->A[1][0];
    bool finite = true;
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 3; ++j) {
            finite = finite && std::isfinite(v->A[i][j]);
        }
    }
    // a zero scale (the star shrinks to a point) or a Radius that is not positive: no star. The scale test is not
    // redundant: ofxsMatInverseTransformCanonical replaces a scale below FLT_MIN by FLT_MIN, which leaves the matrix finite and
    // invertible
    v->empty = !(radius > 0.) || !std::isfinite(radius) || !finite || !(det != 0.) ||
               (std::fabs(scale.x) < FLT_MIN) || (std::fabs(scale.y) < FLT_MIN);
}

void
SectorStarPlugin::setupAndProcess(SectorStarProcessorBase &processor,
                                  const RenderArguments &args)
{
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    if ( ( dst->getPixelDepth() != _dstClip->getPixelDepth() ) ||
         ( dst->getPixelComponents() != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    StarValues v;
    getStarValues( args.time, args.renderScale, dst->getPixelAspectRatio(), &v );
    processor.setDstImg( dst.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    processor.setValues(v);
    processor.process();
}

template <int nComponents>
void
SectorStarPlugin::renderInternal(const RenderArguments &args,
                                 BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        SectorStarProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        SectorStarProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        SectorStarProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
SectorStarPlugin::render(const RenderArguments &args)
{
    const BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    const PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    checkComponents(dstBitDepth, dstComponents);
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentAlpha) {
        renderInternal<1>(args, dstBitDepth);
    } else {
        throwSuiteStatusException(kOfxStatErrFormat);
    }
}

void
SectorStarPlugin::changedParam(const InstanceChangedArgs &args,
                               const std::string &paramName)
{
    if (paramName == kParamTransformResetCenter) {
        // the default: the project's center
        const OfxPointD size = getProjectSize();
        const OfxPointD offset = getProjectOffset();
        _center->setValue(offset.x + 0.5 * size.x, offset.y + 0.5 * size.y);
    } else {
        GeneratorPlugin::changedParam(args, paramName);
    }
}

void
SectorStarPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    clipPreferences.setOutputHasContinuousSamples(true);
    GeneratorPlugin::getClipPreferences(clipPreferences);
}

// The overlay: the area's handles (with Extent Size) and the transform's (OpenGL for V1, the DrawSuite for
// V2, from the same code). Each event goes to the transform, then the area; they are drawn in the reverse
// order.
class SectorStarInteract
    : public GeneratorInteract
{
public:
    SectorStarInteract(OfxInteractHandle handle,
                       ImageEffect* effect)
        : GeneratorInteract(handle, effect)
        , _transform(effect, this)
    {
    }

private:
    virtual bool draw(const DrawArgs &args) OVERRIDE FINAL
    {
        const bool area = GeneratorInteract::draw(args);
        const bool transform = _transform.draw(args);

        return area || transform;
    }

    virtual bool penMotion(const PenArgs &args) OVERRIDE FINAL
    {
        return _transform.penMotion(args) || GeneratorInteract::penMotion(args);
    }

    virtual bool penDown(const PenArgs &args) OVERRIDE FINAL
    {
        return _transform.penDown(args) || GeneratorInteract::penDown(args);
    }

    virtual bool penUp(const PenArgs &args) OVERRIDE FINAL
    {
        return _transform.penUp(args) || GeneratorInteract::penUp(args);
    }

    virtual bool keyDown(const KeyArgs &args) OVERRIDE FINAL
    {
        return _transform.keyDown(args) || GeneratorInteract::keyDown(args);
    }

    virtual bool keyUp(const KeyArgs &args) OVERRIDE FINAL
    {
        return _transform.keyUp(args) || GeneratorInteract::keyUp(args);
    }

    virtual bool keyRepeat(const KeyArgs &args) OVERRIDE FINAL
    {
        return _transform.keyRepeat(args) || GeneratorInteract::keyRepeat(args);
    }

    virtual void gainFocus(const FocusArgs &args) OVERRIDE FINAL
    {
        _transform.gainFocus(args);
        GeneratorInteract::gainFocus(args);
    }

    virtual void loseFocus(const FocusArgs &args) OVERRIDE FINAL
    {
        _transform.loseFocus(args);
        GeneratorInteract::loseFocus(args);
    }

    TransformInteractHelper _transform;
};

class SectorStarOverlayDescriptorV2
    : public DefaultEffectOverlayDescriptorV2<SectorStarOverlayDescriptorV2, SectorStarInteract>
{
};

mDeclarePluginFactory(SectorStarPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
SectorStarPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);
    desc.addSupportedContext(eContextGenerator);
    desc.addSupportedContext(eContextGeneral);
    if (kSupportsByte) {
        desc.addSupportedBitDepth(eBitDepthUByte);
    }
    if (kSupportsUShort) {
        desc.addSupportedBitDepth(eBitDepthUShort);
    }
    if (kSupportsFloat) {
        desc.addSupportedBitDepth(eBitDepthFloat);
    }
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

    // the area and transform overlay (V2: the DrawSuite, else OpenGL)
    ofxsSetOverlayInteractDescriptorV2(desc, new SectorStarOverlayDescriptorV2);
}

static void
defineColor(ImageEffectDescriptor &desc,
            PageParamDescriptor *page,
            const char* name,
            const char* label,
            const char* hint,
            double r,
            double g,
            double b,
            double a)
{
    RGBAParamDescriptor* param = desc.defineRGBAParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(r, g, b, a);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(0, 0, 0, 0, 1, 1, 1, 1);
    if (page) {
        page->addChild(*param);
    }
}

void
SectorStarPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                           ContextEnum context)
{
    // there has to be an input clip, even for generators: with Extent Default, the output follows it
    ClipDescriptor* srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setOptional(true);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the format first, then the chart, its transform, the area and the frame range
    generatorDescribeFormat(page, desc, eGeneratorExtentDefault); // the project, or the Source's RoD
    generatorDescribeOutputComponents(page, desc, *dstClip, ePixelComponentRGBA);

    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamWaveform);
        param->setLabel(kParamWaveformLabel);
        param->setHint(kParamWaveformHint);
        assert(param->getNOptions() == eWaveformSine);
        param->appendOption(kParamWaveformOptionSine);
        assert(param->getNOptions() == eWaveformSquare);
        param->appendOption(kParamWaveformOptionSquare);
        param->setDefault( (int)eWaveformSine );
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamCycles);
        param->setLabel(kParamCyclesLabel);
        param->setHint(kParamCyclesHint);
        param->setDefault(kParamCyclesDefault);
        param->setRange(1, 100000);
        param->setDisplayRange(4, 360);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamRadius);
        param->setLabel(kParamRadiusLabel);
        param->setHint(kParamRadiusHint);
        param->setDoubleType(eDoubleTypeY);
        // canonical (setDoubleType writes it where the host has the property); converted by the constructor, see
        // kParamRadiusDefaultNormalised
        param->setDefault(kParamRadiusDefault);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0., 1000.); // Resolve requires a display range
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamCenterRadius);
        param->setLabel(kParamCenterRadiusLabel);
        param->setHint(kParamCenterRadiusHint);
        param->setDefault(kParamCenterRadiusDefault);
        param->setRange(0., 1.);
        param->setDisplayRange(0., 0.2);
        if (page) {
            page->addChild(*param);
        }
    }
    defineColor(desc, page, kParamColor0, kParamColor0Label, kParamColor0Hint, 0., 0., 0., 1.);
    defineColor(desc, page, kParamColor1, kParamColor1Label, kParamColor1Hint, 1., 1., 1., 1.);
    defineColor(desc, page, kParamBackground, kParamBackgroundLabel, kParamBackgroundHint, 0.18, 0.18, 0.18, 1.);

    // the transform of the chart, about Center (the star's center, the project's center by default)
    GroupParamDescriptor* group = desc.defineGroupParam(kParamTransformGroup);
    group->setLabel(kParamTransformGroupLabel);
    group->setOpen(true);
    if (page) {
        page->addChild(*group);
    }
    ofxsTransformDescribeParams(desc, page, group, /*isOpen=*/ true, /*oldParams=*/ false, /*hasAmount=*/ false, /*noTranslate=*/ false);
    {
        ParamDescriptor* param = desc.getParamDescriptor(kParamTransformCenter);
        if (param) {
            param->setHint("The center of the star, and of the rotation, scale and skew.");
        }
        // Reset Center sets the default, the project's center (changedParam)
        ParamDescriptor* reset = desc.getParamDescriptor(kParamTransformResetCenter);
        if (reset) {
            reset->setHint("Reset the center to the project's center, its default.");
        }
    }

    generatorDescribeArea(page, desc);
    generatorDescribeFrameRange(page, desc, context, kFrameRangeDefault);
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamRadiusDefaultNormalised);
        param->setDefault(true);
        param->setEvaluateOnChange(false);
        param->setIsSecretAndDisabled(true);
        param->setIsPersistent(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    generatorDescribeEnd(page, desc);
} // SectorStarPluginFactory::describeInContext

ImageEffect*
SectorStarPluginFactory::createInstance(OfxImageEffectHandle handle,
                                        ContextEnum /*context*/)
{
    return new SectorStarPlugin(handle);
}

static SectorStarPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
