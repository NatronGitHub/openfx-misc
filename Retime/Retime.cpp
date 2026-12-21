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
 * OFX Retime plugin.
 * Plays the input clip at another speed.
 */

/*
   TODO: this plugin has to be improved a lot
   - propose a "timewarp" curve (as ParametricParam)
   - shutter time for the Box filter (it is one output frame)
   - handle fielded input correctly

   - retiming based on optical flow computation will be done separately
 */

#include <cmath> // for floor
#include <cfloat> // DBL_MAX
#include <cassert>
#include <climits> // INT_MAX
#include <algorithm> // std::sort
#include <map>
#include <optional>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"

#include "ofxsProcessing.H"
#include "ofxsImageBlender.H"
#include "ofxsCopier.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsParamHelpers.h"
#include "ofxsTime.h"
#include "../FrameRange/FrameRangeBeforeAfter.h"

using namespace OFX;
using namespace OFX::FrameRangeBeforeAfter;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "RetimeOFX"
#define kPluginGrouping "Time"
#define kPluginDescription "Plays the input clip at another speed.\n" \
    "In the general context (e.g. in Natron), the output frame range (from version 2; version 1 keeps the input frame range) starts with the input frame range, and lasts as long as it takes to play the input frame range at the given Speed (e.g. twice as long at speed 0.5), forwards, or backwards with Reverse input. It is the input frame range if the speed is 0 or negative, or so small that the output would last more than 1000 times the input or 100000 frames. An animated speed, or one driven by an expression, is integrated numerically over at most that many frames, which may take a moment with slow expressions. On hosts without parametric parameters, the Duration parameter sets it instead.\n" \
    "The Before and After parameters set what is read when the source frame falls outside the frame range of the input clip: the input frame itself (Original), the first or last frame (Hold), transparent black (Black), or frames repeated from the input range (Loop, Bounce).\n" \
    "Before and After refer to the source frame range, not to the output: when the input is played backwards (Reverse input, or a negative speed or warp slope), Before sets what is shown at the end of the output.\n" \
    "With Timing: Input frame (from version 2), the Input frame parameter gives the input frame shown at each time, read as it is (Before and After are not used), and the output frame range is the input's. When Timing is set to Input frame and Input frame has never been set (no keys, value 0), it gets two keys, at the first and last frames of the input (of the project if the input has a single frame, no bounded frame range, or is disconnected), each with that frame as its value, so that the input plays at its own timing until the curve is edited."

#define kPluginIdentifier "net.sf.openfx.Retime"
// History:
// version 1.0: initial version
// version 1.1: a NULL Source image (disconnected input) renders black instead of crashing; the Box filter, and
//              the Before and After parameters (default Original: the behaviour without them) (#309).
// version 2.0: in the general context, the output frame range follows the speed (or Duration, which scales the
//              number of input frames instead of the last minus the first frame); source frame n covers the times
//              n to n+1: Box averages the source frames from the output time to Shutter
//              (new, default 1) frames after it, Nearest takes the one at the middle of that interval (it was the
//              nearest frame, half frames rounded up), and None and Linear read its start, also when the input
//              is reversed; the defaults are Box and Hold (#309). Version 1 is kept, obsolete. Versions 2.0 and
//              1.1: a Filter, Before or After value that is not an option (a corrupt project) fails the render
//              with an error (#499). Version 2 (not in Natron 2.5.0, changed in place): Timing: Input frame,
//              where the Input frame parameter (lookup) gives the input frame shown at each time (a curve of frames
//              against time, as the reference's TimeWarp lookup), and Shutter the length of the source interval in
//              input frames; that frame is read as it is, also outside the input frame range (Before and After are
//              not used), and an unknown Timing value is Speed (#541, #567). Shutter may be negative: the interval
//              then goes back from the output time (or the Input frame), as the reference's Retime shutter and
//              TimeWarp length (#541).
//              Setting Timing to Input frame when Input frame has never been set (no keys, the default 0) keys it
//              to the identity over the input frame range (the project's for a single frame or no input), as
//              the reference's menu node does (#598).
// version 2.1: Box averages the whole source interval, instead of the middle 100000 frames (or fields) of a
//              longer one: a part that Before/After Hold or Black reads as one frame is one sample, however
//              long, and a Loop or Bounce part is folded onto one loop or bounce; beyond 1000000 samples (the
//              frames or fields in the input range or read with Original, plus one period per Loop or Bounce
//              part), the render fails.
//              Versions 2.1 and 1.1: an input frame range with an infinite end (a generator's) keeps the input
//              time domain, instead of a scaled range with a meaningless end (Natron#3010)
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamReverseInput "reverseInput"
#define kParamReverseInputLabel "Reverse input"
#define kParamReverseInputHint "Play the input backwards: its last frame comes first."

#define kParamSpeed "speed"
#define kParamSpeedLabel "Speed"
#define kParamSpeedHint "How much to change the speed of the input clip. To determine which input frame is taken at a given time, the speed is integrated from the beginning of the source frame range to the given time, so that speed can be animated to locally accelerate (speed > 1), decelerate (speed < 1) or reverse (speed < 0) the source clip. The source frame number is thus not simply the speed at the current time multiplied by the time."

#define kParamDuration "duration"
#define kParamDurationLabel "Duration"
#define kParamDurationHint "How long the output clip should be, as a proportion of the number of frames of the input clip (in version 1, of its length: the last frame minus the first one). Only on hosts without parametric parameters (no Warp curve), where it sets the output frame range: the speed is not used for it."

#define kParamFilter "filter"
#define kParamFilterLabel "Filter"
#define kParamFilterHint "How input images are combined to compute the output image."

#define kParamFilterOptionNone "None", "Do not interpolate, ask for images with fractional time to the input effect. Useful if the input effect can interpolate itself. The time is not rounded: the input decides which image it gives at a fractional time.", "none"
#define kParamFilterOptionNearest "Nearest", "Pick the input frame at the middle of the source interval of the output frame (see Box and Shutter): at speed 1, the input frame at the same time; at speed 2, output frame 2 shows input frame 5 (the interval is 4 to 6, and input frame n covers the times n to n+1).", "nearest"
#define kParamFilterOptionNearestV1 "Nearest", "Pick input image with nearest integer time. Half frames are rounded up (e.g. 1.5 gives frame 2).", "nearest"
#define kParamFilterOptionLinear "Linear", "Blend the two nearest images with linear interpolation.", "linear"
#define kParamFilterOptionBox "Box", "Average the input frames covered by the output frame (from the output time to Shutter frames after it, or before it when Shutter is negative, mapped to the input time), each weighted by the part of it that is covered (input frame n covers the times from n to n+1). At speed 1, this is the input frame; faster speeds blend several frames (motion blur, e.g. at speed 2 output frame 2 averages input frames 4 and 5); slower speeds show each input frame on several output frames. At the ends of the input frame range, the frames outside it are read according to Before/After, so the first and last frames fade (to black, or to what the input gives there) unless Before/After is Hold. An output frame averages at most " STRINGISE(kMaxBoxSamples) " separate input frames (or fields), not counting those outside the input range with Before/After Hold or Black, and counting a Before/After Loop or Bounce part as at most one loop (the frames of the input range) or one bounce (about twice those frames): beyond, its render fails. In the Retimer context, where the host only gives the source time of the current frame, Box (and Nearest) read the frame at that time (rounded down).", "box"

// version 2: source frame n covers the times n to n+1 (Box, Nearest, Shutter, Reverse input), the time
// domain follows the speed, and the defaults are Box and Hold (see the History)
static constexpr unsigned kVersionFrameIntervals = 2;

enum FilterEnum
{
    eFilterNone,
    eFilterNearest,
    eFilterLinear,
    eFilterBox,
};

#define kParamFilterDefault eFilterBox // version 2
#define kParamFilterDefaultV1 eFilterLinear

// version 2 only (version 1: 1)
#define kParamRetimeShutter "shutter"
#define kParamRetimeShutterLabel "Shutter"
#define kParamRetimeShutterHint "Length of the source interval of an output frame, in output frames, for the Box and Nearest filters: it goes from the output time to Shutter frames after it, mapped to the input time. Box averages the input frames in it, and Nearest takes the input frame at its middle. 1 covers the whole output frame; with 0, Box shows the input frame at the output time; a negative value goes back from the output time (e.g. -1: the output frame before it). Ignored (and disabled) with the None and Linear filters, and in the Retimer context, where the host gives the source time. With Timing: Input frame, it is in input frames, from the Input frame (back from it when negative)."
#define kParamRetimeShutterDefault 1.

