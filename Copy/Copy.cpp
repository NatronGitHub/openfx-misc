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
 * OFX Copy plugin: copy channels from A into B.
 */

#include <algorithm>
#include <bitset>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <limits>
#include <memory>
#include <type_traits>

#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsMacros.h"
#include "ofxsParamHelpers.h"
#include "ofxsMultiPlane.h"
#include "ofxsMaskFromInput.h"
#include "ofxsThreadSuite.h"
#include "ofxsTime.h"

using namespace OFX;
using MultiPlane::ImagePlaneDesc;
using MultiPlane::getColorPlaneString;
using MultiPlane::getInjectPlaneString;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "CopyOFX"
#define kPluginGrouping "Channel"
#define kPluginDescription \
    "Copy channels from A into B: the output is B, with the channels that the Copy/To pairs and Layer Copy name " \
    "replaced by those of A.\n" \
    "Each Copy channel of A goes into the output channel at its right (To); a later pair wins over an earlier one, " \
    "and the pairs win over Layer Copy. A Copy channel of None (0) writes 0. A channel that A does not have leaves " \
    "the output channel as B has it when it is the same channel (and (Un)premult is off); otherwise the render " \
    "fails.\n" \
    "When A is not connected, the channels are read from B (copying a channel into itself then changes nothing). " \
    "When B is not connected, B is black, with red, green and blue only.\n" \
    "Where the Mask is white (or where the Mask From B channel is 1), the output is the copy; where it is black, " \
    "it is B. Mix dissolves between B (0) and the copy (1).\n" \
    "On hosts that support multiple layers (Natron), the Copy and To channels can be in any layer of A and B, " \
    "and (Un)premult and Mask From B in any layer of B; Layer Copy Layer copies another whole layer, Inject " \
    "writes the mask into the mask layer (when there is a mask), and the host's channel selector of the Mask " \
    "input picks the mask channel. On other hosts, Copy reads and writes the color layer only."
#define kPluginIdentifier "net.sf.openfx.CopyPlugin"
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

#define kClipB "B"
#define kClipBHint "The main input: the output is B, with the channels copied from A."
#define kClipA "A"
#define kClipAHint "The input that the channels are copied from. When it is not connected, they are read from B."
#define kClipMask "Mask"

#define kParamFrom "from"
#define kParamFromLabel "Copy"
#define kParamFromHint "The channel of A that is written to the output channel named on the same line (To). None (0 on hosts with " \
    "multiple layers) writes 0; on hosts with multiple layers, 1 writes 1."
#define kParamTo "to"
#define kParamToLabel "To"
#define kParamToHint "Put the channel at its left (Copy) into this output channel. None (0 or 1 on hosts with " \
    "multiple layers) copies nothing. If B no longer has the layer of this channel, nothing is copied either: the host " \
    "can't yet create a layer from this menu."
#define kParamChannelOptionNone "None", "No channel.", "none"
#define kParamChannelOptionR "R", "The red channel.", "r"
#define kParamChannelOptionG "G", "The green channel.", "g"
#define kParamChannelOptionB "B", "The blue channel.", "b"
#define kParamChannelOptionA "A", "The alpha channel.", "a"
// None, then the channels in RGBA order: a channel option c > 0 is the RGBA index c - 1
enum ChannelEnum
{
    eChannelNone = 0,
    eChannelR,
    eChannelG,
    eChannelB,
    eChannelA,
};
static constexpr int kChannelPairs = 4;

#define kParamLayerCopy "layerCopy"
#define kParamLayerCopyLabel "Layer Copy"
#define kParamLayerCopyHint "The channels of the color layer copied from A to B, for those that A has; the others keep the " \
    "values of B: RGBA copies all the color channels that A has."
#define kParamLayerCopyOptionNone "None", "Copy no channel.", "none"
#define kParamLayerCopyOptionRGB "RGB", "Copy the red, green and blue channels.", "rgb"
#define kParamLayerCopyOptionRGBA "RGBA", "Copy the red, green, blue and alpha channels.", "rgba"
#define kParamLayerCopyOptionAlpha "Alpha", "Copy the alpha channel.", "alpha"
enum LayerCopyEnum
{
    eLayerCopyNone = 0,
    eLayerCopyRGB,
    eLayerCopyRGBA,
    eLayerCopyAlpha,
};

// with the multiplane suites only
#define kParamLayerCopyLayer "layerCopyLayer"
#define kParamLayerCopyLayerLabel "Layer Copy Layer"
#define kParamLayerCopyLayerHint "Also copy all the channels of this layer from A to B, if A has it (on hosts that " \
    "support multiple layers)."

#define kParamBBox "bbox"
#define kParamBBoxLabel "Bounding Box"
#define kParamBBoxHint "The output bounding box. When set to one of the inputs, what is read from the other input " \
    "outside that box is clipped."
#define kParamBBoxOptionUnion "Union", "The union of the bounding boxes of B and A.", "union"
#define kParamBBoxOptionB "B", "The bounding box of B (empty when B is not connected).", "b"
#define kParamBBoxOptionA "A", "The bounding box of A (that of B when A is not connected).", "a"
enum BBoxEnum
{
    eBBoxUnion = 0,
    eBBoxB,
    eBBoxA,
};

#define kParamMetadataFrom "metadataFrom"
#define kParamMetadataFromLabel "Metadata From"
#define kParamMetadataFromHint "The input whose frame rate and premultiplication state the output gets. All: A's when " \
    "A is connected, else B's. An RGB output is opaque. When the Metadata From input is opaque and the alpha is " \
    "copied, the output is unpremultiplied."
#define kParamRangeFrom "rangeFrom"
#define kParamRangeFromLabel "Range From"
#define kParamRangeFromHint "The input whose frame range the output gets. All: the union of the frame ranges of B and " \
    "A. An input that is not connected doesn't count: when the chosen inputs are not connected, the union of the " \
    "frame ranges of the connected inputs among B and A (the Mask never counts), and with neither connected, the host " \
    "decides."
#define kParamInputOptionB "B", "Input B.", "b"
#define kParamInputOptionA "A", "Input A.", "a"
#define kParamInputOptionAll "All", "Both inputs.", "all"
enum InputEnum
{
    eInputB = 0,
    eInputA,
    eInputAll,
};

#define kParamMaskChannelInput "maskChannelInput"
#define kParamMaskChannelInputLabel "Mask From B"
#define kParamMaskChannelInputHint "When not None, this channel of B is the mask, instead of the Mask input (any layer " \
    "of B on hosts with multiple layers, else the color layer)."

#define kParamUnpremult "unpremult"
#define kParamUnpremultLabel "(Un)premult"
#define kParamUnpremultHint "When not None, divide B by this channel of B (1 minus it with Invert) before copying, " \
    "and multiply the copied channels by the same value afterwards: the channels copied from A are multiplied by it. " \
    "Where that value is 0 or less, the copied channels are 0; where it is 1 or more, or not a number, they are " \
    "copied as they are. This channel itself is not copied. Any layer of B on hosts with multiple layers, else " \
    "the color layer."
#define kParamUnpremultInvertHint "Use 1 minus the (Un)premult channel."

#define kErrorMissingChannel "Missing input channel"
#define kErrorUnpremultChannel "Non-existent channel used for unpremult"
#define kErrorMaskChannel "Non-existent channel used for mask"

// with the multiplane suites (OFX_EXTENSIONS_NUKE): V1, hard-coded layers; V2, any layer (dynamic choices)
static bool gIsMultiPlanar = false;
static bool gIsMultiPlanarV2 = false;

// The RGBA channels (bit c for RGBA index c) that an image with these components has.
std::bitset<4>
channelsOf(PixelComponentEnum components)
{
    switch (components) {
    case ePixelComponentRGBA:
        return std::bitset<4>(0xF);
    case ePixelComponentRGB:
        return std::bitset<4>(0x7);
    case ePixelComponentAlpha:
        return std::bitset<4>(0x8);
    default:
        return std::bitset<4>();
    }
}

// The components of a set of RGBA channels: Alpha, RGB or RGBA (with the missing channels at 0).
PixelComponentEnum
componentsOf(std::bitset<4> channels)
{
    if ( channels.none() ) {
        return ePixelComponentNone;
    }
    if (channels == std::bitset<4>(0x8)) {
        return ePixelComponentAlpha;
    }

    return channels[3] ? ePixelComponentRGBA : ePixelComponentRGB;
}

