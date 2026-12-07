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
 * OFX DirBlur2 plugin.
 */

#include <cmath>
#include <algorithm>
#include <string>

#include "ofxsImageEffect.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h" // ofxsMaskRoDExcludesRenderWindow
#include "ofxsMacros.h"
#include "ofxsNormalisedDefaults.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "DirBlur2OFX"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Smear the image along a direction (Linear), away from a centre (Zoom) or around a centre (Radial).\n" \
    "Each pixel of the output is the plain mean of samples of the Source, each taken at the nearest pixel: " \
    "the samples start at the pixel and go one way only (against the direction for Linear, towards the centre " \
    "for Zoom, without going past it, counter-clockwise around the centre for Radial).\n" \
    "Outside of the Source, Linear repeats the pixels of its edge, and Zoom and Radial read black.\n" \
    "By default the smear is applied to R, G and B; alpha is kept."

#define kPluginIdentifier "net.sf.openfx.DirBlur2"
// history:
// 1.0 initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamType "type"
#define kParamTypeLabel "Type"
#define kParamTypeHint "The shape of the smear."
#define kParamTypeOptionZoom "Zoom", "Each pixel is smeared away from the centre, over Length pixels.", "zoom"
#define kParamTypeOptionRadial "Radial", "Each pixel is smeared around the centre, over Length degrees.", "radial"
#define kParamTypeOptionLinear "Linear", "Each pixel is smeared in the direction of Angle, over Length pixels.", "linear"
enum TypeEnum
{
    eTypeZoom = 0,
    eTypeRadial,
    eTypeLinear,
};

#define kParamHoldout "holdout"
#define kParamHoldoutLabel "Holdout"
#define kParamHoldoutHint "Zoom: the samples that fall on a pixel where this channel of the Source is not zero are " \
    "left out, and the smear goes on towards the centre to replace them, but not past the centre (on the row of the " \
    "centre, it goes on past it): the samples that are not replaced count as black. A channel that the Source does " \
    "not have holds nothing."
#define kParamHoldoutOptionNone "None", "No holdout.", "none"
#define kParamHoldoutOptionR "R", "The red channel of the Source.", "r"
#define kParamHoldoutOptionG "G", "The green channel of the Source.", "g"
#define kParamHoldoutOptionB "B", "The blue channel of the Source.", "b"
#define kParamHoldoutOptionA "A", "The alpha channel of the Source.", "a"
enum HoldoutEnum
{
    eHoldoutNone = 0,
    eHoldoutR,
    eHoldoutG,
    eHoldoutB,
    eHoldoutA,
};

#define kParamCenter "center"
#define kParamCenterLabel "Center"
#define kParamCenterHint "Zoom, Radial: the centre of the smear. Linear with Use Target: the start of the direction."

#define kParamLength "length"
#define kParamLengthLabel "Length"
#define kParamLengthHint "The length of the smear: pixels for Linear and Zoom, degrees for Radial."

#define kParamAngle "angle"
#define kParamAngleLabel "Angle"
#define kParamAngleHint "Linear: the direction of the smear, in degrees (0: up, 90: right)."

#define kParamTarget "target"
#define kParamTargetLabel "Target"
#define kParamTargetHint "Linear with Use Target: the smear goes in the direction from Center to Target."

#define kParamUseTarget "useTarget"
#define kParamUseTargetLabel "Use Target"
#define kParamUseTargetHint "Linear: the direction of the smear goes from Center to Target, instead of Angle. " \
    "Its length is still Length."

#define kParamSamples "samples"
#define kParamSamplesLabel "Samples"
#define kParamSamplesHint "The number of samples per pixel of Length (per degree for Radial; far from the centre, " \
    "Radial takes this many samples per pixel of arc)."

#define kParamPixelAspect "pixelAspect"
#define kParamPixelAspectLabel "Pixel Aspect"
#define kParamPixelAspectHint "The smear is done as if the pixels were this many times wider than high: lengths, " \
    "angles and the circles of Radial are measured with this width. It does not depend on the pixel aspect ratio " \
    "of the Source, which only places Center and Target."