// version 2 only
#define kParamTiming "timing"
#define kParamTimingLabel "Timing"
#define kParamTimingHint "How the input frame shown at each time is given."
#define kParamTimingOptionSpeed "Speed", "The input is played at Speed, from its first frame (see Speed, Reverse input and the Warp curve).", "speed"
#define kParamTimingOptionFrame "Input frame", "The Input frame parameter gives the input frame shown at each time: edit its curve to draw the timing as input frames against time. The first time Timing is set to Input frame, Input frame is keyed to play the input at its own timing (keys at its first and last frames), unless it was already set. Speed, Reverse input, the Warp curve, Duration, Before and After are not used, and the output frame range is the input frame range.", "frame"
enum TimingEnum
{
    eTimingSpeed = 0,
    eTimingFrame,
};

#define kParamLookup "lookup"
#define kParamLookupLabel "Input frame"
#define kParamLookupHint "The input frame shown at the current time, when Timing is Input frame; it may be fractional. The output frame reads from this value to Shutter input frames after it, through Filter. It is read from the input as it is, also outside the input frame range (Before and After are not used). The first time Timing is set to Input frame and there is a frame range to play, if this parameter was never set (by the user, a script, or an earlier switch: a reset to its default counts as set), it gets a key at the first and at the last frame of the input (of the project if the input has a single frame, no bounded frame range, or is disconnected), each with that frame as its value: the input plays at its own timing between them. Once keyed or set, a change of Timing keeps it as it is, even at 0 without keys. Beyond the keys, the host's curve extrapolation applies (e.g. constant: the first or last frame). A script that sets both should set Input frame before Timing, so that its own value or keys are kept."
#define kParamLookupDefault 0.

// version 2 only, secret: set once Input frame was keyed by the first switch of Timing to Input frame, or set
// by the user, so that a later switch never overwrites it (a value of 0 without keys included)
#define kParamLookupInitialised "lookupInitialised"

#define kParamBeforeHint "What to read when the source frame (computed from the retiming parameters) is before the first frame of the input clip. This refers to source frames: when the input is played backwards, it applies at the end of the output."
#define kParamAfterHint "What to read when the source frame (computed from the retiming parameters) is after the last frame of the input clip. This refers to source frames: when the input is played backwards, it applies at the start of the output."

#define kPageTimeWarp "timeWarp"
#define kPageTimeWarpLabel "Time Warp"

#define kParamWarp "warp"
#define kParamWarpLabel "Warp"
#define kParamWarpHint "Curve that maps input range (after applying speed) to the output range. A low positive slope slows down the input clip, and a negative slope plays it backwards."


// A frame (or field) averaged by the Box filter.
struct BoxSample
{
    double time; // source time
    double weight;
    BeforeAfterEnum mode; // the Before/After behaviour that applies (Black: transparent black)

    bool black() const { return mode == eBeforeAfterBlack; }
};

// The source frames used at a given output time, after applying Before/After.
struct SourceFrames
{
    double from, to; // source times of the frames to read
    bool fromBlack, toBlack; // the frame is transparent black (Before/After = Black)
    bool original; // no Before/After behaviour applies: keeps old projects rendering as before these params existed
    bool blended; // blend "from" and "to" (Linear filter), else only "from" is used
    double blend; // weight of "to"
    bool boxed; // average the frames of box (Box filter, at least two frames), instead of from and to
    std::vector<BoxSample> box; // their weights sum to 1
    bool boxTooLong; // Box: the source interval covers more than kMaxBoxSamples frames (or fields), the render fails
};

// beyond this, frame numbers could overflow an int in frameLoop/frameBounce
#define kMaxBeforeAfterFrame (INT_MAX / 4)

// Box: the most samples of one output frame (about 24 MB), its frames (or fields) averaged one by one: the
// parts of the source interval that Before/After Hold or Black reads as one frame are one sample, and a
// Loop or Bounce part is at most one period (see getBoxSamples()); a longer source interval (a huge Speed
// or Shutter, in the input range or with Original) fails the render instead of allocating and requesting
// up to kMaxBeforeAfterFrame frames
#define kMaxBoxSamples 1000000
#define kMaxBoxSamplesMessage "Box filter: this output frame would average more than " STRINGISE(kMaxBoxSamples) " input frames (or fields) one by one (a Before/After Loop counts the input frames once, a Bounce about twice); lower Speed or Shutter, or choose another Filter"

// Box: how Before/After reads the part of a source interval before the first frame, or from the end of the
// last one on (see getBoxSamples())
struct BoxPart
{
    double limit; // the first frame (before), or the end of the last frame (after); -HUGE_VAL or HUGE_VAL if none
    bool held; // Hold or Black: the whole part reads one frame
    double period; // Loop or Bounce: the frames it reads repeat every period frames (0: no repeat, e.g. Original)
};

static BoxPart
getBoxPart(int first,
           int last,
           BeforeAfterEnum mode,
           double limit)
{
    BoxPart part = { limit, false, 0. };
    switch (mode) {
    case eBeforeAfterHold:
    case eBeforeAfterBlack:
        part.held = true;
        break;
    case eBeforeAfterLoop:
        // frameLoop(): first + (f - first) mod (last + 1 - first), also before first
        part.period = (std::max)(1., (double)last + 1. - first); // in double: no int overflow
        break;
    case eBeforeAfterBounce:
        // frameBounce(): forwards then backwards, 2 (last - first) frames per period, also before first;
        // mapSourceTime() mirrors the fractional part from the direction, which repeats with it
        part.period = (std::max)(1., 2. * ( (double)last - first ) ); // in double: no int overflow
        break;
    case eBeforeAfterOriginal:
    default:
        break;
    }

    return part;
}

// The number of Box samples of the part [s, e) of a source interval (see appendBoxSamples())
static double
countBoxSamples(double s,
                double e,
                double step,
                double period)
{
    if ( !(e > s) ) {
        return 0.;
    }
    const double count = std::ceil(e / step) - std::floor(s / step);

    return (period > 0.) ? (std::min)(count, period / step) : count;
}

// Append the Box samples of the part [s, e) of the source interval [a, b): one per frame (or field, of length
// step) that it covers, weighted by the part of [a, b) that it covers. If period > 0, the frames that the part
// reads repeat every period frames (Before/After Loop or Bounce), and a part longer than that is folded onto
// its first period: each frame (or field) of it stands for all those of the part that read the same frame,
// with the sum of their weights, counted in closed form, so that the work and the memory are bounded by the
// period, however long the part.
static void
appendBoxSamples(double a,
                 double b,
                 double s,
                 double e,
                 double step,
                 double period,
                 std::vector<BoxSample> *samples)
{
    if ( !(e > s) ) {
        return;
    }
    const double nFirst = std::floor(s / step);
    const double nLast = std::ceil(e / step) - 1;
    const double count = nLast - nFirst + 1;
    const double ps = period / step; // the samples per period, a whole number
    if ( (period <= 0.) || (count <= ps) ) {
        for (double n = nFirst; n <= nLast; ++n) {
            const double overlap = (std::min)(e, (n + 1) * step) - (std::max)(s, n * step);
            if (overlap > 0.) {
                const BoxSample sample = { n * step, overlap / (b - a), eBeforeAfterOriginal };
                samples->push_back(sample);
            }
        }

        return;
    }
    // sample nFirst + j (0 <= j < count) reads the same frame as nFirst + (j mod ps); all of them but the first
    // and the last cover a whole step
    const double q = std::floor(count / ps); // each residue r has q samples, plus one if r < rem
    const double rem = count - q * ps;
    const double rLast = std::fmod(count - 1, ps); // the residue of the last sample
    const double overlapFirst = (std::min)(e, (nFirst + 1) * step) - s;
    const double overlapLast = e - (std::max)(s, nLast * step);
    for (double r = 0; r < ps; ++r) {
        double overlap = ( q + ( (r < rem) ? 1. : 0. ) ) * step;
        if (r == 0) {
            overlap += overlapFirst - step;
        }
        if (r == rLast) {
            overlap += overlapLast - step;
        }
        if (overlap > 0.) {
            const BoxSample sample = { (nFirst + r) * step, overlap / (b - a), eBeforeAfterOriginal };
            samples->push_back(sample);
        }
    }
}

