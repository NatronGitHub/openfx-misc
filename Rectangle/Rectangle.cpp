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
 * OFX Rectangle plugin.
 */

// NOTE: This plugin is very similar to Radial. Any changes made here should probably be made in Radial.

#include <cmath>
#include <climits>
#include <cfloat> // DBL_MAX
#include <algorithm>

//#define DEBUG_HOSTDESCRIPTION
#ifdef DEBUG_HOSTDESCRIPTION
#include <iostream> // for host description printing code
#include "ofxOpenGLRender.h"
#endif

#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsRectangleInteract.h"
#include "ofxsMacros.h"
#include "ofxsGenerator.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif
#include "ofxsThreadSuite.h"
#include "ShapeDraw.h"

#ifdef __APPLE__
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION // Yes, we are still doing OpenGL 2.1
#endif
#include <OpenGL/gl.h>
#else
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <GL/gl.h>
#endif
#define POINT_TOLERANCE 6
#define POINT_SIZE 5

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "RectangleOFX"
#define kPluginGrouping "Draw"
#define kPluginDescription \
    "Draw a rectangle.\n" \
    "The rectangle is composited with the source image using the 'over' operator.\n" \
    "\n" \
    "If no source is connected, this effect behaves like a generator. Its region of definition is:\n" \
    "- The selected format if the Extent parameter is a format.\n" \
    "- The project output format if Color0 is not black and transparent.\n" \
    "- The selected extent (or the bounding box of the rotated rectangle, if Angle is not zero) plus a one-pixel border if Color0 is black and transparent.\n" \
    "\n" \
    "In the general context, when From Source is checked (it is checked by default, unchecked in version 2), Frame Range takes the frame range of Source, or 1-1 without a connected Source; when it is unchecked, Frame Range sets the frame range."

#define kPluginIdentifier "net.sf.openfx.Rectangle"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: antialiased render & remove blackOutside parameter (the outside color is always color0)
// version 2.2: add angle parameter
//              (no version change) removed the XY render branch: Output never declares XY, so a
//              conforming host never gives it; other components give kOfxStatErrFormat (issue #226).
//              Output is unchanged.
//              With Process A and an opaque Source, Source is mapped to RGBA like the output, so that an
//              RGB Source is not read as RGBA (out of bounds) (#254).
// version 2.2: not a pass-through when Process A is checked and Source is Opaque,
//              since the Output is then UnPremultiplied (issue #328);
//              add the Premultiply, Replace and Invert parameters (default off: the output is unchanged) (#288);
//              add the Falloff parameter, the curve of the Softness (default Quadratic: the output is unchanged) (#288)
// version 3.0: the Softness spans one more pixel, from the pixel center (it antialiases the edge), and
//              Falloff is Smooth by default (it was Quadratic): the soft edge matches the tests/nuke reference (#288).
//              With a Softness, rounded corners (Corner Radius) use the same curve and pixel-center distance, to the
//              corner ellipse, continuous with the straight edges (whose Softness does not change with the radius);
//              the weights of the four edges multiply (a Softness larger than half the rectangle overlaps its
//              ramps, as in the reference); without one, the shape is drawn as in version 2. With a connected Source, Expand RoD gives the union of
//              the Source RoD and the rectangle, without the transparent 1-pixel border around the rectangle (#533).
//              In the general context, From Source is checked by default: Frame Range follows a connected Source's
//              frame range, 1-1 without it (openfx-supportext#425); version 2 has it unchecked by default.
//              Version 2 is kept, obsolete, with its output.
// versions 2.2 and 3.0: an infinite Source under an opaque shape gives the shape color, not NaN (inf * 0)
// version 3.0 (not released yet, fixed in place, #557): the weight of the mask (after Invert Mask) times Mix is
//              clamped to [0, 1], as in every masked plug-in: a mask outside [0, 1] no longer extrapolates the
//              shape over the input. Version 2 renders as before.
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 2 // the last minor version of version 2, kept (obsolete)

// version 3: the Softness at the pixel center, and Falloff Smooth by default
static constexpr unsigned kVersionPixelCenterSoftness = 3;
// version 3: with a connected Source, Expand RoD adds no transparent 1-pixel border to the rectangle (#533)
static constexpr unsigned kVersionNoBorderOverSource = 3;
// version 3: the weight of the mask times Mix is clamped to [0, 1] (MaskClampEnum::eMaskClampWeight, #557)
static constexpr unsigned kVersionMaskClamp = 3;
// version 3: From Source checked by default, the frame range of a connected Source, else 1-1 (ofxsGenerator.h)
static constexpr unsigned kVersionFrameRangeFromSource = 3;

#define kSupportsByte true
#define kSupportsUShort true
#define kSupportsHalf false
#define kSupportsFloat true

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

// kParamProcessR, G, B and A are in ShapeDraw.h

#define kParamAngle kParamRectangleInteractAngle
#define kParamAngleLabel kParamRectangleInteractAngleLabel
#define kParamAngleHint "Rotation angle of the rectangle around its center, in degrees (counter-clockwise)."

#define kParamCornerRadius "cornerRadius"
#define kParamCornerRadiusLabel "Corner Radius"
#define kParamCornerRadiusHint "If non-zero, this is the radius of the round corners."

#define kParamSoftness "softness"
#define kParamSoftnessLabel "Softness"
#define kParamSoftnessHint "Softness of the rectangle edges. Draws an anti-aliased rectangle if zero"

#define kParamColor0 "color0"
#define kParamColor0Label "Color 0"

#define kParamColor1 "color1"
#define kParamColor1Label "Color 1"

#define kParamExpandRoD "expandRoD"
#define kParamExpandRoDLabel "Expand RoD"
#define kParamExpandRoDHint "Expand the source region of definition by the shape RoD (if Source is connected and color0=(0,0,0,0))."

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

using ShapeDraw::RGBAValues;

class RectangleProcessorBase
    : public ShapeDraw::ProcessorBase
{
protected:
    OfxPointD _btmLeft, _size;
    double _angle;
    OfxPointD _cornerRadius;
    double _softness;

public:
    RectangleProcessorBase(ImageEffect &instance)
        : ShapeDraw::ProcessorBase(instance)
        , _angle(0.)
        , _softness(0.)
    {
        _btmLeft.x = _btmLeft.y = _size.x = _size.y = 0.;
        _cornerRadius.x = _cornerRadius.y = 0.;
    }

    void setShape(const OfxPointD& btmLeft,
                  const OfxPointD& size,
                  double angle,
                  const OfxPointD& cornerRadius,
                  double softness)
    {
        _btmLeft = btmLeft;
        _size = size;
        _angle = angle;
        _cornerRadius = cornerRadius;
        _softness = (std::max)(0., softness);
    }
};


