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
 * OFX Shuffle plugin.
 */

#include <cmath>
#include <iterator> // std::size
#include <set>
#include <string>
#include <utility> // std::pair, std::make_pair
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsPixelProcessor.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsMultiPlane.h"
#include "ofxsParamHelpers.h"
#include "ofxsTime.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

// the error of a channel menu that names a layer or channel that its input lacks, posted by the render and by
// getClipComponents() as soon as the layer goes missing
const char kMessageMissingChannels[] = "Cannot find requested channels in input";
// the same for the output layer menu
const char kMessageMissingOutputLayer[] = "Cannot find the requested output layer";

#define kPluginName "ShuffleOFX"
#define kPluginGrouping "Channel"
#define kPluginDescription "Rearrange channels from one or two inputs and/or convert to different bit depth or components. No colorspace conversion is done (mapping is linear, even for 8-bit and 16-bit types).\n" \
    "In the filter context (a single input, e.g. in hosts that only have filters), the A and B channels both read the Source input.\n" \
    "On hosts with multiplane support, each Shuffle writes one output layer (Output Layer), with up to 4 channels: use several Shuffle nodes to write several layers."
#define kPluginDescriptionDefaultB "\n" \
    "With two inputs, R, G, B and A all come from B by default. To copy the alpha of A onto the color of B, set A to A.Color.A."
#define kPluginDescriptionVersion4 "\n" \
    "Version 4 fixes a bug of version 3 on hosts that do not support the multiplane extension (hosts that support it, such as Natron, are not affected): " \
    "version 3 read the A channels from the B input and the B channels from the A input, and it was the identity of the A input " \
    "instead of the B input when the output channels were B.r, B.g, B.b and B.a (the default)."
#define kPluginDescriptionVersion3 "\n" \
    "This is version 3, kept so that existing projects render the same: use version 4 in new projects." \
    kPluginDescriptionVersion4
#define kPluginIdentifier "net.sf.openfx.ShufflePlugin"
// History:
// version 1.0: initial version (see ShuffleClassic.cpp)
// version 1.1: fix the render in the filter context (see ShuffleClassic.cpp)
// version 2.0: support multiplane
// version 2.1: add kParamSetGBAFromR
// version 3.0: B input is now the default, pass-through when plugin is disabled
// version 3.1: fix crashes and failed renders in the filter context (with the multiplane suites, its channel
//              choices list the Source channels), and when the default input (B) is disconnected
// version 4.0: on hosts without the multiplane suites, the A channels read the A input and the B channels the B
//              input (version 3 swapped them); with the multiplane suites, the defaults of R, G, B and A are found
//              by their labels (B.Color.R...), not by fixed indices (issue #405). Version 3 is kept, obsolete.
// versions 2.2, 3.2 and 4.0: the output is no longer taken for an identity when it reads A from another plane than
//              R, G and B, when its alpha comes from another input (from the outputComponents parameter), or, with
//              the multiplane suites, when the input has other components than the output. With a custom output
//              plane and the default input disconnected, the Output components are set by Shuffle (those of the
//              other input, else RGBA), not left to the host (issue #476).
// versions 2.2, 3.2 and 4.0 (minor bumps of Natron 2.5.0's 2.0 and 3.0, and the new 4.0): with the multiplane
//              suites, every channel of a disconnected input is 0, alpha included (it was 1), as the OFX spec says of
//              a missing image (SupportExt #326, issue #504): Natron 2.5 projects saved with Shuffle 2.0 or 3.0 load
//              2.2 or 3.2, so their render of a disconnected input's alpha changes (a bug fix).
// version 4.0 only (not in Natron 2.5.0): the bounding box also includes B when it is connected, also when no
//              channel is read from it (constant outputs), since B passes its other planes through (#540); versions 2
//              and 3 keep the union of the inputs that are read, as their saved projects expect. The Copy plug-in
//              has the bounding box choices (union, B or A).
// versions 2.2, 3.2 and 4.0: an Output Components or Output Bit Depth value that is not an option (a corrupt project)
//              fails the render with an error, instead of reading out of bounds (#499), and an Output Premult value
//              that is not an option is Unpremultiplied (#506).
// versions 3.2 and 4.0: in the general context, the time domain is the union of the frame ranges of the connected
//              inputs (A and B, both optional), the spec's rule applied to them; with neither connected, the host
//              decides. A host that follows the OFX spec counted only the non-optional inputs: none, an infinite time
//              domain (Natron#3010). Version 2, where A is mandatory, keeps the host's default.
// version 3.2 (not in Natron 2.5.0, fixed in place): on hosts without the multiplane suites, the bounding box and
//              the identity follow the inputs that the render reads, A and B swapped: with only A or only B connected,
//              the output was empty, or had the box of the input that no channel reads (issue #716).
// versions 2.2 and 3.2 (not in Natron 2.5.0, fixed in place) and 4.0: with the multiplane suites, the R channel
//              (Color.R) of an Alpha-only input is its alpha in versions 2 and 3, as in Natron 2.5.0, so that its
//              projects render as before, and 0 in version 4, since the input has no red; G and B are 0 and A is the
//              alpha in every version (SupportExt#465).
#define kPluginVersionMajor 4 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 2 // the minor version of the obsolete version 2
#define kPluginVersionMinorV3 2 // the minor version of the obsolete version 3

// version 3: B is the default input (passed through when the plug-in is disabled)
static constexpr unsigned kVersionDefaultB = 3;
// version 4: on hosts without the multiplane suites, the A channels read A (version 3 swapped A and B)
static constexpr unsigned kVersionUnswappedAB = 4;
// version 4: with the multiplane suites, the channel defaults are found by their labels (issue #405)
static constexpr unsigned kVersionChannelDefaultsByLabel = 4;
// version 4: the bounding box includes B when it is connected (see the History above, #540)
static constexpr unsigned kVersionBBoxHasB = 4;
// version 4: with the multiplane suites, Color.R of an Alpha-only input is 0 (versions 2 and 3: its alpha, SupportExt#465)
static constexpr unsigned kVersionAlphaOnlyRedIs0 = 4;

// true if the version swaps A and B on hosts without the multiplane suites (version 3)
static constexpr bool
swapsAB(unsigned majorVersion)
{
    return (kVersionDefaultB <= majorVersion) && (majorVersion < kVersionUnswappedAB);
}

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths true // can convert depth
#define kRenderThreadSafety eRenderFullySafe

#define kEnableMultiPlanar true

#define kParamOutputComponents "outputComponents"
#define kParamOutputComponentsLabel "Output Components"
#define kParamOutputComponentsHint "Select what types of components the plug-in should output, this has an effect only when the Output Layer is set to the Color layer." \
    " This controls what should be the components for the Color Layer: Alpha, RGB or RGBA."
#define kParamOutputComponentsOptionRGBA "RGBA", "Output RGBA components.", "rgba"
#define kParamOutputComponentsOptionRGB "RGB", "Output RGB components.", "rgb"
#define kParamOutputComponentsOptionAlpha "Alpha", "Output alpha channel.", "alpha"

#define kParamOutputChannels "outputLayer"
#define kParamOutputChannelsLabel "Output Layer"
#define kParamOutputChannelsHint "The layer where the result of the Shuffle operation is output."


#define kParamOutputBitDepth "outputBitDepth"
#define kParamOutputBitDepthLabel "Output Bit Depth"
#define kParamOutputBitDepthHint "Bit depth of the output.\nWARNING: the conversion is linear, even for 8-bit or 16-bit depth. Use with care."
#define kParamOutputBitDepthOptionByte "Byte (8 bits)", "Output 8-bit images.", "byte"
#define kParamOutputBitDepthOptionShort "Short (16 bits)", "Output 16-bit images.", "short"
#define kParamOutputBitDepthOptionFloat "Float (32 bits)", "Output 32-bit floating-point images.", "float"

#define kParamOutputPremultiplication "outputPremult"
#define kParamOutputPremultiplicationLabel "Output Premult"
#define kParamOutputPremultiplicationHint "Set the premultiplication metadata on the output. This does not modify the data itself. The premultiplication metadata will flow downstream so that further down effects " \
    "know what kind of data to expect. By default it should be set to Unpremultiplied and you should always provide the Shuffle node " \
    "unpremultiplied data. Providing alpha-premultiplied data in input of the Shuffle may produce wrong results because of the potential loss " \
    "of the associated alpha channel."


#define kParamOutputR "outputR"
#define kParamOutputRChoice kParamOutputR "Choice"
#define kParamOutputRRefreshButton kParamOutputR "RefreshButton"
#define kParamOutputRLabel "R"
#define kParamOutputRHint "Input channel for the output red channel."

#define kParamOutputG "outputG"
#define kParamOutputGChoice kParamOutputG "Choice"
#define kParamOutputGRefreshButton kParamOutputG "RefreshButton"
#define kParamOutputGLabel "G"
#define kParamOutputGHint "Input channel for the output green channel."

#define kParamOutputB "outputB"
#define kParamOutputBChoice kParamOutputB "Choice"
#define kParamOutputBRefreshButton kParamOutputB "RefreshButton"
#define kParamOutputBLabel "B"
#define kParamOutputBHint "Input channel for the output blue channel."


#define kParamOutputA "outputA"
#define kParamOutputAChoice kParamOutputA "Choice"
#define kParamOutputARefreshButton kParamOutputA "RefreshButton"
#define kParamOutputALabel "A"
#define kParamOutputAHint "Input channel for the output alpha channel."

#ifdef OFX_EXTENSIONS_NATRON
#define kParamSetGBAFromR "setGBAFromR"
#define kParamSetGBAFromRLabelAndHint "Set GBA From R", "If checked, setting the R output channel from the GUI to the R channel of an input also sets the G, B and A output channels from the same plane."
#endif

#define kParamClipInfo "clipInfo"
#define kParamClipInfoLabel "Clip Info..."
#define kParamClipInfoHint "Display information about the inputs."

// TODO: sRGB/Rec.709 conversions for byte/short types

enum InputChannelEnum
{
    eInputChannelAR = 0,
    eInputChannelAG,
    eInputChannelAB,
    eInputChannelAA,
    eInputChannel0,
    eInputChannel1,
    eInputChannelBR,
    eInputChannelBG,
    eInputChannelBB,
    eInputChannelBA,
};

#define kClipA "A"
#define kClipB "B"

static bool gSupportsBytes  = false;
static bool gSupportsShorts = false;
static bool gSupportsFloats = false;
static bool gSupportsRGBA   = false;
static bool gSupportsRGB    = false;
static bool gSupportsAlpha  = false;
static bool gIsMultiPlanarV1 = false;
static bool gIsMultiPlanarV2 = false;
static bool gHostIsNatronVersion3OrGreater = false;
static PixelComponentEnum gOutputComponentsMap[4]; // 3 components + a sentinel at the end with ePixelComponentNone
static BitDepthEnum gOutputBitDepthMap[4]; // 3 possible bit depths + a sentinel

// The entries of gOutputComponentsMap and gOutputBitDepthMap for a value v of the Output Components or Output Bit
// Depth parameter: None if v is not an option. A value outside the tables (a corrupt project, a buggy host) is not
// used as an index, which would read out of bounds; the render fails on it (#499).
inline PixelComponentEnum
outputComponentsOf(int v)
{
    return ( 0 <= v && v < static_cast<int>( std::size(gOutputComponentsMap) ) ) ? gOutputComponentsMap[v] : ePixelComponentNone;
}