// Apply Before/After to source time *t. The whole frame (rounded down) is mapped.
// Hold reads the whole first/last frame, so that a held field does not alternate and flicker.
// Loop and Bounce keep the fractional part (second field, or sub-frame time with the None filter),
// mirrored where Bounce plays backwards, so that the second field of the last frame is still in range.
static BeforeAfterEnum
mapSourceTime(int first,
              int last,
              BeforeAfterEnum before,
              BeforeAfterEnum after,
              double *t)
{
    const double frame = std::floor(*t);

    // a range check (the int conversions in getBeforeAfterTime() must not overflow). The source time is
    // computed from host values (the speed integral, the warp curve, the retimer source time) without
    // creating NaN; the plugin does not rely on this test to detect a NaN from the host.
    if (std::fabs(frame) >= kMaxBeforeAfterFrame) {
        return eBeforeAfterOriginal;
    }
    double mapped;
    BeforeAfterEnum mode = getBeforeAfterTime(first, last, before, after, frame, &mapped);
    const double frac = *t - frame;
    if (mode == eBeforeAfterHold) {
        *t = mapped;
    } else if (mode == eBeforeAfterLoop) {
        *t = mapped + frac;
    } else if (mode == eBeforeAfterBounce) {
        double next;
        getBeforeAfterTime(first, last, before, after, frame + 1, &next);
        // in a reversed Bounce segment, the next frame is the previous source frame
        *t = (next == mapped - 1) ? (mapped - frac) : (mapped + frac);
    }

    return mode;
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class RetimePlugin
    : public ImageEffect
{
private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;            /**< @brief Mandated output clips */
    Clip *_srcClip;            /**< @brief Mandated input clips */
    BooleanParam  *_reverse_input;
    DoubleParam  *_sourceTime; /**< @brief mandated parameter, only used in the retimer context. */
    DoubleParam  *_speed;      /**< @brief only used in the filter or general context. */
    ParametricParam  *_warp;      /**< @brief only used in the filter or general context. */
    DoubleParam  *_duration;   /**< @brief how long the output should be as a proportion of input. General context only. */
    ChoiceParam  *_filter;   /**< @brief how images are interpolated (or not). */
    ChoiceParam  *_before;
    ChoiceParam  *_after;
    DoubleParam  *_shutter; /**< @brief version 2 only. */
    ChoiceParam  *_timing; /**< @brief version 2 only, filter or general context. */
    DoubleParam  *_lookup; /**< @brief version 2 only, filter or general context. */
    BooleanParam *_lookupInitialised; /**< @brief version 2 only, filter or general context. */
    const unsigned _majorVersion; /**< @brief Nearest rounding, time domain (see kVersionFrameIntervals) */

public:
    /** @brief ctor */
    RetimePlugin(OfxImageEffectHandle handle,
                 bool supportsParametricParameter,
                 unsigned majorVersion)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _reverse_input(NULL)
        , _sourceTime(NULL)
        , _speed(NULL)
        , _warp(NULL)
        , _duration(NULL)
        , _filter(NULL)
        , _before(NULL)
        , _after(NULL)
        , _shutter(NULL)
        , _timing(NULL)
        , _lookup(NULL)
        , _lookupInitialised(NULL)
        , _majorVersion(majorVersion)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);

        // What parameters we instantiate depend on the context
        if (getContext() == eContextRetimer) {
            // fetch the mandated parameter which the host uses to pass us the frame to retime to
            _sourceTime = fetchDoubleParam(kOfxImageEffectRetimerParamName);
            assert(_sourceTime);
        } else { // context == eContextFilter || context == eContextGeneral
            // filter context means we are in charge of how to retime, and our example is using a speed curve to do that
            _reverse_input = fetchBooleanParam(kParamReverseInput);
            _speed = fetchDoubleParam(kParamSpeed);
            assert(_speed);
            if (supportsParametricParameter) {
                _warp = fetchParametricParam(kParamWarp);
                assert(_warp);
            } else if (getContext() == eContextGeneral) {
                // fetch duration param for general context
                _duration = fetchDoubleParam(kParamDuration);
                assert(_duration);
            }
        }
        _filter = fetchChoiceParam(kParamFilter);
        _before = fetchChoiceParam(kParamBefore);
        _after = fetchChoiceParam(kParamAfter);
        assert(_filter && _before && _after);
        if (_majorVersion >= kVersionFrameIntervals) {
            _shutter = fetchDoubleParam(kParamRetimeShutter);
            assert(_shutter);
            updateShutterEnabled();
            if (getContext() != eContextRetimer) {
                _timing = fetchChoiceParam(kParamTiming);
                _lookup = fetchDoubleParam(kParamLookup);
                _lookupInitialised = fetchBooleanParam(kParamLookupInitialised);
                assert(_timing && _lookup && _lookupInitialised);
                updateTimingEnabled();
            }
        }
    }

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, const SourceFrames &frames, BitDepthEnum dstBitDepth);

    template <class PIX, int nComponents, int maxValue>
    void renderBox(const RenderArguments &args, const SourceFrames &frames);

    /** Override the get frames needed action */
    virtual void getFramesNeeded(const FramesNeededArguments &args, FramesNeededSetter &frames) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /* override the time domain action, only for the general context */
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(ImageBlenderBase &, const RenderArguments &args, const SourceFrames &frames);

private:
    auto_ptr<Image> fetchDstImage(const RenderArguments &args);
    void getSourceFrames(double time, FieldEnum fieldToRender, SourceFrames *frames);
    std::vector<BoxSample> getBoxSamples(double time, double sourceTime, FieldEnum fieldToRender, const BoxPart &beforePart, const BoxPart &afterPart, bool *tooLong);
    std::optional<OfxRangeD> getSourceInterval(double time, FieldEnum fieldToRender, double shutter);
    double getShutter(double time) const { return _shutter ? _shutter->getValueAtTime(time) : kParamRetimeShutterDefault; }
    void updateShutterEnabled();
    void updateTimingEnabled();
    void keyLookupToInputRange();
    /** @brief true if the Input frame parameter gives the source time (Timing: Input frame; an unknown value is Speed) */
    bool isFrameTiming() const
    {
        return _timing && (ofxsChoiceToEnum(_timing->getValue(), eTimingFrame).value_or(eTimingSpeed) == eTimingFrame);
    }
    double getSourceTime(double time);
    std::optional<double> getSpeedDuration(const OfxRangeD &srcRange);
    const char* getChoices(double time, FilterEnum *filter, BeforeAfterEnum *before, BeforeAfterEnum *after);
};

// Box filter: accumulate weight * src into a double buffer that covers the render window (double: one small
// weight per frame of the interval).
// Pixels missing from src (outside its bounds, or no image) are transparent black.
template <class PIX, int nComponents>
class BoxAccumulator
    : public ImageProcessor
{
public:
    BoxAccumulator(ImageEffect &instance,
                   const Image *src,
                   double weight,
                   double *acc,
                   const OfxRectI &accBounds)
        : ImageProcessor(instance)
        , _src(src)
        , _weight(weight)
        , _acc(acc)
        , _accBounds(accBounds)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        const std::size_t accWidth = (std::size_t)(_accBounds.x2 - _accBounds.x1);
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }
            double *a = _acc + ( (std::size_t)(y - _accBounds.y1) * accWidth + (std::size_t)(procWindow.x1 - _accBounds.x1) ) * nComponents;
            for (int x = procWindow.x1; x < procWindow.x2; ++x, a += nComponents) {
                const PIX *p = (const PIX *)( _src ? _src->getPixelAddress(x, y) : 0 );
                if (p) {
                    for (int c = 0; c < nComponents; ++c) {
                        a[c] += _weight * (double)p[c];
                    }
                }
            }
        }
    }

    const Image *_src;
    const double _weight;
    double *_acc;
    const OfxRectI _accBounds;
};

// Box filter: write the double buffer that covers the render window to the destination image
// (integer depths: rounded to the nearest value, and clamped)
template <class PIX, int nComponents, int maxValue>
class BoxWriter
    : public ImageProcessor
{
public:
    BoxWriter(ImageEffect &instance,
              const double *acc,
              const OfxRectI &accBounds)
        : ImageProcessor(instance)
        , _acc(acc)
        , _accBounds(accBounds)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        const std::size_t accWidth = (std::size_t)(_accBounds.x2 - _accBounds.x1);
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }
            const double *a = _acc + ( (std::size_t)(y - _accBounds.y1) * accWidth + (std::size_t)(procWindow.x1 - _accBounds.x1) ) * nComponents;
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            assert(dstPix);
            for (int x = procWindow.x1; x < procWindow.x2; ++x, a += nComponents, dstPix += nComponents) {
                for (int c = 0; c < nComponents; ++c) {
                    if (maxValue == 1) {
                        dstPix[c] = PIX(a[c]);
                    } else {
                        // the weights sum to 1, so a[c] is in [0, maxValue], up to rounding errors
                        const double v = std::floor(a[c] + 0.5);
                        dstPix[c] = PIX( (v <= 0.) ? 0. : ( (v >= (double)maxValue) ? (double)maxValue : v ) );
                    }
                }
            }
        }
    }

    const double *_acc;
    const OfxRectI _accBounds;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

// make sure components are sane
static void
checkComponents(const Image &src,
                BitDepthEnum dstBitDepth,
                PixelComponentEnum dstComponents)
{
    BitDepthEnum srcBitDepth    = src.getPixelDepth();
    PixelComponentEnum srcComponents  = src.getPixelComponents();

    // see if they have the same depths and bytes and all
    if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
        throwSuiteStatusException(kOfxStatErrImageFormat);
    }
}

