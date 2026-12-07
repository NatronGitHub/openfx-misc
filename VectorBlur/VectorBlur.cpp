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
 * OFX VectorBlur plugin.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsMultiPlane.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "VectorBlurOFX"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Blur each pixel along its motion vector, to give motion blur to a picture that was rendered without it.\n" \
    "The vectors are two channels of the UV input, in pixels (U: the horizontal move, V: the vertical move); " \
    "the motion layer of a render can be chosen directly. The blur of a pixel is a segment as long as its vector " \
    "times Scale, placed by Offset (-0.5: centred on the pixel).\n" \
    "Gather: each pixel becomes the mean of the Source along the segment of its own vector. It is fast, and " \
    "what the older VectorBlur node of the reference host does (method 'backward').\n" \
    "Scatter: each pixel of the Source is spread along its own vector, and each pixel of the output is the mean " \
    "of what it receives: a moving object blurs over a still background, and a still object stays sharp in " \
    "front of a moving background. It is what the newer VectorBlur node of the reference host does.\n" \
    "The weights were measured on the reference. Along the axis that the vector follows most, each pixel that the " \
    "segment crosses weighs by the length of the segment in it, on the line of the vector, shared between the " \
    "two nearest pixels of the other axis. Gaussian multiplies these weights by a gaussian of the distance " \
    "to the middle of the segment, of deviation Falloff times half the length of the segment."

#define kPluginIdentifier "net.sf.openfx.VectorBlur"
// history:
// 1.0 initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths true // the UV input is asked as float, whatever the Source is
#define kRenderThreadSafety eRenderFullySafe

#define kClipUV "UV"
#define kClipUVHint "The motion vectors, in pixels."

#define kParamChannelU "channelU"
#define kParamChannelULabel "U Channel"
#define kParamChannelUHint "The channel of the UV input that holds the horizontal move, in pixels."

#define kParamChannelV "channelV"
#define kParamChannelVLabel "V Channel"
#define kParamChannelVHint "The channel of the UV input that holds the vertical move, in pixels."

#define kParamMethod "method"
#define kParamMethodLabel "Method"
#define kParamMethodHint "How the vectors are used."
#define kParamMethodOptionGather "Gather", "Each pixel is the mean of the Source along its own vector.", "gather"
#define kParamMethodOptionScatter "Scatter", "Each pixel of the Source is spread along its own vector.", "scatter"
enum MethodEnum
{
    eMethodGather = 0,
    eMethodScatter,
};

#define kParamBlurType "blurType"
#define kParamBlurTypeLabel "Blur Type"
#define kParamBlurTypeHint "The weights along the segment."
#define kParamBlurTypeOptionUniform "Uniform", "The same weight all along the segment.", "uniform"
#define kParamBlurTypeOptionGaussian "Gaussian", "More weight in the middle of the segment (see Falloff).", "gaussian"
enum BlurTypeEnum
{
    eBlurTypeUniform = 0,
    eBlurTypeGaussian,
};

#define kParamFalloff "falloff"
#define kParamFalloffLabel "Falloff"
#define kParamFalloffHint "Gaussian: the deviation of the gaussian, in half lengths of the segment."

#define kParamScale "uvScale"
#define kParamScaleLabel "Scale"
#define kParamScaleHint "The vectors are multiplied by this (U by the first value, V by the second): the length of the blur, in vectors."

#define kParamConstant "uvConstant"
#define kParamConstantLabel "Add"
#define kParamConstantHint "A vector added to every vector of the UV input (before Scale), in pixels."

#define kParamOffset "uvOffset"
#define kParamOffsetLabel "Offset"
#define kParamOffsetHint "Where the blur is along the vector: -0.5 centres it on the pixel, 0 starts it at the pixel " \
    "(the pixel is where the move begins), -1 ends it at the pixel."

#define kParamNormalize "normalize"
#define kParamNormalizeLabel "Normalize"
#define kParamNormalizeHint "Scatter: divide each pixel by the weights it received. If unchecked, a pixel that " \
    "receives little gets darker, and one that receives a lot gets brighter."

#define kParamBlackOutside "blackOutside"
#define kParamBlackOutsideLabel "Black Outside"
#define kParamBlackOutsideHint "Gather: outside of the Source the picture is black. If unchecked, as in the reference's node: the " \
    "pixels of the edge of the Source are repeated up to the format, and beyond the format and the Source the picture is " \
    "mirrored (about the middle of the first column and row, and about the far edge of the last ones)."

#define kParamLockBorder "lockBorder"
#define kParamLockBorderLabel "Lock Border"
#define kParamLockBorderHint "Gather: the outermost columns and rows of the Source are only blurred along themselves " \
    "(the part of the vector that crosses the border is ignored), as in the reference's node."

