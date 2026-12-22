/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2026 The Natron Developers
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
 * OFX ScreenKeyer plugin: a colour-difference keyer against one screen colour.
 *
 * The algorithm, stage by stage, is described in ScreenKeyer.md (next to this file). The render
 * runs these stages, each in its own function below:
 *
 *   cropSource        the source crops (crop bounds, edge methods);
 *   ScreenKey         the key and the despill (screen balance, gain, biases, tuning curve);
 *   blurPlane         the pre-blur of the image that the matte is computed from;
 *   processMatte      the screen matte processing: clip, rollback, despot, dilate, softness;
 *   replaceColour     the colour put back where a stage changes the matte;
 *   render            the inside mask, the outside mask, the source alpha and the views.
 *
 * Everything is computed in floating point on the pixels of the source's region of definition,
 * independently of how the host splits the image into tiles or threads.
 */

#include <algorithm>
#include <cassert>
#include <cfloat> // DBL_MAX
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsMultiThread.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsNonFinite.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "ScreenKeyer"
#define kPluginGrouping "Keyer"
#define kPluginDescription \
    "A colour-difference keyer that keys against one screen colour, with an intrinsic despill.\n" \
    "\n" \
    "The primary channel of the screen colour (its largest one) is compared with a weighted mix of " \
    "the two other channels; Screen Balance sets the mix. The ratio of that colour difference in a " \
    "pixel to the one of the screen colour gives the key amount. The despill subtracts the screen " \
    "colour times that amount from the pixel, and the matte is raised to the largest channel of the " \
    "despilled colour, so that the result is a legal premultiplied colour.\n" \
    "\n" \
    "Screen Gain makes the key stronger: it desaturates the screen colour that is subtracted and " \
    "scales the ratio. Alpha Bias and Despill Bias are colours that the pixel and the screen colour " \
    "are divided by, channel by channel, before the key and before the despill. The Tuning gains " \
    "scale the key in the shadows, the midtones and the highlights of the primary channel.\n" \
    "\n" \
    "The screen matte can then be clipped (Clip Black, Clip White, with Clip Rollback to restore " \
    "the edges that the clip removed), cleaned of small spots (Screen Despot Black and White), " \
    "grown or shrunk (Screen Dilate) and softened (Screen Softness). Where the matte is raised, the " \
    "Screen Replace method puts colour back. The inside mask (InM) makes the foreground opaque, the " \
    "outside mask (OutM) removes it, and the source alpha can be added to the inside mask or " \
    "multiplied in. The crops replace the source outside a rectangle before keying.\n" \
    "\n" \
    "The spatial sizes (Screen PreBlur, Clip Rollback, the despots, Screen Dilate and Screen " \
    "Softness) are in pixels at full resolution, the same along both axes; the pixel aspect ratio does " \
    "not change them.\n" \
    "\n" \
    "The View chooses the output: the (cropped) source, its alpha, the screen matte, the masks, the " \
    "combined matte, a status image, the source with the final matte, the keyed result, or that " \
    "result over the Bg input.\n" \
    "\n" \
    "The Status view shows black where the result is transparent, white where it is opaque and grey " \
    "elsewhere, then tints in green the pixels that the screen matte processing raised, in blue " \
    "those that the inside mask made more opaque, and in dark red those that the outside mask or " \
    "the source alpha made more transparent."

#define kPluginIdentifier "net.sf.openfx.ScreenKeyer"
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kClipSourceHint "The image to key."
#define kClipInsideMask "InM"
#define kClipInsideMaskHint "The inside mask (holdout or core matte): where it is 1, the result is the opaque foreground, " \
    "coloured by the Inside Replace method. Its channel is chosen by InM Component."
#define kClipOutsideMask "OutM"
#define kClipOutsideMaskHint "The outside mask (garbage matte): the result is multiplied by 1 minus the mask. It has " \
    "priority over the inside mask. Its channel is chosen by OutM Component."
#define kClipBg "Bg"
#define kClipBgHint "The background that the Composite view puts the result over."

#define kParamView "show"
#define kParamViewLabel "View"
#define kParamViewHint "What to render."
#define kParamViewOptionSource "Source", "The source, after the crops.", "source"
#define kParamViewOptionSourceAlpha "Source Alpha", "The alpha of the source, as grey.", "sourcealpha"
#define kParamViewOptionScreenMatte "Screen Matte", "The screen matte, after the screen matte processing and the replace colour, as grey.", "screenmatte"
#define kParamViewOptionInsideMask "Inside Mask", "The inside mask, as grey. When Source Alpha is Add To Inside Mask, the inside mask with the source alpha added, as the matte uses it.", "insidemask"
#define kParamViewOptionOutsideMask "Outside Mask", "The outside mask, as grey.", "outsidemask"
#define kParamViewOptionCombinedMatte "Combined Matte", "The final matte, after the masks and the source alpha, as grey.", "combinedmatte"
#define kParamViewOptionStatus "Status", "Black where the result is transparent, white where it is opaque, grey elsewhere; green where the screen matte processing raised the matte, blue where the inside mask raised it, dark red where the outside mask or the source alpha lowered it.", "status"
#define kParamViewOptionIntermediateResult "Intermediate Result", "The source colour, with the final matte as alpha (no despill).", "intermediate"
#define kParamViewOptionFinalResult "Final Result", "The despilled, premultiplied foreground, with the final matte as alpha.", "final"
#define kParamViewOptionComposite "Composite", "The final result over the Bg input.", "composite"
enum ViewEnum
{
    eViewSource = 0,
    eViewSourceAlpha,
    eViewScreenMatte,
    eViewInsideMask,
    eViewOutsideMask,
    eViewCombinedMatte,
    eViewStatus,
    eViewIntermediateResult,
    eViewFinalResult,
    eViewComposite,
};

#define kParamUnpremultiply "unpremultiply"
#define kParamUnpremultiplyLabel "Unpremultiply Result"
#define kParamUnpremultiplyHint "In the Final Result view, divide the colour by the alpha (0 where the alpha is 0, or below 2^-24 in magnitude)."

#define kParamScreenColor "screenColor"
#define kParamScreenColorLabel "Screen Colour"
#define kParamScreenColorHint "The colour of the screen, usually a blue or a green. Its largest channel is the primary channel of the key. A grey or black screen colour keys nothing."

#define kParamScreenGain "screenGain"
#define kParamScreenGainLabel "Screen Gain"
#define kParamScreenGainHint "How strongly the screen colour is keyed: above 1, more of the image becomes transparent. The screen colour that the despill subtracts is desaturated towards its grey by the inverse of the gain."

#define kParamScreenBalance "screenBalance"
#define kParamScreenBalanceLabel "Screen Balance"
#define kParamScreenBalanceHint "The weights of the two other channels in the colour difference: at 0, the primary channel is compared with the smaller of the two other channels of the screen colour; at 1, with the larger one; at 0.5, with their mean. Each edit of the Screen Colour sets it to 0.95 for a blue screen (blue larger than red and green) and to 0.5 otherwise, until it is set by hand."

// A hidden boolean: on once the Screen Balance has been set by hand, which stops its update from the
// Screen Colour (saved with the project).
#define kParamBalanceSet "balanceSet"
#define kParamBalanceSetLabel "Balance Set"
#define kParamBalanceSetHint "Whether the Screen Balance was set by hand: while it is on, changes of the Screen Colour leave the balance alone."

#define kParamAlphaBias "alphaBias"
#define kParamAlphaBiasLabel "Alpha Bias"
#define kParamAlphaBiasHint "A colour that the pixel and the screen colour are divided by, channel by channel, before the key (only its hue and its sign matter; a zero channel is left out of the key). Pick a colour of the foreground that the key makes too transparent, when the screen colour is not a pure primary."

#define kParamDespillBias "despillBias"
#define kParamDespillBiasLabel "Despill Bias"
#define kParamDespillBiasHint "The same as Alpha Bias, for the despill only. Pick a skin tone or a hair colour to remove the spill that is left around the foreground."

#define kParamDespillBiasIsAlphaBias "despillBiasIsAlphaBias"
#define kParamDespillBiasIsAlphaBiasLabel "Use Alpha Bias for Despill"
#define kParamDespillBiasIsAlphaBiasHint "Use the Alpha Bias for the despill too (Despill Bias is then ignored)."

#define kParamPreBlur "screenPreBlur"
#define kParamPreBlurLabel "Screen PreBlur"
#define kParamPreBlurHint "Blur the image that the screen matte is computed from by this size, in pixels (the colour is still despilled from the unblurred source). This helps with grainy or compressed footage."

#define kGroupScreenMatte "screenMatte"
#define kGroupScreenMatteLabel "Screen Matte"

#define kParamScreenClipMin "screenClipMin"
#define kParamScreenClipMinLabel "Clip Black"
#define kParamScreenClipMinHint "The screen matte is stretched so that the values below Clip Black become 0."

#define kParamScreenClipMax "screenClipMax"
#define kParamScreenClipMaxLabel "Clip White"
#define kParamScreenClipMaxHint "The screen matte is stretched so that the values above Clip White become 1."

#define kParamScreenClipRollback "screenClipRollback"
#define kParamScreenClipRollbackLabel "Clip Rollback"
#define kParamScreenClipRollbackHint "Restore the edges that the clip removed, within this distance in pixels of the clipped matte."

#define kParamScreenDilate "screenDilate"
#define kParamScreenDilateLabel "Screen Dilate"
#define kParamScreenDilateHint "Grow (positive) or shrink (negative) the screen matte by this distance in pixels, with sub-pixel precision."

#define kParamScreenSoftness "screenSoftness"
#define kParamScreenSoftnessLabel "Screen Softness"
#define kParamScreenSoftnessHint "Blur the screen matte by this size in pixels."

#define kParamScreenDespotBlack "screenDespotBlack"
#define kParamScreenDespotBlackLabel "Screen Despot Black"
#define kParamScreenDespotBlackHint "Remove the black spots up to this size in pixels from the opaque areas of the screen matte (a dilation followed by an erosion)."

#define kParamScreenDespotWhite "screenDespotWhite"
#define kParamScreenDespotWhiteLabel "Screen Despot White"
#define kParamScreenDespotWhiteHint "Remove the white spots up to this size in pixels from the transparent areas of the screen matte (an erosion followed by a dilation)."

#define kParamReplaceOptionNone "None", "The colour is left as it is.", "none"
#define kParamReplaceOptionSource "Source", "The spill that the despill removed is added back, in proportion to the raise of the matte.", "source"
#define kParamReplaceOptionHardColor "Hard Colour", "The replace colour, times the raise of the matte, is added.", "hardcolor"
#define kParamReplaceOptionSoftColor "Soft Colour", "The replace colour, with the brightness of the spill that the despill removed, times the raise of the matte, is added.", "softcolor"
enum ReplaceEnum
{
    eReplaceNone = 0,
    eReplaceSource,
    eReplaceHardColor,
    eReplaceSoftColor,
};

#define kParamScreenReplace "screenReplace"
#define kParamScreenReplaceLabel "Screen Replace"
#define kParamScreenReplaceHint "How to colour the pixels where the screen matte processing raised the matte. Where it lowered the matte, the colour is scaled down with it."

#define kParamScreenReplaceColor "screenReplaceColor"
#define kParamScreenReplaceColorLabel "Screen Replace Colour"
#define kParamScreenReplaceColorHint "The colour that Hard Colour and Soft Colour add where the screen matte processing raised the matte."

#define kGroupTuning "tuning"
#define kGroupTuningLabel "Tuning"

#define kParamMidPoint "midPoint"
#define kParamMidPointLabel "Mid Tones At"
#define kParamMidPointHint "The level of the primary channel that the Midtones Gain applies to."

#define kParamShadowGain "shadowGain"
#define kParamShadowGainLabel "Shadow Gain"
#define kParamShadowGainHint "Scales the key where the primary channel is dark: above 1, the dark areas become more transparent."

#define kParamMidtonesGain "midtonesGain"
#define kParamMidtonesGainLabel "Midtones Gain"
#define kParamMidtonesGainHint "Scales the key where the primary channel is at the Mid Tones At level."

#define kParamHighlightsGain "highlightsGain"
#define kParamHighlightsGainLabel "Highlights Gain"
#define kParamHighlightsGainHint "Scales the key where the primary channel is bright."

#define kGroupInsideMask "insideMask"
#define kGroupInsideMaskLabel "Inside Mask"

#define kParamSourceAlpha "sourceAlphaHandling"
#define kParamSourceAlphaLabel "Source Alpha"
#define kParamSourceAlphaHint "What to do with the alpha of the source."
#define kParamSourceAlphaOptionIgnore "Ignore", "The source alpha is not used.", "ignore"
#define kParamSourceAlphaOptionAddToInsideMask "Add To Inside Mask", "The source alpha, clamped to [0, 1], is added to the inside mask (their union, m + a - m a).", "addtoinsidemask"
#define kParamSourceAlphaOptionNormal "Normal", "The result is multiplied by the source alpha, clamped to [0, 1].", "normal"
enum SourceAlphaEnum
{
    eSourceAlphaIgnore = 0,
    eSourceAlphaAddToInsideMask,
    eSourceAlphaNormal,
};

#define kParamInsideReplace "insideReplace"
#define kParamInsideReplaceLabel "Inside Replace"
#define kParamInsideReplaceHint "How to colour the pixels that the inside mask makes more opaque."

#define kParamInsideReplaceColor "insideReplaceColor"
#define kParamInsideReplaceColorLabel "Inside Replace Colour"
#define kParamInsideReplaceColorHint "The colour that Hard Colour and Soft Colour add where the inside mask raised the matte."

#define kGroupCrops "crops"
#define kGroupCropsLabel "Crops"

#define kParamCropMethodOptionColor "Colour", "The Edge Colour.", "color"
#define kParamCropMethodOptionRepeat "Repeat", "The nearest pixel inside the crop.", "repeat"
#define kParamCropMethodOptionReflect "Reflect", "The mirror image of the pixels inside the crop.", "reflect"
#define kParamCropMethodOptionWrap "Wrap", "The pixels inside the crop, repeated periodically.", "wrap"
enum CropMethodEnum
{
    eCropColor = 0,
    eCropRepeat,
    eCropReflect,
    eCropWrap,
};

#define kParamCropXMethod "cropXMethod"
#define kParamCropXMethodLabel "X Method"
#define kParamCropXMethodHint "What the source becomes left and right of the crop."

#define kParamCropYMethod "cropYMethod"
#define kParamCropYMethodLabel "Y Method"
#define kParamCropYMethodHint "What the source becomes below and above the crop."

#define kParamCropEdgeColor "cropEdgeColor"
#define kParamCropEdgeColorLabel "Edge Colour"
#define kParamCropEdgeColorHint "The colour (and alpha) outside the crop where its method is Colour."

#define kParamCropLeft "cropLeft"
#define kParamCropLeftLabel "Left"
#define kParamCropLeftHint "The left side of the crop, as a fraction of the source width."

#define kParamCropRight "cropRight"
#define kParamCropRightLabel "Right"
#define kParamCropRightHint "The right side of the crop, as a fraction of the source width."

#define kParamCropBottom "cropBottom"
#define kParamCropBottomLabel "Bottom"
#define kParamCropBottomHint "The bottom of the crop, as a fraction of the source height."

#define kParamCropTop "cropTop"
#define kParamCropTopLabel "Top"
#define kParamCropTopHint "The top of the crop, as a fraction of the source height."

#define kParamMaskComponentOptionNone "None", "The mask is not used.", "none"
#define kParamMaskComponentOptionLuminance "Luminance", "The mean of the red, green and blue channels.", "luminance"
#define kParamMaskComponentOptionInvertedLuminance "Inverted Luminance", "1 minus the mean of the red, green and blue channels.", "invertedluminance"
#define kParamMaskComponentOptionAlpha "Alpha", "The alpha channel.", "alpha"
#define kParamMaskComponentOptionInvertedAlpha "Inverted Alpha", "1 minus the alpha channel.", "invertedalpha"
enum MaskComponentEnum
{
    eMaskNone = 0,
    eMaskLuminance,
    eMaskInvertedLuminance,
    eMaskAlpha,
    eMaskInvertedAlpha,
};

