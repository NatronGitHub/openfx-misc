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
 * OFX Merge plugin.
 */

#include <cmath>
#include <cstring>
#include <algorithm>
#include <bitset>
#include <initializer_list>
#ifdef DEBUG
#include <iostream>
#endif

#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h" // ofxsMaskRoDExcludesRenderWindow
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"
#include "ofxsMerging.h" // MergeComponents
#include "ofxsTime.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "KeyMixOFX"
#define kPluginGrouping "Merge"
#define kPluginDescription \
    "KeyMix combines two images, A and B, using a third input, the Mask, to choose between them. A typical use is to put a keyed foreground over a background, with the keyer's output as the Mask. Note that the output alpha is a mix of the A and B alphas, not the Mask itself.\n" \
    "\n" \
    "Where the Mask is 0, the output is B; where it is 1, the output is A; in between, A and B are mixed by the Mask value. It is the same as the Matte operation, but alpha for input A is taken from an external mask, and the output alpha is mixed between A and B. The output bounding box is the union of A and B, or the bounding box of B or A (Bounding Box parameter). Where the Mask is not used (Mix 0, no A channel processed, no Mask, or Apply Mask off), the output is B, with the bounding box of B.\n" \
    "\n" \
    "KeyMix can also apply two successive color corrections through a single mask: correct the image twice, then use KeyMix with the uncorrected image as B and the corrected one as A. Masking each color correction separately with the same mask would apply the mask twice at soft edges, which gives artifacts."

#define kPluginIdentifier "net.sf.openfx.KeyMix"
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
// History:
// 1.0: Original version
// 2.0: With Alpha-only images, the A checkbox (instead of the R checkbox) controls the alpha channel
// 1.1 and 2.0: in the filter context, the B input is the mandated Source
//      clip (it had no Source clip), and Source is not remapped there (Output has the components of Source);
//      the general context is unchanged (issue #217); in the filter context, A gets the default Output
//      components, also with Source disconnected, where it was RGBA and the render failed when the
//      Output was not RGBA
// 1.1 and 2.0: isIdentity no longer returns B where the render window misses
//      the A RoD: there, the output is B * (1 - mask * mix), not B; it returns B without a mask (Mask
//      disconnected or Apply Mask off), where the render gives B (issue #321)
// 1.1 and 2.0: Bounding Box parameter (Union, B, A), Union by default, which
//      is the previous output bounding box (issue #278); where isIdentity returns B (Mix 0, no A channel,
//      no Mask or Apply Mask off), the RoD is B's (it was the union with A when no A channel was
//      processed or Apply Mask was off; the pixels are the same)
// 1.1 and 2.0: in the general context, the time domain is the union of the frame ranges of the connected inputs
//      (B and A; the Mask never counts), the spec's rule applied to them; a host that follows the OFX spec made it
//      infinite (every input is optional there); with neither B nor A connected, the host decides (Natron#3010)
// 1.1 and 2.0: the render reads A and B in the Output's components (pixelInComponents, as Merge: an Alpha input is
//      (0, 0, 0, a), an RGB input is opaque), instead of failing (kOfxStatErrImageFormat) when an input image has
//      other components than the Output, on a host that doesn't apply the components that KeyMix requests, or
//      that gives the Output other components than A's (issue #697). Renders on the other hosts are unchanged.
// 2.0 (unreleased, fixed in place, issue #627): A, and B in the general context, keep their own components (RGB,
//      RGBA or Alpha), which the render reads in the Output's (an Alpha input is (0, 0, 0, a), as in Merge 3 and
//      AddMix), instead of being mapped to the Output's components by the host, whose conversion gave the colours
//      of an Alpha input (e.g. (a, a, a, a)); a B with other components than the Output is rendered, not passed
//      through (the host would convert it too). KeyMix 1 renders as before: Natron 2.5 projects rely on the host's
//      conversion.
// 2.0 (unreleased, fixed in place, #557): the weight of the mask (after Invert Mask) times Mix is clamped to [0, 1],
//      as in the reference host: a mask outside [0, 1] no longer extrapolates A and B. KeyMix 1 renders as before.

