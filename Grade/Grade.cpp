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
 * OFX Grade plugin.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <limits>
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsNonFinite.h" // roundFromDouble
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"
#include <mutex>

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "GradeOFX"
#define kPluginGrouping "Color"
#define kPluginDescriptionStart "Modify the tonal spread of an image from the white and black points.\n" \
    "It can also match the colors of two images: set Black Point and White Point to the darkest and " \
    "lightest colors of the image to correct, which maps them to 0 and 1, then set Lift (black) and " \
    "Gain (white) to the darkest and lightest colors of the reference image. " \
    "You can also apply multiply/offset/gamma for other color fixing you may need.\n" \
    "Here is the formula used:\n" \
    "A = multiply * (white - black) / (whitepoint - blackpoint)\n" \
    "B = offset + black - A * blackpoint\n" \
    "output = pow(A * input + B, 1 / gamma)"
#define kPluginDescriptionGamma2 ".\n"
#define kPluginDescriptionGamma3 " if A * input + B is below 1,\n" \
    "output = 1 + (A * input + B - 1) / gamma above 1: the curve is continued by its tangent at 1 " \
    "(the Gamma plugin uses the power curve everywhere).\n"
#define kPluginDescriptionEnd \
    "\n" \
    "A special use for Grade is to generate a mask image with soft edges by thresholding an input image. " \
    "Set the \"Black Point\" and \"White Point\" " \
    "to values just below and just above the threshold, and check the \"Clamp Black\" and \"Clamp " \
    "White\" options. If a binary mask containing only 0 and 1 is preferred, the Clamp plugin can be " \
    "used instead."
#define kPluginIdentifier "net.sf.openfx.GradePlugin"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: an infinite input with Multiply 0 (or White Point = Black Point) gives the offset, not NaN, and
//              gamma <= 0 keeps a NaN input (it gave +inf) (#661);
//              Normalize with no analyzed pixel leaves the black and white points unchanged;
//              NaN/inf-safe premultiply (SupportExt #73, #79)
// version 3.0: above 1, the gamma curve is continued by its tangent at 1 (output = 1 + (x - 1) / gamma), as in
//              the tests/nuke reference; equal Black and White Points grade with a range of 1e-4 (version 2: a
//              slope of 0); a Gamma of 0 or below leaves the values up to 1 unchanged (version 2: 0 below 1).
//              Version 2 (obsolete, same code) keeps the power curve above 1, so that existing projects render the same.
//              The (Un)premult rule of the reference host (SupportExt #414): with (Un)premult on, alpha is left
//              unprocessed even if A is checked (A is then disabled), and the colour is multiplied back by the input
//              alpha: black where it is 0 or less, processed as it is where it is 1 or more.
// #271, in the current minor versions: a Fringe checkbox on the mask (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult (off by default)
//      divides and re-multiplies by 1 - alpha
// in version 3.0 (not released yet, #557): the weight of the mask (after Invert Mask and Fringe) times Mix is
//      clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the effect
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kVersionMaskClamp 3 // the first major version whose mask weight (mask x Mix) is clamped to [0, 1] (#557)
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kVersionPremultReference 3 // the first major version with PremultRuleEnum::ePremultRuleReference

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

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
#define kParamProcessRHint  "Process red channel."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G"
#define kParamProcessGHint  "Process green channel."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B"
#define kParamProcessBHint  "Process blue channel."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A"
#define kParamProcessAHint  "Process alpha channel."
#endif

#define kParamBlackPoint "blackPoint"
#define kParamBlackPointLabel "Black Point"
#define kParamBlackPointHint "Set the color of the darkest pixels in the image."

#define kParamWhitePoint "whitePoint"
#define kParamWhitePointLabel "White Point"
#define kParamWhitePointHint "Set the color of the brightest pixels in the image."

#define kParamBlack "black"
#define kParamBlackLabel "Lift"
#define kParamBlackHint "Colors corresponding to the blackpoint are set to this value."

#define kParamWhite "white"
#define kParamWhiteLabel "Gain"
#define kParamWhiteHint "Colors corresponding to the whitepoint are set to this value."

#define kParamMultiply "multiply"
#define kParamMultiplyLabel "Multiply"
#define kParamMultiplyHint "Multiplies the result by this value."

#define kParamOffset "offset"
#define kParamOffsetLabel "Offset"
#define kParamOffsetHint "Adds this value to the result (this applies to black and white)."

#define kParamGamma "gamma"
#define kParamGammaLabel "Gamma"
#define kParamGammaHint "Final gamma correction. Negative values are not affected by gamma."

#define kParamReverse "reverse"
#define kParamReverseLabel "Reverse"
#define kParamReverseHint "Apply the inverse correction.  Useful to apply the inverse of a Grade downstream: copy-and-paste or clone the upstream node, and invert the downstream one."