#define kParamInsideComponent "insideComponent"
#define kParamInsideComponentLabel "InM Component"
#define kParamInsideComponentHint "The channel of the InM input that is the inside mask."

#define kParamOutsideComponent "outsideComponent"
#define kParamOutsideComponentLabel "OutM Component"
#define kParamOutsideComponentHint "The channel of the OutM input that is the outside mask."

#ifdef SCREENKEYER_KL_COMPAT
// The size of the sampled tuning curve (see TuningCurve).
static const int kTuningTableSize = 1024;
#endif
// The smallest Screen Gain: smaller ones, 0 included, key as this one (no division by zero).
static const double kMinScreenGain = 1e-4;
// The Status view: final alphas below this are transparent (black), and at least 1 minus this, opaque.
static const double kStatusEpsilon = 1. / 32768.;
// Unpremultiply Result divides the colour by every final alpha of at least 2^-24, the step of the
// reference's final alphas near 0 (its renders divide at 2^-24 and above, and are 0 below): an
// alpha below it is a rounding residue (on a pure screen, for example), whose colour stays 0.
static const double kUnpremultiplyMinAlpha = 1. / 16777216.;
// The largest kernel window of the grow operator (offsets), past which a render fails with a
// message instead of allocating without bound (a size of about 1000 pixels); sizes that cover the
// whole image take a shortcut and need no window.
static const double kMaxGrowWindow = 4. * 1024. * 1024.;
// the message of a grow past kMaxGrowWindow
static const char* const kGrowTooLarge =
    "ScreenKeyer: a Screen Dilate, Despot or Clip Rollback this large on this image needs too much memory; use a smaller size.";
// A blur (pre-blur, softness) whose margin along an axis would pass this many pixels fails with a
// message (a softness past the image size is capped, see blurPlane).
static const int kMaxBlurMargin = 4 * 1024 * 1024;
// The display range of the spatial sizes, in pixels, as described; an instance changes it to this
// fraction of the source format's width, on the hosts that allow it (see updateSizeDisplayRanges).
static const double kSizeDisplayMax = 50.;
static const double kSizeDisplayWidthFraction = 0.028;

//////////////////////////////////////////////////////////////////////////////
// Small helpers.

// The matte m raised to each channel of the colour c in turn, "c > m ? c : m": a NaN channel drops
// out (the comparison is false) and a NaN m stays NaN, as in the reference host's renders.
inline double
chainMax(double m,
         const double c[3])
{
    for (int i = 0; i < 3; ++i) {
        m = (c[i] > m) ? c[i] : m;
    }

    return m;
}

// The largest channel of the colour c; NaN channels drop out (-infinity if all are NaN).
inline double
nanMax3(const double c[3])
{
    return chainMax(-std::numeric_limits<double>::infinity(), c);
}

// v clamped to [0, 1]; NaN stays NaN.
inline double
clamp01(double v)
{
    return v < 0. ? 0. : (v > 1. ? 1. : v);
}

#ifdef SCREENKEYER_KL_COMPAT
// The reference host's renders match mattes and masks kept at 16 bits: v in [0, 1] truncated (or
// rounded) to a multiple of 1 / steps.
inline double
quantize16(double v,
           double steps,
           bool round)
{
    return std::floor(clamp01(v) * steps + (round ? 0.5 : 0.)) / steps;
}

#endif

// The matte a raised to the largest channel of the colour c, clamped to [0, 1]: a NaN channel drops
// out, and a NaN matte stays NaN (chainMax).
inline double
legalMatte(double a,
           const double c[3])
{
    return clamp01( chainMax(a, c) );
}

inline OfxRectI
rectGrow(const OfxRectI& r,
         int d)
{
    OfxRectI g = { r.x1 - d, r.y1 - d, r.x2 + d, r.y2 + d };

    return g;
}

// The intersection of a and b (empty if they don't intersect).
inline OfxRectI
rectIntersect(const OfxRectI& a,
              const OfxRectI& b)
{
    OfxRectI r;

    Coords::rectIntersection(a, b, &r);

    return r;
}

// Whether the host asked to stop the render: the spatial operators check it once per row.
typedef std::function<bool()> AbortFn;

// A render that cannot proceed (its message is shown to the user).
struct RenderError
    : public std::runtime_error
{
    explicit RenderError(const char* what)
        : std::runtime_error(what)
    {
    }
};

// A float image of n channels over a pixel rectangle.
struct Buffer
{
    OfxRectI rect;
    int n;
    std::vector<float> data;

    Buffer()
        : n(0)
    {
        rect.x1 = rect.y1 = rect.x2 = rect.y2 = 0;
    }

    Buffer(const OfxRectI& r,
           int channels,
           float value = 0.f)
        : rect(r)
        , n(channels)
        , data( (size_t)std::max(0, r.x2 - r.x1) * std::max(0, r.y2 - r.y1) * channels, value )
    {
    }

    int width() const { return rect.x2 - rect.x1; }

    float* at(int x,
              int y)
    {
        return &data[( (size_t)(y - rect.y1) * width() + (x - rect.x1) ) * n];
    }

    const float* at(int x,
                    int y) const
    {
        return &data[( (size_t)(y - rect.y1) * width() + (x - rect.x1) ) * n];
    }

    bool contains(int x,
                  int y) const
    {
        return x >= rect.x1 && x < rect.x2 && y >= rect.y1 && y < rect.y2;
    }
};

// Runs f(y) for each row y in [y1, y2), over the host's threads.
template<class F>
class RowLoop
    : public MultiThread::Processor
{
public:
    RowLoop(int y1,
            int y2,
            const F& f)
        : _y1(y1)
        , _y2(y2)
        , _f(f)
    {
    }

    virtual void multiThreadFunction(unsigned int threadID,
                                     unsigned int nThreads) OVERRIDE FINAL
    {
        const int rows = _y2 - _y1;
        const int begin = _y1 + (int)( (long long)rows * threadID / nThreads );
        const int end = _y1 + (int)( (long long)rows * (threadID + 1) / nThreads );

        for (int y = begin; y < end; ++y) {
            _f(y);
        }
    }

private:
    int _y1, _y2;
    const F& _f;
};

template<class F>
void
forEachRow(int y1,
           int y2,
           const F& f)
{
    if (y2 <= y1) {
        return;
    }
    RowLoop<F> loop(y1, y2, f);
    loop.multiThread();
}

// Runs f(i) for the index i of each pixel of rect in a buffer over rect, row by row over the host's
// threads (for the operations of one pixel).
template<class F>
void
forEachPixel(const OfxRectI& rect,
             const F& f)
{
    const size_t w = (size_t)std::max(0, rect.x2 - rect.x1);

    forEachRow(rect.y1, rect.y2, [&](int y) {
        for (size_t i = (size_t)(y - rect.y1) * w, end = i + w; i < end; ++i) {
            f(i);
        }
    });
}

// Reads the pixels of img over rect into out, an RGBA buffer over rect that must be zero-filled:
// only the channels that the image has are written (an RGB image also gets an alpha of 1), so an
// alpha image keeps a colour of 0, and the pixels outside the image (or in a row that it doesn't
// give) stay 0.
template<class PIX, int maxValue>
void
readPixels(const Image& img,
           int nComponents,
           const OfxRectI& rect,
           Buffer& out)
{
    const OfxRectI in = rectIntersect( rect, img.getBounds() );
    if ( Coords::rectIsEmpty(in) ) {
        return;
    }

    // the pixels of a row of the image are contiguous: one address per row
    forEachRow(in.y1, in.y2, [&](int y) {
        const PIX* p = (const PIX*)img.getPixelAddress(in.x1, y);
        if (!p) {
            return;
        }
        float* o = out.at(in.x1, y);
        for (int x = in.x1; x < in.x2; ++x, p += nComponents, o += 4) {
            if (nComponents == 1) {
                o[3] = sampleToFloat<PIX, maxValue>(p[0]);
            } else {
                for (int c = 0; c < 3; ++c) {
                    o[c] = sampleToFloat<PIX, maxValue>(p[c]);
                }
                o[3] = (nComponents == 4) ? sampleToFloat<PIX, maxValue>(p[3]) : 1.f;
            }
        }
    });
}