#ifdef OFX_EXTENSIONS_NATRON
#define kParamProcessR kNatronOfxParamProcessR
#define kParamProcessRLabel kNatronOfxParamProcessRLabel
#define kParamProcessRHint kNatronOfxParamProcessRHint
#define kParamProcessG kNatronOfxParamProcessG
#define kParamProcessGLabel kNatronOfxParamProcessGLabel
#define kParamProcessGHint kNatronOfxParamProcessGHint
#define kParamProcessB kNatronOfxParamProcessB
#define kParamProcessBLabel kNatronOfxParamProcessBLabel
#define kParamProcessBHint kNatronOfxParamProcessBHint
#define kParamProcessA kNatronOfxParamProcessA
#define kParamProcessALabel kNatronOfxParamProcessALabel
#define kParamProcessAHint kNatronOfxParamProcessAHint
#else
#define kParamProcessR      "processR"
#define kParamProcessRLabel "R"
#define kParamProcessRHint  "Process red component."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G"
#define kParamProcessGHint  "Process green component."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B"
#define kParamProcessBHint  "Process blue component."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A"
#define kParamProcessAHint  "Process alpha component."
#endif

static bool gIsMultiPlaneV1;
static bool gIsMultiPlaneV2;

// one weighted pixel of the blur of a vector, relative to the pixel of the vector
struct VectorTap
{
    int dx, dy;
    double w;
};

// the settings shared by all pixels
struct VectorBlurSettings
{
    double scaleX, scaleY; // includes the render scale and the pixel aspect ratio
    double constantX, constantY;
    double offset;
    bool scatter;
    bool gaussian;
    double falloff;
    bool normalize;
    bool blackOutside;
    bool lockBorder;
    int reach; // no tap is further than this along an axis

    VectorBlurSettings()
        : scaleX(1.), scaleY(1.), constantX(0.), constantY(0.), offset(-0.5), scatter(false), gaussian(false)
        , falloff(0.33), normalize(true), blackOutside(false), lockBorder(false), reach(1)
    {
    }

    // where the segment of the vector (u, v) starts and ends, in vectors, from the pixel: Gather reads there,
    // Scatter writes there
    double start() const { return scatter ? offset : -(offset + 1.); }

    // the pixels of the segment of the vector (u, v) (already scaled), with weights that sum to 1
    void taps(double u,
              double v,
              std::vector<VectorTap>& out) const
    {
        out.clear();
        // a is the axis that the vector follows most (m0..m1 along it), the other one changes by slope
        const bool alongX = !(std::abs(u) < std::abs(v));
        const double along = alongX ? u : v;
        const double slope = (along != 0.) ? (alongX ? v : u) / along : 0.;
        const double e0 = start() * along;
        const double e1 = (start() + 1.) * along;
        double m0 = (std::max)( (std::min)(e0, e1), (double)-reach );
        double m1 = (std::min)( (std::max)(e0, e1), (double)reach );
        if ( !scatter && (m1 - m0 < 1.) ) {
            // Gather (measured on the tests/nuke reference): a segment shorter than one pixel is read as one
            // pixel long, about its middle
            const double middle = 0.5 * (m0 + m1);
            m0 = middle - 0.5;
            m1 = middle + 0.5;
        }
        const double length = m1 - m0;
        double sum = 0.;
        if (length > 1e-9) {
            const double c = 0.5 * (m0 + m1);
            const double cOther = slope * c;
            const double sigma = falloff * 0.5 * length * std::sqrt(1. + slope * slope);
            const double g = (gaussian && sigma > 1e-9) ? -0.5 / (sigma * sigma) : 0.;
            const bool point = gaussian && !(sigma > 1e-9);
            const int k0 = (int)std::floor(m0 + 0.5);
            const int k1 = (int)std::ceil(m1 - 0.5);
            // the length of the segment in the pixel k of the axis
            auto coverOf = [m0, m1](int k) -> double {
                return (std::min)(m1, k + 0.5) - (std::max)(m0, k - 0.5);
            };
            // Gather (measured on the tests/nuke reference): when the segment is on two pixels of the axis, or on
            // three with more of it in the first one than in the last one, the first pixel weighs as a whole one
            int kFirst = k0;
            int kLast = k1;
            while ( (kFirst < kLast) && !(coverOf(kFirst) > 1e-9) ) {
                ++kFirst;
            }
            while ( (kLast > kFirst) && !(coverOf(kLast) > 1e-9) ) {
                --kLast;
            }
            const bool firstWhole = !scatter && ( (kLast - kFirst == 1) ||
                                                  ( (kLast - kFirst == 2) && (coverOf(kFirst) > coverOf(kLast)) ) );
            for (int k = k0; k <= k1 && !point; ++k) {
                const double cover = (firstWhole && k == kFirst) ? 1. : coverOf(k);
                if ( !(cover > 0.) ) {
                    continue;
                }
                const double other = slope * k;
                const double j0 = std::floor(other);
                const double f = other - j0;
                for (int i = 0; i < 2; ++i) {
                    double w = cover * (i == 0 ? 1. - f : f);
                    if ( !(w > 0.) ) {
                        continue;
                    }
                    const double j = j0 + i;
                    if (gaussian) {
                        w *= std::exp( g * ( (k - c) * (k - c) + (j - cOther) * (j - cOther) ) );
                    }
                    const VectorTap t = { alongX ? k : (int)j, alongX ? (int)j : k, w };
                    out.push_back(t);
                    sum += w;
                }
            }
        }
        if ( !(sum > 0.) ) {
            out.clear();
            const VectorTap t = {0, 0, 1.};
            out.push_back(t);

            return;
        }
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i].w /= sum;
        }
    }
};