// From version 2, the inputs keep their own components (setClipOwnComponents(), see the History above)
static constexpr unsigned kVersionInputsOwnComponents = 2;
// From version 2, the weight of the mask is clamped to [0, 1] (MaskClampEnum::eMaskClampWeight, see the History above)
static constexpr unsigned kVersionMaskClamp = 2;

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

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
#define kParamProcessRHint  "Process red channel."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G"
#define kParamProcessGHint  "Process green channel."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B"
#define kParamProcessBHint  "Process blue channel."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A"
#define kParamProcessAHint  "Process alpha channel."
#endif

#define kParamBBox "bbox"
#define kParamBBoxLabel "Bounding Box"
#define kParamBBoxHint "What to use as the output image's bounding box. Where the Mask is not used (Mix 0, no A channel processed, no Mask, or Apply Mask off), the output is B, with the bounding box of B, whatever this choice."
#define kParamBBoxOptionUnion "Union", "Union of the bounding boxes of A and B.", "union"
#define kParamBBoxOptionB "B", "Bounding box of input B.", "b"
#define kParamBBoxOptionA "A", "Bounding box of input A.", "a"

enum class BBoxEnum
{
    eUnion = 0,
    eB,
    eA,
};

#define kClipA "A"
#define kClipAHint "The image sequence to mix with input B."
#define kClipB "B"
#define kClipBHint "The main input. This input is passed through when the KeyMix node is disabled."
// in the filter context, B is the mandated Source clip (ofxImageEffectContexts.rst, The Filter Context)
inline const char*
clipBName(ContextEnum context)
{
    return (context == eContextFilter) ? kOfxImageEffectSimpleSourceClipName : kClipB;
}


class KeyMixProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImgA;
    const Image *_srcImgB;
    int _srcNCompsA; // the components of A and B, which may differ from the Output's (pixelInComponents)
    int _srcNCompsB;
    const Image *_maskImg;
    double _mix;
    bool _maskInvert;
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)
    std::bitset<4> _aChannels;
    bool _alphaOnlyUsesR; // version 1: with Alpha-only images, the R checkbox controls alpha

public:

    KeyMixProcessorBase(ImageEffect &instance,
                        bool alphaOnlyUsesR)
        : ImageProcessor(instance)
        , _srcImgA(NULL)
        , _srcImgB(NULL)
        , _srcNCompsA(0)
        , _srcNCompsB(0)
        , _maskImg(NULL)
        , _mix(1.)
        , _maskInvert(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
        , _aChannels()
        , _alphaOnlyUsesR(alphaOnlyUsesR)
    {
    }

    void setSrcImg(const Image *A,
                   const Image *B)
    {
        _srcImgA = A;
        _srcImgB = B;
        _srcNCompsA = A ? A->getPixelComponentCount() : 0;
        _srcNCompsB = B ? B->getPixelComponentCount() : 0;
    }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    MaskClampEnum maskClamp) { _maskImg = v; _maskInvert = maskInvert; _maskClamp = maskClamp; }

    void setValues(double mix,
                   std::bitset<4> aChannels)
    {
        _mix = mix;
        assert(aChannels.size() == 4);
        _aChannels = aChannels;
    }
};