template <class PIX, int nComponents, int maxValue>
class RectangleProcessor
    : public RectangleProcessorBase
{
public:
    RectangleProcessor(ImageEffect &instance)
        : RectangleProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
#     ifndef __COVERITY__ // too many coverity[dead_error_line] errors
        const ShapeDraw::ProcessChannels& channels = processChannels();
        const bool r = channels.r && (nComponents != 1);
        const bool g = channels.g && (nComponents >= 2);
        const bool b = channels.b && (nComponents >= 3);
        const bool a = channels.a && (nComponents == 1 || nComponents == 4);
        if (r) {
            if (g) {
                if (b) {
                    if (a) {
                        return process<true, true, true, true >(procWindow, rs); // RGBA
                    } else {
                        return process<true, true, true, false>(procWindow, rs); // RGBa
                    }
                } else {
                    if (a) {
                        return process<true, true, false, true >(procWindow, rs); // RGbA
                    } else {
                        return process<true, true, false, false>(procWindow, rs); // RGba
                    }
                }
            } else {
                if (b) {
                    if (a) {
                        return process<true, false, true, true >(procWindow, rs); // RgBA
                    } else {
                        return process<true, false, true, false>(procWindow, rs); // RgBa
                    }
                } else {
                    if (a) {
                        return process<true, false, false, true >(procWindow, rs); // RgbA
                    } else {
                        return process<true, false, false, false>(procWindow, rs); // Rgba
                    }
                }
            }
        } else {
            if (g) {
                if (b) {
                    if (a) {
                        return process<false, true, true, true >(procWindow, rs); // rGBA
                    } else {
                        return process<false, true, true, false>(procWindow, rs); // rGBa
                    }
                } else {
                    if (a) {
                        return process<false, true, false, true >(procWindow, rs); // rGbA
                    } else {
                        return process<false, true, false, false>(procWindow, rs); // rGba
                    }
                }
            } else {
                if (b) {
                    if (a) {
                        return process<false, false, true, true >(procWindow, rs); // rgBA
                    } else {
                        return process<false, false, true, false>(procWindow, rs); // rgBa
                    }
                } else {
                    if (a) {
                        return process<false, false, false, true >(procWindow, rs); // rgbA
                    } else {
                        return process<false, false, false, false>(procWindow, rs); // rgba
                    }
                }
            }
        }
#     endif // ifndef __COVERITY__
    } // multiThreadProcessImages