// one of the two channels of the vectors
struct VectorChannel
{
    const Image* img;
    int index;
    double constant; // without an image

    VectorChannel() : img(NULL), index(0), constant(0.) {}

    // the value at (x, y), at any depth (a host without multiple clip depths gives the UV input the depth
    // of the Source): integer depths are normalised to [0, 1], as OFX images are
    double get(int x,
               int y) const
    {
        if (!img) {
            return constant;
        }
        const void* p = img->getPixelAddress(x, y);
        if (!p) {
            return 0.;
        }
        switch ( img->getPixelDepth() ) {
        case eBitDepthUByte:
            return ( (const unsigned char*)p )[index] / 255.;
        case eBitDepthUShort:
            return ( (const unsigned short*)p )[index] / 65535.;
        case eBitDepthFloat:
            return ( (const float*)p )[index];
        default:
            return 0.;
        }
    }
};

class VectorBlurProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    VectorChannel _u, _v;
    VectorBlurSettings _s;
    bool _process[4];
    OfxRectI _srcRod; // the region of definition of the Source, in pixels (the image may be a part of it)
    OfxRectI _mirror; // the Source and the format: Gather mirrors the picture beyond

public:
    VectorBlurProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
    {
        _srcRod.x1 = _srcRod.y1 = _srcRod.x2 = _srcRod.y2 = 0;
        _mirror = _srcRod;
        std::fill(_process, _process + 4, true);
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert) { _maskImg = v; _maskInvert = maskInvert; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const VectorChannel& u,
                   const VectorChannel& v,
                   const VectorBlurSettings& s,
                   double mix)
    {
        _u = u;
        _v = v;
        _s = s;
        _mix = mix;
    }

    void setProcess(bool r,
                    bool g,
                    bool b,
                    bool a)
    {
        _process[0] = r;
        _process[1] = g;
        _process[2] = b;
        _process[3] = a;
    }

    void setSrcRod(const OfxRectI& rod,
                   const OfxRectI& mirror)
    {
        _srcRod = rod;
        _mirror = mirror;
    }

protected:
    // the vector of a pixel, in pixels of the image being rendered
    void vector(int x,
                int y,
                double* u,
                double* v) const
    {
        *u = (_u.get(x, y) + _s.constantX) * _s.scaleX;
        *v = (_v.get(x, y) + _s.constantY) * _s.scaleY;
        if ( !std::isfinite(*u) || !std::isfinite(*v) ) {
            *u = *v = 0.;
        }
    }
};