// A channel: of the color layer (RGBA index), or of another layer (its OFX plane string and the channel index).
struct ChannelRef
{
    enum KindEnum
    {
        eKindNone = 0, // no channel (a To of None)
        eKindZero, // the constant 0 (a Copy of None)
        eKindOne, // the constant 1
        eKindChannel,
    };
    KindEnum kind = eKindNone;
    std::string plane; // the OFX plane string (getColorPlaneString() for the color layer, empty for a layer that no input has)
    int index = 0; // the RGBA index in the color layer, else the index in the layer

    bool isChannel() const { return kind == eKindChannel; }

    bool operator==(const ChannelRef& o) const
    {
        return (kind == o.kind) && ( (kind != eKindChannel) || ( (plane == o.plane) && (index == o.index) ) );
    }

    static ChannelRef color(int c)
    {
        ChannelRef r;
        r.kind = eKindChannel;
        r.plane = getColorPlaneString();
        r.index = c;

        return r;
    }
};

// What the render copies, at one time.
struct CopySettings
{
    ChannelRef from[kChannelPairs];
    ChannelRef to[kChannelPairs];
    std::bitset<4> layer; // the Layer Copy channels of the color layer
    std::string layerPlane; // the Layer Copy Layer (an OFX plane string), or empty
    bool inject = false;
    ChannelRef unpremult; // the (Un)premult channel of B, or none
    bool premult = false; // unpremult.isChannel()
    bool premultInvert = false;
    ChannelRef maskFromB; // the Mask From B channel, or none
    bool maskInvert = false;
    bool maskFringe = false;
    double mix = 1.;
};

// What an output channel gets, before the mask and mix.
struct ChannelPlan
{
    enum KindEnum
    {
        eKindB = 0, // B's (the channel is left as it is)
        eKindConstant, // a constant, times the (un)premult weight
        eKindA, // a channel of A, times the (un)premult weight
        eKindBOther, // another channel of B (A is not connected): 0 where the (un)premult weight is 0
        eKindInject, // the mask, as it is
    };
    KindEnum kind = eKindB;
    float constant = 0.f;
    ChannelRef source; // eKindA, eKindBOther
};

// The pixels of one output layer: what each component gets.
struct ComponentSource
{
    ChannelPlan::KindEnum kind = ChannelPlan::eKindB;
    float constant = 0.f;
    const Image* img = nullptr; // eKindA, eKindBOther
    int index = -1; // in img
};

class CopyProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_bImg = nullptr; // B's image of the layer, or nullptr (0)
    int _bIndex[4] = {-1, -1, -1, -1}; // the index in _bImg of each output component, or -1 (0)
    ComponentSource _sources[4];
    int _nComponents = 0;
    const Image *_weightImg = nullptr; // B's layer of the (un)premult channel, for the weight
    int _weightIndex = -1;
    const Image *_maskImg = nullptr; // the Mask input, or B's layer of the Mask From B channel
    int _maskIndex = -1; // the index in _maskImg, or -1 (no mask)
    CopySettings _settings;

public:
    CopyProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
    {
    }

    void setB(const Image* img, const int index[4])
    {
        _bImg = img;
        std::copy(index, index + 4, _bIndex);
    }

    void setSources(const ComponentSource sources[4], int n)
    {
        std::copy(sources, sources + 4, _sources);
        _nComponents = n;
    }

    void setWeight(const Image* img, int index)
    {
        _weightImg = img;
        _weightIndex = index;
    }

    // index -1: no mask; else the mask is component index of img, 0 where img is null (outside its RoD)
    void setMask(const Image* img, int index)
    {
        _maskImg = img;
        _maskIndex = index;
    }

    void setValues(const CopySettings& settings) { _settings = settings; }
};

