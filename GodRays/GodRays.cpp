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
#include <optional>
#include <utility>
#include <vector>

#include "ofxsTransform3x3.h"
#include "ofxsParamHelpers.h"
#include "ofxsFilter.h" // ofxsFoldedBlackOutside
#include "ofxsTransformInteract.h"
#include "ofxsCoords.h"
#include "ofxsRGBAProcessing.h" // ofxsPremultDescribeParamChanged
#include "ofxsThreadSuite.h"
#include "ofxsGPU.h"
#include "ofxsGPUDecision.h"

#include "GodRaysGPU.h"
#include "GodRaysPasses.h"
#include "GodRaysSample.h"

OFXS_GPU_DECLARE_KERNELS(GodRaysKernels) // GodRaysKernels.h, embedded by supportext_gpu_kernels()

using namespace OFX;
using namespace OFX::GodRaysPasses;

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
// 2.1 (version 2 is not released yet, so this needs no new major; version 1 is unchanged): Clamp sets the negative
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
// 1.1 and 2.1 (neither is released: fixed in place): Box under a perspective that the host concatenates from upstream
//      (a CornerPin or Card3D before GodRays) integrates the bounding box of each output pixel's projected corners,
//      which the host fetches for the tile that holds the pixel, instead of the footprint linearized at its centre,
//      which reached beyond it where the source is compressed: a tile then differed from the whole render near its
//      borders (godRaysSampleFootprint, #643). Affine transforms render as before.
// 2.1 (version 2 is not released yet, so this is fixed in place, #557): the weight of the mask (after Invert Mask and
//      Fringe) times Mix is clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates
//      the rays. Version 1 renders as before.
// 2.1 (not released yet, so this is fixed in place, #831): a tap whose weight is below 1e-8 isn't read
//      (kGodRaysMinWeight). On the row and the column of a Center at a pixel's centre, taps fall on the zeros of the
//      filter, and rounding decided whether their pixels counted, in the range of Deringing or as infinities and NaNs.
// 2.1 (not released yet, #831): renders on the GPU with OpenCL, Metal and CUDA on OFX 1.5 hosts (renderGPU), within a
//      relative 1e-5 of the CPU's render, but where a filter is so wide that the CPU is as fast (kGodRaysGPUMaxPixelTaps).
// 2.1 (not released yet, so this is fixed in place): without an image for the source, the output is black, masked and
//      mixed; the render read out of the bounds of the plan's tables.

// GodRays 2: Black Outside on by default
constexpr unsigned int kPluginVersionBlackOutside = 2;
// GodRays 2: Clamp sets the negative values to 0, and Deringing (FilterClampEnum::eFilterClampNegative)
constexpr unsigned int kPluginVersionMajorClamp = 2;
// GodRays 2: the weight of the mask times Mix is clamped to [0, 1] (MaskClampEnum::eMaskClampWeight)
constexpr unsigned int kPluginVersionMaskClamp = 2;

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

// GodRays 2: the smallest magnitude of Scale (a Scale of 0 renders as this one). The geometric interpolation of the
// Scale has no limit at 0 (every intermediate scale s^(k/N) tends to 0), so any floor is a choice: 1e-5 is chosen so
// that Scale 0 looks as in the tests/nuke reference renders (measured there: the first of the 8 intermediate images
// of Steps 3 is at the scale 0.2367, and 1e-5^(1/8) = 0.2371)
constexpr double kGodRaysScaleMin = 1e-5;
// GodRays 1: the most steps (2^20 intermediate transforms)
constexpr int kGodRaysMaxStepsV1 = 20;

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
    // footprint (godRaysSampleFootprint; Impulse: the nearest pixel); black where H sends it to infinity or behind the
    // camera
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
            if (filter == eFilterImpulse) {
                ofxsFilterInterpolate2D<PIX, nComponents, filter, clamp>(transformed.x / transformed.z, transformed.y / transformed.z,
                                                                         _srcImg, _blackOutside, tmpPix);
            } else {
                godRaysSampleFootprint<PIX, nComponents, filter, clamp>(H, x, y, transformed.x, transformed.y, transformed.z, _srcImg,
                                                                        _blackOutside, tmpPix);
            }
        }
    }

    // The output pixel at (x, y): tmpPix masked and mixed with the source, the unprocessed channels being the source's
    void writePixel(float tmpPix[nComponents],
                    int x,
                    int y,
                    PIX* dstPix) const
    {
        ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _domask, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                      _maskClamp);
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
struct GodRaysTransform; // (getInverseTransformCanonical)