template <class PIX, int nComponents, int maxValue>
class VectorBlurProcessor
    : public VectorBlurProcessorBase
{
public:
    VectorBlurProcessor(ImageEffect &instance)
        : VectorBlurProcessorBase(instance)
    {
    }

private:
    // the components that are not processed are those of the Source (alpha is the only one of an Alpha image)
    void keepUnprocessed(int x,
                         int y,
                         PIX* dstPix) const
    {
        for (int c = 0; c < nComponents; ++c) {
            if (!_process[nComponents == 1 ? 3 : c]) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                dstPix[c] = srcPix ? srcPix[c] : PIX();
            }
        }
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        OfxRectI bounds = {0, 0, 0, 0};
        if (_srcImg) {
            bounds = _srcImg->getBounds();
        }
        if ( !_srcImg || (bounds.x2 <= bounds.x1) || (bounds.y2 <= bounds.y1) ) {
            float black[nComponents];
            std::fill(black, black + nComponents, 0.f);
            for (int y = procWindow.y1; y < procWindow.y2; y++) {
                PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
                for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                    ofxsMaskMix<PIX, nComponents, maxValue, true>(black, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
                }
            }

            return;
        }
        if (_s.scatter) {
            scatter(procWindow, bounds);
        } else {
            gather(procWindow);
        }
    }

    void gather(const OfxRectI& procWindow)
    {
        const OfxRectI& rod = _srcRod;
        std::vector<VectorTap> taps;
        float tmpPix[nComponents];
        double acc[nComponents];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                double u, v;
                vector(x, y, &u, &v);
                if (_s.lockBorder) {
                    // a pixel of the border is only blurred along it (measured on the tests/nuke reference)
                    if ( (x <= rod.x1) || (rod.x2 - 1 <= x) ) {
                        u = 0.;
                    }
                    if ( (y <= rod.y1) || (rod.y2 - 1 <= y) ) {
                        v = 0.;
                    }
                }
                _s.taps(u, v, taps);
                std::fill(acc, acc + nComponents, 0.);
                for (std::size_t i = 0; i < taps.size(); ++i) {
                    int sx = x + taps[i].dx;
                    int sy = y + taps[i].dy;
                    if ( (sx < rod.x1) || (rod.x2 <= sx) || (sy < rod.y1) || (rod.y2 <= sy) ) {
                        if (_s.blackOutside) {
                            continue;
                        }
                        // Measured on the tests/nuke reference: beyond the format and the Source, mirrored about the middle of
                        // the first pixel, and about the far edge of the last one (further than one reflection:
                        // the edge); then outside of the Source, its nearest pixel
                        const OfxRectI& m = _mirror;
                        if (sx < m.x1) {
                            sx = 2 * m.x1 - sx;
                        } else if (m.x2 <= sx) {
                            sx = 2 * m.x2 - 1 - sx;
                        }
                        if (sy < m.y1) {
                            sy = 2 * m.y1 - sy;
                        } else if (m.y2 <= sy) {
                            sy = 2 * m.y2 - 1 - sy;
                        }
                        sx = (std::max)( rod.x1, (std::min)(sx, rod.x2 - 1) );
                        sy = (std::max)( rod.y1, (std::min)(sy, rod.y2 - 1) );
                    }
                    const PIX *p = (const PIX *)_srcImg->getPixelAddress(sx, sy);
                    if (p) {
                        for (int c = 0; c < nComponents; ++c) {
                            acc[c] += taps[i].w * p[c];
                        }
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = (float)acc[c];
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
                keepUnprocessed(x, y, dstPix);
            }
        }
    }

    void scatter(const OfxRectI& procWindow,
                 const OfxRectI& bounds)
    {
        const int width = procWindow.x2 - procWindow.x1;
        const int height = procWindow.y2 - procWindow.y1;
        const int n = nComponents + 1; // the components, then the weights
        std::vector<double> acc( (std::size_t)width * height * n, 0. );
        std::vector<VectorTap> taps;
        const double t0 = _s.start();
        const double t1 = t0 + 1.;
        for (int y = bounds.y1; y < bounds.y2; y++) {
            if ( _effect.abort() ) {
                return;
            }
            const PIX *srcPix = (const PIX *)_srcImg->getPixelAddress(bounds.x1, y);
            if (!srcPix) {
                continue;
            }
            for (int x = bounds.x1; x < bounds.x2; x++, srcPix += nComponents) {
                double u, v;
                vector(x, y, &u, &v);
                // does the segment of this pixel reach the window? (one pixel more: the other axis is shared
                // between two pixels)
                const double ax = (std::max)( (double)-_s.reach, (std::min)(t0 * u, t1 * u) );
                const double bx = (std::min)( (double)_s.reach, (std::max)(t0 * u, t1 * u) );
                const double ay = (std::max)( (double)-_s.reach, (std::min)(t0 * v, t1 * v) );
                const double by = (std::min)( (double)_s.reach, (std::max)(t0 * v, t1 * v) );
                if ( (x + bx + 2 < procWindow.x1) || (x + ax - 2 >= procWindow.x2) ||
                     (y + by + 2 < procWindow.y1) || (y + ay - 2 >= procWindow.y2) ) {
                    continue;
                }
                _s.taps(u, v, taps);
                for (std::size_t i = 0; i < taps.size(); ++i) {
                    const int dx = x + taps[i].dx - procWindow.x1;
                    const int dy = y + taps[i].dy - procWindow.y1;
                    if ( (dx < 0) || (width <= dx) || (dy < 0) || (height <= dy) ) {
                        continue;
                    }
                    double* a = &acc[( (std::size_t)dy * width + dx ) * n];
                    for (int c = 0; c < nComponents; ++c) {
                        a[c] += taps[i].w * srcPix[c];
                    }
                    a[nComponents] += taps[i].w;
                }
            }
        }
        float tmpPix[nComponents];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            const double* a = &acc[(std::size_t)(y - procWindow.y1) * width * n];
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents, a += n) {
                const double w = a[nComponents];
                const double div = (_s.normalize && w > 0.) ? 1. / w : 1.;
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = (float)(a[c] * div);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
                keepUnprocessed(x, y, dstPix);
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class VectorBlurPlugin
    : public MultiPlane::MultiPlaneEffect
{
public:

    /** @brief ctor */
    VectorBlurPlugin(OfxImageEffectHandle handle)
        : MultiPlane::MultiPlaneEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _uvClip(NULL)
        , _maskClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert(_dstClip);
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert(_srcClip);
        _uvClip = fetchClip(kClipUV);
        assert(_uvClip);
        _maskClip = fetchClip("Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        _channelU = fetchChoiceParam(kParamChannelU);
        _channelV = fetchChoiceParam(kParamChannelV);
        assert(_channelU && _channelV);
        if (gIsMultiPlaneV2) {
            FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel();
            args.dependsClips.push_back(_uvClip);
            fetchDynamicMultiplaneChoiceParameter(kParamChannelU, args);
            fetchDynamicMultiplaneChoiceParameter(kParamChannelV, args);
            onAllParametersFetched();
        }
        _method = fetchChoiceParam(kParamMethod);
        _blurType = fetchChoiceParam(kParamBlurType);
        _falloff = fetchDoubleParam(kParamFalloff);
        _scale = fetchDouble2DParam(kParamScale);
        _constant = fetchDouble2DParam(kParamConstant);
        _offset = fetchDoubleParam(kParamOffset);
        _normalize = fetchBooleanParam(kParamNormalize);
        _blackOutside = fetchBooleanParam(kParamBlackOutside);
        _lockBorder = fetchBooleanParam(kParamLockBorder);
        assert(_method && _blurType && _falloff && _scale && _constant && _offset && _normalize && _blackOutside && _lockBorder);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        assert(_mix && _maskInvert);
        updateEnabled();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
#ifdef OFX_EXTENSIONS_NUKE
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
#endif

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(VectorBlurProcessorBase &, const RenderArguments &args);

    void updateEnabled()
    {
        const bool scatter = (MethodEnum)_method->getValue() == eMethodScatter;

        _falloff->setEnabled( (BlurTypeEnum)_blurType->getValue() == eBlurTypeGaussian );
        _normalize->setEnabled(scatter);
        _blackOutside->setEnabled(!scatter);
        _lockBorder->setEnabled(!scatter);
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_uvClip;
    Clip *_maskClip;
    BooleanParam *_processR;
    BooleanParam *_processG;
    BooleanParam *_processB;
    BooleanParam *_processA;
    ChoiceParam *_channelU;
    ChoiceParam *_channelV;
    ChoiceParam *_method;
    ChoiceParam *_blurType;
    DoubleParam *_falloff;
    Double2DParam *_scale;
    Double2DParam *_constant;
    DoubleParam *_offset;
    BooleanParam *_normalize;
    BooleanParam *_blackOutside;
    BooleanParam *_lockBorder;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
};

// the images of the UV input, deleted at the end of the render
class VectorImages
{
    std::vector<Image*> _images;

public:
    VectorImages() {}

    ~VectorImages()
    {
        for (std::size_t i = 0; i < _images.size(); ++i) {
            delete _images[i];
        }
    }

    void append(Image* img) { _images.push_back(img); }

    VectorImages(const VectorImages&) = delete;
    VectorImages& operator=(const VectorImages&) = delete;
};

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

/* set up and run a processor */
void
VectorBlurPlugin::setupAndProcess(VectorBlurProcessorBase &processor,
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
        if ( ( src->getPixelDepth() != dstBitDepth) || ( src->getPixelComponents() != dstComponents) ) {
            setPersistentMessage(Message::eMessageError, "", "OFX Host gave an input image with wrong depth or components");
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    // the two channels of the vectors
    VectorImages images;
    VectorChannel channels[2];
    ChoiceParam* const params[2] = {_channelU, _channelV};
    const bool uvConnected = _uvClip && _uvClip->isConnected();
    if (gIsMultiPlaneV2) {
        std::map<std::string, Image*> fetched;
        for (int i = 0; i < 2; ++i) {
            Clip* clip = 0;
            MultiPlane::ImagePlaneDesc plane;
            int index = -1;
            const MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(params[i]->getName(), &clip, &plane, &index);
            if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
                setPersistentMessage(Message::eMessageError, "", "Cannot find the channels of the vectors in the UV input");
                throwSuiteStatusException(kOfxStatFailed);
            }
            if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant1) {
                channels[i].constant = 1.;
            } else if ( (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane) &&
                        (plane.getNumComponents() > 0) && clip && clip->isConnected() ) {
                Image* img = 0;
                std::map<std::string, Image*>::iterator found = fetched.find( plane.getPlaneID() );
                if ( found != fetched.end() ) {
                    img = found->second;
                } else {
#ifdef OFX_EXTENSIONS_NUKE
                    img = clip->fetchImagePlane( time, args.renderView, plane.getPlaneID().c_str() );
#else
                    img = clip->fetchImage(time);
#endif
                    if (img) {
                        fetched[plane.getPlaneID()] = img;
                        images.append(img);
                    }
                }
                if ( img && (index >= 0) && ( index < img->getPixelComponentCount() ) ) {
                    channels[i].img = img;
                    channels[i].index = index;
                }
            }
        }
    } else if (uvConnected) {
        // R, G, B, A, 0, 1 of the UV input
        Image* img = _uvClip->fetchImage(time);
        if (img) {
            images.append(img);
        }
        for (int i = 0; i < 2; ++i) {
            const int option = params[i]->getValueAtTime(time);
            if (option == 5) {
                channels[i].constant = 1.;
            } else if ( img && (option < 4) && ( option < img->getPixelComponentCount() ) ) {
                channels[i].img = img;
                channels[i].index = option;
            }
        }
    }
# ifndef NDEBUG
    for (int i = 0; i < 2; ++i) {
        if (channels[i].img) {
            checkBadRenderScaleOrField(channels[i].img, args);
        }
    }
# endif

    const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
# ifndef NDEBUG
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
# endif
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time) );
    }

    VectorBlurSettings s;
    const OfxPointD scale = _scale->getValueAtTime(time);
    // the vectors are in pixels of the full image, with square pixels
    const double par = (_srcClip && _srcClip->isConnected()) ? _srcClip->getPixelAspectRatio() : 1.;
    s.scaleX = scale.x * args.renderScale.x / (par > 0. ? par : 1.);
    s.scaleY = scale.y * args.renderScale.y;
    const OfxPointD constant = _constant->getValueAtTime(time);
    s.constantX = constant.x;
    s.constantY = constant.y;
    s.offset = _offset->getValueAtTime(time);
    s.scatter = (MethodEnum)_method->getValueAtTime(time) == eMethodScatter;
    s.gaussian = (BlurTypeEnum)_blurType->getValueAtTime(time) == eBlurTypeGaussian;
    s.falloff = (std::max)( 0., _falloff->getValueAtTime(time) );
    s.normalize = _normalize->getValueAtTime(time);
    s.blackOutside = _blackOutside->getValueAtTime(time);
    s.lockBorder = _lockBorder->getValueAtTime(time);
    OfxRectI srcRodPixel = {0, 0, 0, 0};
    if ( src.get() ) {
        const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
        Coords::toPixelEnclosing(srcRod, args.renderScale, par, &srcRodPixel);
        // a segment longer than the picture adds nothing
        s.reach = (std::max)(1, (srcRodPixel.x2 - srcRodPixel.x1) + (srcRodPixel.y2 - srcRodPixel.y1) + 2);
    }
    // the Source and its format
    OfxRectI mirror = srcRodPixel;
