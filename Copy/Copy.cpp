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
#include "ofxsChoiceToEnum.h"
#include "ofxsMultiPlane.h"
#include "ofxsThreadSuite.h"

using namespace OFX;
using MultiPlane::ImagePlaneDesc;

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
#define kParamFromHint "Copy this channel of A to the output channel at its right (To). None (0 on hosts with " \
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
#define kParamLayerCopyHint "Copy these channels of the color layer from A to B, if they exist in A. If they are not " \
    "in A, B is left as it is: RGBA copies all the color channels that A has."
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
    "A. When A is not connected, B's. When B is not connected, its frame range is the host's (in Natron, the " \
    "project's)."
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

// with the multiplane suites and custom layers (Natron) only
#define kParamInject "inject"
#define kParamInjectLabel "Inject"
#define kParamInjectHint "Write the mask (as it is, before Invert Mask and Fringe) into the a channel of the mask " \
    "layer of the output (on hosts that support custom layers). Without a mask (no Mask input, Mask From B None), " \
    "nothing is written."
#define kInjectPlaneID "mask"
#define kInjectPlaneChannel "a"

#define kParamUnpremult "unpremult"
#define kParamUnpremultLabel "(Un)premult"
#define kParamUnpremultHint "When not None, divide B by this channel of B before copying, and multiply the copied " \
    "channels by it afterwards (the value clamped to [0, 1], or 1 minus it with Invert): the channels copied from A " \
    "are multiplied by it. This channel itself is not copied. Any layer of B on hosts with multiple layers, else " \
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