#define kParamClampBlack "clampBlack"
#define kParamClampBlackLabel "Clamp Black"
#define kParamClampBlackHint "All colors below 0 on output are set to 0."

#define kParamClampWhite "clampWhite"
#define kParamClampWhiteLabel "Clamp White"
#define kParamClampWhiteHint "All colors above 1 on output are set to 1."

#define kParamNormalize "normalize"
#define kParamNormalizeLabel "Normalize", "Normalize the image by setting the white point and black point from the minimum and maximum values of the input."


struct RGBAValues
{
    double r, g, b, a;
    RGBAValues(double v) : r(v), g(v), b(v), a(v) {}

    RGBAValues() : r(0), g(0), b(0), a(0) {}
};

struct Results
{
    Results()
    : valid(false)
    , min(DBL_MAX) // finite sentinels: -ffinite-math-only makes infinities undefined
    , max(-DBL_MAX)
    //, mean(0.)
    //, sdev( std::numeric_limits<double>::infinity() )
    //, skewness( std::numeric_limits<double>::infinity() )
    //, kurtosis( std::numeric_limits<double>::infinity() )
    //, maxVal( -std::numeric_limits<double>::infinity() )
    //, minVal( std::numeric_limits<double>::infinity() )
    {
        //maxPos.x = maxPos.y = minPos.x = minPos.y = 0.;
    }

    bool valid; // false if no pixel was analyzed: min and max are then DBL_MAX and -DBL_MAX
    RGBAValues min;
    RGBAValues max;
    //RGBAValues mean;
    //RGBAValues sdev;
    //RGBAValues skewness;
    //RGBAValues kurtosis;
    //OfxPointD maxPos; // luma only
    //RGBAValues maxVal; // luma only
    //OfxPointD minPos; // luma only
    //RGBAValues minVal; // luma only
};

class ImageStatisticsProcessorBase
: public ImageProcessor
{
protected:
    std::mutex _mutex; //< this is used so we can multi-thread the analysis and protect the shared results
    unsigned long _count;

public:
    ImageStatisticsProcessorBase(ImageEffect &instance)
    : ImageProcessor(instance)
    , _mutex()
    , _count(0)
    {
    }

    virtual ~ImageStatisticsProcessorBase()
    {
    }

    virtual void setPrevResults(double time, const Results &results) = 0;
    virtual void getResults(Results *results) = 0;

protected:

    template<class PIX, int nComponents, int maxValue>
    void toRGBA(const PIX *p,
                RGBAValues* rgba)
    {
        if (nComponents == 4) {
            rgba->r = p[0] / (double)maxValue;
            rgba->g = p[1] / (double)maxValue;
            rgba->b = p[2] / (double)maxValue;
            rgba->a = p[3] / (double)maxValue;
        } else if (nComponents == 3) {
            rgba->r = p[0] / (double)maxValue;
            rgba->g = p[1] / (double)maxValue;
            rgba->b = p[2] / (double)maxValue;
            rgba->a = 0;
        } else if (nComponents == 2) {
            rgba->r = p[0] / (double)maxValue;
            rgba->g = p[1] / (double)maxValue;
            rgba->b = 0;
            rgba->a = 0;
        } else if (nComponents == 1) {
            rgba->r = 0;
            rgba->g = 0;
            rgba->b = 0;
            rgba->a = p[0] / (double)maxValue;
        } else {
            rgba->r = 0;
            rgba->g = 0;
            rgba->b = 0;
            rgba->a = 0;
        }
    }
};


template <class PIX, int nComponents, int maxValue>
class ImageMinMaxProcessor
: public ImageStatisticsProcessorBase
{
private:
    double _min[nComponents];
    double _max[nComponents];

public:
    ImageMinMaxProcessor(ImageEffect &instance)
    : ImageStatisticsProcessorBase(instance)
    {
        std::fill( _min, _min + nComponents, +DBL_MAX );
        std::fill( _max, _max + nComponents, -DBL_MAX );
    }

    ~ImageMinMaxProcessor()
    {
    }

    void setPrevResults(double /* time */,
                        const Results & /*results*/) OVERRIDE FINAL {}

    void getResults(Results *results) OVERRIDE FINAL
    {
        if (_count > 0) {
            toRGBA<double, nComponents, 1>(_min, &results->min);
            toRGBA<double, nComponents, 1>(_max, &results->max);
            results->valid = true;
        }
    }

private:

    void addResults(double min[nComponents],
                    double max[nComponents],
                    unsigned long count)
    {
        std::lock_guard<std::mutex> l(_mutex);
        for (int c = 0; c < nComponents; ++c) {
            _min[c] = (std::min)(_min[c], min[c]);
            _max[c] = (std::max)(_max[c], max[c]);
        }
        _count += count;
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        double min[nComponents], max[nComponents];

        std::fill( min, min + nComponents, +DBL_MAX );
        std::fill( max, max + nComponents, -DBL_MAX );
        unsigned long count = 0;

        assert(_dstImg->getBounds().x1 <= procWindow.x1 && procWindow.x2 <= _dstImg->getBounds().x2 &&
               _dstImg->getBounds().y1 <= procWindow.y1 && procWindow.y2 <= _dstImg->getBounds().y2);
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                for (int c = 0; c < nComponents; ++c) {
                    double v = *dstPix / (double)maxValue; // normalize integer images to [0,1]
                    min[c] = (std::min)(min[c], v);
                    max[c] = (std::max)(max[c], v);
                    ++dstPix;
                }
            }
            count += procWindow.x2 - procWindow.x1;
        }

        addResults(min, max, count);
    }
};

class GradeProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _premult;
    int _premultChannel;
    bool _premultInvert; // (un)premult by 1 - alpha (ofxsPremult)
    PremultRuleEnum _premultRule; // the (un)premult rule (ofxsMaskMix.h)
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe; // apply the effect only at the edge of the mask (ofxsMaskFringe)
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)
    bool _processR, _processG, _processB, _processA;

public:

    GradeProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
        , _processR(false)
        , _processG(false)
        , _processB(false)
        , _processA(false)
        , _gammaLinearAbove1(true)
        , _reverse(false)
        , _clampBlack(true)
        , _clampWhite(false)
    {
    }

    void setSrcImg(const Image *v) {_srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }


    void setPremultInvert(bool v) { _premultInvert = v; }

    void setPremultRule(PremultRuleEnum v) { _premultRule = v; }

    void setMaskClamp(MaskClampEnum v) { _maskClamp = v; }

    void doMasking(bool v) {_doMasking = v; }

    void setValues(const RGBAValues& blackPoint,
                   const RGBAValues& whitePoint,
                   const RGBAValues& black,
                   const RGBAValues& white,
                   const RGBAValues& multiply,
                   const RGBAValues& offset,
                   const RGBAValues& gamma,
                   bool gammaLinearAbove1,
                   bool reverse,
                   bool clampBlack,
                   bool clampWhite,
                   bool premult,
                   int premultChannel,
                   double mix,
                   bool processR,
                   bool processG,
                   bool processB,
                   bool processA)
    {
        _blackPoint = blackPoint;
        _whitePoint = whitePoint;
        _black = black;
        _white = white;
        _multiply = multiply;
        _offset = offset;
        _gamma = gamma;
        _gammaLinearAbove1 = gammaLinearAbove1;
        _reverse = reverse;
        _clampBlack = clampBlack;
        _clampWhite = clampWhite;
        _premult = premult;
        _premultChannel = premultChannel;
        _mix = mix;
        _processR = processR;
        _processG = processG;
        _processB = processB;
        _processA = processA;
    }

    // White Point - Black Point. When they are equal, version 3 uses a range of 1e-4 (a step of slope 1e4 at
    // the point); version 2 used a slope of 0.
    static double pointRange(double wp,
                             double bp,
                             bool version3)
    {
        double d = wp - bp;

        return (d == 0. && version3) ? 1e-4 : d;
    }

    void grade(double* v,
               double wp,
               double bp,
               double white,
               double black,
               double mutiply,
               double offset,
               double gamma,
               bool gammaLinearAbove1)
    {
        double d = pointRange(wp, bp, gammaLinearAbove1);
        double A = d != 0 ? mutiply * (white - black) / d : 0;
        double B = offset + black - A * bp;

        const double x = *v;
        // the linear part; A = 0 with an infinite input would be 0 inf = NaN: its limit is B
        A = (A == 0. && std::isinf(x)) ? B : (A * x) + B;
        if ( (gamma <= 0) && gammaLinearAbove1 ) {
            // version 3: the values up to 1 are unchanged (NaN too), and above 1 the slope 1 / gamma of the tangent
            // is infinite: +inf (premultiply and mix keep it without NaN)
            *v = ( (A <= 1.) || std::isnan(A) ) ? A : HUGE_VAL;

            return;
        }
        if (gamma <= 0) {
            // the limit of pow(A, 1/gamma) when gamma -> 0+ (also when gamma is negative, as before);
            // +inf above 1 (premultiply and mix keep it without NaN)
            if (A < 1.) {
                *v = 0.;
            } else if (A == 1.) {
                *v = 1.;
            } else if (A > 1.) {
                *v = HUGE_VAL;
            } else {
                *v = A; // NaN stays NaN
            }

            return;
        }
        if (gamma == 1.) {
            *v = A;
        } else if (A <= 0) {
            *v = A; // pow would produce NaNs in that case (in the tests/nuke reference, negative values produce v on output in Grade and Gamma)
        } else {
            double invgamma = 1. / gamma;
            // a small gamma may overflow (to +inf, or to a double above the float range, which is
            // +inf as a float), as gamma <= 0 above; neither formula is NaN for A > 0
            if (gammaLinearAbove1 && A > 1.) {
                // version 3: the tangent of the power curve at 1, as in the tests/nuke reference
                *v = 1. + (A - 1.) * invgamma;
            } else {
                *v = std::pow(A, invgamma);
            }
        }
    }

    void invgrade(double* v,
                  double wp,
                  double bp,
                  double white,
                  double black,
                  double mutiply,
                  double offset,
                  double gamma,
                  bool gammaLinearAbove1)
    {
        if ( (gamma <= 0) && gammaLinearAbove1 ) {
            // version 3: the inverse of grade() (up to 1 unchanged, above 1 the largest float): above 1, 1
            *v = (std::min)(*v, 1.);
        } else if (gamma != 1. && *v > 0) {
            if (gammaLinearAbove1 && gamma > 0 && *v > 1.) {
                // version 3: the inverse of the straight line that grade() uses above 1
                *v = 1. + (*v - 1.) * gamma;
            } else {
                *v = std::pow(*v, gamma);
            }
        }

        double d = pointRange(wp, bp, gammaLinearAbove1);
        double A = d != 0 ? mutiply * (white - black) / d : 0;
        double B = offset + black - A * bp;

        *v = *v - B;
        if (A != 0) {
            *v /= A;
        }
        // pow may overflow to +inf with a large (or negative) gamma, and the division with a tiny A:
        // the result is +-inf, never NaN (A and B are finite, A is not 0)
     }

    template<bool processR, bool processG, bool processB, bool processA>
    void grade(double *r,
               double *g,
               double *b,
               double *a)
    {
        if (processR) {
            grade(r, _whitePoint.r, _blackPoint.r, _white.r, _black.r, _multiply.r, _offset.r, _gamma.r, _gammaLinearAbove1);
        }
        if (processG) {
            grade(g, _whitePoint.g, _blackPoint.g, _white.g, _black.g, _multiply.g, _offset.g, _gamma.g, _gammaLinearAbove1);
        }
        if (processB) {
            grade(b, _whitePoint.b, _blackPoint.b, _white.b, _black.b, _multiply.b, _offset.b, _gamma.b, _gammaLinearAbove1);
        }
        if (processA) {
            grade(a, _whitePoint.a, _blackPoint.a, _white.a, _black.a, _multiply.a, _offset.a, _gamma.a, _gammaLinearAbove1);
        }
    }

    template<bool processR, bool processG, bool processB, bool processA>
    void invgrade(double *r,
                  double *g,
                  double *b,
                  double *a)
    {
        if (processR) {
            invgrade(r, _whitePoint.r, _blackPoint.r, _white.r, _black.r, _multiply.r, _offset.r, _gamma.r, _gammaLinearAbove1);
        }
        if (processG) {
            invgrade(g, _whitePoint.g, _blackPoint.g, _white.g, _black.g, _multiply.g, _offset.g, _gamma.g, _gammaLinearAbove1);
        }
        if (processB) {
            invgrade(b, _whitePoint.b, _blackPoint.b, _white.b, _black.b, _multiply.b, _offset.b, _gamma.b, _gammaLinearAbove1);
        }
        if (processA) {
            invgrade(a, _whitePoint.a, _blackPoint.a, _white.a, _black.a, _multiply.a, _offset.a, _gamma.a, _gammaLinearAbove1);
        }
    }

    template<bool processR, bool processG, bool processB, bool processA>
    void clamp(double *r,
               double *g,
               double *b,
               double *a)
    {
        if (_clampBlack) {
            if (processR) {
                *r = (std::max)(0., *r);
            }
            if (processG) {
                *g = (std::max)(0., *g);
            }
            if (processB) {
                *b = (std::max)(0., *b);
            }
            if (processA) {
                *a = (std::max)(0., *a);
            }
        }
        if (_clampWhite) {
            if (processR) {
                *r = (std::min)(1., *r);
            }
            if (processG) {
                *g = (std::min)(1., *g);
            }
            if (processB) {
                *b = (std::min)(1., *b);
            }
            if (processA) {
                *a = (std::min)(1., *a);
            }
        }
    }

    bool reverse() const { return _reverse; }