static void
framesNeeded(double sourceTime,
             FieldEnum fieldToRender,
             double *fromTimep,
             double *toTimep,
             double *blendp)
{
    // figure the two images we are blending between
    double fromTime, toTime;
    double blend;

    if (fieldToRender == eFieldNone) {
        // unfielded, easy peasy
        fromTime = std::floor(sourceTime);
        toTime = fromTime + 1;
        blend = sourceTime - fromTime;
    } else {
        // Fielded clips, pook. We are rendering field doubled images,
        // and so need to blend between fields, not frames.
        double frac = sourceTime - std::floor(sourceTime);
        if (frac < 0.5) {
            // need to go between the first and second fields of this frame
            fromTime = std::floor(sourceTime); // this will get the first field
            toTime   = fromTime + 0.5;    // this will get the second field of the same frame
            blend    = frac * 2.0;        // and the blend is between those two
        } else { // frac > 0.5
            fromTime = std::floor(sourceTime) + 0.5; // this will get the second field of this frame
            toTime   = std::floor(sourceTime) + 1.0; // this will get the first field of the next frame
            blend    = (frac - 0.5) * 2.0;
        }
    }
    *fromTimep = fromTime;
    *toTimep = toTime;
    *blendp = blend;
}

// the destination image, checked (never NULL: throws on failure)
auto_ptr<Image>
RetimePlugin::fetchDstImage(const RenderArguments &args)
{
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );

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

    return dst;
}