template <class PIX, int nComponents, int maxValue>
class CopyProcessor
    : public CopyProcessorBase
{
public:
    CopyProcessor(ImageEffect &instance)
        : CopyProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(_nComponents == nComponents);
        const CopySettings& s = _settings;
        const float mix = (float)(std::max)( 0., (std::min)(s.mix, 1.) ); // also NaN gives 0
        const auto read = [](const Image* img, int index, int x, int y) -> float {
            if ( !img || (index < 0) ) {
                return 0.f;
            }
            const PIX* pix = (const PIX *) img->getPixelAddress(x, y);

            return pix ? (float)pix[index] : 0.f; // 0 outside its RoD
        };

        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                // the (Un)premult weight, by the reference rule (ofxsPremultReferenceFactor): the premult channel b
                // of B (1 - b with Invert), 0 where it is 0 or less, 1 where it is 1 or more or NaN
                const float w = s.premult ?
                                ofxsPremultReferenceFactor(read(_weightImg, _weightIndex, x, y) / maxValue, s.premultInvert) :
                                1.f;
                // the mask: as it is (Inject); the weight of the copy is that of the shared mask functions
                // (ofxsMaskMixWeight), on the raw mask (NaN gives 0), its product with Mix clamped to [0, 1]
                const bool masked = (_maskIndex >= 0);
                const float maskValue = masked ? read(_maskImg, _maskIndex, x, y) : 0.f;
                const float weight = masked ?
                                     ofxsMaskClampedWeight(clampToFloatRange(maskValue / maxValue), s.maskInvert, s.maskFringe,
                                                           mix, MaskClampEnum::eMaskClampWeight) :
                                     mix;

                PIX bPix[nComponents];
                float tmpPix[nComponents];
                for (int k = 0; k < nComponents; ++k) {
                    bPix[k] = (PIX)read(_bImg, _bIndex[k], x, y);
                    const ComponentSource& src = _sources[k];
                    switch (src.kind) {
                    case ChannelPlan::eKindB:
                    case ChannelPlan::eKindInject:
                        tmpPix[k] = bPix[k];
                        break;
                    case ChannelPlan::eKindConstant:
                        tmpPix[k] = src.constant * maxValue * w;
                        break;
                    case ChannelPlan::eKindA:
                        tmpPix[k] = read(src.img, src.index, x, y) * w;
                        break;
                    case ChannelPlan::eKindBOther:
                        // divided and multiplied by w: unchanged where w > 0
                        tmpPix[k] = (w > 0.f) ? read(src.img, src.index, x, y) : 0.f;
                        break;
                    }
                }
                // B where the weight is 0, the copy where it is 1
                ofxsMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, x, y, bPix, false, nullptr, weight, false, dstPix);
                for (int k = 0; k < nComponents; ++k) {
                    if (_sources[k].kind == ChannelPlan::eKindInject) {
                        dstPix[k] = (PIX)maskValue; // not mixed
                    }
                }

                dstPix += nComponents;
            }
        }
    } // multiThreadProcessImages
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class CopyPlugin
    : public MultiPlane::MultiPlaneEffect
{
public:
    /** @brief ctor */
    CopyPlugin(OfxImageEffectHandle handle)
        : MultiPlaneEffect(handle)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        _srcClipB = fetchClip(kClipB);
        _srcClipA = fetchClip(kClipA);
        _maskClip = fetchClip(kClipMask);
        assert(_dstClip && _srcClipB && _srcClipA && _maskClip);
        for (int i = 0; i < kChannelPairs; ++i) {
            _from[i] = fetchChoiceParam( std::string(kParamFrom) + std::to_string(i) );
            _to[i] = fetchChoiceParam( std::string(kParamTo) + std::to_string(i) );
        }
        _layerCopy = fetchChoiceParam(kParamLayerCopy);
        _bbox = fetchChoiceParam(kParamBBox);
        _metadataFrom = fetchChoiceParam(kParamMetadataFrom);
        _rangeFrom = fetchChoiceParam(kParamRangeFrom);
        _maskChannelInput = fetchChoiceParam(kParamMaskChannelInput);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        _unpremult = fetchChoiceParam(kParamUnpremult);
        _premultInvert = fetchBooleanParam(kParamPremultInvert);
        _mix = fetchDoubleParam(kParamMix);
        assert(_layerCopy && _bbox && _metadataFrom && _rangeFrom && _maskChannelInput && _maskInvert && _maskFringe &&
               _unpremult && _premultInvert && _mix);
        if (gIsMultiPlanar) {
            // the channel menus of the multiplane suites: Copy and Layer Copy Layer list A's channels and layers, To
            // B's and the layers created on the effect, Mask From B and (Un)premult None and B's channels. Each menu
            // keeps its selected option when its input loses that layer (keepMissingOption), so that a Copy, Mask
            // From B or (Un)premult channel of a missing layer fails the render ("Missing input channel") and a To
            // channel of one copies nothing, rather than the host's default option (alpha) being used. With A
            // disconnected, a Copy channel is read from B, and fails only if B lacks it too (not SupportExt's
            // constant 0 for a disconnected clip: Copy doesn't use getPlaneNeeded()). Copy requests its layers itself
            // in getClipComponents().
            for (int i = 0; i < kChannelPairs; ++i) {
                FetchChoiceParamOptions from = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                from.dependsClips.push_back(_srcClipA);
                fetchDynamicMultiplaneChoiceParameter(_from[i]->getName(), from);
                FetchChoiceParamOptions to = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                to.addCreatedPlanes = true;
                to.dependsClips.push_back(_srcClipB);
                fetchDynamicMultiplaneChoiceParameter(_to[i]->getName(), to);
            }
            for (const ChoiceParam* param : {_maskChannelInput, _unpremult}) {
                FetchChoiceParamOptions b = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                b.addNoneOption = true;
                b.addConstantOptions = false;
                b.dependsClips.push_back(_srcClipB);
                fetchDynamicMultiplaneChoiceParameter(param->getName(), b);
            }
            FetchChoiceParamOptions layer = FetchChoiceParamOptions::createFetchChoiceParamOptionsForOutputPlane(/*keepMissingOption=*/ true);
            layer.isOutputPlaneChoice = false;
            layer.addNoneOption = true;
            layer.dependsClips.push_back(_srcClipA);
            fetchDynamicMultiplaneChoiceParameter(kParamLayerCopyLayer, layer);
            _layerCopyLayer = fetchChoiceParam(kParamLayerCopyLayer);
            onAllParametersFetched();
        }
        if ( paramExists(kMultiPlaneParamInject) ) {
            _inject = fetchBooleanParam(kMultiPlaneParamInject);
        }
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
#ifdef OFX_EXTENSIONS_NUKE
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
#endif

    template <class PIX, int nComponents, int maxValue>
    void renderPlane(const RenderArguments &args, const CopySettings& s, const std::string& plane, Image* dst);

    template <class PIX>
    void renderPlaneForDepth(const RenderArguments &args, const CopySettings& s, const std::string& plane, Image* dst);

    // The settings at time, or no value if a choice has an option that Copy doesn't know (a corrupt project). On
    // multiplane hosts, a value past the last option is a channel of a layer that no input has (getChannel()).
    std::optional<CopySettings> getSettings(double time) const;

    // What a channel choice is for: a Copy channel (of A), a To channel, or a channel of B (Mask From B, (Un)premult).
    enum class ChannelRole
    {
        eFrom, eTo, eB
    };
    // The channel selected in a choice for role.
    std::optional<ChannelRef> getChannel(ChoiceParam* param, ChannelRole role, double time) const;

    // Whether clip is connected and has this channel (B, when it is not connected, has black R, G and B).
    bool hasChannel(const Clip* clip, const ChannelRef& c) const;

    // Whether clip is connected and has this layer.
    bool hasPlane(const Clip* clip, const std::string& plane) const;

    // What output channel c (of the OFX plane string plane, RGBA index for the color layer) gets.
    ChannelPlan planChannel(const CopySettings& s, const ChannelRef& c) const;

    // The output layers that Copy writes besides the color layer (To, Layer Copy Layer, Inject).
    std::vector<std::string> otherOutputPlanes(const CopySettings& s) const;

    // Whether the output is B (but maybe its box): nothing written, or a mix of 0.
    bool outputIsB(const CopySettings& s) const;

    // The error of the render with these settings, or nullptr if there is none.
    const char* renderError(const CopySettings& s) const;

    // Clear the error of an earlier render once the settings at time render.
    void clearErrorIfFixed(double time);

    // Whether Inject writes the mask layer: Inject on, and a mask (the Mask input, or Mask From B).
    bool injects(const CopySettings& s) const;

    // The input that the metadata (frame rate, premultiplication) come from, or nullptr if it is not connected.
    Clip* metadataClip() const;

    // The output components (of the color layer), given the unmapped components of B and A.
    PixelComponentEnum outputComponents(const CopySettings& s) const;

    // The output bounding box (getRegionOfDefinition() and isIdentity()).
    OfxRectD outputRoD(double time) const;

    Clip *_dstClip = nullptr;
    Clip *_srcClipB = nullptr;
    Clip *_srcClipA = nullptr;
    Clip *_maskClip = nullptr;
    ChoiceParam* _from[kChannelPairs] = {};
    ChoiceParam* _to[kChannelPairs] = {};
    ChoiceParam* _layerCopy = nullptr;
    ChoiceParam* _layerCopyLayer = nullptr; // with the multiplane suites
    ChoiceParam* _bbox = nullptr;
    ChoiceParam* _metadataFrom = nullptr;
    ChoiceParam* _rangeFrom = nullptr;
    ChoiceParam* _maskChannelInput = nullptr;
    BooleanParam* _inject = nullptr; // with the multiplane suites and custom layers
    BooleanParam* _maskApply = nullptr;
    BooleanParam* _maskInvert = nullptr;
    BooleanParam* _maskFringe = nullptr;
    ChoiceParam* _unpremult = nullptr;
    BooleanParam* _premultInvert = nullptr;
    DoubleParam* _mix = nullptr;
};

// Appends to planes the layers created on the effect (the To menus list them) that it lacks.
void
addCreatedPlanes(const ImageEffect& effect,
                 std::vector<ImagePlaneDesc>& planes)
{
#ifdef OFX_EXTENSIONS_NATRON
    std::vector<std::string> created;
    effect.getExtraneousPlanesCreated(&created);
    for (const std::string& p : created) {
        if ( ImagePlaneDesc::isColorPlane(p) ) {
            continue; // the color layer, which Natron lists with the project's layers, is already there
        }
        const ImagePlaneDesc plane = ImagePlaneDesc::mapOFXPlaneStringToPlane(p);
        if ( plane && ( std::find(planes.begin(), planes.end(), plane) == planes.end() ) ) {
            planes.push_back(plane);
        }
    }
#else
    unused(effect);
    unused(planes);
#endif
}

// The layers that a channel option of the multiplane suites can name: those of getInputChannelPlanes() (the color
// layer, the hard-coded ones, those of the clips), then those created on the effect.
std::vector<ImagePlaneDesc>
candidatePlanes(const ImageEffect& effect,
                const std::vector<const Clip*>& clips)
{
    std::vector<ImagePlaneDesc> planes = MultiPlane::getInputChannelPlanes(clips);
    addCreatedPlanes(effect, planes);

    return planes;
}

// The layers that a menu depending on clip lists, where a kept option of a layer that the clip lost is missing: those
// of candidatePlanes({clip}) (the created ones only if withCreated), but on a host with dynamic choices, whose rebuilt
// menus list only the color layer of the hard-coded ones, without the hard-coded non-color layers (motion vectors,
// disparity) that the clip doesn't report.
std::vector<ImagePlaneDesc>
menuPlanes(const ImageEffect& effect,
           const Clip* clip,
           bool withCreated)
{
    std::vector<ImagePlaneDesc> planes = MultiPlane::getInputChannelPlanes({clip});
    if ( MultiPlane::hostHasDynamicChoices() ) {
        // getInputChannelPlanes() gives the color layer, then the hard-coded ones, then the clip's
        const std::size_t nHardCoded = ImagePlaneDesc::getHardCodedNonColorPlanes().size();
        assert(planes.size() >= 1 + nHardCoded);
        planes.erase( planes.begin() + 1, planes.begin() + 1 + static_cast<std::ptrdiff_t>(nHardCoded) );
    }
    if (withCreated) {
        addCreatedPlanes(effect, planes);
    }

    return planes;
}