private:

    template<bool processR, bool processG, bool processB, bool processA>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        assert( (!processR && !processG && !processB) || (nComponents == 3 || nComponents == 4) );
        assert( !processA || (nComponents == 1 || nComponents == 4) );

        if (_angle != 0.) {
            return processRotated<processR, processG, processB, processA>(procWindow, rs);
        }

        float tmpPix[5] = {0.f, 0.f, 0.f, 0.f, 0.f}; // RGBA and the shape weight
        double par = _dstImg->getPixelAspectRatio();
        if (par <= 0.) {
            par = 1.;
        }
        OfxPointD btmLeft_canonical = { _btmLeft.x, _btmLeft.y };
        OfxPointD topRight_canonical = { _btmLeft.x + _size.x, _btmLeft.y + _size.y };
        OfxPointD btmLeft; // btmLeft position in pixel
        Coords::toPixelSub(btmLeft_canonical, rs, par, &btmLeft);
        OfxPointD topRight; // topRight position in pixel
        Coords::toPixelSub(topRight_canonical, rs, par, &topRight);
        OfxPointD softness; // softness value in pixel
        softness.x = _softness * rs.x / par;
        softness.y = _softness * rs.y;
        OfxPointD r; // cornerRadius value in pixel
        r.x = _cornerRadius.x * rs.x / par;
        r.y = _cornerRadius.y * rs.y;

        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                double dx = (std::min)(x - btmLeft.x, topRight.x - x);
                double dy = (std::min)(y - btmLeft.y, topRight.y - y);

                if ( pixelCenterSoftness() && (_softness > 0.) ) {
                    // version 3: the Softness from the pixel center (dx and dy are taken there), over the
                    // Softness plus one pixel, so that it also antialiases the edge. As in the reference
                    // host, the weights of the four edges multiply: where the Softness is larger than half
                    // the rectangle, the ramps of opposite edges overlap (elsewhere the far edge gives 1)
                    float w = ShapeDraw::softWeight(falloffCurve(), x - btmLeft.x, softness.x, 0.5) *
                              ShapeDraw::softWeight(falloffCurve(), topRight.x - x, softness.x, 0.5) *
                              ShapeDraw::softWeight(falloffCurve(), y - btmLeft.y, softness.y, 0.5) *
                              ShapeDraw::softWeight(falloffCurve(), topRight.y - y, softness.y, 0.5);
                    if ( (r.x > 0) && (r.y > 0) && (dx < r.x) && (dy < r.y) ) {
                        // in a rounded corner: also the weight of the distance to the corner ellipse
                        w = (std::min)( w, cornerSoftWeight( (r.x - dx) / r.x, (r.y - dy) / r.y, r, softness, OfxPointD{0.5, 0.5} ) );
                    }
                    setSoftPixel(w, tmpPix);
                    writePixel<PIX, nComponents, maxValue, processR, processG, processB, processA>(tmpPix, srcPix, x, y, dstPix);
                    continue;
                }

                if ( (dx <= -0.5) || (dy <= -0.5) ) {
                    // outside of the rectangle
                    tmpPix[0] = (float)_color0.r;
                    tmpPix[1] = (float)_color0.g;
                    tmpPix[2] = (float)_color0.b;
                    tmpPix[3] = (float)_color0.a;
                    tmpPix[4] = 0.f; // the shape weight
                } else {
                    float a = 1.; // mix factor with the outside
                    // test if the center of the pixel is within one of the rounded corners
                    if ( (r.x > 0) && (r.y > 0) &&
                         ( ( x < (btmLeft.x + r.x) ) || ( x > (topRight.x - r.x) ) ) &&
                         ( ( y < (btmLeft.y + r.y) ) || ( y > (topRight.y - r.y) ) ) ) {
                        // CORNERS

                        // compute the corresponding ellipse center (in pixel coordinates
                        OfxPointD c; // center position in pixel
                        c.x = x < (btmLeft.x + r.x) ? (btmLeft.x + r.x) : (topRight.x - r.x);
                        c.y = y < (btmLeft.y + r.y) ? (btmLeft.y + r.y) : (topRight.y - r.y);

                        // The following is the ellipse drawing code from the Radial plugin

                        // approximate subpixel rendering of the disc:
                        // - test the pixel corner closer to the center. if it is outside, the pixel is fully outside
                        // - test the pixel corner farther to the center. if it is inside, the pixel is fully outside
                        // - else the pixel is mixed, and its value is (color0*abs(sqrt(dsq_farther)-1)+color1_smoothed*abs(sqrt(dsq_closer)-1))/(sqrt(dsq_farther)+sqrt(dsq_closer))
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


                        if ( (dx_closer >= 1) || (dy_closer >= 1) ) {
                            // outside
                            tmpPix[0] = (float)_color0.r;
                            tmpPix[1] = (float)_color0.g;
                            tmpPix[2] = (float)_color0.b;
                            tmpPix[3] = (float)_color0.a;
                            tmpPix[4] = 0.f; // the shape weight
                        } else {
                            // maybe inside

                            //double dsq = dxe * dxe + dye * dye;
                            double dsq_closer = dx_closer * dx_closer + dy_closer * dy_closer;
                            double dsq_farther = dx_farther * dx_farther + dy_farther * dy_farther;
                            assert(dsq_closer <= dsq_farther);
                            if (dsq_closer > dsq_farther) {
                                // protect against bug
                                std::swap(dsq_closer, dsq_farther);
                            }
                            if (dsq_closer >= 1) {
                                // fully outside
                                tmpPix[0] = (float)_color0.r;
                                tmpPix[1] = (float)_color0.g;
                                tmpPix[2] = (float)_color0.b;
                                tmpPix[3] = (float)_color0.a;
                                tmpPix[4] = 0.f; // the shape weight
                            } else {
                                // always consider the value closest top the center to avoid discontinuities/artifacts
                                if (_softness <= 0) {
                                    // solid color
                                    tmpPix[0] = (float)_color1.r;
                                    tmpPix[1] = (float)_color1.g;
                                    tmpPix[2] = (float)_color1.b;
                                    tmpPix[3] = (float)_color1.a;
                                    tmpPix[4] = 1.f;
                                } else {
                                    // compute the non-round rect coeff (tx*ty) first.
                                    float tx, ty;
                                    if (dx >= softness.x) {
                                        tx = 1.f;
                                    } else {
                                        tx = (float)ofxsFalloff(falloffCurve(), dx / softness.x);
                                    }
                                    if (dy >= softness.y) {
                                        ty = 1.f;
                                    } else {
                                        ty = (float)ofxsFalloff(falloffCurve(), dy / softness.y);
                                    }

                                    // then the corner coeff.
                                    double dellipse; // distance to the ellipse along the radius
                                    // compute the point on the ellipse that goes through the ellipse center and the considered point.
                                    if (dsq_closer <= 0) {
                                        // r is in pixels, but dellipse is compared with _softness,
                                        // which is canonical: use the canonical corner radius, as
                                        // in the other branch and in processRotated(), so that the
                                        // result does not depend on the render scale.
                                        dellipse = (std::min)(_cornerRadius.x, _cornerRadius.y);
                                    } else {
                                        double radius = std::sqrt(dsq_closer);
                                        // distance must be computed at full scale in canonical coords
                                        double vx = (p_closer.x - c.x) * (1 / radius - 1) * par / rs.x;
                                        double vy = (p_closer.y - c.y) * (1 / radius - 1) / rs.y;
                                        dellipse = std::sqrt(vx * vx + vy * vy);
                                    }
                                    assert(dellipse >= 0.);
                                    float t = dellipse / _softness;
                                    if (t < 1) {
                                        t = (float)ofxsFalloff(falloffCurve(), t);
                                    }

                                    // take the min of the rectangle softness and the corner softness
                                    t = (std::min)(t, tx * ty);

                                    if (t >= 1) {
                                        tmpPix[0] = (float)_color1.r;
                                        tmpPix[1] = (float)_color1.g;
                                        tmpPix[2] = (float)_color1.b;
                                        tmpPix[3] = (float)_color1.a;
                                        tmpPix[4] = 1.f;
                                    } else {
                                        //if (_plinear) {
                                        //    // it seems to be the way Nuke does it... I could understand t*t, but why t*t*t?
                                        //    t = t * t * t;
                                        //}
                                        tmpPix[0] = (float)_color0.r * (1.f - t) + (float)_color1.r * t;
                                        tmpPix[1] = (float)_color0.g * (1.f - t) + (float)_color1.g * t;
                                        tmpPix[2] = (float)_color0.b * (1.f - t) + (float)_color1.b * t;
                                        tmpPix[3] = (float)_color0.a * (1.f - t) + (float)_color1.a * t;
                                        tmpPix[4] = t;
                                    }
                                }

                                if (dsq_farther <= 1) {
                                    // fully inside
                                    a = 1.;
                                } else {
                                    // mixed pixel, partly inside / partly outside, center of pixel is outside
                                    assert(dsq_closer < 1 && dsq_farther > 1);
                                    // now mix with the outside pix;
                                    a = ( 1 - std::sqrt( (std::max)(dsq_closer, 0.) ) ) / ( std::sqrt( (std::max)(dsq_farther, 0.) ) - std::sqrt( (std::max)(dsq_closer, 0.) ) );
                                }
                            } // if (!fully_outside
                        } // if (outside vs. maybe inside)
                    } else {
                        // RECTANGLE

                        // within the rectangle area minus the corners

                        // inside or mixed
                        // is it a mixed pixel?
                        if (dx < 0.5) {
                            a *= dx + 0.5;
                            dx = 0.5;
                        }
                        if (dy < 0.5) {
                            a *= dy + 0.5;
                            dy = 0.5;
                        }
                        if ( (_softness == 0) || ( (dx >= softness.x) && (dy >= softness.y) ) ) {
                            // inside of the rectangle
                            tmpPix[0] = (float)_color1.r;
                            tmpPix[1] = (float)_color1.g;
                            tmpPix[2] = (float)_color1.b;
                            tmpPix[3] = (float)_color1.a;
                            tmpPix[4] = 1.f;
                        } else {
                            float tx, ty;
                            if (dx >= softness.x) {
                                tx = 1.f;
                            } else {
                                tx = (float)ofxsFalloff(falloffCurve(), dx / softness.x);
                            }
                            if (dy >= softness.y) {
                                ty = 1.f;
                            } else {
                                ty = (float)ofxsFalloff(falloffCurve(), dy / softness.y);
                            }
                            float t = tx * ty;
                            if (t >= 1) {
                                tmpPix[0] = (float)_color1.r;
                                tmpPix[1] = (float)_color1.g;
                                tmpPix[2] = (float)_color1.b;
                                tmpPix[3] = (float)_color1.a;
                                tmpPix[4] = 1.f;
                            } else {
                                //if (_plinear) {
                                //    // it seems to be the way Nuke does it... I could understand t*t, but why t*t*t?
                                //    t = t*t*t;
                                //}
                                tmpPix[0] = (float)_color0.r * (1.f - t) + (float)_color1.r * t;
                                tmpPix[1] = (float)_color0.g * (1.f - t) + (float)_color1.g * t;
                                tmpPix[2] = (float)_color0.b * (1.f - t) + (float)_color1.b * t;
                                tmpPix[3] = (float)_color0.a * (1.f - t) + (float)_color1.a * t;
                                tmpPix[4] = t;
                            }
                        }
                    }
                    assert(a >= 0. && a <= 1.);
                    if (a != 1.) {
                        // mixed pixel (inside/outside)
                        assert(0 <= a && a <= 1.);
                        tmpPix[0] = (float)_color0.r * (1.f - a) + tmpPix[0] * a;
                        tmpPix[1] = (float)_color0.g * (1.f - a) + tmpPix[1] * a;
                        tmpPix[2] = (float)_color0.b * (1.f - a) + tmpPix[2] * a;
                        tmpPix[3] = (float)_color0.a * (1.f - a) + tmpPix[3] * a;
                        tmpPix[4] *= a;
                    }
                }
                writePixel<PIX, nComponents, maxValue, processR, processG, processB, processA>(tmpPix, srcPix, x, y, dstPix);
            }
        }
    } // process

    // Version 3, in a rounded corner: the weight of the distance from the pixel center to the corner ellipse (u and v:
    // the pixel center relative to the ellipse center, normalized by its radii r), over the Softness s plus one pixel
    // (e: half a pixel), as on the straight edges. r, s and e are in the same units (pixels or canonical). The weight
    // of the pixel is the minimum of this one and that of the straight edges, which is smaller at the edges of the
    // corner square (the distance to the ellipse is then the distance to the edge), so that the weight is continuous
    // there, also when the corner radius goes to 0.
    float cornerSoftWeight(double u,
                           double v,
                           const OfxPointD& r,
                           const OfxPointD& s,
                           const OfxPointD& e) const
    {
        const double d = std::sqrt(u * u + v * v);
        const double au = std::abs(u) * r.x;
        const double av = std::abs(v) * r.y;
        if (d <= 0.) {
            return ShapeDraw::softWeight( falloffCurve(), (std::min)(r.x, r.y), s.y, e.y );
        }
        // distance to the ellipse along its radius through the pixel center (positive inside), and the Softness
        // and half pixel along that direction (those of x at the side edge, of y at the bottom or top edge)
        const double dist = std::sqrt(au * au + av * av) * (1. - d) / d;
        const double sd = (au * s.x + av * s.y) / (au + av);
        const double ed = (au * e.x + av * e.y) / (au + av);

        return ShapeDraw::softWeight(falloffCurve(), dist, sd, ed);
    }

    // Render a rotated rectangle. The rectangle is rotated by _angle around its center, in canonical coordinates.
    // All distances are computed in canonical coordinates, in the frame of the rectangle.
    // Antialiasing uses the half-extent of the pixel footprint along the rectangle axes
    // (or along the gradient of the normalized distance for the rounded corners).
    template<bool processR, bool processG, bool processB, bool processA>
    void processRotated(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        float tmpPix[5] = {0.f, 0.f, 0.f, 0.f, 0.f}; // RGBA and the shape weight
        double par = _dstImg->getPixelAspectRatio();
        if (par <= 0.) {
            par = 1.;
        }
        // center of the rectangle (canonical)
        const OfxPointD c = { _btmLeft.x + _size.x / 2, _btmLeft.y + _size.y / 2 };
        // half-size of the rectangle (canonical)
        const OfxPointD hs = { _size.x / 2, _size.y / 2 };
        // corner radius (canonical)
        const OfxPointD& r = _cornerRadius;
        // size of a pixel (canonical)
        const OfxPointD pixSize = { par / rs.x, 1. / rs.y };
        const double angleRad = _angle * OFXS_PI / 180.;
        const double cosa = std::cos(angleRad);
        const double sina = std::sin(angleRad);
        // half-extent of the pixel footprint along the rectangle axes
        const OfxPointD e = { 0.5 * (std::abs(cosa) * pixSize.x + std::abs(sina) * pixSize.y),
                              0.5 * (std::abs(sina) * pixSize.x + std::abs(cosa) * pixSize.y) };

        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            // pixel center (canonical), relative to the rectangle center
            const double py = (y + 0.5) * pixSize.y - c.y;

            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                const double px = (x + 0.5) * pixSize.x - c.x;
                // coordinates in the rectangle frame
                const double lx =  cosa * px + sina * py;
                const double ly = -sina * px + cosa * py;
                // distance to the closest edge (positive inside)
                double dx = hs.x - std::abs(lx);
                double dy = hs.y - std::abs(ly);

                if ( pixelCenterSoftness() && (_softness > 0.) ) {
                    // version 3: as in process(), in canonical coordinates (e: half a pixel), with the four edges
                    float w = ShapeDraw::softWeight(falloffCurve(), dx, _softness, e.x) *
                              ShapeDraw::softWeight(falloffCurve(), hs.x + std::abs(lx), _softness, e.x) *
                              ShapeDraw::softWeight(falloffCurve(), dy, _softness, e.y) *
                              ShapeDraw::softWeight(falloffCurve(), hs.y + std::abs(ly), _softness, e.y);
                    if ( (r.x > 0) && (r.y > 0) && (dx < r.x) && (dy < r.y) ) {
                        const OfxPointD s = {_softness, _softness};
                        w = (std::min)( w, cornerSoftWeight( (r.x - dx) / r.x, (r.y - dy) / r.y, r, s, e ) );
                    }
                    setSoftPixel(w, tmpPix);
                    writePixel<PIX, nComponents, maxValue, processR, processG, processB, processA>(tmpPix, srcPix, x, y, dstPix);
                    continue;
                }

                if ( (dx <= -e.x) || (dy <= -e.y) ) {
                    // outside of the rectangle
                    tmpPix[0] = (float)_color0.r;
                    tmpPix[1] = (float)_color0.g;
                    tmpPix[2] = (float)_color0.b;
                    tmpPix[3] = (float)_color0.a;
                    tmpPix[4] = 0.f; // the shape weight
                } else {
                    double a = 1.; // mix factor with the outside
                    // test if the center of the pixel is within one of the rounded corners
                    if ( (r.x > 0) && (r.y > 0) && (dx < r.x) && (dy < r.y) ) {
                        // CORNERS

                        // normalized coordinates with respect to the corner ellipse center (in the rectangle frame)
                        const double u = (r.x - dx) / r.x;
                        const double v = (r.y - dy) / r.y;
                        const double d = std::sqrt(u * u + v * v);
                        double h = 0.;
                        if (d > 0.) {
                            // gradient of d in the rectangle frame
                            const double gu = (lx < 0 ? -u : u) / (d * r.x);
                            const double gv = (ly < 0 ? -v : v) / (d * r.y);
                            // gradient of d in canonical coordinates
                            const double gx = cosa * gu - sina * gv;
                            const double gy = sina * gu + cosa * gv;
                            // half-extent of the pixel along the gradient
                            h = 0.5 * (std::abs(gx) * pixSize.x + std::abs(gy) * pixSize.y);
                        }
                        const double d_closer = (std::max)(d - h, 0.);
                        const double d_farther = d + h;

                        if (d_closer >= 1) {
                            // fully outside
                            tmpPix[0] = (float)_color0.r;
                            tmpPix[1] = (float)_color0.g;
                            tmpPix[2] = (float)_color0.b;
                            tmpPix[3] = (float)_color0.a;
                            tmpPix[4] = 0.f; // the shape weight
                        } else {
                            if (_softness <= 0) {
                                // solid color
                                tmpPix[0] = (float)_color1.r;
                                tmpPix[1] = (float)_color1.g;
                                tmpPix[2] = (float)_color1.b;
                                tmpPix[3] = (float)_color1.a;
                                tmpPix[4] = 1.f;
                            } else {
                                // compute the non-round rect coeff (tx*ty) first.
                                float tx = (dx >= _softness) ? 1.f : (float)ofxsFalloff(falloffCurve(),  (std::max)(dx, 0.) / _softness );
                                float ty = (dy >= _softness) ? 1.f : (float)ofxsFalloff(falloffCurve(),  (std::max)(dy, 0.) / _softness );

                                // then the corner coeff: distance to the ellipse along the radius
                                double dellipse;
                                if (d_closer <= 0) {
                                    dellipse = (std::min)(r.x, r.y);
                                } else {
                                    // length of the radius through the considered point, times (1 - d_closer)
                                    dellipse = std::sqrt(u * u * r.x * r.x + v * v * r.y * r.y) / d * (1. - d_closer);
                                }
                                assert(dellipse >= 0.);
                                float t = (float)(dellipse / _softness);
                                if (t < 1) {
                                    t = (float)ofxsFalloff(falloffCurve(), t);
                                }

                                // take the min of the rectangle softness and the corner softness
                                t = (std::min)(t, tx * ty);

                                if (t >= 1) {
                                    tmpPix[0] = (float)_color1.r;
                                    tmpPix[1] = (float)_color1.g;
                                    tmpPix[2] = (float)_color1.b;
                                    tmpPix[3] = (float)_color1.a;
                                    tmpPix[4] = 1.f;
                                } else {
                                    tmpPix[0] = (float)_color0.r * (1.f - t) + (float)_color1.r * t;
                                    tmpPix[1] = (float)_color0.g * (1.f - t) + (float)_color1.g * t;
                                    tmpPix[2] = (float)_color0.b * (1.f - t) + (float)_color1.b * t;
                                    tmpPix[3] = (float)_color0.a * (1.f - t) + (float)_color1.a * t;
                                    tmpPix[4] = t;
                                }
                            }

                            if (d_farther > 1) {
                                // mixed pixel, partly inside / partly outside
                                a = (1. - d_closer) / (d_farther - d_closer);
                            }
                        }
                    } else {
                        // RECTANGLE

                        // within the rectangle area minus the corners

                        // inside or mixed
                        // is it a mixed pixel?
                        if (dx < e.x) {
                            a *= (dx + e.x) / (2 * e.x);
                            dx = e.x;
                        }
                        if (dy < e.y) {
                            a *= (dy + e.y) / (2 * e.y);
                            dy = e.y;
                        }
                        if ( (_softness == 0) || ( (dx >= _softness) && (dy >= _softness) ) ) {
                            // inside of the rectangle
                            tmpPix[0] = (float)_color1.r;
                            tmpPix[1] = (float)_color1.g;
                            tmpPix[2] = (float)_color1.b;
                            tmpPix[3] = (float)_color1.a;
                            tmpPix[4] = 1.f;
                        } else {
                            float tx = (dx >= _softness) ? 1.f : (float)ofxsFalloff(falloffCurve(), dx / _softness);
                            float ty = (dy >= _softness) ? 1.f : (float)ofxsFalloff(falloffCurve(), dy / _softness);
                            float t = tx * ty;
                            if (t >= 1) {
                                tmpPix[0] = (float)_color1.r;
                                tmpPix[1] = (float)_color1.g;
                                tmpPix[2] = (float)_color1.b;
                                tmpPix[3] = (float)_color1.a;
                                tmpPix[4] = 1.f;
                            } else {
                                tmpPix[0] = (float)_color0.r * (1.f - t) + (float)_color1.r * t;
                                tmpPix[1] = (float)_color0.g * (1.f - t) + (float)_color1.g * t;
                                tmpPix[2] = (float)_color0.b * (1.f - t) + (float)_color1.b * t;
                                tmpPix[3] = (float)_color0.a * (1.f - t) + (float)_color1.a * t;
                                tmpPix[4] = t;
                            }
                        }
                    }
                    assert(a >= 0. && a <= 1.);
                    if (a != 1.) {
                        // mixed pixel (inside/outside)
                        const float af = (float)a;
                        tmpPix[0] = (float)_color0.r * (1.f - af) + tmpPix[0] * af;
                        tmpPix[1] = (float)_color0.g * (1.f - af) + tmpPix[1] * af;
                        tmpPix[2] = (float)_color0.b * (1.f - af) + tmpPix[2] * af;
                        tmpPix[3] = (float)_color0.a * (1.f - af) + tmpPix[3] * af;
                        tmpPix[4] *= af;
                    }
                }
                writePixel<PIX, nComponents, maxValue, processR, processG, processB, processA>(tmpPix, srcPix, x, y, dstPix);
            }
        }
    } // processRotated
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class RectanglePlugin
    : public GeneratorPlugin
{
public:
    /** @brief ctor */
    RectanglePlugin(OfxImageEffectHandle handle,
                    unsigned int majorVersion)
        : GeneratorPlugin(handle, false, kSupportsByte, kSupportsUShort, kSupportsHalf, kSupportsFloat)
        , _majorVersion(majorVersion)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _angle(NULL)
        , _cornerRadius(NULL)
        , _softness(NULL)
        , _expandRoD(NULL)
        , _draw(*this, kParamColor0, kParamColor1)
    {

        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents()) ) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);

        _angle = fetchDoubleParam(kParamAngle);
        _cornerRadius = fetchDouble2DParam(kParamCornerRadius);
        _softness = fetchDoubleParam(kParamSoftness);
        _expandRoD = fetchBooleanParam(kParamExpandRoD);
        assert(_angle && _softness && _expandRoD);

        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        assert(_maskInvert);
    }

