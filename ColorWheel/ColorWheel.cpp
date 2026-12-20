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
 * OFX ColorWheel plugin.
 */

#include <cmath>
#include <climits>
#include <cfloat> // DBL_MAX

#include "ofxsProcessing.H"
#include "ofxsMacros.h"
#include "ofxsGenerator.h"
#include "ofxsLut.h"
#include "ofxsCoords.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "ColorWheelOFX"
#define kPluginGrouping "Image"
#define kPluginDescriptionStart "Generate an image with a color wheel.\n" \
    "\n"
#define kPluginDescriptionBorder2 "The color wheel occupies the full area, minus a black and transparent border of half a pixel width. "
#define kPluginDescriptionBorder1 "The color wheel occupies the full area, minus a one-pixel black and transparent border. "
#define kPluginDescriptionEnd "To set its size and position, set Extent to Size and use Bottom Left and Size.\n" \
    "The wheel is evaluated at the pixel centres, and the edge of the disc is anti-aliased."
#define kPluginDescriptionFrameRange2 "\n" \
    "In the general context, when From Source is checked (it is checked by default, unchecked in version 1), Frame Range takes the frame range of Source, or 1-1 without a connected Source; when it is unchecked, Frame Range sets the frame range."
#define kPluginIdentifier "net.sf.openfx.ColorWheel"
// history:
// 1.0 initial version
//     (no version change) the area params come after the wheel controls, as in the ColorWheel parameter
//     order (#382). Params are identified by name, so saved projects are unchanged.
// 2.0 the wheel radius is half the size minus half a pixel width, in x and in y (version 1: minus one pixel
//     width in x, one pixel height in y), which fits the reference's renders. Version 1 (obsolete, same code)
//     keeps its radius, so that existing projects render the same. The edge of the disc is a linear ramp of
//     the alpha over the last pixel width inside the radius, at the pixel centres, which fits the reference's
//     renders (version 1: the coverage interpolated between the pixel corners nearest to and farthest from the
//     centre).
//     (2.0, not in Natron 2.5.0, changed in place) In the general context, From Source is checked by default:
//     Frame Range follows a connected Source's frame range, 1-1 without it (openfx-supportext#425).
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
// version 2 (not in Natron 2.5.0, changed in place): From Source checked by default, the frame range of a connected
// Source, else 1-1 (ofxsGenerator.h)
static constexpr unsigned kVersionFrameRangeFromSource = 2;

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

#define kParamCenterSaturation "centerSaturation"
#define kParamCenterSaturationLabel "Center Saturation"
#define kParamCenterSaturationHint "HSV saturation at the center of the wheel. The saturation varies linearly with the distance from the center, up to Edge Saturation on the rim."
#define kParamCenterSaturationDefault 0

#define kParamEdgeSaturation "edgeSaturation"
#define kParamEdgeSaturationLabel "Edge Saturation"
#define kParamEdgeSaturationHint "HSV saturation on the rim of the wheel."
#define kParamEdgeSaturationDefault 1

#define kParamCenterValue "centerValue"
#define kParamCenterValueLabel "Center Value"
#define kParamCenterValueHint "HSV value (brightness) at the center of the wheel. The value varies linearly with the distance from the center, up to Edge Value on the rim."
#define kParamCenterValueDefault 1

#define kParamEdgeValue "edgeValue"
#define kParamEdgeValueHint "HSV value (brightness) on the rim of the wheel."
#define kParamEdgeValueLabel "Edge Value"
#define kParamEdgeValueDefault 1

#define kParamGamma "gamma"
#define kParamGammaLabel "Gamma"
#define kParamGammaHint "Gamma applied to the whole wheel after the HSV to RGB conversion: each R, G and B value is raised to the power 1/Gamma. The default (0.45) makes the wheel darker; 1 gives a linear wheel (the HSV to RGB conversion only). A value of 0 sets each channel to 1 where it is at least 1, and to 0 elsewhere."
#define kParamGammaDefault 0.45

#define kParamRotate "rotate"
#define kParamRotateLabel "Rotate"
#define kParamRotateHint "Angle, in degrees, by which the hues turn around the center of the wheel: positive values turn them counter-clockwise, negative values clockwise."
#define kParamRotateDefault 0

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

