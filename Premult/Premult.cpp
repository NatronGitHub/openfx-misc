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
 * OFX Premult plugin.
 */

#include <cfloat> // FLT_EPSILON
#include <algorithm>

#include "ofxsImageEffect.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"
#include "ofxsMultiPlane.h"

#include "ofxsProcessing.H"
#include "ofxsRGBAProcessing.h" // ofxsPremultDescribeParamChanged
#include "ofxsCopier.h"
#include "ofxsMaskMix.h" // PremultRuleEnum, ofxsPremultRuleFromMajor
#include "ofxsMacros.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

using namespace OFX;
using namespace MultiPlane;

OFXS_NAMESPACE_ANONYMOUS_ENTER

// the error of a channel menu that names a layer or channel that its input lacks, posted by the render and by
// getClipComponents() as soon as the layer goes missing
const char kMessageMissingChannels[] = "Cannot find requested channels in input";

#define kPluginPremultName "PremultOFX"
#define kPluginPremultGrouping "Merge"
#define kPluginPremultDescription \
    "Multiply the selected channels by alpha (or another channel).\n" \
    "\n" \
    "If no channel is selected, or the premultChannel is set to None, the " \
    "image data is left untouched, but its premultiplication state is set to PreMultiplied."

#define kPluginPremultIdentifier "net.sf.openfx.Premult"
#define kPluginUnpremultName "UnpremultOFX"
#define kPluginUnpremultGrouping "Merge"
#define kPluginUnpremultDescription \
    "Divide the selected channels by alpha (or another channel)\n" \
    "\n" \
    "If no channel is selected, or the premultChannel is set to None, the " \
    "image data is left untouched, but its premultiplication state is set to UnPreMultiplied."
#define kPluginUnpremultDescriptionRule \
    "\n\n" \
    "A value is divided only where the premult channel (after Invert) is above 0 and below 1, even by a tiny " \
    "value. Where the premult channel (after Invert) is 0 or less, 1 or more, or not a number, the value is left " \
    "as it is."

#define kPluginUnpremultIdentifier "net.sf.openfx.Unpremult"
// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters; the checkboxes are no longer guessed from the input
//              premultiplication
// version 2.1: describes on hosts that are not multi-planar (e.g. OFX 1.4 hosts), with a fixed channel menu
//              (R, G, B, A, 0, 1) (issue #166); new Invert parameter, off by default (issue #295); Premult only:
//              new Clamp Alpha parameter, off by default (issue #295)
// Premult version 3.0: Clamp Alpha is on by default (issue #295). Version 2.1 is kept, obsolete.
//              Unpremult stays at version 2.1.
// Premult version 3.0, in place (no release shipped it): with Clamp Alpha, a NaN premult channel keeps the colour,
//              as an alpha of 1 does (version 2.1 with Clamp Alpha on, also unreleased, does the same) (issue #678).
// Unpremult version 3.0: the (un)premult rule of the reference host (PremultRuleEnum::ePremultRuleReference): the
//              colour is divided only where the premult channel b (after Invert) is in (0, 1), with no FLT_EPSILON
//              threshold, and kept where b <= 0, b >= 1, +-inf or NaN; a quotient beyond the float range gives +-inf.
//              Version 2.1 kept the colour only where b <= FLT_EPSILON and divided by any larger b, above 1 and NaN
//              included. Version 2.1 is kept, obsolete (issue #678).
// versions 2.1 and 3.0: Output's components are set (to RGBA) only in the general context, where the base class
//              may change them; elsewhere the line was redundant. Source and Output stay RGBA only, and the host
//              converts RGB and Alpha inputs (issue #474)
#define kPluginPremultVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginPremultVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginPremultVersionMinorV2 1 // the minor version of the obsolete Premult version 2
#define kPluginUnpremultVersionMajor 3
#define kPluginUnpremultVersionMinor 0
#define kPluginUnpremultVersionMinorV2 1 // the minor version of the obsolete Unpremult version 2

// Unpremult version 3: the reference host's (un)premult rule (no FLT_EPSILON threshold, b >= 1 keeps the colour)
static constexpr unsigned kVersionUnpremultReference = 3;

// Premult version 3: Clamp Alpha is on by default
static constexpr unsigned kVersionClampAlphaOn = 3;

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#ifdef OFX_EXTENSIONS_NATRON
#define kParamProcessR kNatronOfxParamProcessR
#define kParamProcessRLabel kNatronOfxParamProcessRLabel
//#define kParamProcessRHint kNatronOfxParamProcessRHint
#define kParamProcessG kNatronOfxParamProcessG
#define kParamProcessGLabel kNatronOfxParamProcessGLabel
//#define kParamProcessGHint kNatronOfxParamProcessGHint
#define kParamProcessB kNatronOfxParamProcessB
#define kParamProcessBLabel kNatronOfxParamProcessBLabel
//#define kParamProcessBHint kNatronOfxParamProcessBHint
#define kParamProcessA kNatronOfxParamProcessA
#define kParamProcessALabel kNatronOfxParamProcessALabel
//#define kParamProcessAHint kNatronOfxParamProcessAHint
#else
#define kParamProcessR      "processR"
#define kParamProcessRLabel "R"
//#define kParamProcessRHint  "Process red channel."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G"
//#define kParamProcessGHint  "Process green channel."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B"
//#define kParamProcessBHint  "Process blue channel."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A"
//#define kParamProcessAHint  "Process alpha channel."
#endif