std::optional<ChannelRef>
CopyPlugin::getChannel(ChoiceParam* param,
                       ChannelRole role,
                       double time) const
{
    const bool isFrom = (role == ChannelRole::eFrom);
    ChannelRef r;
    if (!gIsMultiPlanar) {
        const auto c = ofxsChoiceToEnum(param->getValueAtTime(time), eChannelA);
        if (!c) {
            return std::nullopt;
        }
        if (*c == eChannelNone) {
            r.kind = isFrom ? ChannelRef::eKindZero : ChannelRef::eKindNone;

            return r;
        }

        return ChannelRef::color(*c - 1);
    }
    const int index = param->getValueAtTime(time);
    if ( index >= param->getNOptions() ) {
        // the selected option is gone: a host that keeps the index when the menu loses the layer of the selected
        // channel (Natron before https://github.com/NatronGitHub/Natron/pull/3161). A To then copies nothing (B passes
        // through); a Copy, Mask From B or (Un)premult channel is a channel of a layer that no input has (an empty
        // plane string), and the render fails with "Missing input channel" (or the unpremult or mask error).
        if (role == ChannelRole::eTo) {
            r.kind = ChannelRef::eKindNone;
        } else {
            r.kind = ChannelRef::eKindChannel;
            r.index = 0;
        }

        return r;
    }
    const auto [option, byLabel] = MultiPlane::getSelectedOption(*param, time);
    if ( option.empty() ) {
        return std::nullopt;
    }
    // a host without option names (kOfxParamPropChoiceEnum) gives the label of None ("None"); the name and the label
    // of 0 and 1 are the same
    if ( (option == kMultiPlaneChannelParamOption0) || (option == kMultiPlaneChannelParamOption1) ||
         MultiPlane::isNoneOption(option, byLabel) ) {
        // a To of 0, 1 or None copies nothing; a Copy of 0 (or None) writes 0, of 1 writes 1
        r.kind = !isFrom ? ChannelRef::eKindNone : (option == kMultiPlaneChannelParamOption1) ? ChannelRef::eKindOne : ChannelRef::eKindZero;

        return r;
    }
    // The channel options of the multiplane suites are the plane ID (or label) and the channel. This does not use
    // MultiPlaneEffect::getPlaneNeeded(), which gives the constant 0 for a channel of a disconnected clip (Copy
    // reads B when A is not connected), and the constant 0 or 1 for a color channel that the clip lacks (Copy then
    // keeps B's, or fails with "Missing input channel").
    // A To is looked up among the layers that its menu lists (menuPlanes() of B, with those created on the effect):
    // a kept To of a layer that B lost is missing, even if A has it or it is a hard-coded layer. The other roles look
    // at A's and B's (Copy reads B when A is not connected; a channel that the clip lacks fails in renderError()).
    const std::vector<ImagePlaneDesc> planes = (role == ChannelRole::eTo) ?
                                               menuPlanes(*this, _srcClipB, /*withCreated=*/ true) :
                                               candidatePlanes(*this, {_srcClipA, _srcClipB});
    const MultiPlane::InputChannel found = MultiPlane::findChannelOption(planes, option, byLabel);
    if (found.kind == MultiPlane::InputChannel::eKindChannel) {
        r.kind = ChannelRef::eKindChannel;
        r.plane = found.plane;
        r.index = found.index;

        return r;
    }
    // a channel of a layer that the menu's inputs don't have now ("layer.channel", the option that the menu kept when
    // its input lost the layer, keepMissingOption): a To copies nothing (B passes through); a Copy, Mask From B or
    // (Un)premult channel makes the render fail with "Missing input channel" (or the unpremult or mask error)
    if (role == ChannelRole::eTo) {
        r.kind = ChannelRef::eKindNone;

        return r;
    }
    const std::size_t dot = option.rfind('.');
    if ( (dot != std::string::npos) && (dot > 0) && (dot + 1 < option.size()) ) {
        const std::string planeID = option.substr(0, dot);
        r.kind = ChannelRef::eKindChannel;
        r.plane = ImagePlaneDesc::mapPlaneToOFXPlaneString( ImagePlaneDesc( planeID, planeID, "", std::vector<std::string>{option.substr(dot + 1)} ) );
        r.index = 0;

        return r;
    }

    return std::nullopt;
} // CopyPlugin::getChannel

std::optional<CopySettings>
CopyPlugin::getSettings(double time) const
{
    CopySettings s;
    for (int i = 0; i < kChannelPairs; ++i) {
        const std::optional<ChannelRef> from = getChannel(_from[i], ChannelRole::eFrom, time);
        const std::optional<ChannelRef> to = getChannel(_to[i], ChannelRole::eTo, time);
        if (!from || !to) {
            return std::nullopt;
        }
        s.from[i] = *from;
        s.to[i] = *to;
    }
    const auto layer = ofxsChoiceToEnum(_layerCopy->getValueAtTime(time), eLayerCopyAlpha);
    const std::optional<ChannelRef> maskFromB = getChannel(_maskChannelInput, ChannelRole::eB, time);
    const std::optional<ChannelRef> unpremult = getChannel(_unpremult, ChannelRole::eB, time);
    if (!layer || !maskFromB || !unpremult) {
        return std::nullopt;
    }
    switch (*layer) {
    case eLayerCopyNone:
        break;
    case eLayerCopyRGB:
        s.layer = std::bitset<4>(0x7);
        break;
    case eLayerCopyRGBA:
        s.layer = std::bitset<4>(0xF);
        break;
    case eLayerCopyAlpha:
        s.layer = std::bitset<4>(0x8);
        break;
    }
    if (_layerCopyLayer) {
        const auto [option, byLabel] = MultiPlane::getSelectedOption(*_layerCopyLayer, time);
        if ( !option.empty() && !MultiPlane::isNoneOption(option, byLabel) ) {
            // among the layers that its menu lists (A's): a kept layer that A lost copies no layer
            for ( const ImagePlaneDesc& plane : menuPlanes(*this, _srcClipA, /*withCreated=*/ false) ) {
                std::string id, label;
                plane.getPlaneOption(&id, &label);
                if ( (byLabel ? label : id) == option ) {
                    s.layerPlane = plane.isColorPlane() ? getColorPlaneString() : ImagePlaneDesc::mapPlaneToOFXPlaneString(plane);
                    break;
                }
            }
        }
    }
    s.inject = _inject && _inject->getValueAtTime(time);
    s.unpremult = *unpremult;
    s.premult = unpremult->isChannel();
    s.premultInvert = _premultInvert->getValueAtTime(time);
    s.maskFromB = *maskFromB;
    s.maskInvert = _maskInvert->getValueAtTime(time);
    s.maskFringe = _maskFringe->getValueAtTime(time);
    s.mix = _mix->getValueAtTime(time);

    return s;
} // CopyPlugin::getSettings

bool
CopyPlugin::hasPlane(const Clip* clip,
                     const std::string& plane) const
{
    if ( !clip->isConnected() ) {
        return false;
    }
    if (plane == getColorPlaneString()) {
        return true;
    }
#ifdef OFX_EXTENSIONS_NUKE
    std::vector<std::string> present;
    clip->getPlanesPresent(&present);

    return std::find(present.begin(), present.end(), plane) != present.end();
#else

    return false;
#endif
}

bool
CopyPlugin::hasChannel(const Clip* clip,
                       const ChannelRef& c) const
{
    if ( !c.isChannel() ) {
        return false;
    }
    if (c.plane == getColorPlaneString()) {
        if ( (clip == _srcClipB) && !clip->isConnected() ) {
            return c.index < 3; // black RGB
        }

        return clip->isConnected() && channelsOf( clip->getPixelComponents() )[c.index];
    }

    return hasPlane(clip, c.plane);
}

bool
CopyPlugin::injects(const CopySettings& s) const
{
    // without a mask, Inject writes nothing, and a To of mask.a copies into it (as in the reference)
    return s.inject && ( s.maskFromB.isChannel() || _maskClip->isConnected() );
}

ChannelPlan
CopyPlugin::planChannel(const CopySettings& s,
                        const ChannelRef& c) const
{
    ChannelPlan p; // B's
    const bool isColor = (c.plane == getColorPlaneString());
    if ( s.premult && (c == s.unpremult) ) {
        return p; // the premult channel is not copied
    }
    const bool aConnected = _srcClipA->isConnected();
    // Layer Copy, then the pairs (a later pair wins)
    if ( aConnected && isColor && s.layer[c.index] && hasChannel(_srcClipA, c) ) {
        p.kind = ChannelPlan::eKindA;
        p.source = c;
    }
    if ( aConnected && !s.layerPlane.empty() && (s.layerPlane == c.plane) && hasChannel(_srcClipA, c) ) {
        p.kind = ChannelPlan::eKindA;
        p.source = c;
    }
    for (int i = 0; i < kChannelPairs; ++i) {
        if ( !(s.to[i] == c) ) {
            continue;
        }
        const ChannelRef& from = s.from[i];
        if (from.kind == ChannelRef::eKindZero) {
            p = ChannelPlan();
            p.kind = ChannelPlan::eKindConstant;
            p.constant = 0.f;
        } else if (from.kind == ChannelRef::eKindOne) {
            p = ChannelPlan();
            p.kind = ChannelPlan::eKindConstant;
            p.constant = 1.f;
        } else if (from == c) {
            // the same channel: from A if A has it, else B's (with A not connected, reading B changes nothing)
            p = ChannelPlan();
            if ( aConnected && hasChannel(_srcClipA, from) ) {
                p.kind = ChannelPlan::eKindA;
                p.source = from;
            }
        } else if (aConnected) {
            p = ChannelPlan();
            p.kind = ChannelPlan::eKindA; // renderError() fails if A does not have it
            p.source = from;
        } else {
            p = ChannelPlan();
            p.kind = ChannelPlan::eKindBOther;
            p.source = from;
        }
    }
    if ( injects(s) && (c.plane == getInjectPlaneString()) ) {
        p = ChannelPlan();
        p.kind = ChannelPlan::eKindInject;
    }

    return p;
} // CopyPlugin::planChannel