class ColorWheelProcessorBase
    : public ImageProcessor
{
protected:
    double _centerSaturation;
    double _edgeSaturation;
    double _centerValue;
    double _edgeValue;
    double _gamma;
    double _rotate;
    OfxPointD _center; // in canonical coordinates
    double _radius;
    bool _edgeRamp; // version 2: the edge is a one-pixel linear ramp inside the radius

public:
    /** @brief no arg ctor */
    ColorWheelProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _centerSaturation(0.)
        , _edgeSaturation(0.)
        , _centerValue(0.)
        , _edgeValue(0.)
        , _gamma(0.)
        , _rotate(0.)
        , _center()
        , _radius(1.)
        , _edgeRamp(false)
    {
        _center.x = _center.y = 0.;
    }

    void setValues(const double centerSaturation,
                   const double edgeSaturation,
                   const double centerValue,
                   const double edgeValue,
                   const double gamma,
                   const double rotate,
                   const OfxPointD& center,
                   const double radius,
                   const bool edgeRamp)
    {
        _centerSaturation = centerSaturation;
        _edgeSaturation = edgeSaturation;
        _centerValue = centerValue;
        _edgeValue = edgeValue;
        _gamma = (std::min)(gamma, 1.); // the hard maximum, for hosts that don't enforce it
        _rotate = rotate - 360 * std::floor(rotate / 360.); // bring rotate between 0 and 360
        _center = center;
        _radius = radius;
        _edgeRamp = edgeRamp;
    }
};