#define kParamProcessRHint  " the red channel."
#define kParamProcessGHint  " the green channel."
#define kParamProcessBHint  " the blue channel."
#define kParamProcessAHint  " the alpha channel."

#define kParamPremultOptionNone "None", "Don't multiply/divide", "none"
#define kParamPremultOptionR "R", "R channel from input", "r"
#define kParamPremultOptionG "G", "G channel from input", "g"
#define kParamPremultOptionB "B", "B channel from input", "b"
#define kParamPremultOptionA "A", "A channel from input", "a"
#define kParamClipInfo "clipInfo"
#define kParamClipInfoLabel "Clip Info..."
#define kParamClipInfoHint "Display information about the inputs"

#define kParamInputPlane "inputPlane"
#define kParamInputPlaneLabel "Plane"
#define kParamInputPlaneHint "The plane channels to premult"

#define kParamInvert "invert"
#define kParamInvertLabel "Invert"
#define kParamInvertHint "Use 1 minus the selected channel instead of the channel itself (the constants 0 and 1 are swapped)."

#define kParamClampAlpha "clampAlpha"
#define kParamClampAlphaLabel "Clamp Alpha"
#define kParamClampAlphaHint "Clamp the premult channel (after Invert) to [0, 1] before multiplying, so that an alpha outside [0, 1] " \
    "neither scales the colour beyond the input nor flips its sign. When unchecked, the colour is multiplied by the raw value. " \
    "A NaN value keeps the colour, as 1 does. " \
    "Only floating-point images can have values outside [0, 1]. On by default since version 3.0 (off in projects made with version 2)."

static bool gIsMultiplanar = false;

// TODO: sRGB conversions for short and byte types


// Base class for the RGBA and the Alpha processor
class PremultBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    int _srcNComps;
    const Image* _premultChanImg;
    int _premultChanIndex;
    bool _premultWith1IfNoImage;
    bool _processR;
    bool _processG;
    bool _processB;
    bool _processA;
    bool _invert;
    bool _clampAlpha;
    PremultRuleEnum _premultRule;

public:
    /** @brief no arg ctor */
    PremultBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _srcNComps(0)
        , _premultChanImg(NULL)
        , _premultChanIndex(0)
        , _premultWith1IfNoImage(false)
        , _processR(true)
        , _processG(true)
        , _processB(true)
        , _processA(false)
        , _invert(false)
        , _clampAlpha(false)
        , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
    {
    }

    /** @brief set the src image */
    void setSrcImg(const Image *v) {_srcImg = v;  _srcNComps = v ? v->getPixelComponentCount() : 0; }

    void setPremultChannelImg(const Image* v, int chanIndex, bool premultWith1IfNoImage) { _premultChanIndex = chanIndex; _premultChanImg = v; _premultWith1IfNoImage = premultWith1IfNoImage; }

    void setValues(bool processR,
                   bool processG,
                   bool processB,
                   bool processA)
    {
        _processR = processR;
        _processG = processG;
        _processB = processB;
        _processA = processA;
    }

    // Use maxValue minus the premult channel image (0 where it has no pixel). The constants
    // (no premult channel image) are not inverted here: setupAndProcess() swaps them.
    void setInvert(bool invert) { _invert = invert; }

    // Clamp the premult channel to [0, maxValue] (after Invert) before multiplying (Premult only).
    void setClampAlpha(bool clampAlpha) { _clampAlpha = clampAlpha; }

    // The division rule of Unpremult (Unpremult only; Premult follows Clamp Alpha).
    void setPremultRule(PremultRuleEnum premultRule) { _premultRule = premultRule; }
};

template <class PIX, int maxValue>
static
PIX
ClampNonFloat(float v)
{
    if (maxValue == 1) {
        // assume float
        return v;
    }

    return (v > maxValue) ? maxValue : v;
}

// template to do the RGBA processing
template <class PIX, int nComponents, int maxValue, bool isPremult>
class ImagePremulter
    : public PremultBase
{
public:
    // ctor
    ImagePremulter(ImageEffect &instance)
        : PremultBase(instance)
    {
    }

private:
    // and do some processing
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
#     ifndef __COVERITY__ // too many coverity[dead_error_line] errors
        const bool r = _processR && (nComponents != 1);
        const bool g = _processG && (nComponents >= 2);
        const bool b = _processB && (nComponents >= 3);
        const bool a = _processA && (nComponents == 1 || nComponents == 4);
        if (r) {
            if (g) {
                if (b) {
                    if (a) {
                        return process<true, true, true, true >(procWindow, rs); // RGBA
                    } else {
                        return process<true, true, true, false>(procWindow, rs); // RGBa
                    }
                } else {
                    if (a) {
                        return process<true, true, false, true >(procWindow, rs); // RGbA
                    } else {
                        return process<true, true, false, false>(procWindow, rs); // RGba
                    }
                }
            } else {
                if (b) {
                    if (a) {
                        return process<true, false, true, true >(procWindow, rs); // RgBA
                    } else {
                        return process<true, false, true, false>(procWindow, rs); // RgBa
                    }
                } else {
                    if (a) {
                        return process<true, false, false, true >(procWindow, rs); // RgbA
                    } else {
                        return process<true, false, false, false>(procWindow, rs); // Rgba
                    }
                }
            }
        } else {
            if (g) {
                if (b) {
                    if (a) {
                        return process<false, true, true, true >(procWindow, rs); // rGBA
                    } else {
                        return process<false, true, true, false>(procWindow, rs); // rGBa
                    }
                } else {
                    if (a) {
                        return process<false, true, false, true >(procWindow, rs); // rGbA
                    } else {
                        return process<false, true, false, false>(procWindow, rs); // rGba
                    }
                }
            } else {
                if (b) {
                    if (a) {
                        return process<false, false, true, true >(procWindow, rs); // rgBA
                    } else {
                        return process<false, false, true, false>(procWindow, rs); // rgBa
                    }
                } else {
                    if (a) {
                        return process<false, false, false, true >(procWindow, rs); // rgbA
                    } else {
                        return process<false, false, false, false>(procWindow, rs); // rgba
                    }
                }
            }
        }
#     endif // ifndef __COVERITY__
    } // multiThreadProcessImages

