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
 * OFX GodRays plugin.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <iostream>
#include <algorithm>
#include <array>
#include <climits> // INT_MAX
#include <mutex>
#include <vector>

#include "ofxsTransform3x3.h"
#include "ofxsParamHelpers.h"
#include "ofxsFilter.h" // ofxsFoldedBlackOutside
#include "ofxsTransformInteract.h"
#include "ofxsCoords.h"
#include "ofxsRGBAProcessing.h" // ofxsPremultDescribeParamChanged
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "GodRaysOFX"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Average an image over a range of transforms.\n" \
    "This can be used to create crepuscular rays (also called God rays) by setting the scale and center parameters: scale governs the length of rays, and center should be set to the Sun or light position (which may be outside of the image).\n" \
    "Setting toColor to black and gamma to 1 causes an exponential decay which is very similar to the real crepuscular rays.\n" \
    "This can also be used to create directional blur using a fixed number of samples, unlike version 1 of DirBlur (obsolete), which uses an adaptive sampling method.\n" \
    "Translate, rotate, scale and skew are combined into one transform, as in Transform. The intermediate images go from no transform to the full one along a fractional power of it: the rotation and the skew grow linearly, the scale geometrically, and the translation follows them, so a translation with a rotation makes the rays spiral, and a translation with a scale moves the rays' origin. Without rotation, scale and skew, the translation grows linearly.\n" \
    "This plugin concatenates transforms upstream."

#define kPluginDescriptionScaleV1 \
    "\nA negative scale flips the rays through the light: the scale goes linearly from 1 through 0 to the scale, so the rays extend on both sides of the center."
#define kPluginDescriptionScale \
    "\nA negative scale counts as its absolute value. In version 1 (obsolete, kept for old projects), it flips the rays through the light."

#define kPluginIdentifier "net.sf.openfx.GodRays"
// SupportExt#179, in the current minor versions: with the Box
//              filter, the thin band just outside the source image is black (Black Outside) or the
//              edge colour, not about 4x the edge value (garbage).
// SupportExt#273 (fixed by SupportExt#286), also in the current minor versions: with Black Outside
//              off, a partial render (a tile) outside the image repeats the image edge, as the full
//              frame does, instead of being black.
// SupportExt#280 and #285 (fixed by SupportExt#291), in every version, released ones too: the negligible
//              entries of the linear part of the inverse transform are set to 0, so that a rotation by 90,
//              180 or 270 degrees is exactly axis-aligned (its translation kept the rounding of sin and
//              cos until SupportExt#302, below). A sample that fell exactly on a pixel edge (Impulse, Box) or on
//              the source edge (any filter) may take the other pixel, and the bounding box may change by one
//              pixel row or column. With Black Outside off, the edge strip that a tile outside the image reads
//              is 2 pixels wide in x too (the output is unchanged).
// SupportExt#302 (#296), in every version, released ones too: a rotation by a multiple of 90 degrees is
//              exact, translation included (the sine and cosine are exactly 0 and +-1). At an exact tie (a
//              sample on a pixel edge or on the source edge), the output may take the other pixel, e.g. a
//              180-degree rotation at scale 1/4 about the frame centre with Impulse, and the bounding box may
//              lose a row or column of rounding. Every other angle renders as before.
// SupportExt#183, also in the current minor versions: the Mask checkbox works on hosts where the mask
//              always looks connected (DaVinci Resolve).
// #66, also in the current minor versions: on hosts that ignore normalised defaults (OFX 1.1 hosts
//              such as VEGAS, and DaVinci Resolve), the default center is the project centre, not the
//              bottom left corner. In existing projects on those hosts, an untouched center moves to
//              the image centre, which changes the output.
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: R, G, B and A checkboxes (all checked by default) choose
//      the channels to process; the others are the source's
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1
// 2.1 (version 2 is not released yet, so this is fixed in place; version 1 is unchanged): Clamp sets the negative
//      output values to 0 (before the mask and Mix) and keeps the values above 0, the overshoot of the sharp filters
//      above 1 included, as in Transform 2, and the Deringing checkbox (after Clamp, off by default) limits that
//      ringing to the range of the source values that each filtering pass of each of the Steps passes read (NaN
//      kept; ofxsFilterClampFromMajor, #571). At an identity (an identity transform and colors of 1), the source
//      passes through, whatever the filter, with its negative values set to 0. Version 1 keeps the Clamp of Natron
//      2.5.0, to the range of the nearby source values, and has no Deringing.
// 1.1: a Gamma of magnitude below 1e-8 (e.g. 0) interpolates the colors geometrically, the limit of the "gamma"
//      interpolation (it computed pow(x, 1/gamma) of x = 1 up to rounding: the colors were 1, or infinite
//      if x rounded above 1, NaN audit); a transform matrix whose inverse overflows (huge entries, e.g. a concatenated source transform) is reported as not invertible (SupportExt #229);
//      a Scale of 0 interpolates the scale linearly from 1 to 0 (the rays go to the center), like a negative
//      Scale: it was clamped to 1e-4 and interpolated geometrically, 50-1000x slower than other scales (Natron#1005);
//      a Filter value outside the filter list (a corrupt project, a buggy host) fails the render with the error
//      "Unknown filter" (it left the output unwritten, supportext#306);
//      with Max, a pixel where every sample is negative (the filter's undershoot) gets the brightest one, not 0;
//      a Translate parameter (default 0, before Rotate); the intermediate images are the fractional powers of
//      the full transform: the translation follows the rotation and the scale (a translation with a rotation
//      spirals), and grows linearly alone (renders with Translate 0 are unchanged);
//      Gamma and Steps are unbounded: a Steps of 0 or less is an identity, and a Steps above 20 renders as 20 (from
//      21 to 30, it allocated up to 77 GB of transforms, or failed)
// 2.0: Black Outside is on by default (the area outside the source is black, it repeated the edge pixels); the
//      colors go geometrically from From Color towards To Color, each at least 0.001^(1/Gamma), or 0 for a
//      Gamma of 0 or less (godRaysColor; version 1 takes a power mean of From and To Color in the gamma space);
//      the rays are rendered in Steps passes (renderRecursive), which matches the tests/nuke reference renders
//      away from the edges that the rays leave (with Black Outside, each pass is black beyond the box of its
//      transformed copy, the same rule at every edge). A negative Scale counts as its absolute value, as in the
//      tests/nuke reference renders (version 1 interpolates a Scale of 0 or less linearly through 0: the rays
//      flip through the light), and a Scale of magnitude below 1e-5 (0 included) as 1e-5, interpolated
//      geometrically as any other Scale (as in the reference renders), so that the passes render every Scale.
//      A Steps of 0 or less, or an identity transform, renders the source times the mean of the colors of the
//      intermediate images (with Max, the largest; From Color alone without a pass): it is an identity only if
//      the colors are 1 (version 1 passes the source through). Box weights each pixel by how much of the
//      footprint covers it, in every pass (version 1 takes the nearest pixel where a transform does not scale
//      down, as Impulse).
//      Each pass evaluates the filter's kernel at the exact width and tap distance, widened up to 64 pixels (not the
//      1/64-pixel table of SupportExt's Rows, fitted to the tests/nuke reference, with its rounded widths).
//      Everything else listed for 1.1 is in 2.0 too.
//      Version 1 (1.1) is kept, obsolete, for old projects.
// #539, in every version (no bump): on a host that folds the edge handling of transforms (Natron#2518), the Black
//      Outside or Extend Edges of the transforms concatenated from upstream replaces Black Outside (Extend Edges:
//      the edge pixels repeat, as with Black Outside off). Other hosts render as before.
// 1.1 and 2.0: with Black Outside, where a transform scales the image down, the supersampling keeps the samples
//      just outside the source edge, so the edges are antialiased instead of losing their outer half
//      (SupportExt#387).

// GodRays 2: Black Outside on by default
constexpr unsigned int kPluginVersionBlackOutside = 2;
// GodRays 2: Clamp sets the negative values to 0, and Deringing (FilterClampEnum::eFilterClampNegative)
constexpr unsigned int kPluginVersionMajorClamp = 2;

#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false

#define kParamFromColor "fromColor"
#define kParamFromColorLabel "From Color"
#define kParamFromColorHint "The color that multiplies the first image of the rays (the untransformed input); the next images go from this color towards To Color."

#define kParamToColor "toColor"
#define kParamToColorLabel "To Color"
#define kParamToColorHint "The color that the rays go towards: the colors of the intermediate images go from From Color towards To Color, the last image being at the amount (N-1)/N of the way, with N = 2^steps intermediate images, so it never quite reaches To Color."

#define kParamGamma "gamma"
#define kParamGammaLabel "Gamma"
#define kParamGammaHintV1 "Gamma space in which the colors are interpolated. Higher values yield brighter intermediate images."
#define kParamGammaHint "The colors go geometrically from From Color towards To Color, each at least 0.001^(1/Gamma): higher values keep the far end of the rays brighter where To Color is darker. With 0 or less, the floor is 0."


#define kParamSteps "steps"
#define kParamStepsLabel "Steps"
#define kParamStepsHint "The number of intermediate images is 2^steps, i.e. 32 for steps=5."

#define kParamMax "max"
#define kParamMaxLabel "Max"
#define kParamMaxHint "Output the brightest value at each pixel rather than the average."


#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

// GodRays 2: the rays are rendered in Steps passes (renderRecursive)
constexpr unsigned int kPluginVersionRecursive = 2;
#ifdef GODRAYS_NK_COMPAT
// GODRAYS_NK_COMPAT (off by default, no build option sets it): with Black Outside, the tests/nuke reference renders
// of scales and rotations match a model in which each pass's transformed copy covers the transform of the previous
// image's box grown by this many pixels (the copy is black beyond it), the next image's box is the union of the
// two, and the previous image's edge pixels repeat over it: the source's edge pixels leak outside it, and back into
// the frame through the next passes. This build follows that model, which doesn't explain the renders of a
// translation without a rotation or a scale. GodRays.md ("Where the rays leave the image") describes it.
constexpr int kGodRaysCompatCopyMargin = 3;
#endif

// GodRays 2: the smallest magnitude of Scale (a Scale of 0 renders as this one). The geometric interpolation of the
// Scale has no limit at 0 (every intermediate scale s^(k/N) tends to 0), so any floor is a choice: 1e-5 is chosen so
// that Scale 0 looks as in the tests/nuke reference renders (measured there: the first of the 8 intermediate images
// of Steps 3 is at the scale 0.2367, and 1e-5^(1/8) = 0.2371)
constexpr double kGodRaysScaleMin = 1e-5;
// GodRays 1: the most steps (2^20 intermediate transforms)
constexpr int kGodRaysMaxStepsV1 = 20;

// The color of the intermediate image at the amount t of the transform, from 0 (the identity, From Color) to
// t < 1, for one component (this matches the tests/nuke reference renders of a one-pixel dot along a ray): the
// colors go geometrically from From Color towards To Color, which the last transform doesn't reach, in the
// space of each component raised to the power Gamma, where each color is at least 0.001. So Gamma only sets the
// floor of the colors, 0.001^(1/Gamma) (1e-3 for Gamma 1, 0.0316 for Gamma 2), and 0 for a Gamma of 0 or less (the
// limit as Gamma tends to 0).
inline double
godRaysColor(double fromColor,
             double toColor,
             double g,
             double t)
{
    // the floor of the colors (0 when it underflows, for a Gamma below about 0.01)
    const double floorColor = (g > 0.) ? std::pow(0.001, 1. / g) : 0.;
    // (written so that a NaN color gives the floor)
    const double col1 = (fromColor > floorColor) ? fromColor : floorColor;
    const double col2 = (toColor > floorColor) ? toColor : floorColor;
    if ( (col1 == col2) || (t == 0.) ) {
        return col1;
    }
    if (col1 <= 0.) {
        return 0.; // col1^(1 - t) with t < 1
    }
    const double col = col1 * std::pow(col2 / col1, t);
    if ( !(col < DBL_MAX) ) {
        // col2 / col1 overflowed (a floor that underflows and a huge To Color)
        return std::pow(col1, 1. - t) * std::pow(col2, t);
    }

    return col;
}