/* set up and run a processor */
void
RetimePlugin::setupAndProcess(ImageBlenderBase &processor,
                              const RenderArguments &args,
                              const SourceFrames &frames)
{
    const auto_ptr<Image> dst = fetchDstImage(args);
    const BitDepthEnum dstBitDepth = dst->getPixelDepth();
    const PixelComponentEnum dstComponents = dst->getPixelComponents();

    const bool srcConnected = _srcClip && _srcClip->isConnected();
    if (!frames.blended) {
        // should have been caught by isIdentity, unless the frame is black
        if (frames.fromBlack) {
            fillBlack( *this, args.renderWindow, args.renderScale, dst.get() );

            return;
        }
        auto_ptr<const Image> src( srcConnected ? _srcClip->fetchImage(frames.from) : 0 );
       if ( src.get() ) {
#    ifndef NDEBUG
            checkBadRenderScaleOrField(src, args);
#     endif
            BitDepthEnum srcBitDepth      = src->getPixelDepth();
            PixelComponentEnum srcComponents = src->getPixelComponents();
            if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
        copyPixels( *this, args.renderWindow, args.renderScale, src.get(), dst.get() );

        return;
    }

    // fetch the two source images (a missing image is blended as transparent black)
    auto_ptr<Image> fromImg( (srcConnected && !frames.fromBlack) ?
                                  _srcClip->fetchImage(frames.from) : 0 );
    auto_ptr<Image> toImg( (srcConnected && !frames.toBlack) ?
                                _srcClip->fetchImage(frames.to) : 0 );

    // make sure bit depths are sane
    if ( fromImg.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(fromImg, args);
# endif
        checkComponents(*fromImg, dstBitDepth, dstComponents);
    }
    if ( toImg.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(toImg, args);
# endif
        checkComponents(*toImg, dstBitDepth, dstComponents);
    }

    // set the images
    processor.setDstImg( dst.get() );
    processor.setFromImg( fromImg.get() );
    processor.setToImg( toImg.get() );

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    // set the blend between
    processor.setBlend( (float)frames.blend );

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // RetimePlugin::setupAndProcess

// Box filter: average the frames of frames.box (a black frame, or a missing image, is transparent black)
template <class PIX, int nComponents, int maxValue>
void
RetimePlugin::renderBox(const RenderArguments &args,
                        const SourceFrames &frames)
{
    assert(frames.boxed);
    const auto_ptr<Image> dst = fetchDstImage(args);
    const OfxRectI& window = args.renderWindow;
    if ( (window.x2 <= window.x1) || (window.y2 <= window.y1) ) {
        return;
    }
    std::vector<double> acc( (std::size_t)(window.x2 - window.x1) * (std::size_t)(window.y2 - window.y1) * nComponents, 0. );
    const bool srcConnected = _srcClip && _srcClip->isConnected();
    for (std::vector<BoxSample>::const_iterator it = frames.box.begin(); it != frames.box.end(); ++it) {
        if ( abort() ) {
            return;
        }
        if ( it->black() || !srcConnected ) {
            continue;
        }
        auto_ptr<const Image> src( _srcClip->fetchImage(it->time) );
        if ( !src.get() ) {
            continue;
        }
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        checkComponents( *src, dst->getPixelDepth(), dst->getPixelComponents() );
        BoxAccumulator<PIX, nComponents> accumulator(*this, src.get(), it->weight, &acc[0], window);
        accumulator.setRenderWindow(window, args.renderScale);
        accumulator.process();
    }
    BoxWriter<PIX, nComponents, maxValue> writer(*this, &acc[0], window);
    writer.setDstImg( dst.get() );
    writer.setRenderWindow(window, args.renderScale);
    writer.process();
}

// Shutter is only used by Box and Nearest, and not in the Retimer context (no source interval there)
void
RetimePlugin::updateShutterEnabled()
{
    if (!_shutter) {
        return;
    }
    const int filter = _filter->getValue();
    _shutter->setEnabled( (getContext() != eContextRetimer) &&
                          ( (filter == eFilterBox) || (filter == eFilterNearest) ) );
}

// Speed, Reverse input, the Warp curve, Duration, Before and After are not used when the Input frame parameter
// gives the timing
void
RetimePlugin::updateTimingEnabled()
{
    if (!_timing) {
        return;
    }
    const bool frameTiming = isFrameTiming();
    _lookup->setEnabled(frameTiming);
    _speed->setEnabled(!frameTiming);
    _reverse_input->setEnabled(!frameTiming);
    if (_warp) {
        _warp->setEnabled(!frameTiming);
    }
    if (_duration) {
        _duration->setEnabled(!frameTiming);
    }
    _before->setEnabled(!frameTiming);
    _after->setEnabled(!frameTiming);
}

// The Filter (at the given time), Before and After values, or the default Filter of the version and Original
// for the ones that are not an option. Returns the error message of the last one that is not, else NULL (the
// render then fails, #499).
const char*
RetimePlugin::getChoices(double time,
                         FilterEnum *filter,
                         BeforeAfterEnum *before,
                         BeforeAfterEnum *after)
{
    const std::optional<FilterEnum> f = ofxsChoiceToEnum(_filter->getValueAtTime(time), eFilterBox);
    const std::optional<BeforeAfterEnum> b = ofxsChoiceToEnum(_before->getValue(), eBeforeAfterBounce);
    const std::optional<BeforeAfterEnum> a = ofxsChoiceToEnum(_after->getValue(), eBeforeAfterBounce);
    *filter = f.value_or( (_majorVersion >= kVersionFrameIntervals) ? kParamFilterDefault : kParamFilterDefaultV1 );
    *before = b.value_or(eBeforeAfterOriginal);
    *after = a.value_or(eBeforeAfterOriginal);

    return !a ? "Unknown after mode" : !b ? "Unknown before mode" : !f ? "Unknown filter" : NULL;
}

// a frame range with more than one frame, whose ends are finite and not the infinite flags
static bool
isBoundedRange(const OfxRangeD &range)
{
    return (range.max > range.min) && (range.min > kOfxFlagInfiniteMin) && (range.max < kOfxFlagInfiniteMax);
}

// The first switch of Timing to Input frame, on an Input frame that was never set (no keys, the default value): key
// it to the identity over the input frame range, or the project's (the timeline bounds) if the input has a single
// frame, no bounded frame range (kOfxFlagInfiniteMin/Max, e.g. a generator, or not finite) or is disconnected, as
// the reference's menu node keys its lookup when it is created. OFX has no API for the interpolation or the
// extrapolation of keys: between the keys, the hosts tested interpolate the identity (hostDemo: linear; Natron:
// Smooth, which is linear with two keys on a line), and beyond them they hold the first and last keys, where the
// reference extrapolates the identity.
// lookupInitialised is set once Input frame is keyed, or found set (keys or a value other than 0: a project saved
// before the flag, or a value given by a script), so that a later switch never keys it again, even if it was
// since set to 0 without keys. With nothing to play (no bounded range), it stays unset: nothing was written.
void
RetimePlugin::keyLookupToInputRange()
{
    assert(_lookup && _lookupInitialised); // version 2, filter or general context (isFrameTiming())
    if ( _lookupInitialised->getValue() ) {
        return; // keyed by an earlier switch, or set by the user: keep it
    }
    if ( (_lookup->getNumKeys() != 0) || (_lookup->getValue() != kParamLookupDefault) ) {
        _lookupInitialised->setValue(true); // set by the user (or a script): keep it

        return;
    }
    OfxRangeD range = {0., 0.};
    if ( _srcClip && _srcClip->isConnected() ) {
        range = _srcClip->getFrameRange();
    }
    if ( !isBoundedRange(range) ) { // a single frame, no input, an infinite range, or NaN
        timeLineGetBounds(range.min, range.max); // 0, 0 without the timeline suite
    }
    if ( !isBoundedRange(range) ) {
        return; // nothing to play
    }
    // both keys in one undo step (best effort: without an edit block if the host refuses one)
    ParamSet::EditBlock eb(*this, kParamLookupLabel, ParamSet::EditBlock::eBeginNow, ParamSet::EditBlock::eHostErrorsIgnore);
    _lookup->setValueAtTime(range.min, range.min);
    _lookup->setValueAtTime(range.max, range.max);
    _lookupInitialised->setValue(true);
}

void
RetimePlugin::changedParam(const InstanceChangedArgs &args,
                           const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    if (paramName == kParamFilter) {
        updateShutterEnabled();
    } else if (paramName == kParamTiming) {
        updateTimingEnabled();
        // only on a user edit, not in reply to our own changes; hosts that restore a project without instance
        // changes (Natron) do not key on load, and a host that reports a load as a user edit (which the spec
        // allows) finds the restored Input frame set if it restores it first
        if ( (args.reason == eChangeUserEdit) && isFrameTiming() ) {
            keyLookupToInputRange();
        }
    } else if ( (paramName == kParamLookup) && (args.reason == eChangeUserEdit) && _lookupInitialised &&
                !_lookupInitialised->getValue() ) {
        // a value set by the user or a script (or loaded with a project, on hosts that report loads as user
        // edits), 0 included, is never keyed by a switch of Timing
        _lookupInitialised->setValue(true);
    }
}

// figure the source frame we should be retiming from at the given output time
double
RetimePlugin::getSourceTime(double time)
{
    if (getContext() == eContextRetimer) {
        // the host is specifying it, so fetch it from the kOfxImageEffectRetimerParamName pseudo-param
        return _sourceTime->getValueAtTime(time);
    }
    if ( isFrameTiming() ) {
        return _lookup->getValueAtTime(time);
    }
    double sourceTime = time;
    if (_srcClip) {
        bool reverse_input;
        OfxRangeD srcRange = _srcClip->getFrameRange();
        _reverse_input->getValueAtTime(time, reverse_input);
        // we have our own param, which is a speed, so we integrate it to get the time we want
        if (reverse_input) {
            // version 2: the input reversed as whole frames (source frame n covers n to n+1), so that output
            // time 0 is the end of the last frame; version 1: the last frame
            const double end = (_majorVersion >= kVersionFrameIntervals) ? srcRange.max + 1. : srcRange.max;
            sourceTime = end - _speed->integrate(srcRange.min, time);
        } else {
            sourceTime = srcRange.min + _speed->integrate(srcRange.min, time);
        }
        if (_warp) {
            // version 2: the input range as whole frames (the last frame ends at srcRange.max + 1), so that
            // a decreasing warp curve reverses the input as Reverse input does; version 1: to the last frame
            const double r = srcRange.max - srcRange.min + ( (_majorVersion >= kVersionFrameIntervals) ? 1. : 0. );
            if (r != 0.) {
                sourceTime = srcRange.min + r * _warp->getValue(0, time, (sourceTime - srcRange.min) / r);
            }
        }
    }

    return sourceTime;
}

// The frames to read at the given output time: used by getFramesNeeded, isIdentity, getRegionOfDefinition
// and render, so that they all agree. Before/After is applied to each frame read, so that the Linear filter
// blends the right frames across the loop or bounce point.
void
RetimePlugin::getSourceFrames(double time,
                              FieldEnum fieldToRender,
                              SourceFrames *frames)
{
    FilterEnum filter;
    BeforeAfterEnum before, after;
    (void)getChoices(time, &filter, &before, &after); // the render checks them
    double sourceTime = getSourceTime(time);
    if ( (_majorVersion >= kVersionFrameIntervals) && ( (filter == eFilterNone) || (filter == eFilterLinear) ) ) {
        // version 2: None and Linear read the start of the source interval of the output frame (or field),
        // which is sourceTime if the source time increases, and the source time at the end of the output
        // frame if it decreases (Reverse input, a negative speed, a decreasing warp curve)
        if ( const std::optional<OfxRangeD> interval = getSourceInterval(time, fieldToRender, 1.) ) {
            sourceTime = interval->min;
        }
    }

    const OfxRangeD srcRange = ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getFrameRange() : OfxRangeD();
    // only apply Before/After to a finite, reasonable source range; Timing: Input frame reads that frame as it is,
    // as the reference's TimeWarp
    const bool beforeAfter = !isFrameTiming() && _srcClip && _srcClip->isConnected() &&
                             (std::fabs(srcRange.min) < kMaxBeforeAfterFrame) && (std::fabs(srcRange.max) < kMaxBeforeAfterFrame);
    const int first = beforeAfter ? (int)std::floor(srcRange.min) : 0;
    const int last = beforeAfter ? (int)std::ceil(srcRange.max) : 0;

    frames->blended = false;
    frames->blend = 0.;
    frames->boxed = false;
    frames->box.clear();
    frames->boxTooLong = false;
    if (filter == eFilterBox) {
        // the source times before first and from last + 1 on, which Before/After reads (none without it)
        BoxPart beforePart = { -HUGE_VAL, false, 0. };
        BoxPart afterPart = { HUGE_VAL, false, 0. };
        if (beforeAfter) {
            beforePart = getBoxPart(first, last, before, first);
            afterPart = getBoxPart(first, last, after, last + 1.);
        }
        frames->box = getBoxSamples(time, sourceTime, fieldToRender, beforePart, afterPart, &frames->boxTooLong);
        assert( !frames->box.empty() );
        frames->from = frames->box[0].time;
        frames->boxed = frames->box.size() > 1;
        if (!frames->boxed) {
            frames->box.clear();
        }
    } else if ( (filter == eFilterNearest) && (_majorVersion >= kVersionFrameIntervals) ) {
        // version 2: the frame at the middle of the source interval (frame n covers n to n+1); in the
        // Retimer context (no interval), the frame at the source time, as Box
        const std::optional<OfxRangeD> interval = getSourceInterval(time, fieldToRender, getShutter(time));
        frames->from = std::floor( interval ? (interval->min + interval->max) / 2 : sourceTime );
    } else if ( (sourceTime == (int)sourceTime) || (filter == eFilterNone) ) {
        frames->from = sourceTime;
    } else if (filter == eFilterNearest) {
        // version 1: the nearest whole frame; at a half frame, the next one
        frames->from = std::floor(sourceTime + 0.5);
    } else {
        assert(filter == eFilterLinear);
        frames->blended = true;
        framesNeeded(sourceTime, fieldToRender, &frames->from, &frames->to, &frames->blend);
    }
    if (!frames->blended) {
        frames->to = frames->from;
    }

    BeforeAfterEnum fromMode = eBeforeAfterOriginal;
    BeforeAfterEnum toMode = eBeforeAfterOriginal;
    if (beforeAfter) {
        fromMode = mapSourceTime(first, last, before, after, &frames->from);
        toMode = mapSourceTime(first, last, before, after, &frames->to);
        for (std::vector<BoxSample>::iterator it = frames->box.begin(); it != frames->box.end(); ++it) {
            it->mode = mapSourceTime(first, last, before, after, &it->time);
        }
    }
    if (frames->boxed) {
        // merge the samples that read the same frame (e.g. Hold), and the black ones, keeping the order of their
        // first occurrence (O(n log n) for n samples)
        std::vector<BoxSample> merged; // no reserve: Hold, Loop and Bounce merge a long interval into few frames
        std::map<double, std::size_t> mergedIndex; // the time of a sample that is not black -> its index in merged
        const std::size_t noIndex = (std::size_t)-1;
        std::size_t blackIndex = noIndex;
        for (std::vector<BoxSample>::const_iterator it = frames->box.begin(); it != frames->box.end(); ++it) {
            const BoxSample &sample = *it;
            std::size_t i = noIndex;
            if ( sample.black() ) {
                if (blackIndex == noIndex) {
                    blackIndex = merged.size();
                } else {
                    i = blackIndex;
                }
            } else {
                const std::pair<std::map<double, std::size_t>::iterator, bool> ins =
                    mergedIndex.insert( std::make_pair( sample.time, merged.size() ) );
                if (!ins.second) {
                    i = ins.first->second;
                }
            }
            if (i == noIndex) {
                merged.push_back(sample);
            } else {
                BoxSample *m = &merged[i];
                m->weight += sample.weight;
                if (m->mode == eBeforeAfterOriginal) {
                    m->mode = sample.mode; // e.g. Hold: the merged frame is held
                }
            }
        }
        frames->box.swap(merged);
        if (frames->box.size() == 1) {
            // a single frame: a copy (or black)
            frames->boxed = false;
            frames->from = frames->to = frames->box[0].time;
            fromMode = frames->box[0].mode;
            frames->box.clear();
        } else {
            frames->from = frames->to = frames->box[0].time;
            frames->fromBlack = frames->toBlack = false;
            frames->original = false;

            return;
        }
    }
    frames->fromBlack = (fromMode == eBeforeAfterBlack);
    frames->toBlack = frames->blended && (toMode == eBeforeAfterBlack);
    if ( frames->blended && !frames->fromBlack && !frames->toBlack && (frames->from == frames->to) ) {
        // e.g. Hold: do not blend an image with itself
        frames->blended = false;
    }
    frames->original = (fromMode == eBeforeAfterOriginal) && (!frames->blended || toMode == eBeforeAfterOriginal);
}

// A source time within a relative 1e-9 of a whole step (frame or field), snapped to it: e.g. speed 0.1 at
// time 30 gives 3.0000000000000004, which would add a sliver of the next frame to a Box average (and the
// output would no longer be an identity).
static double
snapToStep(double t,
           double step)
{
    const double n = std::round(t / step) * step;

    return ( std::fabs(t - n) <= 1e-9 * (std::max)( 1., std::fabs(t) ) ) ? n : t;
}

// The source interval of the output frame (or field) at the given time: from the output time to shutter
// frames (or fields) after it (before it when shutter is negative), mapped to the source time, in
// increasing order (Reverse input, a negative speed or a decreasing warp curve map it backwards), its ends
// snapped to whole steps. Used by the Box and Nearest filters, and by None and Linear (version 2) with a
// shutter of 1. None in the Retimer context, where the host gives the source time of the current time only,
// or if a source time is not finite and reasonable.
std::optional<OfxRangeD>
RetimePlugin::getSourceInterval(double time,
                                FieldEnum fieldToRender,
                                double shutter)
{
    if (getContext() == eContextRetimer) {
        return std::nullopt;
    }
    const double step = (fieldToRender == eFieldNone) ? 1. : 0.5;
    const double a = getSourceTime(time);
    // Timing: Input frame: Shutter input frames (or fields) from the source time
    const double b = isFrameTiming() ? (a + shutter * step) : getSourceTime(time + shutter * step);
    // a finite, reasonable interval (also false for NaN)
    if ( !( (std::fabs(a) < kMaxBeforeAfterFrame) && (std::fabs(b) < kMaxBeforeAfterFrame) ) ) {
        return std::nullopt;
    }
    const OfxRangeD interval = { snapToStep( (std::min)(a, b), step ), snapToStep( (std::max)(a, b), step ) };

    return interval;
}

// Box filter: the source frames (or fields, at half-frame times) covered by the source interval of the
// output frame (or field), see getSourceInterval(). Source frame (or field) n covers the times n to n+1
// (in frames, or fields), and its weight is the part of the interval that it covers. Before/After is not
// applied here, but the parts of the interval before beforePart.limit and from afterPart.limit on are
// read as Before/After reads them (see BoxPart): a held part (Hold or Black) is one sample, at the time
// beforePart.limit - step or afterPart.limit, which Before/After maps like the frames it stands for; a
// Loop or Bounce part is folded onto one period (see appendBoxSamples()). At least one sample: if the
// interval is empty or there is none, the frame (or field) at sourceTime. *tooLong is set if there would be
// more than kMaxBoxSamples samples: the sample is then the frame (or field) at sourceTime, so that the other
// actions stay cheap, and the render fails.
std::vector<BoxSample>
RetimePlugin::getBoxSamples(double time,
                            double sourceTime,
                            FieldEnum fieldToRender,
                            const BoxPart &beforePart,
                            const BoxPart &afterPart,
                            bool *tooLong)
{
    const double step = (fieldToRender == eFieldNone) ? 1. : 0.5;
    std::vector<BoxSample> samples;
    *tooLong = false;
    const std::optional<OfxRangeD> interval = getSourceInterval(time, fieldToRender, getShutter(time));
    if ( interval && (interval->max > interval->min) ) {
        // the whole interval, as the reference host: one sample per frame (or field) that it covers, except
        // in the held and folded parts, which renderBox() fetches one at a time, checking abort() between them
        const double a = interval->min;
        const double b = interval->max;
        const double a1 = (std::max)( a, (std::min)(b, beforePart.limit) ); // [a1, b1): in the input range (all of it without Before/After)
        const double b1 = (std::min)( b, (std::max)(a1, afterPart.limit) );
        // [a, a1) and [b1, b) are the parts before and after it
        const double count = ( beforePart.held ? ( (a1 > a) ? 1. : 0. ) : countBoxSamples(a, a1, step, beforePart.period) ) +
                             countBoxSamples(a1, b1, step, 0.) +
                             ( afterPart.held ? ( (b > b1) ? 1. : 0. ) : countBoxSamples(b1, b, step, afterPart.period) );
        *tooLong = (count > kMaxBoxSamples);
        if (!*tooLong) {
            if (beforePart.held) {
                if (a1 > a) {
                    const BoxSample sample = { beforePart.limit - step, (a1 - a) / (b - a), eBeforeAfterOriginal };
                    samples.push_back(sample);
                }
            } else {
                appendBoxSamples(a, b, a, a1, step, beforePart.period, &samples);
            }
            appendBoxSamples(a, b, a1, b1, step, 0., &samples);
            if (afterPart.held) {
                if (b > b1) {
                    const BoxSample sample = { afterPart.limit, (b - b1) / (b - a), eBeforeAfterOriginal };
                    samples.push_back(sample);
                }
            } else {
                appendBoxSamples(a, b, b1, b, step, afterPart.period, &samples);
            }
        }
    }
    if ( samples.empty() ) {
        // speed or shutter 0, the Retimer context, or no reasonable interval: the frame (or field) at the
        // source time
        const double n = (std::fabs(sourceTime) < kMaxBeforeAfterFrame) ? std::floor(sourceTime / step) * step : sourceTime;
        const BoxSample sample = { n, 1., eBeforeAfterOriginal };
        samples.push_back(sample);
    }

    return samples;
}

void
RetimePlugin::getFramesNeeded(const FramesNeededArguments &args,
                              FramesNeededSetter &frames)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return;
    }
    // The rendered field is not known here: collect the frames read for unfielded and fielded renders.
    std::vector<double> times;
    const FieldEnum fields[2] = {eFieldNone, eFieldBoth};
    for (int i = 0; i < 2; ++i) {
        SourceFrames src;
        getSourceFrames(args.time, fields[i], &src);
        if (src.boxed) {
            for (std::vector<BoxSample>::const_iterator it = src.box.begin(); it != src.box.end(); ++it) {
                if ( !it->black() ) {
                    times.push_back(it->time);
                }
            }
            continue;
        }
        if (!src.fromBlack) {
            times.push_back(src.from);
        }
        if (src.blended && !src.toBlack) {
            times.push_back(src.to);
        }
    }
    // Times at most one frame apart make one continuous range, e.g. [n, n+1] as before Before/After
    // existed, which also covers the field n+0.5. A Loop/Bounce wrap gives separate ranges.
    // If every frame is black, nothing is requested and the host uses its default (the frame at args.time).
    std::sort( times.begin(), times.end() );
    const std::size_t n = times.size();
    for (std::size_t i = 0; i < n; ) {
        OfxRangeD range = {times[i], times[i]};
        while ( (++i < n) && (times[i] - range.max <= 1.) ) {
            range.max = times[i];
        }
        frames.setFramesNeeded(*_srcClip, range);
    }
}

