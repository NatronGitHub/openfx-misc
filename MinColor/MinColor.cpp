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
 * OFX MinColor plugin: offset the image so that its darkest value becomes a target value.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MIN, INT_MAX
#include <algorithm>
#include <string>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"
#include "ofxsAnalysisScope.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "MinColorOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Add Delta to the selected channels (Modify), so that the darkest value of the image can be moved to " \
    "a target value, e.g. to set the black level of a scan.\n\n" \
    "Find Pixel Delta computes Delta = Target - the smallest value of the channels checked in Search, over " \
    "all the pixels of the input at the current frame, and sets it as a key of Delta at that frame; Find " \
    "Pixel Delta (Sequence) does it at every frame of the input. Delta can also be set by hand.\n\n" \
    "Direction limits when Delta is added: Up only when it is positive (the darkest value is below the " \
    "target), Down only when it is negative, Both always."
#define kPluginIdentifier "net.sf.openfx.MinColor"
// History:
// version 1.0: initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamSearchR "searchR"
#define kParamSearchG "searchG"
#define kParamSearchB "searchB"
#define kParamSearchA "searchA"
#define kParamSearchLabel "Search"
#define kParamSearchHint "The channels in which Find Pixel Delta looks for the darkest value."

#define kParamTarget "target"
#define kParamTargetLabel "Target"
#define kParamTargetHint "The value that the darkest value becomes: Find Pixel Delta sets Delta to Target minus the darkest value."

#define kParamDirection "direction"
#define kParamDirectionLabel "Direction"
#define kParamDirectionHint "When Delta is added: only when it is positive (Up), only when it is negative (Down), or always (Both)."
#define kParamDirectionOptionUp "Up", "Add Delta only when it is positive.", "up"
#define kParamDirectionOptionDown "Down", "Add Delta only when it is negative.", "down"
#define kParamDirectionOptionBoth "Both", "Always add Delta.", "both"

enum DirectionEnum
{
    eDirectionUp = 0,
    eDirectionDown,
    eDirectionBoth,
};

#define kParamPixelDelta "pixelDelta"
#define kParamPixelDeltaLabel "Delta"
#define kParamPixelDeltaHint "The value added to the selected channels (Modify), set by Find Pixel Delta or by hand."

#define kParamFindPixelDelta "findPixelDelta"
#define kParamFindPixelDeltaLabel "Find Pixel Delta"
#define kParamFindPixelDeltaHint "Set Delta, at the current frame, to Target minus the darkest value of the Search channels of the input (NaN and infinite values are ignored)."

#define kParamFindPixelDeltaSequence "findPixelDeltaSequence"
#define kParamFindPixelDeltaSequenceLabel "Find Pixel Delta (Sequence)"
#define kParamFindPixelDeltaSequenceHint "Set a key of Delta at each frame of the input, to Target minus the darkest value of the Search channels at that frame."

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

class MinColorProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    OfxsProcessChannels _process;
    float _delta;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe;

public:
    MinColorProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _delta(0.f)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
    {
        OfxsProcessChannels all = { true, true, true, true };
        _process = all;
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v, bool maskInvert, bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const OfxsProcessChannels& process,
                   double delta,
                   double mix)
    {
        _process = process;
        _delta = (float)delta;
        _mix = mix;
    }
};

template <class PIX, int nComponents, int maxValue>
class MinColorProcessor
    : public MinColorProcessorBase
{
public:
    MinColorProcessor(ImageEffect &instance)
        : MinColorProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        ofxsProcessRGBA<nComponents>(*this, _process.r, _process.g, _process.b, _process.a, procWindow, rs);
    }