std::vector<std::string>
CopyPlugin::otherOutputPlanes(const CopySettings& s) const
{
    std::vector<std::string> planes;
    const auto add = [&](const std::string& p) {
        if ( !p.empty() && (p != getColorPlaneString()) && ( std::find(planes.begin(), planes.end(), p) == planes.end() ) ) {
            planes.push_back(p);
        }
    };
    for (int i = 0; i < kChannelPairs; ++i) {
        if ( s.to[i].isChannel() ) {
            add(s.to[i].plane);
        }
    }
    if ( _srcClipA->isConnected() ) {
        add(s.layerPlane);
    }
    if ( injects(s) ) {
        add( getInjectPlaneString() );
    }

    return planes;
}

bool
CopyPlugin::outputIsB(const CopySettings& s) const
{
    if ( injects(s) ) {
        return false; // the mask layer is written whatever the mix
    }
    if (ofxsMixClamped(s.mix, MixClampEnum::eMixClamp) == 0.) {
        return true;
    }
    for (int c = 0; c < 4; ++c) {
        if (planChannel(s, ChannelRef::color(c)).kind != ChannelPlan::eKindB) {
            return false;
        }
    }
    for ( const std::string& plane : otherOutputPlanes(s) ) {
        const int n = ImagePlaneDesc::mapOFXPlaneStringToPlane(plane).getNumComponents();
        for (int k = 0; k < n; ++k) {
            ChannelRef c;
            c.kind = ChannelRef::eKindChannel;
            c.plane = plane;
            c.index = k;
            if (planChannel(s, c).kind != ChannelPlan::eKindB) {
                return false;
            }
        }
    }

    return true;
}

const char*
CopyPlugin::renderError(const CopySettings& s) const
{
    if ( s.premult && !hasChannel(_srcClipB, s.unpremult) ) {
        return kErrorUnpremultChannel;
    }
    if ( s.maskFromB.isChannel() && !hasChannel(_srcClipB, s.maskFromB) ) {
        return kErrorMaskChannel;
    }
    const bool aConnected = _srcClipA->isConnected();
    for (int i = 0; i < kChannelPairs; ++i) {
        const ChannelRef& from = s.from[i];
        if ( !s.to[i].isChannel() || !from.isChannel() ) {
            continue;
        }
        if (aConnected) {
            // a channel that A does not have only leaves the same channel of B as it is
            if ( !hasChannel(_srcClipA, from) &&
                 ( !(from == s.to[i]) || !hasChannel(_srcClipB, from) || s.premult ) ) {
                return kErrorMissingChannel;
            }
        } else if (from == s.to[i]) {
            // A not connected: reading the same channel of B changes nothing, if there is a B
            if ( !_srcClipB->isConnected() && !hasChannel(_srcClipB, from) ) {
                return kErrorMissingChannel;
            }
        } else if ( !hasChannel(_srcClipB, from) ) {
            return kErrorMissingChannel;
        }
    }

    return nullptr;
} // CopyPlugin::renderError

void
CopyPlugin::clearErrorIfFixed(double time)
{
    const std::optional<CopySettings> s = getSettings(time);
    if ( s && !renderError(*s) ) {
        clearPersistentMessage();
    }
}

void
CopyPlugin::changedParam(const InstanceChangedArgs &args,
                         const std::string &paramName)
{
    if (gIsMultiPlanar) {
        MultiPlaneEffect::changedParam(args, paramName);
    }
    clearErrorIfFixed(args.time);
}

void
CopyPlugin::changedClip(const InstanceChangedArgs &args,
                        const std::string &clipName)
{
    if (gIsMultiPlanar) {
        MultiPlaneEffect::changedClip(args, clipName);
    }
    clearErrorIfFixed(args.time);
}

Clip*
CopyPlugin::metadataClip() const
{
    InputEnum input = ofxsChoiceToEnum(_metadataFrom->getValue(), eInputAll).value_or(eInputB);
    if (input == eInputAll) {
        // as when both inputs have the same keys: A's win
        input = _srcClipA->isConnected() ? eInputA : eInputB;
    }
    Clip* clip = (input == eInputA) ? _srcClipA : _srcClipB;

    return clip->isConnected() ? clip : nullptr;
}

PixelComponentEnum
CopyPlugin::outputComponents(const CopySettings& s) const
{
    // B's channels (red, green and blue when B is not connected), and those that are written. This does not use
    // planChannel(): a To channel is in the output even when it keeps B's (A disconnected, or A lacking a channel
    // copied into itself), so that the defaults on a B without alpha give an alpha of 0, as in the reference.
    std::bitset<4> channels = _srcClipB->isConnected() ? channelsOf( _srcClipB->getUnmappedPixelComponents() ) : std::bitset<4>(0x7);
    for (int i = 0; i < kChannelPairs; ++i) {
        if ( s.to[i].isChannel() && (s.to[i].plane == getColorPlaneString()) ) {
            channels[s.to[i].index] = true;
        }
    }
    if ( _srcClipA->isConnected() ) {
        std::bitset<4> layer = s.layer;
        if (s.layerPlane == getColorPlaneString()) {
            layer.set();
        }
        channels |= layer & channelsOf( _srcClipA->getUnmappedPixelComponents() );
    }
    const PixelComponentEnum comps = componentsOf(channels);
    // RGBA if the host does not support these components (also when nothing is written)
    if ( (comps == ePixelComponentNone) || !getImageEffectHostDescription()->supportsPixelComponent(comps) ) {
        return ePixelComponentRGBA;
    }

    return comps;
}

OfxRectD
CopyPlugin::outputRoD(double time) const
{
    const bool bConnected = _srcClipB->isConnected();
    const bool aConnected = _srcClipA->isConnected();
    const BBoxEnum bbox = ofxsChoiceToEnum(_bbox->getValueAtTime(time), eBBoxA).value_or(eBBoxUnion);
    OfxRectD rod = {0., 0., 0., 0.}; // empty

    // A, when A is not connected, is B (its channels are read from B)
    if ( (bbox == eBBoxB) || ( (bbox == eBBoxA) && !aConnected ) ) {
        if (bConnected) {
            rod = _srcClipB->getRegionOfDefinition(time);
        }
    } else if (bbox == eBBoxA) {
        rod = _srcClipA->getRegionOfDefinition(time);
    } else if (bConnected && aConnected) {
        Coords::rectBoundingBox(_srcClipB->getRegionOfDefinition(time), _srcClipA->getRegionOfDefinition(time), &rod);
    } else if (bConnected) {
        rod = _srcClipB->getRegionOfDefinition(time);
    } else if (aConnected) {
        rod = _srcClipA->getRegionOfDefinition(time);
    }

    return rod;
}

bool
CopyPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                  OfxRectD &rod)
{
    rod = outputRoD(args.time);
    // an empty box is never rendered: report the error here too (neither input connected)
    if ( (rod.x1 >= rod.x2) || (rod.y1 >= rod.y2) ) {
        const std::optional<CopySettings> s = getSettings(args.time);
        const char* error = s ? renderError(*s) : nullptr;
        if (error) {
            setPersistentMessage(Message::eMessageError, "", error);
        }
    }

    return true;
}