// The color of the transform i of the n transforms of GodRays 1, for one component (GodRays 2 uses godRaysColor): the
// colors go geometrically from From Color towards To Color (each at least 0.001), the transform 0 having To Color's
// end, reinterpreted in the space of the colors raised to the power Gamma (a power mean), as in 2.5.0: exponential
// for Gamma 1, less than exponential for Gamma > 1. The power mean is computed in double precision: for
// |Gamma| >= kGammaMin, its rounding error is at most DBL_EPSILON / kGammaMin, about 2e-8 in relative value.
inline double
godRaysColorV1(double fromColor,
               double toColor,
               double g,
               size_t n,
               int i)
{
    const double kGammaMin = 1e-8;
    double col1 = (std::max)(0.001, fromColor);
    double col2 = (std::max)(0.001, toColor);
    double col = col1 * std::pow(col2 / col1, (n - 1 - i) / (double)n);
    if ( (g == 1.) || (col1 == col2) ) {
        return col;
    }
    if (std::abs(g) < kGammaMin) {
        // the limit for g -> 0 of the power mean below is the geometric mean. pow(..., 1. / g) would give infinity
        // or 0 for a tiny g, since the mean of pow(col1, g) and pow(col2, g) is 1 up to rounding.
        double alpha = (col - col2) / (col1 - col2);

        return std::pow(col1, alpha) * std::pow(col2, 1 - alpha);
    }
    // reinterpret the color decrease in the gamma space
    double alpha = (col - col2) / (col1 - col2);
    double v = std::pow(std::pow(col1, g) * alpha +
                        std::pow(col2, g) * (1 - alpha), 1. / g);
    if ( !(v > 0.) || !(std::isfinite)(v) ) {
        // a power overflowed or underflowed (a large or small color, a large |gamma|): compute the
        // same power mean relative to the larger color (the smaller one for a negative gamma), so
        // that the powers are at most 1. Both colors are at least 0.001, so a correct v is positive
        // and finite, and those values are kept, bit-identical to 2.5.0's. A power mean lies
        // between the two colors.
        double lo = (std::min)(col1, col2);
        double hi = (std::max)(col1, col2);
        double m = (g > 0.) ? hi : lo;
        v = m * std::pow(std::pow(col1 / m, g) * alpha +
                         std::pow(col2 / m, g) * (1 - alpha), 1. / g);
        v = (std::min)(hi, (std::max)(lo, v));
    }

    return v;
}

class GodRaysProcessorBase
    : public Transform3x3ProcessorBase
{
protected:
    bool _max;

public:

    GodRaysProcessorBase(ImageEffect &instance,
                         FilterEnum filter,
                         bool clamp)
        : Transform3x3ProcessorBase(instance, filter, clamp)
        , _max(false)
    {
    }

    // the colors are those of each transform, which the processor computes from From Color, To Color, Gamma and
    // the number of transforms (GodRaysProcessor::setValues())
    virtual void setValues(const Matrix3x3* invtransform, //!< non-generic - must be in PIXEL coords
                           size_t invtransformsize,
                           // all generic parameters below
                           bool blackOutside, //!< generic
                           double motionblur,
                           double mix,
                           double fromColor[4],
                           double toColor[4],
                           double gamma[4],
                           bool max) = 0;

protected:
    void setBaseValues(const Matrix3x3* invtransform, //!< non-generic - must be in PIXEL coords
                       size_t invtransformsize,
                       bool blackOutside,
                       double motionblur,
                       double mix,
                       bool max)
    {
        Transform3x3ProcessorBase::setValues(invtransform, 0, invtransformsize, blackOutside, motionblur, mix);
        _max = max;
    }
};

// The "filter" and "clamp" template parameters allow filter-specific optimization
// by the compiler, using the same generic code for all filters.
template <class PIX, int nComponents, int maxValue, FilterEnum filter, bool clamp>
class GodRaysProcessor
    : public GodRaysProcessorBase
{
public:
    GodRaysProcessor(ImageEffect &instance)
        : GodRaysProcessorBase(instance, filter, clamp)
    {
    }

private:
    virtual void setValues(const Matrix3x3* invtransform, //!< non-generic - must be in PIXEL coords
                           size_t invtransformsize,
                           // all generic parameters below
                           bool blackOutside, //!< generic
                           double motionblur,
                           double mix,
                           double fromColor[4],
                           double toColor[4],
                           double gamma[4],
                           bool max) OVERRIDE FINAL
    {
        setBaseValues(invtransform, invtransformsize, blackOutside, motionblur, mix, max);

        _color.resize(invtransformsize);
        for (int c = 0; c < nComponents; ++c) {
            const int ci = (nComponents == 1) ? 3 : c; // an Alpha image takes the alpha color
            for (int i = invtransformsize - 1; i >= 0; --i) {
                _color[i][c] = godRaysColorV1(fromColor[ci], toColor[ci], gamma[ci], invtransformsize, i);
            }
        }
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        assert(_invtransform);
        if (_motionblur == 0.) { // a single transform (no step)
            return multiThreadProcessImagesNoBlur(procWindow, rs);
        } else { // the 2^Steps transforms
            return multiThreadProcessImagesSteps(procWindow, rs);
        }
    } // multiThreadProcessImages

private:
    // The source at the center of the pixel (x, y) through the inverse transform H (pixels), filtered over its
    // footprint (the Jacobian of H at that point); black where H sends it to infinity or behind the camera
    void sampleSource(const Matrix3x3& H,
                      int x,
                      int y,
                      float tmpPix[nComponents]) const
    {
        // the coordinates of the center of the pixel in canonical coordinates
        // see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#CanonicalCoordinates
        Point3D canonicalCoords;
        canonicalCoords.z = 1;
        canonicalCoords.y = (double)y + 0.5;
        canonicalCoords.x = (double)x + 0.5;
        Point3D transformed = H * canonicalCoords;
        if ( !_srcImg || (transformed.z <= 0.) ) {
            // the back-transformed point is at infinity (==0) or behind the camera (<0)
            for (int c = 0; c < nComponents; ++c) {
                tmpPix[c] = 0;
            }
        } else {
            double fx = transformed.z != 0 ? transformed.x / transformed.z : transformed.x;
            double fy = transformed.z != 0 ? transformed.y / transformed.z : transformed.y;
            if (filter == eFilterImpulse) {
                ofxsFilterInterpolate2D<PIX, nComponents, filter, clamp>(fx, fy, _srcImg, _blackOutside, tmpPix);
            } else {
                double Jxx = (H(0,0) * transformed.z - transformed.x * H(2,0)) / (transformed.z * transformed.z);
                double Jxy = (H(0,1) * transformed.z - transformed.x * H(2,1)) / (transformed.z * transformed.z);
                double Jyx = (H(1,0) * transformed.z - transformed.y * H(2,0)) / (transformed.z * transformed.z);
                double Jyy = (H(1,1) * transformed.z - transformed.y * H(2,1)) / (transformed.z * transformed.z);
                ofxsFilterInterpolate2DSuper<PIX, nComponents, filter, clamp>(fx, fy, Jxx, Jxy, Jyx, Jyy, _srcImg, _blackOutside, tmpPix);
            }
        }
    }

    // The output pixel at (x, y): tmpPix masked and mixed with the source, the unprocessed channels being the source's
    void writePixel(float tmpPix[nComponents],
                    int x,
                    int y,
                    PIX* dstPix) const
    {
        ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _domask, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe);
        if ( !ofxsProcessChannelsAll(_process, nComponents) ) {
            ofxsCopyBackUnprocessedChannels<PIX, nComponents>(_srcImg ? static_cast<const PIX*>( _srcImg->getPixelAddress(x, y) ) : nullptr, dstPix, _process);
        }
    }

    // A single transform: the source through it, without a color
    void multiThreadProcessImagesNoBlur(const OfxRectI &procWindow, const OfxPointD& rs)
    {
        unused(rs);
        float tmpPix[nComponents];
        const Matrix3x3 & H = _invtransform[0];

        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                sampleSource(H, x, y, tmpPix);
                writePixel(tmpPix, x, y, dstPix);
            }
        }
    }

    // The 2^Steps transforms: the mean (with Max, the maximum) of the source through each transform t times its color
    void multiThreadProcessImagesSteps(const OfxRectI &procWindow, const OfxPointD& rs)
    {
        unused(rs);
        float tmpPix[nComponents];
        const int n = (int)_invtransformsize;

        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                float max[nComponents];
                double accPix[nComponents];
                for (int c = 0; c < nComponents; ++c) {
                    max[c] = -FLT_MAX; // the brightest sample, also when every sample is negative (filter overshoot)
                    accPix[c] = 0;
                }
                for (int t = 0; t < n; ++t) {
                    sampleSource(_invtransform[t], x, y, tmpPix);
                    for (int c = 0; c < nComponents; ++c) {
                        tmpPix[c] *= _color[t][c];
                        if (_max) {
                            max[c] = (std::max)(max[c], tmpPix[c]);
                        }
                        accPix[c] += tmpPix[c];
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = _max ? (float)max[c] : (float)(n ? accPix[c] / n : 0);
                }
                writePixel(tmpPix, x, y, dstPix);
            }
        }
    } // multiThreadProcessImagesSteps


private:
    class Pix
    {
public:
        Pix() { std::fill(_data, _data + nComponents, 0.f); }

        float operator [](size_t c) const { return _data[c]; }

        float& operator [](size_t c) { return _data[c]; }

private:
        float _data[nComponents];
    };

    std::vector<Pix > _color;
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
struct GodRaysPlan; // (renderRecursive)
struct GodRaysRenderParams; // (renderRecursive)
struct GodRaysTransform; // (getInverseTransformCanonical)

class GodRaysPlugin
    : public Transform3x3Plugin
{
public:
    /** @brief ctor */
    GodRaysPlugin(OfxImageEffectHandle handle,
                  unsigned int majorVersion)
        : Transform3x3Plugin(handle, true, eTransform3x3ParamsTypeDirBlur)
        , _translate(NULL)
        , _rotate(NULL)
        , _scale(NULL)
        , _scaleUniform(NULL)
        , _skewX(NULL)
        , _skewY(NULL)
        , _skewOrder(NULL)
        , _center(NULL)
        , _interactive(NULL)
        , _fromColor(NULL)
        , _toColor(NULL)
        , _gamma(NULL)
        , _steps(NULL)
        , _max(NULL)
        , _premultChanged(NULL)
        , _majorVersion(majorVersion)
    {
        // NON-GENERIC
        if ( paramExists(kParamTransformTranslateOld) ) {
            _translate = fetchDouble2DParam(kParamTransformTranslateOld);
            assert(_translate);
        }
        _rotate = fetchDoubleParam(kParamTransformRotateOld);
        _scale = fetchDouble2DParam(kParamTransformScaleOld);
        _scaleUniform = fetchBooleanParam(kParamTransformScaleUniformOld);
        _skewX = fetchDoubleParam(kParamTransformSkewXOld);
        _skewY = fetchDoubleParam(kParamTransformSkewYOld);
        _skewOrder = fetchChoiceParam(kParamTransformSkewOrderOld);
        _center = fetchDouble2DParam(kParamTransformCenterOld);
        _centerChanged = fetchBooleanParam(kParamTransformCenterChanged);
        _interactive = fetchBooleanParam(kParamTransformInteractiveOld);
        assert(_rotate && _scale && _scaleUniform && _skewX && _skewY && _skewOrder && _center && _interactive);

        _fromColor = fetchRGBAParam(kParamFromColor);
        _toColor = fetchRGBAParam(kParamToColor);
        _gamma = fetchRGBAParam(kParamGamma);
        _steps = fetchIntParam(kParamSteps);
        assert(_steps);
        _max = fetchBooleanParam(kParamMax);

        assert(_fromColor && _toColor && _gamma && _max);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);
        // On Natron, hide the uniform parameter if it is false and not animated,
        // since uniform scaling is easy through Natron's GUI.
        // The parameter is kept for backward compatibility.
        // Fixes https://github.com/MrKepzie/Natron/issues/1204
        if ( getImageEffectHostDescription()->isNatron &&
             !_scaleUniform->getValue() &&
             ( _scaleUniform->getNumKeys() == 0) ) {
            _scaleUniform->setIsSecretAndDisabled(true);
        }
        // last, since setValue() may call changedParam(), which would set Center Changed: keep its value
        ofxsTransformDenormaliseDefaults(*this, /*oldParams=*/true, _centerChanged);
    }