public:
    // the template below would hide ImageProcessor::process() (-Woverloaded-virtual)
    using ImageProcessor::process;

    // called by ofxsProcessRGBA()
    template<bool processR, bool processG, bool processB, bool processA>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        assert(_dstImg);
        const bool process[4] = { processR, processG, processB, processA };
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, false, 3);
                for (int c = 0; c < 4; ++c) {
                    tmpPix[c] = process[c] ? unpPix[c] + _delta : unpPix[c];
                }
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, false, 3, false, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        MaskClampEnum::eMaskClampWeight); // the weight mask x Mix is clamped to [0, 1]
                ofxsCopyBackUnprocessedChannels<PIX, nComponents, processR, processG, processB, processA>(srcPix, dstPix);
                dstPix += nComponents;
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class MinColorPlugin
    : public ImageEffect
{
public:
    MinColorPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || OFX_COMPONENTS_OK(_dstClip->getPixelComponents())) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents())) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _process = ofxsProcessFetchParams(*this);
        _search[0] = fetchBooleanParam(kParamSearchR);
        _search[1] = fetchBooleanParam(kParamSearchG);
        _search[2] = fetchBooleanParam(kParamSearchB);
        _search[3] = fetchBooleanParam(kParamSearchA);
        _target = fetchDoubleParam(kParamTarget);
        _direction = fetchChoiceParam(kParamDirection);
        _pixelDelta = fetchDoubleParam(kParamPixelDelta);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        assert(_search[0] && _search[1] && _search[2] && _search[3] && _target && _direction && _pixelDelta && _mix && _maskInvert && _maskFringe);
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(MinColorProcessorBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    // the Delta that is added at time (0 where Direction excludes it)
    double getDelta(double time) const;

    // set Delta at time from the input image at time; false if there is no input or no pixel to search
    bool findPixelDelta(double time, const OfxPointD& renderScale);

    // the frames of Find Pixel Delta (Sequence), as ints (first > last if there are none)
    void getSequenceRange(double time, int* first, int* last);

private:
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    OfxsProcessParams _process;
    BooleanParam* _search[4];
    DoubleParam* _target;
    ChoiceParam* _direction;
    DoubleParam* _pixelDelta;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
};

void
MinColorPlugin::setupAndProcess(MinColorProcessorBase &processor,
                            const RenderArguments &args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth = dst->getPixelDepth();
    PixelComponentEnum dstComponents = dst->getPixelComponents();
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
        if ( (src->getPixelDepth() != dstBitDepth) || (src->getPixelComponents() != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time) );
    }
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.setValues( _process.atTime(time), getDelta(time), _mix->getValueAtTime(time) );
    processor.process();
}

template <int nComponents>
void
MinColorPlugin::renderInternal(const RenderArguments &args,
                           BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        MinColorProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        MinColorProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        MinColorProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
MinColorPlugin::render(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(OFX_COMPONENTS_OK(dstComponents));
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentAlpha) {
        renderInternal<1>(args, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentRGB);
        renderInternal<3>(args, dstBitDepth);
    }
}