private:
    template<bool processR, bool processG, bool processB, bool processA>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        bool doc[4];

        doc[0] = processR;
        doc[1] = processG;
        doc[2] = processB;
        doc[3] = processA;
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                const PIX *premultPix = (const PIX *)  (_premultChanImg ? _premultChanImg->getPixelAddress(x, y) : 0);

                // do we have a source image to scale up
                if (srcPix) {
                    if ( (_premultChanIndex >= 0 || !_premultWith1IfNoImage) && (processR || processG || processB || processA) ) {
                        PIX alpha = premultPix ? premultPix[_premultChanIndex] : 0.;
                        if (_invert && _premultChanImg) {
                            // also where the premult channel image has no pixel (0 there): 1 - 0
                            alpha = (PIX)(maxValue - alpha);
                        }
                        if (isPremult && _clampAlpha) {
                            // only float images can be outside [0, maxValue]; NaN keeps the colour, as maxValue does
                            if (alpha < (PIX)0) {
                                alpha = (PIX)0;
                            } else if ( !(alpha <= (PIX)maxValue) ) {
                                alpha = (PIX)maxValue;
                            }
                        }
                        // Unpremult: whether the colour is divided by the premult channel b
                        const bool divide = isPremult ? false :
                                            (_premultRule == PremultRuleEnum::ePremultRuleReference) ?
                                            // only where 0 < b < 1: b <= 0, b >= 1, +-inf and NaN keep the colour
                                            ( ( (PIX)0 < alpha ) && ( alpha < (PIX)maxValue ) ) :
                                            // version 2: any b above FLT_EPSILON, NaN included
                                            !( alpha <= (PIX)(FLT_EPSILON * maxValue) );
                        for (int c = 0; c < nComponents; c++) {
                            PIX srcPixVal = c < _srcNComps ? srcPix[c] : 0;
                            if (isPremult) {
                                dstPix[c] = doc[c] ? ( ( (float)srcPixVal * alpha ) / maxValue ) : srcPixVal;
                            } else {
                                dstPix[c] = (doc[c] && divide) ?
                                            ClampNonFloat<PIX, maxValue>( ( (float)srcPixVal * maxValue ) / alpha ) :
                                            srcPixVal;
                            }
                        }
                    } else {
                        for (int c = 0; c < nComponents; c++) {
                            dstPix[c] = c < _srcNComps ? srcPix[c] : 0;
                        }
                    }
                } else {
                    // no src pixel here, be black and transparent
                    for (int c = 0; c < nComponents; c++) {
                        dstPix[c] = 0;
                    }
                }

                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // process
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
template<bool isPremult>
class PremultPlugin
    : public MultiPlaneEffect
{
public:
    /** @brief ctor */
    PremultPlugin(OfxImageEffectHandle handle,
                  unsigned int majorVersion)
        : MultiPlaneEffect(handle)
        , _premultRule( isPremult ? PremultRuleEnum::ePremultRuleLegacy :
                        ofxsPremultRuleFromMajor(majorVersion, kVersionUnpremultReference) )
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _processR(NULL)
        , _processG(NULL)
        , _processB(NULL)
        , _processA(NULL)
        , _premult(NULL)
        , _inputPlane(NULL)
        //, _premultChanged(NULL)
        , _invert(NULL)
        , _clampAlpha(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA ||
                             _dstClip->getPixelComponents() == ePixelComponentAlpha) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA ||
                               _srcClip->getPixelComponents() == ePixelComponentAlpha) ) );
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        _premult = fetchChoiceParam(kParamPremultChannel);
        assert(_premult);
        // the plane param is only defined when multiplanar (see describeInContext)
        _inputPlane = gIsMultiplanar ? fetchChoiceParam(kParamInputPlane) : NULL;
        //_premultChanged = fetchBooleanParam(kParamPremultChanged);
        //assert(_premultChanged);
        _invert = fetchBooleanParam(kParamInvert);
        assert(_invert);
        // Premult only (see describeInContext)
        _clampAlpha = isPremult ? fetchBooleanParam(kParamClampAlpha) : NULL;
        assert(_clampAlpha || !isPremult);

        if (gIsMultiplanar) {
            // each menu keeps its selected option when the input loses that layer (keepMissingOption): the render then
            // fails, rather than reading the option that the host selects in its place (Natron 2.6 selects the default)
            {
                FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                args.dependsClips.push_back(_srcClip);
                fetchDynamicMultiplaneChoiceParameter(kParamPremultChannel, args);
            }
            {
                FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForOutputPlane(/*keepMissingOption=*/ true);
                args.dependsClips.push_back(_srcClip);
                fetchDynamicMultiplaneChoiceParameter(kParamInputPlane, args);
            }
            onAllParametersFetched();
        }
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(PremultBase &, const RenderArguments &args, const Image* srcImage, Image* dstImage);

    void fetchSourceAndOutputImage(const RenderArguments &args, const Image** srcImage, Image** dstImage);

    const Image* fetchPremultChannelImage(const RenderArguments &args, int *channelIndex, bool *fillWith1IfNoImage);

    bool getPremultChannelNonMultiplanar(double time, int *channelIndex, bool *fillWith1);

    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE;

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /* override changedParam */
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