inline BitDepthEnum
outputBitDepthOf(int v)
{
    return ( 0 <= v && v < static_cast<int>( std::size(gOutputBitDepthMap) ) ) ? gOutputBitDepthMap[v] : eBitDepthNone;
}


class ShufflerBase
    : public ImageProcessor
{
protected:
    const Image *_srcImgA;
    const Image *_srcImgB;
    PixelComponentEnum _outputLayer;
    int _outputComponentCount;
    BitDepthEnum _outputBitDepth;
    std::vector<InputChannelEnum> _channelMap;

public:
    ShufflerBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImgA(NULL)
        , _srcImgB(NULL)
        , _outputLayer(ePixelComponentNone)
        , _outputComponentCount(0)
        , _outputBitDepth(eBitDepthNone)
        , _channelMap()
    {
    }

    void setSrcImg(const Image *A,
                   const Image *B) {_srcImgA = A; _srcImgB = B; }

    void setValues(PixelComponentEnum outputComponents,
                   int outputComponentCount,
                   BitDepthEnum outputBitDepth,
                   const std::vector<InputChannelEnum> &channelMap)
    {
        _outputLayer = outputComponents,
        _outputComponentCount = outputComponentCount,
        _outputBitDepth = outputBitDepth;
        assert( _outputComponentCount == (int)channelMap.size() );
        _channelMap = channelMap;
    }
};

//////////////////////////////
// PIXEL CONVERSION ROUTINES

/// maps 0-(numvals-1) to 0.-1.
template<int numvals>
static float
intToFloat(int value)
{
    return value / (float)(numvals - 1);
}

/// maps °.-1. to 0-(numvals-1)
template<int numvals>
static int
floatToInt(float value)
{
    // NaN fails both comparisons and gives 0, without a NaN test (which -ffast-math could remove)
    // (a NaN reaching the int conversion below would be undefined behaviour)
    if ( !( (value > 0) && (value < 1.) ) ) {
        return (value >= 1.) ? (numvals - 1) : 0;
    }

    return value * (numvals - 1) + 0.5f;
}

template <typename SRCPIX, typename DSTPIX>
static DSTPIX convertPixelDepth(SRCPIX pix);

///explicit template instantiations

template <>
float
convertPixelDepth(unsigned char pix)
{
    return intToFloat<65536>(pix);
}

template <>
unsigned short
convertPixelDepth(unsigned char pix)
{
    // 0x01 -> 0x0101, 0x02 -> 0x0202, ..., 0xff -> 0xffff
    return (unsigned short)( (pix << 8) + pix );
}

template <>
unsigned char
convertPixelDepth(unsigned char pix)
{
    return pix;
}

template <>
unsigned char
convertPixelDepth(unsigned short pix)
{
    // the following is from ImageMagick's quantum.h
    return (unsigned char)( ( (pix + 128UL) - ( (pix + 128UL) >> 8 ) ) >> 8 );
}

template <>
float
convertPixelDepth(unsigned short pix)
{
    return intToFloat<65536>(pix);
}

template <>
unsigned short
convertPixelDepth(unsigned short pix)
{
    return pix;
}

template <>
unsigned char
convertPixelDepth(float pix)
{
    return (unsigned char)floatToInt<256>(pix);
}

template <>
unsigned short
convertPixelDepth(float pix)
{
    return (unsigned short)floatToInt<65536>(pix);
}

template <>
float
convertPixelDepth(float pix)
{
    return pix;
}

// compute the index of the R,G,B,A components in img (-1 if absent)
static void
getSrcMapComp(const Image* img,
              int srcMapComp[4])
{
    PixelComponentEnum srcComponents = img ? img->getPixelComponents() : ePixelComponentNone;

    switch (srcComponents) {
    case ePixelComponentRGBA:
        srcMapComp[0] = 0;
        srcMapComp[1] = 1;
        srcMapComp[2] = 2;
        srcMapComp[3] = 3;
        break;
    case ePixelComponentRGB:
        srcMapComp[0] = 0;
        srcMapComp[1] = 1;
        srcMapComp[2] = 2;
        srcMapComp[3] = -1;
        break;
    case ePixelComponentAlpha:
        srcMapComp[0] = -1;
        srcMapComp[1] = -1;
        srcMapComp[2] = -1;
        srcMapComp[3] = 0;
        break;
#ifdef OFX_EXTENSIONS_NATRON
    case ePixelComponentXY:
        srcMapComp[0] = 0;
        srcMapComp[1] = 1;
        srcMapComp[2] = -1;
        srcMapComp[3] = -1;
        break;
#endif
    default:
        srcMapComp[0] = -1;
        srcMapComp[1] = -1;
        srcMapComp[2] = -1;
        srcMapComp[3] = -1;
        break;
    }
}

template <class PIXSRC, class PIXDST, int nComponentsDst>
class Shuffler
    : public ShufflerBase
{
public:
    Shuffler(ImageEffect &instance)
        : ShufflerBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        const Image* channelMapImg[nComponentsDst];
        int channelMapComp[nComponentsDst]; // channel component, or value if no image
        // R,G,B,A components for each src (A and B may have different components)
        int srcMapCompA[4];
        int srcMapCompB[4];
        getSrcMapComp(_srcImgA, srcMapCompA);
        getSrcMapComp(_srcImgB, srcMapCompB);
        for (int c = 0; c < nComponentsDst; ++c) {
            channelMapImg[c] = NULL;
            channelMapComp[c] = 0;
            switch (_channelMap[c]) {
            case eInputChannelAR:
                if ( _srcImgA && ( srcMapCompA[0] >= 0) ) {
                    channelMapImg[c] = _srcImgA;
                    channelMapComp[c] = srcMapCompA[0];     // srcImg may not have R!!!
                }
                break;
            case eInputChannelAG:
                if ( _srcImgA && ( srcMapCompA[1] >= 0) ) {
                    channelMapImg[c] = _srcImgA;
                    channelMapComp[c] = srcMapCompA[1];
                }
                break;
            case eInputChannelAB:
                if ( _srcImgA && ( srcMapCompA[2] >= 0) ) {
                    channelMapImg[c] = _srcImgA;
                    channelMapComp[c] = srcMapCompA[2];
                }
                break;
            case eInputChannelAA:
                if ( _srcImgA && ( srcMapCompA[3] >= 0) ) {
                    channelMapImg[c] = _srcImgA;
                    channelMapComp[c] = srcMapCompA[3];
                }
                break;
            case eInputChannel0:
                channelMapComp[c] = 0;
                break;
            case eInputChannel1:
                channelMapComp[c] = 1;
                break;
            case eInputChannelBR:
                if ( _srcImgB && ( srcMapCompB[0] >= 0) ) {
                    channelMapImg[c] = _srcImgB;
                    channelMapComp[c] = srcMapCompB[0];
                }
                break;
            case eInputChannelBG:
                if ( _srcImgB && ( srcMapCompB[1] >= 0) ) {
                    channelMapImg[c] = _srcImgB;
                    channelMapComp[c] = srcMapCompB[1];
                }
                break;
            case eInputChannelBB:
                if ( _srcImgB && ( srcMapCompB[2] >= 0) ) {
                    channelMapImg[c] = _srcImgB;
                    channelMapComp[c] = srcMapCompB[2];
                }
                break;
            case eInputChannelBA:
                if ( _srcImgB && ( srcMapCompB[3] >= 0) ) {
                    channelMapImg[c] = _srcImgB;
                    channelMapComp[c] = srcMapCompB[3];
                }
                break;
            } // switch
        }
        // now compute the transformed image, component by component
        for (int c = 0; c < nComponentsDst; ++c) {
            const Image* srcImg = channelMapImg[c];
            int srcComp = channelMapComp[c];

            for (int y = procWindow.y1; y < procWindow.y2; y++) {
                if ( _effect.abort() ) {
                    break;
                }

                PIXDST *dstPix = (PIXDST *) _dstImg->getPixelAddress(procWindow.x1, y);

                for (int x = procWindow.x1; x < procWindow.x2; x++) {
                    PIXSRC *srcPix = (PIXSRC *)  (srcImg ? srcImg->getPixelAddress(x, y) : 0);
                    // if there is a srcImg but we are outside of its RoD, it should be considered black and transparent
                    dstPix[c] = srcImg ? convertPixelDepth<PIXSRC, PIXDST>(srcPix ? srcPix[srcComp] : 0) : convertPixelDepth<float, PIXDST>(srcComp);
                    dstPix += nComponentsDst;
                }
            }
        }
    } // multiThreadProcessImages
};

struct InputPlaneChannel
{
    Image* img;
    int channelIndex;
    bool fillZero;

    InputPlaneChannel() : img(NULL), channelIndex(-1), fillZero(true) {}
};

class MultiPlaneShufflerBase
    : public ImageProcessor
{
protected:

    int _outputComponentCount;
    BitDepthEnum _outputBitDepth;
    int _nComponentsDst;
    std::vector<InputPlaneChannel> _inputPlanes;

public:
    MultiPlaneShufflerBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _outputComponentCount(0)
        , _outputBitDepth(eBitDepthNone)
        , _nComponentsDst(0)
        , _inputPlanes(_nComponentsDst)
    {
    }

    void setValues(int outputComponentCount,
                   BitDepthEnum outputBitDepth,
                   const std::vector<InputPlaneChannel>& planes)
    {
        _outputComponentCount = outputComponentCount,
        _outputBitDepth = outputBitDepth;
        _inputPlanes = planes;
    }
};