void
readImage(const Image* img,
          const OfxRectI& rect,
          Buffer& out)
{
    out = Buffer(rect, 4);
    if (!img) {
        return;
    }
    const int nComponents = img->getPixelComponentCount();
    switch ( img->getPixelDepth() ) {
    case eBitDepthUByte:
        readPixels<unsigned char, 255>(*img, nComponents, rect, out);
        break;
    case eBitDepthUShort:
        readPixels<unsigned short, 65535>(*img, nComponents, rect, out);
        break;
    case eBitDepthFloat:
        readPixels<float, 1>(*img, nComponents, rect, out);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

template<class PIX, int maxValue>
void
writePixels(Image& img,
            const OfxRectI& rect,
            const Buffer& in)
{
    const int nComponents = img.getPixelComponentCount();
    const OfxRectI out = rectIntersect( rect, img.getBounds() );
    if ( Coords::rectIsEmpty(out) ) {
        return;
    }

    // the pixels of a row of the image are contiguous: one address per row
    forEachRow(out.y1, out.y2, [&](int y) {
        PIX* p = (PIX*)img.getPixelAddress(out.x1, y);
        if (!p) {
            return;
        }
        const float* v = in.at(out.x1, y);
        for (int x = out.x1; x < out.x2; ++x, p += nComponents, v += 4) {
            for (int c = 0; c < nComponents; ++c) {
                const float f = v[nComponents == 1 ? 3 : c];
                if (maxValue == 1) {
                    p[c] = (PIX)f;
                } else {
                    p[c] = (PIX)( std::floor(clampToUnit<double>(f) * maxValue + 0.5) ); // NaN gives 0
                }
            }
        }
    });
}

// Writes the RGBA buffer in over rect into img (an alpha image takes its alpha).
void
writeImage(Image& img,
           const OfxRectI& rect,
           const Buffer& in)
{
    switch ( img.getPixelDepth() ) {
    case eBitDepthUByte:
        writePixels<unsigned char, 255>(img, rect, in);
        break;
    case eBitDepthUShort:
        writePixels<unsigned short, 65535>(img, rect, in);
        break;
    case eBitDepthFloat:
        writePixels<float, 1>(img, rect, in);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

//////////////////////////////////////////////////////////////////////////////
// Source crops (ScreenKeyer.md, "Source crops").

// The source index of each of the n pixels of an axis, for the crop bounds lo and hi (fractions of
// n, in either order) and the edge method; inside[i] tells whether pixel i is inside the crop.
void
cropAxis(int n,
         double lo,
         double hi,
         CropMethodEnum method,
         std::vector<int>& index,
         std::vector<char>& inside)
{
    index.resize(n);
    inside.resize(n);
    if (lo > hi) {
        std::swap(lo, hi);
    }
    int a = (int)std::floor(lo * n);
    int b = (int)std::floor(hi * n) - 1;
    if ( (lo == hi) || (b < a) ) {
        // no crop on this axis
        a = 0;
        b = n - 1;
    }
    const int span = b - a + 1;
    for (int i = 0; i < n; ++i) {
        inside[i] = (i >= a && i <= b);
        int j;
        switch (method) {
        case eCropReflect: {
            const int period = 2 * span;
            int t = (i - a) % period;
            if (t < 0) {
                t += period;
            }
            j = a + (t < span ? t : period - 1 - t);
            break;
        }
        case eCropWrap: {
            int t = (i - a) % span;
            if (t < 0) {
                t += span;
            }
            j = a + t;
            break;
        }
        case eCropColor:
        case eCropRepeat:
        default:
            j = std::min(std::max(i, a), b);
            break;
        }
        index[i] = j;
    }
}

struct CropParams
{
    double left, right, bottom, top;
    CropMethodEnum xMethod, yMethod;
    float edge[4];

    // Whether the crops change the source.
    bool active() const
    {
        return !(left == 0. && right == 1. && bottom == 0. && top == 1.);
    }
};

// What the crop makes of each pixel of the source's bounds image: the pixel of the crop that it
// shows, or the Edge Colour where a Colour method fills it.
class CropMap
{
public:
    CropMap(const CropParams& crop,
            const OfxRectI& image)
        : _image(image)
        , _xColor(crop.xMethod == eCropColor)
        , _yColor(crop.yMethod == eCropColor)
    {
        cropAxis(image.x2 - image.x1, crop.left, crop.right, crop.xMethod, _ix, _inX);
        cropAxis(image.y2 - image.y1, crop.bottom, crop.top, crop.yMethod, _iy, _inY);
    }

    // Whether a Colour method fills the pixel (x, y).
    bool filled(int x,
                int y) const
    {
        return ( _xColor && !_inX[x - _image.x1] ) || ( _yColor && !_inY[y - _image.y1] );
    }

    // The pixel of the crop that (x, y) shows (where it is not filled).
    int sourceX(int x) const { return _image.x1 + _ix[x - _image.x1]; }
    int sourceY(int y) const { return _image.y1 + _iy[y - _image.y1]; }

    // The rectangle that the crop keeps.
    OfxRectI kept() const
    {
        const int w = _image.x2 - _image.x1, h = _image.y2 - _image.y1;
        OfxRectI k;

        k.x1 = _image.x1 + (int)( std::find(_inX.begin(), _inX.end(), 1) - _inX.begin() );
        k.x2 = _image.x1 + w - (int)( std::find(_inX.rbegin(), _inX.rend(), 1) - _inX.rbegin() );
        k.y1 = _image.y1 + (int)( std::find(_inY.begin(), _inY.end(), 1) - _inY.begin() );
        k.y2 = _image.y1 + h - (int)( std::find(_inY.rbegin(), _inY.rend(), 1) - _inY.rbegin() );

        return k;
    }

private:
    OfxRectI _image;
    bool _xColor, _yColor;
    std::vector<int> _ix, _iy;
    std::vector<char> _inX, _inY;
};

// The one-channel buffer out over rect (inside image): where the crop fills a pixel, fill(x, y);
// elsewhere, the pixel of the one-channel buffer kept (over the crop's pixels) that the crop shows.
template<class F>
void
mapThroughCrop(const CropMap& map,
               const Buffer& kept,
               const OfxRectI& rect,
               const F& fill,
               Buffer& out)
{
    out = Buffer(rect, 1);
    forEachRow(rect.y1, rect.y2, [&](int y) {
        for (int x = rect.x1; x < rect.x2; ++x) {
            *out.at(x, y) = map.filled(x, y) ? (float)fill(x, y) : *kept.at( map.sourceX(x), map.sourceY(y) );
        }
    });
}

// The cropped source over rect (inside the source's bounds srcBounds), from the source pixels src
// (which cover srcBounds when the crop is active, rect otherwise).
void
cropSource(const Buffer& src,
           const OfxRectI& srcBounds,
           const CropParams& crop,
           const OfxRectI& rect,
           Buffer& out)
{
    out = Buffer(rect, 4);
    if ( !crop.active() ) {
        forEachRow(rect.y1, rect.y2, [&](int y) {
            std::copy( src.at(rect.x1, y), src.at(rect.x1, y) + 4 * (rect.x2 - rect.x1), out.at(rect.x1, y) );
        });

        return;
    }
    const CropMap map(crop, srcBounds);
    forEachRow(rect.y1, rect.y2, [&](int y) {
        for (int x = rect.x1; x < rect.x2; ++x) {
            const float* p = map.filled(x, y) ? crop.edge : src.at( map.sourceX(x), map.sourceY(y) );
            std::copy( p, p + 4, out.at(x, y) );
        }
    });
}

//////////////////////////////////////////////////////////////////////////////
// The key and the despill (ScreenKeyer.md, "The key" and "Tuning").

// The cubic B-spline basis of support [-2, 2].
inline double
bspline3(double t)
{
    t = std::abs(t);
    if (t < 1.) {
        return (4. - 6. * t * t + 3. * t * t * t) / 6.;
    }
    if (t < 2.) {
        const double u = 2. - t;

        return u * u * u / 6.;
    }

    return 0.;
}

// The tuning gain at the warped level u (0 at black, 1/2 at the mid point, 1 at white): a uniform
// cubic B-spline with control points every 1/4, the shadow gain up to 0, the midtones gain at 1/2,
// the highlights gain from 1, and the means of their neighbours at 1/4 and 3/4.
double
tuningSpline(double u,
             double low,
             double mid,
             double high)
{
    const double s = std::min(std::max(u, -1.), 2.) * 4.;
    double g = 0.;

    // the basis functions of support [-2, 2] around s (the others are 0)
    for (int k = (int)std::floor(s) - 1, kEnd = (int)std::floor(s) + 2; k <= kEnd; ++k) {
        const double c = (k <= 0) ? low : (k == 1) ? (low + mid) / 2 : (k == 2) ? mid : (k == 3) ? (mid + high) / 2 : high;
        g += c * bspline3(s - k);
    }

    return g;
}

// The tuning curve G of the primary channel's level v: the warp takes the levels 0, m/2, m, (1 + m)/2
// and 1 (m the mid point) to the warped levels 0, 1/4, 1/2, 3/4 and 1, linearly in between, and G is
// the spline of tuningSpline() at the warped level.
class TuningCurve
{
public:
    TuningCurve(double midPoint,
                double low,
                double mid,
                double high)
    {
        const double m = std::min(std::max(midPoint, 0.), 1.);

#ifdef SCREENKEYER_KL_COMPAT
        // The reference host's renders: the curve sampled on a table of n = 1024 entries, whose knots
        // are the entries floor(n q) of the five levels q, read with linear interpolation at
        // (n - 1) v (black-box renders of a ramp of every entry match this rule to 2.5e-7).
        // Doubted: a level q is read at the entry (n - 1) q while its knot is at floor(n q), and the
        // last entry stops short of the warped level 1, so the curve is shifted from the warp by up
        // to one entry in the level. The difference in G is about 1.5e-3 per unit of gain
        // difference at a mid point of 0.5, and grows near a mid point of 1, where the top piece
        // has few entries: 0.013 at 0.95, 0.05 at 0.99 and 0.18 at 0.998 (0.35 for the gains 0, 2
        // and 0).
        // Changed: the warp is evaluated exactly, with no table.
        const int n = kTuningTableSize;
        const int knots[5] = { 0, (int)std::floor(n * m / 2), (int)std::floor(n * m), (int)std::floor(n * (1 + m) / 2), n };
        _table.resize(n);
        for (int j = 0; j < 4; ++j) {
            for (int i = knots[j]; i < knots[j + 1]; ++i) {
                const double u = ( j + (double)(i - knots[j]) / (knots[j + 1] - knots[j]) ) / 4.;
                _table[i] = tuningSpline(u, low, mid, high);
            }
        }
#else
        _levels[0] = 0.;
        _levels[1] = m / 2;
        _levels[2] = m;
        _levels[3] = (1 + m) / 2;
        _levels[4] = 1.;
        _gains[0] = low;
        _gains[1] = mid;
        _gains[2] = high;
#endif
    }

    // The gain at the level v, clamped to [0, 1] (a NaN reads as 0).
    double operator()(double v) const
    {
        v = clamp01( std::isnan(v) ? 0. : v );
#ifdef SCREENKEYER_KL_COMPAT
        const int n = (int)_table.size();
        const double x = v * (n - 1);
        const int i = std::min( (int)std::floor(x), n - 2 );
        const double f = x - i;

        return _table[i] + f * (_table[i + 1] - _table[i]);
#else
        // the first piece that holds v and is not empty (at m = 0 or 1, two pieces are)
        int j = 0;
        while ( j < 3 && !(v <= _levels[j + 1] && _levels[j] < _levels[j + 1]) ) {
            ++j;
        }
        const double u = ( j + (v - _levels[j]) / (_levels[j + 1] - _levels[j]) ) / 4.;

        return tuningSpline(u, _gains[0], _gains[1], _gains[2]);
#endif
    }

private:
#ifdef SCREENKEYER_KL_COMPAT
    std::vector<double> _table;
#else
    double _levels[5]; // the levels 0, m/2, m, (1 + m)/2 and 1
    double _gains[3]; // the low, mid and high gains
#endif
};

// The precomputed constants of one key (the alpha key or the despill key).
class ScreenKey
{
public:
    // screen: the screen colour; bias: the alpha or despill bias; gain >= kMinScreenGain;
    // balance in [0, 1]; tuning: the tuning curve, null for none.
    ScreenKey(const double screen[3],
              const double bias[3],
              double gain,
              double balance,
              const TuningCurve* tuning)
        : _gain(gain)
        , _tuning(tuning)
    {
        // The values compared with the pixels use the screen colour at the precision of the images,
        // so that a pixel of the screen colour (picked from the image) keys exactly to 1, alpha 0, as
        // in the reference's renders; at a Screen Gain of 1, the gained colour is that colour. The
        // screen colour as entered classifies the key (grey after the bias, the primary channel).
        const double mean = (screen[0] + screen[1] + screen[2]) / 3.;
        double pixel[3];
        for (int c = 0; c < 3; ++c) {
            // (a colour beyond the float range stays as entered, so that the key stays finite)
            pixel[c] = (std::abs(screen[c]) <= (double)FLT_MAX) ? (double)(float)screen[c] : screen[c];
        }
        const double pixelMean = (pixel[0] + pixel[1] + pixel[2]) / 3.;
        for (int c = 0; c < 3; ++c) {
            _screenGained[c] = (gain == 1.) ? pixel[c] : pixelMean + (pixel[c] - pixelMean) / gain;
        }
        // the inverse of each bias channel, 0 for a zero channel, which leaves the channel out (a
        // positive scale of the bias changes nothing; a negative bias makes the smallest channel the
        // primary one; a zero-mean bias such as (1, -1, 0) follows the same rule)
        double biased[3];
        for (int c = 0; c < 3; ++c) {
            _inverseBias[c] = (bias[c] != 0.) ? 1. / bias[c] : 0.;
            biased[c] = ( mean + (screen[c] - mean) / gain ) * _inverseBias[c];
        }
        // a grey biased screen colour (equal channels exactly, black included) keys nothing
        _degenerate = (biased[0] == biased[1]) && (biased[1] == biased[2]);
        // the primary channel: the largest one of the biased screen colour (the first on a tie)
        _primary = 0;
        for (int c = 1; c < 3; ++c) {
            if (biased[c] > biased[_primary]) {
                _primary = c;
            }
        }
        int o0 = (_primary == 0) ? 1 : 0;
        int o1 = (_primary == 2) ? 1 : 2;
        // lo: the other channel with the smaller screen value (the first on a tie)
        int lo = o0, hi = o1;
        if (biased[o0] > biased[o1]) {
            std::swap(lo, hi);
        }
        _weight[_primary] = 1.;
        _weight[lo] = -(1. - balance);
        _weight[hi] = -balance;
        _screenSaturation = 0.;
        for (int c = 0; c < 3; ++c) {
            _weight[c] *= _inverseBias[c];
            _screenSaturation += _weight[c] * _screenGained[c];
        }
    }

    // The key amount of the colour x: 0 keeps the pixel, 1 removes the screen colour.
    double key(const double x[3]) const
    {
        if (_degenerate) {
            // a grey (or black) biased screen colour has no saturation: nothing is keyed
            return 0.;
        }
#ifdef SCREENKEYER_KL_COMPAT
        // The reference host's renders: a screen colour that is not grey but has no saturation at
        // its balance, such as (0.1, 0.7, 0.7) at balance 1, keys the pixels of negative saturation
        // completely (transparent black) and passes the others, as if the ratio were divided by -0
        // (at other gains, the sign of a rounding residue decides).
        // Doubted: its user guide calls a pixel whose primary is not the screen's a foreground pixel,
        // completely opaque, and the reference itself keys nothing for a grey screen; a screen
        // without saturation has nothing to compare, and of the pixels (0.2, 0.1, 0.5) and
        // (0.2, 0.5, 0.1), one becomes transparent black, which one depending on the tie.
        // Changed: such a screen keys nothing, as a grey one does.
        const bool zeroSaturation = (_screenSaturation == 0.);
        if ( !(_screenSaturation > 0.) && !zeroSaturation ) {
            return 0.; // NaN
        }
#else
        if ( !(_screenSaturation > 0.) ) {
            // no saturation at the balance (a screen colour that is not grey, such as (0.1, 0.7, 0.7)
            // at balance 1): nothing to compare, so nothing is keyed, as for a grey screen; NaN too
            return 0.;
        }
#endif
        double saturation = _weight[0] * x[0] + _weight[1] * x[1] + _weight[2] * x[2];
        if (_tuning) {
            saturation += ( (*_tuning)(x[_primary]) - 1. ) * _inverseBias[_primary] * x[_primary];
        }
#ifdef SCREENKEYER_KL_COMPAT
        if (zeroSaturation) {
            return (saturation < 0.) ? std::numeric_limits<double>::infinity() : 0.;
        }
#endif
        const double k = _gain * saturation / _screenSaturation;

        return (k < 0.) ? 0. : k; // NaN stays NaN
    }

    // The despilled colour: x minus k times the gained screen colour, at least 0; x where k is not
    // positive.
    void despill(const double x[3],
                 double k,
                 double d[3]) const
    {
        for (int c = 0; c < 3; ++c) {
            if ( !(k > 0.) ) {
                d[c] = x[c];
                continue;
            }
            const double s = _screenGained[c];
            double v = x[c] - ( (s == 0.) ? 0. : k * s );
            if ( std::isnan(v) && !std::isnan(x[c]) ) {
                // infinite key on an infinite channel: all of it is screen
                v = 0.;
            }
            d[c] = (v < 0.) ? 0. : v;
        }
    }

    const double* screenGained() const { return _screenGained; }

private:
    double _gain;
    const TuningCurve* _tuning;
    double _screenGained[3];
    double _inverseBias[3];
    double _weight[3]; // the balance weights times the inverse bias
    double _screenSaturation;
    bool _degenerate; // the biased screen colour is grey
    int _primary;
};

//////////////////////////////////////////////////////////////////////////////
// Spatial operators (ScreenKeyer.md, "Screen matte processing").

// The size in pixels at which a spatial operator of size r reaches no further.
inline int
growReach(double r)
{
    return (r == 0.) ? 0 : (int)std::min(std::ceil(std::abs(r) + 1.), 1e7);
}

// The reach of the blur of size size: three passes of a box of radius size / 3 (at most the image
// size, see blurPlane(), so this bound is only for the integer conversion).
inline int
blurReach(double size)
{
    return (size > 0.) ? 3 * ( (int)std::floor( std::min(size / 3., 1e7) ) + 1 ) : 0;
}

// The sliding extremum (the maximum if max, else the minimum) of the values v[j - j0], j in
// [j0, j1), over the window [i - r, i + r] of each i in [i0, i1), with a monotonic queue of indices
// (q is scratch space): emit(i, value) for each i whose window meets [j0, j1). The window is cut to
// [j0, j1), so the extremum is over the values that exist.
template <bool max, typename T, typename Emit>
void
slidingExtremum(const T* v,
                int j0,
                int j1,
                int i0,
                int i1,
                int r,
                std::vector<int>& q,
                const Emit& emit)
{
    if (j1 <= j0) {
        return;
    }
    q.resize( (size_t)(j1 - j0) );
    size_t head = 0, tail = 0; // the queue is q[head, tail)
    int next = j0;
    for (int i = i0; i < i1; ++i) {
        for (; (next < j1) && (next <= i + r); ++next) {
            const T x = v[next - j0];
            while ( (tail > head) && ( max ? (v[q[tail - 1] - j0] <= x) : (v[q[tail - 1] - j0] >= x) ) ) {
                --tail;
            }
            q[tail++] = next;
        }
        while ( (tail > head) && (q[head] < i - r) ) {
            ++head;
        }
        if (tail > head) {
            emit(i, v[q[head] - j0]);
        }
    }
}

// The minimum (into lo) and the maximum (into hi) of the n values v over [i - r, i + r] (within
// [0, n)) for each i; lo or hi may be null.
void
slidingMinMax(const float* v,
              int n,
              int r,
              std::vector<int>& q,
              float* lo,
              float* hi)
{
    if (lo) {
        slidingExtremum<false>(v, 0, n, 0, n, r, q, [lo](int i, float x) { lo[i] = x; });
    }
    if (hi) {
        slidingExtremum<true>(v, 0, n, 0, n, r, q, [hi](int i, float x) { hi[i] = x; });
    }
}

// The minimum and maximum of the one-channel buffer a over the square of half-size r around each
// pixel of rect, within rect (one sliding window per row, then per column).
void
windowMinMax(const Buffer& a,
             const OfxRectI& rect,
             int r,
             const AbortFn& aborted,
             Buffer& lo,
             Buffer& hi)
{
    Buffer rowLo(rect, 1), rowHi(rect, 1);
    lo = Buffer(rect, 1);
    hi = Buffer(rect, 1);
    const int w = rect.x2 - rect.x1, h = rect.y2 - rect.y1;
    forEachRow(rect.y1, rect.y2, [&](int y) {
        if ( aborted() ) {
            return;
        }
        std::vector<int> q;
        slidingMinMax(a.at(rect.x1, y), w, r, q, rowLo.at(rect.x1, y), rowHi.at(rect.x1, y));
    });
    // the columns, in blocks of kBlock columns (forEachRow splits the blocks between the threads),
    // each copied to a row: the copies read and write whole cache lines
    const int kBlock = 16;
    forEachRow(0, (w + kBlock - 1) / kBlock, [&](int block) {
        if ( aborted() ) {
            return;
        }
        const int x1 = rect.x1 + block * kBlock, nb = std::min(kBlock, rect.x2 - x1);
        std::vector<int> q;
        std::vector<float> cols( (size_t)nb * h ), res( (size_t)h );
        for (int pass = 0; pass < 2; ++pass) {
            const Buffer& in = pass ? rowHi : rowLo;
            Buffer& out = pass ? hi : lo;
            for (int i = 0; i < h; ++i) {
                const float* row = in.at(x1, rect.y1 + i);
                for (int j = 0; j < nb; ++j) {
                    cols[(size_t)j * h + i] = row[j];
                }
            }
            for (int j = 0; j < nb; ++j) {
                float* col = &cols[(size_t)j * h];
                slidingMinMax(col, h, r, q, pass ? 0 : res.data(), pass ? res.data() : 0);
                std::copy(res.begin(), res.end(), col);
            }
            for (int i = 0; i < h; ++i) {
                float* row = out.at(x1, rect.y1 + i);
                for (int j = 0; j < nb; ++j) {
                    row[j] = cols[(size_t)j * h + i];
                }
            }
        }
    });
}

// The kernel of grow() for the radius |r| over the offsets [dx1, dx2] x [dy1, dy2]: its offsets in
// visiting order (the core rectangle first, from sqrt(2) up, then the others in raster order), with
// their weights and the neighbours that can skip them; ringBegin, the number of offsets in the core;
// and run[dy - dy1], the half-length of the core along the kernel row dy (-1 where it has none).
struct GrowKernel
{
    struct Offset { int dx, dy; double w; int left, below; }; // left, below: indices in offsets, or -1

    std::vector<Offset> offsets;
    size_t ringBegin = 0;
    std::vector<int> run;
};

GrowKernel
growKernel(double radius,
           int dx1,
           int dx2,
           int dy1,
           int dy2)
{
    // the core rectangle, from sqrt(2) up (where the offset (1, 1) is within the radius): |dy| <= hy
    // and |dx| <= hx, the widest rectangle of offsets whose corner is within the radius (all of
    // weight 1)
    const int hyCore = (int)std::floor(radius / std::sqrt(2.) );
    const bool hasCore = hyCore >= 1;
    const int hy = hasCore ? hyCore : -1;
    const int hx = hasCore ? (int)std::floor( std::sqrt(radius * radius - (double)hy * hy) ) : -1;
    auto inCore = [&](int dx, int dy) {
        return hasCore && (std::abs(dy) <= hy) && (std::abs(dx) <= hx);
    };
    auto weightAt = [&](int dx, int dy) {
        return ( (dx == 0) && (dy == 0) ) ? 1. : std::min( std::max(radius + 1. - std::sqrt( (double)dx * dx + (double)dy * dy ), 0.), 1. );
    };
    using Offset = GrowKernel::Offset;
    std::vector<Offset> offsets;
    const int width = dx2 - dx1 + 1;
    std::vector<int> index( (size_t)width * (dy2 - dy1 + 1), -1 ); // offset (dx, dy) -> its index
    for (int pass = 0; pass < 2; ++pass) {
        for (int dy = dy1; dy <= dy2; ++dy) {
            for (int dx = dx1; dx <= dx2; ++dx) {
                const double w = weightAt(dx, dy);
                if (w <= 0.) {
                    continue;
                }
                const bool first = inCore(dx, dy);
                if ( first == (pass == 0) ) {
                    index[(size_t)(dy - dy1) * width + (dx - dx1)] = (int)offsets.size();
                    offsets.push_back( { dx, dy, w, -1, -1 } );
                }
            }
        }
    }
    // the kernel neighbours that can skip an offset (outside the window, they are never inside image)
    for (Offset& o : offsets) {
        if (o.dx - 1 >= dx1) {
            const int k = index[(size_t)(o.dy - dy1) * width + (o.dx - 1 - dx1)];
            if ( (k >= 0) && (offsets[k].w > o.w) ) {
                o.left = k;
            }
        }
        if (o.dy - 1 >= dy1) {
            const int k = index[(size_t)(o.dy - 1 - dy1) * width + (o.dx - dx1)];
            if ( (k >= 0) && (offsets[k].w > o.w) ) {
                o.below = k;
            }
        }
    }
    // The offsets of pass 0 (weight 1, in the core rectangle) are never skipped (no neighbour has a
    // larger weight), and the matte is at least 0, so their part of the chain is the plain maximum
    // of the matte over them (up to the rounding of the last lerp). Along each kernel row dy they are
    // the run |dx| <= run[dy] (the weight falls with |dx|): a sliding maximum along the image row
    // y + dy per kernel row gives it, and the chain runs on the pass-1 offsets only. The runs come
    // from the pass-0 offsets of the window, so the setup costs no more than the window; a run cut
    // by the window gives the same maxima, since the offsets outside it never reach image.
    size_t ringBegin = 0;
    while ( (ringBegin < offsets.size()) && inCore(offsets[ringBegin].dx, offsets[ringBegin].dy) ) {
        ++ringBegin;
    }
    std::vector<int> run( (size_t)(dy2 - dy1 + 1), -1 ); // indexed by dy - dy1; -1: no pass-0 offset
    for (size_t i = 0; i < ringBegin; ++i) {
        int& k = run[(size_t)(offsets[i].dy - dy1)];
        k = std::max( k, std::abs(offsets[i].dx) );
    }

    return { std::move(offsets), ringBegin, std::move(run) };
}

// Sub-pixel dilation (r > 0) or erosion (r < 0) of the one-channel matte a, whose pixels outside
// image are ignored (ScreenKeyer.md, section 3.1). A kernel offset j has the weight
// w_j = clamp(|r| + 1 - |j|, 0, 1) (|j| Euclidean), the centre 1. The value of a pixel is a chain of
// lerps from 0 over the offsets, each reading the unprocessed matte: v = max(v, v + w_j (a_j - v)).
// The offsets come in raster order (dy, then dx, ascending), except that from |r| = sqrt(2) up the
// offsets of a core rectangle come first: |dy| <= hy = floor(|r| / sqrt(2)) and
// |dx| <= hx = floor(sqrt(r^2 - hy^2)), the widest rectangle of offsets whose corner is within |r|
// (all of weight 1; 1 by 1 half-sizes from sqrt(2) to 2, 1 by 2 at 2.5, 2 by 2 at 3 and 3.5). Neighbours outside
// the image are skipped, and so is an offset whose left (dx - 1) or lower (dy - 1) kernel neighbour
// has a larger weight and a value at least a_j: that neighbour already counted the same edge. An
// erosion is 1 - grow(1 - a). This follows the reference host's renders
// (ScreenKeyer-compat.md, section 3, for the sizes that differ).
// The skip is part of the sub-pixel design: the chain alone counts a straight edge several times,
// through the neighbours (-1, -1), (-1, 0) and (-1, 1), and overshoots the sub-pixel coverage; the
// skip removes part of that. Just past a straight edge, a size of 0.75 gives 0.834 against the ideal
// 0.75, where the full chain gives 0.890. The price is that the operator is not monotone on grey
// mattes: with a Screen Dilate of 1.7, a pixel whose neighbours at (2, 0) and (2, 1) are 0.99 and
// 1 gets 0.835, and raising the first to 1 lowers it to 0.700.
//
// Shortcuts give the chain's value up to the rounding of its last lerp: where the matte is uniform
// over the kernel's square, the centre (weight 1, never skipped) sets v to that value and no later
// lerp moves it; where the size reaches every pixel of the image from every pixel of rect, every
// weight is 1 and nothing is skipped, so the chain is the image's maximum; the offsets of weight 1
// in the core rectangle (pass 0) are a plain maximum, one sliding maximum per kernel row; and the
// chain stops once v reaches the largest value of the kernel's square, which no lerp can pass.
void
grow(const Buffer& a,
     double r,
     const OfxRectI& image,
     const AbortFn& aborted,
     Buffer& out)
{
    const OfxRectI& rect = a.rect;
    const OfxRectI valid = rectIntersect(rect, image);
    if ( (r == 0.) || Coords::rectIsEmpty(valid) ) {
        out = a;

        return;
    }
    const bool erode = r < 0.;
    const double radius = std::abs(r);
    // the (eroded) matte at a pixel inside image; inside the image but outside the buffer, the
    // nearest buffer pixel (far from the rendered pixels)
    auto value = [&](int nx, int ny) {
        const int cx = std::min(std::max(nx, valid.x1), valid.x2 - 1);
        const int cy = std::min(std::max(ny, valid.y1), valid.y2 - 1);
        const double n = *a.at(cx, cy);

        return erode ? 1. - n : n;
    };
    const bool rectInImage = (rect.x1 >= image.x1) && (rect.x2 <= image.x2) && (rect.y1 >= image.y1) && (rect.y2 <= image.y2);
    if ( rectInImage &&
         ( radius >= std::sqrt( (double)(image.x2 - image.x1 - 1) * (image.x2 - image.x1 - 1) +
                                (double)(image.y2 - image.y1 - 1) * (image.y2 - image.y1 - 1) ) ) ) {
        double v = 0.;
        for (int y = valid.y1; y < valid.y2; ++y) {
            for (int x = valid.x1; x < valid.x2; ++x) {
                v = std::max( v, value(x, y) );
            }
        }
        out = Buffer(rect, 1, (float)(erode ? 1. - v : v) );

        return;
    }
    // only the offsets that reach image from some pixel of rect: the others are always skipped
    const double reach = std::ceil(radius + 1.);
    const int dx1 = (int)std::max(-reach, (double)image.x1 - (rect.x2 - 1));
    const int dx2 = (int)std::min(reach, (double)image.x2 - 1 - rect.x1);
    const int dy1 = (int)std::max(-reach, (double)image.y1 - (rect.y2 - 1));
    const int dy2 = (int)std::min(reach, (double)image.y2 - 1 - rect.y1);
    if ( (dx1 > dx2) || (dy1 > dy2) ) {
        out = a;

        return;
    }
    if ( (double)(dx2 - dx1 + 1) * (dy2 - dy1 + 1) > kMaxGrowWindow ) {
        throw RenderError(kGrowTooLarge);
    }
    const GrowKernel kernel = growKernel(radius, dx1, dx2, dy1, dy2);
    const std::vector<GrowKernel::Offset>& offsets = kernel.offsets;
    const size_t ringBegin = kernel.ringBegin;
    const std::vector<int>& run = kernel.run;
    // where the matte is uniform over the kernel's square (within valid), the result is that value;
    // elsewhere, no value in that square is above hi, so the chain stops once it reaches it
    Buffer lo, hi;
    windowMinMax(a, valid, (int)reach, aborted, lo, hi);
    auto inside = [&](int nx, int ny) {
        return (nx >= image.x1) && (nx < image.x2) && (ny >= image.y1) && (ny < image.y2);
    };
    // the values that the chain reads, value() over the pixels of image that the window reaches
    // from rect, computed once: the plane m over pr (row length pw), and each offset's position in it
    const OfxRectI pr = rectIntersect( { rect.x1 + dx1, rect.y1 + dy1, rect.x2 + dx2, rect.y2 + dy2 }, image );
    const ptrdiff_t pw = pr.x2 - pr.x1;
    std::vector<double> m( (size_t)pw * (pr.y2 - pr.y1) );
    forEachRow(pr.y1, pr.y2, [&](int y) {
        double* row = &m[(size_t)(y - pr.y1) * pw];
        for (int x = pr.x1; x < pr.x2; ++x) {
            row[x - pr.x1] = value(x, y);
        }
    });
    struct Step { int dx, dy; ptrdiff_t at; double w; int nk; int sdx[2], sdy[2]; ptrdiff_t sat[2]; }; // nk skip neighbours
    std::vector<Step> steps;
    for (size_t i = ringBegin; i < offsets.size(); ++i) {
        const GrowKernel::Offset& o = offsets[i];
        Step st = { o.dx, o.dy, o.dy * pw + o.dx, o.w, 0, { 0, 0 }, { 0, 0 }, { 0, 0 } };
        for (int k : { o.left, o.below }) {
            if (k >= 0) {
                st.sdx[st.nk] = offsets[k].dx;
                st.sdy[st.nk] = offsets[k].dy;
                st.sat[st.nk] = offsets[k].dy * pw + offsets[k].dx;
                ++st.nk;
            }
        }
        steps.push_back(st);
    }
    out = Buffer(rect, 1);
    forEachRow(rect.y1, rect.y2, [&](int y) {
        if ( aborted() ) {
            return;
        }
        // the maximum over the pass-0 offsets, for each pixel of the row (0 where none is in image)
        const int w = rect.x2 - rect.x1;
        std::vector<double> first(w, 0.);
        std::vector<int> queue;
        for (int dy = dy1; (ringBegin > 0) && (dy <= dy2); ++dy) {
            const int ny = y + dy;
            const int k = run[(size_t)(dy - dy1)];
            if ( (ny < image.y1) || (ny >= image.y2) || (k < 0) ) {
                continue;
            }
            const int n1 = std::max(image.x1, rect.x1 - k), n2 = std::min(image.x2, rect.x2 + k); // [n1, n2)
            if (n1 >= n2) {
                continue;
            }
            const double* rowValues = &m[(size_t)(ny - pr.y1) * pw + (n1 - pr.x1)];
            slidingExtremum<true>(rowValues, n1, n2, rect.x1, rect.x2, k, queue, [&](int x, double v) {
                double& f = first[x - rect.x1];
                f = std::max(f, v);
            });
        }
        // the pixels whose whole window is inside image need no inside() test
        const bool rowInside = (y + dy1 >= image.y1) && (y + dy2 < image.y2);
        for (int x = rect.x1; x < rect.x2; ++x) {
            // the index of (x, y) in m: (x, y) is in pr, since rect is inside image and the window
            // contains (0, 0); the offsets from it are read only at positions inside image
            const ptrdiff_t c = (ptrdiff_t)(y - pr.y1) * pw + (x - pr.x1);
            const bool inValid = valid.x1 <= x && x < valid.x2 && valid.y1 <= y && y < valid.y2;
            if ( inValid && (*lo.at(x, y) == *hi.at(x, y)) ) {
                *out.at(x, y) = (float)(erode ? 1. - m[c] : m[c]);
                continue;
            }
            // the largest value in the kernel's square (of the eroded matte when eroding)
            const double top = inValid ? (erode ? 1. - *lo.at(x, y) : (double)*hi.at(x, y)) : 1.;
            const bool all = rowInside && (x + dx1 >= image.x1) && (x + dx2 < image.x2);
            double v = first[x - rect.x1];
            for (size_t i = 0; i < steps.size() && v < top; ++i) {
                const Step& o = steps[i];
                if ( !all && !inside(x + o.dx, y + o.dy) ) {
                    continue;
                }
                const double an = m[c + o.at];
                bool skip = false;
                for (int j = 0; j < o.nk; ++j) {
                    if ( ( all || inside(x + o.sdx[j], y + o.sdy[j]) ) && (m[c + o.sat[j]] >= an) ) {
                        skip = true;
                    }
                }
                if (!skip) {
                    v = std::max(v, v + o.w * (an - v));
                }
            }
            *out.at(x, y) = (float)(erode ? 1. - v : v);
        }
    });
}

// One pass of the box of radius n + f (weight 1 on |i| <= n, f on |i| = n + 1, normalised) on the
// values of s, beyond whose ends the end values repeat; the result goes to t (pad is scratch
// space). A running sum when the values are finite and at most 2^20 in magnitude, else the direct
// sum (an infinite or huge value would leave a residue in a running sum), where opposite
// infinities in one window give 0 rather than NaN. The sum is re-seeded
// every max(1024, 2n + 1) values (O(1) work per value), so that its drift stays about that many
// roundings of the window's largest value: a relative error of about max(1024, 2n + 1) * 2^-53 of
// that value, about 1e-7 absolute for values up to 2^20 while 2n + 1 <= 1024, growing in
// proportion to 2n + 1 beyond.
void
boxPass(const std::vector<float>& s,
        int n,
        double f,
        std::vector<float>& pad,
        std::vector<float>& t)
{
    const int len = (int)s.size();
    const double norm = 1. / (2 * n + 1 + 2 * f);
    // s with its end values repeated n + 1 times beyond each end, in pad: s[i] is pad[i + n + 1]
    pad.resize( (size_t)len + 2 * (n + 1) );
    std::fill(pad.begin(), pad.begin() + (n + 1), s.front());
    std::copy( s.begin(), s.end(), pad.begin() + (n + 1) );
    std::fill(pad.begin() + (n + 1) + len, pad.end(), s.back());
    const float* const at = pad.data() + (n + 1); // at[i] for i in [-n - 1, len + n]
    bool moderate = true;
    for (float v : s) {
        if ( !(std::abs(v) <= 1048576.f) ) {
            moderate = false;
            break;
        }
    }
    t.resize(len);
    const int reseed = std::max(1024, 2 * n + 1);
    double inner = 0.;
    for (int p = 0; p < len; ++p) {
        if ( !moderate || (p % reseed == 0) ) {
            inner = 0.;
            for (int i = -n; i <= n; ++i) {
                inner += (double)at[p + i];
            }
        } else {
            inner += (double)at[p + n] - (double)at[p - n - 1];
        }
        const double ends = (f > 0.) ? f * ( (double)at[p - n - 1] + (double)at[p + n + 1] ) : 0.;
        t[p] = (float)( (inner + ends) * norm );
        if ( !moderate && std::isnan(t[p]) ) {
            t[p] = 0.f; // opposite infinities in the window: 0, as a NaN input, so that it does not spread
        }
    }
}

// Blurs each channel of in with three passes of a box of radius rho = size/3 per axis (the box of
// real radius rho has the weight 1 on |i| <= floor(rho) and rho - floor(rho) on the next pixel,
// normalised). NaN counts as 0. As in the reference's renders (except past the image size, below):
// - without edgeRepeat (the pre-blur), the pixels outside image are 0;
// - with edgeRepeat (the softness), the input's edge pixels are repeated outside image while rho is
//   at most the image size less one along that axis (measured up to rho = 31 on 32 pixels); past
//   it, rho is that size less one and each pass repeats the edge pixels of its own input, where the
//   reference's renders keep changing up to rho = 100 or so (ScreenKeyer-compat.md, section 3).
//   This is a bound: past the image size, a box with repeated edges only adds weight to the edge
//   pixels, and its limit would be the mean of the two edges rather than of the image; the bound
//   keeps the widest useful blur, and real settings never reach it (above a softness of 5757 on a
//   1920-pixel axis, 93 on a 32-pixel one; proxies scale the size and the image together).
// The passes along y run first, then those along x (the box passes along the two axes commute).
// A blur that would need a margin of more than kMaxBlurMargin pixels fails with a message.
void
blurPlane(const Buffer& in,
          double size,
          const OfxRectI& image,
          bool edgeRepeat,
          const AbortFn& aborted,
          Buffer& out)
{
    const OfxRectI& rect = in.rect;
    const OfxRectI valid = rectIntersect(rect, image);
    if ( !(size > 0.) || Coords::rectIsEmpty(valid) ) {
        out = in;

        return;
    }
    // one axis: its radius, and whether it is capped (each pass repeats its own edges, on valid)
    struct Axis { int n; double f; bool capped; int margin; };
    auto axis = [&](int dim) {
        Axis ax;
        double rho = size / 3.;
        ax.capped = edgeRepeat && ( rho > (double)(dim - 1) );
        if (ax.capped) {
            rho = (double)(dim - 1);
        }
        if ( !( rho <= (double)kMaxBlurMargin ) ) {
            throw RenderError("ScreenKeyer: a Screen PreBlur or Screen Softness this large on this image needs too much memory; use a smaller size.");
        }
        ax.n = (int)std::floor(rho);
        ax.f = rho - ax.n;
        ax.margin = ax.capped ? 0 : 3 * (ax.n + 1);
        if (ax.margin > kMaxBlurMargin) {
            throw RenderError("ScreenKeyer: a Screen PreBlur or Screen Softness this large on this image needs too much memory; use a smaller size.");
        }

        return ax;
    };
    const Axis ax = axis(image.x2 - image.x1), ay = axis(image.y2 - image.y1);
    const int nc = in.n;
    // the three passes along one axis: src(i) is the input at coordinate i of [v1, v2), the valid
    // range, and dst(i, value) takes the output at each coordinate i of [o1, o2)
    auto blur1D = [&](const Axis& A, int v1, int v2, int o1, int o2, bool zeroOutside, int i1, int i2,
                      const auto& src, const auto& dst) {
        std::vector<float> a, b, pad;
        const int lo = A.capped ? v1 : o1 - A.margin, hi = A.capped ? v2 : o2 + A.margin;
        a.resize( (size_t)(hi - lo) );
        for (int i = lo; i < hi; ++i) {
            a[i - lo] = ( zeroOutside && ( (i < i1) || (i >= i2) ) ) ? 0.f : src( std::min(std::max(i, v1), v2 - 1) );
        }
        for (int pass = 0; pass < 3; ++pass) {
            boxPass(a, A.n, A.f, pad, b);
            std::swap(a, b);
        }
        for (int i = o1; i < o2; ++i) {
            dst( i, a[std::min(std::max(i, lo), hi - 1) - lo] );
        }
    };
    auto input = [&](int x, int y, int c) -> float {
        const float v = in.at(x, y)[c];

        return std::isnan(v) ? 0.f : v;
    };
    // the passes along y, on the columns of valid, kept on the rows of rect
    OfxRectI colRect = { valid.x1, rect.y1, valid.x2, rect.y2 };
    Buffer cols(colRect, nc);
    forEachRow(valid.x1, valid.x2, [&](int x) {
        if ( aborted() ) {
            return;
        }
        for (int c = 0; c < nc; ++c) {
            blur1D(ay, valid.y1, valid.y2, rect.y1, rect.y2, !edgeRepeat, image.y1, image.y2,
                   [&](int y) { return input(x, y, c); },
                   [&](int y, float v) { cols.at(x, y)[c] = v; });
        }
    });
    if ( aborted() ) {
        out = in;

        return;
    }
    // then along x, on the rows of rect
    out = Buffer(rect, nc);
    forEachRow(rect.y1, rect.y2, [&](int y) {
        if ( aborted() ) {
            return;
        }
        for (int c = 0; c < nc; ++c) {
            blur1D(ax, valid.x1, valid.x2, rect.x1, rect.x2, !edgeRepeat, image.x1, image.x2,
                   [&](int x) { return cols.at(x, y)[c]; },
                   [&](int x, float v) { out.at(x, y)[c] = v; });
        }
    });
}

// Clip Black and Clip White: the linear map that takes lo to 0 and hi to 1, clamped (0 where lo
// equals hi; lo above hi inverts the matte).
inline double
clipMatte(double a,
          double lo,
          double hi)
{
    if (hi == lo) {
        return 0.;
    }

    return clamp01( (a - lo) / (hi - lo) );
}

struct MatteParams
{
    double clipMin, clipMax;
    double rollback, despotBlack, despotWhite, dilate, softness; // in pixels
    bool rollbackSet; // a Clip Rollback above 0, with or without a clip
#ifdef SCREENKEYER_KL_COMPAT
    bool repeatEdges = false; // the grows read the pixels outside the image as its nearest pixel
#endif

    // Whether any spatial processing is set; a Clip Rollback without a clip counts, although it
    // changes nothing (it switches the crop fill and the pre-blur to their processed forms, as in the
    // reference).
    bool spatial() const
    {
        return rollbackSet || despotBlack > 0. || despotWhite > 0. || dilate != 0. || softness > 0.;
    }

    bool clipped() const
    {
        return clipMin != 0. || clipMax != 1.;
    }

    // The rollback runs only on a clipped matte.
    bool rollbackActive() const
    {
        return rollback > 0. && clipped();
    }

    // How far the processing reaches, in pixels.
    int reach() const
    {
        // the rollback's cap is a dilation of an erosion: two grows
        return ( rollbackActive() ? 2 * growReach(rollback) : 0 ) + 2 * growReach(despotBlack) + 2 * growReach(despotWhite) +
               growReach(dilate) + blurReach(softness);
    }
};

#ifdef SCREENKEYER_KL_COMPAT
// grow() of the matte a over image, with the pixels outside image read as the nearest pixel of
// image (its edges repeated) instead of skipped: a grow on a buffer padded by the kernel's reach.
// Precondition: a covers exactly image (a.rect == image), as the buffers of processMatte do when
// cropProcessMatte calls it on the kept rectangle.
void
growRepeatEdges(const Buffer& a,
                double r,
                const OfxRectI& image,
                const AbortFn& aborted,
                Buffer& out)
{
    assert(a.rect.x1 == image.x1 && a.rect.y1 == image.y1 && a.rect.x2 == image.x2 && a.rect.y2 == image.y2);
    const double w = image.x2 - image.x1 - 1, h = image.y2 - image.y1 - 1;
    const int e = growReach(r);
    // from the diagonal up (and on an empty image) grow() gives the image's extremum, which the
    // repeated edges leave alone; this also bounds the padding below
    if ( (r == 0.) || Coords::rectIsEmpty(image) || ( std::abs(r) >= std::sqrt(w * w + h * h) ) ) {
        grow(a, r, image, aborted, out);

        return;
    }
    // the window that grow() would refuse on the padded buffer, refused before that buffer is
    // allocated (an unpadded grow would skip the edges on a narrow image instead of refusing it)
    if ( (2. * e + 1.) * (2. * e + 1.) > kMaxGrowWindow ) {
        throw RenderError(kGrowTooLarge);
    }
    const OfxRectI padded = { image.x1 - e, image.y1 - e, image.x2 + e, image.y2 + e };
    Buffer in(padded, 1);
    forEachRow(padded.y1, padded.y2, [&](int y) {
        const int cy = std::min(std::max(y, image.y1), image.y2 - 1);
        for (int x = padded.x1; x < padded.x2; ++x) {
            *in.at(x, y) = *a.at(std::min(std::max(x, image.x1), image.x2 - 1), cy);
        }
    });
    Buffer grown;
    grow(in, r, padded, aborted, grown);
    out = Buffer(image, 1);
    forEachRow(image.y1, image.y2, [&](int y) {
        std::copy( grown.at(image.x1, y), grown.at(image.x1, y) + (image.x2 - image.x1), out.at(image.x1, y) );
    });
}

#endif

// The screen matte processing of the matte (one channel): the clip and its rollback, despot black,
// despot white, dilate and softness, in that order.
void
processMatte(const Buffer& matte,
             const MatteParams& p,
             const OfxRectI& image,
             const AbortFn& aborted,
             Buffer& out)
{
    const double lo = p.clipMin, hi = p.clipMax;

    // Under spatial processing a NaN matte counts as 1 (an opaque pixel, as in the reference host's
    // renders), so that it does not spread; the replace of render() starts from the same value.
    // The clip alone keeps NaN.
    const bool spatial = p.spatial();
#ifdef SCREENKEYER_KL_COMPAT
    // The reference host's renders: under spatial processing, the matte is truncated to a
    // multiple of 1/65535 before the processing, and the processed matte is converted to 16 bits
    // again after it (rounded when the softness is its last stage, truncated otherwise); the clip
    // alone stays in floating point. The replace of render() starts from the matte before the
    // truncation.
    // Doubted: the truncation lowers every processed matte by up to 1.5e-5, a quantisation that the
    // float images of the host don't have, and that a parameter can scale (an Inside Replace Colour
    // of -10 or 11 makes it 1.6e-4).
    // Changed: the matte stays in floating point.
    Buffer a16;
    if (spatial) {
        a16 = Buffer(matte.rect, 1);
        forEachPixel(matte.rect, [&](size_t i) {
            const float v = matte.data[i];
            a16.data[i] = std::isnan(v) ? 1.f : (float)quantize16(v, 65535., false);
        });
    }
    const Buffer& a = spatial ? a16 : matte;
#else
    const Buffer& a = matte;
#endif
    Buffer clipped(a.rect, 1);
    forEachPixel(a.rect, [&](size_t i) {
        const double v = (spatial && std::isnan(a.data[i])) ? 1. : a.data[i];
        clipped.data[i] = (float)clipMatte(v, lo, hi);
    });
    if (!spatial) {
        out = std::move(clipped);

        return;
    }
    // the grows of the stages below
    auto growStage = [&](const Buffer& in, double r, Buffer& grown) {
#ifdef SCREENKEYER_KL_COMPAT
        if (p.repeatEdges) {
            growRepeatEdges(in, r, image, aborted, grown);

            return;
        }
#endif
        grow(in, r, image, aborted, grown);
    };
    Buffer cur = clipped;
    Buffer t1, t2;
    if ( p.rollbackActive() ) {
        // The larger of the clipped matte eroded by the rollback and the unclipped matte, capped by
        // a dilation by the rollback of the larger of the black-clipped matte and the eroded clipped
        // matte clipped at Clip Black again: the eroded clipped matte keeps the clip's core, and
        // around it the unclipped matte comes back up to that cap. This follows the reference host's
        // renders at the sizes 0.5 to 5, integer or not, on grey steps, random grey
        // levels and 2D grey mattes, with one clip level, both, equal and inverted ones, wherever
        // the grow matches the reference's (ScreenKeyer.md, section 3.2).
        // The black clip (beta of section 3.2) of the eroded clipped matte; at lo >= 1 it leaves
        // that matte alone, while the unclipped matte's black clip below is the step v >= 1.
        auto blackClip = [&](double v) {
            return (lo < 1.) ? clamp01( (v - lo) / (1. - lo) ) : v;
        };
        growStage(clipped, -p.rollback, t1);
        Buffer capIn(a.rect, 1);
        forEachPixel(a.rect, [&](size_t i) {
            const double v = std::isnan(a.data[i]) ? 1. : a.data[i];
            const double b = (lo < 1.) ? clamp01( (v - lo) / (1. - lo) ) : (v >= 1. ? 1. : 0.);
            capIn.data[i] = (float)std::max( b, blackClip(t1.data[i]) );
        });
        growStage(capIn, p.rollback, t2);
        forEachPixel(a.rect, [&](size_t i) {
            const double v = std::isnan(a.data[i]) ? 1. : a.data[i];
            cur.data[i] = (float)std::min( (double)t2.data[i], std::max( (double)t1.data[i], v ) );
        });
    }
    // a despot grows by r then by -r: Despot Black dilates first, Despot White erodes first
    for (const double r : { p.despotBlack, -p.despotWhite }) {
        if (r != 0.) {
            growStage(cur, r, t1);
            growStage(t1, -r, cur);
        }
    }
    if (p.dilate != 0.) {
        growStage(cur, p.dilate, t1);
        std::swap(cur, t1);
    }
    if (p.softness > 0.) {
        blurPlane(cur, p.softness, image, true, aborted, t1);
        std::swap(cur, t1);
    }
#ifdef SCREENKEYER_KL_COMPAT
    forEachPixel(cur.rect, [&](size_t i) {
        cur.data[i] = (float)quantize16(cur.data[i], 65535., p.softness > 0.);
    });
#endif
    out = std::move(cur);
}

// The screen matte processing with a crop: the matte a (over the whole image) is processed on the
// rectangle that the crop keeps, as an image of its own (its edges repeated by the operators), and
// the crop method maps the processed matte outside it. The pixels that the Colour method fills
// keep the Edge Colour's own key, unblurred (fill, the matte of the unblurred source) and only
// clipped: the value they have with every spatial size at 0, so that the fill does not depend on
// the spatial sizes.
void
cropProcessMatte(const Buffer& a,
                 const Buffer& fill,
                 const MatteParams& p,
                 const OfxRectI& image,
                 const CropParams& crop,
                 const AbortFn& aborted,
                 Buffer& out)
{
    const CropMap map(crop, image);
    const OfxRectI kept = map.kept();
    Buffer keptIn(kept, 1);
    forEachRow(kept.y1, kept.y2, [&](int y) {
        std::copy( a.at(kept.x1, y), a.at(kept.x1, y) + (kept.x2 - kept.x1), keptIn.at(kept.x1, y) );
    });
    Buffer processed;
#ifdef SCREENKEYER_KL_COMPAT
    // The reference host's renders: with a crop, whatever its methods, they match grows (of the
    // rollback, the despots and the dilate) that read the pixels outside the kept rectangle as the
    // nearest kept pixel, on its four sides, also those that lie on the image's edges or on an axis
    // that the crop leaves whole; without a crop, the edges of the image skip the pixels outside it.
    // Doubted: a pixel at the edge of a crop is then processed differently from the same pixel at
    // the edge of the image, and with a Colour method the repeated pixels are not those of the
    // cropped source.
    // Changed: the kept rectangle is processed as an image of its own, its edges as the image's.
    MatteParams pc = p;
    pc.repeatEdges = true;
    processMatte(keptIn, pc, kept, aborted, processed);
#else
    processMatte(keptIn, p, kept, aborted, processed);
#endif
#ifdef SCREENKEYER_KL_COMPAT
    // The reference host's renders: where the Colour method fills the source and a spatial stage
    // is on, the processed matte is the mean of the Edge Colour's red, green and blue, whatever its
    // key and its alpha (with no spatial stage, the filled pixels keep the Edge Colour's key).
    // Doubted: its user guide makes the Edge Colour a fill colour of the source, keyed like any
    // other source pixel, which is what it does without processing; with processing the matte
    // reads the colour as a mask, so it jumps with any spatial size: a fill with the Screen Colour
    // (0.2, 0.3, 0.9) keys to 0 at a Screen Softness of 0 and to 7/15 = 0.467 at 1e-4, and the Edge
    // Colour's alpha plays no part.
    // Changed: the fill keeps the key that the guide describes and that every spatial size of 0
    // gives, so that the result is continuous in the sizes.
    (void)fill;
    const float edgeMean = (float)( ( (double)crop.edge[0] + crop.edge[1] + crop.edge[2] ) / 3. );
    mapThroughCrop(map, processed, a.rect, [&](int, int) { return edgeMean; }, out);
#else
    mapThroughCrop(map, processed, a.rect, [&](int x, int y) { return clipMatte(*fill.at(x, y), p.clipMin, p.clipMax); }, out);
#endif
}

//////////////////////////////////////////////////////////////////////////////
// Replace colours (ScreenKeyer.md, "Replace colours").

// The colour c (despilled colour d of the source x, despill key kd) after the matte changed from a
// to a2: where it rises, colour is added by the method; where it falls, the colour is scaled by a2/a.
void
replaceColour(double c[3],
              const double x[3],
              const double d[3],
              double kd,
              double a,
              double a2,
              ReplaceEnum method,
              const double colour[3])
{
    if (method == eReplaceNone) {
        return;
    }
    const double delta = a2 - a;
    if (delta < 0.) {
        const double s = (a > 0.) ? a2 / a : 0.;
        for (int i = 0; i < 3; ++i) {
            c[i] *= s;
        }

        return;
    }
    if ( !(delta > 0.) ) {
        return;
    }
    switch (method) {
    case eReplaceSource:
        if (a < 1.) {
            for (int i = 0; i < 3; ++i) {
                c[i] += delta * (x[i] - d[i]) / (1. - a);
            }
        }
        break;
    case eReplaceHardColor:
        for (int i = 0; i < 3; ++i) {
            c[i] += delta * colour[i];
        }
        break;
    case eReplaceSoftColor: {
        // the replace colour normalised to a mean of 1 (grey for a black one), times the mean of the
        // removed spill: its magnitude where the despill key is at most 1 (so that a pixel darker
        // than the screen gets colour back too), the signed mean above
        const double mean = (colour[0] + colour[1] + colour[2]) / 3.;
        double spill = ( (x[0] - d[0]) + (x[1] - d[1]) + (x[2] - d[2]) ) / 3.;
        if (kd <= 1.) {
            spill = std::fabs(spill);
        }
        for (int i = 0; i < 3; ++i) {
            c[i] += delta * ( (mean != 0.) ? colour[i] / mean : 1. ) * spill;
        }
        break;
    }
    case eReplaceNone:
    default:
        break;
    }
}

inline double
maskComponent(const float* p,
              MaskComponentEnum comp)
{
    switch (comp) {
    case eMaskLuminance:
        return (p[0] + (double)p[1] + p[2]) / 3.;
    case eMaskInvertedLuminance:
        return 1. - (p[0] + (double)p[1] + p[2]) / 3.;
    case eMaskAlpha:
        return p[3];
    case eMaskInvertedAlpha:
        return 1. - p[3];
    case eMaskNone:
    default:
        return 0.;
    }
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ScreenKeyerPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    ScreenKeyerPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        _inMClip = fetchClip(kClipInsideMask);
        _outMClip = fetchClip(kClipOutsideMask);
        _bgClip = fetchClip(kClipBg);
        _view = fetchChoiceParam(kParamView);
        _unpremultiply = fetchBooleanParam(kParamUnpremultiply);
        _screenColor = fetchRGBParam(kParamScreenColor);
        _screenGain = fetchDoubleParam(kParamScreenGain);
        _screenBalance = fetchDoubleParam(kParamScreenBalance);
        _alphaBias = fetchRGBParam(kParamAlphaBias);
        _despillBias = fetchRGBParam(kParamDespillBias);
        _despillBiasIsAlphaBias = fetchBooleanParam(kParamDespillBiasIsAlphaBias);
        _balanceSet = fetchBooleanParam(kParamBalanceSet);
        _preBlur = fetchDoubleParam(kParamPreBlur);
        _clipMin = fetchDoubleParam(kParamScreenClipMin);
        _clipMax = fetchDoubleParam(kParamScreenClipMax);
        _clipRollback = fetchDoubleParam(kParamScreenClipRollback);
        _dilate = fetchDoubleParam(kParamScreenDilate);
        _softness = fetchDoubleParam(kParamScreenSoftness);
        _despotBlack = fetchDoubleParam(kParamScreenDespotBlack);
        _despotWhite = fetchDoubleParam(kParamScreenDespotWhite);
        _screenReplace = fetchChoiceParam(kParamScreenReplace);
        _screenReplaceColor = fetchRGBParam(kParamScreenReplaceColor);
        _midPoint = fetchDoubleParam(kParamMidPoint);
        _shadowGain = fetchDoubleParam(kParamShadowGain);
        _midtonesGain = fetchDoubleParam(kParamMidtonesGain);
        _highlightsGain = fetchDoubleParam(kParamHighlightsGain);
        _sourceAlpha = fetchChoiceParam(kParamSourceAlpha);
        _insideReplace = fetchChoiceParam(kParamInsideReplace);
        _insideReplaceColor = fetchRGBParam(kParamInsideReplaceColor);
        _cropXMethod = fetchChoiceParam(kParamCropXMethod);
        _cropYMethod = fetchChoiceParam(kParamCropYMethod);
        _cropEdgeColor = fetchRGBAParam(kParamCropEdgeColor);
        _cropLeft = fetchDoubleParam(kParamCropLeft);
        _cropRight = fetchDoubleParam(kParamCropRight);
        _cropBottom = fetchDoubleParam(kParamCropBottom);
        _cropTop = fetchDoubleParam(kParamCropTop);
        _insideComponent = fetchChoiceParam(kParamInsideComponent);
        _outsideComponent = fetchChoiceParam(kParamOutsideComponent);
        updateSizeDisplayRanges();
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

    // The sliders of the spatial sizes span 0 to 0.028 of the source format's width (the format of
    // the Natron extension, else the project's width in pixels). kOfxParamPropDisplayMin and Max
    // are read/write on a param instance; a host that refuses or ignores the change keeps the
    // described range, 0 to 50.
    void updateSizeDisplayRanges();

    // The factor from a spatial size to pixels: the render scale (x), the same along both axes.
    double sizeScale(double renderScale) const;
    // The spatial sizes at time, in pixels: each value times scale (sizeScale()).
    MatteParams matteParams(double time, double scale) const;
    CropParams cropParams(double time) const;
    // How far the matte of a pixel reaches, in pixels (pre-blur and processing).
    void reaches(double time, double scale, int& preBlurReach, int& processReach) const;

    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_inMClip;
    Clip *_outMClip;
    Clip *_bgClip;
    ChoiceParam* _view;
    BooleanParam* _unpremultiply;
    RGBParam* _screenColor;
    DoubleParam* _screenGain;
    DoubleParam* _screenBalance;
    RGBParam* _alphaBias;
    RGBParam* _despillBias;
    BooleanParam* _despillBiasIsAlphaBias;
    BooleanParam* _balanceSet;
    DoubleParam* _preBlur;
    DoubleParam* _clipMin;
    DoubleParam* _clipMax;
    DoubleParam* _clipRollback;
    DoubleParam* _dilate;
    DoubleParam* _softness;
    DoubleParam* _despotBlack;
    DoubleParam* _despotWhite;
    ChoiceParam* _screenReplace;
    RGBParam* _screenReplaceColor;
    DoubleParam* _midPoint;
    DoubleParam* _shadowGain;
    DoubleParam* _midtonesGain;
    DoubleParam* _highlightsGain;
    ChoiceParam* _sourceAlpha;
    ChoiceParam* _insideReplace;
    RGBParam* _insideReplaceColor;
    ChoiceParam* _cropXMethod;
    ChoiceParam* _cropYMethod;
    RGBAParam* _cropEdgeColor;
    DoubleParam* _cropLeft;
    DoubleParam* _cropRight;
    DoubleParam* _cropBottom;
    DoubleParam* _cropTop;
    ChoiceParam* _insideComponent;
    ChoiceParam* _outsideComponent;
};

// A spatial size is a number of pixels at full resolution, multiplied by the render scale and
// applied equally along both axes, whatever the Source's or the project's pixel aspect ratio, as
// in the CImg plug-ins: the operators stay isotropic (one radius).
#ifdef SCREENKEYER_KL_COMPAT
// In the reference host's renders, every size is also multiplied by the Source's pixel aspect
// ratio, on both axes: at an aspect of 2, a Screen Dilate of 2 grows the matte by 4 pixels along x
// and y.
// Doubted: its user guide says nothing about the aspect, and no coordinate convention gives this
// factor (a canonical length is size / PAR pixels along x and size along y; a pixel count is size
// on both): it is the inverse of the canonical x conversion, applied to both axes, so the same
// settings give twice the softness, grow and despot on an anamorphic plate as on its desqueezed
// version, and settings don't carry across formats.
// Changed: a plain pixel count, which equals the reference on square pixels.
#endif
double
ScreenKeyerPlugin::sizeScale(double renderScale) const
{
#ifdef SCREENKEYER_KL_COMPAT
    const double par = ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : 1.;

    return renderScale * ( (par > 0.) ? par : 1. );
#else
    return renderScale;
#endif
}

MatteParams
ScreenKeyerPlugin::matteParams(double time,
                               double scale) const
{
    MatteParams p;

    p.clipMin = clamp01( _clipMin->getValueAtTime(time) );
    p.clipMax = clamp01( _clipMax->getValueAtTime(time) );
    p.rollback = std::max(0., _clipRollback->getValueAtTime(time) * scale);
    p.despotBlack = std::max(0., _despotBlack->getValueAtTime(time) * scale);
    p.despotWhite = std::max(0., _despotWhite->getValueAtTime(time) * scale);
    p.dilate = _dilate->getValueAtTime(time) * scale;
    p.softness = std::max(0., _softness->getValueAtTime(time) * scale);
    p.rollbackSet = p.rollback > 0.;
    if ( !p.clipped() ) {
        p.rollback = 0.; // nothing to roll back
    }

    return p;
}

CropParams
ScreenKeyerPlugin::cropParams(double time) const
{
    CropParams c;

    c.left = clamp01( _cropLeft->getValueAtTime(time) );
    c.right = clamp01( _cropRight->getValueAtTime(time) );
    c.bottom = clamp01( _cropBottom->getValueAtTime(time) );
    c.top = clamp01( _cropTop->getValueAtTime(time) );
    c.xMethod = (CropMethodEnum)_cropXMethod->getValueAtTime(time);
    c.yMethod = (CropMethodEnum)_cropYMethod->getValueAtTime(time);
    double r, g, b, a;
    _cropEdgeColor->getValueAtTime(time, r, g, b, a);
    c.edge[0] = (float)r;
    c.edge[1] = (float)g;
    c.edge[2] = (float)b;
    c.edge[3] = (float)a;

    return c;
}

void
ScreenKeyerPlugin::reaches(double time,
                           double scale,
                           int& preBlurReach,
                           int& processReach) const
{
    preBlurReach = blurReach( _preBlur->getValueAtTime(time) * scale );
    processReach = matteParams(time, scale).reach();
}

void
ScreenKeyerPlugin::render(const RenderArguments &args)
{
    OFX::ofxsThreadSuiteCheck();
    const double time = args.time;
    const OfxRectI& window = args.renderWindow;
    const double scale = sizeScale(args.renderScale.x);
    const AbortFn aborted = [this]() { return abort(); };
    clearPersistentMessage();

    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    if ( (dst->getPixelComponents() != ePixelComponentRGBA) && (dst->getPixelComponents() != ePixelComponentRGB) ) {
        throwSuiteStatusException(kOfxStatErrImageFormat);
    }
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
        checkBadRenderScaleOrField(src, args);
    }
    Buffer out(window, 4, 0.f);
    const OfxRectI image = src.get() ? src->getRegionOfDefinition() : window;
    const OfxRectI work = rectIntersect(window, image);
    if ( !src.get() || Coords::rectIsEmpty(work) ) {
        // transparent black outside the source
        writeImage(*dst, window, out);

        return;
    }

    // parameters
    const ViewEnum view = (ViewEnum)_view->getValueAtTime(time);
    const bool unpremultiply = _unpremultiply->getValueAtTime(time);
    double screen[3], alphaBias[3], despillBias[3], screenReplaceColor[3], insideReplaceColor[3];
    _screenColor->getValueAtTime(time, screen[0], screen[1], screen[2]);
    _alphaBias->getValueAtTime(time, alphaBias[0], alphaBias[1], alphaBias[2]);
    _despillBias->getValueAtTime(time, despillBias[0], despillBias[1], despillBias[2]);
    _screenReplaceColor->getValueAtTime(time, screenReplaceColor[0], screenReplaceColor[1], screenReplaceColor[2]);
    _insideReplaceColor->getValueAtTime(time, insideReplaceColor[0], insideReplaceColor[1], insideReplaceColor[2]);
    const bool ganged = _despillBiasIsAlphaBias->getValueAtTime(time);
    const double gain = std::max(_screenGain->getValueAtTime(time), kMinScreenGain);
    const double balance = clamp01( _screenBalance->getValueAtTime(time) );
    const double preBlur = std::max(0., _preBlur->getValueAtTime(time) * scale);
    const MatteParams matte = matteParams(time, scale);
    const ReplaceEnum screenReplace = (ReplaceEnum)_screenReplace->getValueAtTime(time);
    const ReplaceEnum insideReplace = (ReplaceEnum)_insideReplace->getValueAtTime(time);
    const SourceAlphaEnum sourceAlpha = (SourceAlphaEnum)_sourceAlpha->getValueAtTime(time);
    const MaskComponentEnum insideComponent = (MaskComponentEnum)_insideComponent->getValueAtTime(time);
    const MaskComponentEnum outsideComponent = (MaskComponentEnum)_outsideComponent->getValueAtTime(time);
    const CropParams crop = cropParams(time);
    const double midPoint = clamp01( _midPoint->getValueAtTime(time) );
    const double low = std::max(0., _shadowGain->getValueAtTime(time));
    const double mid = std::max(0., _midtonesGain->getValueAtTime(time));
    const double high = std::max(0., _highlightsGain->getValueAtTime(time));
    const TuningCurve tuning(midPoint, low, mid, high);
    const TuningCurve* tuningPtr = (low == 1. && mid == 1. && high == 1.) ? nullptr : &tuning;

    // regions: the matte is needed over the rendered pixels plus the reach of its processing, and
    // the source over that plus the reach of the pre-blur (or all of it, for the crops)
    int preBlurReach, processReach;
    reaches(time, scale, preBlurReach, processReach);
    // (with a crop, the spatial processing and the pre-blur need the whole kept rectangle: see
    // cropProcessMatte and the pre-blur below)
    const OfxRectI matteRect = ( crop.active() && (matte.spatial() || preBlur > 0.) ) ? image : rectIntersect(rectGrow(work, processReach), image);
    const OfxRectI sourceRect = rectIntersect(rectGrow(matteRect, preBlurReach), image);

    // the cropped source
    Buffer raw;
    readImage( src.get(), crop.active() ? image : sourceRect, raw );
    Buffer source;
    cropSource(raw, image, crop, sourceRect, source);
    raw = Buffer();
    if ( abort() ) {
        return;
    }

    // the key and the despill, on the matte rectangle
    const ScreenKey alphaKey(screen, alphaBias, gain, balance, tuningPtr);
    const ScreenKey despillKey(screen, ganged ? alphaBias : despillBias, gain, balance, tuningPtr);
    // The views of the source and of the masks use neither the matte nor its processing.
    const bool keyed = (view != eViewSource) && (view != eViewSourceAlpha) && (view != eViewInsideMask) && (view != eViewOutsideMask);
    const bool spatial = matte.spatial();
    Buffer alpha; // the legalised matte of the unblurred source
    Buffer processed; // the processed screen matte
    if (keyed) {
        try {
            alpha = Buffer(matteRect, 1);
            Buffer despilledMax(matteRect, 1); // the largest channel of the despilled colour
            forEachRow(matteRect.y1, matteRect.y2, [&](int y) {
                for (int x = matteRect.x1; x < matteRect.x2; ++x) {
                    const float* p = source.at(x, y);
                    const double X[3] = { p[0], p[1], p[2] };
                    const double ka = alphaKey.key(X);
                    const double kd = ganged ? ka : despillKey.key(X);
                    double D[3];
                    despillKey.despill(X, kd, D);
                    *despilledMax.at(x, y) = (float)nanMax3(D);
                    *alpha.at(x, y) = (float)legalMatte(1. - ka, D);
                }
            });
            // the matte before processing. With the pre-blur and spatial processing, the matte of the
            // blurred source (its key legalised with its own despilled colour); with the pre-blur alone,
            // the key of the blurred source legalised with the despilled colour of the source, which the
            // pre-blur does not change
            Buffer matteIn;
            if (preBlur > 0.) {
                Buffer rgb(sourceRect, 3);
                forEachPixel(sourceRect, [&](size_t i) {
                    std::copy(&source.data[4 * i], &source.data[4 * i] + 3, &rgb.data[3 * i]);
                });
                Buffer blurred;
                blurPlane(rgb, preBlur, image, false, aborted, blurred);
                matteIn = Buffer(matteRect, 1);
                forEachRow(matteRect.y1, matteRect.y2, [&](int y) {
                    for (int x = matteRect.x1; x < matteRect.x2; ++x) {
                        const float* p = blurred.at(x, y);
                        const double X[3] = { p[0], p[1], p[2] };
                        const double ka = alphaKey.key(X);
                        double D[3];
                        if (spatial) {
                            despillKey.despill(X, ganged ? ka : despillKey.key(X), D);
                        } else {
                            D[0] = D[1] = D[2] = *despilledMax.at(x, y);
                        }
                        *matteIn.at(x, y) = (float)legalMatte(1. - ka, D);
                    }
                });
                if ( crop.active() && !spatial ) {
                    // Outside the kept rectangle, as if the crop came after the blur: the pixels that a
                    // Colour method fills key from the unblurred Edge Colour, the others take the blurred
                    // matte of the kept pixel that the crop method maps them to (as the reference host's
                    // renders do with Colour, Repeat, Reflect and Wrap crops). With
                    // spatial processing, cropProcessMatte maps the processed matte the same way.
                    Buffer mapped;
                    mapThroughCrop(CropMap(crop, image), matteIn, matteRect, [&](int x, int y) { return *alpha.at(x, y); }, mapped);
                    matteIn = std::move(mapped);
                }
            }
            if ( abort() ) {
                return;
            }
            if ( spatial && crop.active() ) {
                cropProcessMatte( (preBlur > 0.) ? matteIn : alpha, alpha, matte, image, crop, aborted, processed );
            } else {
                processMatte( (preBlur > 0.) ? matteIn : alpha, matte, image, aborted, processed );
            }
            matteIn = Buffer();
            if ( abort() ) {
                return;
            }
        } catch (const RenderError& e) {
            // a spatial size too large for this image (blurPlane, grow)
            setPersistentMessage( Message::eMessageError, "", e.what() );
            throwSuiteStatusException(kOfxStatFailed);
        }
    }

    // the masks and the background, on the rendered pixels. A connected mask is transparent black
    // outside its region of definition, also where the host gives no image for the rendered pixels
    // (a render window outside the mask's region of definition), so that its inverted components
    // are 1 there whatever the tiles.
    const bool useInM = _inMClip && _inMClip->isConnected() && (insideComponent != eMaskNone);
    const bool useOutM = _outMClip && _outMClip->isConnected() && (outsideComponent != eMaskNone);
    auto_ptr<const Image> inM( useInM ? _inMClip->fetchImage(time) : 0 );
    auto_ptr<const Image> outM( useOutM ? _outMClip->fetchImage(time) : 0 );
    auto_ptr<const Image> bg( ( (view == eViewComposite) && _bgClip && _bgClip->isConnected() ) ? _bgClip->fetchImage(time) : 0 );
    Buffer inMPix, outMPix, bgPix;
    if (useInM) {
        readImage(inM.get(), work, inMPix);
    }
    if (useOutM) {
        readImage(outM.get(), work, outMPix);
    }
    if ( bg.get() ) {
        readImage(bg.get(), work, bgPix);
    }
    const bool hasInside = useInM || (sourceAlpha == eSourceAlphaAddToInsideMask);
    const bool hasOutside = useOutM;
#ifdef SCREENKEYER_KL_COMPAT
    // the pixels that a Colour crop fills (for the Inside Mask view with Add To Inside Mask)
    const bool colourFill = (view == eViewInsideMask) && (sourceAlpha == eSourceAlphaAddToInsideMask) && crop.active() &&
                            (crop.xMethod == eCropColor || crop.yMethod == eCropColor);
    const std::optional<CropMap> fillMap =
        colourFill ? std::optional<CropMap>(std::in_place, crop, image) : std::nullopt;
#endif

    forEachRow(work.y1, work.y2, [&](int y) {
        for (int x = work.x1; x < work.x2; ++x) {
            const float* p = source.at(x, y);
            float* o = out.at(x, y);
            const double sa = p[3];
            if (view == eViewSource) {
                std::copy(p, p + 4, o);
                continue;
            }
            if (view == eViewSourceAlpha) {
                o[0] = o[1] = o[2] = (float)sa;
                o[3] = 1.f;
                continue;
            }
            const double rawIn = useInM ? maskComponent(inMPix.at(x, y), insideComponent) : 0.;
            const double rawOut = useOutM ? maskComponent(outMPix.at(x, y), outsideComponent) : 0.;
            double mi = 0.;
            if (hasInside) {
                mi = clampToUnit(rawIn);
#ifdef SCREENKEYER_KL_COMPAT
                // The reference host's renders: the inside mask is truncated to a multiple of
                // 1/65535 (in the matte, not in the Inside Mask view), and the outside mask (below)
                // floored to a multiple of 2^-16. Doubted and changed as the matte's truncation in
                // processMatte().
                mi = quantize16(mi, 65535., false);
#endif
                if (sourceAlpha == eSourceAlphaAddToInsideMask) {
#ifdef SCREENKEYER_KL_COMPAT
                    // The reference host's renders: the union with the source alpha as it is, not
                    // clamped; a negative, NaN or infinite sum gives 0.
                    // Doubted: the sum is not capped at 1, so a source alpha above 1 makes the inside
                    // mask extrapolate the colour past the inside replace and raise the alpha above
                    // 1, and a negative one removes the inside mask, where the Normal mode caps the
                    // source alpha at 1: a blend weight outside [0, 1] is not a mask.
                    // Changed: the source alpha is clamped to [0, 1] first, so the union stays in
                    // [0, 1].
                    const double m = useInM ? mi + sa * (1. - mi) : sa;
                    mi = ( std::isfinite(m) && (m > 0.) ) ? m : 0.;
#else
                    // the union with the source alpha clamped to [0, 1] (mi is 0 without an InM); a
                    // NaN or infinite source alpha adds nothing, as Normal ignores it
                    if ( std::isfinite(sa) ) {
                        mi += clamp01(sa) * (1. - mi);
                    }
#endif
                }
            }
            if (view == eViewInsideMask) {
#ifdef SCREENKEYER_KL_COMPAT
                // The reference host's renders: with Add To Inside Mask, the view adds the source
                // alpha to all four channels of the raw mask (values up to 2, the alpha 1 + a), and
                // where a Colour crop fills the source it adds the Edge Colour channel by channel
                // ((0.3, 0.6, 0.9, 0.5) shows (0.3, 0.6, 0.9, 1.5)).
                // Doubted: its user guide says that the view displays the mask that firms up the
                // foreground, which with Add To Inside Mask is m + a (1 - m), the union that the
                // matte uses; the view shows a plain sum instead, out of [0, 1], in the alpha too
                // (every other matte view has an alpha of 1), and a colour in a mask view: an inside
                // mask of 0.5 and a source alpha of 0.5 show (1, 1, 1, 1.5) where the matte uses 0.75.
                // Changed: the view shows the mask that the matte uses, as the other matte views do.
                // (The labels and hints describe the default build, also in this one.)
                const double add = (sourceAlpha == eSourceAlphaAddToInsideMask) ? sa : 0.;
                const bool filled = fillMap && fillMap->filled(x, y);
                for (int c = 0; c < 3; ++c) {
                    o[c] = (float)( rawIn + (filled ? p[c] : add) );
                }
                o[3] = (float)(1. + add);
#else
                // The raw inside mask, as grey; with Add To Inside Mask, the inside mask that the
                // matte uses, the union with the source alpha (the cropped source's: the Edge
                // Colour's alpha where a Colour crop fills it). The two differ in clamping: the raw
                // mask is shown as the input gives it (a value above 1 stays above 1, as without
                // Add To Inside Mask in the reference host's renders), while the union is the
                // value that the matte uses, of the mask clamped to [0, 1]; both are intended (#729).
                o[0] = o[1] = o[2] = (float)( (sourceAlpha == eSourceAlphaAddToInsideMask) ? mi : rawIn );
                o[3] = 1.f;
#endif
                continue;
            }
            if (view == eViewOutsideMask) {
                o[0] = o[1] = o[2] = (float)rawOut;
                o[3] = 1.f;
                continue;
            }
#ifdef SCREENKEYER_KL_COMPAT
            const double mo = hasOutside ? quantize16(clampToUnit(rawOut), 65536., false) : 0.;
#else
            const double mo = hasOutside ? clampToUnit(rawOut) : 0.;
#endif

            // key and despill
            const double X[3] = { p[0], p[1], p[2] };
            const double ka = alphaKey.key(X);
            const double kd = ganged ? ka : despillKey.key(X);
            double D[3];
            despillKey.despill(X, kd, D);
            // the matte that the replace starts from: under spatial processing a NaN matte is 1, as
            // in processMatte()
            const double a = ( spatial && std::isnan( *alpha.at(x, y) ) ) ? 1. : *alpha.at(x, y);
            const double a0 = clamp01(1. - kd); // the despill key alone
            // screen matte processing and its replace colour
            const double as = *processed.at(x, y);
            double C[3] = { D[0], D[1], D[2] };
            replaceColour(C, X, D, kd, a, as, screenReplace, screenReplaceColor);
            const double a1 = legalMatte(as, C);
            // inside mask: a blend towards the opaque pixel. The mask adds to the processed matte, not
            // to the Screen Matte view's a1: the despilled colour raises the alpha only in the final
            // matte below.
            double C2[3] = { C[0], C[1], C[2] };
            double a2 = clamp01(as);
            if (hasInside) {
                double Cin[3] = { D[0], D[1], D[2] };
                replaceColour(Cin, X, D, kd, a0, 1., insideReplace, insideReplaceColor);
                for (int c = 0; c < 3; ++c) {
                    C2[c] = (1. - mi) * C[c] + mi * Cin[c];
                }
                a2 = a2 + mi * (1. - a2);
            }
            // outside mask
            double C3[3] = { (1. - mo) * C2[0], (1. - mo) * C2[1], (1. - mo) * C2[2] };
            double a3 = (1. - mo) * a2;
            const double a3BeforeSource = a3;
#ifdef SCREENKEYER_KL_COMPAT
            // The reference host's renders: Normal multiplies by the source alpha capped at 1, not
            // clamped below 0 (NaN and infinities have no effect).
            // Doubted: a negative source alpha makes the colour and the final alpha negative, which no
            // coverage is, while the same source alpha is capped at 1.
            // Changed: the source alpha is clamped to [0, 1].
            const double sn = std::isfinite(sa) ? std::min(sa, 1.) : 1.;
#else
            // Normal: the source alpha clamped to [0, 1] (NaN and infinities have no effect)
            const double sn = std::isfinite(sa) ? clamp01(sa) : 1.;
#endif
            if (sourceAlpha == eSourceAlphaNormal) {
                for (int c = 0; c < 3; ++c) {
                    C3[c] *= sn;
                }
                a3 *= sn;
            }
            // the final matte: raised to the colour's largest channel capped at 1 (chainMax), the
            // matte itself not clamped (in the compatibility build, it leaves [0, 1] through the
            // source alpha: above 1 with Add To Inside Mask, negative with Normal)
            const double C3capped[3] = { std::min(C3[0], 1.), std::min(C3[1], 1.), std::min(C3[2], 1.) };
            const double af = chainMax(a3, C3capped);

            switch (view) {
            case eViewScreenMatte:
                o[0] = o[1] = o[2] = (float)a1;
                o[3] = 1.f;
                break;
            case eViewCombinedMatte:
                o[0] = o[1] = o[2] = (float)af;
                o[3] = 1.f;
                break;
            case eViewStatus: {
                double s = (af <= kStatusEpsilon) ? 0. : (af >= 1. - kStatusEpsilon) ? 1. : 0.5;
                double st[3] = { s, s, s };
                auto lerp = [&st](double t, double r, double g, double b) {
                    t = clampToUnit(t);
                    st[0] += t * (r - st[0]);
                    st[1] += t * (g - st[1]);
                    st[2] += t * (b - st[2]);
                };
                lerp(as - a, 0., 1., 0.);
                if (hasInside) {
                    // the inside mask's weight is not capped at 1 (in the compatibility build, the
                    // mask can be above 1 with Add To Inside Mask)
                    const double t = mi * (1. - a0);
                    if (t > 0.) {
                        st[0] += t * (0. - st[0]);
                        st[1] += t * (0. - st[1]);
                        st[2] += t * (1. - st[2]);
                    }
                }
                if (hasOutside) {
                    lerp(a2 > 0. ? mo : 0., 0.25, 0., 0.);
                }
                if (sourceAlpha == eSourceAlphaNormal) {
                    lerp(a3BeforeSource > 0. ? 1. - sn : 0., 0.25, 0., 0.);
                }
                o[0] = (float)st[0];
                o[1] = (float)st[1];
                o[2] = (float)st[2];
                o[3] = 1.f;
                break;
            }
            case eViewIntermediateResult:
                o[0] = p[0];
                o[1] = p[1];
                o[2] = p[2];
                o[3] = (float)clamp01(af);
                break;
            case eViewComposite:
                for (int c = 0; c < 3; ++c) {
                    o[c] = (float)C3[c];
                }
                o[3] = (float)af;
                if ( bg.get() ) {
                    const float* b = bgPix.at(x, y);
                    for (int c = 0; c < 4; ++c) {
                        o[c] = (float)(o[c] + b[c] * (1. - af));
                    }
                }
                break;
            case eViewFinalResult:
            default:
                for (int c = 0; c < 3; ++c) {
                    // divided wherever the alpha is at least kUnpremultiplyMinAlpha in magnitude
                    // (in the compatibility build, a negative one from Source Alpha Normal
                    // included), else 0
                    o[c] = (float)( unpremultiply ? ( (std::abs(af) >= kUnpremultiplyMinAlpha) ? C3[c] / af : 0. ) : C3[c] );
                }
                o[3] = (float)af;
                break;
            }
        }
    });

    writeImage(*dst, window, out);
} // ScreenKeyerPlugin::render

bool
ScreenKeyerPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                         OfxRectD &rod)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    // transparent black outside the source
    rod = _srcClip->getRegionOfDefinition(args.time);

    return true;
}

void
ScreenKeyerPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                        RegionOfInterestSetter &rois)
{
    const double time = args.time;

    if ( !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    const OfxRectD srcRoD = _srcClip->getRegionOfDefinition(time);
    OfxRectD roi = args.regionOfInterest;
    if ( cropParams(time).active() ) {
        roi = srcRoD; // the crop methods may read any pixel of the source
    } else {
        int preBlurReach, processReach;
        reaches(time, sizeScale(args.renderScale.x), preBlurReach, processReach);
        const int reach = preBlurReach + processReach;
        if (reach > 0) {
            // pixels to canonical: x times the pixel aspect ratio, both divided by the render scale
            const double par = _srcClip->getPixelAspectRatio();
            roi.x1 -= reach * par / args.renderScale.x;
            roi.x2 += reach * par / args.renderScale.x;
            roi.y1 -= reach / args.renderScale.y;
            roi.y2 += reach / args.renderScale.y;
        }
        if ( !Coords::rectIntersection(roi, srcRoD, &roi) ) {
            roi = args.regionOfInterest;
        }
    }
    rois.setRegionOfInterest(*_srcClip, roi);
}

void
ScreenKeyerPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    const ViewEnum view = (ViewEnum)_view->getValue();

    clipPreferences.setClipComponents(*_dstClip, ePixelComponentRGBA);
    switch (view) {
    case eViewSource:
        clipPreferences.setOutputPremultiplication( _srcClip->getPreMultiplication() );
        break;
    case eViewFinalResult:
        clipPreferences.setOutputPremultiplication( _unpremultiply->getValue() ? eImageUnPreMultiplied : eImagePreMultiplied );
        break;
    case eViewComposite:
        clipPreferences.setOutputPremultiplication(eImagePreMultiplied);
        break;
    case eViewIntermediateResult:
        clipPreferences.setOutputPremultiplication(eImageUnPreMultiplied);
        break;
    default:
        clipPreferences.setOutputPremultiplication(eImageOpaque);
        break;
    }
}