private:
    const PremultRuleEnum _premultRule; // the division rule of Unpremult (its major version)
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    ChoiceParam* _premult;
    ChoiceParam* _inputPlane;
    //BooleanParam* _premultChanged; // set to true the first time the user connects src
    BooleanParam* _invert;
    BooleanParam* _clampAlpha; // Premult only
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from


template<bool isPremult>
void
PremultPlugin<isPremult>::fetchSourceAndOutputImage(const RenderArguments &args, const Image** srcImage, Image** dstImage)
{
    *dstImage = 0;
    *srcImage = 0;
    if (!gIsMultiplanar) {
        *dstImage = _dstClip->fetchImage(args.time);
        *srcImage = (_srcClip && _srcClip->isConnected()) ? _srcClip->fetchImage(args.time) : 0;
    } else {
        MultiPlane::ImagePlaneDesc plane;
        {
            OFX::Clip* clip = 0;
            int channelIndex = -1;
            MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(args.time, _inputPlane->getName(), &clip, &plane, &channelIndex);
            if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
                setPersistentMessage(Message::eMessageError, "", kMessageMissingChannels);
                throwSuiteStatusException(kOfxStatFailed);
            } else if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedAllPlanes) {
                assert(!args.planes.front().empty());
                const std::string& ofxPlaneToRender = args.planes.front();
                if (ofxPlaneToRender == kFnOfxImagePlaneColour) {
                    plane = MultiPlane::ImagePlaneDesc::mapNCompsToColorPlane(_dstClip->getPixelComponentCount());
                } else {
                    plane = MultiPlane::ImagePlaneDesc::mapOFXPlaneStringToPlane(args.planes.front());
                }
            }
        }


        std::string ofxPlaneStr = MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(plane);
        if (std::find(args.planes.begin(), args.planes.end(), ofxPlaneStr) == args.planes.end()) {
            setPersistentMessage(Message::eMessageError, "", "Host did not ask to render requested image plane");
            throwSuiteStatusException(kOfxStatFailed);
        }

        *dstImage = _dstClip->fetchImagePlane( args.time, args.renderView, ofxPlaneStr.c_str() );
        if (_srcClip && _srcClip->isConnected()) {
            *srcImage = _srcClip->fetchImagePlane( args.time, args.renderView, ofxPlaneStr.c_str() );
        }
    }
}


template<bool isPremult>
const Image*
PremultPlugin<isPremult>::fetchPremultChannelImage(const RenderArguments &args, int *channelIndex, bool *fillWith1IfNoImage)
{
    *channelIndex = -1;
    *fillWith1IfNoImage = false;
    const Image* srcImage = 0;
    if (_srcClip && _srcClip->isConnected()) {
        if (gIsMultiplanar) {
            MultiPlane::ImagePlaneDesc srcPlane;

            OFX::Clip* clip = 0;
            MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(args.time, _premult->getName(), &clip, &srcPlane, channelIndex);
            if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
                setPersistentMessage(Message::eMessageError, "", kMessageMissingChannels);
                throwSuiteStatusException(kOfxStatFailed);
            } else if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant1) {
                *fillWith1IfNoImage = true;
            } else if (stat == MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane) {
                srcImage = _srcClip->fetchImagePlane( args.time, args.renderView, MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(srcPlane).c_str() );
            }
            if (!srcImage || *channelIndex < 0 || *channelIndex >= srcImage->getPixelComponentCount() ) {
                delete srcImage;

                return NULL;
            }
        } else {
            // the premult channel is read from the source image (see setupAndProcess()),
            // but the channel index must still be set, else premultPix[-1] would be read
            if ( !getPremultChannelNonMultiplanar(args.time, channelIndex, fillWith1IfNoImage) ) {
                setPersistentMessage(Message::eMessageError, "", "Only the channels of the color plane can be used on this host");
                throwSuiteStatusException(kOfxStatFailed);
            }
        }
    }
    return srcImage;
}

// Without multiplane support, getPlaneNeeded() cannot be used (the choice params are not
// managed by MultiPlaneEffect): get the channel of the color plane from the premult choice.
// Sets channelIndex to the RGBA channel index (0-3), or to -1 for the constant 0 or 1
// (fillWith1 is set to true for the constant 1).
// Returns false if the selected channel is not in the color plane.
template<bool isPremult>
bool
PremultPlugin<isPremult>::getPremultChannelNonMultiplanar(double time, int *channelIndex, bool *fillWith1)
{
    assert(!gIsMultiplanar);
    *channelIndex = -1;
    *fillWith1 = false;
    int choice = _premult->getValueAtTime(time);
    std::string option;
    if ( (0 <= choice) && ( choice < _premult->getNOptions() ) ) {
        _premult->getOption(choice, option);
    }
    if (option == kMultiPlaneChannelParamOption0) {
        // constant 0
    } else if (option == kMultiPlaneChannelParamOption1) {
        *fillWith1 = true;
    } else if ( (0 <= choice) && (choice < 4) ) {
        // the first 4 options are the R, G, B, A channels of the color plane
        // (see MultiPlane::Factory::describeInContextAddPlaneChannelChoice)
        *channelIndex = choice;
    } else {
        return false;
    }

    return true;
}