bool
RetimePlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                    OfxRectD &rod)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return false;
    }
    SourceFrames src;
    getSourceFrames(args.time, eFieldNone, &src);
    if (src.boxed) {
        // the union of the RoDs of the frames read. The black samples are merged into one, so at
        // least one of the (two or more) samples is not black.
        bool first = true;
        for (std::vector<BoxSample>::const_iterator it = src.box.begin(); it != src.box.end(); ++it) {
            if ( it->black() ) {
                continue;
            }
            const OfxRectD frameRoD = _srcClip->getRegionOfDefinition(it->time, args.view);
            if (first) {
                rod = frameRoD;
                first = false;
            } else {
                Coords::rectBoundingBox(rod, frameRoD, &rod);
            }
        }
        assert(!first);

        return true;
    }
    if (src.blended && src.original) {
        // keep the host default, as before Before/After existed
        return false;
    }
    // union of the RoDs of the frames read, empty if they are all black
    rod.x1 = rod.y1 = rod.x2 = rod.y2 = 0.;
    if (!src.fromBlack) {
        rod = _srcClip->getRegionOfDefinition(src.from, args.view);
    }
    if (src.blended && !src.toBlack) {
        const OfxRectD toRoD = _srcClip->getRegionOfDefinition(src.to, args.view);
        if (src.fromBlack) {
            rod = toRoD;
        } else {
            Coords::rectBoundingBox(rod, toRoD, &rod);
        }
    }

    return true;
}