#define kParamQuality "quality"
#define kParamQualityLabel "Quality"
#define kParamQualityHint "The whole part of this value (at least 1) divides Length for Linear and Zoom, and the " \
    "coordinates of Center for Zoom and Radial (the centre moves towards the origin)."

#define kParamPixelOffset "pixelOffset"
#define kParamPixelOffsetLabel "Pixel Offset"
#define kParamPixelOffsetHint "Zoom: the first samples of each pixel, as many as the whole part of this value, count " \
    "as black (the pixels closer to the centre than one step are kept)."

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

// No pixel takes more samples than this (Length 1000 with 64 samples per pixel is 64000).
static const int kMaxSamples = 1 << 16;

static const double kDegToRad = OFXS_PI / 180.;

// Linear, Zoom: the number of samples of a smear of 'length' pixels (of the image being rendered), with
// 'samples' samples per pixel; the first sample is the pixel itself, and the samples are 1 / samples pixel
// apart. Linear: ceil(length * samples). Zoom: the whole number of steps of 1 / samples (a float) in the
// length: a step that is rounded up (1/3, 1/5) gives one sample less than length * samples when that is a
// whole number (11 for 4 and 3).
static int
linearSamples(double length,
              int samples,
              bool zoom)
{
    const double n = zoom ? std::floor( length / (double)(1.f / samples) ) : std::ceil(length * samples);

    return (int)(std::max)( 1., (std::min)(n, (double)kMaxSamples) );
}

// Radial: the number of samples of a pixel at the distance r (pixels) of the centre, for a smear of theta
// degrees with 'samples' samples per degree, and the angle between two samples (*delta, degrees).
// Either the samples are 1 / samples degree apart (floor(theta * samples) + 1 of them), or, far from the
// centre, where that leaves gaps, they are one pixel of arc apart (ceil(arc length) of them). Above
// kMaxSamples, the samples are spread over the whole arc, sparser.
static int
radialSamples(double theta,
              int samples,
              double r,
              double* delta)
{
    const double nAngle = std::floor(theta * samples) + 1.;
    const double nArc = std::ceil(theta * kDegToRad * r * samples);
    const bool fromArc = nArc > nAngle;
    const double nWanted = fromArc ? nArc : nAngle;
    const int n = (int)(std::max)( 1., (std::min)(nWanted, (double)kMaxSamples) );

    *delta = (nWanted > kMaxSamples) ? theta / n : (fromArc ? 1. / (r * kDegToRad) : 1.) / samples;

    return n;
}

// the whole part of Quality, at least 1
static double
qualityDivisor(double quality)
{
    return (std::max)( 1., std::floor(quality) );
}

// the settings shared by all pixels
struct DirBlur2Settings
{
    TypeEnum type;
    float cx, cy; // Zoom, Radial: the centre (divided by Quality), in pixels of the image being rendered
    float rcx, rcy; // Zoom with a holdout: the centre, rounded to the nearest pixel
    float dx, dy; // Linear: the step for one sample per pixel (y up; x divided by Pixel Aspect)
    float pixelAspect;
    double theta; // Radial: the length, in degrees
    int nLinear; // Linear, Zoom: the number of samples
    float length; // Zoom: the length (divided by Quality), in pixels of the image being rendered
    int samples; // per pixel, or per degree
    int skip; // Zoom: the number of first samples that count as black
    HoldoutEnum holdout; // Zoom

    DirBlur2Settings()
        : type(eTypeZoom), cx(0.f), cy(0.f), rcx(0.f), rcy(0.f), dx(0.f), dy(1.f), pixelAspect(1.f), theta(0.)
        , nLinear(1), length(0.f), samples(1), skip(0), holdout(eHoldoutNone)
    {
    }
};

class DirBlur2ProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    DirBlur2Settings _s;
    bool _process[4];
    OfxRectI _srcRod; // the region of definition of the Source, in pixels (the image may be a part of it)