template<bool isPremult>
OfxStatus
PremultPlugin<isPremult>::getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents)
{
    if (!gIsMultiplanar) {
        // the multiplane params are not defined, and getPlaneNeeded() cannot be used
        return kOfxStatReplyDefault;
    }

    // Request the premult channel plane on the source clip
    std::string premultChannelOfxPlane;
    {
        MultiPlane::ImagePlaneDesc premultPlane;
        int channelIndex = -1;
        OFX::Clip* clip = 0;
        MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(args.time, _premult->getName(), &clip, &premultPlane, &channelIndex);
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
            // the render's error, as soon as the layer goes missing: a host may render nothing once this action
            // fails (Natron takes its default planes and calls the render, which posts it again)
            setPersistentMessage(Message::eMessageError, "", kMessageMissingChannels);
            return kOfxStatFailed;
        } else if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane) {
            premultChannelOfxPlane = MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(premultPlane);
            clipComponents.addClipPlane(*_srcClip, premultChannelOfxPlane);
        }
    }

    // Request the input plane on both the source and dst clip
    {
        MultiPlane::ImagePlaneDesc rgbPlane;
        int channelIndex = -1;
        OFX::Clip* clip = 0;
        MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(args.time, _inputPlane->getName(), &clip, &rgbPlane, &channelIndex);
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
            setPersistentMessage(Message::eMessageError, "", kMessageMissingChannels);
            return kOfxStatFailed;
        } else if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedPlane) {
            std::string ofxDstPlane = MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(rgbPlane);
            if (ofxDstPlane != premultChannelOfxPlane) {
                clipComponents.addClipPlane(*_srcClip, ofxDstPlane);
            }
            clipComponents.addClipPlane(*_dstClip, ofxDstPlane);
        }
    }
    
    // Specify the pass-through clip
    clipComponents.setPassThroughClip(_srcClip, args.time, args.view);
    return kOfxStatOK;
}