private:
    virtual bool isIdentity(double time) OVERRIDE FINAL;

    // the mode of Clamp: the Deringing param's presence (version 2, FilterClampEnum)
    FilterClampEnum clampMode() const
    {
        return _deringing ? FilterClampEnum::eFilterClampNegative : FilterClampEnum::eFilterClampSourceRange;
    }
    virtual bool getInverseTransformCanonical(double time, int view, double amount, bool invert, Matrix3x3* invtransform) const OVERRIDE FINAL;
    GodRaysTransform getTransformParams(double time) const;
    OfxPointD getFractionalTranslate(const GodRaysTransform& t, double amount) const;

    void resetCenter(double time);

    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

private:
    /* internal render function */
    template <class PIX, int nComponents, int maxValue>
    void renderInternalForBitDepth(const RenderArguments &args);

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(GodRaysProcessorBase &, const RenderArguments &args);
    bool getBlackOutside(double time, const Image* src) const;
    size_t getTransformsV1(const RenderArguments& args, const Image& src, const Image& dst, int steps,
                           std::vector<Matrix3x3>* invtransform) const;

    // GodRays 2: the passes over the steps
    template <class PIX, int nComponents, int maxValue, FilterEnum filter, bool clamp>
    void renderRecursive(const RenderArguments &args);
    GodRaysRenderParams getRenderParams(double time, const Image* src); // (not const: isIdentity)
    void getPasses(double time, int view, const OfxPointD& renderScale, bool fielded, double par, bool invert, int steps,
                   GodRaysPlan* plan) const;
    int getRecursiveSteps(double time) const;
    bool rendersPasses() const;

    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;

    // NON-GENERIC
    Double2DParam* _translate;
    DoubleParam* _rotate;
    Double2DParam* _scale;
    BooleanParam* _scaleUniform;
    DoubleParam* _skewX;
    DoubleParam* _skewY;
    ChoiceParam* _skewOrder;
    Double2DParam* _center;
    BooleanParam* _centerChanged;
    BooleanParam* _interactive;
    RGBAParam* _fromColor;
    RGBAParam* _toColor;
    RGBAParam* _gamma;
    IntParam* _steps;
    BooleanParam* _max;
    BooleanParam* _premultChanged; // set to true the first time the user connects src
    const unsigned int _majorVersion;
    // J(1) of getInverseTransformCanonical, for the parameters key (the same for each of the intermediate
    // transforms of a render): computed once instead of once per transform
    struct J1Cache
    {
        bool valid = false;
        std::array<double, 8> key;
        std::array<double, 4> J1;
    };
    mutable std::mutex _j1Mutex;
    mutable J1Cache _j1Cache;
};

// overridden is identity
bool
GodRaysPlugin::isIdentity(double time)
{
    // NON-GENERIC
    OfxPointD scale = { 1., 1. };
    OfxPointD translate = { 0., 0. };
    double rotate = 0.;
    double skewX = 0., skewY = 0.;

    if (_scale) {
        _scale->getValueAtTime(time, scale.x, scale.y);
    }
    bool scaleUniform = false;
    if (_scaleUniform) {
        _scaleUniform->getValueAtTime(time, scaleUniform);
    }
    if (scaleUniform) {
        scale.y = scale.x;
    }
    if (_majorVersion >= kPluginVersionRecursive) {
        // version 2: a negative Scale counts as its absolute value
        scale.x = std::abs(scale.x);
        scale.y = std::abs(scale.y);
    }
    if (_translate) {
        _translate->getValueAtTime(time, translate.x, translate.y);
    }
    if (_rotate) {
        _rotate->getValueAtTime(time, rotate);
    }
    if (_skewX) {
        _skewX->getValueAtTime(time, skewX);
    }
    if (_skewY) {
        _skewY->getValueAtTime(time, skewY);
    }

    const bool identityTransform = (scale.x == 1.) && (scale.y == 1.) && (translate.x == 0.) && (translate.y == 0.) &&
                                   (rotate == 0.) && (skewX == 0.) && (skewY == 0.);
    int steps;
    _steps->getValueAtTime(time, steps);
    // (version 1: a Steps of 0 or less is the source, without From Color)
    if ( !identityTransform && (steps > 0) ) {
        return false;
    }
    if (_majorVersion < kPluginVersionRecursive) {
        return true;
    }
    // Version 2: every intermediate image is the source (an identity transform), or the only one is (a Steps of 0 or
    // less), so the output is the source times the mean of their colors (with Max, the largest; From Color alone
    // without a pass): an
    // identity only if the colors are all 1. (The tests/nuke reference renders the source unchanged at a Steps of 0
    // or less, From Color ignored: not copied.)
    double fromColor[4] = {1., 1., 1., 1.};
    double toColor[4] = {1., 1., 1., 1.};
    if (_fromColor) {
        _fromColor->getValueAtTime(time, fromColor[0], fromColor[1], fromColor[2], fromColor[3]);
    }
    if (_toColor) {
        _toColor->getValueAtTime(time, toColor[0], toColor[1], toColor[2], toColor[3]);
    }
    for (int c = 0; c < 4; ++c) {
        if ( (fromColor[c] != 1.) || ( (steps > 0) && (toColor[c] != 1.) ) ) {
            return false;
        }
    }

    return true;
}

// The transform of GodRays at a time (getTransformParams): the full transform M, x -> center + translate + L (x - center),
// with L the linear part made of scale, rotate (degrees) and the skews, in skewOrder. scaleXZero and scaleYZero mark
// a version 1 Scale of exactly 0, which interpolates linearly (godRaysInterpolate).
struct GodRaysTransform
{
    OfxPointD center = {0., 0.};
    OfxPointD translate = {0., 0.};
    OfxPointD scale = {1., 1.};
    bool scaleXZero = false;
    bool scaleYZero = false;
    double rotate = 0.;
    double skewX = 0.;
    double skewY = 0.;
    int skewOrder = 0;
};

// The scale, rotation (radians) and skews of the intermediate image at amount a (amount 1: the full transform):
// scale^a for a positive scale (the geometric interpolation), else 1 + (scale - 1) a (the linear one, also for the
// version 1 Scale of 0 and for a <= 0), and rotate a and the skews times a
inline void
godRaysInterpolate(const GodRaysTransform& t,
                   double a,
                   OfxPointD* sc,
                   double* rads,
                   double* kx,
                   double* ky)
{
    *sc = t.scale;
    if (a != 1.) {
        if (t.scaleXZero) {
            // linear interpolation from 1 to 0
            sc->x = 1. - a;
        } else if (t.scale.x <= 0. || a <= 0.) {
            // linear interpolation
            sc->x = 1. + (t.scale.x - 1.) * a;
        } else {
            // geometric interpolation
            sc->x = std::pow(t.scale.x, a);
        }
        if (t.scaleYZero) {
            // linear interpolation from 1 to 0
            sc->y = 1. - a;
        } else if (t.scale.y <= 0 || a <= 0.) {
            // linear interpolation
            sc->y = 1. + (t.scale.y - 1.) * a;
        } else {
            // geometric interpolation
            sc->y = std::pow(t.scale.y, a);
        }
    }
    *rads = ofxsToRadians(t.rotate * a);
    *kx = t.skewX * a;
    *ky = t.skewY * a;
}

// The number of intervals of Simpson's rule in godRaysLinearPartIntegral: at least 64 over [0, 1], and 64 per turn up
// to 64 turns (at most 4096 intervals: the integrand is smooth over each turn, and more would only cost time at a huge
// Rotate)
inline int
godRaysIntegralIntervals(const GodRaysTransform& t)
{
    const double turns = (std::min)( (std::max)( 1., std::fabs(t.rotate) / 360. ), 64. ); // (NaN gives 1)

    return 2 * (int)std::ceil(32. * turns);
}

// J(a), the integral over s in [0, a] of the interpolated linear part L_s (a 2x2 matrix, row-major), by Simpson's
// rule over n intervals (n even)
inline void
godRaysLinearPartIntegral(const GodRaysTransform& t,
                          double a,
                          int n,
                          double J[4])
{
    J[0] = J[1] = J[2] = J[3] = 0.;
    for (int k = 0; k <= n; ++k) {
        const double w = (k == 0 || k == n) ? 1. : ( (k % 2) ? 4. : 2. );
        OfxPointD sc;
        double rads, kx, ky;
        godRaysInterpolate(t, a * k / n, &sc, &rads, &kx, &ky);
        const Matrix3x3 m = ofxsMatTransformCanonical(0., 0., sc.x, sc.y, kx, ky, (bool)t.skewOrder, rads, 0., 0.);
        const double L[4] = { m(0, 0), m(0, 1), m(1, 0), m(1, 1) };
        for (int e = 0; e < 4; ++e) {
            J[e] += w * L[e];
        }
    }
    for (int e = 0; e < 4; ++e) {
        J[e] *= a / (3. * n);
    }
}

// The transform at time (GodRaysTransform). Version 2: a negative Scale counts as its absolute value, and one below
// kGodRaysScaleMin (0 included) as kGodRaysScaleMin, interpolated geometrically as any other Scale, which the passes
// (renderRecursive) can compose (a NaN stays NaN).
// Version 1: a scale of exactly 0 (the rays go all the way to the center) is interpolated linearly, like
// the negative scales: the intermediate scales are 1 - amount, never 0 in the render (amount < 1),
// and this is the limit of the linear interpolation for a scale tending to 0 from below. The full
// transform (amount = 1, only used for the RoD and RoI) keeps the scale clamped to 1e-4 by
// ofxsTransformGetScale, so that it stays invertible. That clamp used to select the geometric
// interpolation pow(1e-4, amount), with scales down to 1.3e-4, each one supersampled over up to
// 81x81 source pixels at each output pixel (Natron#1005: 50-1000x slower than other scales);
// that interpolation has no usable limit for a scale tending to 0 from above, since every
// intermediate scale except the identity tends to 0.
GodRaysTransform
GodRaysPlugin::getTransformParams(double time) const
{
    // NON-GENERIC
    GodRaysTransform t;
    if (_center) {
        _center->getValueAtTime(time, t.center.x, t.center.y);
    }
    if (_translate) {
        _translate->getValueAtTime(time, t.translate.x, t.translate.y);
    }
    OfxPointD scaleParam = { 1., 1. };
    if (_scale) {
        _scale->getValueAtTime(time, scaleParam.x, scaleParam.y);
    }
    bool scaleUniform = false;
    if (_scaleUniform) {
        _scaleUniform->getValueAtTime(time, scaleUniform);
    }
    ofxsTransformGetScale(scaleParam, scaleUniform, &t.scale);
    const bool v2 = (_majorVersion >= kPluginVersionRecursive);
    if (v2) {
        const double ax = std::abs(scaleParam.x);
        const double ay = std::abs(scaleUniform ? scaleParam.x : scaleParam.y);
        t.scale.x = (ax < kGodRaysScaleMin) ? kGodRaysScaleMin : ax;
        t.scale.y = (ay < kGodRaysScaleMin) ? kGodRaysScaleMin : ay;
    }
    t.scaleXZero = !v2 && (scaleParam.x == 0.);
    t.scaleYZero = !v2 && ( (scaleUniform ? scaleParam.x : scaleParam.y) == 0. );
    if (_rotate) {
        _rotate->getValueAtTime(time, t.rotate);
    }
    if (_skewX) {
        _skewX->getValueAtTime(time, t.skewX);
    }
    if (_skewY) {
        _skewY->getValueAtTime(time, t.skewY);
    }
    if (_skewOrder) {
        _skewOrder->getValueAtTime(time, t.skewOrder);
    }

    return t;
}