bool
MinColorPlugin::isIdentity(const IsIdentityArguments &args,
                       Clip * &identityClip,
                       double & /*identityTime*/
                       , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;

    if ( (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) || (getDelta(time) == 0.) ||
         ( _srcClip && _srcClip->isConnected() &&
           ofxsProcessChannelsNone( _process.atTime(time), (int)_srcClip->getPixelComponentCount() ) ) ||
         ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

double
MinColorPlugin::getDelta(double time) const
{
    const double delta = _pixelDelta->getValueAtTime(time);

    switch ( (DirectionEnum)_direction->getValueAtTime(time) ) {
    case eDirectionUp:
        return (delta > 0.) ? delta : 0.;
    case eDirectionDown:
        return (delta < 0.) ? delta : 0.;
    case eDirectionBoth:
        break;
    }

    return delta;
}

// the smallest value of the searched channels (search[c] for the RGBA channel c) in the whole image
template <class PIX, int nComponents, int maxValue>
static bool
imageMinimum(const Image& img,
             const OfxRectI& b, //!< the scanned window, inside the image bounds
             const bool search[4],
             double* minimum)
{
    // the RGBA channel of each component: A for an alpha image, R and G for XY, R, G, B (and A)
    int channel[4] = {0, 1, 2, 3};
    if (nComponents == 1) {
        channel[0] = 3;
    }
    bool found = false;
    double m = DBL_MAX;
    for (int y = b.y1; y < b.y2; ++y) {
        const PIX* pix = (const PIX*)img.getPixelAddress(b.x1, y);
        if (!pix) {
            continue;
        }
        for (int x = b.x1; x < b.x2; ++x, pix += nComponents) {
            for (int c = 0; c < nComponents; ++c) {
                if ( search[channel[c]] ) {
                    const double v = pix[c] / (double)maxValue;
                    if ( (v < m) && std::isfinite(v) ) { // NaN and infinite values are skipped
                        m = v;
                        found = true;
                    }
                }
            }
        }
    }
    *minimum = m;

    return found;
}

bool
MinColorPlugin::findPixelDelta(double time,
                               const OfxPointD& renderScale)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    // fetch the Region of Definition: outside a render there is no Region of Interest, which is what
    // clipGetImage fetches without a region (OFX spec)
    const OfxRectD rod = _srcClip->getRegionOfDefinition(time);
    auto_ptr<const Image> src( _srcClip->fetchImage(time, rod) );
    if ( !src.get() ) {
        return false;
    }
    // scan only the pixels inside the RoD, at the render scale of the action: a host may pad the image outside it
    OfxRectI window;
    Coords::toPixelEnclosing(rod, renderScale, src->getPixelAspectRatio(), &window);
    if ( !Coords::rectIntersection(window, src->getBounds(), &window) ) {
        return false;
    }
    bool search[4];
    for (int c = 0; c < 4; ++c) {
        search[c] = _search[c]->getValueAtTime(time);
    }
    double minimum = 0.;
    bool found = false;
    const int n = src->getPixelComponentCount();
    switch ( src->getPixelDepth() ) {
    case eBitDepthUByte:
        found = (n == 4) ? imageMinimum<unsigned char, 4, 255>(*src, window, search, &minimum) :
                (n == 3) ? imageMinimum<unsigned char, 3, 255>(*src, window, search, &minimum) :
                (n == 2) ? imageMinimum<unsigned char, 2, 255>(*src, window, search, &minimum) :
                imageMinimum<unsigned char, 1, 255>(*src, window, search, &minimum);
        break;
    case eBitDepthUShort:
        found = (n == 4) ? imageMinimum<unsigned short, 4, 65535>(*src, window, search, &minimum) :
                (n == 3) ? imageMinimum<unsigned short, 3, 65535>(*src, window, search, &minimum) :
                (n == 2) ? imageMinimum<unsigned short, 2, 65535>(*src, window, search, &minimum) :
                imageMinimum<unsigned short, 1, 65535>(*src, window, search, &minimum);
        break;
    case eBitDepthFloat:
        found = (n == 4) ? imageMinimum<float, 4, 1>(*src, window, search, &minimum) :
                (n == 3) ? imageMinimum<float, 3, 1>(*src, window, search, &minimum) :
                (n == 2) ? imageMinimum<float, 2, 1>(*src, window, search, &minimum) :
                imageMinimum<float, 1, 1>(*src, window, search, &minimum);
        break;
    default:
        return false;
    }
    if (found) {
        _pixelDelta->setValueAtTime( time, _target->getValueAtTime(time) - minimum );
    }

    return found;
}

void
MinColorPlugin::changedParam(const InstanceChangedArgs &args,
                             const std::string &paramName)
{
    if (args.reason != eChangeUserEdit) {
        return;
    }
    if ( (paramName != kParamFindPixelDelta) && (paramName != kParamFindPixelDeltaSequence) ) {
        return;
    }
    const char* what = (paramName == kParamFindPixelDelta) ? "Find Pixel Delta" : "Find Pixel Delta (Sequence)";
    if ( !_srcClip || !_srcClip->isConnected() ) {
        sendMessage(Message::eMessageError, "", std::string(what) + ": no input connected.");

        return;
    }
    bool found = false;
    bool cancelled = false;
    if (paramName == kParamFindPixelDelta) {
        found = findPixelDelta(args.time, args.renderScale);
    } else {
        int tmin, tmax;
        getSequenceRange(args.time, &tmin, &tmax);
        if (tmin > tmax) {
            sendMessage(Message::eMessageError, "", std::string(what) + ": the input's frame range has no whole frame.");

            return;
        }
        // restored on exit, cancel or exception (issue #237)
        ProgressScope progress(*this, what);
        EditBlock eb(*this, kParamFindPixelDeltaSequence);
        // t is wider than int, so that ++t cannot overflow if tmax is INT_MAX
        for (long long t = tmin; t <= tmax; ++t) {
            if ( findPixelDelta( (double)t, args.renderScale ) ) {
                found = true;
            }
            if ( (tmax > tmin) && !progressUpdate( double(t - tmin) / double(tmax - tmin) ) ) {
                cancelled = true;
                break;
            }
        }
    }
    // (after the progress and the edit block are closed)
    if (!found && !cancelled) {
        sendMessage(Message::eMessageError, "", std::string(what) + ": no input pixel in the Search channels.");
    }
}

void
MinColorPlugin::getSequenceRange(double time,
                                 int* first,
                                 int* last)
{
    // the frame range of the input (kOfxImageEffectPropFrameRange: "the first frame [and] the last frame
    // for which the clip can produce valid data"); an unbounded one (a generator) is limited to the
    // timeline's bounds, or to the frame of the click (time) if the host has no timeline
    OfxRangeD range = _srcClip->getFrameRange();
    if ( !std::isfinite(range.min) || !std::isfinite(range.max) ||
         (range.min <= INT_MIN) || (range.max >= INT_MAX) ) {
        double t1 = time, t2 = time;
        if (getImageEffectHostDescription()->supportsTimeLineSuite) {
            timeLineGetBounds(t1, t2);
        }
        range.min = (std::max)(range.min, t1);
        range.max = (std::min)(range.max, t2);
    }
    // clamp before converting to int (an empty range gives first > last)
    *first = (int)(std::max)( (double)INT_MIN, (std::min)( (double)INT_MAX, std::ceil(range.min) ) );
    *last = (int)(std::max)( (double)INT_MIN, (std::min)( (double)INT_MAX, std::floor(range.max) ) );
}

mDeclarePluginFactory(MinColorPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
MinColorPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(true); // Find Pixel Delta (Sequence) reads every frame
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

void
MinColorPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                     ContextEnum context)
{
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(true);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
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

    PageParamDescriptor *page = desc.definePageParam("Controls");

    {
        const char* names[4] = { kParamSearchR, kParamSearchG, kParamSearchB, kParamSearchA };
        const char* labels[4] = { "Search R", "G", "B", "A" };
        for (int c = 0; c < 4; ++c) {
            BooleanParamDescriptor* param = desc.defineBooleanParam(names[c]);
            param->setLabel(labels[c]);
            param->setHint(kParamSearchHint);
            param->setDefault(c < 3);
            param->setAnimates(false);
            if (c < 3) {
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
    // Modify: all four channels by default
    ofxsProcessDescribeParams(desc, page, ProcessAlphaEnum::eProcessAlphaChecked);
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamTarget);
        param->setLabel(kParamTargetLabel);
        param->setHint(kParamTargetHint);
        param->setDefault(0.095);
        param->setRange(-DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamDirection);
        param->setLabel(kParamDirectionLabel);
        param->setHint(kParamDirectionHint);
        assert(param->getNOptions() == eDirectionUp);
        param->appendOption(kParamDirectionOptionUp);
        assert(param->getNOptions() == eDirectionDown);
        param->appendOption(kParamDirectionOptionDown);
        assert(param->getNOptions() == eDirectionBoth);
        param->appendOption(kParamDirectionOptionBoth);
        param->setDefault( (int)eDirectionUp );
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamPixelDelta);
        param->setLabel(kParamPixelDeltaLabel);
        param->setHint(kParamPixelDeltaHint);
        param->setDefault(0.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 1.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamFindPixelDelta);
        param->setLabel(kParamFindPixelDeltaLabel);
        param->setHint(kParamFindPixelDeltaHint);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamFindPixelDeltaSequence);
        param->setLabel(kParamFindPixelDeltaSequenceLabel);
        param->setHint(kParamFindPixelDeltaSequenceHint);
        if (page) {
            page->addChild(*param);
        }
    }
    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsMixDescribeParams(desc, page);
}

ImageEffect*
MinColorPluginFactory::createInstance(OfxImageEffectHandle handle,
                                  ContextEnum /*context*/)
{
    return new MinColorPlugin(handle);
}

static MinColorPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