/* set up and run a processor */
template<bool isPremult>
void
PremultPlugin<isPremult>::setupAndProcess(PremultBase &processor,
                                          const RenderArguments &args,
                                          const Image* src, Image* dst)
{
    // get a dst image

    BitDepthEnum dstBitDepth    = dst->getPixelDepth();
    PixelComponentEnum dstComponents  = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         (!gIsMultiplanar && dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif

    // fetch main input image

    int premultChannelIndex;
    bool premultWith1IfNoImage = false;

    // When non multiplanar, the premult channel image is the same as the source image, so it will be NULL so we don't have 2
    // auto-ptr pointing to it.
    const Image* premultChannelImage = 0;
    premultChannelImage = fetchPremultChannelImage(args, &premultChannelIndex, &premultWith1IfNoImage);
    auto_ptr<const Image> premultChanImg(premultChannelImage);



    // make sure bit depths are sane
    if ( src ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (!gIsMultiplanar && srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    bool processR, processG, processB, processA;
    _processR->getValueAtTime(args.time, processR);
    _processG->getValueAtTime(args.time, processG);
    _processB->getValueAtTime(args.time, processB);
    _processA->getValueAtTime(args.time, processA);


    processor.setValues(processR, processG, processB, processA);

    // set the images
    processor.setDstImg( dst );
    processor.setSrcImg( src );
    const Image* premultImg = premultChanImg.get();
    if (!gIsMultiplanar) {
        // the premult channel is read from the source image, at the RGBA channel index
        // given by fetchPremultChannelImage(): adapt it to the source components
        premultImg = NULL;
        if (src && (premultChannelIndex >= 0) ) {
            int srcNComps = src->getPixelComponentCount();
            if (srcNComps == 1) {
                // Alpha image: only A is available
                premultChannelIndex = (premultChannelIndex == 3) ? 0 : -1;
            } else if (premultChannelIndex >= srcNComps) {
                // A in an image without alpha (RGB): it is opaque
                premultChannelIndex = -1;
                premultWith1IfNoImage = true;
            }
            if (premultChannelIndex >= 0) {
                premultImg = src;
            }
        }
    }
    const bool invert = _invert->getValueAtTime(args.time);
    if (invert && !premultImg) {
        // a constant (0, 1, or the opaque alpha of an image without alpha): 1 - constant
        premultChannelIndex = -1;
        premultWith1IfNoImage = !premultWith1IfNoImage;
    }
    processor.setInvert(invert);
    // the constants (0 and 1) are in [0, 1]: clamping only changes the premult channel image
    processor.setClampAlpha( _clampAlpha && _clampAlpha->getValueAtTime(args.time) );
    processor.setPremultRule(_premultRule);
    processor.setPremultChannelImg(premultImg, premultChannelIndex, premultWith1IfNoImage);
    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // >::setupAndProcess

// the overridden render function
template<bool isPremult>
void
PremultPlugin<isPremult>::render(const RenderArguments &args)
{
    // the error of a previous render: this render sets it again if it still holds
    clearPersistentMessage();
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    // do the rendering
    if ( !_srcClip || !_srcClip->isConnected() ) {
        // get a dst image
        const Image* srcImage;
        Image* dstImage;
        fetchSourceAndOutputImage(args, &srcImage, &dstImage);
        assert(!srcImage);
        auto_ptr<Image> dst(dstImage);
        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }

        fillBlack( *this, args.renderWindow, args.renderScale, dst.get() );
    } else if (_srcClip->getPreMultiplication() == eImageOpaque) {
        // Opaque images can have alpha set to anything, but it should always be considered 1

        const Image* srcImage;
        Image* dstImage;
        fetchSourceAndOutputImage(args, &srcImage, &dstImage);

        // fetch main input image
        auto_ptr<const Image> src(srcImage);
        // get a dst image
        auto_ptr<Image> dst(dstImage);
        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        if ( !src.get() ) {
            setPersistentMessage(Message::eMessageError, "", "Could not fetch source image");
            throwSuiteStatusException(kOfxStatFailed);
        }

        copyPixelsOpaque( *this, args.renderWindow, args.renderScale, src.get(), dst.get() );
    } else {

        const Image* srcImage;
        Image* dstImage;
        fetchSourceAndOutputImage(args, &srcImage, &dstImage);

        auto_ptr<Image> dst(dstImage);
        auto_ptr<const Image> src(srcImage);

        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }

        int dstNComps = dst->getPixelComponentCount();


        auto_ptr<PremultBase> proc;
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            switch (dstNComps) {
                case 1:
                    proc.reset(new ImagePremulter<unsigned char, 1, 255, isPremult>(*this));
                    break;
                case 2:
                    proc.reset(new ImagePremulter<unsigned char, 2, 255, isPremult>(*this));
                    break;
                case 3:
                    proc.reset(new ImagePremulter<unsigned char, 3, 255, isPremult>(*this));
                    break;
                case 4:
                    proc.reset(new ImagePremulter<unsigned char, 4, 255, isPremult>(*this));
                    break;
                default:
                    break;
            }
            break;
        }

        case eBitDepthUShort: {
            switch (dstNComps) {
                case 1:
                    proc.reset(new ImagePremulter<unsigned short, 1, 65535, isPremult>(*this));
                    break;
                case 2:
                    proc.reset(new ImagePremulter<unsigned short, 2, 65535, isPremult>(*this));
                    break;
                case 3:
                    proc.reset(new ImagePremulter<unsigned short, 3, 65535, isPremult>(*this));
                    break;
                case 4:
                    proc.reset(new ImagePremulter<unsigned short, 4, 65535, isPremult>(*this));
                    break;
                default:
                    break;
            }
            break;
        }

        case eBitDepthFloat: {
            switch (dstNComps) {
                case 1:
                    proc.reset(new ImagePremulter<float, 1, 1, isPremult>(*this));
                    break;
                case 2:
                    proc.reset(new ImagePremulter<float, 2, 1, isPremult>(*this));
                    break;
                case 3:
                    proc.reset(new ImagePremulter<float, 3, 1, isPremult>(*this));
                    break;
                case 4:
                    proc.reset(new ImagePremulter<float, 4, 1, isPremult>(*this));
                    break;
                default:
                    break;
            }
            break;
        }
        default:
            break;
        }
        if (!proc.get()) {
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
        setupAndProcess(*proc, args, src.get(), dst.get());
    }
} // >::render

template<bool isPremult>
bool
PremultPlugin<isPremult>::isIdentity(const IsIdentityArguments &args,
                                     Clip * &identityClip,
                                     double & /*identityTime*/
                                     , int& /*view*/, std::string& /*plane*/)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return false;
    }
    if (isPremult) {
        if (_srcClip->getPreMultiplication() != eImagePreMultiplied) {
            // input is UnPremult, output is Premult: no identity
            return false;
        }
    } else {
        if (_srcClip->getPreMultiplication() != eImageUnPreMultiplied) {
            // input is Premult, output is UnPremult: no identity
            return false;
        }
    }
    bool processR, processG, processB, processA;
    _processR->getValueAtTime(args.time, processR);
    _processG->getValueAtTime(args.time, processG);
    _processB->getValueAtTime(args.time, processB);
    _processA->getValueAtTime(args.time, processA);

    bool premultByOne;
    if (gIsMultiplanar) {
        MultiPlane::ImagePlaneDesc premultPlane;
        OFX::Clip* clip = 0;
        int premultChanIndex;
        MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(args.time, _premult->getName(), &clip, &premultPlane, &premultChanIndex);
        const bool invert = _invert->getValueAtTime(args.time);
        // with invert, the constant 0 is used as 1
        premultByOne = (stat == (invert ? MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant0 :
                                 MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant1) );
    } else {
        // getPlaneNeeded() can only be used when multiplanar
        int premultChanIndex;
        bool fillWith1;
        if ( !getPremultChannelNonMultiplanar(args.time, &premultChanIndex, &fillWith1) ) {
            // channel not available: render reports the error
            return false;
        }
        const bool invert = _invert->getValueAtTime(args.time);
        // with invert, the constant 0 is used as 1
        premultByOne = invert ? (premultChanIndex < 0 && !fillWith1) : fillWith1;
    }
    if ( premultByOne || (!processR && !processG && !processB && !processA) ) {
        // no processing: identity
        identityClip = _srcClip;

        return true;
    } else {
        // data is changed: no identity
        return false;
    }
}