// Every param stays enabled and visible, whatever the others: the Despill Bias, for example, is
// ignored while it is ganged with the Alpha Bias but stays editable, as in the reference.
void
ScreenKeyerPlugin::changedParam(const InstanceChangedArgs &args,
                                const std::string &paramName)
{
    if (args.reason == eChangeTime) {
        return;
    }
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    if ( (paramName == kParamScreenColor) && (args.reason == eChangeUserEdit) ) {
        // Each user edit of the Screen Colour sets the Screen Balance, unless it was set by hand: 0.95
        // when the blue channel is larger than both red and green (in float, as entered: not the
        // biased colour that the key uses), 0.5 otherwise, as the reference host does.
        // This is the default for the kind of screen that was shot (about 0.95 for blue screens, 0.5
        // for green ones, set when the screen colour is picked, until the balance is set by hand),
        // which the colour as picked tells; the bias corrects a cast for the key, not the kind of
        // screen, and is normally set after the screen colour.
        if ( _balanceSet->getValue() ) {
            return;
        }
        double r, g, b;
        _screenColor->getValueAtTime(args.time, r, g, b);
        const bool blue = ( (float)b > (float)r ) && ( (float)b > (float)g );
        const double balance = blue ? 0.95 : 0.5;
        if (_screenBalance->getValueAtTime(args.time) != balance) {
            // a plug-in edit: balanceSet stays off
            if (_screenBalance->getNumKeys() > 0) {
                _screenBalance->setValueAtTime(args.time, balance);
            } else {
                _screenBalance->setValue(balance);
            }
        }
    } else if (paramName == kParamScreenBalance) {
        // a change that the Screen Colour rule did not make: the balance was set by hand
        if ( (args.reason != eChangePluginEdit) && !_balanceSet->getValue() ) {
            _balanceSet->setValue(true);
        }
    }
}