// The index of RGBA channel c in a pixel with these components, or -1 if it has none.
int
channelIndex(PixelComponentEnum components,
             int c)
{
    if ( !channelsOf(components)[c] ) {
        return -1;
    }

    return (components == ePixelComponentAlpha) ? 0 : c;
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

// The OFX plane string of the color layer.
const std::string&
colorPlaneString()
{
    static const std::string s = ImagePlaneDesc::mapPlaneToOFXPlaneString( ImagePlaneDesc::getRGBAComponents() );

    return s;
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
    std::string plane; // the OFX plane string (colorPlaneString() for the color layer, empty for a layer that no input has)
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
        r.plane = colorPlaneString();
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
                // the (Un)premult weight: the premult channel of B, clamped to [0, 1]
                float w = 1.f;
                if (s.premult) {
                    w = (std::max)( 0.f, (std::min)(read(_weightImg, _weightIndex, x, y) / maxValue, 1.f) );
                    if (s.premultInvert) {
                        w = 1.f - w;
                    }
                }
                // the mask: as it is (Inject), then clamped to [0, 1] (also NaN gives 0), inverted or its fringe
                const bool masked = (_maskIndex >= 0);
                const float maskValue = masked ? read(_maskImg, _maskIndex, x, y) : 0.f;
                float m = 1.f;
                if (masked) {
                    m = (std::max)( 0.f, (std::min)(maskValue / maxValue, 1.f) );
                    m = s.maskFringe ? ofxsMaskFringe(m, s.maskInvert) : (s.maskInvert ? 1.f - m : m);
                }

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
                // B where m * mix is 0, the copy where it is 1
                ofxsMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, x, y, bPix, false, nullptr, m * mix, false, dstPix);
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
            // B's (MultiPlaneEffect also requests these layers in getClipComponents())
            for (int i = 0; i < kChannelPairs; ++i) {
                FetchChoiceParamOptions from = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel();
                from.dependsClips.push_back(_srcClipA);
                fetchDynamicMultiplaneChoiceParameter(_from[i]->getName(), from);
                FetchChoiceParamOptions to = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel();
                to.dependsClips.push_back(_srcClipB);
                fetchDynamicMultiplaneChoiceParameter(_to[i]->getName(), to);
            }
            FetchChoiceParamOptions layer = FetchChoiceParamOptions::createFetchChoiceParamOptionsForOutputPlane();
            layer.isOutputPlaneChoice = false;
            layer.addNoneOption = true;
            layer.dependsClips.push_back(_srcClipA);
            fetchDynamicMultiplaneChoiceParameter(kParamLayerCopyLayer, layer);
            _layerCopyLayer = fetchChoiceParam(kParamLayerCopyLayer);
            onAllParametersFetched();
        }
        if ( paramExists(kParamInject) ) {
            _inject = fetchBooleanParam(kParamInject);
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

    // Rebuild a None + channels of B menu (Mask From B, (Un)premult) from B's layers (dynamic choices).
    void updateBChannelMenu(ChoiceParam* param);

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

// The layers of the multiplane suites that every host has, besides the color layer (SupportExt's hard-coded layers,
// which the menus of hosts without dynamic choices list).
const std::vector<const ImagePlaneDesc*>&
hardCodedPlanes()
{
    static const std::vector<const ImagePlaneDesc*> planes = {
        &ImagePlaneDesc::getDisparityLeftComponents(), &ImagePlaneDesc::getDisparityRightComponents(),
        &ImagePlaneDesc::getBackwardMotionComponents(), &ImagePlaneDesc::getForwardMotionComponents()
    };

    return planes;
}

// The OFX plane string of the mask layer that Inject writes.
const std::string&
injectPlaneString()
{
    static const std::string s = ImagePlaneDesc::mapPlaneToOFXPlaneString( ImagePlaneDesc(kInjectPlaneID, kInjectPlaneID, "", std::vector<std::string>{kInjectPlaneChannel}) );

    return s;
}

// The layers that a channel option of the multiplane suites can name: the color layer, the hard-coded ones, and
// those of the clips.
std::vector<ImagePlaneDesc>
candidatePlanes(const std::vector<const Clip*>& clips)
{
    std::vector<ImagePlaneDesc> planes = {ImagePlaneDesc::getRGBAComponents()};
    for (const ImagePlaneDesc* plane : hardCodedPlanes()) {
        planes.push_back(*plane);
    }
#ifdef OFX_EXTENSIONS_NUKE
    for (const Clip* clip : clips) {
        if ( !clip->isConnected() ) {
            continue;
        }
        std::vector<std::string> present;
        clip->getPlanesPresent(&present);
        for (const std::string& p : present) {
            if ( !ImagePlaneDesc::isColorPlane(p) && (p != colorPlaneString()) ) {
                const ImagePlaneDesc plane = ImagePlaneDesc::mapOFXPlaneStringToPlane(p);
                if ( plane && ( std::find(planes.begin(), planes.end(), plane) == planes.end() ) ) {
                    planes.push_back(plane);
                }
            }
        }
    }
#else
    unused(clips);
#endif

    return planes;
}

// The selected option of a choice: its name (enum) if the host has them, else its label (byLabel).
std::string
selectedOption(const ChoiceParam* param,
               double time,
               bool* byLabel)
{
    const int i = param->getValueAtTime(time);
    std::string option;
    *byLabel = false;
    if ( (i < 0) || ( i >= param->getNOptions() ) ) {
        return option;
    }
#ifdef OFX_EXTENSIONS_NATRON
    param->getEnum(i, option);
#endif
    if ( option.empty() ) {
        param->getOption(i, option);
        *byLabel = true;
    }

    return option;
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
        // the selected option is gone: a host with dynamic choices (Natron) keeps the index when the menu loses the
        // layer of the selected channel. A To then copies nothing (B passes through); a Copy, Mask From B or
        // (Un)premult channel is a channel of a layer that no input has (an empty plane string), and the render
        // fails with "Missing input channel" (or the unpremult or mask error).
        if (role == ChannelRole::eTo) {
            r.kind = ChannelRef::eKindNone;
        } else {
            r.kind = ChannelRef::eKindChannel;
            r.index = 0;
        }

        return r;
    }
    bool byLabel = false;
    const std::string option = selectedOption(param, time, &byLabel);
    if ( option.empty() ) {
        return std::nullopt;
    }
    // a host without option names (kOfxParamPropChoiceEnum) gives the label of None ("None"); the name and the label
    // of 0 and 1 are the same
    if ( (option == kMultiPlaneChannelParamOption0) || (option == kMultiPlaneChannelParamOption1) ||
         (option == kMultiPlanePlaneParamOptionNone) || ( byLabel && (option == kMultiPlanePlaneParamOptionNoneLabel) ) ) {
        // a To of 0, 1 or None copies nothing; a Copy of 0 (or None) writes 0, of 1 writes 1
        r.kind = !isFrom ? ChannelRef::eKindNone : (option == kMultiPlaneChannelParamOption1) ? ChannelRef::eKindOne : ChannelRef::eKindZero;

        return r;
    }
    // The channel options of the multiplane suites are the plane ID (or label) and the channel. This does not use
    // MultiPlaneEffect::getPlaneNeeded(), which reads the value at no particular time, gives the constant 0 for a
    // channel of a disconnected clip (Copy reads B when A is not connected), and the constant 0 or 1 for a color
    // channel that the clip lacks (Copy then keeps B's, or fails with "Missing input channel").
    for ( const ImagePlaneDesc& plane : candidatePlanes({_srcClipA, _srcClipB}) ) {
        for (int k = 0; k < plane.getNumComponents(); ++k) {
            std::string id, label;
            plane.getChannelOption(k, &id, &label);
            if ( (byLabel ? label : id) != option ) {
                continue;
            }
            if ( plane.isColorPlane() ) {
                static const std::string rgba = "RGBA";
                const std::size_t c = rgba.find(plane.getChannels()[k]);
                if (c == std::string::npos) {
                    return std::nullopt;
                }

                return ChannelRef::color( (int)c );
            }
            r.kind = ChannelRef::eKindChannel;
            r.plane = ImagePlaneDesc::mapPlaneToOFXPlaneString(plane);
            r.index = k;

            return r;
        }
    }
    // a channel of a layer that neither input has now ("layer.channel"): a To copies nothing (B passes through);
    // a Copy, Mask From B or (Un)premult channel makes the render fail with "Missing input channel"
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
        bool byLabel = false;
        const std::string option = selectedOption(_layerCopyLayer, time, &byLabel);
        if ( !option.empty() && (option != kMultiPlanePlaneParamOptionNone) &&
             !( byLabel && (option == kMultiPlanePlaneParamOptionNoneLabel) ) ) {
            for ( const ImagePlaneDesc& plane : candidatePlanes({_srcClipA, _srcClipB}) ) {
                std::string id, label;
                plane.getPlaneOption(&id, &label);
                if ( (byLabel ? label : id) == option ) {
                    s.layerPlane = plane.isColorPlane() ? colorPlaneString() : ImagePlaneDesc::mapPlaneToOFXPlaneString(plane);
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
    if (plane == colorPlaneString()) {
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
    if (c.plane == colorPlaneString()) {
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

// A choice option: its label, hint and name (enum).
struct BChannelOption
{
    std::string label, hint, name;
};

// The options of a None + channels of B menu: None, the color channels, then those of the layers (with the multiplane
// suites).
std::vector<BChannelOption>
bChannelOptions(const std::vector<ImagePlaneDesc>& planes)
{
    std::vector<BChannelOption> options = { {kMultiPlanePlaneParamOptionNoneLabel, "No channel.", kMultiPlanePlaneParamOptionNone} };
    for (const ImagePlaneDesc& plane : planes) {
        for (int k = 0; k < plane.getNumComponents(); ++k) {
            BChannelOption o;
            plane.getChannelOption(k, &o.name, &o.label);
            o.hint = o.label + " of B.";
            options.push_back(o);
        }
    }

    return options;
}

void
CopyPlugin::updateBChannelMenu(ChoiceParam* param)
{
    // the color channels, and the layers that B has
    std::vector<ImagePlaneDesc> planes = {ImagePlaneDesc::getRGBAComponents()};
#ifdef OFX_EXTENSIONS_NUKE
    if ( _srcClipB->isConnected() ) {
        std::vector<std::string> present;
        _srcClipB->getPlanesPresent(&present);
        for (const std::string& p : present) {
            if ( !ImagePlaneDesc::isColorPlane(p) && (p != colorPlaneString()) ) {
                const ImagePlaneDesc plane = ImagePlaneDesc::mapOFXPlaneStringToPlane(p);
                if (plane) {
                    planes.push_back(plane);
                }
            }
        }
    }
#endif
    const std::vector<BChannelOption> options = bChannelOptions(planes);
    std::vector<std::string> labels, hints, names;
    for (const BChannelOption& o : options) {
        labels.push_back(o.label);
        hints.push_back(o.hint);
        names.push_back(o.name);
    }
    std::vector<std::string> oldLabels, oldNames;
    param->getOptions(&oldLabels, nullptr, &oldNames);
    if ( (labels != oldLabels) || ( !oldNames.empty() && (names != oldNames) ) ) {
        // the host keeps the selected option by its name
        param->resetOptions(labels, hints, names);
    }
}

ChannelPlan
CopyPlugin::planChannel(const CopySettings& s,
                        const ChannelRef& c) const
{
    ChannelPlan p; // B's
    const bool isColor = (c.plane == colorPlaneString());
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
    if ( injects(s) && (c.plane == injectPlaneString()) ) {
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
        if ( !p.empty() && (p != colorPlaneString()) && ( std::find(planes.begin(), planes.end(), p) == planes.end() ) ) {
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
        add( injectPlaneString() );
    }

    return planes;
}

bool
CopyPlugin::outputIsB(const CopySettings& s) const
{
    if ( injects(s) ) {
        return false; // the mask layer is written whatever the mix
    }
    if (s.mix <= 0.) {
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
        if ( s.to[i].isChannel() && (s.to[i].plane == colorPlaneString()) ) {
            channels[s.to[i].index] = true;
        }
    }
    if ( _srcClipA->isConnected() ) {
        std::bitset<4> layer = s.layer;
        if (s.layerPlane == colorPlaneString()) {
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

bool
CopyPlugin::getTimeDomain(OfxRangeD &range)
{
    // a disconnected B has the host's frame range (in Natron, the project's), as an empty input
    const OfxRangeD rangeB = _srcClipB->getFrameRange();
    range = rangeB;
    if ( !_srcClipA->isConnected() ) {
        return true;
    }
    const OfxRangeD rangeA = _srcClipA->getFrameRange();
    switch ( ofxsChoiceToEnum(_rangeFrom->getValue(), eInputAll).value_or(eInputB) ) {
    case eInputB:
        break;
    case eInputA:
        range = rangeA;
        break;
    case eInputAll:
        range.min = (std::min)(rangeB.min, rangeA.min);
        range.max = (std::max)(rangeB.max, rangeA.max);
        break;
    }

    return true;
}

void
CopyPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    if (gIsMultiPlanar) {
        // refresh the channel menus
        MultiPlaneEffect::getClipPreferences(clipPreferences);
        if (gIsMultiPlanarV2) {
            updateBChannelMenu(_maskChannelInput);
            updateBChannelMenu(_unpremult);
        }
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
    // the layers of the Copy, To and Layer Copy Layer choices on A and B. The base fails when a Copy channel names a
    // layer that A lacks: the render then fails with "Missing input channel" (renderError()), so go on.
    MultiPlaneEffect::getClipComponents(args, clipComponents);
    // B passes its other layers through
    clipComponents.setPassThroughClip(_srcClipB, args.time, args.view);
    const std::optional<CopySettings> s = getSettings(args.time);
    clipComponents.addClipPlane(*_dstClip, colorPlaneString());
    if ( _srcClipB->isConnected() ) {
        clipComponents.addClipPlane(*_srcClipB, colorPlaneString());
    }
    if ( _srcClipA->isConnected() ) {
        clipComponents.addClipPlane(*_srcClipA, colorPlaneString());
    }
    if (s) {
        for ( const std::string& plane : otherOutputPlanes(*s) ) {
            clipComponents.addClipPlane(*_dstClip, plane);
            if ( hasPlane(_srcClipB, plane) ) {
                clipComponents.addClipPlane(*_srcClipB, plane);
            }
        }
        for (int i = 0; i < kChannelPairs; ++i) {
            // a Copy channel of B, when A is not connected
            if ( !_srcClipA->isConnected() && s->from[i].isChannel() && hasPlane(_srcClipB, s->from[i].plane) ) {
                clipComponents.addClipPlane(*_srcClipB, s->from[i].plane);
            }
        }
        // the (Un)premult and Mask From B channels of B
        for (const ChannelRef* c : {&s->unpremult, &s->maskFromB}) {
            if ( c->isChannel() && (c->plane != colorPlaneString()) && hasPlane(_srcClipB, c->plane) ) {
                clipComponents.addClipPlane(*_srcClipB, c->plane);
            }
        }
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
    const bool isColor = (plane == colorPlaneString());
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
                 ( (p == colorPlaneString()) && ( img->getPixelComponents() != clip->getPixelComponents() ) ) ) {
                delete img;
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
        images.emplace_back( std::make_pair(clip, p), std::unique_ptr<const Image>(img) );

        return img;
    };
    // the index of channel c in an image of its layer on clip (the channels come from the clips: an image is
    // missing where the render window is outside its clip's RoD)
    const auto indexOf = [&](const Clip* clip, const ChannelRef& c) -> int {
        if ( !hasChannel(clip, c) ) {
            return -1;
        }

        return (c.plane == colorPlaneString()) ? channelIndex(clip->getPixelComponents(), c.index) : c.index;
    };

    const Image* bImg = fetch(_srcClipB, plane);
    int bIndex[4] = {-1, -1, -1, -1};
    ComponentSource sources[4];
    for (int k = 0; k < nComponents; ++k) {
        ChannelRef c;
        c.kind = ChannelRef::eKindChannel;
        c.plane = plane;
        c.index = isColor ? ( (nComponents == 1) ? 3 : k ) : k;
        bIndex[k] = indexOf(_srcClipB, c);
        const ChannelPlan p = planChannel(s, c);
        ComponentSource& src = sources[k];
        src.kind = p.kind;
        src.constant = p.constant;
        if ( (p.kind == ChannelPlan::eKindA) || (p.kind == ChannelPlan::eKindBOther) ) {
            Clip* clip = (p.kind == ChannelPlan::eKindA) ? _srcClipA : _srcClipB;
            src.img = fetch(clip, p.source.plane);
            src.index = indexOf(clip, p.source);
        }
    }

    CopyProcessor<PIX, nComponents, maxValue> processor(*this);
    processor.setDstImg(dst);
    processor.setB(bImg, bIndex);
    processor.setSources(sources, nComponents);
    if (s.premult) {
        processor.setWeight( fetch(_srcClipB, s.unpremult.plane), indexOf(_srcClipB, s.unpremult) );
    }
    if ( s.maskFromB.isChannel() ) {
        processor.setMask( fetch(_srcClipB, s.maskFromB.plane), indexOf(_srcClipB, s.maskFromB) );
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
        planes.push_back( colorPlaneString() );
    }
    for (const std::string& requested : planes) {
        // the color layer is "Color" in the render arguments, kFnOfxImagePlaneColour in the plane strings
        const std::string plane = ImagePlaneDesc::isColorPlane(requested) ? colorPlaneString() : requested;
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
             ( (plane == colorPlaneString()) && ( dst->getPixelComponents() != _dstClip->getPixelComponents() ) ) ) {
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
    bool supportsDynamicChoices = false;
#ifdef OFX_EXTENSIONS_NATRON
    supportsDynamicChoices = getImageEffectHostDescription()->supportsDynamicChoices;
#endif
    gIsMultiPlanar = getImageEffectHostDescription()->isMultiPlanar;
    gIsMultiPlanarV2 = gIsMultiPlanar && supportsDynamicChoices && fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true);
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
// layers (CopyPlugin::updateBChannelMenu()).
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
    ChoiceParamDescriptor* param = desc.defineChoiceParam(name);
    param->setLabel(label);
    param->setHint(hint);
    std::vector<ImagePlaneDesc> planes = {ImagePlaneDesc::getRGBAComponents()};
    if (!gIsMultiPlanarV2) {
        for (const ImagePlaneDesc* plane : hardCodedPlanes()) {
            planes.push_back(*plane);
        }
    }
    for ( const BChannelOption& o : bChannelOptions(planes) ) {
        param->appendOption(o.label, o.hint, o.name);
    }
    param->setDefault(0);
    param->setAnimates(false); // the options change with B's layers
    desc.addClipPreferencesSlaveParam(*param);
    if (page) {
        page->addChild(*param);
    }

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
        param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, std::vector<std::string>{isFrom ? kClipA : kClipB}, name, label, hint);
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
            for (const ImagePlaneDesc* plane : hardCodedPlanes()) {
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
        // the mask layer is a custom layer
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamInject);
        param->setLabel(kParamInjectLabel);
        param->setHint(kParamInjectHint);
        param->setDefault(false);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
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