/* Override the clip preferences */
template<bool isPremult>
void
PremultPlugin<isPremult>::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // Whatever the input is or the processed channels are, set the output premiltiplication.
    // This allows setting the output premult without changing the image data.
    clipPreferences.setOutputPremultiplication(isPremult ? eImagePreMultiplied : eImageUnPreMultiplied);

    // Refresh the plane channels selectors
    MultiPlaneEffect::getClipPreferences(clipPreferences);

    // Source and Output support only RGBA: the host converts RGB and Alpha inputs ("it must map the clip to RGBA
    // in a manner that is transparent to the plugin. Similarly for any other component types that the plugin
    // does not support on an input", ofxClipPreferences.rst). MultiPlaneEffect::getClipPreferences()
    // (SupportExt/ofxsMultiPlane.cpp) sets only the Output, to the components of the selected plane (RGB for a
    // 3-channel plane), and only in the general context, where "all input clips may be remapped, as can the
    // output clip" (ofxClipPreferences.rst): undo it there with RGBA, the only supported type (Source too,
    // which a host gives RGBA anyway). In the filter context, Output always has Source's components, and neither
    // can be remapped.
    if (getContext() == eContextGeneral) {
        clipPreferences.setClipComponents(*_srcClip, ePixelComponentRGBA);
        clipPreferences.setClipComponents(*_dstClip, ePixelComponentRGBA);
    }
}

static std::string
premultString(PreMultiplicationEnum e)
{
    switch (e) {
    case eImageOpaque:

        return "Opaque";
    case eImagePreMultiplied:

        return "PreMultiplied";
    case eImageUnPreMultiplied:

        return "UnPreMultiplied";
    }

    return "Unknown";
}

template<bool isPremult>
void
PremultPlugin<isPremult>::changedParam(const InstanceChangedArgs &args,
                                       const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    if ( (paramName == kParamClipInfo) && _srcClip && (args.reason == eChangeUserEdit) ) {
        std::string msg;
        msg += "Input; ";
        if (!_srcClip || !_srcClip->isConnected()) {
            msg += "N/A";
        } else {
            msg += premultString( _srcClip->getPreMultiplication() );
        }
        msg += "\n";
        msg += "Output: ";
        if (!_dstClip) {
            msg += "N/A";
        } else {
            msg += premultString( _dstClip->getPreMultiplication() );
        }
        msg += "\n";
        sendMessage(Message::eMessageMessage, "", msg);
        //} else if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        //    _premultChanged->setValue(true);
    } else {
        MultiPlaneEffect::changedParam(args, paramName);
    }
}

template<bool isPremult>
void
PremultPlugin<isPremult>::changedClip(const InstanceChangedArgs & args,
                                      const std::string & clipName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h):
    // connecting another input may fix it
    clearPersistentMessage();
    // It is very dangerous to set this from the input premult, which is sometimes wrong.
    // If the user wants to premult/unpremul, the default should always be to premult/unpremult,
    // so the process and premult params are not set from the input premultiplication state.
    MultiPlaneEffect::changedClip(args, clipName);
} // >::changedClip

//mDeclarePluginFactory(PremultPluginFactory, {ofxsThreadSuiteCheck();}, {});

// one factory class per plug-in and major version (the entry points are per class, as in
// mDeclarePluginFactoryVersioned)
template<bool isPremult, unsigned int majorVersion>
class PremultPluginFactory
    : public PluginFactoryHelper<PremultPluginFactory<isPremult, majorVersion> >
{
public:
    PremultPluginFactory(const std::string& id,
                         unsigned int verMin) : PluginFactoryHelper<PremultPluginFactory<isPremult, majorVersion> >(id, majorVersion, verMin) {}

    virtual void load() OVERRIDE FINAL {ofxsThreadSuiteCheck();}
    //virtual void unload() OVERRIDE FINAL {};
    virtual void describe(ImageEffectDescriptor &desc) OVERRIDE FINAL;
    virtual void describeInContext(ImageEffectDescriptor &desc, ContextEnum context) OVERRIDE FINAL;
    virtual ImageEffect* createInstance(OfxImageEffectHandle handle, ContextEnum context) OVERRIDE FINAL;
};


template<bool isPremult, unsigned int majorVersion>
void
PremultPluginFactory<isPremult, majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    if (isPremult) {
        desc.setIsObsolete(majorVersion < kPluginPremultVersionMajor);
        desc.setLabel(kPluginPremultName);
        desc.setPluginGrouping(kPluginPremultGrouping);
        desc.setPluginDescription(kPluginPremultDescription);
    } else {
        desc.setIsObsolete(majorVersion < kPluginUnpremultVersionMajor);
        desc.setLabel(kPluginUnpremultName);
        desc.setPluginGrouping(kPluginUnpremultGrouping);
        desc.setPluginDescription( (majorVersion >= kVersionUnpremultReference) ?
                                   kPluginUnpremultDescription kPluginUnpremultDescriptionRule :
                                   kPluginUnpremultDescription );
    }

    // add the supported contexts
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    // add supported pixel depths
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
#if !defined(OFX_EXTENSIONS_NATRON) || !defined(OFX_EXTENSIONS_NUKE)
    gIsMultiplanar = false; // isMultiPlanar and the plane suite are Nuke extensions