// The translation t_a of the intermediate image at amount a (amount != 1). The intermediate images are the powers M^a
// of the full transform M (x -> center + translate + L (x - center), L its linear part), as in the tests/nuke
// reference: where L is interpolated as a one-parameter group (rotate with a uniform scale, a scale alone, a skew
// alone), M^a is x -> center + t_a + L_a (x - center) with t_a = J(a) J(1)^-1 translate and J(a) the integral of L_s
// over s in [0, a] (godRaysLinearPartIntegral). So the translation follows the spiral or the geometric progression of
// the other controls, and is linear without them (L_s = I); Simpson's rule on the interpolated L_s also covers the
// other combinations. J(1) is the same for every pass of a render: it is cached.
OfxPointD
GodRaysPlugin::getFractionalTranslate(const GodRaysTransform& t,
                                      double amount) const
{
    const int n = godRaysIntegralIntervals(t);
    double Ja[4], J1[4];
    godRaysLinearPartIntegral(t, amount, n, Ja);
    {
        const std::array<double, 8> key = { t.scale.x, t.scale.y, (double)t.scaleXZero, (double)t.scaleYZero, t.rotate,
                                            t.skewX, t.skewY, (double)t.skewOrder };
        std::lock_guard<std::mutex> lock(_j1Mutex);
        if ( !_j1Cache.valid || (key != _j1Cache.key) ) {
            godRaysLinearPartIntegral(t, 1., n, _j1Cache.J1.data());
            _j1Cache.key = key;
            _j1Cache.valid = true;
        }
        std::copy(_j1Cache.J1.begin(), _j1Cache.J1.end(), J1);
    }
    OfxPointD translate = t.translate;
    const double det = J1[0] * J1[3] - J1[1] * J1[2];
    // J(1) is singular for whole turns without a scale (then M is a translation of the rotated image: keep it linear)
    if ( std::fabs(det) > 1e-6 * ( std::fabs(J1[0] * J1[3]) + std::fabs(J1[1] * J1[2]) + 1e-300 ) ) {
        // u = J(1)^-1 translate, then t_a = J(a) u
        const double ux = ( J1[3] * translate.x - J1[1] * translate.y) / det;
        const double uy = (-J1[2] * translate.x + J1[0] * translate.y) / det;
        translate.x = Ja[0] * ux + Ja[1] * uy;
        translate.y = Ja[2] * ux + Ja[3] * uy;
    } else {
        translate.x *= amount;
        translate.y *= amount;
    }

    return translate;
}

// The inverse (or, with invert, the direct) transform of the intermediate image at amount: its scale, rotation and
// skews (godRaysInterpolate) and its translation (getFractionalTranslate), about the center
bool
GodRaysPlugin::getInverseTransformCanonical(double time,
                                            int /*view*/,
                                            double amount,
                                            bool invert,
                                            Matrix3x3* invtransform) const
{
    const GodRaysTransform t = getTransformParams(time);
    OfxPointD scale;
    double rot = 0.;
    double skewXa = 0.;
    double skewYa = 0.;
    godRaysInterpolate(t, amount, &scale, &rot, &skewXa, &skewYa);
    OfxPointD translate = t.translate;
    if ( (amount != 1.) && ( (translate.x != 0.) || (translate.y != 0.) ) ) {
        translate = getFractionalTranslate(t, amount);
    }
    const OfxPointD center = t.center;
    if (!invert) {
        *invtransform = ofxsMatInverseTransformCanonical(translate.x, translate.y, scale.x, scale.y, skewXa, skewYa, (bool)t.skewOrder, rot, center.x, center.y);
    } else {
        *invtransform = ofxsMatTransformCanonical(translate.x, translate.y, scale.x, scale.y, skewXa, skewYa, (bool)t.skewOrder, rot, center.x, center.y);
    }

    return true;
} // GodRaysPlugin::getInverseTransformCanonical

void
GodRaysPlugin::resetCenter(double time)
{
    // the center is the light position, not a pivot: it is set alone, without a compensating Translate (unlike
    // TransformPlugin::resetCenter), as in version 1.0, which had no Translate
    if (!_srcClip || !_srcClip->isConnected() || !_center) {
        return;
    }
    OfxRectD rod = _srcClip->getRegionOfDefinition(time);
    if ( (rod.x1 <= kOfxFlagInfiniteMin) || (kOfxFlagInfiniteMax <= rod.x2) ||
         ( rod.y1 <= kOfxFlagInfiniteMin) || ( kOfxFlagInfiniteMax <= rod.y2) ) {
        return;
    }
    if ( Coords::rectIsEmpty(rod) ) {
        // default to project window
        OfxPointD offset = getProjectOffset();
        OfxPointD size = getProjectSize();
        rod.x1 = offset.x;
        rod.x2 = offset.x + size.x;
        rod.y1 = offset.y;
        rod.y2 = offset.y + size.y;
    }
    OfxPointD center = { 0., 0. };
    _center->getValueAtTime(time, center.x, center.y);
    const OfxPointD newCenter = { (rod.x1 + rod.x2) / 2, (rod.y1 + rod.y2) / 2 };
    if ( (newCenter.x != center.x) || (newCenter.y != center.y) ) {
        _center->setValue(newCenter.x, newCenter.y);
    }
} // GodRaysPlugin::resetCenter

void
GodRaysPlugin::changedParam(const InstanceChangedArgs &args,
                            const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    if (paramName == kParamTransformResetCenterOld) {
        resetCenter(args.time);
        // Only set if necessary
        if (_centerChanged->getValue()) {
            _centerChanged->setValue(false);
        }
    } else if ( (paramName == kParamTransformTranslateOld) ||
                ( paramName == kParamTransformRotateOld) ||
                ( paramName == kParamTransformScaleOld) ||
                ( paramName == kParamTransformScaleUniformOld) ||
                ( paramName == kParamTransformSkewXOld) ||
                ( paramName == kParamTransformSkewYOld) ||
                ( paramName == kParamTransformSkewOrderOld) ||
                ( paramName == kParamTransformCenterOld) ) {
        if ( (paramName == kParamTransformCenterOld) &&
             ( (args.reason == eChangeUserEdit) || (args.reason == eChangePluginEdit) ) ) {
            // Only set if necessary
            if (!_centerChanged->getValue()) {
                _centerChanged->setValue(true);
            }
        }
        changedTransform(args);
    } else if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        _premultChanged->setValue(true);
    } else {
        Transform3x3Plugin::changedParam(args, paramName);
    }
}

void
GodRaysPlugin::changedClip(const InstanceChangedArgs &args,
                           const std::string &clipName)
{
    if ( (clipName == kOfxImageEffectSimpleSourceClipName) &&
         _srcClip && _srcClip->isConnected() &&
         !_centerChanged->getValueAtTime(args.time) &&
         ( args.reason == eChangeUserEdit) ) {
        resetCenter(args.time);
    }
}

// Black Outside at time, replaced by the folded edge handling of src (ofxsFoldedBlackOutside()). Extend Edges is
// Black Outside off: the rays are many transforms, and the source stays clamped in source space, as Transform3x3's
// Extend Edges with motion blur.
bool
GodRaysPlugin::getBlackOutside(double time,
                               const Image* src) const
{
    bool blackOutside = true;
    if (_blackOutside) {
        _blackOutside->getValueAtTime(time, blackOutside);
    }

    return ofxsFoldedBlackOutside(src, blackOutside);
}

// Composes the n inverse transforms (pixels) with the inverse of the transform that the host attached to the source
// image, if any (and invertible)
inline void
godRaysComposeWithSource(const Image& src,
                         size_t n,
                         Matrix3x3* invtransform)
{
    if ( src.getTransformIsIdentity() ) {
        return;
    }
    double srcTransform[9]; // transform to apply to the source image, in pixel coordinates, from source to destination
    src.getTransform(srcTransform);
    const Matrix3x3 srcTransformMat(srcTransform[0], srcTransform[1], srcTransform[2],
                                    srcTransform[3], srcTransform[4], srcTransform[5],
                                    srcTransform[6], srcTransform[7], srcTransform[8]);
    Matrix3x3 srcTransformInverse;
    if ( srcTransformMat.inverse(&srcTransformInverse) ) {
        for (size_t i = 0; i < n; ++i) {
            invtransform[i] = srcTransformInverse * invtransform[i];
        }
    }
}

// GodRays 1: the inverse transforms (pixels) of the 2^Steps intermediate images, at the amounts k / 2^Steps, composed
// with the transform attached to the source; returns their number (1 for the identity or a Steps of 0 or less)
size_t
GodRaysPlugin::getTransformsV1(const RenderArguments& args,
                               const Image& src,
                               const Image& dst,
                               int steps,
                               std::vector<Matrix3x3>* invtransform) const
{
    const double time = args.time;
    bool invert = false;
    if (_invert) {
        _invert->getValueAtTime(time, invert);
    }
    const bool fielded = args.fieldToRender == eFieldLower || args.fieldToRender == eFieldUpper;
    // at most 2^kGodRaysMaxStepsV1 transforms (72 MB of matrices; 2^30 would need 77 GB, and each output pixel
    // reads every transform, so more steps would never finish)
    const size_t invtransformsizealloc = (size_t)1 << (std::max)( 0, (std::min)(steps, kGodRaysMaxStepsV1) );
    invtransform->resize(invtransformsizealloc);
    const size_t n = getInverseTransformsBlur(time, args.renderView, args.renderScale, fielded, src.getPixelAspectRatio(),
                                              dst.getPixelAspectRatio(), invert, 0., 1., &invtransform->front(), 0,
                                              invtransformsizealloc);
    godRaysComposeWithSource(src, n, &invtransform->front());

    return n;
}

/* set up and run a processor */
void
GodRaysPlugin::setupAndProcess(GodRaysProcessorBase &processor,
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
                                    _srcClip->fetchImage(args.time) : 0 );
    size_t invtransformsize = 0;
    std::vector<Matrix3x3> invtransform;
    bool blackOutside = true;
    double motionblur = 1.;
    double mix = 1.;
    int steps = 5;

    if ( !src.get() ) {
        // no source image, use a dummy transform
        invtransform.resize(1);
        invtransformsize = 1;
        invtransform[0].setNullTransform();
    } else {
        BitDepthEnum dstBitDepth       = dst->getPixelDepth();
        PixelComponentEnum dstComponents  = dst->getPixelComponents();
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        blackOutside = getBlackOutside(time, src.get());
        if (_mix) {
            _mix->getValueAtTime(time, mix);
        }
        if (_steps) {
            _steps->getValueAtTime(time, steps);
        }
        invtransformsize = getTransformsV1(args, *src, *dst, steps, &invtransform);
        if (invtransformsize == 1) {
            motionblur  = 0.;
        }
    }

    // auto ptr for the mask.
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(args.time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(args.time) : 0);
    if (doMasking) {
        bool maskInvert = false;
        if (_maskInvert) {
            _maskInvert->getValueAtTime(time, maskInvert);
        }

        // say we are masking
        processor.doMasking(true);

        // Set it in the processor
        processor.setMaskImg( mask.get(), maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)) );
    }
    processor.setProcessChannels( _process.atTime(time) );

    // set the images
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );

    double fromColor[4] = {1., 1., 1., 1.};
    double toColor[4] = {1., 1., 1., 1.};
    double gamma[4] = {1., 1., 1., 1.};
    bool max = false;
    if (_fromColor) {
        _fromColor->getValueAtTime(time, fromColor[0], fromColor[1], fromColor[2], fromColor[3]);
    }
    if (_toColor) {
        _toColor->getValueAtTime(time, toColor[0], toColor[1], toColor[2], toColor[3]);
    }
    if (_gamma) {
        _gamma->getValueAtTime(time, gamma[0], gamma[1], gamma[2], gamma[3]);
    }
    if (_max) {
        _max->getValueAtTime(time, max);
    }
    if (invtransformsize > 1) {
        // instruct the processor to use all transforms
        motionblur = -1.;
    }

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    assert(invtransform.size() && invtransformsize);
    processor.setValues(&invtransform.front(),
                        invtransformsize,
                        blackOutside,
                        motionblur,
                        mix,
                        fromColor,
                        toColor,
                        gamma,
                        max);

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // setupAndProcess


// An intermediate image of renderRecursive(): nComponents floats per pixel over the rectangle r (in pixels at
// the render scale), in the scale of PIX (as the filters' output, ofxsMaskMix's input)
template <int nComponents>
struct GodRaysBuffer
{
    OfxRectI r = {0, 0, 0, 0};
    std::vector<float> px;

    void allocate(const OfxRectI& rect)
    {
        r = rect;
        const std::size_t w = (std::size_t)(std::max)(0, r.x2 - r.x1);
        const std::size_t h = (std::size_t)(std::max)(0, r.y2 - r.y1);
        px.assign(w * h * nComponents, 0.f);
    }

    float* at(int x,
              int y)
    {
        return &px[( (std::size_t)(y - r.y1) * (std::size_t)(r.x2 - r.x1) + (std::size_t)(x - r.x1) ) * nComponents];
    }

    const float* at(int x,
                    int y) const
    {
        return &px[( (std::size_t)(y - r.y1) * (std::size_t)(r.x2 - r.x1) + (std::size_t)(x - r.x1) ) * nComponents];
    }
};

inline bool
godRaysRectContains(const OfxRectI& r,
                    int x,
                    int y)
{
    return (r.x1 <= x) && (x < r.x2) && (r.y1 <= y) && (y < r.y2);
}