bool
RetimePlugin::isIdentity(const IsIdentityArguments &args,
                         Clip * &identityClip,
                         double &identityTime
                         , int& /*view*/, std::string& /*plane*/)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return false;
    }
    SourceFrames src;
    getSourceFrames(args.time, args.fieldToRender, &src);
    if (src.blended || src.boxed || src.fromBlack || src.boxTooLong) { // boxTooLong: the render fails
        return false;
    }
    identityClip = _srcClip;
    identityTime = src.from;

    return true;
}

void
RetimePlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // a black output outside of the input frame range varies from frame to frame, even with a still input
    if ( !isFrameTiming() && ( (_before->getValue() == eBeforeAfterBlack) || (_after->getValue() == eBeforeAfterBlack) ) ) {
        clipPreferences.setOutputFrameVarying(true);
    }
}

// a relative tolerance on a number of output frames, so that rounding errors do not add an output frame that
// starts at the end of the input
static constexpr double kOutputFramesTolerance = 1e-9;

// the offset of the last output frame from the first one, for an output that plays the input in outputFrames
// frames (n / speed, or n times Duration, which may be fractional): the last output frame that starts in the
// input, e.g. 3 for 3.33 frames and 19 for 20; 0 for less than one frame
static double
lastFrameOffset(double outputFrames)
{
    return (std::max)(std::ceil( outputFrames * (1. - kOutputFramesTolerance) ) - 1., 0.);
}

// the furthest output duration that getSpeedDuration() considers, for an input of the given number of
// frames: a slower speed gives the host default. Hosts may evaluate an integral slowly (e.g. Natron
// integrates an expression numerically, frame by frame), and this is called from the host's frame range
// queries, so the search must stay short.
static double
maxSpeedDuration(double frames)
{
    return (std::min)(frames * 1000., 1e5);
}

// The offset of the last output frame from the first one, at the current speed. The input frame range
// is n whole frames (n = max - min + 1: source frame f covers f to f+1, as in getSourceTime()), and the
// output frame at offset d starts at the signed integral I(d) of the speed, from the start of the input
// frame range to that start plus d, counted from the start of the input (or, with Reverse input,
// backwards from its end). The offset is the largest whole d with I(d) < n: the last output frame that
// starts in the input. E.g. 10 input frames give 19 at speed 0.5 (20 output frames), 9 at speed 1, 4 at
// speed 2 and 3 at speed 3. None (the host default) if the input range is empty, if the integral is
// negative (the speed plays the frames before the input, or after it with Reverse input), or if the
// end of the input is not reached within maxSpeedDuration() frames (a speed that is 0, too small or NaN).
// - A constant speed (no keys, and the same value at the start, middle and end of the input range):
//   d = ceil(n / speed) - 1 (lastFrameOffset()). Natron reports keys for a parameter with an expression, so
//   an expression is searched as below; the probes guard against hosts that report no keys for a varying
//   speed.
// - An animated speed: d is searched by doubling, then by bisection on whole frames. This is exact
//   if the integral is monotonic (the speed does not change sign). If the speed changes sign, d is
//   between the last probed duration where the integral is below n and the first one where it reaches
//   it: frames where the integral is negative or goes back may be included.
std::optional<double>
RetimePlugin::getSpeedDuration(const OfxRangeD &srcRange)
{
    const double length = srcRange.max - srcRange.min;
    if ( !(length >= 0.) || !(length < kMaxBeforeAfterFrame) ) {
        return std::nullopt;
    }
    const double frames = length + 1.;
    const double maxDuration = maxSpeedDuration(frames);
    const double target = frames * (1. - kOutputFramesTolerance);
    const double speed = _speed->getValueAtTime(srcRange.min);
    if ( (_speed->getNumKeys() == 0) &&
         (_speed->getValueAtTime(srcRange.min + length / 2) == speed) &&
         (_speed->getValueAtTime(srcRange.max) == speed) ) {
        if ( !(speed > 0.) ) { // also NaN
            return std::nullopt;
        }
        const double outputFrames = frames / speed;
        if ( !(outputFrames <= maxDuration) ) {
            return std::nullopt;
        }

        return lastFrameOffset(outputFrames); // 0 for an infinite speed
    }
    double lo = 0.; // the integral is below the input frames after lo frames
    double hi = 1.;
    for (;;) {
        const double c = _speed->integrate(srcRange.min, srcRange.min + hi);
        if (c >= target) {
            break;
        }
        if ( !(c == c) || (hi >= maxDuration) ) { // NaN, or too slow (or negative)
            return std::nullopt;
        }
        lo = hi;
        hi = (std::min)(hi * 2, maxDuration);
    }
    // the integral reaches the input frames after hi frames, not after lo frames
    while (hi - lo > 1.) {
        const double mid = std::floor( (lo + hi) / 2 );
        if (_speed->integrate(srcRange.min, srcRange.min + mid) >= target) {
            hi = mid;
        } else {
            lo = mid;
        }
    }

    return lo;
}

/* override the time domain action, only for the general context */
bool
RetimePlugin::getTimeDomain(OfxRangeD &range)
{
    // kOfxImageEffectActionGetTimeDomain: "Only effects instantiated in the General Context can have
    // this called on them. In all other the host is in strict control over the temporal duration of the effect."
    if ( (getContext() != eContextGeneral) || !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    // Timing: Input frame: the curve may show any input frame at any time; keep the input time domain
    if ( isFrameTiming() ) {
        return false;
    }
    // how many frames on the input clip
    const OfxRangeD srcRange = _srcClip->getFrameRange();
    // an infinite end (a generator's) can't be scaled: a retimed infinite range is still infinite, so keep the input
    // time domain (the arithmetic below would give a finite end near frame 0, or one beyond int)
    if ( ofxsFrameIsInfiniteMin(srcRange.min) || ofxsFrameIsInfiniteMax(srcRange.max) ) {
        return false;
    }
    if (_duration) {
        assert(!_warp);
        // Hosts without parametric parameters: the Duration param sets the duration of the effect
        // (it can not always be derived from the speed, e.g. one wired to an expression).
        double duration;
        _duration->getValue(duration); //don't animate

        range.min = srcRange.min;
        if (_majorVersion >= kVersionFrameIntervals) {
            // version 2: the input as whole frames, as with the speed (see getSpeedDuration()): Duration
            // times the input frames are shown, e.g. frames 0 to 51 for 26 input frames and Duration 2
            const double outputFrames = (srcRange.max - srcRange.min + 1.) * duration;
            if ( !(outputFrames >= 0.) ) { // NaN (from an expression): the host default, as for the speed
                return false;
            }
            range.max = srcRange.min + lastFrameOffset(outputFrames);
        } else {
            range.max = srcRange.min + (srcRange.max - srcRange.min) * duration;
        }

        return true;
    }
    // Version 1 (as in Natron 2.5): the input time domain
    if (_majorVersion < kVersionFrameIntervals) {
        return false;
    }
    // From the speed: the output starts with the input (the speed is integrated from there) and ends
    // when the input frame range has been played (forwards, or backwards). The warp curve maps that
    // part of the output, from 0 to 1 on its X axis, so it does not change the range.
    if (_speed) {
        if ( const std::optional<double> duration = getSpeedDuration(srcRange) ) {
            range.min = srcRange.min;
            range.max = srcRange.min + *duration;

            return true;
        }
    }

    // the input range is empty, or the speed is 0, negative or too small: the default, i.e. the input time domain
    return false;
}

// the internal render function
template <int nComponents>
void
RetimePlugin::renderInternal(const RenderArguments &args,
                             const SourceFrames &frames,
                             BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        if (frames.boxed) {
            renderBox<unsigned char, nComponents, 255>(args, frames);
            break;
        }
        ImageBlender<unsigned char, nComponents> fred(*this);
        setupAndProcess(fred, args, frames);
        break;
    }
    case eBitDepthUShort: {
        if (frames.boxed) {
            renderBox<unsigned short, nComponents, 65535>(args, frames);
            break;
        }
        ImageBlender<unsigned short, nComponents> fred(*this);
        setupAndProcess(fred, args, frames);
        break;
    }
    case eBitDepthFloat: {
        if (frames.boxed) {
            renderBox<float, nComponents, 1>(args, frames);
            break;
        }
        ImageBlender<float, nComponents> fred(*this);
        setupAndProcess(fred, args, frames);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
RetimePlugin::render(const RenderArguments &args)
{
    const double time = args.time;
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );

    {
        FilterEnum filter;
        BeforeAfterEnum before, after;
        const char* error = getChoices(time, &filter, &before, &after);
        ofxsRenderFailsUnless(*this, error == nullptr, error);
    }

    // figure the frames we should be retiming from
    SourceFrames frames;
    getSourceFrames(time, args.fieldToRender, &frames);
    ofxsRenderFailsUnless(*this, !frames.boxTooLong, kMaxBoxSamplesMessage);

    // a single source frame (an identity, see isIdentity()) is copied: a host may render an identity effect
    // do the rendering
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, frames, dstBitDepth);
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, frames, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, frames, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        renderInternal<1>(args, frames, dstBitDepth);
    }
} // RetimePlugin::render