#ifdef OFX_EXTENSIONS_NATRON
    if ( src.get() && getImageEffectHostDescription()->isNatron ) {
        OfxRectI format = {0, 0, 0, 0}; // in pixels of the full image
        _srcClip->getFormat(format);
        if ( !Coords::rectIsEmpty(format) ) {
            const OfxRectD formatCanonical = { format.x1 * par, (double)format.y1, format.x2 * par, (double)format.y2 };
            OfxRectI formatPixel;
            Coords::toPixelNearest(formatCanonical, args.renderScale, par, &formatPixel);
            mirror.x1 = (std::min)(mirror.x1, formatPixel.x1);
            mirror.y1 = (std::min)(mirror.y1, formatPixel.y1);
            mirror.x2 = (std::max)(mirror.x2, formatPixel.x2);
            mirror.y2 = (std::max)(mirror.y2, formatPixel.y2);
        }
    }
#endif
    processor.setSrcRod(srcRodPixel, mirror);
    processor.setProcess( _processR->getValueAtTime(time), _processG->getValueAtTime(time),
                          _processB->getValueAtTime(time), _processA->getValueAtTime(time) );
    processor.setValues( channels[0], channels[1], s, _mix->getValueAtTime(time) );
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // VectorBlurPlugin::setupAndProcess

