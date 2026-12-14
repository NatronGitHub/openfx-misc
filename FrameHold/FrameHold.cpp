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
 * OFX FrameHold plugin.
 */

#include <algorithm>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <cmath>
#include <string>
#include <stdio.h> // for snprintf & _snprintf
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  if defined(_MSC_VER) && _MSC_VER < 1900
#    define snprintf _snprintf
#  endif
#endif // defined(_WIN32) || defined(__WIN32__) || defined(WIN32)

#include "ofxsProcessing.H"
#include "ofxsCopier.h"
#include "ofxsMacros.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "FrameHoldOFX"
#define kPluginGrouping "Time"
#define kPluginDescription "Hold a given frame for the input clip indefinitely, or use a subsample of the input frames and hold them for several frames."
#define kPluginIdentifier "net.sf.openfx.FrameHold"
// History:
// version 1.0: initial version
// version 1.1: render copies the Source at the source time (it wrote nothing): the spec says that the
//              host should not call render after isIdentity returns true, but some hosts (e.g. hostDemo) do;
//              a NULL Source image (disconnected input) renders black instead of crashing (SupportExt copyPixels);
//              the sublabel shows the frame as the host displays it (kOfxImageClipPropDisplayTimeOffset, display only);
//              a "Set to Current Frame" button sets First Frame; on Natron >= 2.6, connecting the Source sets First Frame
//              to the current frame if it was never set (#307)
// version 2.0: First Frame and Increment are fractional, and a Mode parameter (first) says how they are used:
//              Whole Frames (the default) truncates them toward zero, Fractional Time uses them as they are
//              (#598). With whole values, both modes and version 1 hold the same frames. Version 1 (integer
//              First Frame and Increment) is kept, obsolete, for old projects. Increment may be negative
//              (#686): the earliest multiple that is not before the current frame is held.
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamRoundingMode "roundingMode"
#define kParamRoundingModeLabel "Mode"
#define kParamRoundingModeHint "How First Frame and Increment are used."
#define kParamRoundingModeOptionWhole "Whole Frames", "Truncate First Frame and Increment toward zero to whole numbers of frames (e.g. 5.75 gives 5, -2.75 gives -2), so that only whole input frames are held.", "whole"
#define kParamRoundingModeOptionFractional "Fractional Time", "Use the exact First Frame and Increment, which may hold the input at times between frames.", "fractional"

enum RoundingModeEnum
{
    eRoundingModeWhole = 0,
    eRoundingModeFractional,
};

#define kParamRoundingModeDefault eRoundingModeWhole

// the first major version with a fractional First Frame and Increment, and the Mode
static constexpr unsigned kVersionFractional = 2;