void
ScreenKeyerPlugin::changedClip(const InstanceChangedArgs & /*args*/,
                               const std::string &clipName)
{
    if (clipName == kOfxImageEffectSimpleSourceClipName) {
        updateSizeDisplayRanges();
    }
}

void
ScreenKeyerPlugin::updateSizeDisplayRanges()
{
    double width = 0.;
#ifdef SCREENKEYER_KL_COMPAT
    // The reference host: the sliders span 0.028 of the project format's width.
    // Doubted: a size is a number of the source's pixels, so the project's width gives a source of
    // another format a slider that is too short or too long for it.
    // Changed: the source format's width, where the host gives it.
#elif defined(OFX_EXTENSIONS_NATRON)
    if ( _srcClip && _srcClip->isConnected() ) {
        OfxRectI format;
        _srcClip->getFormat(format);
        width = format.x2 - format.x1;
    }
#endif
    if ( !(width > 0.) ) {
        const double par = getProjectPixelAspectRatio();
        width = getProjectSize().x / ( (par > 0.) ? par : 1. );
    }
    if ( !(width > 0.) ) {
        return;
    }
    const double max = kSizeDisplayWidthFraction * width;
    DoubleParam* const sizes[] = { _preBlur, _clipRollback, _softness, _despotBlack, _despotWhite };
    try {
        for (DoubleParam* param : sizes) {
            param->setDisplayRange(0., max);
        }
        _dilate->setDisplayRange(-max, max);
    } catch (...) {
        // the host refused it (a read-only property): it keeps the described range
    }
}