// The pixel of the rectangle b (not empty) nearest to (x, y): the edge pixels repeat beyond it
inline void
godRaysClampToRect(const OfxRectI& b,
                   int* x,
                   int* y)
{
    *x = (std::max)( b.x1, (std::min)(*x, b.x2 - 1) );
    *y = (std::max)( b.y1, (std::min)(*y, b.y2 - 1) );
}

// The bounding box, rounded out to pixels, of the rectangle r mapped by the matrix H (pixels to pixels), grown
// by mx and my pixels; false if a corner goes to infinity
inline bool
godRaysTransformRect(const Matrix3x3& H,
                     const OfxRectI& r,
                     int mx,
                     int my,
                     OfxRectI* out)
{
    double x1 = DBL_MAX, y1 = DBL_MAX, x2 = -DBL_MAX, y2 = -DBL_MAX;
    const double xs[2] = { (double)r.x1, (double)r.x2 };
    const double ys[2] = { (double)r.y1, (double)r.y2 };
    for (double cy : ys) {
        for (double cx : xs) {
            const double z = H(2,0) * cx + H(2,1) * cy + H(2,2);
            if ( !(z > 0.) ) {
                return false;
            }
            const double px = (H(0,0) * cx + H(0,1) * cy + H(0,2)) / z;
            const double py = (H(1,0) * cx + H(1,1) * cy + H(1,2)) / z;
            x1 = (std::min)(x1, px);
            y1 = (std::min)(y1, py);
            x2 = (std::max)(x2, px);
            y2 = (std::max)(y2, py);
        }
    }
    // far beyond any image: not representable in pixels
    const double lim = (double)(INT_MAX / 2);
    if ( !(std::abs(x1) < lim) || !(std::abs(y1) < lim) || !(std::abs(x2) < lim) || !(std::abs(y2) < lim) ) {
        return false;
    }
    out->x1 = (int)std::floor(x1) - mx;
    out->y1 = (int)std::floor(y1) - my;
    out->x2 = (int)std::ceil(x2) + mx;
    out->y2 = (int)std::ceil(y2) + my;

    return true;
}

// The kernel filter whose reach (its radius times the width clamped to at least 1) bounds the taps of
// godRaysSample for filter: Bilinear for Box (godRaysBoxTaps reaches w / 2 + 1/2, at most max(w, 1)), filter
// itself otherwise
constexpr FilterEnum
godRaysReachFilter(FilterEnum filter)
{
    return (filter == eFilterBox) ? eFilterBilinear : filter;
}

// Box's taps along one axis at the source coordinate f, for a footprint of width w: each pixel [i, i + 1) weighted
// by the length of the footprint [f - w/2, f + w/2] that covers it, normalised. The width is not widened to one
// pixel: magnified (w < 1), Box is sharper than Bilinear and softer than Impulse; scaled down, it is the box
// convolved with the pixel (a trapezoid), not Bilinear's widened tent. A width of 0 (or a NaN) takes the pixel that
// contains f, as Impulse. The pixels and the arguments are those of ofxsFilterPrefilterTaps (with its width cap).
inline bool
godRaysBoxTaps(double f,
               double w,
               bool blackOutside,
               int b1,
               int b2,
               int r1,
               int r2,
               OfxsFilterPrefilterTaps* taps)
{
    const double h = (w > 0.) ? 0.5 * (std::min)(w, kOfxsFilterPrefilterMaxWidth) : 0.;
    if ( !(h > 0.) ) {
        taps->k[0] = 1.;

        return ofxsFilterTapsNormalise(ofxsNearestPixel(f), 1, 1., blackOutside, b1, b2, r1, r2, taps);
    }
    const double lo = f - h;
    const double hi = f + h;
    const int i1 = ofxsFloorToPixel(lo);
    const int n = (std::min)( ofxsFloorToPixel(hi) - i1 + 1, OfxsFilterPrefilterTaps::capacity );
    double sum = 0.;
    for (int i = 0; i < n; ++i) {
        taps->k[i] = (std::max)( 0., (std::min)(hi, i1 + i + 1.) - (std::max)(lo, (double)(i1 + i)) );
        sum += taps->k[i];
    }

    return ofxsFilterTapsNormalise(i1, n, sum, blackOutside, b1, b2, r1, r2, taps);
}

// The projection of the rectangle r on the rectangle b: the pixels of b nearest to r (empty if either is empty)
inline OfxRectI
godRaysProject(const OfxRectI& r,
               const OfxRectI& b)
{
    if ( Coords::rectIsEmpty(r) || Coords::rectIsEmpty(b) ) {
        return OfxRectI{0, 0, 0, 0};
    }

    return OfxRectI{ (std::max)( b.x1, (std::min)(r.x1, b.x2 - 1) ), (std::max)( b.y1, (std::min)(r.y1, b.y2 - 1) ),
                     (std::min)( b.x2, (std::max)(r.x2, b.x1 + 1) ), (std::min)( b.y2, (std::max)(r.y2, b.y1 + 1) ) };
}

// The plan of renderRecursive() for one render window: the passes, and the region of each intermediate image to
// compute. getRegionsOfInterest() asks for the source region of image 0.
struct GodRaysPlan
{
    std::vector<Matrix3x3> inv; // the inverse transform of each pass (output to input pixels at the render scale)
    std::vector<char> invOk; // whether it is valid
    std::vector<char> edges; // whether its taps beyond the previous box read its edge (no Black Outside) or black
    std::vector<char> readOk; // whether the region it reads could be computed (else it samples nothing)
    std::vector<OfxRectI> boxes; // the bounding boxes of the images 0 to steps
    std::vector<OfxRectI> tboxes; // the boxes of the transformed images of the passes
    std::vector<OfxRectI> regions; // the region of each image 0 to steps to compute, within its box
};

// The boxes of the images, forwards from box0 (the source's), and the regions to compute, backwards from the
// render window: the pixels of each image that the next pass reads (its samples, plus the reach of the filter),
// projected on its box (beyond it, the next pass reads its edge pixels or black). plan has the passes
// (GodRaysPlugin::getPasses).
inline void
godRaysPlanRegions(FilterEnum filter,
                   bool blackOutside,
                   const OfxRectI& box0,
                   const OfxRectI& window,
                   GodRaysPlan* plan)
{
    const int steps = (int)plan->inv.size();
    plan->edges.assign(steps, 1);
    plan->readOk.assign(steps, 0);
    plan->boxes.assign(steps + 1, OfxRectI{0, 0, 0, 0});
    plan->tboxes.assign(steps, OfxRectI{0, 0, 0, 0});
    plan->regions.assign(steps + 1, OfxRectI{0, 0, 0, 0});
    plan->boxes[0] = box0;
    for (int i = 0; i < steps; ++i) {
        const OfxRectI& b = plan->boxes[i];
        plan->edges[i] = !blackOutside;
        Matrix3x3 fwd;
        OfxRectI tb = {0, 0, 0, 0};
#ifdef GODRAYS_NK_COMPAT
        const int m = blackOutside ? kGodRaysCompatCopyMargin : 0;
        const OfxRectI bt = { b.x1 - m, b.y1 - m, b.x2 + m, b.y2 + m };
#else
        const OfxRectI& bt = b;
#endif
        if ( plan->invOk[i] && !Coords::rectIsEmpty(b) && plan->inv[i].inverse(&fwd) &&
             godRaysTransformRect(fwd, bt, 0, 0, &tb) ) {
            plan->tboxes[i] = tb;
            Coords::rectBoundingBox(b, tb, &plan->boxes[i + 1]);
        } else {
            plan->boxes[i + 1] = b;
        }
    }
    plan->regions[steps] = godRaysProject(window, plan->boxes[steps]);
    for (int i = steps - 1; i >= 0; --i) {
        const OfxRectI& next = plan->regions[i + 1];
        OfxRectI need = next;
        if ( plan->invOk[i] && !Coords::rectIsEmpty(next) ) {
            // the taps of the filter (godRaysSample), beyond the pixel of the sample: its reach at the widest of its
            // widths, on the row and across it (the line across moves by at most one pixel per pixel along it)
            const Matrix3x3& H = plan->inv[i];
            const double w = (std::max)( (std::max)( std::abs( H(0,0) ), std::abs( H(0,1) ) ),
                                         (std::max)( std::abs( H(1,0) ), std::abs( H(1,1) ) ) );
            const double reach = ofxsFilterRadius( godRaysReachFilter(filter) ) * ofxsFilterPrefilterClampWidth(w);
            const int margin = (int)std::ceil(2. * reach) + 2;
            OfxRectI read;
            // (a corner of the region at infinity or beyond the int range: the pass samples nothing)
            if ( godRaysTransformRect(H, next, margin, margin, &read) ) {
                Coords::rectBoundingBox(need, read, &need);
                plan->readOk[i] = 1;
            }
        }
        plan->regions[i] = godRaysProject(need, plan->boxes[i]);
    }
}

// The largest radius of the kernels of godRaysSample: those of eFilterSetCubic (Cubic, Keys, Simon, Rifman,
// Mitchell, Parzen and Notch, radius 2; Bilinear for Box, 1)
constexpr int kGodRaysMaxRadius = ofxsFilterRadius(eFilterMitchell);
// godRaysSample: beyond this many pixels from the box, every tap of a sample is beyond it (the widest reach of a
// kernel, kGodRaysMaxRadius times the widest width, with room)
constexpr double kGodRaysFar = 4. * kGodRaysMaxRadius * kOfxsFilterPrefilterMaxWidth;


// A coordinate f far beyond [b1, b2) (where every tap is beyond it) moved by a whole number of pixels to just beyond
// it: the taps keep their weights and their values (the edge pixel, or black), and the pixel indices stay far from
// the int range limits
inline double
godRaysNearBox(double f,
               int b1,
               int b2)
{
    if (f > b2 + kGodRaysFar) {
        return f - std::floor( f - (b2 + kGodRaysFar) );
    }
    if (f < b1 - kGodRaysFar) {
        return f + std::floor( (b1 - kGodRaysFar) - f );
    }

    return f;
}

// The taps of godRaysSample at f for the derivative j along one axis, as indices from the start of [i1, i2) (the
// computed part of the image): clamped to it without Black Outside (edge; where they are beyond the box, the nearest
// pixel of [i1, i2) is the edge pixel of the box), and black beyond the box [b1, b2) (passed as the RoD). Box weights
// the pixels by their coverage (godRaysBoxTaps); the other filters are widened where j > 1 (ofxsFilterPrefilterTaps).
template <FilterEnum filter>
bool
godRaysPassTaps(double f,
                double j,
                bool edge,
                int i1,
                int i2,
                int b1,
                int b2,
                OfxsFilterPrefilterTaps* t)
{
    if constexpr (filter == eFilterBox) {
        return godRaysBoxTaps(f, j, !edge, i1, i2, b1, b2, t);
    } else {
        return ofxsFilterPrefilterTaps<filter>(f, ofxsFilterPrefilterClampWidth(j), !edge, i1, i2, b1, b2, t);
    }
}

// The range of the values of one pass of godRaysSampleDeringing, per component
template <int nComponents>
struct GodRaysPassRange
{
    double lo[nComponents];
    double hi[nComponents];

    GodRaysPassRange()
    {
        std::fill(lo, lo + nComponents, HUGE_VAL);
        std::fill(hi, hi + nComponents, -HUGE_VAL);
    }

    void add(const double* v)
    {
        for (int c = 0; c < nComponents; ++c) {
            if (v[c] == v[c]) { // a NaN doesn't widen the range
                lo[c] = (std::min)(lo[c], v[c]);
                hi[c] = (std::max)(hi[c], v[c]);
            }
        }
    }

    void addZero()
    {
        const double zero[nComponents] = {};
        add(zero);
    }

    // v clamped to the range (ofxsFilterClampToPass: a NaN stays NaN, and an empty range clamps nothing)
    void clamp(double* v) const
    {
        for (int c = 0; c < nComponents; ++c) {
            v[c] = ofxsFilterClampToPass(v[c], lo[c], hi[c]);
        }
    }
};

