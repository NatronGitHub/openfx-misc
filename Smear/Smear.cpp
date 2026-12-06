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
 * OFX Smear plugin.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>
#include <string>

#include "ofxsImageEffect.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h" // ofxsMaskRoDExcludesRenderWindow
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "SmearOFX"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Smear the image along a direction (Linear), away from a centre (Zoom) or around a centre (Radial).\n" \
    "Each pixel of the output is the plain mean of samples of the Source, each taken at the nearest pixel: " \
    "the samples start at the pixel and go one way only (against the direction for Linear, towards the centre " \
    "for Zoom, without going past it, counter-clockwise around the centre for Radial).\n" \
    "It reproduces the DirBlur node of the reference host."

#define kPluginIdentifier "net.sf.openfx.Smear"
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

#define kParamCenter "center"
#define kParamCenterLabel "Center"
#define kParamCenterHint "Zoom, Radial: the centre of the smear."

#define kParamLength "length"
#define kParamLengthLabel "Length"
#define kParamLengthHint "The length of the smear: pixels for Linear and Zoom, degrees for Radial."

#define kParamAngle "angle"
#define kParamAngleLabel "Angle"
#define kParamAngleHint "Linear: the direction of the smear, in degrees (0: up, 90: right)."

#define kParamSamples "samples"
#define kParamSamplesLabel "Samples"
#define kParamSamplesHint "The number of samples per pixel of Length (per degree for Radial)."

#define kParamBlackOutside "blackOutside"
#define kParamBlackOutsideLabel "Black Outside"
#define kParamBlackOutsideHint "Outside of the Source the picture is black. If unchecked, the pixels of the edge of the " \
    "Source are repeated."

// Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
#define kParamDefaultsNormalised "defaultsNormalised"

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

static bool gHostSupportsDefaultCoordinateSystem = true; // for kParamDefaultsNormalised

// Subtracted from the centre once it is in pixels (0.5f: the centre of a pixel is at its integer coordinates).
static const float kCenterPixelOffset = 0.0f;

// No pixel takes more samples than this (a guard against absurd lengths, far beyond any picture).
static const int kMaxSamples = 1 << 20;

static const double kDegToRad = 3.14159265358979323846 / 180.;

// Linear, Zoom: the number of samples of a smear of 'length' pixels (of the image being rendered), with
// 'samples' samples per pixel; the first sample is the pixel itself, and the samples are 1 / samples pixel
// apart. Measured on the tests/nuke reference. Linear: ceil(length * samples). Zoom: the whole number of
// steps in the length, the step being 1 / samples in single precision: a step that is rounded up (1/3,
// 1/5) gives one sample less than length * samples when that is a whole number (11 for 4 and 3).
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
// centre, where that leaves gaps, they are one pixel of arc apart (ceil(arc length) of them).
static int
radialSamples(double theta,
              int samples,
              double r,
              double* delta)
{
    // fitted to renders of single pixels by the tests/nuke reference, with Samples at 1
    const double nAngle = std::floor(theta * samples) + 1.;
    const double nArc = std::ceil(theta * kDegToRad * r * samples);
    const bool fromArc = nArc > nAngle;
    const int n = (int)(std::max)( 1., (std::min)(fromArc ? nArc : nAngle, (double)kMaxSamples) );

    *delta = (fromArc ? 1. / (r * kDegToRad) : 1.) / samples;

    return n;
}

// the settings shared by all pixels
struct SmearSettings
{
    TypeEnum type;
    float cx, cy; // Zoom, Radial: the centre, in pixels of the image being rendered
    float dx, dy; // Linear: the direction (y up)
    double theta; // Radial: the length, in degrees
    int nLinear; // Linear, Zoom: the number of samples
    float length; // Zoom: the length, in pixels of the image being rendered
    int samples; // per pixel, or per degree
    bool blackOutside;

    SmearSettings()
        : type(eTypeZoom), cx(0.f), cy(0.f), dx(0.f), dy(1.f), theta(0.), nLinear(1), length(0.f), samples(1), blackOutside(false)
    {
    }
};

class SmearProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    SmearSettings _s;
    bool _process[4];
    OfxRectI _srcRod; // the region of definition of the Source, in pixels (the image may be a part of it)