bool
CopyPlugin::isIdentity(const IsIdentityArguments &args,
                       Clip * &identityClip,
                       double & /*identityTime*/
                       , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    if ( !_srcClipB->isConnected() ) {
        return false;
    }
    const std::optional<CopySettings> s = getSettings(time);
    if ( !s || renderError(*s) || !outputIsB(*s) ) {
        return false; // the render fails, or changes B
    }
    // the output is B: an identity if it has B's components (F3) and B's bounding box
    if ( outputComponents(*s) != _srcClipB->getPixelComponents() ) {
        return false;
    }
    const OfxRectD rod = outputRoD(time);
    const OfxRectD rodB = _srcClipB->getRegionOfDefinition(time);
    if ( (rod.x1 != rodB.x1) || (rod.y1 != rodB.y1) || (rod.x2 != rodB.x2) || (rod.y2 != rodB.y2) ) {
        return false;
    }
    identityClip = _srcClipB;

    return true;
}

// The OFX spec only calls kOfxImageEffectActionGetTimeDomain in the general context (Copy's only one). An unconnected
// input never counts: its frame range is the host's choice (Natron gives the project's), and the spec's default counts
// only the non-optional inputs (every Copy input is optional, so it would be infinite, Natron#3010).
bool
CopyPlugin::getTimeDomain(OfxRangeD &range)
{
    if (getContext() != eContextGeneral) {
        return false;
    }
    bool found = false;
    switch ( ofxsChoiceToEnum(_rangeFrom->getValue(), eInputAll).value_or(eInputB) ) {
    case eInputB:
        found = ofxsTimeDomainUnionOfConnectedClips({ _srcClipB }, range);
        break;
    case eInputA:
        found = ofxsTimeDomainUnionOfConnectedClips({ _srcClipA }, range);
        break;
    case eInputAll:
        found = ofxsTimeDomainUnionOfConnectedClips({ _srcClipB, _srcClipA }, range);
        break;
    }

    // Range From's inputs disconnected: the union of the connected inputs (the Mask never counts); none: the host
    // decides
    return found || ofxsTimeDomainUnionOfConnectedClips({ _srcClipB, _srcClipA }, range);
}

void
CopyPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    if (gIsMultiPlanar) {
        // refresh the channel menus
        MultiPlaneEffect::getClipPreferences(clipPreferences);
    }
    // the inputs keep their components (the render reads the channels that each one has)
    if ( _srcClipB->isConnected() ) {
        clipPreferences.setClipComponents( *_srcClipB, _srcClipB->getUnmappedPixelComponents() );
    }
    if ( _srcClipA->isConnected() ) {
        clipPreferences.setClipComponents( *_srcClipA, _srcClipA->getUnmappedPixelComponents() );
    }
    const std::optional<CopySettings> s = getSettings( timeLineGetTime() );
    const CopySettings settings = s.value_or( CopySettings() );
    const PixelComponentEnum outputComps = outputComponents(settings);
    clipPreferences.setClipComponents(*_dstClip, outputComps);

    // the metadata: the frame rate and the premultiplication state
    Clip* const meta = metadataClip();
    PreMultiplicationEnum premult = meta ? meta->getPreMultiplication() : eImageUnPreMultiplied;
    if (outputComps == ePixelComponentRGB) {
        premult = eImageOpaque;
    } else if ( (premult == eImageOpaque) && (planChannel( settings, ChannelRef::color(3) ).kind != ChannelPlan::eKindB) ) {
        // the alpha that is copied is not that of the opaque input
        premult = eImageUnPreMultiplied;
    }
    clipPreferences.setOutputPremultiplication(premult);
    if (meta) {
        clipPreferences.setOutputFrameRate( meta->getFrameRate() );
    }
#ifdef OFX_EXTENSIONS_NATRON
    // the output format is B's
    if ( _srcClipB->isConnected() ) {
        OfxRectI format;
        _srcClipB->getFormat(format);
        clipPreferences.setOutputFormat(format);
    }
#endif
} // CopyPlugin::getClipPreferences

#ifdef OFX_EXTENSIONS_NUKE
OfxStatus
CopyPlugin::getClipComponents(const ClipComponentsArguments& args,
                              ClipComponentsSetter& clipComponents)
{
    if (!gIsMultiPlanar) {
        return kOfxStatReplyDefault;
    }
    // Copy requests every layer of A and B that it reads, and every layer that it writes, itself, not through
    // MultiPlaneEffect::getClipComponents(): that fails at the first menu whose selected option names a layer that its
    // input lacks (a kept missing option, keepMissingOption), without requesting the layers of the other menus, while
    // the render then fails with "Missing input channel" (renderError()) or, for a To channel, copies nothing.
    // B passes its other layers through
    clipComponents.setPassThroughClip(_srcClipB, args.time, args.view);
    std::vector<std::pair<const Clip*, std::string> > added;
    const auto add = [&](Clip* clip, const std::string& plane) {
        const std::pair<const Clip*, std::string> key(clip, plane);
        if ( std::find(added.begin(), added.end(), key) == added.end() ) {
            added.push_back(key);
            clipComponents.addClipPlane(*clip, plane);
        }
    };
    const bool aConnected = _srcClipA->isConnected();
    add( _dstClip, getColorPlaneString() );
    if ( _srcClipB->isConnected() ) {
        add( _srcClipB, getColorPlaneString() );
    }
    if (aConnected) {
        add( _srcClipA, getColorPlaneString() );
    }
    const std::optional<CopySettings> s = getSettings(args.time);
    if (s) {
        for ( const std::string& plane : otherOutputPlanes(*s) ) {
            add(_dstClip, plane);
            if ( hasPlane(_srcClipB, plane) ) {
                add(_srcClipB, plane);
            }
        }
        // the Copy channels, of A, or of B when A is not connected
        Clip* const fromClip = aConnected ? _srcClipA : _srcClipB;
        for (int i = 0; i < kChannelPairs; ++i) {
            const ChannelRef& from = s->from[i];
            if ( from.isChannel() && hasPlane(fromClip, from.plane) ) {
                add(fromClip, from.plane);
            }
        }
        // the layer of Layer Copy Layer, of A
        if ( aConnected && !s->layerPlane.empty() && hasPlane(_srcClipA, s->layerPlane) ) {
            add(_srcClipA, s->layerPlane);
        }
        // the (Un)premult and Mask From B channels of B
        for (const ChannelRef* c : {&s->unpremult, &s->maskFromB}) {
            if ( c->isChannel() && hasPlane(_srcClipB, c->plane) ) {
                add(_srcClipB, c->plane);
            }
        }
        // The Mask input is not requested: render() fetches it with fetchImage(), and the host gives it through its
        // mask channel selector (Natron's maskChannel_Mask). Requesting its color layer here would make the host
        // give that layer instead, and the selected channel (the red, say) would no longer be the mask.
    }

    return kOfxStatOK;
}
#endif