// the internal render function
template <int nComponents>
void
VectorBlurPlugin::renderInternal(const RenderArguments &args,
                                 BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        VectorBlurProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        VectorBlurProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        VectorBlurProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
VectorBlurPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    const int dstComponentCount  = _dstClip->getPixelComponentCount();

    assert( kSupportsMultipleClipPARs   || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    switch (dstComponentCount) {
    case 4:
        renderInternal<4>(args, dstBitDepth);
        break;
    case 3:
        renderInternal<3>(args, dstBitDepth);
        break;
    case 2:
        renderInternal<2>(args, dstBitDepth);
        break;
    case 1:
        renderInternal<1>(args, dstBitDepth);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

bool
VectorBlurPlugin::isIdentity(const IsIdentityArguments &args,
                             Clip * &identityClip,
                             double & /*identityTime*/,
                             int& /*view*/,
                             std::string& /*plane*/)
{
    const double time = args.time;

    const bool processed = _processR->getValueAtTime(time) || _processG->getValueAtTime(time) ||
                           _processB->getValueAtTime(time) || _processA->getValueAtTime(time);
    if ( !processed || !_uvClip || !_uvClip->isConnected() || ( (_scale->getValueAtTime(time).x == 0.) && (_scale->getValueAtTime(time).y == 0.) ) || (_mix->getValueAtTime(time) == 0.) ) {
        identityClip = _srcClip;

        return true;
    }
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

// the vectors are not known before the render: any pixel of the Source may be read (Gather) or may reach the
// region (Scatter, which then also needs all the vectors)
void
VectorBlurPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                       RegionOfInterestSetter &rois)
{
    const double time = args.time;

    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    if ( Coords::rectIsEmpty(srcRod) ) {
        return;
    }
    rois.setRegionOfInterest(*_srcClip, srcRod);
    if ( ( (MethodEnum)_method->getValueAtTime(time) == eMethodScatter ) && _uvClip && _uvClip->isConnected() ) {
        rois.setRegionOfInterest(*_uvClip, srcRod);
    }
}

// the output is where the Source is (as the reference's node without 'grow bbox')
bool
VectorBlurPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                        OfxRectD &rod)
{
    if ( _srcClip && _srcClip->isConnected() ) {
        rod = _srcClip->getRegionOfDefinition(args.time);

        return true;
    }

    return false;
}

void
VectorBlurPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // the output is what the Source is, whatever the UV input is
    if ( _srcClip && _srcClip->isConnected() ) {
        clipPreferences.setClipComponents( *_dstClip, _srcClip->getPixelComponents() );
    }
    // the vectors are best read as float; a host without multiple clip depths gives all the clips one depth
    if ( getImageEffectHostDescription()->supportsMultipleClipDepths ) {
        if ( _srcClip && _srcClip->isConnected() ) {
            clipPreferences.setClipBitDepth( *_dstClip, _srcClip->getPixelDepth() );
        }
        if (_uvClip) {
            clipPreferences.setClipBitDepth(*_uvClip, eBitDepthFloat);
        }
    }
    if (gIsMultiPlaneV2 && _uvClip) {
        MultiPlaneEffect::getClipPreferences(clipPreferences);
    }
}

void
VectorBlurPlugin::changedParam(const InstanceChangedArgs &args,
                               const std::string &paramName)
{
    if ( (paramName == kParamMethod) || (paramName == kParamBlurType) ) {
        updateEnabled();
    }
    if (gIsMultiPlaneV2) {
        MultiPlaneEffect::changedParam(args, paramName);
    }
}

#ifdef OFX_EXTENSIONS_NUKE
OfxStatus
VectorBlurPlugin::getClipComponents(const ClipComponentsArguments& args,
                                    ClipComponentsSetter& clipComponents)
{
    assert(gIsMultiPlaneV2);

    OfxStatus stat = kOfxStatReplyDefault;
    if (_uvClip) {
        stat = MultiPlaneEffect::getClipComponents(args, clipComponents);
        clipComponents.setPassThroughClip(_srcClip, args.time, args.view);
    }

    return stat;
}

#endif

mDeclarePluginFactory(VectorBlurPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
VectorBlurPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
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
    desc.setChannelSelector(ePixelComponentNone); // the Source is the colour plane, the vectors have their own selectors
#endif

    gIsMultiPlaneV1 = false;
    gIsMultiPlaneV2 = false;
#if defined(OFX_EXTENSIONS_NUKE)
    gIsMultiPlaneV1 = getImageEffectHostDescription()->isMultiPlanar;
#endif
#if defined(OFX_EXTENSIONS_NUKE) && defined(OFX_EXTENSIONS_NATRON)
    gIsMultiPlaneV2 = getImageEffectHostDescription()->supportsDynamicChoices && gIsMultiPlaneV1;
    if (gIsMultiPlaneV2) {
        // the vectors may be read in any plane of the UV input
        desc.setIsMultiPlanar(true);
    }
#endif
}

void
VectorBlurPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                           ContextEnum /*context*/)
{
#ifdef OFX_EXTENSIONS_NUKE
    if ( gIsMultiPlaneV2 && !fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true) ) {
        throwHostMissingSuiteException(kFnOfxImageEffectPlaneSuite);
    }