#else
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
    desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelPassThroughNonRenderedPlanes);
    // optional=true: fetchSuite() returns NULL instead of throwing when the host lacks the suite.
    // The host must also be multi-planar (kFnOfxImageEffectPropMultiPlanar), as Shuffle checks:
    // SupportExt's MultiPlane parameters need it.
    gIsMultiplanar = ( getImageEffectHostDescription()->isMultiPlanar &&
                       getImageEffectHostDescription()->supportsDynamicChoices &&
                       fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true) );
    desc.setIsMultiPlanar(gIsMultiplanar);
#endif
}

template<bool isPremult, unsigned int majorVersion>
void
PremultPluginFactory<isPremult, majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                   ContextEnum /*context*/)
{
    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    // RGBA only: (un)premultiplying needs an alpha channel; the host converts RGB and Alpha inputs.
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");
    const std::string premultString = isPremult ? "Multiply " : "Divide ";

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessR);
        param->setLabel(kParamProcessRLabel);
        param->setHint(premultString + kParamProcessRHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessG);
        param->setLabel(kParamProcessGLabel);
        param->setHint(premultString + kParamProcessGHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessB);
        param->setLabel(kParamProcessBLabel);
        param->setHint(premultString + kParamProcessBHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessA);
        param->setLabel(kParamProcessALabel);
        param->setHint(premultString + kParamProcessAHint);
        param->setDefault(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }



    if (gIsMultiplanar) {

        // keeps a missing option (keepMissingOption), a loaded one too
        ChoiceParamDescriptor* planeParam = MultiPlane::Factory::describeInContextAddPlaneChoice(desc, page, kParamInputPlane, kParamInputPlaneLabel, kParamInputPlaneHint,
                                                                                                 /*keepsMissingOption=*/ true);
        planeParam->setLayoutHint(eLayoutHintNoNewLine);
    }

    std::vector<std::string> clips(1);
    clips[0] = kOfxImageEffectSimpleSourceClipName;
    ChoiceParamDescriptor* param;
#ifdef OFX_EXTENSIONS_NUKE
    if ( gIsMultiplanar ||
         ( getImageEffectHostDescription()->isMultiPlanar && fetchSuite(kFnOfxImageEffectPlaneSuite, 1, true) ) ) {
        // fetched with keepMissingOption if gIsMultiplanar: keeps a missing option, a loaded one too
        param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clips, kParamPremultChannel, kParamPremultChannelLabel, kParamPremultChannelHint,
                                                                            /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                            /*keepsMissingOption=*/ gIsMultiplanar);
    } else
#endif
    {
        // not a multi-plane host (e.g. OFX 1.4): describeInContextAddPlaneChannelChoice()
        // throws, so define the same menu with the colour plane channels (R, G, B, A, 0, 1)
        param = desc.defineChoiceParam(kParamPremultChannel);
        param->setLabel(kParamPremultChannelLabel);
        desc.addClipPreferencesSlaveParam(*param);
        param->setHint(kParamPremultChannelHint);
        param->setAnimates(false);
        MultiPlane::Factory::addInputChannelOptionsRGBA(param, clips, true /*addConstants*/, true /*onlyColorPlane*/);
        if (page) {
            page->addChild(*param);
        }
    }
    param->setDefault(3);

    if (gIsMultiplanar) {
        MultiPlane::Factory::describeInContextAddAllPlanesOutputCheckbox(desc, page);
    }



    {
        PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamClipInfo);
        param->setLabel(kParamClipInfoLabel);
        param->setHint(kParamClipInfoHint);
        if (page) {
            page->addChild(*param);
        }
    }

    // this parameter is left for backward-compatibility reasons, but it is never used
    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);

    // invert (last: added in version 2.1, issue #295; off, so that existing projects render the same)
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamInvert);
        param->setLabel(kParamInvertLabel);
        param->setHint(kParamInvertHint);
        param->setDefault(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    // clamp alpha (Premult only)
    if (isPremult) {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamClampAlpha);
        param->setLabel(kParamClampAlphaLabel);
        param->setHint(kParamClampAlphaHint);
        param->setDefault(majorVersion >= kVersionClampAlphaOn);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
} // >::describeInContext

template<bool isPremult, unsigned int majorVersion>
ImageEffect*
PremultPluginFactory<isPremult, majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                ContextEnum /*context*/)
{
    return new PremultPlugin<isPremult>(handle, majorVersion);
}

static PremultPluginFactory<true, kPluginPremultVersionMajor> pPremult(kPluginPremultIdentifier, kPluginPremultVersionMinor);
static PremultPluginFactory<true, 2> pPremult_v2(kPluginPremultIdentifier, kPluginPremultVersionMinorV2);
static PremultPluginFactory<false, kPluginUnpremultVersionMajor> pUnpremult(kPluginUnpremultIdentifier, kPluginUnpremultVersionMinor);
static PremultPluginFactory<false, 2> pUnpremult_v2(kPluginUnpremultIdentifier, kPluginUnpremultVersionMinorV2);
mRegisterPluginFactoryInstance(pPremult)
mRegisterPluginFactoryInstance(pPremult_v2)
mRegisterPluginFactoryInstance(pUnpremult)
mRegisterPluginFactoryInstance(pUnpremult_v2)

OFXS_NAMESPACE_ANONYMOUS_EXIT