template <class PIX, int nComponents, int maxValue>
void
CopyPlugin::renderPlane(const RenderArguments &args,
                        const CopySettings& s,
                        const std::string& plane,
                        Image* dst)
{
    const double time = args.time;
    const bool isColor = (plane == getColorPlaneString());
    // the images of the layers that are read, fetched once
    std::vector<std::pair<std::pair<const Clip*, std::string>, std::unique_ptr<const Image> > > images;
    const auto fetch = [&](Clip* clip, const std::string& p) -> const Image* {
        if ( !hasPlane(clip, p) ) {
            return nullptr;
        }
        for (const auto& i : images) {
            if ( (i.first.first == clip) && (i.first.second == p) ) {
                return i.second.get();
            }
        }
        Image* img = nullptr;
#ifdef OFX_EXTENSIONS_NUKE
        if (gIsMultiPlanar) {
            img = clip->fetchImagePlane( time, args.renderView, p.c_str() );
        } else
#endif
        img = clip->fetchImage(time);
        if (img) {
            checkBadRenderScaleOrField(img, args);
            if ( (img->getPixelDepth() != dst->getPixelDepth()) ||
                 ( (p == getColorPlaneString()) && ( img->getPixelComponents() != clip->getPixelComponents() ) ) ) {
                delete img;
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
        images.emplace_back( std::make_pair(clip, p), std::unique_ptr<const Image>(img) );

        return img;
    };
    // the index of channel c in img, the image of its layer on clip, or -1 (read as 0) if img has no such channel.
    // The channels come from the clips: an image is missing (null, read as 0) where the render window is outside
    // its clip's RoD. An image may also have fewer components than the output image of its layer: Natron gives an
    // input layer with its own channels (U and V for a motion-vector layer) but the output layer with components
    // that the output clip supports (RGB), so the third output component has no channel in the input.
    const auto indexOf = [&](const Clip* clip, const Image* img, const ChannelRef& c) -> int {
        if ( !hasChannel(clip, c) ) {
            return -1;
        }
        const int index = (c.plane == getColorPlaneString()) ?
                          MultiPlane::getColorChannelComponentIndex(clip->getPixelComponents(), c.index) : c.index;

        return ( !img || ( index < img->getPixelComponentCount() ) ) ? index : -1;
    };

    const Image* bImg = fetch(_srcClipB, plane);
    int bIndex[4] = {-1, -1, -1, -1};
    ComponentSource sources[4];
    for (int k = 0; k < nComponents; ++k) {
        ChannelRef c;
        c.kind = ChannelRef::eKindChannel;
        c.plane = plane;
        c.index = isColor ? ( (nComponents == 1) ? 3 : k ) : k;
        bIndex[k] = indexOf(_srcClipB, bImg, c);
        const ChannelPlan p = planChannel(s, c);
        ComponentSource& src = sources[k];
        src.kind = p.kind;
        src.constant = p.constant;
        if ( (p.kind == ChannelPlan::eKindA) || (p.kind == ChannelPlan::eKindBOther) ) {
            Clip* clip = (p.kind == ChannelPlan::eKindA) ? _srcClipA : _srcClipB;
            src.img = fetch(clip, p.source.plane);
            src.index = indexOf(clip, src.img, p.source);
        }
    }

    CopyProcessor<PIX, nComponents, maxValue> processor(*this);
    processor.setDstImg(dst);
    processor.setB(bImg, bIndex);
    processor.setSources(sources, nComponents);
    if (s.premult) {
        const Image* weightImg = fetch(_srcClipB, s.unpremult.plane);
        processor.setWeight( weightImg, indexOf(_srcClipB, weightImg, s.unpremult) );
    }
    if ( s.maskFromB.isChannel() ) {
        // masked, as with the Mask input: a mask channel that the image lacks, or no image, reads 0
        const Image* maskImg = fetch(_srcClipB, s.maskFromB.plane);
        const int maskIndex = indexOf(_srcClipB, maskImg, s.maskFromB);
        processor.setMask( (maskIndex >= 0) ? maskImg : nullptr, (std::max)(maskIndex, 0) );
    } else if ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip->isConnected() ) {
        auto_ptr<const Image> mask( _maskClip->fetchImage(time) );
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        // (kept with the other images until the render is done)
        images.emplace_back( std::make_pair(_maskClip, std::string()), std::unique_ptr<const Image>( mask.release() ) );
        processor.setMask(images.back().second.get(), 0);
    }
    processor.setValues(s);
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    processor.process();
} // CopyPlugin::renderPlane

template <class PIX>
void
CopyPlugin::renderPlaneForDepth(const RenderArguments &args,
                                const CopySettings& s,
                                const std::string& plane,
                                Image* dst)
{
    static constexpr int maxValue = std::is_floating_point<PIX>::value ? 1 : std::numeric_limits<PIX>::max();
    switch ( dst->getPixelComponentCount() ) {
    case 1:
        renderPlane<PIX, 1, maxValue>(args, s, plane, dst);
        break;
    case 2:
        renderPlane<PIX, 2, maxValue>(args, s, plane, dst);
        break;
    case 3:
        renderPlane<PIX, 3, maxValue>(args, s, plane, dst);
        break;
    case 4:
        renderPlane<PIX, 4, maxValue>(args, s, plane, dst);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
CopyPlugin::render(const RenderArguments &args)
{
    assert( kSupportsMultipleClipPARs   || !_srcClipA->isConnected() || _srcClipA->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClipA->isConnected() || _srcClipA->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert( kSupportsMultipleClipPARs   || !_srcClipB->isConnected() || _srcClipB->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClipB->isConnected() || _srcClipB->getPixelDepth()       == _dstClip->getPixelDepth() );
    const double time = args.time;
    const std::optional<CopySettings> s = getSettings(time);
    ofxsRenderFailsUnless(*this, s.has_value(), "Unknown option");
    const char* error = renderError(*s);
    ofxsRenderFailsUnless(*this, error == nullptr, error ? error : "");
    clearPersistentMessage();

    std::vector<std::string> planes;
#ifdef OFX_EXTENSIONS_NUKE
    if (gIsMultiPlanar) {
        planes.assign( args.planes.begin(), args.planes.end() );
    }
#endif
    if ( planes.empty() ) {
        planes.push_back( getColorPlaneString() );
    }
    for (const std::string& requested : planes) {
        // the color layer is "Color" in the render arguments, kFnOfxImagePlaneColour in the plane strings
        const std::string plane = ImagePlaneDesc::isColorPlane(requested) ? getColorPlaneString() : requested;
        auto_ptr<Image> dst;
#ifdef OFX_EXTENSIONS_NUKE
        if (gIsMultiPlanar) {
            dst.reset( _dstClip->fetchImagePlane( time, args.renderView, plane.c_str() ) );
        } else
#endif
        dst.reset( _dstClip->fetchImage(time) );
        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        if ( ( dst->getPixelDepth() != _dstClip->getPixelDepth() ) ||
             ( (plane == getColorPlaneString()) && ( dst->getPixelComponents() != _dstClip->getPixelComponents() ) ) ) {
            setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
            throwSuiteStatusException(kOfxStatFailed);
        }
        checkBadRenderScaleOrField(dst, args);
        switch ( dst->getPixelDepth() ) {
        case eBitDepthUByte:
            renderPlaneForDepth<unsigned char>(args, *s, plane, dst.get());
            break;
        case eBitDepthUShort:
            renderPlaneForDepth<unsigned short>(args, *s, plane, dst.get());
            break;
        case eBitDepthFloat:
            renderPlaneForDepth<float>(args, *s, plane, dst.get());
            break;
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // CopyPlugin::render

mDeclarePluginFactory(CopyPluginFactory, {ofxsThreadSuiteCheck();}, {});

void
CopyPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // two inputs are needed: there is no filter context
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
    desc.setChannelSelector(ePixelComponentNone); // the Copy/To pairs select the channels
#endif
#ifdef OFX_EXTENSIONS_NUKE
    // as Shuffle: the multiplane suites (V2 with dynamic choices: any layer; V1: the hard-coded layers)
    gIsMultiPlanar = getImageEffectHostDescription()->isMultiPlanar;
    gIsMultiPlanarV2 = MultiPlane::hostHasDynamicChoices() && MultiPlane::hostHasPlaneSuiteV2();
    if (gIsMultiPlanar) {
        desc.setIsMultiPlanar(true);
        // B passes the layers that Copy does not write through
        desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelPassThroughNonRenderedPlanes);
    }
#endif
}

// a None, R, G, B, A choice (of the color layer)
ChoiceParamDescriptor*
defineChannelChoice(ImageEffectDescriptor &desc,
                    PageParamDescriptor *page,
                    const std::string& name,
                    const char* label,
                    const char* hint,
                    ChannelEnum defaultValue)
{
    ChoiceParamDescriptor* param = desc.defineChoiceParam(name);
    param->setLabel(label);
    param->setHint(hint);
    assert(param->getNOptions() == eChannelNone);
    param->appendOption(kParamChannelOptionNone);
    assert(param->getNOptions() == eChannelR);
    param->appendOption(kParamChannelOptionR);
    assert(param->getNOptions() == eChannelG);
    param->appendOption(kParamChannelOptionG);
    assert(param->getNOptions() == eChannelB);
    param->appendOption(kParamChannelOptionB);
    assert(param->getNOptions() == eChannelA);
    param->appendOption(kParamChannelOptionA);
    param->setDefault( (int)defaultValue );
    param->setAnimates(false); // as the channel menus of the multiplane suites
    desc.addClipPreferencesSlaveParam(*param);
    if (page) {
        page->addChild(*param);
    }

    return param;
}

// A None + channels of B choice (Mask From B, (Un)premult), None by default: the color channels without the multiplane
// suites; with them, also the channels of the hard-coded layers (hosts without dynamic choices), or those of B's
// layers (MultiPlaneEffect::getClipPreferences()).
ChoiceParamDescriptor*
defineBChannelChoice(ImageEffectDescriptor &desc,
                     PageParamDescriptor *page,
                     const std::string& name,
                     const char* label,
                     const char* hint)
{
    if (!gIsMultiPlanar) {
        return defineChannelChoice(desc, page, name, label, hint, eChannelNone);
    }
    ChoiceParamDescriptor* param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, std::vector<std::string>{kClipB}, name, label, hint,
                                                                                               /*addConstants=*/ false, /*addNoneOption=*/ true,
                                                                                               /*keepsMissingOption=*/ true); // a loaded one too
    param->setDefault(0);

    return param;
}

// The index of the option with this label, or fallback.
int
findOptionByLabel(ChoiceParamDescriptor& param,
                  const std::string& label,
                  int fallback)
{
    const int n = param.getNOptions();
    const PropertySet& props = param.getPropertySet();
    for (int i = 0; i < n; ++i) {
        if (props.propGetString(kOfxParamPropChoiceOption, i, false) == label) {
            return i;
        }
    }

    return fallback;
}

// A Copy (isFrom: of A) or To (of B) channel choice: None, R, G, B, A, or with the multiplane suites the channels
// of the layers (and 0, 1), by default the alpha channel of the color layer (isAlpha), else None (0).
void
definePairChoice(ImageEffectDescriptor &desc,
                 PageParamDescriptor *page,
                 const std::string& name,
                 bool isFrom,
                 bool isAlpha)
{
    const char* label = isFrom ? kParamFromLabel : kParamToLabel;
    const char* hint = isFrom ? kParamFromHint : kParamToHint;
    ChoiceParamDescriptor* param = nullptr;
    if (gIsMultiPlanar) {
        // keeps a missing option (keepMissingOption), a loaded one too
        param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, std::vector<std::string>{isFrom ? kClipA : kClipB}, name, label, hint,
                                                                            /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                            /*keepsMissingOption=*/ true);
        const ImagePlaneDesc& rgba = ImagePlaneDesc::getRGBAComponents();
        param->setDefault( isAlpha ? findOptionByLabel(*param, rgba.getPlaneLabel() + '.' + rgba.getChannels()[3], 0) :
                           findOptionByLabel(*param, kMultiPlaneChannelParamOption0, 0) );
    } else {
        param = defineChannelChoice(desc, page, name, label, hint, isAlpha ? eChannelA : eChannelNone);
    }
    if (isFrom) {
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
}

// a B, A, All choice
void
defineInputChoice(ImageEffectDescriptor &desc,
                  PageParamDescriptor *page,
                  const char* name,
                  const char* label,
                  const char* hint)
{
    ChoiceParamDescriptor* param = desc.defineChoiceParam(name);
    param->setLabel(label);
    param->setHint(hint);
    assert(param->getNOptions() == eInputB);
    param->appendOption(kParamInputOptionB);
    assert(param->getNOptions() == eInputA);
    param->appendOption(kParamInputOptionA);
    assert(param->getNOptions() == eInputAll);
    param->appendOption(kParamInputOptionAll);
    param->setDefault( (int)eInputB );
    param->setAnimates(false);
    desc.addClipPreferencesSlaveParam(*param);
    if (page) {
        page->addChild(*param);
    }
}

void
CopyPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                     ContextEnum /*context*/)
{
#ifdef OFX_EXTENSIONS_NUKE
    if ( gIsMultiPlanarV2 && !fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true) ) {
        throwHostMissingSuiteException(kFnOfxImageEffectPlaneSuite);
    } else if ( gIsMultiPlanar && !gIsMultiPlanarV2 && !fetchSuite(kFnOfxImageEffectPlaneSuite, 1, true) ) {
        throwHostMissingSuiteException(kFnOfxImageEffectPlaneSuite);
    }
#endif
    for (const char* name : {kClipB, kClipA}) {
        ClipDescriptor* clip = desc.defineClip(name);
        clip->setHint( (name == std::string(kClipB)) ? kClipBHint : kClipAHint );
        clip->addSupportedComponent(ePixelComponentRGBA);
        clip->addSupportedComponent(ePixelComponentRGB);
        clip->addSupportedComponent(ePixelComponentAlpha);
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(true);
    }
    {
        ClipDescriptor *maskClip = desc.defineClip(kClipMask);
        maskClip->addSupportedComponent(ePixelComponentAlpha);
        maskClip->setTemporalClipAccess(false);
        maskClip->setOptional(true);
        maskClip->setSupportsTiles(kSupportsTiles);
        maskClip->setIsMask(true);
    }
    {
        ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
        dstClip->addSupportedComponent(ePixelComponentRGBA);
        dstClip->addSupportedComponent(ePixelComponentRGB);
        dstClip->addSupportedComponent(ePixelComponentAlpha);
        dstClip->setSupportsTiles(kSupportsTiles);
    }

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // the Copy/To pairs: by default, the alpha of A into the output alpha
    for (int i = 0; i < kChannelPairs; ++i) {
        definePairChoice(desc, page, std::string(kParamFrom) + std::to_string(i), true, i == 0);
        definePairChoice(desc, page, std::string(kParamTo) + std::to_string(i), false, i == 0);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamLayerCopy);
        param->setLabel(kParamLayerCopyLabel);
        param->setHint(kParamLayerCopyHint);
        assert(param->getNOptions() == eLayerCopyNone);
        param->appendOption(kParamLayerCopyOptionNone);
        assert(param->getNOptions() == eLayerCopyRGB);
        param->appendOption(kParamLayerCopyOptionRGB);
        assert(param->getNOptions() == eLayerCopyRGBA);
        param->appendOption(kParamLayerCopyOptionRGBA);
        assert(param->getNOptions() == eLayerCopyAlpha);
        param->appendOption(kParamLayerCopyOptionAlpha);
        param->setDefault( (int)eLayerCopyNone );
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }
    if (gIsMultiPlanar) {
        ChoiceParamDescriptor* param = nullptr;
        if (gIsMultiPlanarV2) {
            // None and A's layers (the menu is built by MultiPlaneEffect)
            param = MultiPlane::Factory::describeInContextAddPlaneChoice(desc, page, kParamLayerCopyLayer, kParamLayerCopyLayerLabel, kParamLayerCopyLayerHint);
        } else {
            // None and the hard-coded layers
            param = desc.defineChoiceParam(kParamLayerCopyLayer);
            param->setLabel(kParamLayerCopyLayerLabel);
            param->setHint(kParamLayerCopyLayerHint);
            param->appendOption(kMultiPlanePlaneParamOptionNoneLabel, "", kMultiPlanePlaneParamOptionNone);
            for ( const ImagePlaneDesc* plane : ImagePlaneDesc::getHardCodedNonColorPlanes() ) {
                std::string id, label;
                plane->getPlaneOption(&id, &label);
                param->appendOption(label, "", id);
            }
            param->setAnimates(false);
            desc.addClipPreferencesSlaveParam(*param);
            if (page) {
                page->addChild(*param);
            }
        }
        param->setDefault(0);
        // keeps a missing option (keepMissingOption), a loaded one too
        MultiPlane::Factory::setChoiceKeepsMissingOption(param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamBBox);
        param->setLabel(kParamBBoxLabel);
        param->setHint(kParamBBoxHint);
        assert(param->getNOptions() == eBBoxUnion);
        param->appendOption(kParamBBoxOptionUnion);
        assert(param->getNOptions() == eBBoxB);
        param->appendOption(kParamBBoxOptionB);
        assert(param->getNOptions() == eBBoxA);
        param->appendOption(kParamBBoxOptionA);
        param->setDefault( (int)eBBoxUnion );
        if (page) {
            page->addChild(*param);
        }
    }
    defineInputChoice(desc, page, kParamMetadataFrom, kParamMetadataFromLabel, kParamMetadataFromHint);
    defineInputChoice(desc, page, kParamRangeFrom, kParamRangeFromLabel, kParamRangeFromHint);
    defineBChannelChoice(desc, page, kParamMaskChannelInput, kParamMaskChannelInputLabel, kParamMaskChannelInputHint);
    if (gIsMultiPlanarV2) {
        MultiPlane::Factory::describeInContextAddInjectParam(desc, page, kParamMaskChannelInputLabel, /*maskFringe=*/ true);
    }

    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    {
        // one (Un)premult channel of B, or None: SupportExt's Premult checkbox and its color channel can't name the
        // other layers. It changes the output premultiplication state (getClipPreferences()).
        ChoiceParamDescriptor* param = defineBChannelChoice(desc, page, kParamUnpremult, kParamUnpremultLabel, kParamUnpremultHint);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamPremultInvert);
        param->setLabel(kParamPremultInvertLabel);
        param->setHint(kParamUnpremultInvertHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
    ofxsMixDescribeParams(desc, page);
} // CopyPluginFactory::describeInContext

ImageEffect*
CopyPluginFactory::createInstance(OfxImageEffectHandle handle,
                                  ContextEnum /*context*/)
{
    return new CopyPlugin(handle);
}

static CopyPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