private:
    RGBAValues _blackPoint;
    RGBAValues _whitePoint;
    RGBAValues _black;
    RGBAValues _white;
    RGBAValues _multiply;
    RGBAValues _offset;
    RGBAValues _gamma;
    bool _gammaLinearAbove1; // true from version 3 (also: equal points use a range of 1e-4)
    bool _reverse;
    bool _clampBlack;
    bool _clampWhite;
};


template <class PIX, int nComponents, int maxValue>
class GradeProcessor
    : public GradeProcessorBase
{
public:
    GradeProcessor(ImageEffect &instance)
        : GradeProcessorBase(instance)
    {
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        ofxsProcessRGBA<nComponents>(*this, _processR, _processG, _processB, _processA, procWindow, rs);
    } // multiThreadProcessImages

public:
    // called by ofxsProcessRGBA()
    template<bool processR, bool processG, bool processB, bool processA>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        assert( (!processR && !processG && !processB) || (nComponents == 3 || nComponents == 4) );
        assert( !processA || (nComponents == 1 || nComponents == 4) );
        assert(nComponents == 3 || nComponents == 4);
        assert(_dstImg);
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        if ( reverse() ) {
            for (int y = procWindow.y1; y < procWindow.y2; y++) {
                if ( _effect.abort() ) {
                    break;
                }

                PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

                for (int x = procWindow.x1; x < procWindow.x2; x++) {
                    const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                    ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert, _premultRule);
                    double t_r = unpPix[0];
                    double t_g = unpPix[1];
                    double t_b = unpPix[2];
                    double t_a = unpPix[3];
                    invgrade<processR, processG, processB, processA>(&t_r, &t_g, &t_b, &t_a);
                    clamp<processR, processG, processB, processA>(&t_r, &t_g, &t_b, &t_a);
                    tmpPix[0] = roundFromDouble<float>(t_r); // +-inf beyond the float range
                    tmpPix[1] = roundFromDouble<float>(t_g);
                    tmpPix[2] = roundFromDouble<float>(t_b);
                    tmpPix[3] = roundFromDouble<float>(t_a);
                    ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                            _maskClamp, MixClampEnum::eMixClamp, _premultRule);
                    // increment the dst pixel
                    dstPix += nComponents;
                }
            }

            return;
        }
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert, _premultRule);
                double t_r = unpPix[0];
                double t_g = unpPix[1];
                double t_b = unpPix[2];
                double t_a = unpPix[3];
                grade<processR, processG, processB, processA>(&t_r, &t_g, &t_b, &t_a);
                clamp<processR, processG, processB, processA>(&t_r, &t_g, &t_b, &t_a);
                tmpPix[0] = roundFromDouble<float>(t_r); // +-inf beyond the float range
                tmpPix[1] = roundFromDouble<float>(t_g);
                tmpPix[2] = roundFromDouble<float>(t_b);
                tmpPix[3] = roundFromDouble<float>(t_a);
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                            _maskClamp, MixClampEnum::eMixClamp, _premultRule);
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    }
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class GradePlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    GradePlugin(OfxImageEffectHandle handle,
                unsigned int majorVersion)
        : ImageEffect(handle)
        , _gammaLinearAbove1(majorVersion >= 3)
        , _premultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) )
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) )
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _processR(NULL)
        , _processG(NULL)
        , _processB(NULL)
        , _processA(NULL)
        , _blackPoint(NULL)
        , _whitePoint(NULL)
        , _black(NULL)
        , _white(NULL)
        , _multiply(NULL)
        , _offset(NULL)
        , _gamma(NULL)
        , _reverse(NULL)
        , _clampBlack(NULL)
        , _clampWhite(NULL)
        , _premult(NULL)
        , _premultChannel(NULL)
        , _premultInvert(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _maskFringe(NULL)
        , _premultChanged(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _blackPoint = fetchRGBAParam(kParamBlackPoint);
        _whitePoint = fetchRGBAParam(kParamWhitePoint);
        _black = fetchRGBAParam(kParamBlack);
        _white = fetchRGBAParam(kParamWhite);
        _multiply = fetchRGBAParam(kParamMultiply);
        _offset = fetchRGBAParam(kParamOffset);
        _gamma = fetchRGBAParam(kParamGamma);
        _reverse = fetchBooleanParam(kParamReverse);
        _clampBlack = fetchBooleanParam(kParamClampBlack);
        _clampWhite = fetchBooleanParam(kParamClampWhite);
        assert(_blackPoint && _whitePoint && _black && _white && _multiply && _offset && _gamma && _reverse && _clampBlack && _clampWhite);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = ( paramExists(kParamPremultInvert) ? fetchBooleanParam(kParamPremultInvert) : NULL );
        assert(_premult && _premultChannel);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = ( paramExists(kParamMaskFringe) ? fetchBooleanParam(kParamMaskFringe) : NULL );
        assert(_mix && _maskInvert);
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);

        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        updateProcessAEnabled();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(GradeProcessorBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    // with ePremultRuleReference and (Un)premult on, alpha is not processed: A is disabled
    bool alphaLeftOut(double time) const
    {
        return (_premultRule == PremultRuleEnum::ePremultRuleReference) && _premult->getValueAtTime(time);
    }

    void updateProcessAEnabled()
    {
        if (_premultRule == PremultRuleEnum::ePremultRuleReference) {
            _processA->setEnabled( !_premult->getValue() );
        }
    }

    /// Set the black and white point from the image minimum/maximum from the given image
    void normalize(const Image* srcImg,
                   const OfxPointD& rs)
    {
        if (!srcImg) {
            return;
        }
        PixelComponentEnum srcComponents  = srcImg->getPixelComponents();
        Results results;
        assert(srcComponents == ePixelComponentAlpha || srcComponents == ePixelComponentRGB || srcComponents == ePixelComponentRGBA);
        if (srcComponents == ePixelComponentAlpha) {
            normalizeComponents<1>(srcImg, rs, &results);
        } else if (srcComponents == ePixelComponentRGBA) {
            normalizeComponents<4>(srcImg, rs, &results);
        } else if (srcComponents == ePixelComponentRGB) {
            normalizeComponents<3>(srcImg, rs, &results);
        } else {
            // coverity[dead_error_line]
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
        if (!results.valid) {
            // no pixel was analyzed (empty image, or aborted): min and max are the sentinels. They
            // used to be +inf and -inf, which gave NaN in the grade formula (A * blackpoint with
            // A = 0 and blackpoint = +inf)
            return;
        }
        EditBlock eb(*this, kParamNormalize);
        _blackPoint->setValue(results.min.r, results.min.g, results.min.b, results.min.a);
        _whitePoint->setValue(results.max.r, results.max.g, results.max.b, results.max.a);
    }

    template <class PIX, int nComponents, int maxValue>
    void normalizeComponentsDepth(const Image* srcImg,
                                  const OfxPointD& rs,
                                  Results* results)
    {
        ImageMinMaxProcessor<PIX, nComponents, maxValue> fred(*this);
        setupAndProcessImageProcessor(fred, srcImg, rs, results);
    }

    template <int nComponents>
    void normalizeComponents(const Image* srcImg,
                             const OfxPointD& rs,
                             Results* results)
    {
        BitDepthEnum srcBitDepth = srcImg->getPixelDepth();

        switch (srcBitDepth) {
            case eBitDepthUByte: {
                normalizeComponentsDepth<unsigned char, nComponents, 255>(srcImg, rs, results);
                break;
            }
            case eBitDepthUShort: {
                normalizeComponentsDepth<unsigned short, nComponents, 65535>(srcImg, rs, results);
                break;
            }
            case eBitDepthFloat: {
                normalizeComponentsDepth<float, nComponents, 1>(srcImg, rs, results);
                break;
            }
            default:
                throwSuiteStatusException(kOfxStatErrUnsupported);
        }
        // if all computed components are equal, set the remaining components
        if (nComponents == 3) {
            if ( (results->min.r == results->min.g) && (results->min.r == results->min.b) ) {
                results->min.a = results->min.r;
            }
            if ( (results->max.r == results->max.g) && (results->max.r == results->max.b) ) {
                results->max.a = results->max.r;
            }
        } else if (nComponents == 2) {
            if (results->min.r == results->min.g) {
                results->min.b = results->min.r;
                results->min.a = results->min.r;
            }
            if (results->max.r == results->max.g) {
                results->max.b = results->max.r;
                results->max.a = results->max.r;
            }
        } else if (nComponents == 1) {
            results->min.r = results->min.g = results->min.b = results->min.a;
            results->max.r = results->max.g = results->max.b = results->max.a;
        }
    }

    void setupAndProcessImageProcessor(ImageStatisticsProcessorBase &processor,
                                       const Image* srcImg,
                                       const OfxPointD& renderScale,
                                       Results *results)
    {
        // set the images
        processor.setDstImg( const_cast<Image*>(srcImg) ); // not a bug: we only set dst

        // set the render window
        processor.setRenderWindow(srcImg->getBounds(), renderScale);

        // Call the base class process member, this will call the derived templated process code
        processor.process();

        if ( !abort() ) {
            processor.getResults(results);
        }
    }
private:
    // do not need to delete these, the ImageEffect is managing them for us
    // version 3: above 1, the gamma curve is continued by its tangent at 1. Version 2: the power curve everywhere.
    const bool _gammaLinearAbove1;
    const PremultRuleEnum _premultRule; // the (un)premult rule of this major version
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    RGBAParam* _blackPoint;
    RGBAParam* _whitePoint;
    RGBAParam* _black;
    RGBAParam* _white;
    RGBAParam* _multiply;
    RGBAParam* _offset;
    RGBAParam* _gamma;
    BooleanParam* _reverse;
    BooleanParam* _clampBlack;
    BooleanParam* _clampWhite;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert; // NULL if there is none (kParamPremultInvert is opt-in)
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe; // NULL if there is none (kParamMaskFringe is opt-in)
    BooleanParam* _premultChanged; // set to true the first time the user connects src
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
GradePlugin::setupAndProcess(GradeProcessorBase &processor,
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
        bool maskInvert;
        _maskInvert->getValueAtTime(time, maskInvert);
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)) );
    }

    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setPremultInvert( (_premultInvert && _premultInvert->getValueAtTime(args.time)) );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    RGBAValues blackPoint, whitePoint, black, white, multiply, offset, gamma;
    _blackPoint->getValueAtTime(time, blackPoint.r, blackPoint.g, blackPoint.b, blackPoint.a);
    _whitePoint->getValueAtTime(time, whitePoint.r, whitePoint.g, whitePoint.b, whitePoint.a);
    _black->getValueAtTime(time, black.r, black.g, black.b, black.a);
    _white->getValueAtTime(time, white.r, white.g, white.b, white.a);
    _multiply->getValueAtTime(time, multiply.r, multiply.g, multiply.b, multiply.a);
    _offset->getValueAtTime(time, offset.r, offset.g, offset.b, offset.a);
    _gamma->getValueAtTime(time, gamma.r, gamma.g, gamma.b, gamma.a);
    bool reverse = _reverse->getValueAtTime(time);
    bool clampBlack, clampWhite;
    _clampBlack->getValueAtTime(time, clampBlack);
    _clampWhite->getValueAtTime(time, clampWhite);
    bool premult;
    int premultChannel;
    _premult->getValueAtTime(time, premult);
    _premultChannel->getValueAtTime(time, premultChannel);
    double mix;
    _mix->getValueAtTime(time, mix);

    bool processR, processG, processB, processA;
    _processR->getValueAtTime(time, processR);
    _processG->getValueAtTime(time, processG);
    _processB->getValueAtTime(time, processB);
    _processA->getValueAtTime(time, processA);
    if ( alphaLeftOut(time) ) {
        processA = false;
    }
    processor.setPremultRule(_premultRule);
    processor.setMaskClamp(_maskClamp);

    processor.setValues(blackPoint, whitePoint, black, white, multiply, offset, gamma, _gammaLinearAbove1,
                        reverse, clampBlack, clampWhite, premult, premultChannel, mix,
                        processR, processG, processB, processA);
    processor.process();
} // GradePlugin::setupAndProcess