template <class PIXSRC, class PIXDST, int nComponentsDst>
class MultiPlaneShuffler
    : public MultiPlaneShufflerBase
{
public:
    MultiPlaneShuffler(ImageEffect &instance)
        : MultiPlaneShufflerBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(_inputPlanes.size() == nComponentsDst);
        // now compute the transformed image, component by component

        int srcChannels[nComponentsDst];
        for (int c = 0; c < nComponentsDst; ++c) {
            const Image* srcImg = _inputPlanes[c].img;
            srcChannels[c] = _inputPlanes[c].channelIndex;
            if (!srcImg) {
                srcChannels[c] = _inputPlanes[c].fillZero ? 0 : 1;
            }
            assert( !srcImg || ( srcChannels[c] >= 0 && srcChannels[c] < srcImg->getPixelComponentCount() ) );

        }

        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIXDST *dstPix = (PIXDST *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {

                for (int c = 0; c < nComponentsDst; ++c) {
                    // if there is a srcImg but we are outside of its RoD, it should be considered black and transparent
                    PIXSRC *srcPix = (PIXSRC *)  (_inputPlanes[c].img ? _inputPlanes[c].img->getPixelAddress(x, y) : 0);

                    if (!_inputPlanes[c].img) {
                        // No input image: this is a constant value.
                        // Use constant value depending on fillZero
                        dstPix[c] = convertPixelDepth<float, PIXDST>(srcChannels[c]);
                    } else {
                        // Be black and transparent if we are outside of _inputPlanes[c].img's RoD
                        dstPix[c] = convertPixelDepth<PIXSRC, PIXDST>(srcPix ? srcPix[srcChannels[c]] : 0);
                    }

                }
                dstPix += nComponentsDst;

            }
        }
    }
    
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class ShufflePlugin
    : public MultiPlane::MultiPlaneEffect
{
public:
    /** @brief ctor */
    ShufflePlugin(OfxImageEffectHandle handle,
                  ContextEnum context,
                  unsigned int majorVersion)
        : MultiPlane::MultiPlaneEffect(handle)
        , _majorVersion(majorVersion)
        , _isFilterContext(context == eContextFilter)
        , _dstClip(NULL)
        , _srcClipDefault(NULL)
        , _srcClipOther(NULL)
        , _srcClipA(NULL)
        , _srcClipB(NULL)
        , _outputLayer(NULL)
        , _outputBitDepth(NULL)
        , _channelParam()
        , _outputComponents(NULL)
        , _setGBAFromR(NULL)
    {
        setAlphaOnlyRedIsAlpha(_majorVersion < kVersionAlphaOnlyRedIs0);
        _channelStringParam[0] = _channelStringParam[1] = _channelStringParam[2] = _channelStringParam[3] = 0;
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (1 <= _dstClip->getPixelComponentCount() && _dstClip->getPixelComponentCount() <= 4) );
        _srcClipDefault = fetchClip(context == eContextGeneral ? (_majorVersion < kVersionDefaultB ? kClipA : kClipB) : kOfxImageEffectSimpleSourceClipName);
        // the A and B inputs are optional (no components if disconnected)
        assert( _srcClipDefault && (!_srcClipDefault->isConnected() || (1 <= _srcClipDefault->getPixelComponentCount() && _srcClipDefault->getPixelComponentCount() <= 4)) );
        if (context == eContextGeneral) {
            _srcClipOther = fetchClip(_majorVersion < kVersionDefaultB ? kClipB : kClipA);
            // the A and B inputs are optional (no components if disconnected)
            assert( _srcClipOther && (!_srcClipOther->isConnected() || (1 <= _srcClipOther->getPixelComponentCount() && _srcClipOther->getPixelComponentCount() <= 4)) );
            _srcClipA = _majorVersion < kVersionDefaultB ? _srcClipDefault : _srcClipOther;
            _srcClipB = _majorVersion < kVersionDefaultB ? _srcClipOther : _srcClipDefault;
        } else {
            // The filter context only has the Source and Output clips: the A and B channels both read Source
            _srcClipA = _srcClipB = _srcClipDefault;
        }
        if (gIsMultiPlanarV1 || gIsMultiPlanarV2) {
            _outputLayer = fetchChoiceParam(kParamOutputChannels);
        }
        if (getImageEffectHostDescription()->supportsMultipleClipDepths) {
            _outputBitDepth = fetchChoiceParam(kParamOutputBitDepth);
        }
        _channelParam[0] = fetchChoiceParam(kParamOutputR);
        _channelParam[1] = fetchChoiceParam(kParamOutputG);
        _channelParam[2] = fetchChoiceParam(kParamOutputB);
        _channelParam[3] = fetchChoiceParam(kParamOutputA);
        try {
            if (paramExists(kParamOutputRChoice)) {
                _channelStringParam[0] = fetchStringParam(kParamOutputRChoice);
                _channelStringParam[1] = fetchStringParam(kParamOutputGChoice);
                _channelStringParam[2] = fetchStringParam(kParamOutputBChoice);
                _channelStringParam[3] = fetchStringParam(kParamOutputAChoice);
            }
        } catch (...) {

        }

        _outputComponents = fetchChoiceParam(kParamOutputComponents);

        if (gIsMultiPlanarV1 || gIsMultiPlanarV2) {
            // each menu keeps its selected option when the input loses that layer (keepMissingOption): the render then
            // fails, rather than reading the option that the host selects in its place (Natron 2.6 selects the default)
            std::vector<Clip*> abClips;
            abClips.push_back(_srcClipA);
            if (_srcClipB != _srcClipA) {
                // not in the filter context, where both are Source
                abClips.push_back(_srcClipB);
            }
            {
                FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                args.dependsClips = abClips;
                fetchDynamicMultiplaneChoiceParameter(kParamOutputR, args);
            }
            {
                FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                args.dependsClips = abClips;
                fetchDynamicMultiplaneChoiceParameter(kParamOutputG, args);
            }
            {
                FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                args.dependsClips = abClips;
                fetchDynamicMultiplaneChoiceParameter(kParamOutputB, args);
            }
            {
                FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                args.dependsClips = abClips;
                fetchDynamicMultiplaneChoiceParameter(kParamOutputA, args);
            }
            {
                FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForOutputPlane(/*keepMissingOption=*/ true);
                args.dependsClips.push_back(_srcClipDefault);
                fetchDynamicMultiplaneChoiceParameter(kParamOutputChannels, args);
            }
            onAllParametersFetched();
        }

        _outputPremult = fetchChoiceParam(kParamOutputPremultiplication);

        _setGBAFromR = fetchBooleanParam(kParamSetGBAFromR);

        // finally
        syncPrivateData();
    }

private:

    void setChannelsFromRed(double time);

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* override is identity */
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;

    /* the union of the connected inputs' frame ranges, in the general context */
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;

    /** @brief get the clip preferences */
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /* override changedParam */
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        onMetadataChanged(timeLineGetTime(), NULL);
    }

private:

    bool isIdentityInternal(double time, Clip*& identityClip);
    // On hosts without the multiplane suites, the inputs that the A and B channels read: A and B, swapped in version 3
    // (as in setupAndProcess(), kept so that version 3 projects render the same)
    struct ReadClips
    {
        Clip* a; // the input that the A channels read
        Clip* b; // the input that the B channels read
    };
    ReadClips readClipsAB() const
    {
        if ( swapsAB(_majorVersion) ) {
            return { _srcClipB, _srcClipA };
        }

        return { _srcClipA, _srcClipB };
    }
    bool isIdentityChannels(double time, Clip*& identityClip);

    void updateInputChannelsVisibility(const MultiPlane::ImagePlaneDesc& plane);


    /* internal render function */
    template <class DSTPIX, int nComponentsDst>
    void renderInternalForDstBitDepth(const RenderArguments &args, BitDepthEnum srcBitDepth, const MultiPlane::ImagePlaneDesc &dstPlane, Image* dstImage);

    template <int nComponentsDst>
    void renderInternal(const RenderArguments &args, BitDepthEnum srcBitDepth, BitDepthEnum dstBitDepth, const MultiPlane::ImagePlaneDesc &dstPlane, Image* dstImage);

    /* set up and run a processor */
    void setupAndProcess(ShufflerBase &, const RenderArguments &args, Image* dstImage);
    void setupAndProcessMultiPlane(MultiPlaneShufflerBase &, const RenderArguments &args, Image* dstImage);

    MultiPlane::ImagePlaneDesc getPlaneFromOutputComponents(double time) const;

    // The components of the color plane of the output: the outputComponents parameter, except in the filter
    // context, where "a plugin cannot change the component type of the Output clip, it will always be the same
    // as the Source clip" (ofxImageEffectContexts.rst).
    PixelComponentEnum getOutputComponents(double time) const
    {
        if (_isFilterContext) {
            return _srcClipDefault ? _srcClipDefault->getPixelComponents() : ePixelComponentNone;
        }

        return outputComponentsOf(_outputComponents->getValueAtTime(time));
    }

    MultiPlane::ImagePlaneDesc getDstPixelComps(double time);

    void updateOutputParamsVisibility(const MultiPlane::ImagePlaneDesc& plane);

    // This is called by Natron 3 in clipChanged on the outputClip: it replaces getClipPreferences since the results
    // of getClipPreferences are cached and thus it is not always called.
    // @param dstPlaneOut [out] If non null, will be set to the plane written to in output
    void onMetadataChanged(double time, MultiPlane::ImagePlaneDesc* dstPlaneOut);

    const unsigned int _majorVersion;
    bool _isFilterContext;

    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClipDefault; // B (A before version 3), or Source in the filter context
    Clip *_srcClipOther; // A (B before version 3), or NULL in the filter context
    Clip *_srcClipA; // A, or Source in the filter context
    Clip *_srcClipB; // B, or Source in the filter context

    // The output plane selected by the user
    ChoiceParam *_outputLayer;
    ChoiceParam *_outputBitDepth;

    // The input plane for each channel
    ChoiceParam* _channelParam[4];
    StringParam* _channelStringParam[4];

    // Components type when the output layer is the color plane (Alpha - RGB - RGBA)
    ChoiceParam *_outputComponents;
    ChoiceParam *_outputPremult;

    BooleanParam* _setGBAFromR;
};

OfxStatus
ShufflePlugin::getClipComponents(const ClipComponentsArguments& args,
                                 ClipComponentsSetter& clipComponents)
{
    assert(gIsMultiPlanarV2 || gIsMultiPlanarV1);
    // The layers of the menus that the render reads (setupAndProcessMultiPlane()): the output layer, then the
    // channel of each output component, A alone for a one-channel output. Not MultiPlaneEffect::getClipComponents(),
    // which fails for any menu that names a layer or channel that its input lacks, even one that the output doesn't
    // read (A on an RGB output). A failure posts the render's error as soon as the layer goes missing: a host may
    // render nothing once this action fails (Natron takes its default planes and calls the render all the same).
    std::set<std::pair<Clip*, std::string> > requested;
    // false, with the error message, if the menu's channel or layer is missing; else requests its layer (*plane) on
    // its clip, unless it is a constant, None, or no layer
    const auto request = [&](const ChoiceParam* param, MultiPlane::ImagePlaneDesc* plane, const char* message) {
        Clip* clip = nullptr;
        int channelIndex = -1;
        const MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(args.time, param->getName(), &clip, plane, &channelIndex);
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
            setPersistentMessage(Message::eMessageError, "", message);

            return false;
        }
        if ( ( (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedPlane) ||
               (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane) ) &&
             clip && (plane->getNumComponents() > 0) ) {
            const std::string ofxPlane = MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(*plane);
            if ( requested.insert( std::make_pair(clip, ofxPlane) ).second ) {
                clipComponents.addClipPlane(*clip, ofxPlane);
            }
        }

        return true;
    };
    MultiPlane::ImagePlaneDesc dstPlane;
    if ( !request(_outputLayer, &dstPlane, kMessageMissingOutputLayer) ) {
        return kOfxStatFailed;
    }
    // the components of the output image, which the render reads: those of the Output clip for the color layer (its
    // clip preferences, XY included), else the layer's
    const int dstNComps = dstPlane.isColorPlane() ? _dstClip->getPixelComponentCount() : dstPlane.getNumComponents();
    for (int i = 0; i < dstNComps; ++i) {
        MultiPlane::ImagePlaneDesc plane;
        if ( !request( (dstNComps == 1) ? _channelParam[3] : _channelParam[i], &plane, kMessageMissingChannels ) ) {
            return kOfxStatFailed;
        }
    }
    clipComponents.setPassThroughClip(_srcClipDefault, args.time, args.view);

    return kOfxStatOK;
}

struct IdentityChoiceData
{
    Clip* clip;
    MultiPlane::ImagePlaneDesc plane;
    int index;

    IdentityChoiceData()
    : clip(NULL)
    , plane()
    , index(-1)
    {

    }
};

// An identity also needs the output's bounding box (getRegionOfDefinition()) to be that of the identity clip.
bool
ShufflePlugin::isIdentityInternal(double time,
                                  Clip*& identityClip)
{
    if ( !isIdentityChannels(time, identityClip) ) {
        return false;
    }

    // version 4: the box also has B, if it is connected
    return (_majorVersion < kVersionBBoxHasB) || (identityClip == _srcClipB) || !_srcClipB->isConnected();
}