template <class PIX, int nComponents, int maxValue>
class KeyMixProcessor
    : public KeyMixProcessorBase
{
public:
    KeyMixProcessor(ImageEffect &instance,
                    bool alphaOnlyUsesR)
        : KeyMixProcessorBase(instance, alphaOnlyUsesR)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        // With Alpha-only images, the only component is alpha, so it is controlled by the A checkbox.
        // Version 1 used the R checkbox for it, which is kept so that old projects render the same.
        const bool alphaFromA = (nComponents == 1) && !_alphaOnlyUsesR;
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        PIX bufA[nComponents]; // an A or B pixel in the Output's components (pixelInComponents)
        PIX bufB[nComponents];

        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; ++x) {
                const PIX *srcPixA = MergeComponents::pixelInComponents<PIX, nComponents, maxValue>( static_cast<const PIX *>(_srcImgA ? _srcImgA->getPixelAddress(x, y) : NULL), _srcNCompsA, bufA );
                const PIX *srcPixB = MergeComponents::pixelInComponents<PIX, nComponents, maxValue>( static_cast<const PIX *>(_srcImgB ? _srcImgB->getPixelAddress(x, y) : NULL), _srcNCompsB, bufB );


                if (srcPixA) {
                    for (std::size_t c = 0; c < nComponents; ++c) {
                        // all images are supposed to be black and transparent outside o
                        tmpPix[c] = (_aChannels[alphaFromA ? 3 : c] && srcPixA) ? srcPixA[c] : 0.f;
                    }
                } else {
                    // everything is black and transparent
                    for (int c = 0; c < 4; ++c) {
                        tmpPix[c] = 0;
                    }
                }

                // tmpPix has 4 components, but we only need the first nComponents

                // ofxsMaskMixPix takes denormalized input
                ofxsMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, x, y, srcPixB, true, _maskImg, (float)_mix, _maskInvert, dstPix,
                                                                 /*maskFringe=*/ false, _maskClamp);
                // copy unprocessed channels from B
                for (int c = 0; c < nComponents; ++c) {
                    if (!_aChannels[alphaFromA ? 3 : c]) {
                        dstPix[c] = srcPixB ? srcPixB[c] : 0;
                    }
                }

                dstPix += nComponents;
            }
        }
    } // multiThreadProcessImages
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class KeyMixPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    KeyMixPlugin(OfxImageEffectHandle handle,
                 unsigned int majorVersion)
        : ImageEffect(handle)
        , _alphaOnlyUsesR(majorVersion < 2)
        , _inputsKeepOwnComponents(majorVersion >= kVersionInputsOwnComponents)
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, kVersionMaskClamp) )
        , _dstClip(NULL)
        , _srcClipA(NULL)
        , _srcClipB(NULL)
        , _maskClip(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB || _dstClip->getPixelComponents() == ePixelComponentRGBA || _dstClip->getPixelComponents() == ePixelComponentAlpha) );
        _srcClipA = fetchClip(kClipA);
        assert( _srcClipA && (!_srcClipA->isConnected() || _srcClipA->getPixelComponents() == ePixelComponentRGB || _srcClipA->getPixelComponents() == ePixelComponentRGBA || _srcClipA->getPixelComponents() == ePixelComponentAlpha) );


        _srcClipB = fetchClip( clipBName( getContext() ) );
        assert( _srcClipB && (!_srcClipB->isConnected() || _srcClipB->getPixelComponents() == ePixelComponentRGB || _srcClipB->getPixelComponents() == ePixelComponentRGBA || _srcClipB->getPixelComponents() == ePixelComponentAlpha) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        assert(_mix && _maskInvert);

        _aChannels[0] = fetchBooleanParam(kParamProcessR);
        _aChannels[1] = fetchBooleanParam(kParamProcessG);
        _aChannels[2] = fetchBooleanParam(kParamProcessB);
        _aChannels[3] = fetchBooleanParam(kParamProcessA);
        assert(_aChannels[0] && _aChannels[1] && _aChannels[2] && _aChannels[3]);
        _bbox = fetchChoiceParam(kParamBBox);
        assert(_bbox);
    }