// godRaysSample with Deringing: the taps ta along the line, then for each the taps across it, each pass clamped to
// the range of the values it read (see godRaysSample)
template <int nComponents, FilterEnum filter>
void
godRaysSampleDeringing(const GodRaysBuffer<nComponents>& I,
                       const OfxRectI& box,
                       bool edge,
                       const OfxsFilterPrefilterTaps& ta,
                       double fa,
                       double fc,
                       double slope,
                       double jc,
                       bool rows,
                       int c1,
                       int c2,
                       int ci1,
                       int ci2,
                       double* out)
{
    GodRaysPassRange<nComponents> along; // the results across the line
    OfxsFilterPrefilterTaps tc;
    for (int i = 0; i < ta.n; ++i) {
        if (ta.k[i] == 0.) {
            continue;
        }
        double across[nComponents] = {};
        if ( !godRaysPassTaps<filter>(godRaysNearBox(fc + slope * (ta.first + i + 0.5 - fa), c1, c2), jc, edge, ci1, ci2, c1, c2, &tc) ) {
            along.addZero(); // no tap in the box: a 0 result

            continue;
        }
        GodRaysPassRange<nComponents> range; // the pixels read across the line
        for (int j = 0; j < tc.n; ++j) {
            if (tc.k[j] == 0.) {
                continue;
            }
            if ( (ta.index[i] < 0) || (tc.index[j] < 0) ) {
                range.addZero(); // black

                continue;
            }
            const int x = (rows ? ta.index[i] : tc.index[j]) + I.r.x1;
            const int y = (rows ? tc.index[j] : ta.index[i]) + I.r.y1;
            const float* p = I.at(x, y);
            double v[nComponents];
            for (int c = 0; c < nComponents; ++c) {
                v[c] = p[c];
                across[c] += tc.k[j] * v[c];
            }
            range.add(v);
        }
        range.clamp(across);
        along.add(across);
        for (int c = 0; c < nComponents; ++c) {
            out[c] += ta.k[i] * across[c];
        }
    }
    along.clamp(out);
}

// The value of the intermediate image I at (fx, fy) (pixel coordinates, the centre of pixel (0,0) is at (0.5,0.5)),
// sampled along the row of the output, as ofxsFilterInterpolate2DRows samples an image (J is the derivative of the
// sample position over the output position): the filter of the Filter parameter widened where the pass scales
// down, its kernel evaluated at the exact width and tap distance (ofxsFilterPrefilterTaps; the tests/nuke
// reference renders match filters read from a table of 1/64 pixel, which ofxsFilterRowsTaps copies, with its
// rounded widths: not used here).
// The rectangle box is where I is defined (I.r is the
// part of it that was computed, which holds every tap): beyond it, the taps are its edge pixels (edge) or black.
// Impulse takes the nearest pixel along the row, then on the line. Box weights each pixel by how much of the
// footprint (of the exact width along each axis, not widened to one pixel) covers it, in every pass
// (godRaysBoxTaps; ofxsFilterInterpolate2DRows supersamples Box, which it can't do on these images). With clamp
// (Deringing, FilterClampEnum::eFilterClampNegative), one pass at a time, as SupportExt's Rows: each sum across the
// line is clamped to the range of the pixels it read, then the sum along the line to the range of those results; a
// black tap counts as 0, a line with no tap in the box as a 0 result, and a NaN result stays NaN.
template <int nComponents, FilterEnum filter, bool clamp>
void
godRaysSample(const GodRaysBuffer<nComponents>& I,
              const OfxRectI& box,
              bool edge,
              double fx,
              double fy,
              double Jxx,
              double Jxy,
              double Jyx,
              double Jyy,
              double* out)
{
    std::fill(out, out + nComponents, 0.);
    if ( Coords::rectIsEmpty(I.r) || Coords::rectIsEmpty(box) || (fx != fx) || (fy != fy) ) {
        return;
    }
    const bool rows = !(std::abs(Jxx) < std::abs(Jyx));
    const double along = rows ? Jxx : Jyx;
    double slope = (along != 0.) ? (rows ? Jyx : Jxx) / along : 0.;
    if ( !std::isfinite(slope) ) {
        slope = 0.;
    }
    // along each axis, from the side of [b1, b2) and the part [i1, i2) of it in I.r
    const int a1 = rows ? box.x1 : box.y1, a2 = rows ? box.x2 : box.y2;
    const int c1 = rows ? box.y1 : box.x1, c2 = rows ? box.y2 : box.x2;
    const int ai1 = rows ? I.r.x1 : I.r.y1, ai2 = rows ? I.r.x2 : I.r.y2;
    const int ci1 = rows ? I.r.y1 : I.r.x1, ci2 = rows ? I.r.y2 : I.r.x2;
    const double fa = godRaysNearBox(rows ? fx : fy, a1, a2);
    const double fc = rows ? fy : fx;
    const double ja = std::abs(along);
    const double jc = std::abs(rows ? Jyy : Jxy);
    if (filter == eFilterImpulse) {
        const int ia = ofxsNearestPixel(fa);
        const int ic = ofxsNearestPixel( godRaysNearBox(fc + slope * (ia + 0.5 - fa), c1, c2) );
        if ( !edge && ( (ia < a1) || (ia >= a2) || (ic < c1) || (ic >= c2) ) ) {
            return;
        }
        int x = rows ? ia : ic;
        int y = rows ? ic : ia;
        godRaysClampToRect(box, &x, &y);
        const float* p = I.at(x, y);
        for (int c = 0; c < nComponents; ++c) {
            out[c] = p[c];
        }

        return;
    }
    OfxsFilterPrefilterTaps ta;
    OfxsFilterPrefilterTaps tc;
    if ( !godRaysPassTaps<filter>(fa, ja, edge, ai1, ai2, a1, a2, &ta) ) {
        return;
    }
    if constexpr (clamp) {
        godRaysSampleDeringing<nComponents, filter>(I, box, edge, ta, fa, fc, slope, jc, rows, c1, c2, ci1, ci2, out);

        return;
    }
    for (int i = 0; i < ta.n; ++i) {
        if (ta.k[i] == 0.) {
            continue;
        }
        if ( !godRaysPassTaps<filter>(godRaysNearBox(fc + slope * (ta.first + i + 0.5 - fa), c1, c2), jc, edge, ci1, ci2, c1, c2, &tc) ) {
            continue;
        }
        for (int j = 0; j < tc.n; ++j) {
            const double w = ta.k[i] * tc.k[j];
            if (w == 0.) {
                continue;
            }
            if ( (ta.index[i] < 0) || (tc.index[j] < 0) ) {
                continue; // black
            }
            const int x = (rows ? ta.index[i] : tc.index[j]) + I.r.x1;
            const int y = (rows ? tc.index[j] : ta.index[i]) + I.r.y1;
            const float* p = I.at(x, y);
            for (int c = 0; c < nComponents; ++c) {
                out[c] += w * p[c];
            }
        }
    }
} // godRaysSample

// Runs f(y1, y2) on the rows [y1, y2) of [rowBegin, rowEnd), split over the host's threads
template <class F>
class GodRaysRows
    : public MultiThread::Processor
{
public:
    GodRaysRows(int rowBegin,
                int rowEnd,
                const F& f)
        : _rowBegin(rowBegin)
        , _rowEnd(rowEnd)
        , _f(f)
    {
    }

    void multiThreadFunction(unsigned int threadID,
                             unsigned int nThreads) OVERRIDE FINAL
    {
        int y1 = 0, y2 = 0;
        MultiThread::getThreadRange(threadID, nThreads, _rowBegin, _rowEnd, &y1, &y2);
        if (y1 < y2) {
            _f(y1, y2);
        }
    }

private:
    int _rowBegin;
    int _rowEnd;
    const F& _f;
};

template <class F>
void
godRaysForRows(int rowBegin,
               int rowEnd,
               const F& f)
{
    if (rowBegin >= rowEnd) {
        return;
    }
    GodRaysRows<F> rows(rowBegin, rowEnd, f);
    rows.multiThread( (unsigned int)(std::min)(rowEnd - rowBegin, (int)MultiThread::getNumCPUs()) );
}

// The Steps passes of GodRays 2 (renderRecursive) at the render scale renderScale (fielded: a field of it) and the
// pixel aspect ratio par: their inverse transforms, from the largest amount, 1/2, to the smallest, 1/2^Steps
void
GodRaysPlugin::getPasses(double time,
                         int view,
                         const OfxPointD& renderScale,
                         bool fielded,
                         double par,
                         bool invert,
                         int steps,
                         GodRaysPlan* plan) const
{
    plan->inv.assign( steps, Matrix3x3() );
    plan->invOk.assign(steps, 0);
    const Matrix3x3 canonicalToPixel = ofxsMatCanonicalToPixel(par, renderScale.x, renderScale.y, fielded);
    const Matrix3x3 pixelToCanonical = ofxsMatPixelToCanonical(par, renderScale.x, renderScale.y, fielded);
    for (int i = 0; i < steps; ++i) {
        Matrix3x3 m;
        if ( !getInverseTransformCanonical(time, view, std::ldexp(1., -(i + 1)), invert, &m) ) {
            continue;
        }
        plan->inv[i] = canonicalToPixel * m * pixelToCanonical;
        plan->invOk[i] = 1;
    }
}

// The number of passes of GodRays 2: Steps, within [0, 30] (beyond 30 passes, the amounts are below 1e-9: each pass
// is then an identity, up to rounding)
int
GodRaysPlugin::getRecursiveSteps(double time) const
{
    int steps = 5;
    if (_steps) {
        _steps->getValueAtTime(time, steps);
    }

    return (std::max)( 0, (std::min)(steps, 30) );
}

// The parameters of a GodRays 2 render (renderRecursive), read once at its time
struct GodRaysRenderParams
{
    bool invert = false;
    bool blackOutside = true; // this effect's, or the edge handling folded from upstream
    double mix = 1.;
    int steps = 0; // the number of passes (getRecursiveSteps)
    double fromColor[4] = {1., 1., 1., 1.};
    double toColor[4] = {1., 1., 1., 1.};
    double gamma[4] = {1., 1., 1., 1.};
    bool max = false;
    bool doMasking = false;
    bool maskInvert = false;
    bool maskFringe = false;
    bool clipNegative = false; // Clamp of version 2 (eFilterClampNegative): the output is set to 0 where negative
};

// The colors of the passes (the fall-off from From Color towards To Color): color0, From Color's, multiplies the
// source (the image 0), and ratio[i], the ratio of the colors of the amounts 2^-(i+1) and 0, multiplies the
// transformed image of pass i. godRaysColor is geometric, so the products over the passes give the colors of the
// 2^Steps amounts k / 2^Steps. Without a pass (a Steps of 0 or less), the output is the source times From Color.
template <int nComponents>
void
godRaysPassColors(const GodRaysRenderParams& p,
                  double color0[nComponents],
                  std::vector<std::array<double, nComponents> >* ratio)
{
    ratio->assign( p.steps, std::array<double, nComponents>() );
    for (int c = 0; c < nComponents; ++c) {
        const int ci = (nComponents == 1) ? 3 : c; // an Alpha image takes the alpha color
        color0[c] = godRaysColor(p.fromColor[ci], p.toColor[ci], p.gamma[ci], 0.);
        for (int i = 0; i < p.steps; ++i) {
            const double col = godRaysColor( p.fromColor[ci], p.toColor[ci], p.gamma[ci], std::ldexp(1., -(i + 1)) );
            (*ratio)[i][c] = (color0[c] > 0.) ? col / color0[c] : 0.;
        }
    }
}