// the overridden render function
void
GradePlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(dstComponents == ePixelComponentRGB || dstComponents == ePixelComponentRGBA);
    if (dstComponents == ePixelComponentRGBA) {
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            GradeProcessor<unsigned char, 4, 255> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            GradeProcessor<unsigned short, 4, 65535> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            GradeProcessor<float, 4, 1> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    } else {
        assert(dstComponents == ePixelComponentRGB);
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            GradeProcessor<unsigned char, 3, 255> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthUShort: {
            GradeProcessor<unsigned short, 3, 65535> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        case eBitDepthFloat: {
            GradeProcessor<float, 3, 1> fred(*this);
            setupAndProcess(fred, args);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // GradePlugin::render

bool
GradePlugin::isIdentity(const IsIdentityArguments &args,
                        Clip * &identityClip,
                        double & /*identityTime*/
                        , int& /*view*/, std::string& /*plane*/)
{
    double mix;

    _mix->getValueAtTime(args.time, mix);

    if (ofxsMixClamped(mix, MixClampEnum::eMixClamp) == 0.) {
        identityClip = _srcClip;

        return true;
    }

    {
        bool processR;
        bool processG;
        bool processB;
        bool processA;
        _processR->getValueAtTime(args.time, processR);
        _processG->getValueAtTime(args.time, processG);
        _processB->getValueAtTime(args.time, processB);
        _processA->getValueAtTime(args.time, processA);
        if ( alphaLeftOut(args.time) ) {
            processA = false;
        }
        if (!processR && !processG && !processB && !processA) {
            identityClip = _srcClip;

            return true;
        }
    }

    bool clampBlack, clampWhite;
    _clampBlack->getValueAtTime(args.time, clampBlack);
    _clampWhite->getValueAtTime(args.time, clampWhite);
    if (clampBlack || clampWhite) {
        return false;
    }
    RGBAValues blackPoint, whitePoint, black, white, multiply, offset, gamma;
    _blackPoint->getValueAtTime(args.time, blackPoint.r, blackPoint.g, blackPoint.b, blackPoint.a);
    _whitePoint->getValueAtTime(args.time, whitePoint.r, whitePoint.g, whitePoint.b, whitePoint.a);
    _black->getValueAtTime(args.time, black.r, black.g, black.b, black.a);
    _white->getValueAtTime(args.time, white.r, white.g, white.b, white.a);
    _multiply->getValueAtTime(args.time, multiply.r, multiply.g, multiply.b, multiply.a);
    _offset->getValueAtTime(args.time, offset.r, offset.g, offset.b, offset.a);
    _gamma->getValueAtTime(args.time, gamma.r, gamma.g, gamma.b, gamma.a);
    if ( (blackPoint.r == 0.) && (blackPoint.g == 0.) && (blackPoint.b == 0.) && (blackPoint.a == 0.) &&
         ( whitePoint.r == 1.) && ( whitePoint.g == 1.) && ( whitePoint.b == 1.) && ( whitePoint.a == 1.) &&
         ( black.r == 0.) && ( black.g == 0.) && ( black.b == 0.) && ( black.a == 0.) &&
         ( white.r == 1.) && ( white.g == 1.) && ( white.b == 1.) && ( white.a == 1.) &&
         ( multiply.r == 1.) && ( multiply.g == 1.) && ( multiply.b == 1.) && ( multiply.a == 1.) &&
         ( offset.r == 0.) && ( offset.g == 0.) && ( offset.b == 0.) && ( offset.a == 0.) &&
         ( gamma.r == 1.) && ( gamma.g == 1.) && ( gamma.b == 1.) && ( gamma.a == 1) ) {
        identityClip = _srcClip;

        return true;
    }

    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
} // GradePlugin::isIdentity

void
GradePlugin::changedClip(const InstanceChangedArgs &args,
                         const std::string &clipName)
{
    ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
}

void
GradePlugin::changedParam(const InstanceChangedArgs &args,
                          const std::string &paramName)
{
    if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        _premultChanged->setValue(true);
    }
    if (paramName == kParamPremult) {
        updateProcessAEnabled();
    }
    if (paramName == kParamNormalize) {
        auto_ptr<Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                            _srcClip->fetchImage(args.time) : 0 );
        normalize( src.get(), args.renderScale );
    }
}

mDeclarePluginFactoryVersioned(GradePluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
GradePluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    if (majorVersion < kPluginVersionMajor) {
        // version 2: the power curve above 1 too
        desc.setPluginDescription(kPluginDescriptionStart kPluginDescriptionGamma2 kPluginDescriptionEnd kParamPremultAutoDescription);
        desc.setIsObsolete(true);
    } else {
        desc.setPluginDescription(kPluginDescriptionStart kPluginDescriptionGamma3 kPluginDescriptionEnd kParamPremultAutoDescription);
    }

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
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
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

static
void
defineRGBAScaleParam(ImageEffectDescriptor &desc,
                     const std::string &name,
                     const std::string &label,
                     const std::string &hint,
                     PageParamDescriptor* page,
                     double def,
                     double min,
                     double max)
{
    RGBAParamDescriptor *param = desc.defineRGBAParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def, def, def, def);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
    param->setDisplayRange(min, min, min, min, max, max, max, max);
    if (page) {
        page->addChild(*param);
    }
}

template<unsigned int majorVersion>
void
GradePluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                      ContextEnum context)
{
    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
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
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }


    defineRGBAScaleParam(desc, kParamBlackPoint, kParamBlackPointLabel, kParamBlackPointHint, page, 0., -1., 1.);
    defineRGBAScaleParam(desc, kParamWhitePoint, kParamWhitePointLabel, kParamWhitePointHint, page, 1., 0., 4.);
    defineRGBAScaleParam(desc, kParamBlack, kParamBlackLabel, kParamBlackHint, page, 0., -1., 1.);
    defineRGBAScaleParam(desc, kParamWhite, kParamWhiteLabel, kParamWhiteHint, page, 1., 0., 4.);
    defineRGBAScaleParam(desc, kParamMultiply, kParamMultiplyLabel, kParamMultiplyHint, page, 1., 0., 4.);
    defineRGBAScaleParam(desc, kParamOffset, kParamOffsetLabel, kParamOffsetHint, page, 0., -1., 1.);
    defineRGBAScaleParam(desc, kParamGamma, kParamGammaLabel, kParamGammaHint, page, 1., 0.2, 5.);

    {
        PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamNormalize);
        param->setLabelAndHint(kParamNormalizeLabel);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamReverse);
        param->setLabel(kParamReverseLabel);
        param->setHint(kParamReverseHint);
        param->setDefault(false);
        param->setAnimates(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 0);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampBlack);
        param->setLabel(kParamClampBlackLabel);
        param->setHint(kParamClampBlackHint);
        param->setDefault(true);
        param->setAnimates(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 0);
        param->setLayoutHint(eLayoutHintNoNewLine, 0);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamClampWhite);
        param->setLabel(kParamClampWhiteLabel);
        param->setHint(kParamClampWhiteHint);
        param->setDefault(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams( desc, page, /*premultInvert=*/ true, ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
    ofxsMixDescribeParams(desc, page);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // GradePluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
GradePluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                 ContextEnum /*context*/)
{
    return new GradePlugin(handle, majorVersion);
}

static GradePluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
// version 2: the gamma is a power curve above 1 too
static GradePluginFactory<2> p2(kPluginIdentifier, 1);
mRegisterPluginFactoryInstance(p)
mRegisterPluginFactoryInstance(p2)

OFXS_NAMESPACE_ANONYMOUS_EXIT