bool
ShufflePlugin::isIdentityChannels(double time,
                                  Clip*& identityClip)
{
    PixelComponentEnum dstComponents = _dstClip ? _dstClip->getPixelComponents() : ePixelComponentNone;

    if (!gIsMultiPlanarV2 && !gIsMultiPlanarV1) {
        InputChannelEnum r = InputChannelEnum( _channelParam[0]->getValueAtTime(time) );
        InputChannelEnum g = InputChannelEnum( _channelParam[1]->getValueAtTime(time) );
        InputChannelEnum b = InputChannelEnum( _channelParam[2]->getValueAtTime(time) );
        InputChannelEnum a = InputChannelEnum( _channelParam[3]->getValueAtTime(time) );

        // the inputs that the A and B channels read (swapped in version 3, see readClipsAB())
        const ReadClips read = readClipsAB();
        Clip* const readA = read.a;
        Clip* const readB = read.b;
        if ( (r == eInputChannelAR) && (g == eInputChannelAG) && (b == eInputChannelAB) && (a == eInputChannelAA) && readA && (readA->getPixelComponents() == dstComponents) ) {
            identityClip = readA;

            return true;
        }
        if ( (r == eInputChannelBR) && (g == eInputChannelBG) && (b == eInputChannelBB) && (a == eInputChannelBA) && readB && (readB->getPixelComponents() == dstComponents) ) {
            identityClip = readB;

            return true;
        }

        return false;
    } else {
        IdentityChoiceData data[4];

        MultiPlane::ImagePlaneDesc dstPlane;
        {
            OFX::Clip* clip = 0;
            int channelIndex = -1;
            MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(time, _outputLayer->getName(), &clip, &dstPlane, &channelIndex);
            if (stat != MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedPlane) {
                return false;
            }
        }
        

        // The A choice is written only if the output has an alpha channel (RGBA or Alpha).
        // The components of the color plane are those of the outputComponents parameter (see
        // getClipPreferences()), not those of dstPlane: its plane was listed when the channel menus were
        // built, i.e. with the Output clip components that the host had before applying our clip
        // preferences (e.g. RGB when the inputs are RGB and Alpha, although the output is RGBA).
        const PixelComponentEnum dstColorComponents = getOutputComponents(time);
        if ( dstPlane.isColorPlane() && (dstColorComponents == ePixelComponentAlpha) ) {
            // an Alpha output only gets the A choice (R, G and B are not written): an identity if A is the alpha
            // of an Alpha input, which then has the components of the output (an RGBA input is not an Alpha output)
            IdentityChoiceData& alpha = data[3];
            if ( (getPlaneNeeded(time, _channelParam[3]->getName(), &alpha.clip, &alpha.plane, &alpha.index) !=
                  MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane) ||
                 !alpha.clip || !alpha.plane.isColorPlane() || (alpha.index != alpha.plane.getNumComponents() - 1) ||
                 (alpha.clip->getPixelComponents() != ePixelComponentAlpha) ) {
                return false;
            }
            identityClip = alpha.clip;

            return true;
        }
        const bool dstHasAlpha = dstPlane.isColorPlane() && (dstColorComponents == ePixelComponentRGBA);
        const int nChannelsChecked = dstHasAlpha ? 4 : 3;
        int expectedIndex = -1;
        for (int i = 0; i < nChannelsChecked; ++i) {
            MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(time, _channelParam[i]->getName(), &data[i].clip, &data[i].plane, &data[i].index);

            if (stat != MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane) {
                return false;
            }
            if ( !data[i].plane.isColorPlane() ) {
                // a channel of another plane is written to the output: no identity, whatever its index in
                // its plane (the only channel of a one-channel plane has index 0)
                return false;
            }
            if (i == 0) {
                if (data[0].index != 0) {
                    // e.g. R, G, B read G, B, A: the channels are shifted
                    return false;
                }
            } else {
                if ( (data[i].index != expectedIndex) || (data[i].plane != data[0].plane) ||
                     ( data[i].clip != data[0].clip) ) {
                    return false;
                }
            }
            expectedIndex = data[i].index + 1;
        }

        // 2 planes might not be equal but be the color plane (e.g RGB and RGBA)
        if (data[0].plane != dstPlane && data[0].plane.isColorPlane() != dstPlane.isColorPlane()) {
            return false;
        }
        // the color plane of the identity clip must have the components of the output, as without the multiplane
        // suites: an RGBA input is not an identity of an RGB output
        if ( dstPlane.isColorPlane() && ( !data[0].clip || (data[0].clip->getPixelComponents() != dstColorComponents) ) ) {
            return false;
        }
        identityClip = data[0].clip;

        return true;
    }
} // ShufflePlugin::isIdentityChannels

bool
ShufflePlugin::isIdentity(const IsIdentityArguments &args,
                          Clip * &identityClip,
                          double & /*identityTime*/
                          , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;

    return isIdentityInternal(time, identityClip);
}

// The OFX spec only calls kOfxImageEffectActionGetTimeDomain in the general context, and its default counts only the
// non-optional inputs: from version 3, A and B are both optional (its default would be infinite); in version 2, A is
// mandatory and the default is its frame range
bool
ShufflePlugin::getTimeDomain(OfxRangeD &range)
{
    if ( (getContext() != eContextGeneral) || (_majorVersion < kVersionDefaultB) ) {
        return false;
    }

    return ofxsTimeDomainUnionOfConnectedClips({ _srcClipA, _srcClipB }, range);
}

bool
ShufflePlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                     OfxRectD &rod)
{
    const double time = args.time;
    Clip* identityClip = 0;

    if ( isIdentityInternal(time, identityClip) && identityClip ) {
        rod = identityClip->getRegionOfDefinition(args.time);

        return true;
    }

    // compute the union of the RoDs (may be empty if clips are not connected)
    Clip * srcClipA = _srcClipA;
    Clip * srcClipB = _srcClipB;
    bool useA = false;
    bool useB = false;

    if (!gIsMultiPlanarV2 && !gIsMultiPlanarV1) {
        // the inputs that the A and B channels read (swapped in version 3, see readClipsAB())
        const ReadClips read = readClipsAB();
        srcClipA = read.a;
        srcClipB = read.b;
        for (int i = 0; i < 4; ++i) {
            InputChannelEnum c = InputChannelEnum( _channelParam[i]->getValueAtTime(time) );

            if ( (c == eInputChannelAR) || (c == eInputChannelAG) || (c == eInputChannelAB) || (c == eInputChannelAA) ) {
                useA = true;
            }
            if ( (c == eInputChannelBR) || (c == eInputChannelBG) || (c == eInputChannelBB) || (c == eInputChannelBA) ) {
                useB = true;
            }
        }
    } else {
        for (int i = 0; i < 4; ++i) {
            Clip* clip;
            MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(time, _channelParam[i]->getName(), &clip, NULL, NULL);
            if (stat != MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane) {
                continue;
            }
            if (clip == srcClipA) {
                useA = true;
            }
            if (clip == srcClipB) {
                useB = true;
            }
        }
    }

    if (_majorVersion >= kVersionBBoxHasB) {
        // version 4: B passes its other planes through, so it is in the box
        useB = true;
    }
    const bool srcClipAConnected = srcClipA && srcClipA->isConnected();
    const bool srcClipBConnected = srcClipB && srcClipB->isConnected();

    if ( (useA && srcClipAConnected) && (useB && srcClipBConnected) ) {
        OfxRectD rodA = srcClipA->getRegionOfDefinition(args.time);
        OfxRectD rodB = srcClipB->getRegionOfDefinition(args.time);
        Coords::rectBoundingBox(rodA, rodB, &rod);

        return true;
    } else if (useA && srcClipAConnected) {
        rod = srcClipA->getRegionOfDefinition(args.time);

        return true;
    } else if (useB && srcClipBConnected) {
        rod = srcClipB->getRegionOfDefinition(args.time);

        return true;
    }

    // empty RoD
    rod.x1 = rod.y1 = rod.x2 = rod.y2 = 0;

    return true;
}

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */


/* set up and run a processor */
void
ShufflePlugin::setupAndProcess(ShufflerBase &processor,
                               const RenderArguments &args,
                               Image* dst)
{

    const double time = args.time;
    PixelComponentEnum dstComponents  = dst->getPixelComponents();
    checkBadRenderScaleOrField(dst, args);


    InputChannelEnum r, g, b, a;
    // compute the components mapping tables
    std::vector<InputChannelEnum> channelMap;
    auto_ptr<const Image> srcA( ( _srcClipA && _srcClipA->isConnected() ) ?
                                _srcClipA->fetchImage(args.time) : 0 );
    // in the filter context, A and B are both the Source clip: fetch its image once
    auto_ptr<const Image> srcB( ( _srcClipB && (_srcClipB != _srcClipA) && _srcClipB->isConnected() ) ?
                                _srcClipB->fetchImage(args.time) : 0 );
    const Image* srcImgA = srcA.get();
    const Image* srcImgB = (_srcClipB == _srcClipA) ? srcImgA : srcB.get();
    BitDepthEnum srcBitDepth = eBitDepthNone;
# ifndef NDEBUG
    BitDepthEnum dstBitDepth    = dst->getPixelDepth();
# endif
    // the processor reads A and B with one depth: check it in release builds too (issue #234)
    if (srcImgA) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(srcImgA, args);
# endif
        srcBitDepth      = srcImgA->getPixelDepth();
        assert(_srcClipA && _srcClipA->getPixelComponents() == srcImgA->getPixelComponents());
    }

    if (srcImgB) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(srcImgB, args);
# endif
        BitDepthEnum srcBBitDepth      = srcImgB->getPixelDepth();
        assert(_srcClipB && _srcClipB->getPixelComponents() == srcImgB->getPixelComponents());
        // both input must have the same bit depth (components may differ, see getClipPreferences())
        if ( (srcBitDepth != eBitDepthNone) && (srcBitDepth != srcBBitDepth) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
        srcBitDepth = srcBBitDepth;
    }

    r = (InputChannelEnum)_channelParam[0]->getValueAtTime(time);
    g = (InputChannelEnum)_channelParam[1]->getValueAtTime(time);
    b = (InputChannelEnum)_channelParam[2]->getValueAtTime(time);
    a = (InputChannelEnum)_channelParam[3]->getValueAtTime(time);


    switch (dstComponents) {
    case ePixelComponentRGBA:
        channelMap.resize(4);
        channelMap[0] = r;
        channelMap[1] = g;
        channelMap[2] = b;
        channelMap[3] = a;
        break;
#ifdef OFX_EXTENSIONS_NATRON
    case ePixelComponentXY:
        channelMap.resize(2);
        channelMap[0] = r;
        channelMap[1] = g;
        break;
#endif
    case ePixelComponentRGB:
        channelMap.resize(3);
        channelMap[0] = r;
        channelMap[1] = g;
        channelMap[2] = b;
        break;
    case ePixelComponentAlpha:
        channelMap.resize(1);
        channelMap[0] = a;
        break;
    default:
        channelMap.resize(0);
        break;
    }
    if ( swapsAB(_majorVersion) ) {
        // Version 3 read the A channels from the B image and the B channels from the A image
        // (and swapped A and B in isIdentityChannels()): kept so that version 3 projects render the same
        std::swap(srcImgA, srcImgB);
    }
    processor.setSrcImg(srcImgA, srcImgB);

    PixelComponentEnum outputComponents = _isFilterContext ? dstComponents : outputComponentsOf(_outputComponents->getValueAtTime(time));
    assert(dstComponents == outputComponents);
    // no input image (all inputs disconnected): the output depth is the one of the output image
    BitDepthEnum outputBitDepth = (srcBitDepth != eBitDepthNone) ? srcBitDepth : dst->getPixelDepth();
    if (getImageEffectHostDescription()->supportsMultipleClipDepths) {
        outputBitDepth = outputBitDepthOf(_outputBitDepth->getValueAtTime(time));
    }
    assert(outputBitDepth == dstBitDepth);
    int outputComponentCount = dst->getPixelComponentCount();

    processor.setValues(outputComponents, outputComponentCount, outputBitDepth, channelMap);

    processor.setDstImg(dst);
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // ShufflePlugin::setupAndProcess