// The GPU APIs that a version declares and gives its instances: version 2, OpenCL, Metal and CUDA if the build has them
// (above the cost cap of GodRaysGPU.h, it renders on the CPU); version 1 and GODRAYS_NK_COMPAT, none
GPUApiSet
godRaysGPUApis(unsigned int majorVersion)
{
#ifdef GODRAYS_NK_COMPAT
    (void)majorVersion;

    return GPUApiSet();
#else
    return (majorVersion >= kPluginVersionRecursive) ?
           ofxsGPUAvailable( GPUApiSet{ GPUApiEnum::eGPUApiOpenCL, GPUApiEnum::eGPUApiMetal, GPUApiEnum::eGPUApiCUDA } ) : GPUApiSet();
#endif
}

class GodRaysPlugin
    : public Transform3x3Plugin
{
public:
    /** @brief ctor */
    GodRaysPlugin(OfxImageEffectHandle handle,
                  unsigned int majorVersion)
        // no GPU API for the base class, whose GPU render of the Transform3x3 plug-ins GodRays doesn't use: it then
        // leaves the instance's GPU properties to _gpuDecision
        : Transform3x3Plugin(handle, true, eTransform3x3ParamsTypeDirBlur, GPUApiSet())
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
        , _maskWeightClamp( ofxsMaskClampFromMajor(majorVersion, kPluginVersionMaskClamp) )
        , _gpuDecision( *this, godRaysGPUApis(majorVersion) )
    {
        // the mask clamp of the Transform3x3 render (GodRays 2 renders through renderRecursive, with the same clamp)
        setMaskClamp(_maskWeightClamp);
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
        _gpuDecision.update(0.); // no parameter needs the CPU: the same at any time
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
    /** @brief releases the buffers that the GPU layer keeps for reuse */
    virtual void purgeCaches() OVERRIDE FINAL;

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
    void renderGPU(const RenderArguments &args, GPUApiEnum api, const GodRaysRenderParams& p, const GodRaysPlan& plan,
                   FilterEnum filter, bool deringing, bool srcTransformed, const Matrix3x3& srcInv, const double* color0,
                   const std::vector<const double*>& ratio, const OfxsProcessChannels& process, const Image* src,
                   const Image* mask, const Image& dst);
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
    const MaskClampEnum _maskWeightClamp; // the mask clamp of this major version (kPluginVersionMaskClamp)
    GPUInstanceDecision _gpuDecision; // of the GPU renders (godRaysGPUApis)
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
    Transform3x3Plugin::changedClip(args, clipName);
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
        processor.setMaskImg( mask.get(), maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)),
                              _maskWeightClamp );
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
    p.maskClamp = _maskWeightClamp;
    p.clipNegative = ofxsFilterClipsNegative( _clamp && _clamp->getValueAtTime(time), clampMode() );
    if ( p.clipNegative && isIdentity(time) ) {
        // the identity that Clamp keeps from being one (Transform3x3Plugin::isIdentity): the source passes through,
        // whatever the filter, and is clipped, as SupportExt's Transform3x3 does at its identity (FilterClampEnum):
        // no pass (the image 0 is the source times From Color, 1 there)
        p.steps = 0;
    }

    return p;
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
// (godRaysFillImage0), the passes (godRaysPass), and the output (godRaysWriteOutput). A GPU render does the last three
// with kernels (renderGPU), the CPU's with godRaysRenderPasses.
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

    const GPUApiEnum gpuApi = ofxsGPUApiFromArgs(args);
    if (gpuApi != GPUApiEnum::eGPUApiNone) {
        std::vector<const double*> ratios;
        for (const auto& k : ratio) {
            ratios.push_back( k.data() );
        }
        renderGPU( args, gpuApi, p, plan, filter, clamp, srcTransformed, srcInv, color0, ratios, process, src.get(), mask.get(), *dst );

        return;
    }

    godRaysRenderPasses<PIX, nComponents, maxValue, filter, clamp>(*this, p, plan, window, srcTransformed, srcInv, color0, ratio,
                                                                   src.get(), mask.get(), process, dst.get());
} // renderRecursive