mDeclarePluginFactory(ScreenKeyerPluginFactory, {ofxsThreadSuiteCheck();}, {});

void
ScreenKeyerPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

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
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
defineColor(ImageEffectDescriptor &desc,
            PageParamDescriptor* page,
            GroupParamDescriptor* group,
            const char* name,
            const char* label,
            const char* hint,
            double r,
            double g,
            double b)
{
    RGBParamDescriptor* param = desc.defineRGBParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(r, g, b);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(0., 0., 0., 1., 1., 1.);
    param->setAnimates(true);
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }
}

DoubleParamDescriptor*
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             GroupParamDescriptor* group,
             const char* name,
             const char* label,
             const char* hint,
             double def,
             double min,
             double max,
             double displayMin,
             double displayMax)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setRange(min, max);
    param->setDisplayRange(displayMin, displayMax);
    param->setAnimates(true);
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }

    return param;
}

// A spatial size: pixels at full resolution on both axes (ScreenKeyerPlugin::sizeScale), so not a
// canonical X length.
void
defineSize(ImageEffectDescriptor &desc,
           PageParamDescriptor* page,
           GroupParamDescriptor* group,
           const char* name,
           const char* label,
           const char* hint,
           bool signedSize)
{
    DoubleParamDescriptor* param = defineDouble(desc, page, group, name, label, hint, 0.,
                                                signedSize ? -DBL_MAX : 0., DBL_MAX,
                                                signedSize ? -kSizeDisplayMax : 0., kSizeDisplayMax);

    param->setDoubleType(eDoubleTypePlain);
}