#define kParamFirstFrame "firstFrame"
#define kParamFirstFrameLabel "First Frame"
#define kParamFirstFrameHint "Reference input frame (the frame to hold if increment is 0). On Natron 2.6 and later, connecting the Source sets it to the current frame if it was never set."
#define kParamFirstFrameDefault 0
// Whether First Frame was set: by the user, by Set to Current Frame, or from the current frame when the Source
// was connected. Secret, saved with the project.
#define kParamFirstFrameInitialised "firstFrameInitialised"
#define kParamSetToCurrentFrame "setToCurrentFrame"
#define kParamSetToCurrentFrameLabel "Set to Current Frame"
#define kParamSetToCurrentFrameHint "Set First Frame to the current frame, within the frame range of the Source (a key at that frame if First Frame is animated)."
#define kParamIncrement "increment"
#define kParamIncrementLabel "Increment"
#define kParamIncrementHint "If Increment is 0, only First Frame is held. Otherwise, only the frames First Frame plus a whole multiple of Increment are used: with a positive Increment, the latest of them that is not after the current frame is held; with a negative one, the earliest of them that is not before it."
#define kParamIncrementHintV1 "If Increment is 0, only First Frame is held. If it is positive, First Frame plus every multiple of Increment is held for Increment frames afterwards."

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class FrameHoldPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    FrameHoldPlugin(OfxImageEffectHandle handle,
                    unsigned majorVersion)
        : ImageEffect(handle)
        , _majorVersion(majorVersion)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _firstFrame(NULL)
        , _increment(NULL)
        , _firstFrameV2(NULL)
        , _incrementV2(NULL)
        , _roundingMode(NULL)
        , _firstFrameInitialised(NULL)
        , _sublabel(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentAlpha ||
                             _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentAlpha ||
                               _srcClip->getPixelComponents() == ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );

        if (_majorVersion >= kVersionFractional) {
            _roundingMode = fetchChoiceParam(kParamRoundingMode);
            _firstFrameV2 = fetchDoubleParam(kParamFirstFrame);
            _incrementV2 = fetchDoubleParam(kParamIncrement);
        } else {
            _firstFrame = fetchIntParam(kParamFirstFrame);
            _increment = fetchIntParam(kParamIncrement);
        }
        _firstFrameInitialised = fetchBooleanParam(kParamFirstFrameInitialised);
        _sublabel = fetchStringParam(kNatronOfxParamStringSublabelName);
        assert( ( (_firstFrame && _increment) || (_firstFrameV2 && _incrementV2 && _roundingMode) ) &&
                _firstFrameInitialised && _sublabel );

        // finally
        syncPrivateData();
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /** Override the get frames needed action */
    virtual void getFramesNeeded(const FramesNeededArguments &args, FramesNeededSetter &frames) OVERRIDE FINAL;

    /* override is identity */
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        updateSublabel(0.);
    }

private:
    // First Frame and Increment at time t, as they are used (truncated in Whole Frames mode)
    void getFirstFrameAndIncrement(double t, double& firstFrame, double& increment) const;

    double getSourceTime(double time) const;

    // the number of keys of First Frame
    int getFirstFrameNumKeys() const;

    void updateSublabel(double time);

    void setFirstFrameToCurrentFrame(double time);

    static bool hostSkipsChangedClipOnLoad();

private:
    const unsigned _majorVersion;
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;            /**< @brief Mandated output clips */
    Clip *_srcClip;            /**< @brief Mandated input clips */
    IntParam  *_firstFrame;    /**< @brief version 1 */
    IntParam  *_increment;     /**< @brief version 1 */
    DoubleParam *_firstFrameV2; /**< @brief version 2: maybe fractional */
    DoubleParam *_incrementV2;  /**< @brief version 2: maybe fractional */
    ChoiceParam *_roundingMode; /**< @brief version 2 */
    BooleanParam *_firstFrameInitialised;
    StringParam *_sublabel;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

void
FrameHoldPlugin::getFirstFrameAndIncrement(double t,
                                           double& firstFrame,
                                           double& increment) const
{
    if (_majorVersion < kVersionFractional) {
        // version 1 has no Mode: its integer values are whole numbers of frames
        firstFrame = _firstFrame->getValueAtTime(t);
        increment = _increment->getValueAtTime(t);

        return;
    }
    firstFrame = _firstFrameV2->getValueAtTime(t);
    increment = _incrementV2->getValueAtTime(t);
    if (static_cast<RoundingModeEnum>( _roundingMode->getValueAtTime(t) ) == eRoundingModeWhole) {
        firstFrame = std::trunc(firstFrame);
        increment = std::trunc(increment);
    }
}

// figure the frame we should be retiming from: First Frame, or with an Increment, First Frame plus the
// multiple of Increment given by the floor of (t - First Frame) / Increment: with a positive Increment,
// the latest of them that is not after t, with a negative one (version 2), the earliest of them that is
// not before t (the same in both modes: only the values differ)
double
FrameHoldPlugin::getSourceTime(double t) const
{
    double firstFrame, increment;

    getFirstFrameAndIncrement(t, firstFrame, increment);
    if ( !std::isfinite(firstFrame) ) {
        // a non-finite First Frame (from an expression or a link): hold the default frame
        firstFrame = kParamFirstFrameDefault;
    }
    if (increment == 0.) {
        return firstFrame;
    }
    // At an exact multiple of a fractional Increment, the quotient may be just below a whole number
    // (e.g. 33 / 1.1 or (2 - 0.1) / 0.1): add a small relative epsilon before the floor, so that the
    // multiple itself is held.
    const double q = (t - firstFrame) / increment;
    const double sourceTime = firstFrame + increment * std::floor( q + 1e-9 * std::max( 1., std::abs(q) ) );

    // a NaN Increment, a tiny one that overflows the quotient, or an infinite one (inf * 0): hold First Frame
    return std::isfinite(sourceTime) ? sourceTime : firstFrame;
}