class InputImagesHolder_RAII
{
    std::vector<Image*> images;

public:

    InputImagesHolder_RAII()
        : images()
    {
    }

    void appendImage(Image* img)
    {
        images.push_back(img);
    }

    ~InputImagesHolder_RAII()
    {
        for (std::size_t i = 0; i < images.size(); ++i) {
            delete images[i];
        }
    }

    // owns the images: not copyable (C.21)
    InputImagesHolder_RAII(const InputImagesHolder_RAII&) = delete;
    InputImagesHolder_RAII& operator=(const InputImagesHolder_RAII&) = delete;
};

void
ShufflePlugin::setupAndProcessMultiPlane(MultiPlaneShufflerBase & processor,
                                         const RenderArguments &args,
                                         Image* dst)
{
    const double time = args.time;
    
    checkBadRenderScaleOrField(dst, args);


    InputImagesHolder_RAII imagesHolder;
    BitDepthEnum srcBitDepth = eBitDepthNone;
    std::map<Clip*, std::map<std::string, Image*> > fetchedPlanes;
    std::vector<InputPlaneChannel> planes;
    int dstNComps = dst->getPixelComponentCount();
    for (int i = 0; i < dstNComps; ++i) {
        InputPlaneChannel p;
        Clip* clip = 0;
        MultiPlane::ImagePlaneDesc plane;
        MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(time, dstNComps == 1 ? _channelParam[3]->getName() : _channelParam[i]->getName(), &clip, &plane, &p.channelIndex);
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
            setPersistentMessage(Message::eMessageError, "", kMessageMissingChannels);
            throwSuiteStatusException(kOfxStatFailed);
            return;
        }


        p.img = 0;
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant0 || (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedChannelInPlane && plane.getNumComponents() == 0)) {
            p.fillZero = true;
        } else if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant1) {
            p.fillZero = false;
        } else {
            std::map<std::string, Image*>& clipPlanes = fetchedPlanes[clip];
            std::string ofxPlaneString = MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(plane);
            std::map<std::string, Image*>::iterator foundPlane = clipPlanes.find(ofxPlaneString);
            if ( foundPlane != clipPlanes.end() ) {
                p.img = foundPlane->second;
            } else {
                p.img = clip->fetchImagePlane( args.time, args.renderView, ofxPlaneString.c_str() );
                if (p.img) {
                    clipPlanes.insert( std::make_pair(ofxPlaneString, p.img) );
                    imagesHolder.appendImage(p.img);
                }
            }
        }

        if (p.img) {
            checkBadRenderScaleOrField(p.img, args);
            if (srcBitDepth == eBitDepthNone) {
                srcBitDepth = p.img->getPixelDepth();
            } else {
                // both input must have the same bit depth and components
                if ( (srcBitDepth != eBitDepthNone) && ( srcBitDepth != p.img->getPixelDepth() ) ) {
                    throwSuiteStatusException(kOfxStatErrImageFormat);
                }
            }
            if ( (p.channelIndex < 0) || ( p.channelIndex >= (int)p.img->getPixelComponentCount() ) ) {
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
        planes.push_back(p);
    }

    BitDepthEnum outputBitDepth = srcBitDepth;
    if (getImageEffectHostDescription()->supportsMultipleClipDepths) {
        outputBitDepth = outputBitDepthOf(_outputBitDepth->getValueAtTime(time));
    }

    processor.setValues(dstNComps, outputBitDepth, planes);

    processor.setDstImg(dst);
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // ShufflePlugin::setupAndProcessMultiPlane

template <class DSTPIX, int nComponentsDst>
void
ShufflePlugin::renderInternalForDstBitDepth(const RenderArguments &args,
                                            BitDepthEnum srcBitDepth,
                                            const MultiPlane::ImagePlaneDesc &/*dstPlane*/,
                                            Image* dstImage)
{
    if (!gIsMultiPlanarV2 && !gIsMultiPlanarV1) {
        switch (srcBitDepth) {
        case eBitDepthUByte: {
            Shuffler<unsigned char, DSTPIX, nComponentsDst> fred(*this);
            setupAndProcess(fred, args, dstImage);
            break;
        }
        case eBitDepthUShort: {
            Shuffler<unsigned short, DSTPIX, nComponentsDst> fred(*this);
            setupAndProcess(fred, args, dstImage);
            break;
        }
        case eBitDepthFloat: {
            Shuffler<float, DSTPIX, nComponentsDst> fred(*this);
            setupAndProcess(fred, args, dstImage);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    } else {
        switch (srcBitDepth) {
        case eBitDepthUByte: {
            MultiPlaneShuffler<unsigned char, DSTPIX, nComponentsDst> fred(*this);
            setupAndProcessMultiPlane(fred, args, dstImage);
            break;
        }
        case eBitDepthUShort: {
            MultiPlaneShuffler<unsigned short, DSTPIX, nComponentsDst> fred(*this);
            setupAndProcessMultiPlane(fred, args, dstImage);
            break;
        }
        case eBitDepthFloat: {
            MultiPlaneShuffler<float, DSTPIX, nComponentsDst> fred(*this);
            setupAndProcessMultiPlane(fred, args, dstImage);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
}

// the internal render function
template <int nComponentsDst>
void
ShufflePlugin::renderInternal(const RenderArguments &args,
                              BitDepthEnum srcBitDepth,
                              BitDepthEnum dstBitDepth,
                              const MultiPlane::ImagePlaneDesc &dstPlane, Image* dstImage)
{
    switch (dstBitDepth) {
    case eBitDepthUByte:
        renderInternalForDstBitDepth<unsigned char, nComponentsDst>(args, srcBitDepth, dstPlane, dstImage);
        break;
    case eBitDepthUShort:
        renderInternalForDstBitDepth<unsigned short, nComponentsDst>(args, srcBitDepth, dstPlane, dstImage);
        break;
    case eBitDepthFloat:
        renderInternalForDstBitDepth<float, nComponentsDst>(args, srcBitDepth, dstPlane, dstImage);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
ShufflePlugin::render(const RenderArguments &args)
{
    // the error of a previous render or of getClipComponents(): this render sets it again if it still holds (the
    // layer may come back upstream, which changes no parameter or clip of this node)
    clearPersistentMessage();
    assert (_srcClipDefault && _srcClipA && _srcClipB && _dstClip);
    if (!_srcClipDefault || !_srcClipA || !_srcClipB || !_dstClip) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    const double time = args.time;
    // Output Components or Output Bit Depth values that are not options (a corrupt project): fail (#499)
    const bool known =
        (_isFilterContext || outputComponentsOf(_outputComponents->getValueAtTime(time)) != ePixelComponentNone) &&
        ( !getImageEffectHostDescription()->supportsMultipleClipDepths ||
          (outputBitDepthOf(_outputBitDepth->getValueAtTime(time)) != eBitDepthNone) );
    ofxsRenderFailsUnless(*this, known, "Unknown output components or bit depth");
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();
#ifdef DEBUG
    // Follow the OpenFX spec:
    // check that dstComponents is consistent with the result of getClipPreferences
    // (@see getClipPreferences).
    if (!gIsMultiPlanarV2 && !gIsMultiPlanarV1) {
        // set the components of _dstClip
        PixelComponentEnum outputComponents = _isFilterContext ? dstComponents : outputComponentsOf(_outputComponents->getValueAtTime(time));
        assert(dstComponents == outputComponents);
    }

    if (getImageEffectHostDescription()->supportsMultipleClipDepths) {
        // set the bitDepth of _dstClip
        BitDepthEnum outputBitDepth = outputBitDepthOf(_outputBitDepth->getValueAtTime(time));
        assert(dstBitDepth == outputBitDepth);
    }
#endif


    MultiPlane::ImagePlaneDesc dstPlane;
    if (!gIsMultiPlanarV1 && !gIsMultiPlanarV2) {
        int dstComponentCount = _dstClip->getPixelComponentCount();
        dstPlane = MultiPlane::ImagePlaneDesc::mapNCompsToColorPlane(dstComponentCount);
    } else {

        OFX::Clip* clip = 0;
        int channelIndex = -1;
        MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(time, _outputLayer->getName(), &clip, &dstPlane, &channelIndex);
        if (stat != MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedPlane) {
            setPersistentMessage(Message::eMessageError, "", kMessageMissingOutputLayer);
            throwSuiteStatusException(kOfxStatFailed);
            return;
        }

    }
    if ( (dstPlane.getNumComponents() < 1) || (dstPlane.getNumComponents() > 4) ) {
        // an output layer without 1 to 4 channels: fail, don't abort. A disconnected default input (B, or A before
        // version 3) keeps the color plane, with the output clip's components or RGBA (SupportExt's
        // ofxsMultiPlane.cpp), so this is reached only from a plane that the host or a saved project gives
        setPersistentMessage( Message::eMessageError, "",
                              "The output layer has no channels: select an output layer with 1 to 4 channels" );
        throwSuiteStatusException(kOfxStatFailed);
        return;
    }



    assert( kSupportsMultipleClipPARs   || !_srcClipA->isConnected() || _srcClipA->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClipA->isConnected() || _srcClipA->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert( kSupportsMultipleClipPARs   || !_srcClipB->isConnected() || _srcClipB->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClipB->isConnected() || _srcClipB->getPixelDepth()       == _dstClip->getPixelDepth() );
    // get the components of _dstClip

    if (!gIsMultiPlanarV2 && !_isFilterContext) {
        // in the filter context, the Output components are those of Source (see getClipPreferences())
        PixelComponentEnum outputComponents = outputComponentsOf(_outputComponents->getValueAtTime(time));
        if (dstComponents != outputComponents) {
            setPersistentMessage(Message::eMessageError, "", "Shuffle: OFX Host did not take into account output components");
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    if (getImageEffectHostDescription()->supportsMultipleClipDepths) {
        // get the bitDepth of _dstClip
        BitDepthEnum outputBitDepth = outputBitDepthOf(_outputBitDepth->getValueAtTime(time));
        if (dstBitDepth != outputBitDepth) {
            setPersistentMessage(Message::eMessageError, "", "Shuffle: OFX Host did not take into account output bit depth");
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    BitDepthEnum srcBitDepth = _srcClipDefault->getPixelDepth();
    if ( !_srcClipDefault->isConnected() ) {
        // the images are read with the depth of the connected input (if none is connected, all channels are constants)
        srcBitDepth = ( _srcClipOther && _srcClipOther->isConnected() ) ? _srcClipOther->getPixelDepth() : dstBitDepth;
    }

    if ( _srcClipDefault->isConnected() && _srcClipOther && _srcClipOther->isConnected() ) {
        BitDepthEnum srcBBitDepth = _srcClipOther->getPixelDepth();
        // both input must have the same bit depth
        if (srcBitDepth != srcBBitDepth) {
            setPersistentMessage(Message::eMessageError, "", "Shuffle: both inputs must have the same bit depth");
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    auto_ptr<Image> dst;
    if (!gIsMultiPlanarV2 && !gIsMultiPlanarV1) {
        dst.reset( _dstClip->fetchImage(args.time) );

        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        if ( ( dst->getPixelDepth() != _dstClip->getPixelDepth() ) ||
            ( dst->getPixelComponents() != _dstClip->getPixelComponents() ) ) {
            setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
            throwSuiteStatusException(kOfxStatFailed);
        }
    } else {
        dst.reset( _dstClip->fetchImagePlane( args.time, args.renderView, MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(dstPlane).c_str() ) );
        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        // In multiplane mode, we cannot expect the image plane to match the clip components
        // (this compared the clip depth with itself: check the fetched plane's depth)
        if (dst->getPixelDepth() != _dstClip->getPixelDepth()) {
            setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
            throwSuiteStatusException(kOfxStatFailed);
        }
    }

    int dstComponentCount = dst->getPixelComponentCount();
    switch (dstComponentCount) {
    case 4:
        renderInternal<4>(args, srcBitDepth, dstBitDepth, dstPlane, dst.get());
        break;
    case 3:
        renderInternal<3>(args, srcBitDepth, dstBitDepth, dstPlane, dst.get());
        break;
    case 2:
        renderInternal<2>(args, srcBitDepth, dstBitDepth, dstPlane, dst.get());
        break;
    case 1:
        renderInternal<1>(args, srcBitDepth, dstBitDepth, dstPlane, dst.get());
        break;
    }
} // ShufflePlugin::render

MultiPlane::ImagePlaneDesc
ShufflePlugin::getPlaneFromOutputComponents(double time) const
{
    const PixelComponentEnum comps = getOutputComponents(time);
    switch (comps) {
        case OFX::ePixelComponentRGB:
            return MultiPlane::ImagePlaneDesc::getRGBComponents();
        case OFX::ePixelComponentAlpha:
            return MultiPlane::ImagePlaneDesc::getAlphaComponents();
        case OFX::ePixelComponentRGBA:
            return MultiPlane::ImagePlaneDesc::getRGBAComponents();
        default:
            return MultiPlane::ImagePlaneDesc::getNoneComponents();
    }

}

MultiPlane::ImagePlaneDesc
ShufflePlugin::getDstPixelComps(double time)
{


    if (!gIsMultiPlanarV2 && !gIsMultiPlanarV1) {
        return getPlaneFromOutputComponents(time);
    } else {
        MultiPlane::ImagePlaneDesc dstPlane;
        {
            OFX::Clip* clip = 0;
            int channelIndex = -1;
            MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(time, _outputLayer->getName(), &clip, &dstPlane, &channelIndex);
            if (stat != MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedPlane) {
                return MultiPlane::ImagePlaneDesc::getNoneComponents();
            }
        }
        if (dstPlane.isColorPlane()) {
            // If color plane, select the value chosen by the user from the output components choice
            return getPlaneFromOutputComponents(time);
        } else {
            return dstPlane;
        }
    }
} // getDstPixelComps

void
ShufflePlugin::onMetadataChanged(double time,
                                 MultiPlane::ImagePlaneDesc* dstPlaneOut)
{
    MultiPlane::ImagePlaneDesc dstPlane = getDstPixelComps(time);
    // Enable components
    updateInputChannelsVisibility(dstPlane);
    updateOutputParamsVisibility(dstPlane);
    if (dstPlaneOut) {
        *dstPlaneOut = dstPlane;
    }
}

void
ShufflePlugin::updateOutputParamsVisibility(const MultiPlane::ImagePlaneDesc& plane)
{


    if (gIsMultiPlanarV2 || gIsMultiPlanarV1) {
        bool secret;
        if (plane.isColorPlane()) {
            // If color plane, select the value chosen by the user from the output components choice
            secret = false;
        } else {
            secret = true;
        }
        _outputComponents->setIsSecretAndDisabled(secret);
    }
    // Premult is only needed for RGBA
    _outputPremult->setIsSecretAndDisabled(plane != MultiPlane::ImagePlaneDesc::getRGBAComponents());
}

/* Override the clip preferences */
void
ShufflePlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{

    // Refresh channel selectors in the base class
    MultiPlaneEffect::getClipPreferences(clipPreferences);

    // Update visibility of parameters depending on the output plane and components type
    MultiPlane::ImagePlaneDesc dstPlane;
    // getClipPreferences has no time
    onMetadataChanged(timeLineGetTime(), &dstPlane);

    PixelComponentEnum dstPixelComps;
    PixelComponentEnum srcDefaultComps = _srcClipDefault ? _srcClipDefault->getUnmappedPixelComponents() : ePixelComponentNone;
    PixelComponentEnum srcOtherComps = _srcClipOther ? _srcClipOther->getUnmappedPixelComponents() : ePixelComponentNone;
    if (_isFilterContext) {
        // "a plugin cannot change the component type of the Output clip, it will always be the same as the Source clip"
        // (ofxImageEffectContexts.rst, The Filter Context): for the premultiplication below only
        dstPixelComps = srcDefaultComps;
    } else if (dstPlane.isColorPlane()) {
        // If the output plane is the color plane, set the pixel components to one of the OpenFX defaults selected by the user
        dstPixelComps = outputComponentsOf(_outputComponents->getValue());
    } else {
        // A custom plane is selected, set the color plane number of components to the number of components of the custom plane
        //MultiPlane::ImagePlaneDesc colorPlaneMapped = MultiPlane::ImagePlaneDesc::mapNCompsToColorPlane(dstPlane.getNumComponents());
        //dstPixelComps = mapStrToPixelComponentEnum(MultiPlane::ImagePlaneDesc::mapPlaneToOFXComponentsTypeString(colorPlaneMapped));
        // The default input gives the components; if it is disconnected (the host reports no components),
        // the other input's, else RGBA (issue #476).
        dstPixelComps = srcDefaultComps;
        if (dstPixelComps == ePixelComponentNone) {
            dstPixelComps = (srcOtherComps != ePixelComponentNone) ? srcOtherComps : ePixelComponentRGBA;
        }
    }
    // "In all contexts, except for the general context, mandated input clips cannot have their component types
    // remapped, nor can the output" (ofxClipPreferences.rst): in the filter context, the Output and Source (the only
    // input) keep the host's components, which a host that follows the spec would keep anyway
    if (!_isFilterContext) {
        if ( _dstClip && (dstPixelComps != ePixelComponentNone) ) {
            clipPreferences.setClipComponents(*_dstClip, dstPixelComps);
        }
        if (_srcClipDefault) {
            clipPreferences.setClipComponents(*_srcClipDefault, srcDefaultComps);
        }
    }
    if (_srcClipOther) {
        clipPreferences.setClipComponents(*_srcClipOther, srcOtherComps);
    }

    if (getImageEffectHostDescription()->supportsMultipleClipDepths && _dstClip) {
        // set the bitDepth of _dstClip
        BitDepthEnum outputBitDepth = outputBitDepthOf(_outputBitDepth->getValue());
        if (outputBitDepth != eBitDepthNone) { // else not an option: the render fails
            clipPreferences.setClipBitDepth(*_dstClip, outputBitDepth);
        }
    }

    PreMultiplicationEnum premult = eImageUnPreMultiplied; // default for Alpha and others
    if (dstPixelComps == ePixelComponentRGB) {
        premult = eImageOpaque;
    } else {
        // a value that is not an option (a corrupt project, a buggy host) is the default, Unpremultiplied:
        // casting it would be undefined (#506)
        premult = ofxsChoiceToEnum(_outputPremult->getValue(), eImageUnPreMultiplied).value_or(premult);
    }
    clipPreferences.setOutputPremultiplication(premult);

    // the default input has priority over the other input for the format. Shuffle does not support
    // multiple clip PARs, so it does not set the output PAR: "If the plugin sets this to 0, then the host
    // will transparently map all of an effect's input and output clips to a single pixel aspect ratio"
    // (ofxClipPreferences.rst)
    {
        OfxRectI format;
        bool setFormat = false;
        if ( _srcClipDefault && _srcClipDefault->isConnected() ) {
            _srcClipDefault->getFormat(format);
            setFormat = true;
        } else if ( _srcClipOther && _srcClipOther->isConnected() ) {
            _srcClipOther->getFormat(format);
            setFormat = true;
        }
        if (setFormat && _dstClip) {
            clipPreferences.setOutputFormat(format);
        }
    }

} // ShufflePlugin::getClipPreferences

static std::string
imageFormatString(PixelComponentEnum components,
                  BitDepthEnum bitDepth)
{
    std::string s;

    switch (components) {
    case ePixelComponentRGBA:
        s += "RGBA";
        break;
    case ePixelComponentRGB:
        s += "RGB";
        break;
    case ePixelComponentAlpha:
        s += "Alpha";
        break;
#ifdef OFX_EXTENSIONS_NUKE
    case ePixelComponentMotionVectors:
        s += "MotionVectors";
        break;
    case ePixelComponentStereoDisparity:
        s += "StereoDisparity";
        break;
#endif
#ifdef OFX_EXTENSIONS_NATRON
    case ePixelComponentXY:
        s += "XY";
        break;
#endif
    case ePixelComponentCustom:
        s += "Custom";
        break;
    case ePixelComponentNone:
        s += "None";
        break;
    default:
        s += "[unknown components]";
        break;
    }
    switch (bitDepth) {
    case eBitDepthUByte:
        s += "8u";
        break;
    case eBitDepthUShort:
        s += "16u";
        break;
    case eBitDepthFloat:
        s += "32f";
        break;
    case eBitDepthCustom:
        s += "x";
        break;
    case eBitDepthNone:
        s += "0";
        break;
#ifdef OFX_EXTENSIONS_VEGAS
    case eBitDepthUByteBGRA:
        s += "8uBGRA";
        break;
    case eBitDepthUShortBGRA:
        s += "16uBGRA";
        break;
    case eBitDepthFloatBGRA:
        s += "32fBGRA";
        break;
#endif
    default:
        s += "[unknown bit depth]";
        break;
    }

    return s;
} // imageFormatString

static bool
endsWith(const std::string &str,
         const std::string &suffix)
{
    return ( ( str.size() >= suffix.size() ) &&
             (str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0) );
}

void
ShufflePlugin::setChannelsFromRed(double time)
{
    int r_i;

    _channelParam[0]->getValueAtTime(time, r_i);
    std::string rChannel;
    _channelParam[0]->getOption(r_i, rChannel);

    if ( endsWith(rChannel, ".R") || endsWith(rChannel, ".r") ) {
        std::string base = rChannel.substr(0, rChannel.size() - 2);
        bool gSet = false;
        bool bSet = false;
        bool aSet = false;
        int nOpt = _channelParam[1]->getNOptions();
        int indexOf0 = -1;
        int indexOf1 = -1;

        for (int i = 0; i < nOpt; ++i) {
            std::string opt;
            _channelParam[0]->getOption(i, opt);

            if (opt == kMultiPlaneChannelParamOption0) {
                indexOf0 = i;
            } else if (opt == kMultiPlaneChannelParamOption1) {
                indexOf1 = i;
            } else if (opt.substr( 0, base.size() ) == base) {
                std::string chan = opt.substr( base.size() );
                if ( (chan == ".G") || (chan == ".g") ) {
                    _channelParam[1]->setValue(i);
                    if (_channelStringParam[1]) {
                        _channelStringParam[1]->setValue(opt);
                    }
                    gSet = true;
                } else if ( (chan == ".B") || (chan == ".b") ) {
                    _channelParam[2]->setValue(i);
                    if (_channelStringParam[2]) {
                        _channelStringParam[2]->setValue(opt);
                    }
                    bSet = true;
                } else if ( (chan == ".A") || (chan == ".a") ) {
                    _channelParam[3]->setValue(i);
                    if (_channelStringParam[3]) {
                        _channelStringParam[3]->setValue(opt);
                    }
                    aSet = true;
                }
            }
            if ( gSet && bSet && aSet && (indexOf0 != -1) && (indexOf1 != -1) ) {
                // we're done
                break;
            }
        }
        assert(indexOf0 != -1 && indexOf1 != -1);
        if (!gSet) {
            _channelParam[1]->setValue(indexOf0);
        }
        if (!bSet) {
            _channelParam[2]->setValue(indexOf0);
        }
        if (!aSet) {
            _channelParam[3]->setValue(indexOf1);
        }
    }
} // ShufflePlugin::setChannelsFromRed

void
ShufflePlugin::changedParam(const InstanceChangedArgs &args,
                            const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    //Commented out as it cannot be done here: enableComponents() relies on the clip components but the clip
    //components might not yet be set if the user changed a clip pref slaved param. Instead we have to move it into the getClipPreferences
    /*if (paramName == kParamOutputComponents || paramName == kParamOutputChannels) {
        enableComponents();
       } else*/
    if ( (paramName == kParamClipInfo) && (args.reason == eChangeUserEdit) ) {
        std::string msg;
        msg += _majorVersion < kVersionDefaultB ? "Input A: " : "Input B: ";
        if (!_srcClipDefault) {
            msg += "N/A";
        } else {
            msg += imageFormatString( _srcClipDefault->getPixelComponents(), _srcClipDefault->getPixelDepth() );
        }
        msg += "\n";
        if (getContext() == eContextGeneral) {
            msg += _majorVersion < kVersionDefaultB ? "Input B: " : "Input A: ";
            if (!_srcClipOther) {
                msg += "N/A";
            } else {
                msg += imageFormatString( _srcClipOther->getPixelComponents(), _srcClipOther->getPixelDepth() );
            }
            msg += "\n";
        }
        msg += "Output: ";
        if (!_dstClip) {
            msg += "N/A";
        } else {
            msg += imageFormatString( _dstClip->getPixelComponents(), _dstClip->getPixelDepth() );
        }
        msg += "\n";
        sendMessage(Message::eMessageMessage, "", msg);
    } else if (paramName == _channelParam[0]->getName() && (args.reason == eChangeUserEdit)) {
#ifdef OFX_EXTENSIONS_NATRON
        if ( _setGBAFromR->getValueAtTime(args.time) ) {
            setChannelsFromRed(args.time);
        }
#endif
    } else {
        MultiPlaneEffect::changedParam(args, paramName);
    }

} // ShufflePlugin::changedParam

void
ShufflePlugin::changedClip(const InstanceChangedArgs & args,
                           const std::string &clipName)
{
    // clear a failed render's error: a reconnected input may bring back a missing layer (the check below sets its own)
    clearPersistentMessage();
    if ( (getContext() == eContextGeneral) &&
         ( ( clipName == kClipA) || ( clipName == kClipB) ) ) {
        // check that A and B are compatible if they're both connected
        if ( _srcClipDefault && _srcClipDefault->isConnected() && _srcClipOther && _srcClipOther->isConnected() ) {
            BitDepthEnum srcDefaultBitDepth = _srcClipDefault->getPixelDepth();
            BitDepthEnum srcOtherBitDepth = _srcClipOther->getPixelDepth();
            // both input must have the same bit depth
            if (srcDefaultBitDepth != srcOtherBitDepth) {
                setPersistentMessage(Message::eMessageError, "", "Shuffle: both inputs must have the same bit depth");
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
    }

    MultiPlaneEffect::changedClip(args, clipName);
    onMetadataChanged(args.time, NULL /*dstPlaneOut*/);

}

void
ShufflePlugin::updateInputChannelsVisibility(const MultiPlane::ImagePlaneDesc& plane)
{
    const std::vector<std::string>& compNames = plane.getChannels();
    if (compNames.size() == 1) {
        _channelParam[0]->setIsSecretAndDisabled(true);
        _channelParam[1]->setIsSecretAndDisabled(true);
        _channelParam[2]->setIsSecretAndDisabled(true);
        _channelParam[3]->setIsSecretAndDisabled(false);
        _channelParam[3]->setLabel(compNames[0]);
    } else if (compNames.size() == 2) {
        _channelParam[0]->setIsSecretAndDisabled(false);
        _channelParam[0]->setLabel(compNames[0]);
        _channelParam[1]->setIsSecretAndDisabled(false);
        _channelParam[1]->setLabel(compNames[1]);
        _channelParam[2]->setIsSecretAndDisabled(true);
        _channelParam[3]->setIsSecretAndDisabled(true);
    } else if (compNames.size() == 3) {
        _channelParam[0]->setIsSecretAndDisabled(false);
        _channelParam[0]->setLabel(compNames[0]);
        _channelParam[1]->setLabel(compNames[1]);
        _channelParam[1]->setIsSecretAndDisabled(false);
        _channelParam[2]->setIsSecretAndDisabled(false);
        _channelParam[2]->setLabel(compNames[2]);
        _channelParam[3]->setIsSecretAndDisabled(true);
    } else if (compNames.size() == 4) {
        _channelParam[0]->setLabel(compNames[0]);
        _channelParam[0]->setIsSecretAndDisabled(false);
        _channelParam[1]->setLabel(compNames[1]);
        _channelParam[1]->setIsSecretAndDisabled(false);
        _channelParam[2]->setIsSecretAndDisabled(false);
        _channelParam[2]->setLabel(compNames[2]);
        _channelParam[3]->setIsSecretAndDisabled(false);
        _channelParam[3]->setLabel(compNames[3]);
    }

} // ShufflePlugin::updateInputChannelsVisibility

mDeclarePluginFactoryVersioned(ShufflePluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
ShufflePluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    if (majorVersion >= kVersionUnswappedAB) {
        desc.setPluginDescription(kPluginDescription kPluginDescriptionDefaultB kPluginDescriptionVersion4);
    } else if ( swapsAB(majorVersion) ) {
        desc.setPluginDescription(kPluginDescription kPluginDescriptionDefaultB kPluginDescriptionVersion3);
    } else {
        desc.setPluginDescription(kPluginDescription);
    }

    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);


    for (ImageEffectHostDescription::PixelDepthArray::const_iterator it = getImageEffectHostDescription()->_supportedPixelDepths.begin();
         it != getImageEffectHostDescription()->_supportedPixelDepths.end();
         ++it) {
        switch (*it) {
            case eBitDepthUByte:
                gSupportsBytes  = true;
                break;
            case eBitDepthUShort:
                gSupportsShorts = true;
                break;
            case eBitDepthFloat:
                gSupportsFloats = true;
                break;
            default:
                // other bitdepths are not supported by this plugin
                break;
        }
    }

    {
        int i = 0;
        // Note: gOutputBitDepthMap must have size # of bit depths + 1 !
        if (gSupportsFloats) {
            gOutputBitDepthMap[i] = eBitDepthFloat;
            ++i;
        }
        if (gSupportsShorts) {
            gOutputBitDepthMap[i] = eBitDepthUShort;
            ++i;
        }
        if (gSupportsBytes) {
            gOutputBitDepthMap[i] = eBitDepthUByte;
            ++i;
        }
        assert( sizeof(gOutputBitDepthMap) >= sizeof(gOutputBitDepthMap[0]) * (i + 1) );
        gOutputBitDepthMap[i] = eBitDepthNone;
    }
    for (ImageEffectHostDescription::PixelComponentArray::const_iterator it = getImageEffectHostDescription()->_supportedComponents.begin();
         it != getImageEffectHostDescription()->_supportedComponents.end();
         ++it) {
        switch (*it) {
        case ePixelComponentRGBA:
            gSupportsRGBA  = true;
            break;
        case ePixelComponentRGB:
            gSupportsRGB = true;
            break;
        case ePixelComponentAlpha:
            gSupportsAlpha = true;
            break;
        default:
            // other components are not supported by this plugin
            break;
        }
    }
    {
        int i = 0;
        // Note: gOutputComponentsMap must have size # of component types + 1 !
        if (gSupportsRGBA) {
            gOutputComponentsMap[i] = ePixelComponentRGBA;
            ++i;
        }
        if (gSupportsRGB) {
            gOutputComponentsMap[i] = ePixelComponentRGB;
            ++i;
        }
        if (gSupportsAlpha) {
            gOutputComponentsMap[i] = ePixelComponentAlpha;
            ++i;
        }
        assert( sizeof(gOutputComponentsMap) >= sizeof(gOutputComponentsMap[0]) * (i + 1) );
        gOutputComponentsMap[i] = ePixelComponentNone;
    }

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    // say we can support multiple pixel depths on in and out
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);

    bool supportsDynamicChoices = false;
#ifdef OFX_EXTENSIONS_NATRON
    if (getImageEffectHostDescription()->isNatron && getImageEffectHostDescription()->versionMajor >= 3) {
        gHostIsNatronVersion3OrGreater = true;
    }
    supportsDynamicChoices = getImageEffectHostDescription()->supportsDynamicChoices;

    //Do not add channel selectors, it is pointless
    desc.setChannelSelector(ePixelComponentNone);
#endif
#ifdef OFX_EXTENSIONS_NUKE
    gIsMultiPlanarV1 = kEnableMultiPlanar && getImageEffectHostDescription()->isMultiPlanar;
    // optional=true: fetchSuite() returns NULL instead of throwing when the host lacks the suite
    gIsMultiPlanarV2 = gIsMultiPlanarV1 && supportsDynamicChoices && fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true);
    if (gIsMultiPlanarV1 || gIsMultiPlanarV2) {
        // This enables fetching different planes from the input.
        // Generally the user will read a multi-layered EXR file in the Reader node and then use the shuffle
        // to redirect the plane's channels into RGBA color plane.

        desc.setIsMultiPlanar(true);

        // We are pass-through in output, meaning another shuffle below could very well
        // access all planes again. Note that for multi-planar effects this is mandatory to be called
        // since default is false.
        desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelPassThroughNonRenderedPlanes);
    }
#else
    gIsMultiPlanar = false;
#endif

    // With the multiplane suites, the channel choices of the filter context list the Source planes only
    // (see describeInContext()).
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
} // ShufflePluginFactory::describe

// The index of the option labelled label of the choice param, or fallback if there is none.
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

// The label of channel c (0 to 3: R, G, B, A) of the color plane of clip, in the options of a channel
// choice of the multiplane suites that lists clips (MultiPlane::Factory::addInputChannelOptionsRGBA():
// prefixed by the clip name if there are several clips, e.g. "B.Color.R").
std::string
colorChannelOptionLabel(const std::vector<std::string>& clips,
                        const std::string& clip,
                        int c)
{
    const MultiPlane::ImagePlaneDesc& rgba = MultiPlane::ImagePlaneDesc::getRGBAComponents();
    assert( 0 <= c && c < (int)rgba.getChannels().size() );
    std::string label = (clips.size() > 1) ? clip + '.' : std::string();

    return label + rgba.getPlaneLabel() + '.' + rgba.getChannels()[c];
}

template<unsigned int majorVersion>
void
ShufflePluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                      ContextEnum context)
{
#ifdef OFX_EXTENSIONS_NUKE
    if ( gIsMultiPlanarV2 && !fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true) ) {
        throwHostMissingSuiteException(kFnOfxImageEffectPlaneSuite);
    } else if ( gIsMultiPlanarV1 && !fetchSuite(kFnOfxImageEffectPlaneSuite, 1, true) ) {
        throwHostMissingSuiteException(kFnOfxImageEffectPlaneSuite);
    }
#endif

    if (context == eContextGeneral) {
        ClipDescriptor* srcClipB = desc.defineClip(kClipB);
        srcClipB->addSupportedComponent(ePixelComponentRGBA);
        srcClipB->addSupportedComponent(ePixelComponentRGB);
        srcClipB->addSupportedComponent(ePixelComponentAlpha);
#ifdef OFX_EXTENSIONS_NATRON
        srcClipB->addSupportedComponent(ePixelComponentXY);
#endif
        srcClipB->setTemporalClipAccess(false);
        srcClipB->setSupportsTiles(kSupportsTiles);
        srcClipB->setOptional(true);

        ClipDescriptor* srcClipA = desc.defineClip(kClipA);
        srcClipA->addSupportedComponent(ePixelComponentRGBA);
        srcClipA->addSupportedComponent(ePixelComponentRGB);
        srcClipA->addSupportedComponent(ePixelComponentAlpha);
#ifdef OFX_EXTENSIONS_NATRON
        srcClipA->addSupportedComponent(ePixelComponentXY);
#endif
        srcClipA->setTemporalClipAccess(false);
        srcClipA->setSupportsTiles(kSupportsTiles);
        srcClipA->setOptional(this->getMajorVersion() < kVersionDefaultB ? false : true);
    } else {
        ClipDescriptor* srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
        srcClip->addSupportedComponent(ePixelComponentRGBA);
        srcClip->addSupportedComponent(ePixelComponentRGB);
        srcClip->addSupportedComponent(ePixelComponentAlpha);
#ifdef OFX_EXTENSIONS_NATRON
        srcClip->addSupportedComponent(ePixelComponentXY);
#endif
        srcClip->setTemporalClipAccess(false);
        srcClip->setSupportsTiles(kSupportsTiles);
    }
    {
        // create the mandated output clip
        ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
        dstClip->addSupportedComponent(ePixelComponentRGBA);
        dstClip->addSupportedComponent(ePixelComponentRGB);
        dstClip->addSupportedComponent(ePixelComponentAlpha);
#ifdef OFX_EXTENSIONS_NATRON
        dstClip->addSupportedComponent(ePixelComponentXY);
#endif
        dstClip->setSupportsTiles(kSupportsTiles);
    }

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // outputComponents
    if (gIsMultiPlanarV1 || gIsMultiPlanarV2) {
        // defines kParamOutputChannels; it keeps a missing option (keepMissingOption), a loaded one too
        MultiPlane::Factory::describeInContextAddPlaneChoice(desc, page, kParamOutputChannels, kParamOutputChannelsLabel, kParamOutputChannelsHint,
                                                             /*keepsMissingOption=*/ true);
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutputComponents);
        param->setLabel(kParamOutputComponentsLabel);
        param->setHint(kParamOutputComponentsHint);
        // the following must be in the same order as in describe(), so that the map works
        if (gSupportsRGBA) {
            assert(gOutputComponentsMap[param->getNOptions()] == ePixelComponentRGBA);
            param->appendOption(kParamOutputComponentsOptionRGBA);
        }
        if (gSupportsRGB) {
            assert(gOutputComponentsMap[param->getNOptions()] == ePixelComponentRGB);
            param->appendOption(kParamOutputComponentsOptionRGB);
        }
        if (gSupportsAlpha) {
            assert(gOutputComponentsMap[param->getNOptions()] == ePixelComponentAlpha);
            param->appendOption(kParamOutputComponentsOptionAlpha);
        }
        param->setDefault(0);
        param->setAnimates(false);
        if (context == eContextFilter) {
            // the Output components are those of Source (see getClipPreferences())
            param->setIsSecretAndDisabled(true);
        }
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamOutputPremultiplication);
        param->setLabel(kParamOutputPremultiplicationLabel);
        param->setHint(kParamOutputPremultiplicationHint);
        param->setAnimates(false);
        assert(param->getNOptions() == eImageOpaque);
        param->appendOption("Opaque");
        assert(param->getNOptions() == eImagePreMultiplied);
        param->appendOption("Premultiplied");
        assert(param->getNOptions() == eImageUnPreMultiplied);
        param->appendOption("Unpremultiplied");
        param->setDefault( (int)eImageUnPreMultiplied );
        if (page) {
            page->addChild(*param);
        }
        desc.addClipPreferencesSlaveParam(*param);
    }

    // outputBitDepth
    if (getImageEffectHostDescription()->supportsMultipleClipDepths) {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutputBitDepth);
        param->setLabel(kParamOutputBitDepthLabel);
        param->setHint(kParamOutputBitDepthHint);
        // the following must be in the same order as in describe(), so that the map works
        if (gSupportsFloats) {
            // coverity[check_return]
            assert(0 <= param->getNOptions() && param->getNOptions() < 4 && gOutputBitDepthMap[param->getNOptions()] == eBitDepthFloat);
            param->appendOption(kParamOutputBitDepthOptionFloat);
        }
        if (gSupportsShorts) {
            // coverity[check_return]
            assert(0 <= param->getNOptions() && param->getNOptions() < 4 && gOutputBitDepthMap[param->getNOptions()] == eBitDepthUShort);
            param->appendOption(kParamOutputBitDepthOptionShort);
        }
        if (gSupportsBytes) {
            // coverity[check_return]
            assert(0 <= param->getNOptions() && param->getNOptions() < 4 && gOutputBitDepthMap[param->getNOptions()] == eBitDepthUByte);
            param->appendOption(kParamOutputBitDepthOptionByte);
        }
        param->setDefault(0);
#ifndef DEBUG
        // Shuffle only does linear conversion, which is useless for 8-bits and 16-bits formats.
        // Disable it for now (in the future, there may be colorspace conversion options)
        param->setIsSecretAndDisabled(true); // always secret
#endif
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // With the multiplane suites, the options of the channel choices are matched with the clips that the
    // instance gives (fetchDynamicMultiplaneChoiceParameter): with several clips they have a clip prefix
    // ("A.", "B."), with one clip they have none. The filter context only has Source, which the instance
    // gives as its only clip (issue #255): list Source only, so that the options are those of that clip.
    // The A channels are its first options (R, G, B, A, as in the A.r to A.a options of two clips).
    const bool channelsFromSourceOnly = (context == eContextFilter) && (gIsMultiPlanarV1 || gIsMultiPlanarV2);
    const std::vector<std::string> clipsForChannels = channelsFromSourceOnly ?
        std::vector<std::string>{kOfxImageEffectSimpleSourceClipName} :
        std::vector<std::string>{kClipA, kClipB};
    const bool defaultIsA = (this->getMajorVersion() < kVersionDefaultB) || channelsFromSourceOnly;
    // The default of a channel choice of the multiplane suites: channel c (0 to 3: R, G, B, A) of the
    // color plane of the default input. Version 4 finds it by its label: on hosts without dynamic
    // choices (the Nuke multiplane extension), the options list every hard-coded plane of A before B,
    // so that the index of B's channel c is not eInputChannelBR + c (issue #405). Versions 2 and 3
    // keep that index, so that their projects keep their defaults.
    const auto setChannelDefault = [&](ChoiceParamDescriptor* param,
                                       int c) {
        const int index = (defaultIsA ? eInputChannelAR : eInputChannelBR) + c;
        if (this->getMajorVersion() < kVersionChannelDefaultsByLabel) {
            param->setDefault(index);
        } else {
            const std::string clip = defaultIsA ? clipsForChannels.front() : std::string(kClipB);
            param->setDefault( findOptionByLabel(*param, colorChannelOptionLabel(clipsForChannels, clip, c), index) );
        }
    };

    if (gSupportsRGB || gSupportsRGBA) {
        // outputR
        if (gIsMultiPlanarV1 || gIsMultiPlanarV2) {
            // R, G, B and A keep a missing option (keepMissingOption), a loaded one too
            ChoiceParamDescriptor* r = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamOutputR, kParamOutputRLabel, kParamOutputRHint,
                                                                                                   /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                                   /*keepsMissingOption=*/ true);
            setChannelDefault(r, 0);
            ChoiceParamDescriptor* g = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamOutputG, kParamOutputGLabel, kParamOutputGHint,
                                                                                                   /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                                   /*keepsMissingOption=*/ true);
            setChannelDefault(g, 1);
            ChoiceParamDescriptor* b = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamOutputB, kParamOutputBLabel, kParamOutputBHint,
                                                                                                   /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                                   /*keepsMissingOption=*/ true);
            setChannelDefault(b, 2);
        } else {
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutputR);
                param->setLabel(kParamOutputRLabel);
                param->setHint(kParamOutputRHint);
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*onlyColorPlane*/);
                param->setDefault(this->getMajorVersion() < kVersionDefaultB ? eInputChannelAR : eInputChannelBR);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutputG);
                param->setLabel(kParamOutputGLabel);
                param->setHint(kParamOutputGHint);
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*onlyColorPlane*/);
                param->setDefault(this->getMajorVersion() < kVersionDefaultB ? eInputChannelAG : eInputChannelBG);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutputB);
                param->setLabel(kParamOutputBLabel);
                param->setHint(kParamOutputBHint);
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*onlyColorPlane*/);
                param->setDefault(this->getMajorVersion() < kVersionDefaultB ? eInputChannelAB : eInputChannelBB);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }
    // outputA
    if (gSupportsRGBA || gSupportsAlpha) {
        if (gIsMultiPlanarV1 || gIsMultiPlanarV2) {
            ChoiceParamDescriptor* a = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamOutputA, kParamOutputALabel, kParamOutputAHint,
                                                                                                   /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                                   /*keepsMissingOption=*/ true);
            setChannelDefault(a, 3);
        } else {
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutputA);
                param->setLabel(kParamOutputALabel);
                param->setHint(kParamOutputAHint);
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*onlyColorPlane*/);
                param->setDefault(this->getMajorVersion() < kVersionDefaultB ? eInputChannelAA : eInputChannelBA);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }

#ifdef OFX_EXTENSIONS_NATRON
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamSetGBAFromR);
        param->setLabelAndHint(kParamSetGBAFromRLabelAndHint);
        param->setDefault(true); // was the default behavior before 2.1
        param->setEvaluateOnChange(false); // does not affect render
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
#endif

    // clipInfo
    {
        PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamClipInfo);
        param->setLabel(kParamClipInfoLabel);
        param->setHint(kParamClipInfoHint);
        if (page) {
            page->addChild(*param);
        }
    }
} // ShufflePluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
ShufflePluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                   ContextEnum context)
{
    return new ShufflePlugin(handle, context, this->getMajorVersion());
}

// Each major version needs its own factory class: FactoryMainEntryHelper stores
// the plugin UID in a static shared by all objects of the same class.
static ShufflePluginFactory<2> p_v2(kPluginIdentifier, kPluginVersionMinorV2);
mRegisterPluginFactoryInstance(p_v2)

// version 3: A and B are swapped on hosts without the multiplane suites (deprecated, kept so that old projects render the same)
static ShufflePluginFactory<3> p_v3(kPluginIdentifier, kPluginVersionMinorV3);
mRegisterPluginFactoryInstance(p_v3)

static ShufflePluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