#endif
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *uvClip = desc.defineClip(kClipUV);
    uvClip->setHint(kClipUVHint);
    uvClip->addSupportedComponent(ePixelComponentRGBA);
    uvClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    uvClip->addSupportedComponent(ePixelComponentXY);
#endif
    uvClip->addSupportedComponent(ePixelComponentAlpha);
    uvClip->setTemporalClipAccess(false);
    uvClip->setSupportsTiles(kSupportsTiles);
    uvClip->setOptional(false);
    uvClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    maskClip->setOptional(true);
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    {
        const char* const names[4] = {kParamProcessR, kParamProcessG, kParamProcessB, kParamProcessA};
        const char* const labels[4] = {kParamProcessRLabel, kParamProcessGLabel, kParamProcessBLabel, kParamProcessALabel};
        const char* const hints[4] = {kParamProcessRHint, kParamProcessGHint, kParamProcessBHint, kParamProcessAHint};
        for (int i = 0; i < 4; ++i) {
            BooleanParamDescriptor* param = desc.defineBooleanParam(names[i]);
            param->setLabel(labels[i]);
            param->setHint(hints[i]);
            param->setDefault(true);
#ifdef OFX_EXTENSIONS_NUKE
            if (i < 3) {
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
            }
#endif
            if (page) {
                page->addChild(*param);
            }
        }
    }
    {
        std::vector<std::string> clipsForChannels(1);
        clipsForChannels[0] = kClipUV;
        const char* const names[2] = {kParamChannelU, kParamChannelV};
        const char* const labels[2] = {kParamChannelULabel, kParamChannelVLabel};
        const char* const hints[2] = {kParamChannelUHint, kParamChannelVHint};
        for (int i = 0; i < 2; ++i) {
            ChoiceParamDescriptor* param;
            if (gIsMultiPlaneV2) {
                param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, names[i], labels[i], hints[i]);
            } else {
                param = desc.defineChoiceParam(names[i]);
                param->setLabel(labels[i]);
                param->setHint(hints[i]);
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*onlyColorPlane*/);
                if (page) {
                    page->addChild(*param);
                }
            }
            param->setDefault(i); // red, then green