int
FrameHoldPlugin::getFirstFrameNumKeys() const
{
    return (_majorVersion >= kVersionFractional) ? _firstFrameV2->getNumKeys() : _firstFrame->getNumKeys();
}

void
FrameHoldPlugin::updateSublabel(double time)
{
    char label[80];
    double firstFrame, increment;

    getFirstFrameAndIncrement(time, firstFrame, increment);
    // First Frame is stored in the OFX time domain of the Source clip (never convert it), but it is shown
    // as the host displays it: add the display time offset of the clip the time refers to (the Source).
    // It is 0 on hosts that do not set kOfxImageClipPropDisplayTimeOffset (OFX 1.4 hosts).
    Clip* clip = _srcClip ? _srcClip : _dstClip;
    double displayFirstFrame = firstFrame + clip->getDisplayTimeOffset();
    if (increment == 0.) {
        snprintf(label, sizeof(label), "frame %.10g", displayFirstFrame);
    } else {
        // a negative Increment in parentheses: "frame 10+n*(-3)"
        snprintf(label, sizeof(label), (increment < 0.) ? "frame %.10g+n*(%.10g)" : "frame %.10g+n*%.10g",
                 displayFirstFrame, increment);
    }
    _sublabel->setValue(label);
}

// Set First Frame to the frame at time (the current frame of the host, from an instance changed action),
// rounded to the nearest frame and clamped to the frame range of the Source if it is connected (as
// FrameRange does). If First Frame is animated, the key is at the current frame (rounded, not clamped),
// with the clamped value.
void
FrameHoldPlugin::setFirstFrameToCurrentFrame(double time)
{
    const int currentFrame = static_cast<int>( std::floor(time + 0.5) );
    int frame = currentFrame;

    if ( _srcClip && _srcClip->isConnected() ) {
        const OfxRangeD range = _srcClip->getFrameRange();
        const double first = std::ceil(range.min);
        const double last = std::floor(range.max);
        if (first <= last) {
            frame = static_cast<int>( std::max( first, std::min(last, static_cast<double>(frame)) ) );
        }
    }
    if (_majorVersion >= kVersionFractional) {
        if (_firstFrameV2->getNumKeys() > 0) {
            _firstFrameV2->setValueAtTime(currentFrame, frame);
        } else {
            _firstFrameV2->setValue(frame);
        }
    } else if (_firstFrame->getNumKeys() > 0) {
        _firstFrame->setValueAtTime(currentFrame, frame);
    } else {
        _firstFrame->setValue(frame);
    }
    _firstFrameInitialised->setValue(true);
    // the instance changed action of this plugin edit does not update the sublabel
    updateSublabel(time);
}

// Whether the host does not call the clip changed action while it loads a project, so that changedClip only
// sees connections made by the user. The OFX spec counts "loading values from files or presets" as user edits
// (kOfxChangeUserEdited, ofxCore.h), and an old project has no firstFrameInitialised to protect its First
// Frame: only Natron 2.6 and later are known to skip it.
bool
FrameHoldPlugin::hostSkipsChangedClipOnLoad()
{
    const ImageEffectHostDescription& host = *getImageEffectHostDescription();

#ifdef OFX_EXTENSIONS_NATRON
    // isNatron (kNatronOfxHostIsNatron) is also set when Natron gives another host name to the
    // plug-in, and the host version is then still Natron's
    const bool isNatron = host.isNatron;
#else
    const bool isNatron = (host.hostName == "fr.inria.Natron");
#endif

    return isNatron &&
           ( (host.versionMajor > 2) || ( (host.versionMajor == 2) && (host.versionMinor >= 6) ) );
}