ChoiceParamDescriptor*
defineChoice(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             GroupParamDescriptor* group,
             const char* name,
             const char* label,
             const char* hint)
{
    ChoiceParamDescriptor* param = desc.defineChoiceParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setAnimates(false);
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }

    return param;
}

void
appendReplaceOptions(ChoiceParamDescriptor* param)
{
    assert(param->getNOptions() == eReplaceNone);
    param->appendOption(kParamReplaceOptionNone);
    assert(param->getNOptions() == eReplaceSource);
    param->appendOption(kParamReplaceOptionSource);
    assert(param->getNOptions() == eReplaceHardColor);
    param->appendOption(kParamReplaceOptionHardColor);
    assert(param->getNOptions() == eReplaceSoftColor);
    param->appendOption(kParamReplaceOptionSoftColor);
    param->setDefault( (int)eReplaceSoftColor );
}

void
appendCropOptions(ChoiceParamDescriptor* param)
{
    assert(param->getNOptions() == eCropColor);
    param->appendOption(kParamCropMethodOptionColor);
    assert(param->getNOptions() == eCropRepeat);
    param->appendOption(kParamCropMethodOptionRepeat);
    assert(param->getNOptions() == eCropReflect);
    param->appendOption(kParamCropMethodOptionReflect);
    assert(param->getNOptions() == eCropWrap);
    param->appendOption(kParamCropMethodOptionWrap);
    param->setDefault( (int)eCropColor );
}