private:
    /* override is identity */
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /** @brief true if Process A is checked and the Source is Opaque (the Output is then UnPremultiplied) */
    bool outputIsUnpremultipliedFromOpaque() const;

    /* Override the clip preferences */
    void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(RectangleProcessorBase &, const RenderArguments &args);

    virtual Clip* getSrcClip() const OVERRIDE FINAL
    {
        return _srcClip;
    }

private:
    const unsigned int _majorVersion;

    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_srcClip;
    Clip *_maskClip;
    DoubleParam* _angle;
    Double2DParam* _cornerRadius;
    DoubleParam* _softness;
    BooleanParam* _expandRoD;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    ShapeDraw::Params _draw; // the Draw options and the colors
};

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
RectanglePlugin::setupAndProcess(RectangleProcessorBase &processor,
                                 const RenderArguments &args)
{
    const double time = args.time;

    auto_ptr<Image> dst( _dstClip->fetchImage(time) );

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
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                    _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        bool maskInvert = _maskInvert->getValueAtTime(time);
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), maskInvert, ofxsMaskClampFromMajor(_majorVersion, kVersionMaskClamp) );
    }

    if ( src.get() && dst.get() ) {
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        BitDepthEnum dstBitDepth       = dst->getPixelDepth();
        PixelComponentEnum dstComponents  = dst->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    // set the images
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    OfxPointD btmLeft, size;
    {
        OfxRectD rod;
        bool wasCaught = GeneratorPlugin::getRegionOfDefinition(time, rod);
        if (!wasCaught) {
            //Overlay in default mode, use the project rod
            size = getProjectSize();
            btmLeft = getProjectOffset();
        } else {
            btmLeft.x = rod.x1;
            btmLeft.y = rod.y1;
            size.x = rod.x2 - rod.x1;
            size.y = rod.y2 - rod.y1;
        }
    }
    OfxPointD cornerRadius;
    _cornerRadius->getValueAtTime(time, cornerRadius.x, cornerRadius.y);
    if (cornerRadius.x > size.x / 2) {
        cornerRadius.x = size.x / 2;
    }
    if (cornerRadius.y > size.y / 2) {
        cornerRadius.y = size.y / 2;
    }
    double angle = _angle->getValueAtTime(time);
    double softness = _softness->getValueAtTime(time);

    processor.setShape(btmLeft, size, angle, cornerRadius, softness);
    processor.setDrawValues( _draw.colors(time), _draw.mix(time), _draw.processChannels(time), _draw.options(time) );
    processor.setPixelCenterSoftness(_majorVersion >= kVersionPixelCenterSoftness);
    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // RectanglePlugin::setupAndProcess

// the internal render function
template <int nComponents>
void
RectanglePlugin::renderInternal(const RenderArguments &args,
                                BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        RectangleProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        RectangleProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        RectangleProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
RectanglePlugin::render(const RenderArguments &args)
{
    assert( _dstClip && _dstClip->isConnected() );
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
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

bool
RectanglePlugin::isIdentity(const IsIdentityArguments &args,
                            Clip * &identityClip,
                            double &identityTime
                            , int& view, std::string& plane)
{
    if ( GeneratorPlugin::isIdentity(args, identityClip, identityTime, view, plane) ) {
        return true;
    }

    if (!_srcClip || !_srcClip->isConnected()) {
        return false;
    }
    if ( outputIsUnpremultipliedFromOpaque() ) {
        // the Source is Opaque but the Output is UnPremultiplied (see getClipPreferences()): a
        // pass-through would keep the Source premultiplication (issue #328)
        return false;
    }
    if ( _draw.outputIsPremultipliedByShape(_srcClip, _maskClip) ) {
        // the Output is PreMultiplied (see getClipPreferences()), also where Mix is 0
        return false;
    }
    const double time = args.time;
    if (ofxsMixClamped(_draw.mix(time), MixClampEnum::eMixClamp) == 0.) {
        identityClip = _srcClip;

        return true;
    }

    if ( !_draw.changesSource(time, _srcClip) ) {
        const ShapeDraw::ProcessChannels process = _draw.processChannels(time);
        if (!process.r && !process.g && !process.b && !process.a) {
            identityClip = _srcClip;

            return true;
        }
    }

    const auto [color0, color1] = _draw.colors(time);
    if ( (color0.r == 0.) && (color0.g == 0.) && (color0.b == 0.) && (color0.a == 0.) &&
         (color1.r == 0.) && (color1.g == 0.) && (color1.b == 0.) && (color1.a == 0.) &&
         !_draw.changesSource(time, _srcClip) ) {
        identityClip = _srcClip;

        return true;
    }

    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
} // RectanglePlugin::isIdentity

// true if Process A is checked and the Source is Opaque: the output alpha is changed, and the Output
// is UnPremultiplied. Used by getClipPreferences() and isIdentity().
bool
RectanglePlugin::outputIsUnpremultipliedFromOpaque() const
{
    return _draw.processChannels().a && _srcClip && _srcClip->isConnected() &&
           (_srcClip->getPreMultiplication() == eImageOpaque);
}

/* Override the clip preferences */
void
RectanglePlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    if (_srcClip) {
        // set the premultiplication of _dstClip if alpha is affected and source is Opaque
        // Unfortunately, we cannot check the output components as was done in
        // https://github.com/NatronGitHub/openfx-misc/commit/844a442b5baeef4b1e1a0fd4d5e957707f4465ca
        // since it would call getClipPrefs recursively.
        // We just set the output components.
        if ( outputIsUnpremultipliedFromOpaque() ) {
            clipPreferences.setClipComponents(*_dstClip, ePixelComponentRGBA);
            // the processor reads Source with the output's components (as Radial does)
            clipPreferences.setClipComponents(*_srcClip, ePixelComponentRGBA);
            clipPreferences.setOutputPremultiplication(eImageUnPreMultiplied);
        }
        if ( _draw.outputIsPremultipliedByShape(_srcClip, _maskClip) ) {
            // the output alpha is the shape, and the Source RGB are multiplied by it
            clipPreferences.setOutputPremultiplication(eImagePreMultiplied);
        }
    }

    // if no input is connected, output is continuous
    if ( !_srcClip || !_srcClip->isConnected() ) {
        clipPreferences.setOutputHasContinuousSamples(true);
    }

    GeneratorPlugin::getClipPreferences(clipPreferences);
}

bool
RectanglePlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                       OfxRectD &rod)
{
    const double time = args.time;

    if (ofxsMixClamped(_draw.mix(time), MixClampEnum::eMixClamp) == 0.) {
        if ( _srcClip && _srcClip->isConnected() ) {
            // nothing to draw: return default region of definition
            return false;
        } else {
            // empty RoD
            rod.x1 = rod.y1 = rod.x2 = rod.y2 = 0.;

            return true;
        }
    }
    const auto [color0, color1] = _draw.colors(time);
    GeneratorExtentEnum extent = (GeneratorExtentEnum)_extent->getValue();
    if ( (extent != eGeneratorExtentFormat) &&
         ( (color0.r != 0.) || (color0.g != 0.) || (color0.b != 0.) || (color0.a != 0.) ) ) {
        // something has to be drawn outside of the rectangle

        // return default RoD.
        return false;
        //// Other option: RoD could be union(defaultRoD,inputsRoD)
        //// Natron does this if the RoD is infinite
        //rod.x1 = rod.y1 = kOfxFlagInfiniteMin;
        //rod.x2 = rod.y2 = kOfxFlagInfiniteMax;
    }
    // nothing to draw if both colors are black and transparent (with Extent = Format, Color 0 may not
    // be: then the format is drawn, below)
    if ( (color1.r == 0.) && (color1.g == 0.) && (color1.b == 0.) && (color1.a == 0.) &&
         (color0.r == 0.) && (color0.g == 0.) && (color0.b == 0.) && (color0.a == 0.) ) {
        if ( _srcClip && _srcClip->isConnected() ) {
            // nothing to draw: return default region of definition
            return false;
        } else {
            // empty RoD
            rod.x1 = rod.y1 = rod.x2 = rod.y2 = 0.;

            return true;
        }
    }
    bool expandRoD;
    _expandRoD->getValueAtTime(time, expandRoD);
    if (_srcClip && _srcClip->isConnected() && !expandRoD) {
        return false;
    }

    bool wasCaught = GeneratorPlugin::getRegionOfDefinition(time, rod);
    if ( wasCaught && (extent != eGeneratorExtentFormat) ) {
        double angle = _angle->getValueAtTime(time);
        if (angle != 0.) {
            // bounding box of the rotated rectangle (the softness is inside the rectangle)
            OfxPointD c = { (rod.x1 + rod.x2) / 2, (rod.y1 + rod.y2) / 2 };
            OfxPointD hs = { (rod.x2 - rod.x1) / 2, (rod.y2 - rod.y1) / 2 };
            double a = angle * OFXS_PI / 180.;
            double cosa = std::abs( std::cos(a) );
            double sina = std::abs( std::sin(a) );
            double hx = hs.x * cosa + hs.y * sina;
            double hy = hs.x * sina + hs.y * cosa;
            rod.x1 = c.x - hx;
            rod.x2 = c.x + hx;
            rod.y1 = c.y - hy;
            rod.y2 = c.y + hy;
        }
        // add one pixel in each direction to ensure border is black and transparent
        // (non-black+transparent case was treated above). Version 3, with a connected Source: no border,
        // the union with the Source RoD below is enough (pixels outside the RoD are transparent), and a
        // border where the rectangle reaches or passes the Source edges would add a transparent row or
        // column there, which a filter that extends the image at its edges would spread (#533)
        if ( (_majorVersion < kVersionNoBorderOverSource) || !_srcClip || !_srcClip->isConnected() ) {
            rod.x1 -= 1;
            rod.y1 -= 1;
            rod.x2 += 1;
            rod.y2 += 1;
        }
    }

    if ( _srcClip && _srcClip->isConnected() ) {
        // something has to be drawn outside of the rectangle: return union of input RoD and rectangle
        const OfxRectD& srcRoD = _srcClip->getRegionOfDefinition(time);
        Coords::rectBoundingBox(rod, srcRoD, &rod);
    } else if (!wasCaught) {
        //The generator is in default mode, if the source clip is connected, take its rod, otherwise take
        //the rod of the project
        OfxPointD siz = getProjectSize();
        OfxPointD off = getProjectOffset();
        rod.x1 = off.x;
        rod.x2 = off.x + siz.x;
        rod.y1 = off.y;
        rod.y2 = off.y + siz.y;
    }

    return true;
} // RectanglePlugin::getRegionOfDefinition

mDeclarePluginFactoryVersioned(RectanglePluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
RectanglePluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
#ifdef DEBUG_HOSTDESCRIPTION
    {
        const ImageEffectHostDescription& hostDesc = *getImageEffectHostDescription();
        std::cout << "OFX host description follows" << std::endl;
        std::cout << "OFX API version " << hostDesc.APIVersionMajor << '.' << hostDesc.APIVersionMinor << std::endl;
        std::cout << "hostName=" << hostDesc.hostName << std::endl;
        std::cout << "hostLabel=" << hostDesc.hostLabel << std::endl;
        std::cout << "hostVersion=" << hostDesc.versionMajor << '.' << hostDesc.versionMinor << '.' << hostDesc.versionMicro;
        std::cout << " (" << hostDesc.versionLabel << ')' << std::endl;
        std::cout << "hostIsBackground=" << hostDesc.hostIsBackground << std::endl;
        std::cout << "supportsOverlays=" << hostDesc.supportsOverlays << std::endl;
        std::cout << "supportsMultiResolution=" << hostDesc.supportsMultiResolution << std::endl;
        std::cout << "supportsTiles=" << hostDesc.supportsTiles << std::endl;
        std::cout << "temporalClipAccess=" << hostDesc.temporalClipAccess << std::endl;
        bool first;
        first = true;
        std::cout << "supportedComponents=";
        for (std::vector<PixelComponentEnum>::const_iterator it = hostDesc._supportedComponents.begin(); it != hostDesc._supportedComponents.end(); ++it) {
            if (!first) {
                std::cout << ",";
            }
            first = false;
            std::cout << mapPixelComponentEnumToStr(*it);
        }
        std::cout << std::endl;
        first = true;
        std::cout << "supportedContexts=";
        for (std::vector<ContextEnum>::const_iterator it = hostDesc._supportedContexts.begin(); it != hostDesc._supportedContexts.end(); ++it) {
            if (!first) {
                std::cout << ",";
            }
            first = false;
            std::cout << mapContextEnumToStr(*it);
        }
        std::cout << std::endl;
        first = true;
        std::cout << "supportedPixelDepths=";
        for (std::vector<BitDepthEnum>::const_iterator it = hostDesc._supportedPixelDepths.begin(); it != hostDesc._supportedPixelDepths.end(); ++it) {
            if (!first) {
                std::cout << ",";
            }
            first = false;
            std::cout << mapBitDepthEnumToStr(*it);
        }
        std::cout << std::endl;
        std::cout << "supportsMultipleClipDepths=" << hostDesc.supportsMultipleClipDepths << std::endl;
        std::cout << "supportsMultipleClipPARs=" << hostDesc.supportsMultipleClipPARs << std::endl;
        std::cout << "supportsSetableFrameRate=" << hostDesc.supportsSetableFrameRate << std::endl;
        std::cout << "supportsSetableFielding=" << hostDesc.supportsSetableFielding << std::endl;
        std::cout << "supportsStringAnimation=" << hostDesc.supportsStringAnimation << std::endl;
        std::cout << "supportsCustomInteract=" << hostDesc.supportsCustomInteract << std::endl;
        std::cout << "supportsChoiceAnimation=" << hostDesc.supportsChoiceAnimation << std::endl;
        std::cout << "supportsBooleanAnimation=" << hostDesc.supportsBooleanAnimation << std::endl;
        std::cout << "supportsCustomAnimation=" << hostDesc.supportsCustomAnimation << std::endl;
        std::cout << "supportsParametricAnimation=" << hostDesc.supportsParametricAnimation << std::endl;
#ifdef OFX_EXTENSIONS_NUKE
        std::cout << "canTransform=" << hostDesc.canTransform << std::endl;
#endif
        std::cout << "maxParameters=" << hostDesc.maxParameters << std::endl;
        std::cout << "pageRowCount=" << hostDesc.pageRowCount << std::endl;
        std::cout << "pageColumnCount=" << hostDesc.pageColumnCount << std::endl;
#ifdef OFX_EXTENSIONS_NATRON
        std::cout << "isNatron=" << hostDesc.isNatron << std::endl;
        std::cout << "supportsDynamicChoices=" << hostDesc.supportsDynamicChoices << std::endl;
        std::cout << "supportsCascadingChoices=" << hostDesc.supportsCascadingChoices << std::endl;
        std::cout << "supportsChannelSelector=" << hostDesc.supportsChannelSelector << std::endl;
#endif
        std::cout << "suites=";
        if ( fetchSuite(kOfxImageEffectSuite, 1, true) ) {
            std::cout << kOfxImageEffectSuite << ',';
        }
        if ( fetchSuite(kOfxPropertySuite, 1, true) ) {
            std::cout << kOfxPropertySuite << ',';
        }
        if ( fetchSuite(kOfxParameterSuite, 1, true) ) {
            std::cout << kOfxParameterSuite << ',';
        }
        if ( fetchSuite(kOfxMemorySuite, 1, true) ) {
            std::cout << kOfxMemorySuite << ',';
        }
        if ( fetchSuite(kOfxMultiThreadSuite, 1, true) ) {
            std::cout << kOfxMultiThreadSuite << ',';
        }
        if ( fetchSuite(kOfxMessageSuite, 1, true) ) {
            std::cout << kOfxMessageSuite << ',';
        }
        if ( fetchSuite(kOfxMessageSuite, 2, true) ) {
            std::cout << kOfxMessageSuite << "V2" << ',';
        }
        if ( fetchSuite(kOfxProgressSuite, 1, true) ) {
            std::cout << kOfxProgressSuite << ',';
        }
        if ( fetchSuite(kOfxTimeLineSuite, 1, true) ) {
            std::cout << kOfxTimeLineSuite << ',';
        }
        if ( fetchSuite(kOfxParametricParameterSuite, 1, true) ) {
            std::cout << kOfxParametricParameterSuite << ',';
        }
        if ( fetchSuite(kOfxOpenGLRenderSuite, 1, true) ) {
            std::cout << kOfxOpenGLRenderSuite << ',';
        }
#ifdef OFX_EXTENSIONS_NUKE
        if ( fetchSuite(kNukeOfxCameraSuite, 1, true) ) {
            std::cout << kNukeOfxCameraSuite << ',';
        }
        if ( fetchSuite(kFnOfxImageEffectPlaneSuite, 1, true) ) {
            std::cout << kFnOfxImageEffectPlaneSuite << "V1" << ',';
        }
        if ( fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true) ) {
            std::cout << kFnOfxImageEffectPlaneSuite << "V2" << ',';
        }
#endif
#ifdef OFX_EXTENSIONS_VEGAS
        if ( fetchSuite(kOfxVegasProgressSuite, 1, true) ) {
            std::cout << kOfxVegasProgressSuite << ',';
        }
        if ( fetchSuite(kOfxVegasStereoscopicImageEffectSuite, 1, true) ) {
            std::cout << kOfxVegasStereoscopicImageEffectSuite << ',';
        }
        if ( fetchSuite(kOfxVegasKeyframeSuite, 1, true) ) {
            std::cout << kOfxVegasKeyframeSuite << ',';
        }
#endif
        if ( fetchSuite("OfxOpenCLProgramSuite", 1, true) ) {
            std::cout << "OfxOpenCLProgramSuite" << ',';
        }
        std::cout << std::endl;
        std::cout << "OFX DebugProxy: host description finished" << std::endl;
    }
#endif // ifdef DEBUG_HOSTDESCRIPTION
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);

    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextGenerator);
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
    // in order to support multiresolution, render() must take into account the pixelaspectratio and the renderscale
    // and scale the transform appropriately.
    // All other functions are usually in canonical coordinates.
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderTwiceAlways(false);
    desc.setRenderThreadSafety(kRenderThreadSafety);

    generatorDescribe(desc, true, eGeneratorOverlayDrawSuite); // the overlay is rotated by the Angle parameter; V2 (DrawSuite) and V1 (OpenGL)