public:
    SmearProcessorBase(ImageEffect &instance)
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

    void setValues(const SmearSettings& s,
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
class SmearProcessor
    : public SmearProcessorBase
{
public:
    SmearProcessor(ImageEffect &instance)
        : SmearProcessorBase(instance)
    {
    }

private:
    // add the Source at the pixel nearest to (px, py) (halves go to the even pixel, as rint() does);
    // outside of the Source: black, or its nearest pixel
    void addSample(float px,
                   float py,
                   double* acc) const
    {
        int sx = (int)std::nearbyint(px);
        int sy = (int)std::nearbyint(py);

        if ( (sx < _srcRod.x1) || (_srcRod.x2 <= sx) || (sy < _srcRod.y1) || (_srcRod.y2 <= sy) ) {
            if (_s.blackOutside) {
                return;
            }
            sx = (std::max)( _srcRod.x1, (std::min)(sx, _srcRod.x2 - 1) );
            sy = (std::max)( _srcRod.y1, (std::min)(sy, _srcRod.y2 - 1) );
        }
        const PIX *p = (const PIX *)_srcImg->getPixelAddress(sx, sy);
        if (p) {
            for (int c = 0; c < nComponents; ++c) {
                acc[c] += p[c];
            }
        }
    }

    // the sum of the samples of the pixel (x, y), and their number: a one-sided mean, that starts at the pixel.
    // The positions are computed in single precision, as measured.
    int smear(int x,
              int y,
              double* acc) const
    {
        const float fx = (float)x;
        const float fy = (float)y;

        if (_s.type == eTypeRadial) {
            const float vx = fx - _s.cx;
            const float vy = fy - _s.cy;
            double delta;
            const int n = radialSamples(_s.theta, _s.samples, std::sqrt( (double)vx * vx + (double)vy * vy ), &delta);
            for (int k = 0; k < n; ++k) {
                // the pixel, turned counter-clockwise (y up) around the centre by k * delta
                const double a = k * delta * kDegToRad;
                const float ca = (float)std::cos(a);
                const float sa = (float)std::sin(a);
                addSample(_s.cx + (ca * vx - sa * vy), _s.cy + (sa * vx + ca * vy), acc);
            }

            return n;
        }
        float dx = _s.dx;
        float dy = _s.dy;
        int n = _s.nLinear;
        if (_s.type == eTypeZoom) {
            // the samples go back towards the centre
            const float vx = fx - _s.cx;
            const float vy = fy - _s.cy;
            const float len = std::sqrt(vx * vx + vy * vy);
            if (len >= 1.f) {
                dx = vx / len;
                dy = vy / len;
                // not farther from the centre than the length, the samples stop before the centre (at the
                // length exactly, that is length * samples of them, even where nLinear is one less)
                if (len <= _s.length) {
                    n = (std::max)( 1, (std::min)( (int)std::floor(len * _s.samples), kMaxSamples ) );
                }
            } else {
                dx = dy = 0.f;
                n = 1;
            }
        }
        for (int k = 0; k < n; ++k) {
            const float t = k / (float)_s.samples;
            addSample(fx - t * dx, fy - t * dy, acc);
        }

        return n;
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
        float tmpPix[nComponents];
        double acc[nComponents];
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                std::fill(acc, acc + nComponents, 0.);
                const int n = empty ? 1 : smear(x, y, acc);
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
class SmearPlugin
    : public ImageEffect
{
public:

    /** @brief ctor */
    SmearPlugin(OfxImageEffectHandle handle)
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
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        _type = fetchChoiceParam(kParamType);
        _center = fetchDouble2DParam(kParamCenter);
        _length = fetchDoubleParam(kParamLength);
        _angle = fetchDoubleParam(kParamAngle);
        _samples = fetchIntParam(kParamSamples);
        _blackOutside = fetchBooleanParam(kParamBlackOutside);
        assert(_type && _center && _length && _angle && _samples && _blackOutside);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        assert(_mix && _maskInvert);

        // honor kParamDefaultsNormalised
        if ( paramExists(kParamDefaultsNormalised) ) {
            // Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
            // handle these ourselves!
            BooleanParam* param = fetchBooleanParam(kParamDefaultsNormalised);
            assert(param);
            if ( param->getValue() ) {
                const OfxPointD size = getProjectExtent();
                const OfxPointD origin = getProjectOffset();
                const OfxPointD p = _center->getValue();
                _center->setValue(p.x * size.x + origin.x, p.y * size.y + origin.y);
                param->setValue(false);
            }
        }
        updateEnabled();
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
    void setupAndProcess(SmearProcessorBase &, const RenderArguments &args);

    void updateEnabled()
    {
        const bool linear = (TypeEnum)_type->getValue() == eTypeLinear;

        _center->setEnabled(!linear);
        _angle->setEnabled(linear);
    }

    // Linear, Zoom: how far a sample may be from its pixel, in pixels of the image being rendered, plus one
    static double reach(double length,
                        const OfxPointD& renderScale)
    {
        return std::ceil(length * renderScale.x) + 1.;
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    BooleanParam *_processR;
    BooleanParam *_processG;
    BooleanParam *_processB;
    BooleanParam *_processA;
    ChoiceParam *_type;
    Double2DParam *_center;
    DoubleParam *_length;
    DoubleParam *_angle;
    IntParam *_samples;
    BooleanParam *_blackOutside;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
};

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

/* set up and run a processor */
void
SmearPlugin::setupAndProcess(SmearProcessorBase &processor,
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
    // only places the centre (the smear is done on the pixels, as if they were square)
    const double srcPar = ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : 1.;
    const double pixelAspect = (srcPar > 0.) ? srcPar : 1.;
    SmearSettings s;
    const double length = (std::max)( 0., _length->getValueAtTime(time) );
    const double angle = _angle->getValueAtTime(time) * kDegToRad;
    const OfxPointD center = _center->getValueAtTime(time);
    s.type = (TypeEnum)_type->getValueAtTime(time);
    s.samples = (std::max)( 1, _samples->getValueAtTime(time) );
    s.cx = (float)(center.x * args.renderScale.x / pixelAspect) - kCenterPixelOffset;
    s.cy = (float)(center.y * args.renderScale.y) - kCenterPixelOffset;
    s.dx = (float)std::sin(angle); // 0: up, 90: right
    s.dy = (float)std::cos(angle);
    s.theta = length; // an angle does not depend on the render scale
    s.nLinear = linearSamples(length * args.renderScale.x, s.samples, s.type == eTypeZoom);
    s.length = (float)(length * args.renderScale.x);
    s.blackOutside = _blackOutside->getValueAtTime(time);
    OfxRectI srcRodPixel = {0, 0, 0, 0};
    if ( src.get() ) {
        const double par = _srcClip->getPixelAspectRatio();
        Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(time), args.renderScale, par > 0. ? par : 1., &srcRodPixel);
    }
    processor.setProcess( _processR->getValueAtTime(time), _processG->getValueAtTime(time),
                          _processB->getValueAtTime(time), _processA->getValueAtTime(time) );
    processor.setValues( s, srcRodPixel, _mix->getValueAtTime(time) );
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // SmearPlugin::setupAndProcess

// the internal render function
template <int nComponents>
void
SmearPlugin::renderInternal(const RenderArguments &args,
                            BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        SmearProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        SmearProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        SmearProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
SmearPlugin::render(const RenderArguments &args)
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
SmearPlugin::isIdentity(const IsIdentityArguments &args,
                        Clip * &identityClip,
                        double & /*identityTime*/,
                        int& /*view*/,
                        std::string& /*plane*/)
{
    const double time = args.time;
    const double length = _length->getValueAtTime(time);
    const bool processed = _processR->getValueAtTime(time) || _processG->getValueAtTime(time) ||
                           _processB->getValueAtTime(time) || _processA->getValueAtTime(time);
    // Linear, Zoom: a single sample is the pixel itself
    const TypeEnum type = (TypeEnum)_type->getValueAtTime(time);
    const bool single = (type != eTypeRadial) &&
                        (linearSamples(length * args.renderScale.x, (std::max)( 1, _samples->getValueAtTime(time) ), type == eTypeZoom) <= 1);

    if ( !processed || (length <= 0.) || single || (_mix->getValueAtTime(time) == 0.) ) {
        identityClip = _srcClip;

        return true;
    }
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

// Linear, Zoom: a sample is at most Length pixels away from its pixel; Radial: anywhere on its circle
void
SmearPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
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
    if ( (TypeEnum)_type->getValueAtTime(time) != eTypeRadial ) {
        const double length = (std::max)( 0., _length->getValueAtTime(time) );
        const double par = _srcClip->getPixelAspectRatio();
        const double padX = reach(length, args.renderScale) / args.renderScale.x * ( (par > 0.) ? par : 1. );
        const double padY = reach(length, args.renderScale) / args.renderScale.y;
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
SmearPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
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
    const double srcPar = _srcClip->getPixelAspectRatio();
    const double par = (srcPar > 0.) ? srcPar : 1.;
    double padX = reach(length, args.renderScale) / args.renderScale.x * par;
    double padY = reach(length, args.renderScale) / args.renderScale.y;
    rod = srcRod;
    if ( (TypeEnum)_type->getValueAtTime(time) == eTypeRadial ) {
        // the bounding box of the corners of the Source, turned by 0 to -Length degrees (in steps of 5 degrees
        // at most: the box of a turning corner bulges a little between two steps, hence the pixel around it).
        // The picture turns on its pixels: x is divided by the pixel aspect ratio for the rotation.
        const OfxPointD c = _center->getValueAtTime(time);
        const double theta = (std::min)(length, 360.);
        const int steps = (int)std::ceil(theta / 5.);
        const double xs[2] = {(srcRod.x1 - c.x) / par, (srcRod.x2 - c.x) / par};
        const double ys[2] = {srcRod.y1 - c.y, srcRod.y2 - c.y};
        double radius = 0.;
        for (int i = 1; i <= steps; ++i) {
            const double a = -theta * i / steps * kDegToRad;
            for (int j = 0; j < 4; ++j) {
                const double vx = xs[j & 1];
                const double vy = ys[j >> 1];
                const double x = c.x + par * (std::cos(a) * vx - std::sin(a) * vy);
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
        padX = (bulge + 1. / args.renderScale.x) * par;
        padY = bulge + 1. / args.renderScale.y;
    }
    rod.x1 -= padX;
    rod.x2 += padX;
    rod.y1 -= padY;
    rod.y2 += padY;

    return true;
}

void
SmearPlugin::changedParam(const InstanceChangedArgs & /*args*/,
                          const std::string &paramName)
{
    if (paramName == kParamType) {
        updateEnabled();
    }
}

mDeclarePluginFactory(SmearPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
SmearPluginFactory::describe(ImageEffectDescriptor &desc)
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

void
SmearPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                      ContextEnum context)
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
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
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
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamCenter);
        param->setLabel(kParamCenterLabel);
        param->setHint(kParamCenterHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        // Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
        if ( param->supportsDefaultCoordinateSystem() ) {
            param->setDefaultCoordinateSystem(eCoordinatesNormalised); // no need of kParamDefaultsNormalised
        } else {
            gHostSupportsDefaultCoordinateSystem = false; // no multithread here, see kParamDefaultsNormalised
        }
        param->setDefault(0.5, 0.5);
        param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
        param->setIncrement(1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamLength);
        param->setLabel(kParamLengthLabel);
        param->setHint(kParamLengthHint);
        param->setDefault(5.);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0., 100.);
        if (page) {
            page->addChild(*param);
        }
    }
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
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamBlackOutside);
        param->setLabel(kParamBlackOutsideLabel);
        param->setHint(kParamBlackOutsideHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskMixDescribeParams(desc, page);

    // Some hosts (e.g. Resolve) may not support normalized defaults (setDefaultCoordinateSystem(eCoordinatesNormalised))
    if (!gHostSupportsDefaultCoordinateSystem) {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamDefaultsNormalised);
        param->setDefault(true);
        param->setEvaluateOnChange(false);
        param->setIsSecretAndDisabled(true);
        param->setIsPersistent(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
} // SmearPluginFactory::describeInContext

ImageEffect*
SmearPluginFactory::createInstance(OfxImageEffectHandle handle,
                                   ContextEnum /*context*/)
{
    return new SmearPlugin(handle);
}

static SmearPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