template <class PIX, int nComponents, int max>
class ColorWheelProcessor
    : public ColorWheelProcessorBase
{
public:
    // ctor
    ColorWheelProcessor(ImageEffect &instance)
        : ColorWheelProcessorBase(instance)
    {
    }

private:
    static void colorToPIX(const OfxRGBAColourD& color,
                           PIX colorPix[nComponents])
    {
        float colorf[4];

        if (nComponents == 1) {
            // alpha
            colorf[0] = (float)color.a;
        } else if (nComponents == 2) {
            // xy
            colorf[0] = (float)color.r;
            colorf[1] = (float)color.g;
        } else if (nComponents == 3) {
            // rgb
            colorf[0] = (float)color.r;
            colorf[1] = (float)color.g;
            colorf[2] = (float)color.b;
        } else {
            assert(nComponents == 4);
            // rgba
            colorf[0] = (float)color.r;
            colorf[1] = (float)color.g;
            colorf[2] = (float)color.b;
            colorf[3] = (float)color.a;
        }


        if (max == 1) { // implies float, don't clamp
            for (int c = 0; c < nComponents; ++c) {
                colorPix[c] = colorf[c];
            }
        } else {
            // color is supposed to be linear: delinearize first
            if ( (nComponents == 3) || (nComponents == 4) ) {
                // don't delinearize alpha: it is always linear
                for (int c = 0; c < 3; ++c) {
                    if (max == 255) {
                        colorf[c] = Color::to_func_srgb(colorf[c]);
                    } else {
                        assert(max == 65535);
                        colorf[c] = Color::to_func_Rec709(colorf[c]);
                    }
                }
            }
            // clamp and convert to the destination type
            for (int c = 0; c < nComponents; ++c) {
                colorPix[c] = (PIX)Color::floatToInt<max + 1>(colorf[c]);
            }
        }
    }

    // and do some processing
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        double par = _dstImg->getPixelAspectRatio();
        OfxPointD c; // center position in pixel
        if (par <= 0.) {
            par = 1.;
        }

        Coords::toPixelSub(_center, rs, par, &c);
        OfxPointD r; // radius in pixel
        r.x = _radius * rs.x / par;
        r.y = _radius * rs.y;
        const double radiusX = r.x; // the radius in pixels, in x (r is hidden by the colour below)

        // push pixels
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                double dx = (x - c.x) / r.x;
                double dy = (y - c.y) / r.y;

                // approximate subpixel rendering of the disc:
                // - test the pixel corner closer to the center. if it is outside, the pixel is fully outside
                // - version 1: test the pixel corner farther to the center. if it is inside, the pixel is fully
                //   inside; else the pixel is mixed, and its alpha is interpolated between the two corners
                // - version 2: the corners only skip the pixels fully outside; the alpha is a ramp at the pixel
                //   centre (see below)
                OfxPointD p_closer = {(double)x, (double)y};
                OfxPointD p_farther = {(double)x, (double)y};

                if (x <= c.x - 0.5) {
                    p_closer.x += 0.5;
                    p_farther.x -= 0.5;
                } else if (x >= c.x + 0.5) {
                    p_closer.x -= 0.5;
                    p_farther.x += 0.5;
                }
                if (y <= c.y - 0.5) {
                    p_closer.y += 0.5;
                    p_farther.y -= 0.5;
                } else if (y >= c.y + 0.5) {
                    p_closer.y -= 0.5;
                    p_farther.y += 0.5;
                }
                double dx_closer = (p_closer.x - c.x) / r.x;
                double dy_closer = (p_closer.y - c.y) / r.y;
                double dx_farther = (p_farther.x - c.x) / r.x;
                double dy_farther = (p_farther.y - c.y) / r.y;

                // a zero or negative radius would give NaN or garbage: treat it as outside
                if ( (r.x <= 0.) || (r.y <= 0.) || (dx_closer >= 1) || (dy_closer >= 1) ) {
                    // outside
                    for (int c = 0; c < nComponents; ++c) {
                        dstPix[c] = 0;
                    }
                } else {
                    // maybe inside

                    double dsq = dx * dx + dy * dy;
                    double dsq_closer = dx_closer * dx_closer + dy_closer * dy_closer;
                    double dsq_farther = dx_farther * dx_farther + dy_farther * dy_farther;
                    assert(dsq_closer <= dsq_farther);
                    if (dsq_closer > dsq_farther) {
                        // protect against bug
                        std::swap(dsq_closer, dsq_farther);
                    }
                    if (dsq_closer >= 1) {
                        // fully outside
                        for (int c = 0; c < nComponents; ++c) {
                            dstPix[c] = 0;
                        }
                    } else {
                        // fully inside or mixed pixel (partly inside / partly outside)

                        // hue in [0..1]
                        double d = std::sqrt(dsq);
                        double hue = d > 0. ? OFXS_HUE_CIRCLE * std::acos( (std::max)( -1., (std::min)( dx / d, 1. ) ) ) / (2 * OFXS_PI) : 0.;
                        assert(hue == hue);
                        if (dy > 0) {
                            hue = OFXS_HUE_CIRCLE - hue;
                        }
                        hue += _rotate / 360;
                        hue = hue - std::floor(hue / OFXS_HUE_CIRCLE) * OFXS_HUE_CIRCLE;
                        assert(hue >= 0. && hue <= OFXS_HUE_CIRCLE);
                        double saturation = _centerSaturation + d * (_edgeSaturation - _centerSaturation);
                        double value = _centerValue + d * (_edgeValue - _centerValue);
                        float r, g, b;
                        //r = hue; g = saturation; b = value;
                        Color::hsv_to_rgb(hue, saturation, value, &r, &g, &b);
                        OfxRGBAColourD color = {r, g, b, 1.};
                        if (_gamma <= 0.) {
                            color.r = color.r >= 1. ? 1 : 0.;
                            color.g = color.g >= 1. ? 1 : 0.;
                            color.b = color.b >= 1. ? 1 : 0.;
                        } else if (_gamma != 1.) {
                            if (color.r > 0.) {
                                color.r = std::pow(color.r, 1. / _gamma);
                            }
                            if (color.g > 0.) {
                                color.g = std::pow(color.g, 1. / _gamma);
                            }
                            if (color.b > 0.) {
                                color.b = std::pow(color.b, 1. / _gamma);
                            }
                        }
                        colorToPIX(color, dstPix);

                        float a = 1.f;
                        if (_edgeRamp) {
                            // version 2: the alpha falls linearly from 1 to 0 over the last pixel (in x) inside
                            // the radius, at the pixel centre
                            a = (float)(std::max)( 0., (std::min)( (1. - d) * radiusX, 1. ) );
                        } else if (dsq_farther > 1) {
                            // mixed pixel, partly inside / partly outside
                            assert(dsq_closer < 1 && dsq_farther > 1);
                            a = ( 1 - std::sqrt(dsq_closer) ) / ( std::sqrt(dsq_farther) - std::sqrt(dsq_closer) );
                        }
                        if (a < 1.f) {
                            // now mix with the outside pix;
                            for (int c = 0; c < nComponents; ++c) {
                                dstPix[c] *= a;
                            }
                        }
                    }
                }
                dstPix += nComponents;
            }
        }
    } // multiThreadProcessImages
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ColorWheelPlugin
    : public GeneratorPlugin
{
public:
    /** @brief ctor */
    ColorWheelPlugin(OfxImageEffectHandle handle,
                     unsigned int majorVersion)
        : GeneratorPlugin(handle, true, kSupportsByte, kSupportsUShort, kSupportsHalf, kSupportsFloat)
        , _centerSaturation(NULL)
        , _edgeSaturation(NULL)
        , _centerValue(NULL)
        , _edgeValue(NULL)
        , _gamma(NULL)
        , _rotate(NULL)
        , _halfPixelBorder(majorVersion >= 2)
    {

        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents())) );
        _centerSaturation = fetchDoubleParam(kParamCenterSaturation);
        _edgeSaturation = fetchDoubleParam(kParamEdgeSaturation);
        _centerValue = fetchDoubleParam(kParamCenterValue);
        _edgeValue = fetchDoubleParam(kParamEdgeValue);
        _gamma = fetchDoubleParam(kParamGamma);
        _rotate = fetchDoubleParam(kParamRotate);
        assert(_centerSaturation && _edgeSaturation && _centerValue && _edgeValue && _gamma && _rotate);
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(ColorWheelProcessorBase &, const RenderArguments &args);