void
FrameHoldPlugin::getFramesNeeded(const FramesNeededArguments &args,
                                 FramesNeededSetter &frames)
{
    double sourceTime = getSourceTime(args.time);
    OfxRangeD range;

    range.min = sourceTime;
    range.max = sourceTime;
    frames.setFramesNeeded(*_srcClip, range);
}

// the overridden render function
void
FrameHoldPlugin::render(const RenderArguments &args)
{
    // isIdentity is always true, and the spec says that the host should not call render after
    // isIdentity returns true, but some hosts (e.g. hostDemo) do: copy the identity result (the
    // Source at the source time), for robustness
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                               _srcClip->fetchImage( getSourceTime(args.time) ) : 0 );
    if ( src.get() ) {
        checkBadRenderScaleOrField(src, args);
        if ( (src->getPixelDepth() != dst->getPixelDepth()) || (src->getPixelComponents() != dst->getPixelComponents()) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    copyPixels( *this, args.renderWindow, args.renderScale, src.get(), dst.get() );
}

// overridden is identity
bool
FrameHoldPlugin::isIdentity(const IsIdentityArguments &args,
                            Clip * &identityClip,
                            double &identityTime
                            , int& /*view*/, std::string& /*plane*/)
{
    identityClip = _srcClip;
    identityTime = getSourceTime(args.time);

    return true;
}

bool
FrameHoldPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                       OfxRectD &rod)
{
    rod = _srcClip->getRegionOfDefinition( getSourceTime(args.time) );

    return true;
}

void
FrameHoldPlugin::changedParam(const InstanceChangedArgs &args,
                              const std::string &paramName)
{
    if ( (paramName == kParamFirstFrame) && (args.reason == eChangeUserEdit) ) {
        // a value set by the user (or loaded with a project) is never replaced on connect
        if ( !_firstFrameInitialised->getValue() ) {
            _firstFrameInitialised->setValue(true);
        }
        updateSublabel(args.time);
    } else if ( ( (paramName == kParamIncrement) || (paramName == kParamRoundingMode) ) &&
                (args.reason == eChangeUserEdit) ) {
        updateSublabel(args.time);
    } else if ( (paramName == kParamSetToCurrentFrame) && (args.reason == eChangeUserEdit) ) {
        setFirstFrameToCurrentFrame(args.time);
    }
}

void
FrameHoldPlugin::changedClip(const InstanceChangedArgs &args,
                             const std::string &clipName)
{
    if ( (clipName != kOfxImageEffectSimpleSourceClipName) || (args.reason != eChangeUserEdit) ) {
        return;
    }
    // As FrameRange does with its range: when the Source is connected and First Frame was never set, hold the
    // current frame rather than frame 0, which is usually outside the input range (#307). Loading a project
    // is a user edit too (ofxCore.h, kOfxChangeUserEdited), so this only runs on hosts that do not call
    // changedClip while loading, and firstFrameInitialised keeps a First Frame that was set. First Frame must
    // also still be its default: an old project has no flag, and a value set from a script, an expression or
    // a link does not set it.
    if ( hostSkipsChangedClipOnLoad() && _srcClip && _srcClip->isConnected() &&
         !_firstFrameInitialised->getValue() && (getFirstFrameNumKeys() == 0) &&
         ( ( (_majorVersion >= kVersionFractional) ? _firstFrameV2->getValue() : _firstFrame->getValue() ) ==
           kParamFirstFrameDefault ) ) {
        setFirstFrameToCurrentFrame(args.time);

        return;
    }
    // the display time offset is a clip property: refresh the sublabel when the Source changes
    updateSublabel(args.time);
}

mDeclarePluginFactoryVersioned(FrameHoldPluginFactory,; , {});
template<unsigned int majorVersion>
void
FrameHoldPluginFactory<majorVersion>::load()
{
    ofxsThreadSuiteCheck();
    // we can't be used on hosts that don't perfrom temporal clip access
    if (!getImageEffectHostDescription()->temporalClipAccess) {
        throw Exception::HostInadequate("Need random temporal image access to work");
    }
}