private:
    // override the rod call
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /* the union of the connected inputs' frame ranges, in the general context */
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(KeyMixProcessorBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /* is the Mask image used at time (connected, and Apply Mask on)? */
    bool maskApplied(double time) const
    {
        return ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected();
    }

    /* is the output B everywhere at time (Mix 0, no A channel, or no mask)? isIdentity then returns B,
       and getRegionOfDefinition the B RoD */
    bool outputIsB(double time) const
    {
        if (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) {
            return true;
        }
        bool anyAChannel = false;
        for (BooleanParam* const p : _aChannels) {
            anyAChannel = anyAChannel || p->getValueAtTime(time);
        }

        // render() always mixes through the mask (domask is true in multiThreadProcessImages): without a
        // mask image (Mask disconnected, or Apply Mask off), the mask is 0 and the output is B
        return !anyAChannel || !maskApplied(time);
    }
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

private:
    template<int nComponents>
    void renderForComponents(const RenderArguments &args);

    template <class PIX, int nComponents, int maxValue>
    void renderForBitDepth(const RenderArguments &args);

    bool _alphaOnlyUsesR; // version 1: with Alpha-only images, the R checkbox controls alpha
    bool _inputsKeepOwnComponents; // version 2: the inputs keep their own components (issue #627)
    const MaskClampEnum _maskClamp; // the mask clamp of this major version
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClipA;
    Clip *_srcClipB;
    Clip *_maskClip;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _aChannels[4];
    ChoiceParam* _bbox;
};


// The OFX spec only calls kOfxImageEffectActionGetTimeDomain in the general context, where every input is optional (its
// default would be infinite): the spec's rule applied to the connected non-mask inputs, their union
bool
KeyMixPlugin::getTimeDomain(OfxRangeD &range)
{
    if (getContext() != eContextGeneral) {
        return false;
    }

    return ofxsTimeDomainUnionOfConnectedClips({ _srcClipB, _srcClipA }, range);
}