void
appendMaskOptions(ChoiceParamDescriptor* param)
{
    assert(param->getNOptions() == eMaskNone);
    param->appendOption(kParamMaskComponentOptionNone);
    assert(param->getNOptions() == eMaskLuminance);
    param->appendOption(kParamMaskComponentOptionLuminance);
    assert(param->getNOptions() == eMaskInvertedLuminance);
    param->appendOption(kParamMaskComponentOptionInvertedLuminance);
    assert(param->getNOptions() == eMaskAlpha);
    param->appendOption(kParamMaskComponentOptionAlpha);
    assert(param->getNOptions() == eMaskInvertedAlpha);
    param->appendOption(kParamMaskComponentOptionInvertedAlpha);
    param->setDefault( (int)eMaskNone );
}

GroupParamDescriptor*
defineGroup(ImageEffectDescriptor &desc,
            PageParamDescriptor* page,
            const char* name,
            const char* label)
{
    GroupParamDescriptor* group = desc.defineGroupParam(name);

    if (group) {
        group->setLabel(label);
        group->setOpen(false);
        if (page) {
            page->addChild(*group);
        }
    }

    return group;
}

void
ScreenKeyerPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                            ContextEnum context)
{
    {
        ClipDescriptor* clip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
        clip->setHint(kClipSourceHint);
        clip->addSupportedComponent(ePixelComponentRGBA);
        if (context == eContextGeneral) {
            // In the filter context, the Output has the components of the Source (RGBA here).
            clip->addSupportedComponent(ePixelComponentRGB);
        }
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(false);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kClipInsideMask);
        clip->setHint(kClipInsideMaskHint);
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->addSupportedComponent(ePixelComponentRGB);
        clip->addSupportedComponent(ePixelComponentAlpha);
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(true);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kClipOutsideMask);
        clip->setHint(kClipOutsideMaskHint);
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->addSupportedComponent(ePixelComponentRGB);
        clip->addSupportedComponent(ePixelComponentAlpha);
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(true);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kClipBg);
        clip->setHint(kClipBgHint);
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->addSupportedComponent(ePixelComponentRGB);
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(true);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kOfxImageEffectOutputClipName);
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->setSupportsTiles(kSupportsTiles);
    }

    PageParamDescriptor* page = desc.definePageParam("Controls");

    {
        ChoiceParamDescriptor* param = defineChoice(desc, page, NULL, kParamView, kParamViewLabel, kParamViewHint);
        assert(param->getNOptions() == eViewSource);
        param->appendOption(kParamViewOptionSource);
        assert(param->getNOptions() == eViewSourceAlpha);
        param->appendOption(kParamViewOptionSourceAlpha);
        assert(param->getNOptions() == eViewScreenMatte);
        param->appendOption(kParamViewOptionScreenMatte);
        assert(param->getNOptions() == eViewInsideMask);
        param->appendOption(kParamViewOptionInsideMask);
        assert(param->getNOptions() == eViewOutsideMask);
        param->appendOption(kParamViewOptionOutsideMask);
        assert(param->getNOptions() == eViewCombinedMatte);
        param->appendOption(kParamViewOptionCombinedMatte);
        assert(param->getNOptions() == eViewStatus);
        param->appendOption(kParamViewOptionStatus);
        assert(param->getNOptions() == eViewIntermediateResult);
        param->appendOption(kParamViewOptionIntermediateResult);
        assert(param->getNOptions() == eViewFinalResult);
        param->appendOption(kParamViewOptionFinalResult);
        assert(param->getNOptions() == eViewComposite);
        param->appendOption(kParamViewOptionComposite);
        param->setDefault( (int)eViewFinalResult );
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamUnpremultiply);
        param->setLabel(kParamUnpremultiplyLabel);
        param->setHint(kParamUnpremultiplyHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    defineColor(desc, page, NULL, kParamScreenColor, kParamScreenColorLabel, kParamScreenColorHint, 0., 0., 0.);
    // Screen Gain: below its slider, a gain keys as at 0 (as kMinScreenGain); above it, it is used.
    defineDouble(desc, page, NULL, kParamScreenGain, kParamScreenGainLabel, kParamScreenGainHint, 1., 0., DBL_MAX, 0., 2.);
    defineDouble(desc, page, NULL, kParamScreenBalance, kParamScreenBalanceLabel, kParamScreenBalanceHint, 0.5, 0., 1., 0., 1.);
    defineColor(desc, page, NULL, kParamAlphaBias, kParamAlphaBiasLabel, kParamAlphaBiasHint, 0.5, 0.5, 0.5);
    defineColor(desc, page, NULL, kParamDespillBias, kParamDespillBiasLabel, kParamDespillBiasHint, 0.5, 0.5, 0.5);
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamDespillBiasIsAlphaBias);
        param->setLabel(kParamDespillBiasIsAlphaBiasLabel);
        param->setHint(kParamDespillBiasIsAlphaBiasHint);
        param->setDefault(true);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamBalanceSet);
        param->setLabel(kParamBalanceSetLabel);
        param->setHint(kParamBalanceSetHint);
        param->setDefault(false);
        param->setAnimates(false);
        param->setIsSecret(true);
        param->setEvaluateOnChange(false); // it changes no render
    }
    defineSize(desc, page, NULL, kParamPreBlur, kParamPreBlurLabel, kParamPreBlurHint, false);

    {
        GroupParamDescriptor* group = defineGroup(desc, page, kGroupScreenMatte, kGroupScreenMatteLabel);
        defineDouble(desc, page, group, kParamScreenClipMin, kParamScreenClipMinLabel, kParamScreenClipMinHint, 0., 0., 1., 0., 1.);
        defineDouble(desc, page, group, kParamScreenClipMax, kParamScreenClipMaxLabel, kParamScreenClipMaxHint, 1., 0., 1., 0., 1.);
        defineSize(desc, page, group, kParamScreenClipRollback, kParamScreenClipRollbackLabel, kParamScreenClipRollbackHint, false);
        defineSize(desc, page, group, kParamScreenDilate, kParamScreenDilateLabel, kParamScreenDilateHint, true);
        defineSize(desc, page, group, kParamScreenSoftness, kParamScreenSoftnessLabel, kParamScreenSoftnessHint, false);
        defineSize(desc, page, group, kParamScreenDespotBlack, kParamScreenDespotBlackLabel, kParamScreenDespotBlackHint, false);
        defineSize(desc, page, group, kParamScreenDespotWhite, kParamScreenDespotWhiteLabel, kParamScreenDespotWhiteHint, false);
        appendReplaceOptions( defineChoice(desc, page, group, kParamScreenReplace, kParamScreenReplaceLabel, kParamScreenReplaceHint) );
        defineColor(desc, page, group, kParamScreenReplaceColor, kParamScreenReplaceColorLabel, kParamScreenReplaceColorHint, 0.5, 0.5, 0.5);
    }
    {
        GroupParamDescriptor* group = defineGroup(desc, page, kGroupTuning, kGroupTuningLabel);
        defineDouble(desc, page, group, kParamMidPoint, kParamMidPointLabel, kParamMidPointHint, 0.5, 0., 1., 0., 1.);
        defineDouble(desc, page, group, kParamShadowGain, kParamShadowGainLabel, kParamShadowGainHint, 1., 0., DBL_MAX, 0., 2.);
        defineDouble(desc, page, group, kParamMidtonesGain, kParamMidtonesGainLabel, kParamMidtonesGainHint, 1., 0., DBL_MAX, 0., 2.);
        defineDouble(desc, page, group, kParamHighlightsGain, kParamHighlightsGainLabel, kParamHighlightsGainHint, 1., 0., DBL_MAX, 0., 2.);
    }
    {
        GroupParamDescriptor* group = defineGroup(desc, page, kGroupInsideMask, kGroupInsideMaskLabel);
        {
            ChoiceParamDescriptor* param = defineChoice(desc, page, group, kParamSourceAlpha, kParamSourceAlphaLabel, kParamSourceAlphaHint);
            assert(param->getNOptions() == eSourceAlphaIgnore);
            param->appendOption(kParamSourceAlphaOptionIgnore);
            assert(param->getNOptions() == eSourceAlphaAddToInsideMask);
            param->appendOption(kParamSourceAlphaOptionAddToInsideMask);
            assert(param->getNOptions() == eSourceAlphaNormal);
            param->appendOption(kParamSourceAlphaOptionNormal);
            param->setDefault( (int)eSourceAlphaIgnore );
        }
        appendReplaceOptions( defineChoice(desc, page, group, kParamInsideReplace, kParamInsideReplaceLabel, kParamInsideReplaceHint) );
        defineColor(desc, page, group, kParamInsideReplaceColor, kParamInsideReplaceColorLabel, kParamInsideReplaceColorHint, 0.5, 0.5, 0.5);
    }
    {
        GroupParamDescriptor* group = defineGroup(desc, page, kGroupCrops, kGroupCropsLabel);
        appendCropOptions( defineChoice(desc, page, group, kParamCropXMethod, kParamCropXMethodLabel, kParamCropXMethodHint) );
        appendCropOptions( defineChoice(desc, page, group, kParamCropYMethod, kParamCropYMethodLabel, kParamCropYMethodHint) );
        {
            RGBAParamDescriptor* param = desc.defineRGBAParam(kParamCropEdgeColor);
            param->setLabel(kParamCropEdgeColorLabel);
            param->setHint(kParamCropEdgeColorHint);
            param->setDefault(0., 0., 0., 0.);
            // a colour outside [0, 1] renders as the nearest bound: the host clamps it
            param->setRange(0., 0., 0., 0., 1., 1., 1., 1.);
            param->setDisplayRange(0., 0., 0., 0., 1., 1., 1., 1.);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        defineDouble(desc, page, group, kParamCropLeft, kParamCropLeftLabel, kParamCropLeftHint, 0., 0., 1., 0., 1.);
        defineDouble(desc, page, group, kParamCropRight, kParamCropRightLabel, kParamCropRightHint, 1., 0., 1., 0., 1.);
        defineDouble(desc, page, group, kParamCropBottom, kParamCropBottomLabel, kParamCropBottomHint, 0., 0., 1., 0., 1.);
        defineDouble(desc, page, group, kParamCropTop, kParamCropTopLabel, kParamCropTopHint, 1., 0., 1., 0., 1.);
    }
    appendMaskOptions( defineChoice(desc, page, NULL, kParamInsideComponent, kParamInsideComponentLabel, kParamInsideComponentHint) );
    appendMaskOptions( defineChoice(desc, page, NULL, kParamOutsideComponent, kParamOutsideComponentLabel, kParamOutsideComponentHint) );
} // ScreenKeyerPluginFactory::describeInContext

ImageEffect*
ScreenKeyerPluginFactory::createInstance(OfxImageEffectHandle handle,
                                         ContextEnum /*context*/)
{
    return new ScreenKeyerPlugin(handle);
}

static ScreenKeyerPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