/** @brief The basic describe function, passed a plugin descriptor */
template<unsigned int majorVersion>
void
FrameHoldPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // version 1 (Natron 2.5 and earlier) is kept for old projects
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // Say we are a filer context
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    // Add supported pixel depths
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(true); // say we will be doing random time access on clips
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    // we can't be used on hosts that don't perfrom temporal clip access
    if (!getImageEffectHostDescription()->temporalClipAccess) {
        throw Exception::HostInadequate("Need random temporal image access to work");
    }
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

/** @brief The describe in context function, passed a plugin descriptor and a context */
template<unsigned int majorVersion>
void
FrameHoldPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                          ContextEnum /*context*/)
{
    // we are a transition, so define the sourceTo input clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(true); // say we will be doing random time access on this clip
    srcClip->setSupportsTiles(kSupportsTiles);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // roundingMode (version 2), first (the reference knob order)
    if (majorVersion >= kVersionFractional) {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamRoundingMode);
        param->setLabel(kParamRoundingModeLabel);
        param->setHint(kParamRoundingModeHint);
        assert(param->getNOptions() == eRoundingModeWhole);
        param->appendOption(kParamRoundingModeOptionWhole);
        assert(param->getNOptions() == eRoundingModeFractional);
        param->appendOption(kParamRoundingModeOptionFractional);
        param->setDefault( (int)kParamRoundingModeDefault );
        if (page) {
            page->addChild(*param);
        }
    }

    // firstFrame: fractional in version 2
    if (majorVersion >= kVersionFractional) {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamFirstFrame);
        param->setLabel(kParamFirstFrameLabel);
        param->setHint(kParamFirstFrameHint);
        param->setDefault(kParamFirstFrameDefault);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(0., 100.);
        param->setIncrement(1.);
        param->setAnimates(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    } else {
        IntParamDescriptor *param = desc.defineIntParam(kParamFirstFrame);
        param->setLabel(kParamFirstFrameLabel);
        param->setHint(kParamFirstFrameHint);
        param->setDefault(kParamFirstFrameDefault);
        param->setAnimates(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }

    // setToCurrentFrame
    {
        PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamSetToCurrentFrame);
        param->setLabel(kParamSetToCurrentFrameLabel);
        param->setHint(kParamSetToCurrentFrameHint);
        if (page) {
            page->addChild(*param);
        }
    }

    // firstFrameInitialised
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamFirstFrameInitialised);
        param->setDefault(false);
        param->setIsSecretAndDisabled(true); // always secret
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }

    // increment: fractional in version 2
    if (majorVersion >= kVersionFractional) {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamIncrement);
        param->setLabel(kParamIncrementLabel);
        param->setHint(kParamIncrementHint);
        param->setDefault(0.);
        param->setRange(-DBL_MAX, DBL_MAX); // negative: hold the earliest multiple that is not before the frame (#686)
        param->setDisplayRange(0., 100.);
        param->setIncrement(1.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    } else {
        IntParamDescriptor *param = desc.defineIntParam(kParamIncrement);
        param->setLabel(kParamIncrementLabel);
        param->setHint(kParamIncrementHintV1);
        param->setDefault(0);
        param->setRange(0, INT_MAX);
        param->setDisplayRange(0, INT_MAX);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    // sublabel
    {
        StringParamDescriptor* param = desc.defineStringParam(kNatronOfxParamStringSublabelName);
        param->setIsSecretAndDisabled(true); // always secret
        param->setIsPersistent(false);
        param->setEvaluateOnChange(false);
        param->setDefault("frame 0");
        if (page) {
            page->addChild(*param);
        }
    }
} // FrameHoldPluginFactory::describeInContext

/** @brief The create instance function, the plugin must return an object derived from the \ref ImageEffect class */
template<unsigned int majorVersion>
ImageEffect*
FrameHoldPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                     ContextEnum /*context*/)
{
    return new FrameHoldPlugin(handle, majorVersion);
}

static FrameHoldPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
static FrameHoldPluginFactory<1> p_v1(kPluginIdentifier, kPluginVersionMinorV1);
mRegisterPluginFactoryInstance(p_v1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