#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
} // RectanglePluginFactory::describe

template<unsigned int majorVersion>
ImageEffect*
RectanglePluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                     ContextEnum /*context*/)
{
    return new RectanglePlugin(handle, majorVersion);
}

template<unsigned int majorVersion>
void
RectanglePluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                          ContextEnum context)
{
    // Source clip only in the filter context
    // create the mandated source clip
    // always declare the source clip first, because some hosts may consider
    // it as the default input clip (e.g. Nuke)
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    //srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    //srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    //srcClip->setIsMask(false);
    srcClip->setOptional(true);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    //dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    //dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessR);
        // triggers the clip preferences (see ShapeDraw::Params::outputIsPremultipliedByShape()), and may still
        // animate, as in Natron 2.5.0: the declared state follows the time of the last clip preferences call
        desc.addClipPreferencesSlaveParam(*param);
        param->setLabel(kParamProcessRLabel);
        param->setHint(kParamProcessRHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessG);
        // triggers the clip preferences (see ShapeDraw::Params::outputIsPremultipliedByShape()), and may still
        // animate, as in Natron 2.5.0: the declared state follows the time of the last clip preferences call
        desc.addClipPreferencesSlaveParam(*param);
        param->setLabel(kParamProcessGLabel);
        param->setHint(kParamProcessGHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessB);
        // triggers the clip preferences (see ShapeDraw::Params::outputIsPremultipliedByShape()), and may still
        // animate, as in Natron 2.5.0: the declared state follows the time of the last clip preferences call
        desc.addClipPreferencesSlaveParam(*param);
        param->setLabel(kParamProcessBLabel);
        param->setHint(kParamProcessBHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessA);
        param->setLabel(kParamProcessALabel);
        param->setHint(kParamProcessAHint);
        param->setDefault(true);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    ShapeDraw::describeParams(desc, page);

    generatorDescribeInContext(page, desc, *dstClip, eGeneratorExtentSize, ePixelComponentRGBA, false,  context, /*reformat=*/ true,
                               ofxsGeneratorFrameRangeFromMajor(majorVersion, kVersionFrameRangeFromSource));

    // angle
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamAngle);
        param->setLabel(kParamAngleLabel);
        param->setHint(kParamAngleHint);
        param->setDoubleType(eDoubleTypeAngle);
        param->setDefault(0.);
        param->setDisplayRange(-180., 180.);
        param->setIncrement(0.1);
        if (page) {
            page->addChild(*param);
        }
    }

    // corner radius
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamCornerRadius);
        param->setLabel(kParamCornerRadiusLabel);
        param->setHint(kParamCornerRadiusHint);
        param->setDoubleType(eDoubleTypeXY);
        param->setDefault(0., 0.);
        param->setRange(0., 0., DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 100., 100.);
        param->setDigits(1);
        if (page) {
            page->addChild(*param);
        }
    }

    // softness
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamSoftness);
        param->setLabel(kParamSoftnessLabel);
        param->setHint(kParamSoftnessHint);
        param->setDefault(0.);
        param->setIncrement(0.01);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0., 100.);
        param->setDigits(2);
        if (page) {
            page->addChild(*param);
        }
    }

    // falloff
    ShapeDraw::describeFalloffParam(desc, page, (majorVersion >= kVersionPixelCenterSoftness) ? OfxsCurveEnum::eSmooth : OfxsCurveEnum::eQuadratic);

    // color1
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamColor1);
        desc.addClipPreferencesSlaveParam(*param); // its alpha: see ShapeDraw::Params::outputIsPremultipliedByShape()
        param->setLabel(kParamColor1Label);
        param->setDefault(1., 1., 1., 1. );
        if (page) {
            page->addChild(*param);
        }
    }

    // color0
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamColor0);
        desc.addClipPreferencesSlaveParam(*param); // its alpha, and the RGB of Color 0: see ShapeDraw::Params::outputIsPremultipliedByShape()
        param->setLabel(kParamColor0Label);
        param->setDefault(0, 0, 0, 0);
        if (page) {
            page->addChild(*param);
        }
    }

    // expandRoD
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamExpandRoD);
        param->setLabel(kParamExpandRoDLabel);
        param->setHint(kParamExpandRoDHint);
        param->setDefault(true);
        if (page) {
            page->addChild(*param);
        }
    }
} // RectanglePluginFactory::describeInContext

static RectanglePluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
// 2.2: the Softness from the pixel center without the extra pixel, Quadratic by default
static RectanglePluginFactory<2> p_v2(kPluginIdentifier, kPluginVersionMinorV2);
mRegisterPluginFactoryInstance(p_v2)

OFXS_NAMESPACE_ANONYMOUS_EXIT