mDeclarePluginFactoryVersioned(RetimePluginFactory,; , {});
template<unsigned int majorVersion>
void
RetimePluginFactory<majorVersion>::load()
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
RetimePluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // version 1 (Natron 2.5 and earlier) is kept for old projects
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // Say we are a transition context
    desc.addSupportedContext(eContextRetimer);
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
    desc.setRenderTwiceAlways(true); // each field has to be rendered separately, since it may come from a different time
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
RetimePluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                     ContextEnum context)
{
    // we are a transition, so define the sourceTo input clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(true); // say we will be doing random time access on this clip
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setFieldExtraction(eFieldExtractDoubled); // which is the default anyway

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setFieldExtraction(eFieldExtractDoubled); // which is the default anyway
    dstClip->setSupportsTiles(kSupportsTiles);

    // make a page to put it in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // what param we have is dependant on the host
    if (context == eContextRetimer) {
        // Define the mandated kOfxImageEffectRetimerParamName param, note that we don't do anything with this other than.
        // describe it. It is not a true param but how the host indicates to the plug-in which frame
        // it wants you to retime to. It appears on no plug-in side UI, it is purely the host's to manage.
        DoubleParamDescriptor *param = desc.defineDoubleParam(kOfxImageEffectRetimerParamName);
        (void)param;
    }  else {
        // We are a general or filter context, define a speed param and a page of controls to put that in
        if (majorVersion >= kVersionFrameIntervals) {
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamTiming);
                param->setLabel(kParamTimingLabel);
                param->setHint(kParamTimingHint);
                assert(param->getNOptions() == eTimingSpeed);
                param->appendOption(kParamTimingOptionSpeed);
                assert(param->getNOptions() == eTimingFrame);
                param->appendOption(kParamTimingOptionFrame);
                param->setDefault( (int)eTimingSpeed );
                param->setAnimates(false); // used in getTimeDomain()
                desc.addClipPreferencesSlaveParam(*param); // used in getClipPreferences()
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                DoubleParamDescriptor *param = desc.defineDoubleParam(kParamLookup);
                param->setLabel(kParamLookupLabel);
                param->setHint(kParamLookupHint);
                param->setDefault(kParamLookupDefault);
                param->setIncrement(1.);
                param->setAnimates(true);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                BooleanParamDescriptor *param = desc.defineBooleanParam(kParamLookupInitialised);
                param->setDefault(false);
                param->setIsSecretAndDisabled(true); // always secret
                param->setAnimates(false);
                param->setEvaluateOnChange(false);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
        // reverse_input
        {
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamReverseInput);
            param->setDefault(false);
            param->setHint(kParamReverseInputHint);
            param->setLabel(kParamReverseInputLabel);
            param->setAnimates(true);
            if (page) {
                page->addChild(*param);
            }
        }

        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSpeed);
            param->setLabel(kParamSpeedLabel);
            param->setHint(kParamSpeedHint);
            param->setDefault(1);
            param->setIncrement(0.05);
            param->setDisplayRange(0.1, 10.);
            param->setAnimates(true); // can animate
            param->setCacheInvalidation(eCacheInvalidateValueChangeToEnd); // any speed change affects all frames to end of sequence
            param->setDoubleType(eDoubleTypeScale);
            if (page) {
                page->addChild(*param);
            }
        }

        // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
        const bool supportsParametricParameter = getImageEffectHostDescription()->supportsParametricParameter;
        if (supportsParametricParameter) {
            PageParamDescriptor* page = desc.definePageParam(kPageTimeWarp);
            if (page) {
                page->setLabel(kPageTimeWarpLabel);
            }
            {
                ParametricParamDescriptor* param = desc.defineParametricParam(kParamWarp);
                assert(param);
                param->setLabel(kParamWarpLabel);
                param->setHint(kParamWarpHint);

                // define it as one dimensional
                param->setDimension(1);
                param->setDimensionLabel(kParamWarp, 0);

                const OfxRGBColourD blue  = {0.5, 0.5, 1};      //set blue color to blue curve
                param->setUIColour( 0, blue );

                // set the min/max parametric range to 0..1
                param->setRange(0.0, 1.0);
                // set the default Y range to 0..1 for all dimensions
                param->setDimensionDisplayRange(0., 1., 0);

                param->setIdentity(0);

                // add param to page
                if (page) {
                    page->addChild(*param);
                }
            }
        } else if (context == eContextGeneral) {
            // If we are a general context, we can change the duration of the effect, so have a param to do that
            // We need a separate param as it is impossible to derive this from a speed param and the input clip
            // duration (the speed may be animating or wired to an expression).

            // This is not possible if there's a warp curve.

            // We are a general or filter context, define a speed param and a page of controls to put that in
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamDuration);
            param->setLabel(kParamDurationLabel);
            param->setHint(kParamDurationHint);
            param->setDefault(1);
            param->setIncrement(0.1);
            param->setRange(0, 10);
            param->setDisplayRange(0, 10);
            param->setAnimates(false); // used in getTimeDomain()
            param->setDoubleType(eDoubleTypeScale);

            // add param to page
            if (page) {
                page->addChild(*param);
            }
        }
    }

    // version 1: Original (the default) asks the input for frames outside its range, as before these params
    // existed; version 2: Hold
    const BeforeAfterEnum beforeAfterDefault = (majorVersion >= kVersionFrameIntervals) ? eBeforeAfterHold : eBeforeAfterOriginal;
    defineBeforeAfterParam(desc, page, kParamBefore, kParamBeforeLabel, kParamBeforeHint, beforeAfterDefault);
    defineBeforeAfterParam(desc, page, kParamAfter, kParamAfterLabel, kParamAfterHint, beforeAfterDefault);
    // the filter comes after Before and After (#390)
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamFilter);
        param->setLabel(kParamFilterLabel);
        param->setHint(kParamFilterHint);
        assert(param->getNOptions() == eFilterNone);
        param->appendOption(kParamFilterOptionNone);
        assert(param->getNOptions() == eFilterNearest);
        if (majorVersion >= kVersionFrameIntervals) {
            param->appendOption(kParamFilterOptionNearest);
        } else {
            param->appendOption(kParamFilterOptionNearestV1);
        }
        assert(param->getNOptions() == eFilterLinear);
        param->appendOption(kParamFilterOptionLinear);
        assert(param->getNOptions() == eFilterBox);
        param->appendOption(kParamFilterOptionBox);
        param->setDefault( (int)( (majorVersion >= kVersionFrameIntervals) ? kParamFilterDefault : kParamFilterDefaultV1 ) );
        if (page) {
            page->addChild(*param);
        }
    }
    if (majorVersion >= kVersionFrameIntervals) {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamRetimeShutter);
        param->setLabel(kParamRetimeShutterLabel);
        param->setHint(kParamRetimeShutterHint);
        param->setDefault(kParamRetimeShutterDefault);
        param->setIncrement(0.1);
        // no range, as the reference's (negative: back from the output time)
        param->setDisplayRange(0., 1.);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
} // RetimePluginFactory::describeInContext

/** @brief The create instance function, the plugin must return an object derived from the \ref ImageEffect class */
template<unsigned int majorVersion>
ImageEffect*
RetimePluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                  ContextEnum /*context*/)
{
    // false in Nuke 8 to 11.1, whose parametric suite is broken (Support, NatronGitHub/openfx#351)
    const bool supportsParametricParameter = getImageEffectHostDescription()->supportsParametricParameter;

    return new RetimePlugin(handle, supportsParametricParameter, majorVersion);
}

static RetimePluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
static RetimePluginFactory<1> p_v1(kPluginIdentifier, kPluginVersionMinorV1);
mRegisterPluginFactoryInstance(p_v1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