// override the rod call
bool
KeyMixPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                    OfxRectD &rod)
{
    const double time = args.time;

    // the same test as isIdentity, so that the RoD is the one of the identity clip, whatever the Bounding Box
    if ( outputIsB(time) ) {
        if ( _srcClipB->isConnected() ) {
            OfxRectD rodB = _srcClipB->getRegionOfDefinition(time);
            rod = rodB;

            return true;
        }

        return false;
    }

    const auto bbox = static_cast<BBoxEnum>( _bbox->getValueAtTime(time) );
    switch (bbox) {
    case BBoxEnum::eB:
    case BBoxEnum::eA: {
        // as in Merge: the host's default RoD if that input is not connected
        Clip* const clip = (bbox == BBoxEnum::eB) ? _srcClipB : _srcClipA;
        if ( clip->isConnected() ) {
            rod = clip->getRegionOfDefinition(time);

            return true;
        }

        return false;
    }
    case BBoxEnum::eUnion:
        break;
    }

    if ( _srcClipB->isConnected() ) {
        rod = _srcClipB->getRegionOfDefinition(time);
    } else {
        rod.x1 = rod.y1 = rod.x2 = rod.y2 = 0.;
    }
    if ( _srcClipA->isConnected() ) {
        Coords::rectBoundingBox(rod, _srcClipA->getRegionOfDefinition(time), &rod);
    }

    return true;
} // KeyMixPlugin::getRegionOfDefinition

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
KeyMixPlugin::setupAndProcess(KeyMixProcessorBase &processor,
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
    auto_ptr<const Image> srcA( ( _srcClipA && _srcClipA->isConnected() ) ?
                                     _srcClipA->fetchImage(time) : 0 );
    auto_ptr<const Image> srcB( ( _srcClipB && _srcClipB->isConnected() ) ?
                                     _srcClipB->fetchImage(time) : 0 );

    if ( srcA.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(srcA, args);
# endif
        // A is read in the Output's components (pixelInComponents), but must have its depth
        if (srcA->getPixelDepth() != dstBitDepth) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    if ( srcB.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(srcB, args);
# endif
        // B too
        if (srcB->getPixelDepth() != dstBitDepth) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    // auto ptr for the mask.
    const bool doMasking = maskApplied(time);
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);

    // do we do masking
    if (doMasking) {
        bool maskInvert;
        _maskInvert->getValueAtTime(time, maskInvert);

        // Set it in the processor
        processor.setMaskImg(mask.get(), maskInvert, _maskClamp);
    }

    double mix = _mix->getValueAtTime(time);
    std::bitset<4> aChannels;
    for (std::size_t c = 0; c < 4; ++c) {
        aChannels[c] = _aChannels[c]->getValueAtTime(time);
    }
    processor.setValues(mix, aChannels);
    processor.setDstImg( dst.get() );
    processor.setSrcImg( srcA.get(), srcB.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // KeyMixPlugin::setupAndProcess

template<int nComponents>
void
KeyMixPlugin::renderForComponents(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();

    switch (dstBitDepth) {
    case eBitDepthUByte: {
        renderForBitDepth<unsigned char, nComponents, 255>(args);
        break;
    }
    case eBitDepthUShort: {
        renderForBitDepth<unsigned short, nComponents, 65535>(args);
        break;
    }
    case eBitDepthFloat: {
        renderForBitDepth<float, nComponents, 1>(args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

template <class PIX, int nComponents, int maxValue>
void
KeyMixPlugin::renderForBitDepth(const RenderArguments &args)
{
    KeyMixProcessor<PIX, nComponents, maxValue> fred(*this, _alphaOnlyUsesR);

    setupAndProcess(fred, args);
} // KeyMixPlugin::renderForBitDepth

// the overridden render function
void
KeyMixPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClipA->isConnected() || _srcClipA->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClipA->isConnected() || _srcClipA->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert( kSupportsMultipleClipPARs   || !_srcClipB->isConnected() || _srcClipB->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClipB->isConnected() || _srcClipB->getPixelDepth()       == _dstClip->getPixelDepth() );
    if (dstComponents == ePixelComponentRGBA) {
        renderForComponents<4>(args);
    } else if (dstComponents == ePixelComponentRGB) {
        renderForComponents<3>(args);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderForComponents<2>(args);
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        renderForComponents<1>(args);
    }
}

void
KeyMixPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    PixelComponentEnum outputComps = getDefaultOutputClipComponents();
    // version 2: the inputs keep their own components, and render() reads them in the Output's (pixelInComponents);
    // version 1: they are mapped to the Output's components, as Natron 2.5 projects expect
    const bool ownComponents = _inputsKeepOwnComponents;

    if (getContext() == eContextFilter) {
        // "In all contexts, except for the general context, mandated input clips cannot have their
        // component types remapped, nor can the output" (ofxClipPreferences.rst), and in the filter
        // context the Output "will always be the same as the Source clip" (ofxImageEffectContexts.rst):
        // remap only A, which is optional. Version 1 maps it to the default Output components, which are the
        // components of Source (B), or, with Source disconnected, the host's default (the union of the other
        // inputs); render() reads A in the Output's components anyway (pixelInComponents), so that a host that
        // gives the Output other components still renders.
        if (ownComponents) {
            MergeComponents::setClipOwnComponents(clipPreferences, *_srcClipA);
        } else {
            clipPreferences.setClipComponents(*_srcClipA, outputComps);
        }
    } else {
        // General context: "all input clips may be remapped, as can the output clip"
        // (ofxClipPreferences.rst), so that the Output does not depend on the host's default
        clipPreferences.setClipComponents(*_dstClip, outputComps);
        for (Clip* clip : { _srcClipA, _srcClipB }) {
            if (ownComponents) {
                MergeComponents::setClipOwnComponents(clipPreferences, *clip);
            } else {
                clipPreferences.setClipComponents(*clip, outputComps);
            }
        }
    }
#ifdef OFX_EXTENSIONS_NATRON
    // the output format is the format of the B clip if it is connected
    if ( _srcClipB && _srcClipB->isConnected() ) {
        OfxRectI format;
        _srcClipB->getFormat(format);
        clipPreferences.setOutputFormat(format);
    }
#endif
}

bool
KeyMixPlugin::isIdentity(const IsIdentityArguments &args,
                         Clip * &identityClip,
                         double & /*identityTime*/
                         , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;

    // From version 2, a B with other components than the Output is rendered, not passed through
    // (inputComponentsDifferFromOutput(), issue #627)
    if ( _inputsKeepOwnComponents && MergeComponents::inputComponentsDifferFromOutput(*_srcClipB, *_dstClip) ) {
        return false;
    }

    // as getRegionOfDefinition() assumes
    if ( outputIsB(time) ) {
        identityClip = _srcClipB;

        return true;
    }

    // Outside the mask RoD, the mask is 0 and render() gives B. Everywhere else, it gives
    // A * m * mix + B * (1 - m * mix), with A black and transparent outside the A RoD (render sets
    // tmpPix to 0 there): even out of A, B is attenuated where the mask is non-zero, so the A RoD
    // cannot make the effect an identity. With Invert Mask, the mask RoD excludes nothing (m = 1
    // outside the mask RoD).
    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClipB;

        return true;
    }

    return false;
} // KeyMixPlugin::isIdentity

mDeclarePluginFactoryVersioned(KeyMixPluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
KeyMixPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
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
} // >::describe

template<unsigned int majorVersion>
void
KeyMixPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                       ContextEnum context)
{
    // the filter context mandates an input clip named Source: it is B there
    ClipDescriptor* srcClipB = desc.defineClip( clipBName(context) );

    srcClipB->setHint(kClipBHint);
    srcClipB->addSupportedComponent( ePixelComponentRGBA );
    srcClipB->addSupportedComponent( ePixelComponentRGB );
    srcClipB->addSupportedComponent( ePixelComponentXY );
    srcClipB->addSupportedComponent( ePixelComponentAlpha );
    srcClipB->setTemporalClipAccess(false);
    srcClipB->setSupportsTiles(kSupportsTiles);

    //Optional: If we want a render to be triggered even if one of the inputs is not connected
    //they need to be optional.
    // (the mandated Source clip of the filter context is not optional)
    srcClipB->setOptional(context != eContextFilter); // B clip is optional

    ClipDescriptor* srcClipA = desc.defineClip(kClipA);
    srcClipA->setHint(kClipAHint);
    srcClipA->addSupportedComponent( ePixelComponentRGBA );
    srcClipA->addSupportedComponent( ePixelComponentRGB );
    srcClipA->addSupportedComponent( ePixelComponentXY );
    srcClipA->addSupportedComponent( ePixelComponentAlpha );
    srcClipA->setTemporalClipAccess(false);
    srcClipA->setSupportsTiles(kSupportsTiles);
    srcClipA->setOptional(true);

    //Optional: If we want a render to be triggered even if one of the inputs is not connected
    //they need to be optional.
    srcClipA->setOptional(true);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);


    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessR);
        param->setLabel(kParamProcessRLabel);
        param->setHint(kParamProcessRHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessG);
        param->setLabel(kParamProcessGLabel);
        param->setHint(kParamProcessGHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessB);
        param->setLabel(kParamProcessBLabel);
        param->setHint(kParamProcessBHint);
        param->setDefault(true);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessA);
        param->setLabel(kParamProcessALabel);
        param->setHint(kParamProcessAHint);
        param->setDefault(true);
        if (page) {
            page->addChild(*param);
        }
    }

    ofxsMaskMixDescribeParams(desc, page);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamBBox);
        param->setLabel(kParamBBoxLabel);
        param->setHint(kParamBBoxHint);
        assert( param->getNOptions() == static_cast<int>(BBoxEnum::eUnion) );
        param->appendOption(kParamBBoxOptionUnion);
        assert( param->getNOptions() == static_cast<int>(BBoxEnum::eB) );
        param->appendOption(kParamBBoxOptionB);
        assert( param->getNOptions() == static_cast<int>(BBoxEnum::eA) );
        param->appendOption(kParamBBoxOptionA);
        param->setAnimates(true);
        param->setDefault( static_cast<int>(BBoxEnum::eUnion) );
        if (page) {
            page->addChild(*param);
        }
    }
} // >::describeInContext

template<unsigned int majorVersion>
ImageEffect*
KeyMixPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                    ContextEnum /*context*/)
{
    return new KeyMixPlugin(handle, majorVersion);
}

static KeyMixPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

// Version 1: with Alpha-only images, the R checkbox controls the alpha channel
static KeyMixPluginFactory<1> pv1(kPluginIdentifier, 1); // 1.1: filter context fix (see History)
mRegisterPluginFactoryInstance(pv1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