// The image 0 of the passes over the region img->r: the source times color0. Through a transform that the host
// attached to the source (srcTransformed, srcInv its inverse in pixels), the source is filtered over its footprint,
// as version 1 samples it (setupAndProcess); else its pixels are copied (black where the host gave smaller bounds
// than the RoI).
template <class PIX, int nComponents, FilterEnum filter, bool clamp>
void
godRaysFillImage0(ImageEffect& effect,
                  const Image& src,
                  bool srcTransformed,
                  const Matrix3x3& srcInv,
                  bool blackOutside,
                  const double color0[nComponents],
                  GodRaysBuffer<nComponents>* img)
{
    const OfxRectI r = img->r;
    if ( Coords::rectIsEmpty(r) ) {
        return;
    }
    const Image* s = &src;
    godRaysForRows(r.y1, r.y2, [&](int y1, int y2) {
        float tmpPix[nComponents];
        for (int y = y1; y < y2; ++y) {
            if ( effect.abort() ) {
                return;
            }
            for (int x = r.x1; x < r.x2; ++x) {
                float* p = img->at(x, y);
                if (srcTransformed) {
                    const double X = x + 0.5, Y = y + 0.5;
                    const double tx = srcInv(0,0) * X + srcInv(0,1) * Y + srcInv(0,2);
                    const double ty = srcInv(1,0) * X + srcInv(1,1) * Y + srcInv(1,2);
                    const double z = srcInv(2,0) * X + srcInv(2,1) * Y + srcInv(2,2);
                    if (z > 0.) {
                        const double Jxx = (srcInv(0,0) * z - tx * srcInv(2,0)) / (z * z);
                        const double Jxy = (srcInv(0,1) * z - tx * srcInv(2,1)) / (z * z);
                        const double Jyx = (srcInv(1,0) * z - ty * srcInv(2,0)) / (z * z);
                        const double Jyy = (srcInv(1,1) * z - ty * srcInv(2,1)) / (z * z);
                        ofxsFilterInterpolate2DSuper<PIX, nComponents, filter, clamp>(tx / z, ty / z, Jxx, Jxy, Jyx, Jyy, s, blackOutside, tmpPix);
                    } else {
                        std::fill(tmpPix, tmpPix + nComponents, 0.f);
                    }
                } else {
                    const PIX* sp = (const PIX*)s->getPixelAddress(x, y);
                    for (int c = 0; c < nComponents; ++c) {
                        tmpPix[c] = sp ? (float)sp[c] : 0.f;
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    p[c] = (float)(color0[c] * tmpPix[c]);
                }
            }
        }
    });
}

// Pass i of renderRecursive: next (over its region) is the average, or with Max the maximum, of the previous image
// img and of img transformed by the pass's inverse transform (godRaysSample) times its color ratio k. With Black
// Outside, each term is black beyond its box (img's box, and the box of the transformed copy); without, the edge
// pixels of img's box repeat. GODRAYS_NK_COMPAT: img's edge pixels repeat over the next box with Black Outside too,
// and the copy's box is grown (kGodRaysCompatCopyMargin).
template <int nComponents, FilterEnum filter, bool clamp>
void
godRaysPass(ImageEffect& effect,
            const GodRaysPlan& plan,
            int i,
            const double* k,
            bool blackOutside,
            bool max,
            const GodRaysBuffer<nComponents>& img,
            GodRaysBuffer<nComponents>* next)
{
    const OfxRectI r = next->r;
    const OfxRectI b = plan.boxes[i];
    const OfxRectI tb = plan.tboxes[i];
    const bool sampleOk = plan.invOk[i] && plan.readOk[i] && !Coords::rectIsEmpty(b) && !Coords::rectIsEmpty(img.r);
    const Matrix3x3 H = plan.inv[i];
    const bool edge = plan.edges[i];
    godRaysForRows(r.y1, r.y2, [&](int y1, int y2) {
        double s[nComponents];
        for (int y = y1; y < y2; ++y) {
            if ( effect.abort() ) {
                return;
            }
            for (int x = r.x1; x < r.x2; ++x) {
                float* p = next->at(x, y);
                // the previous image (black outside its box with Black Outside, else its edge)
                double a[nComponents] = {};
#ifdef GODRAYS_NK_COMPAT
                const bool readA = true; // its edge pixels repeat over the next box
#else
                const bool readA = !blackOutside || godRaysRectContains(b, x, y);
#endif
                if ( !Coords::rectIsEmpty(b) && !Coords::rectIsEmpty(img.r) && readA ) {
                    int ax = x, ay = y;
                    godRaysClampToRect(b, &ax, &ay);
                    const float* q = img.at(ax, ay);
                    for (int c = 0; c < nComponents; ++c) {
                        a[c] = q[c];
                    }
                }
                // the transformed image (black outside its box with Black Outside)
                bool sampled = false;
                if ( sampleOk && ( !blackOutside || godRaysRectContains(tb, x, y) ) ) {
                    const double X = x + 0.5, Y = y + 0.5;
                    const double z = H(2,0) * X + H(2,1) * Y + H(2,2);
                    if (z > 0.) {
                        godRaysSample<nComponents, filter, clamp>( img, b, edge, (H(0,0) * X + H(0,1) * Y + H(0,2)) / z,
                                                                  (H(1,0) * X + H(1,1) * Y + H(1,2)) / z,
                                                                  H(0,0), H(0,1), H(1,0), H(1,1), s );
                        sampled = true;
                    }
                }
                if (!sampled) {
                    std::fill(s, s + nComponents, 0.);
                }
                for (int c = 0; c < nComponents; ++c) {
                    const double t = k[c] * s[c];
                    p[c] = (float)( max ? (std::max)(a[c], t) : 0.5 * (a[c] + t) );
                }
            }
        }
    });
}

// The output of renderRecursive: the last image img over the render window (black beyond its box with Black
// Outside, else its edge pixels), masked and mixed with the source, the unprocessed channels being the source's
template <class PIX, int nComponents, int maxValue>
void
godRaysWriteOutput(ImageEffect& effect,
                   const GodRaysRenderParams& p,
                   const OfxRectI& window,
                   const OfxRectI& box,
                   const GodRaysBuffer<nComponents>& img,
                   const Image* s,
                   const Image* m,
                   const OfxsProcessChannels& process,
                   Image* dst)
{
    godRaysForRows(window.y1, window.y2, [&](int y1, int y2) {
        float tmpPix[nComponents];
        for (int y = y1; y < y2; ++y) {
            if ( effect.abort() ) {
                return;
            }
            PIX* dstPix = (PIX*)dst->getPixelAddress(window.x1, y);
            if (!dstPix) {
                continue;
            }
            for (int x = window.x1; x < window.x2; ++x, dstPix += nComponents) {
                if ( !Coords::rectIsEmpty(box) && !Coords::rectIsEmpty(img.r) && ( !p.blackOutside || godRaysRectContains(box, x, y) ) ) {
                    int ix = x, iy = y;
                    godRaysClampToRect(box, &ix, &iy);
                    const float* q = img.at(ix, iy);
                    std::copy(q, q + nComponents, tmpPix);
                    if (p.clipNegative) {
                        ofxsFilterClipNegative(tmpPix, nComponents);
                    }
                } else {
                    std::fill(tmpPix, tmpPix + nComponents, 0.f);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, s, p.doMasking, m, (float)p.mix, p.maskInvert, dstPix, p.maskFringe);
                if ( !ofxsProcessChannelsAll(process, nComponents) ) {
                    ofxsCopyBackUnprocessedChannels<PIX, nComponents>(s ? static_cast<const PIX*>( s->getPixelAddress(x, y) ) : nullptr, dstPix, process);
                }
            }
        }
    });
}

// The parameters of a GodRays 2 render at time (src: the source image, whose folded edge handling, on a host that
// folds it, replaces Black Outside, as in setupAndProcess)
GodRaysRenderParams
GodRaysPlugin::getRenderParams(double time,
                               const Image* src)
{
    GodRaysRenderParams p;
    if (_invert) {
        _invert->getValueAtTime(time, p.invert);
    }
    p.blackOutside = getBlackOutside(time, src);
    if (_mix) {
        _mix->getValueAtTime(time, p.mix);
    }
    p.steps = getRecursiveSteps(time);
    if (_fromColor) {
        _fromColor->getValueAtTime(time, p.fromColor[0], p.fromColor[1], p.fromColor[2], p.fromColor[3]);
    }
    if (_toColor) {
        _toColor->getValueAtTime(time, p.toColor[0], p.toColor[1], p.toColor[2], p.toColor[3]);
    }
    if (_gamma) {
        _gamma->getValueAtTime(time, p.gamma[0], p.gamma[1], p.gamma[2], p.gamma[3]);
    }
    if (_max) {
        _max->getValueAtTime(time, p.max);
    }
    p.doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    if (p.doMasking && _maskInvert) {
        _maskInvert->getValueAtTime(time, p.maskInvert);
    }
    p.maskFringe = p.doMasking && _maskFringe && _maskFringe->getValueAtTime(time);
    p.clipNegative = ofxsFilterClipsNegative( _clamp && _clamp->getValueAtTime(time), clampMode() );
    if ( p.clipNegative && isIdentity(time) ) {
        // the identity that Clamp keeps from being one (Transform3x3Plugin::isIdentity): the source passes through,
        // whatever the filter, and is clipped, as SupportExt's Transform3x3 does at its identity (FilterClampEnum):
        // no pass (the image 0 is the source times From Color, 1 there)
        p.steps = 0;
    }

    return p;
}

// The box of the image 0 of the passes: the source's RoD, or, through a transform that the host attached to the
// source, the box of its image (the RoD of the output if a corner goes behind the camera or beyond the int range);
// *srcInv is then the inverse of that transform (pixels), and *srcTransformed true
inline OfxRectI
godRaysSourceBox(const Image& src,
                 const Image& dst,
                 Matrix3x3* srcInv,
                 bool* srcTransformed)
{
    const OfxRectI& rod = src.getRegionOfDefinition();
    OfxRectI box0 = rod;
    *srcTransformed = false;
    if ( !src.getTransformIsIdentity() ) {
        double t[9];
        src.getTransform(t);
        const Matrix3x3 srcMat(t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8]);
        if ( srcMat.inverse(srcInv) ) {
            *srcTransformed = true;
            if ( !godRaysTransformRect(srcMat, rod, 0, 0, &box0) ) {
                box0 = dst.getRegionOfDefinition();
            }
        } else {
            box0 = OfxRectI{0, 0, 0, 0};
        }
    }

    return box0;
}