public:
    DirBlur2ProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
    {
        _srcRod.x1 = _srcRod.y1 = _srcRod.x2 = _srcRod.y2 = 0;
        std::fill(_process, _process + 4, true);
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v,
                    bool maskInvert) { _maskImg = v; _maskInvert = maskInvert; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const DirBlur2Settings& s,
                   const OfxRectI& srcRod,
                   double mix)
    {
        _s = s;
        _srcRod = srcRod;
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
};

template <class PIX, int nComponents, int maxValue>
class DirBlur2Processor
    : public DirBlur2ProcessorBase
{
public:
    DirBlur2Processor(ImageEffect &instance)
        : DirBlur2ProcessorBase(instance)
    {
    }

private:
    // the component of the holdout channel in the images, or -1 (none, or not in the images)
    static int holdoutComponent(HoldoutEnum h)
    {
        if (h == eHoldoutNone) {
            return -1;
        }
        if (nComponents == 1) {
            return (h == eHoldoutA) ? 0 : -1;
        }
        const int c = (int)h - (int)eHoldoutR;

        return (c < nComponents) ? c : -1;
    }

    // the Source pixel nearest to (px, py) (halves go to the even pixel, as rint() does). Outside of the
    // Source: the nearest pixel of its edge for Linear, NULL (black) for Zoom and Radial.
    const PIX* sourcePixel(float px,
                           float py) const
    {
        int sx = (int)std::nearbyint(px);
        int sy = (int)std::nearbyint(py);

        if ( (sx < _srcRod.x1) || (_srcRod.x2 <= sx) || (sy < _srcRod.y1) || (_srcRod.y2 <= sy) ) {
            if (_s.type != eTypeLinear) {
                return NULL;
            }
            sx = (std::max)( _srcRod.x1, (std::min)(sx, _srcRod.x2 - 1) );
            sy = (std::max)( _srcRod.y1, (std::min)(sy, _srcRod.y2 - 1) );
        }

        return (const PIX *)_srcImg->getPixelAddress(sx, sy);
    }

    static void add(const PIX* p,
                    double* acc)
    {
        if (p) {
            for (int c = 0; c < nComponents; ++c) {
                acc[c] += p[c];
            }
        }
    }

    // Zoom: the samples go back towards the centre. With a holdout, the samples on held pixels are left out
    // and the walk goes on, until it has the number of samples or goes past the centre (past it vertically,
    // and past it or level with it horizontally).
    int zoom(float fx,
             float fy,
             int holdout,
             double* acc) const
    {
        const float vx = fx - _s.cx;
        const float vy = fy - _s.cy;
        const float vxs = vx * _s.pixelAspect;
        const float len = (float)std::sqrt( (double)vxs * vxs + (double)vy * vy );

        int n = _s.nLinear;
        // not farther from the centre than the length, the samples stop before the centre (at the length
        // exactly, that is length * samples of them, even where nLinear is one less); closer to the centre
        // than one step, the pixel is kept
        if (len <= _s.length) {
            n = (std::min)( (int)std::floor(len * _s.samples), kMaxSamples );
            if (n < 1) {
                add(sourcePixel(fx, fy), acc);

                return 1;
            }
        }
        const float dx = vx / len;
        const float dy = vy / len;
        int taken = 0;
        for (int k = 0; taken < n && k < kMaxSamples; ++k) {
            if (k < _s.skip) {
                ++taken; // black
                continue;
            }
            const float t = k / (float)_s.samples;
            const float px = fx - t * dx;
            const float py = fy - t * dy;
            if (holdout >= 0) {
                const float sx = std::nearbyint(px);
                const float sy = std::nearbyint(py);
                if ( ( (sx - _s.rcx) * vx <= 0.f ) && ( (sy - _s.rcy) * vy < 0.f ) ) {
                    break; // past the centre
                }
            }
            const PIX* p = sourcePixel(px, py);
            if ( (holdout >= 0) && p && (p[holdout] != 0) ) {
                continue;
            }
            ++taken;
            add(p, acc);
        }

        return n;
    }

    // the sum of the samples of the pixel (x, y), and their number: a one-sided mean, that starts at the pixel.
    // The positions are computed in single precision.
    int smear(int x,
              int y,
              int holdout,
              double* acc) const
    {
        const float fx = (float)x;
        const float fy = (float)y;

        switch (_s.type) {
        case eTypeZoom:

            return zoom(fx, fy, holdout, acc);
        case eTypeRadial: {
            // the pixel, turned counter-clockwise (y up) around the centre, x times Pixel Aspect
            const float vxs = (fx - _s.cx) * _s.pixelAspect;
            const float vy = fy - _s.cy;
            double delta;
            const int n = radialSamples(_s.theta, _s.samples, std::sqrt( (double)vxs * vxs + (double)vy * vy ), &delta);
            for (int k = 0; k < n; ++k) {
                const double a = k * delta * kDegToRad;
                const float ca = (float)std::cos(a);
                const float sa = (float)std::sin(a);
                add(sourcePixel(_s.cx + (ca * vxs - sa * vy) / _s.pixelAspect, _s.cy + (sa * vxs + ca * vy)), acc);
            }

            return n;
        }
        case eTypeLinear:
            break;
        }
        for (int k = 0; k < _s.nLinear; ++k) {
            const float t = k / (float)_s.samples;
            add(sourcePixel(fx - t * _s.dx, fy - t * _s.dy), acc);
        }

        return _s.nLinear;
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        OfxRectI bounds = {0, 0, 0, 0};
        if (_srcImg) {
            bounds = _srcImg->getBounds();
        }
        const bool empty = !_srcImg || (bounds.x2 <= bounds.x1) || (bounds.y2 <= bounds.y1) ||
                           (_srcRod.x2 <= _srcRod.x1) || (_srcRod.y2 <= _srcRod.y1);
        const int holdout = holdoutComponent(_s.holdout);
        float tmpPix[nComponents];
        double acc[nComponents];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                std::fill(acc, acc + nComponents, 0.);
                const int n = empty ? 1 : smear(x, y, holdout, acc);
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = (float)(acc[c] / n);
                }
                ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix);
                // the components that are not processed are those of the Source (alpha is the only one of an Alpha image)
                for (int c = 0; c < nComponents; ++c) {
                    if (!_process[nComponents == 1 ? 3 : c]) {
                        const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                        dstPix[c] = srcPix ? srcPix[c] : PIX();
                    }
                }
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class DirBlur2Plugin
    : public ImageEffect
{
public:

    /** @brief ctor */
    DirBlur2Plugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert(_dstClip);
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert(_srcClip);
        _maskClip = fetchClip("Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _type = fetchChoiceParam(kParamType);
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        _holdout = fetchChoiceParam(kParamHoldout);
        _center = fetchDouble2DParam(kParamCenter);
        _length = fetchDoubleParam(kParamLength);
        _angle = fetchDoubleParam(kParamAngle);
        _target = fetchDouble2DParam(kParamTarget);
        _useTarget = fetchBooleanParam(kParamUseTarget);
        _samples = fetchIntParam(kParamSamples);
        _pixelAspect = fetchDoubleParam(kParamPixelAspect);
        _quality = fetchDoubleParam(kParamQuality);
        _pixelOffset = fetchDoubleParam(kParamPixelOffset);
        assert(_type && _holdout && _center && _length && _angle && _target && _useTarget && _samples &&
               _pixelAspect && _quality && _pixelOffset);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        assert(_mix && _maskInvert);

        updateEnabled();
        // last: they set param values (see ofxsNormalisedDefaults.h)
        ofxsDenormaliseUntouchedDefault(*this, *_center, /*isPosition=*/true);
        ofxsDenormaliseUntouchedDefault(*this, *_target, /*isPosition=*/true);
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(DirBlur2ProcessorBase &, const RenderArguments &args);

    void updateEnabled()
    {
        const TypeEnum type = (TypeEnum)_type->getValue();
        const bool linear = type == eTypeLinear;
        const bool useTarget = linear && _useTarget->getValue();

        _holdout->setEnabled(type == eTypeZoom);
        _center->setEnabled(!linear || useTarget);
        _angle->setEnabled(linear && !useTarget);
        _target->setEnabled(useTarget);
        _useTarget->setEnabled(linear);
        _pixelOffset->setEnabled(type == eTypeZoom);
    }

    // the Pixel Aspect param, positive
    double pixelAspect(double time) const
    {
        return (std::max)( 1e-3, _pixelAspect->getValueAtTime(time) );
    }

    // Linear, Zoom: how far a sample may be from its pixel, in pixels of the image being rendered, plus one
    static double reach(double length,
                        double renderScale)
    {
        return std::ceil(length * renderScale) + 1.;
    }

    // Linear, Zoom: the reach of the samples, in canonical coordinates (*padX, *padY); with Pixel Aspect
    // below 1, a step of the samples is up to 1 / Pixel Aspect pixels wide
    void linearPad(double time,
                   const OfxPointD& renderScale,
                   double par,
                   double* padX,
                   double* padY) const
    {
        const double length = (std::max)( 0., _length->getValueAtTime(time) );

        *padX = reach( length * (std::max)( 1., 1. / pixelAspect(time) ), renderScale.x ) / renderScale.x * par;
        *padY = reach(length, renderScale.y) / renderScale.y;
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    ChoiceParam *_type;
    BooleanParam *_processR;
    BooleanParam *_processG;
    BooleanParam *_processB;
    BooleanParam *_processA;
    ChoiceParam *_holdout;
    Double2DParam *_center;
    DoubleParam *_length;
    DoubleParam *_angle;
    Double2DParam *_target;
    BooleanParam *_useTarget;
    IntParam *_samples;
    DoubleParam *_pixelAspect;
    DoubleParam *_quality;
    DoubleParam *_pixelOffset;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
};

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

/* set up and run a processor */
void
DirBlur2Plugin::setupAndProcess(DirBlur2ProcessorBase &processor,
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
    // the Source, once, for the region of interest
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

    // lengths are in pixels of the full image: the horizontal render scale is used, and the pixel aspect ratio
    // of the Source only places the centre and the target (the smear is done on the pixels, with Pixel Aspect)
    const double par = Coords::parOrOne( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : 1. );
    DirBlur2Settings s;
    const double length = (std::max)( 0., _length->getValueAtTime(time) );
    const double q = qualityDivisor( _quality->getValueAtTime(time) );
    const double pa = pixelAspect(time);
    const OfxPointD center = _center->getValueAtTime(time);
    const double cx = center.x * args.renderScale.x / par; // pixel (x, y) is sampled at (x, y)
    const double cy = center.y * args.renderScale.y;
    s.type = (TypeEnum)_type->getValueAtTime(time);
    s.samples = (std::max)( 1, _samples->getValueAtTime(time) );
    s.pixelAspect = (float)pa;
    if (s.type == eTypeLinear) {
        double dx, dy;
        if ( _useTarget->getValueAtTime(time) ) {
            const OfxPointD target = _target->getValueAtTime(time);
            dx = target.x * args.renderScale.x / par - cx;
            dy = target.y * args.renderScale.y - cy;
            const double d = std::sqrt(dx * dx + dy * dy);
            if (d > 0.) {
                dx /= d;
                dy /= d;
            } else {
                dx = dy = 0.; // no direction: each pixel is kept
            }
        } else {
            const double angle = _angle->getValueAtTime(time) * kDegToRad;
            dx = std::sin(angle); // 0: up, 90: right
            dy = std::cos(angle);
        }
        s.dx = (float)(dx / pa);
        s.dy = (float)dy;
    } else {
        s.cx = (float)(cx / q);
        s.cy = (float)(cy / q);
    }
    if (s.type == eTypeZoom) {
        s.rcx = std::floor(s.cx + 0.5f);
        s.rcy = std::floor(s.cy + 0.5f);
        s.skip = (int)(std::min)( (double)kMaxSamples, (std::max)( 0., std::floor( _pixelOffset->getValueAtTime(time) ) ) );
        s.holdout = (HoldoutEnum)_holdout->getValueAtTime(time);
    }
    s.theta = length; // an angle does not depend on the render scale
    s.nLinear = linearSamples(length * args.renderScale.x / q, s.samples, s.type == eTypeZoom);
    s.length = (float)(length * args.renderScale.x / q);
    OfxRectI srcRodPixel = {0, 0, 0, 0};
    if ( src.get() ) {
        Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(time), args.renderScale, par, &srcRodPixel);
    }
    processor.setProcess( _processR->getValueAtTime(time), _processG->getValueAtTime(time),
                          _processB->getValueAtTime(time), _processA->getValueAtTime(time) );
    processor.setValues( s, srcRodPixel, _mix->getValueAtTime(time) );
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // DirBlur2Plugin::setupAndProcess

// the internal render function
template <int nComponents>
void
DirBlur2Plugin::renderInternal(const RenderArguments &args,
                               BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        DirBlur2Processor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        DirBlur2Processor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        DirBlur2Processor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
DirBlur2Plugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    const int dstComponentCount  = _dstClip->getPixelComponentCount();

    assert( kSupportsMultipleClipPARs   || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    switch (dstComponentCount) {
    case 4:
        renderInternal<4>(args, dstBitDepth);
        break;
    case 3:
        renderInternal<3>(args, dstBitDepth);
        break;
    case 1:
        renderInternal<1>(args, dstBitDepth);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

bool
DirBlur2Plugin::isIdentity(const IsIdentityArguments &args,
                           Clip * &identityClip,
                           double & /*identityTime*/,
                           int& /*view*/,
                           std::string& /*plane*/)
{
    const double time = args.time;
    const double length = _length->getValueAtTime(time);
    const bool processed = _processR->getValueAtTime(time) || _processG->getValueAtTime(time) ||
                           _processB->getValueAtTime(time) || _processA->getValueAtTime(time);
    // Linear, Zoom: a single sample is the pixel itself (unless Zoom leaves it out)
    const TypeEnum type = (TypeEnum)_type->getValueAtTime(time);
    const bool zoomLeavesOut = (type == eTypeZoom) &&
                               ( ( (HoldoutEnum)_holdout->getValueAtTime(time) != eHoldoutNone ) ||
                                 (_pixelOffset->getValueAtTime(time) >= 1.) );
    const bool single = (type != eTypeRadial) && !zoomLeavesOut &&
                        (linearSamples(length * args.renderScale.x / qualityDivisor( _quality->getValueAtTime(time) ),
                                       (std::max)( 1, _samples->getValueAtTime(time) ), type == eTypeZoom) <= 1);

    if ( !processed || ( (length <= 0.) && !zoomLeavesOut ) || single || (_mix->getValueAtTime(time) == 0.) ) {
        identityClip = _srcClip;

        return true;
    }
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

// Linear, Zoom: a sample is at most Length pixels away from its pixel; Radial, and Zoom with a holdout:
// anywhere in the Source
void
DirBlur2Plugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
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
    OfxRectD roi = srcRod;
    const TypeEnum type = (TypeEnum)_type->getValueAtTime(time);
    const bool holdout = (type == eTypeZoom) && ( (HoldoutEnum)_holdout->getValueAtTime(time) != eHoldoutNone );
    if ( (type != eTypeRadial) && !holdout ) {
        double padX, padY;
        linearPad(time, args.renderScale, Coords::parOrOne( _srcClip->getPixelAspectRatio() ), &padX, &padY);
        roi = args.regionOfInterest;
        roi.x1 -= padX;
        roi.x2 += padX;
        roi.y1 -= padY;
        roi.y2 += padY;
        if ( !Coords::rectIntersection(roi, srcRod, &roi) ) {
            return; // nothing of the Source is read
        }
    }
    rois.setRegionOfInterest(*_srcClip, roi);
}

// Linear, Zoom: the Source and Length pixels around it; Radial: the Source and what it sweeps when it turns
// clockwise around the centre by Length degrees
bool
DirBlur2Plugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                      OfxRectD &rod)
{
    const double time = args.time;

    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    const double length = _length->getValueAtTime(time);
    if ( Coords::rectIsEmpty(srcRod) || Coords::rectIsInfinite(srcRod) || (length <= 0.) ) {
        return false; // the region of the Source
    }
    const double par = Coords::parOrOne( _srcClip->getPixelAspectRatio() );
    double padX, padY;
    linearPad(time, args.renderScale, par, &padX, &padY);
    rod = srcRod;
    if ( (TypeEnum)_type->getValueAtTime(time) == eTypeRadial ) {
        // the bounding box of the corners of the Source, turned by 0 to -Length degrees (in steps of 5 degrees
        // at most: the box of a turning corner bulges a little between two steps, hence the pixel around it).
        // The picture turns on its pixels, x times Pixel Aspect: x is multiplied by k for the rotation.
        const double pa = pixelAspect(time);
        const double k = pa / par;
        const OfxPointD center = _center->getValueAtTime(time);
        const double q = qualityDivisor( _quality->getValueAtTime(time) );
        const OfxPointD c = {center.x / q, center.y / q};
        const double theta = (std::min)(length, 360.);
        const int steps = (int)std::ceil(theta / 5.);
        const double xs[2] = {(srcRod.x1 - c.x) * k, (srcRod.x2 - c.x) * k};
        const double ys[2] = {srcRod.y1 - c.y, srcRod.y2 - c.y};
        double radius = 0.;
        for (int i = 1; i <= steps; ++i) {
            const double a = -theta * i / steps * kDegToRad;
            for (int j = 0; j < 4; ++j) {
                const double vx = xs[j & 1];
                const double vy = ys[j >> 1];
                const double x = c.x + (std::cos(a) * vx - std::sin(a) * vy) / k;
                const double y = c.y + std::sin(a) * vx + std::cos(a) * vy;
                rod.x1 = (std::min)(rod.x1, x);
                rod.x2 = (std::max)(rod.x2, x);
                rod.y1 = (std::min)(rod.y1, y);
                rod.y2 = (std::max)(rod.y2, y);
                radius = (std::max)( radius, std::sqrt(vx * vx + vy * vy) );
            }
        }
        // the bulge of an arc of 5 degrees, plus one pixel
        const double bulge = radius * ( 1. - std::cos(2.5 * kDegToRad) );
        padX = bulge / k + par / args.renderScale.x;
        padY = bulge + 1. / args.renderScale.y;
    }
    rod.x1 -= padX;
    rod.x2 += padX;
    rod.y1 -= padY;
    rod.y2 += padY;

    return true;
}

void
DirBlur2Plugin::changedParam(const InstanceChangedArgs & /*args*/,
                             const std::string &paramName)
{
    if ( (paramName == kParamType) || (paramName == kParamUseTarget) ) {
        updateEnabled();
    }
}

mDeclarePluginFactory(DirBlur2PluginFactory, {ofxsThreadSuiteCheck();}, {});
void
DirBlur2PluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextFilter);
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

static void
defineXY(ImageEffectDescriptor &desc,
         PageParamDescriptor *page,
         const char* name,
         const char* label,
         const char* hint,
         double defaultX,
         double defaultY)
{
    Double2DParamDescriptor *param = desc.defineDouble2DParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDoubleType(eDoubleTypeXYAbsolute);
    ofxsSetDefaultCoordinateSystemNormalised(*param); // see ofxsNormalisedDefaults.h
    param->setDefault(defaultX, defaultY);
    param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
    param->setIncrement(1.);
    if (page) {
        page->addChild(*param);
    }
}

// a range of values of a double param
struct DoubleRange
{
    double min, max;
};

static void
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor *page,
             const char* name,
             const char* label,
             const char* hint,
             double defaultValue,
             const DoubleRange& range,
             const DoubleRange& displayRange)
{
    DoubleParamDescriptor *param = desc.defineDoubleParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(defaultValue);
    param->setRange(range.min, range.max);
    param->setDisplayRange(displayRange.min, displayRange.max);
    if (page) {
        page->addChild(*param);
    }
}

void
DirBlur2PluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum /*context*/)
{
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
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
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamType);
        param->setLabel(kParamTypeLabel);
        param->setHint(kParamTypeHint);
        assert(param->getNOptions() == (int)eTypeZoom);
        param->appendOption(kParamTypeOptionZoom);
        assert(param->getNOptions() == (int)eTypeRadial);
        param->appendOption(kParamTypeOptionRadial);
        assert(param->getNOptions() == (int)eTypeLinear);
        param->appendOption(kParamTypeOptionLinear);
        param->setDefault( (int)eTypeZoom );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        const char* const names[4] = {kParamProcessR, kParamProcessG, kParamProcessB, kParamProcessA};
        const char* const labels[4] = {kParamProcessRLabel, kParamProcessGLabel, kParamProcessBLabel, kParamProcessALabel};
        const char* const hints[4] = {kParamProcessRHint, kParamProcessGHint, kParamProcessBHint, kParamProcessAHint};
        for (int i = 0; i < 4; ++i) {
            BooleanParamDescriptor* param = desc.defineBooleanParam(names[i]);
            param->setLabel(labels[i]);
            param->setHint(hints[i]);
            param->setDefault(i < 3); // R, G and B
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
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamHoldout);
        param->setLabel(kParamHoldoutLabel);
        param->setHint(kParamHoldoutHint);
        assert(param->getNOptions() == (int)eHoldoutNone);
        param->appendOption(kParamHoldoutOptionNone);
        assert(param->getNOptions() == (int)eHoldoutR);
        param->appendOption(kParamHoldoutOptionR);
        assert(param->getNOptions() == (int)eHoldoutG);
        param->appendOption(kParamHoldoutOptionG);
        assert(param->getNOptions() == (int)eHoldoutB);
        param->appendOption(kParamHoldoutOptionB);
        assert(param->getNOptions() == (int)eHoldoutA);
        param->appendOption(kParamHoldoutOptionA);
        param->setDefault( (int)eHoldoutNone );
        if (page) {
            page->addChild(*param);
        }
    }
    defineXY(desc, page, kParamCenter, kParamCenterLabel, kParamCenterHint, 0.5, 0.5);
    defineDouble(desc, page, kParamLength, kParamLengthLabel, kParamLengthHint, 5., DoubleRange{0., 1000.}, DoubleRange{0., 100.});
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamAngle);
        param->setLabel(kParamAngleLabel);
        param->setHint(kParamAngleHint);
        param->setDoubleType(eDoubleTypeAngle);
        param->setDefault(45.);
        param->setDisplayRange(-180., 180.);
        if (page) {
            page->addChild(*param);
        }
    }
    defineXY(desc, page, kParamTarget, kParamTargetLabel, kParamTargetHint, 0.75, 0.5);
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamUseTarget);
        param->setLabel(kParamUseTargetLabel);
        param->setHint(kParamUseTargetHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamSamples);
        param->setLabel(kParamSamplesLabel);
        param->setHint(kParamSamplesHint);
        param->setDefault(1);
        param->setRange(1, 64);
        param->setDisplayRange(1, 64);
        if (page) {
            page->addChild(*param);
        }
    }
    defineDouble(desc, page, kParamPixelAspect, kParamPixelAspectLabel, kParamPixelAspectHint, 1., DoubleRange{0.01, 100.}, DoubleRange{0.5, 2.});
    defineDouble(desc, page, kParamQuality, kParamQualityLabel, kParamQualityHint, 1., DoubleRange{1., 100.}, DoubleRange{1., 10.});
    defineDouble(desc, page, kParamPixelOffset, kParamPixelOffsetLabel, kParamPixelOffsetHint, 0., DoubleRange{0., 1000.}, DoubleRange{0., 10.});

    ofxsMaskMixDescribeParams(desc, page);
} // DirBlur2PluginFactory::describeInContext

ImageEffect*
DirBlur2PluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new DirBlur2Plugin(handle);
}

static DirBlur2PluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