private:
    DoubleParam* _centerSaturation;
    DoubleParam* _edgeSaturation;
    DoubleParam* _centerValue;
    DoubleParam* _edgeValue;
    DoubleParam* _gamma;
    DoubleParam* _rotate;
    const bool _halfPixelBorder; // version 2: a border of half a pixel width (version 1: one pixel)
    Clip* _srcClip;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from


/* set up and run a processor */
void
ColorWheelPlugin::setupAndProcess(ColorWheelProcessorBase &processor,
                                  const RenderArguments &args)
{
    const double time = args.time;

    // get a dst image
    auto_ptr<Image>  dst( _dstClip->fetchImage(time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth    = dst->getPixelDepth();
    PixelComponentEnum dstComponents  = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    
    // set the images
    processor.setDstImg( dst.get() );

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    double centerSaturation = _centerSaturation->getValueAtTime(time);
    double edgeSaturation = _edgeSaturation->getValueAtTime(time);
    double centerValue = _centerValue->getValueAtTime(time);
    double edgeValue = _edgeValue->getValueAtTime(time);
    double gamma = _gamma->getValueAtTime(time);
    double rotate = _rotate->getValueAtTime(time);
    OfxPointD center = {0., 0.};
    double radius = 1.;
    OfxRectD rod = {0., 0., 0., 0.};
    if ( !getRegionOfDefinition(time, rod) ) {
        if ( _srcClip && _srcClip->isConnected() ) {
            rod = _srcClip->getRegionOfDefinition(time);
        } else {
            OfxPointD siz = getProjectSize();
            OfxPointD off = getProjectOffset();
            rod.x1 = off.x;
            rod.x2 = off.x + siz.x;
            rod.y1 = off.y;
            rod.y2 = off.y + siz.y;
        }
    }
    center.x = (rod.x2 + rod.x1) / 2;
    center.y = (rod.y2 + rod.y1) / 2;
    // radius: leave a black border on each side, half a pixel width in version 2 (as the reference's renders,
    // also in y), one pixel in version 1
    double par = _dstClip->getPixelAspectRatio();
    if (_halfPixelBorder) {
        radius = (std::min)( (rod.x2 - rod.x1) / 2, (rod.y2 - rod.y1) / 2 ) - 0.5 * par / args.renderScale.x;
    } else {
        radius = (std::min)( (rod.x2 - rod.x1) / 2 - par / args.renderScale.x, (rod.y2 - rod.y1) / 2 - 1 / args.renderScale.y );
    }
    processor.setValues(centerSaturation, edgeSaturation, centerValue, edgeValue, gamma, rotate, center, radius, _halfPixelBorder);

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // ColorWheelPlugin::setupAndProcess

// the internal render function
template <int nComponents>
void
ColorWheelPlugin::renderInternal(const RenderArguments &args,
                                 BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        ColorWheelProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        ColorWheelProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        ColorWheelProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
ColorWheelPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert(OFX_COMPONENTS_OK(dstComponents));

    checkComponents(dstBitDepth, dstComponents);

    // do the rendering
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        renderInternal<1>(args, dstBitDepth);
    }
}

void
ColorWheelPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // if no input is connected, output is continuous
    if ( !_srcClip || !_srcClip->isConnected() ) {
        clipPreferences.setOutputHasContinuousSamples(true);
    }

    GeneratorPlugin::getClipPreferences(clipPreferences);
    clipPreferences.setOutputPremultiplication(eImagePreMultiplied);
}

mDeclarePluginFactoryVersioned(ColorWheelPluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
ColorWheelPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    if (majorVersion < kPluginVersionMajor) {
        // version 1: a one-pixel border
        desc.setPluginDescription(kPluginDescriptionStart kPluginDescriptionBorder1 kPluginDescriptionEnd);
        desc.setIsObsolete(true);
    } else {
        desc.setPluginDescription(kPluginDescriptionStart kPluginDescriptionBorder2 kPluginDescriptionEnd kPluginDescriptionFrameRange2);
    }
    desc.setPluginGrouping(kPluginGrouping);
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

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderTwiceAlways(false);
    desc.setRenderThreadSafety(kRenderThreadSafety);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentRGBA);
#endif

    generatorDescribe(desc, eGeneratorOverlayDrawSuite); // V2 (DrawSuite) and V1 (OpenGL)
}