#ifdef OFX_EXTENSIONS_NUKE
            if (i == 0) {
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
            }
#endif
        }
    }
    {
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamConstant);
        param->setLabel(kParamConstantLabel);
        param->setHint(kParamConstantHint);
        param->setDefault(0., 0.);
        param->setDisplayRange(-100., -100., 100., 100.);
        param->setUseHostNativeOverlayHandle(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamScale);
        param->setLabel(kParamScaleLabel);
        param->setHint(kParamScaleHint);
        param->setDefault(1., 1.);
        param->setDoubleType(eDoubleTypeScale);
        param->setDisplayRange(0., 0., 10., 10.);
        param->setIncrement(0.05);
        param->setUseHostNativeOverlayHandle(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamOffset);
        param->setLabel(kParamOffsetLabel);
        param->setHint(kParamOffsetHint);
        param->setDefault(-0.5);
        param->setDisplayRange(-1., 0.);
        param->setIncrement(0.05);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamMethod);
        param->setLabel(kParamMethodLabel);
        param->setHint(kParamMethodHint);
        assert(param->getNOptions() == (int)eMethodGather);
        param->appendOption(kParamMethodOptionGather);
        assert(param->getNOptions() == (int)eMethodScatter);
        param->appendOption(kParamMethodOptionScatter);
        param->setDefault( (int)eMethodScatter );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamBlurType);
        param->setLabel(kParamBlurTypeLabel);
        param->setHint(kParamBlurTypeHint);
        assert(param->getNOptions() == (int)eBlurTypeUniform);
        param->appendOption(kParamBlurTypeOptionUniform);
        assert(param->getNOptions() == (int)eBlurTypeGaussian);
        param->appendOption(kParamBlurTypeOptionGaussian);
        param->setDefault( (int)eBlurTypeUniform );
        param->setAnimates(false);
#ifdef OFX_EXTENSIONS_NUKE
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamFalloff);
        param->setLabel(kParamFalloffLabel);
        param->setHint(kParamFalloffHint);
        param->setDefault(0.33);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0., 1.);
        param->setIncrement(0.01);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamNormalize);
        param->setLabel(kParamNormalizeLabel);
        param->setHint(kParamNormalizeHint);
        param->setDefault(true);
        param->setAnimates(false);
#ifdef OFX_EXTENSIONS_NUKE
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamBlackOutside);
        param->setLabel(kParamBlackOutsideLabel);
        param->setHint(kParamBlackOutsideHint);
        param->setDefault(false);
        param->setAnimates(false);
#ifdef OFX_EXTENSIONS_NUKE
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamLockBorder);
        param->setLabel(kParamLockBorderLabel);
        param->setHint(kParamLockBorderHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskMixDescribeParams(desc, page);
} // VectorBlurPluginFactory::describeInContext

ImageEffect*
VectorBlurPluginFactory::createInstance(OfxImageEffectHandle handle,
                                        ContextEnum /*context*/)
{
    return new VectorBlurPlugin(handle);
}

static VectorBlurPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