// The image 0, the passes and the output of renderRecursive() on the GPU (GodRaysKernels.h), from its parameters and
// plan: ratio has the ratios of the colors of each pass. The images take turns in two buffers over the regions'
// bounding box. A launch reads at most kGodRaysGPULaunchTaps taps, so that it doesn't hold the GPU for long, and a render
// whose filter is too wide for that (godRaysGPUCanRender) fails before it launches anything: the host renders on the CPU.
void
GodRaysPlugin::renderGPU(const RenderArguments &args,
                         GPUApiEnum api,
                         const GodRaysRenderParams& p,
                         const GodRaysPlan& plan,
                         FilterEnum filter,
                         bool deringing,
                         bool srcTransformed,
                         const Matrix3x3& srcInv,
                         const double* color0,
                         const std::vector<const double*>& ratio,
                         const OfxsProcessChannels& process,
                         const Image* src,
                         const Image* mask,
                         const Image& dst)
{
    const GPUKernelSource& kernels = GPUKernels::GodRaysKernels;
    const int passes = (int)plan.inv.size(); // Steps, or none without a source
    const GPUImage gSrc(src), gMask(mask), gDst(&dst), none(nullptr);
    // the regions are all empty (no source, or an empty one), or none is
    const bool hasImage = src && !Coords::rectIsEmpty(plan.regions[0]) && !Coords::rectIsEmpty(plan.regions[passes]);
    if ( hasImage && !godRaysGPUCanRender(plan, filter) ) {
        throw GPUError(kOfxStatGPURenderFailed, "GodRays: a filter too wide for the GPU");
    }
    GPURender gpu(api, args);
    std::optional<GPUBuffer> img;
    if (hasImage) {
        const OfxRectI bounds = godRaysGPUImageBounds(plan);
        const int n = dst.getPixelComponentCount();
        img.emplace( gpu.scratch(bounds, n) );
        GodRaysGPUImage0Params p0 = godRaysGPUImage0Params(*src, gSrc.desc(), img->desc(), plan.regions[0], srcTransformed,
                                                           srcInv, filter, deringing, p.blackOutside, color0);
        std::vector<OfxRectI> bands(1, plan.regions[0]);
        if ( srcTransformed && !ofxsGPUTransformBands(p0.t, eFilterDownscaleSupersampling, srcInv, plan.regions[0],
                                                      kOfxsGPULaunchTapBudget, &bands) ) {
            throw GPUError(kOfxStatGPURenderFailed, "GodRays: a pixel of the source's transform reads too many pixels");
        }
        for (const OfxRectI& band : bands) {
            gpu.launch(kernels, "godRaysGPUImage0", p0, { gSrc, ofxsGPUOutput(*img) }, band);
            gpu.endGroup();
        }
        std::optional<GPUBuffer> next;
        if (passes > 0) {
            next.emplace( gpu.scratch(bounds, n) );
        }
        for (int i = 0; i < passes; ++i) {
            if ( abort() ) { // (only stops what isn't submitted yet: a launch doesn't wait for the device)
                return;
            }
            GodRaysGPUPassParams q = godRaysGPUPassParams(plan, i, img->desc(), next->desc(), filter, deringing,
                                                          p.blackOutside, p.max, ratio[i]);
            for (const OfxRectI& band : godRaysGPUPassBands(plan, i, q, kGodRaysGPULaunchTaps)) {
                gpu.launch(kernels, "godRaysGPUPass", q, { *img, ofxsGPUOutput(*next) }, band);
                gpu.endGroup();
            }
            std::swap(img, next);
        }
    }
    GodRaysGPUOutputParams o = godRaysGPUOutputParams(p, hasImage, plan.boxes[passes], img ? img->desc() : none.desc(),
                                                      gSrc.desc(), gMask.desc(), gDst.desc(), process);
    if (img) {
        gpu.launch(kernels, "godRaysGPUOutput", o, { *img, gSrc, gMask, ofxsGPUOutput(gDst) }, args.renderWindow);
    } else {
        gpu.launch(kernels, "godRaysGPUOutput", o, { none, gSrc, gMask, ofxsGPUOutput(gDst) }, args.renderWindow);
    }
} // renderGPU

void
GodRaysPlugin::purgeCaches()
{
    Transform3x3Plugin::purgeCaches();
    if ( _gpuDecision.declaresAny() ) {
        ofxsGPUPurge();
    }
}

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
    _gpuDecision.checkRender(args); // an API that this version doesn't declare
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

mDeclarePluginFactoryVersioned(GodRaysPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});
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
    ofxsGPUDescribe( desc, godRaysGPUApis(majorVersion) );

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