// GodRays 2: Steps passes, each the average (or, with Max, the maximum) of the previous image and of its transform by
// the next fractional power of the whole transform, from the largest, M^(1/2), to the smallest, M^(1/2^Steps), the
// transformed image multiplied by the matching power of the ratio of the colors (godRaysColor). The 2^Steps samples
// of the effect are thus those of version 1, at the amounts k / 2^Steps, but each intermediate image is resampled
// once per pass (godRaysSample). Each intermediate image has a bounding box: the source's, then the union of the
// previous one and of the transformed one, and, with Black Outside, each image is black outside
// its box (without, its edge pixels repeat everywhere). Each image is computed only over the region that the next
// pass reads for the render window (godRaysPlanRegions), whose source region getRegionsOfInterest() asks for. This
// matches the tests/nuke reference renders of ramps to about 1e-3 (the reference's renders match filters read from a
// table of 1/64 pixel, godRaysSample evaluates them exactly), away from the edges that the rays leave.
// The stages, in order: the parameters (getRenderParams), the colors of the passes (godRaysPassColors), the plan of
// the passes and of the regions to compute (getPasses, godRaysSourceBox, godRaysPlanRegions), the image 0
// (godRaysFillImage0), the passes (godRaysPass), and the output (godRaysWriteOutput).
template <class PIX, int nComponents, int maxValue, FilterEnum filter, bool clamp>
void
GodRaysPlugin::renderRecursive(const RenderArguments &args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    if ( ( dst->getPixelDepth() != _dstClip->getPixelDepth() ) ||
         ( dst->getPixelComponents() != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                    _srcClip->fetchImage(time) : 0 );
    if ( src.get() &&
         ( ( src->getPixelDepth() != dst->getPixelDepth() ) || ( src->getPixelComponents() != dst->getPixelComponents() ) ) ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    const GodRaysRenderParams p = getRenderParams( time, src.get() );
    auto_ptr<const Image> mask(p.doMasking ? _maskClip->fetchImage(time) : 0);
    const OfxsProcessChannels process = _process.atTime(time);
    const OfxRectI& window = args.renderWindow;

    double color0[nComponents];
    std::vector<std::array<double, nComponents> > ratio;
    godRaysPassColors<nComponents>(p, color0, &ratio);

    GodRaysPlan plan;
    OfxRectI box0 = {0, 0, 0, 0};
    Matrix3x3 srcInv; // the inverse of the transform attached to the source (pixels), if any
    bool srcTransformed = false;
    if ( src.get() ) {
        const bool fielded = args.fieldToRender == eFieldLower || args.fieldToRender == eFieldUpper;
        getPasses(time, args.renderView, args.renderScale, fielded, src->getPixelAspectRatio(), p.invert, p.steps, &plan);
        box0 = godRaysSourceBox(*src, *dst, &srcInv, &srcTransformed);
    }
    godRaysPlanRegions(filter, p.blackOutside, box0, window, &plan);

    GodRaysBuffer<nComponents> img;
    img.allocate(plan.regions[0]);
    if ( src.get() ) {
        godRaysFillImage0<PIX, nComponents, filter, clamp>(*this, *src, srcTransformed, srcInv, p.blackOutside, color0, &img);
    }
    for (int i = 0; i < p.steps; ++i) {
        if ( abort() ) {
            return;
        }
        GodRaysBuffer<nComponents> next;
        next.allocate(plan.regions[i + 1]);
        godRaysPass<nComponents, filter, clamp>(*this, plan, i, ratio[i].data(), p.blackOutside, p.max, img, &next);
        img.px.swap(next.px);
        img.r = next.r;
    }
    if ( abort() ) {
        return;
    }
    godRaysWriteOutput<PIX, nComponents, maxValue>(*this, p, window, plan.boxes[p.steps], img, src.get(), mask.get(), process,
                                                   dst.get());
} // renderRecursive

// Whether the render is GodRays 2's Steps passes (renderRecursive): version 2. Version 1 renders the 2^Steps
// transforms directly (Transform3x3Plugin).
bool
GodRaysPlugin::rendersPasses() const
{
    return _majorVersion >= kPluginVersionRecursive;
}

// The source region of GodRays 2: the region of the image 0 that its passes read for the RoI (godRaysPlanRegions),
// and, with a mask, a Mix or some channels only, the RoI itself. Version 1 reads what its transforms do
// (Transform3x3Plugin).
void
GodRaysPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                    RegionOfInterestSetter &rois)
{
    if ( !rendersPasses() ) {
        Transform3x3Plugin::getRegionsOfInterest(args, rois);

        return;
    }
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    const double time = args.time;
    const OfxRectD srcRoD = _srcClip->getRegionOfDefinition(time);
    if ( Coords::rectIsInfinite(srcRoD) || Coords::rectIsInfinite(args.regionOfInterest) ) {
        // (the source's region is not bounded: as version 1)
        Transform3x3Plugin::getRegionsOfInterest(args, rois);

        return;
    }
#ifdef OFX_EXTENSIONS_NUKE
    const int view = args.view;
#else
    const int view = 0;
#endif
    bool invert = false;
    if (_invert) {
        _invert->getValueAtTime(time, invert);
    }
    // the Filter's (a draft render's Impulse reads less), and Cubic for a value the render refuses
    const FilterEnum filter = _filter ? ofxsChoiceToEnum(_filter->getValueAtTime(time), eFilterSinc4).value_or(eFilterCubic) : eFilterCubic;
    const double par = _srcClip->getPixelAspectRatio();
    // the field is not known here: the union of the regions that a frame and a field read. A field's pixels are
    // half as many rows (the y render scale halved, as in Transform3x3Plugin::getRegionsOfInterest), so its filter
    // reaches twice as far in y in canonical coordinates.
    OfxRectD srcRoI = {0., 0., 0., 0.};
    for (int f = 0; f < 2; ++f) {
        const bool fielded = (f == 1);
        const OfxPointD rs = { args.renderScale.x, fielded ? args.renderScale.y * 0.5 : args.renderScale.y };
        // in pixels at the render scale (of the field)
        OfxRectI box0, window;
        Coords::toPixelEnclosing(srcRoD, rs, par, &box0);
        Coords::toPixelEnclosing(args.regionOfInterest, rs, par, &window);
        GodRaysPlan plan;
        getPasses(time, view, args.renderScale, fielded, par, invert, getRecursiveSteps(time), &plan);
        // (the regions don't depend on Black Outside, except in the GODRAYS_NK_COMPAT build, where those of Black
        // Outside, planned here, contain those without it)
        godRaysPlanRegions(filter, true, box0, window, &plan);
        OfxRectI r0 = plan.regions[0];
        if ( !Coords::rectIsEmpty(r0) ) {
            // one pixel more on each side: the footprint of a transform that the host attaches to the source
            // (renderRecursive filters it, the RoI is in this effect's coordinates)
            r0.x1 -= 1;
            r0.y1 -= 1;
            r0.x2 += 1;
            r0.y2 += 1;
            OfxRectD r;
            Coords::toCanonical(r0, rs, par, &r);
            if ( Coords::rectIsEmpty(srcRoI) ) {
                srcRoI = r;
            } else {
                Coords::rectBoundingBox(srcRoI, r, &srcRoI);
            }
        }
    }
    double mix = 1.;
    if (_mix) {
        _mix->getValueAtTime(time, mix);
    }
    const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    if ( doMasking || (ofxsMixClamped(mix, MixClampEnum::eMixClamp) != 1.) || processesSomeChannelsOnly(time) ) {
        // the render mixes with the source under the output
        if ( Coords::rectIsEmpty(srcRoI) ) {
            srcRoI = args.regionOfInterest;
        } else {
            Coords::rectBoundingBox(srcRoI, args.regionOfInterest, &srcRoI);
        }
    }
    rois.setRegionOfInterest(*_srcClip, srcRoI);
} // getRegionsOfInterest

template <class PIX, int nComponents, int maxValue>
void
GodRaysPlugin::renderInternalForBitDepth(const RenderArguments &args)
{
    const double time = args.time;
    FilterEnum filter = args.renderQualityDraft ? eFilterImpulse : eFilterCubic;
    bool knownFilter = true;

    if (!args.renderQualityDraft && _filter) {
        const int value = _filter->getValueAtTime(time);
        knownFilter = ofxsFilterIsValid(value); // casting an int outside FilterEnum is undefined
        if (knownFilter) {
            filter = static_cast<FilterEnum>(value);
        }
    }
    bool clamp = false;
    if (_clamp) {
        _clamp->getValueAtTime(time, clamp);
    }
    // the range clamp of the filters: Clamp in version 1 (eFilterClampSourceRange), Deringing in version 2, whose
    // Clamp sets the negative output values to 0 (getRenderParams); the Deringing param's presence gives the mode
    const bool deringing = _deringing && _deringing->getValueAtTime(time);
    const bool rangeClamp = ofxsFilterClampsRange( clamp, deringing, clampMode() );

    // the range clamp only for the filters that may overshoot (ofxsFilterUsesClamp); Lanczos4, Lanczos6 and Sinc4,
    // which this plug-in's Filter list doesn't have (eFilterSetCubic), render as Cubic
    const bool rendered = knownFilter && ofxsFilterDispatch<eFilterSetCubic>(filter, rangeClamp, [&](auto f, auto c) {
        if ( rendersPasses() ) {
            renderRecursive<PIX, nComponents, maxValue, decltype(f)::value, decltype(c)::value>(args);
        } else {
            GodRaysProcessor<PIX, nComponents, maxValue, decltype(f)::value, decltype(c)::value> fred(*this);
            setupAndProcess(fred, args);
        }
    });
    // a Filter value outside FilterEnum (a corrupt project, a buggy host): fail, rather than leave the output
    // unwritten (as Transform3x3, supportext#306)
    ofxsRenderFailsUnless(*this, rendered, "Unknown filter");
} // renderInternalForBitDepth

// the internal render function
template <int nComponents>
void
GodRaysPlugin::renderInternal(const RenderArguments &args,
                              BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte:
        renderInternalForBitDepth<unsigned char, nComponents, 255>(args);
        break;
    case eBitDepthUShort:
        renderInternalForBitDepth<unsigned short, nComponents, 65535>(args);
        break;
    case eBitDepthFloat:
        renderInternalForBitDepth<float, nComponents, 1>(args);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
GodRaysPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(OFX_COMPONENTS_OK(dstComponents));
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

mDeclarePluginFactoryVersioned(GodRaysPluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
GodRaysPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription( (majorVersion >= kPluginVersionRecursive) ? kPluginDescription kPluginDescriptionScale :
                               kPluginDescription kPluginDescriptionScaleV1 );
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);

    Transform3x3Describe(desc, true);

    // the center is the light position, not a pivot: a drag moves it, as in version 1.0 (which had no Translate)
    ofxsSetOverlayInteractDescriptorV2(desc, new TransformOverlayDescriptorOldParamsCenterNotPivotV2);
}

template<unsigned int majorVersion>
void
GodRaysPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                        ContextEnum context)
{
    // make some pages and to things in
    PageParamDescriptor *page = Transform3x3DescribeInContextBegin(desc, context, true);

    // the channels to process (the others are the source's)
    ofxsProcessDescribeParams(desc, page);

    // NON-GENERIC PARAMETERS
    //
    ofxsTransformDescribeParams(desc, page, NULL, /*isOpen=*/ true, /*oldParams=*/ true, /*hasAmount=*/ true, /*noTranslate=*/ false);
    // Scale: what a negative scale does here
    if ( ParamDescriptor* scale = desc.getParamDescriptor(kParamTransformScaleOld) ) {
        if (majorVersion >= kPluginVersionRecursive) {
            scale->setHint(kParamTransformScaleHint " A negative scale counts as its absolute value.");
        } else {
            scale->setHint(kParamTransformScaleHint " A negative scale flips the rays through the light (the center): the "
                           "scale goes linearly from 1 through 0 to the scale, so the rays extend on both sides of it.");
        }
    }

    // invert
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamTransform3x3Invert);
        param->setLabel(kParamTransform3x3InvertLabel);
        param->setHint(kParamTransform3x3InvertHint);
        param->setDefault(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    // GENERIC PARAMETERS
    //

    // Black Outside: on in version 2, as in the tests/nuke reference (off in version 1)
    // Clamp and Deringing (FilterClampEnum): eFilterClampNegative in version 2
    ofxsFilterDescribeParamsInterpolate2D(desc, page, /*blackOutsideDefault=*/ majorVersion >= kPluginVersionBlackOutside,
                                          eFilterSetCubic, ofxsFilterClampFromMajor(majorVersion, kPluginVersionMajorClamp));
    if ( ParamDescriptor* deringing = desc.getParamDescriptor(kParamFilterDeringing) ) {
        // the Steps passes filter over each copy's footprint (godRaysSample), not between the 2 nearest values
        deringing->setHint("Limit the ringing of the filters marked (*) (the halos that sharp filters add at edges) to "
                           "the range of the source values that each filtering pass read: in each of the Steps passes, "
                           "the filter across the output row is limited to the range of the values it read, then the "
                           "filter along the row to the range of those results. Source values outside 0-1 are kept "
                           "(see Clamp).");
    }
    if (majorVersion >= kPluginVersionBlackOutside) {
        if ( ParamDescriptor* blackOutside = desc.getParamDescriptor(kParamFilterBlackOutside) ) {
            blackOutside->setHint(kParamFilterBlackOutsideHint " In version 2, it is on by default: the area outside "
                                  "the source is black. Version 1 repeats the edge pixels there by default.");
        }
    }

    // fromColor
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamFromColor);
        param->setLabel(kParamFromColorLabel);
        param->setHint(kParamFromColorHint);
        param->setDefault(1., 1., 1., 1.);
        // below 0, as 0 (the colors have a floor, see godRaysColor() and godRaysColorV1()), as in the reference
        // host; Resolve requires range and display range or values are clamped to (-1,1)
        param->setRange(0., 0., 0., 0., DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 0., 0., 1., 1., 1., 1.);
        if (page) {
            page->addChild(*param);
        }
    }

    // toColor
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamToColor);
        param->setLabel(kParamToColorLabel);
        param->setHint(kParamToColorHint);
        param->setDefault(1., 1., 1., 1.);
        // below 0, as 0 (the colors have a floor, see godRaysColor() and godRaysColorV1()), as in the reference
        // host; Resolve requires range and display range or values are clamped to (-1,1)
        param->setRange(0., 0., 0., 0., DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 0., 0., 0., 1., 1., 1., 1.);
        if (page) {
            page->addChild(*param);
        }
    }

    // gamma
    {
        RGBAParamDescriptor* param = desc.defineRGBAParam(kParamGamma);
        param->setLabel(kParamGammaLabel);
        param->setHint( (majorVersion >= kPluginVersionRecursive) ? kParamGammaHint : kParamGammaHintV1 );
        param->setDefault(1., 1., 1., 1.);
        param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0.2, 0.2, 0.2, 0.2, 5., 5., 5., 5.);
        if (page) {
            page->addChild(*param);
        }
    }

    // steps
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamSteps);
        param->setLabel(kParamStepsLabel);
        param->setHint(kParamStepsHint);
        param->setDefault(5);
        param->setRange(INT_MIN, INT_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0, 10);
        if (page) {
            page->addChild(*param);
        }
    }

    // max
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamMax);
        param->setLabel(kParamMaxLabel);
        param->setHint(kParamMaxHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskMixDescribeParams(desc, page, /*maskFringe=*/ true);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // GodRaysPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
GodRaysPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                   ContextEnum /*context*/)
{
    return new GodRaysPlugin(handle, majorVersion);
}

static GodRaysPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
static GodRaysPluginFactory<1> p_v1(kPluginIdentifier, kPluginVersionMinorV1);
mRegisterPluginFactoryInstance(p_v1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