template<unsigned int majorVersion>
void
ColorWheelPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                           ContextEnum context)
{
    // there has to be an input clip, even for generators
    ClipDescriptor* srcClip = desc.defineClip( kOfxImageEffectSimpleSourceClipName );

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setOptional(true);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the ColorWheel parameter order: format, channels, the wheel controls, then the area (#382)
    generatorDescribeFormat(page, desc, eGeneratorExtentDefault);
    generatorDescribeOutputComponents(page, desc, *dstClip, ePixelComponentRGBA);

    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamCenterSaturation);
        param->setLabel(kParamCenterSaturationLabel);
        param->setHint(kParamCenterSaturationHint);
        param->setDefault(kParamCenterSaturationDefault);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamEdgeSaturation);
        param->setLabel(kParamEdgeSaturationLabel);
        param->setHint(kParamEdgeSaturationHint);
        param->setDefault(kParamEdgeSaturationDefault);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamCenterValue);
        param->setLabel(kParamCenterValueLabel);
        param->setHint(kParamCenterValueHint);
        param->setDefault(kParamCenterValueDefault);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamEdgeValue);
        param->setLabel(kParamEdgeValueLabel);
        param->setHint(kParamEdgeValueHint);
        param->setDefault(kParamEdgeValueDefault);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamGamma);
        param->setLabel(kParamGammaLabel);
        param->setHint(kParamGammaHint);
        param->setDefault(kParamGammaDefault);
        param->setRange(0., 1.);
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamRotate);
        param->setLabel(kParamRotateLabel);
        param->setHint(kParamRotateHint);
        param->setDefault(kParamRotateDefault);
        param->setDisplayRange(-180., 180.);
        if (page) {
            page->addChild(*param);
        }
    }

    generatorDescribeArea(page, desc);
    generatorDescribeFrameRange(page, desc, context, ofxsGeneratorFrameRangeFromMajor(majorVersion, kVersionFrameRangeFromSource));
    generatorDescribeEnd(page, desc);
} // ColorWheelPluginFactory<majorVersion>::describeInContext

template<unsigned int majorVersion>
ImageEffect*
ColorWheelPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                      ContextEnum /*context*/)
{
    return new ColorWheelPlugin(handle, majorVersion);
}

static ColorWheelPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
// version 1: a one-pixel border
static ColorWheelPluginFactory<1> p1(kPluginIdentifier, 0);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
