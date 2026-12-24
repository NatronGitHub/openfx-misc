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

#include "CImgFilter.h"

using namespace OFX;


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

CImgFilterPluginHelperBase::CImgFilterPluginHelperBase(OfxImageEffectHandle handle,
                                                       bool usesMask, // true if the mask parameter to render should be a single-channel image containing the mask
                                                       bool supportsComponentRemapping, // true if the number and order of components of the image passed to render() has no importance
                                                       bool supportsTiles,
                                                       bool supportsMultiResolution,
                                                       bool supportsRenderScale,
                                                       bool defaultUnpremult /* = true*/,
                                                       bool isFilter /* = true*/)
    : ImageEffect(handle)
    , _dstClip(NULL)
    , _srcClip(NULL)
    , _maskClip(NULL)
    , _processR(NULL)
    , _processG(NULL)
    , _processB(NULL)
    , _processA(NULL)
    , _premult(NULL)
    , _premultChannel(NULL)
    , _premultInvert(NULL)
    , _mix(NULL)
    , _maskApply(NULL)
    , _maskInvert(NULL)
    , _maskFringe(NULL)
    , _usesMask(usesMask)
    , _supportsComponentRemapping(supportsComponentRemapping)
    , _supportsTiles(getImageEffectHostDescription()->supportsTiles && supportsTiles)
    , _supportsMultiResolution(getImageEffectHostDescription()->supportsMultiResolution && supportsMultiResolution)
    , _supportsRenderScale(supportsRenderScale)
    , _defaultUnpremult(defaultUnpremult)
    , _premultChanged(NULL)
    , _maskClamp(MaskClampEnum::eMaskClampNone)
    , _premultRule(PremultRuleEnum::ePremultRuleLegacy)
{
    _dstClip = fetchClip(kOfxImageEffectOutputClipName);
    assert( _dstClip && (!_dstClip->isConnected() || isSupportedComponents( _dstClip->getPixelComponents() ) ) );
    if (isFilter) {
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || isSupportedComponents( _srcClip->getPixelComponents() ) ) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
    }

    if ( paramExists(kParamProcessR) ) {
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
    }
    if ( paramExists(kParamPremult) ) {
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = ( paramExists(kParamPremultInvert) ? fetchBooleanParam(kParamPremultInvert) : NULL );
        assert(_premult && _premultChannel);
    }
    _mix = fetchDoubleParam(kParamMix);
    _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
    _maskInvert = fetchBooleanParam(kParamMaskInvert);
    _maskFringe = ( paramExists(kParamMaskFringe) ? fetchBooleanParam(kParamMaskFringe) : NULL );
    assert(_mix && _maskInvert);
    if ( paramExists(kParamPremultChanged) ) {
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);
    }
}

// render() copies Source with the Output components, so they must be the same. The filter and paint
// contexts guarantee it ("a plugin cannot change the component type of the Output clip, it will always
// be the same as the Source clip", ofxImageEffectContexts.rst), but in the general context "all input
// clips may be remapped, as can the output clip" (ofxClipPreferences.rst), and the hosts' defaults
// differ (e.g. RGBA for an RGB Source with an Alpha Mask). So both get the components the host mapped
// Source to, which the plug-in declares on both clips (issue #251).
void
CImgFilterPluginHelperBase::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    if ( (getContext() != eContextGeneral) || !_srcClip || !_srcClip->isConnected() ) {
        return;
    }
    const PixelComponentEnum srcComponents = _srcClip->getPixelComponents();
    if ( isSupportedComponents(srcComponents) ) {
        clipPreferences.setClipComponents(*_srcClip, srcComponents);
        clipPreferences.setClipComponents(*_dstClip, srcComponents);
    }
}

void
CImgFilterPluginHelperBase::changedClip(const InstanceChangedArgs &args,
                                        const std::string &clipName)
{
    if ( (clipName == kOfxImageEffectSimpleSourceClipName) &&
         _srcClip && _srcClip->isConnected() &&
         ( args.reason == eChangeUserEdit) ) {
        // ePremultRuleReference: connecting a premultiplied Source no longer checks (Un)premult (setPremultRule())
        if ( _defaultUnpremult && (_premultRule == PremultRuleEnum::ePremultRuleLegacy) &&
             _premult && _premultChanged && !_premultChanged->getValue() ) {
            if (_srcClip->getPixelComponents() != ePixelComponentRGBA) {
                _premult->setValue(false);
            } else {
                switch ( _srcClip->getPreMultiplication() ) {
                case eImageOpaque:
                    _premult->setValue(false);
                    break;
                case eImagePreMultiplied:
                    _premult->setValue(true);
                    break;
                case eImageUnPreMultiplied:
                    _premult->setValue(false);
                    break;
                }
            }
        }
    }
}

void
cimgThrowBitDepthUnsupported(ImageEffect& effect)
{
    effect.setPersistentMessage(Message::eMessageError, "", kCImgFilterBitDepthUnsupportedMessage);
    throw OFX::Exception::Suite(kOfxStatFailed); // as throwSuiteStatusException(kOfxStatFailed)
}

void
CImgFilterPluginHelperBase::throwComponentsUnsupported()
{
    setPersistentMessage(Message::eMessageError, "", kCImgFilterComponentsUnsupportedMessage);
    throwSuiteStatusException(kOfxStatFailed);
}

void
CImgFilterPluginHelperBase::changedParam(const InstanceChangedArgs &args,
                                         const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h),
    // the unsupported bit depth error included
    clearPersistentMessage();
    if (paramName == kParamPremult) {
        if ( (args.reason == eChangeUserEdit) && _premultChanged ) {
            _premultChanged->setValue(true);
        }
        ofxsPremultUpdateProcessAEnabled(_processA, _premult, _premultRule);
    }
}

PageParamDescriptor*
CImgFilterPluginHelperBase::describeInContextBegin(bool sourceIsOptional,
                                                   ImageEffectDescriptor &desc,
                                                   ContextEnum context,
                                                   bool supportsRGBA,
                                                   bool supportsRGB,
                                                   bool supportsXY,
                                                   bool supportsAlpha,
                                                   bool supportsTiles,
                                                   bool processRGB,
                                                   bool processAlpha,
                                                   bool processIsSecret)
{
    PageParamDescriptor *page = describeInContextClips(sourceIsOptional, desc, context,
                                                       supportsRGBA, supportsRGB, supportsXY, supportsAlpha,
                                                       supportsTiles);
    describeProcessParams(desc, page, processRGB, processAlpha, processIsSecret);

    return page;
} // CImgFilterPluginHelperBase::describeInContextBegin

PageParamDescriptor*
CImgFilterPluginHelperBase::describeInContextClips(bool sourceIsOptional,
                                                   ImageEffectDescriptor &desc,
                                                   ContextEnum context,
                                                   bool supportsRGBA,
                                                   bool supportsRGB,
                                                   bool supportsXY,
                                                   bool supportsAlpha,
                                                   bool supportsTiles)
{
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif

    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    if (supportsRGBA) {
        srcClip->addSupportedComponent(ePixelComponentRGBA);
    }
    if (supportsRGB) {
        srcClip->addSupportedComponent(ePixelComponentRGB);
    }
#ifdef OFX_EXTENSIONS_NATRON
    if (supportsXY) {
        srcClip->addSupportedComponent(ePixelComponentXY);
    }
#endif
    if (supportsAlpha) {
        srcClip->addSupportedComponent(ePixelComponentAlpha);
    }
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(supportsTiles);
    srcClip->setIsMask(false);
    // "Any input clips that are specified must be optional" in the generator context (OFX spec, Generator Context)
    if ( ( (context == eContextGeneral) && sourceIsOptional ) || (context == eContextGenerator) ) {
        srcClip->setOptional(true);
    }

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    if (supportsRGBA) {
        dstClip->addSupportedComponent(ePixelComponentRGBA);
    }
    if (supportsRGB) {
        dstClip->addSupportedComponent(ePixelComponentRGB);
    }
#ifdef OFX_EXTENSIONS_NATRON
    if (supportsXY) {
        dstClip->addSupportedComponent(ePixelComponentXY);
    }
#endif
    if (supportsAlpha) {
        dstClip->addSupportedComponent(ePixelComponentAlpha);
    }
    dstClip->setSupportsTiles(supportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(supportsTiles);
    maskClip->setIsMask(true);

    // create the params
    return desc.definePageParam("Controls");
} // CImgFilterPluginHelperBase::describeInContextClips

void
CImgFilterPluginHelperBase::describeProcessParams(ImageEffectDescriptor &desc,
                                                  PageParamDescriptor* page,
                                                  bool processRGB,
                                                  bool processAlpha,
                                                  bool processIsSecret)
{
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessR);
        param->setLabel(kParamProcessRLabel);
        param->setHint(kParamProcessRHint);
        param->setDefault(processRGB);
        param->setIsSecretAndDisabled(processIsSecret);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessG);
        param->setLabel(kParamProcessGLabel);
        param->setHint(kParamProcessGHint);
        param->setDefault(processRGB);
        param->setIsSecretAndDisabled(processIsSecret);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessB);
        param->setLabel(kParamProcessBLabel);
        param->setHint(kParamProcessBHint);
        param->setDefault(processRGB);
        param->setIsSecretAndDisabled(processIsSecret);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessA);
        param->setLabel(kParamProcessALabel);
        param->setHint(kParamProcessAHint);
        param->setDefault(processAlpha);
        param->setIsSecretAndDisabled(processIsSecret);
        if (page) {
            page->addChild(*param);
        }
    }
} // CImgFilterPluginHelperBase::describeProcessParams

void
CImgFilterPluginHelperBase::describeInContextEnd(ImageEffectDescriptor &desc,
                                                 ContextEnum /*context*/,
                                                 PageParamDescriptor* page,
                                                 bool hasUnpremult,
                                                 bool hasMask,
                                                 PremultRuleEnum premultRule)
{
    if (hasMask) {
        ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    }
    if (hasUnpremult) {
        ofxsPremultDescribeParams(desc, page, /*premultInvert=*/ true, premultRule);
    }
    ofxsMixDescribeParams(desc, page);
    if (!hasMask) {
        // there is no mask clip: keep the maskInvert param (secret) for backward compatibility
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamMaskInvert);
        param->setLabel(kParamMaskInvertLabel);
        param->setHint(kParamMaskInvertHint);
        param->setIsSecretAndDisabled(true);
        if (page) {
            page->addChild(*param);
        }
    }

    if (hasUnpremult) {
        ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
    }
}

PixelProcessorFilterBase*
CImgFilterPluginHelperBase::createPixelCopier(int dstPixelComponentCount)
{
    switch (dstPixelComponentCount) {
    case 4:
        return new PixelCopier<float, 4>(*this);
    case 3:
        return new PixelCopier<float, 3>(*this);
    case 2:
        return new PixelCopier<float, 2>(*this);
    case 1:
        return new PixelCopier<float, 1>(*this);
    default:
        return NULL;
    }
}

PixelProcessorFilterBase*
CImgFilterPluginHelperBase::createSrcToTmpCopier(bool hasSrc,
                                                 PixelComponentEnum dstPixelComponents,
                                                 int dstPixelComponentCount)
{
    if (!hasSrc) {
        // no src, fill with black & transparent
        return new BlackFiller<float>(*this, dstPixelComponentCount);
    }
    if (dstPixelComponents == ePixelComponentRGBA) {
        return new PixelCopierUnPremult<float, 4, 1, float, 4, 1>(*this);
    }

    // just copy, no premult
    return createPixelCopier(dstPixelComponentCount);
}

PixelProcessorFilterBase*
CImgFilterPluginHelperBase::createTmpToDstCopier(PixelComponentEnum dstPixelComponents,
                                                 int dstPixelComponentCount,
                                                 bool doMasking)
{
    if (dstPixelComponents == ePixelComponentRGBA) {
        return new PixelCopierPremultMaskMix<float, 4, 1, float, 4, 1>(*this);
    }
    // just copy, no premult
    switch (dstPixelComponentCount) {
    case 4:
        return doMasking ? static_cast<PixelProcessorFilterBase*>( new PixelCopierMaskMix<float, 4, 1, true>(*this) )
                         : static_cast<PixelProcessorFilterBase*>( new PixelCopierMaskMix<float, 4, 1, false>(*this) );
    case 3:
        return doMasking ? static_cast<PixelProcessorFilterBase*>( new PixelCopierMaskMix<float, 3, 1, true>(*this) )
                         : static_cast<PixelProcessorFilterBase*>( new PixelCopierMaskMix<float, 3, 1, false>(*this) );
    case 2:
        return doMasking ? static_cast<PixelProcessorFilterBase*>( new PixelCopierMaskMix<float, 2, 1, true>(*this) )
                         : static_cast<PixelProcessorFilterBase*>( new PixelCopierMaskMix<float, 2, 1, false>(*this) );
    case 1:
        return doMasking ? static_cast<PixelProcessorFilterBase*>( new PixelCopierMaskMix<float, 1, 1, true>(*this) )
                         : static_cast<PixelProcessorFilterBase*>( new PixelCopierMaskMix<float, 1, 1, false>(*this) );
    default:
        return NULL;
    }
}

/* set up and run a copy processor */
void
CImgFilterPluginHelperBase::setupAndCopy(PixelProcessorFilterBase & processor,
                                         double time,
                                         const OfxRectI &renderWindow,
                                         const OfxPointD &renderScale,
                                         const Image* orig,
                                         const Image* mask,
                                         const void *srcPixelData,
                                         const OfxRectI& srcBounds,
                                         PixelComponentEnum srcPixelComponents,
                                         int srcPixelComponentCount,
                                         BitDepthEnum srcBitDepth,
                                         int srcRowBytes,
                                         int srcBoundary,
                                         void *dstPixelData,
                                         const OfxRectI& dstBounds,
                                         PixelComponentEnum dstPixelComponents,
                                         int dstPixelComponentCount,
                                         BitDepthEnum dstPixelDepth,
                                         int dstRowBytes,
                                         bool premult,
                                         int premultChannel,
                                         double mix,
                                         bool maskInvert)
{
# ifndef NDEBUG
    // src may not be valid over the renderWindow
    //assert(srcPixelData &&
    //       srcBounds.x1 <= renderWindow.x1 && renderWindow.x2 <= srcBounds.x2 &&
    //       srcBounds.y1 <= renderWindow.y1 && renderWindow.y2 <= srcBounds.y2);
    // dst must be valid over the renderWindow
    assert(dstPixelData &&
           dstBounds.x1 <= renderWindow.x1 && renderWindow.x2 <= dstBounds.x2 &&
           dstBounds.y1 <= renderWindow.y1 && renderWindow.y2 <= dstBounds.y2);
    // make sure bit depths are sane
    if ( srcPixelData && (srcBitDepth != dstPixelDepth) ) {
        throwSuiteStatusException(kOfxStatErrFormat);
    }
# endif

    if ( Coords::rectIsEmpty(renderWindow) ) {
        return;
    }
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    if (doMasking) {
        processor.doMasking(true);
        processor.setMaskImg( mask, maskInvert, (_maskFringe && _maskFringe->getValueAtTime(time)), _maskClamp );
    }

    // set the images
    assert(dstPixelData);
    processor.setOrigImg(orig);
    processor.setDstImg(dstPixelData, dstBounds, dstPixelComponents, dstPixelComponentCount, dstPixelDepth, dstRowBytes);
    assert(0 <= srcBoundary && srcBoundary <= 2);
    processor.setSrcImg(srcPixelData, srcBounds, srcPixelComponents, srcPixelComponentCount, srcBitDepth, srcRowBytes, srcBoundary);

    // set the render window
    processor.setRenderWindow(renderWindow, renderScale);

    processor.setPremultMaskMix( premult, premultChannel, mix, premult && (_premultInvert && _premultInvert->getValueAtTime(time)),
                                 _premultRule );

    // Call the base class process member, this will call the derived templated process code
    processor.process();
}

// utility functions
bool
CImgFilterPluginHelperBase::maskLineIsZero(const Image* mask,
                                           int x1,
                                           int x2,
                                           int y,
                                           bool maskInvert)
{
    assert( !mask || (mask->getPixelComponents() == ePixelComponentAlpha && mask->getPixelDepth() == eBitDepthFloat) );

    if (maskInvert) {
        if (!mask) {
            return false;
        }
        const OfxRectI& maskBounds = mask->getBounds();
        // if part of the line is out of maskbounds, then mask is 1 at these places
        // (x2 and maskBounds.x2 are both exclusive bounds)
        if ( (y < maskBounds.y1) || (maskBounds.y2 <= y) || (x1 < maskBounds.x1) || (maskBounds.x2 < x2) ) {
            return false;
        }
        // the whole line is within the mask
        const float *p = reinterpret_cast<const float*>( mask->getPixelAddress(x1, y) );
        assert(p);
        for (int x = x1; x < x2; ++x, ++p) {
            if (*p != 1.) {
                return false;
            }
        }
    } else {
        if (!mask) {
            return true;
        }
        const OfxRectI& maskBounds = mask->getBounds();
        // if the line is completely out of the mask, it is 0
        if ( (y < maskBounds.y1) || (maskBounds.y2 <= y) ) {
            return true;
        }
        // restrict the search to the part of the line which is within the mask
        x1 = (std::max)(x1, maskBounds.x1);
        x2 = (std::min)(x2, maskBounds.x2);
        if (x1 < x2) { // the line is not empty
            const float *p = reinterpret_cast<const float*>( mask->getPixelAddress(x1, y) );
            assert(p);

            for (int x = x1; x < x2; ++x, ++p) {
                if (*p != 0.) {
                    return false;
                }
            }
        }
    }

    return true;
}

bool
CImgFilterPluginHelperBase::maskColumnIsZero(const Image* mask,
                                             int x,
                                             int y1,
                                             int y2,
                                             bool maskInvert)
{
    if (!mask) {
        return (!maskInvert);
    }

    assert(mask->getPixelComponents() == ePixelComponentAlpha && mask->getPixelDepth() == eBitDepthFloat);
    // may be negative (kOfxImagePropRowBytes): divide as int, not as size_t (ES.46)
    const int rowElems = mask->getRowBytes() / static_cast<int>( sizeof(float) );

    if (maskInvert) {
        const OfxRectI& maskBounds = mask->getBounds();
        // if part of the column is out of maskbounds, then mask is 1 at these places
        // (y2 and maskBounds.y2 are both exclusive bounds)
        if ( (x < maskBounds.x1) || (maskBounds.x2 <= x) || (y1 < maskBounds.y1) || (maskBounds.y2 < y2) ) {
            return false;
        }
        // the whole column is within the mask
        const float *p = reinterpret_cast<const float*>( mask->getPixelAddress(x, y1) );
        assert(p);
        for (int y = y1; y < y2; ++y,  p += rowElems) {
            if (*p != 1.) {
                return false;
            }
        }
    } else {
        const OfxRectI& maskBounds = mask->getBounds();
        // if the column is completely out of the mask, it is 0
        if ( (x < maskBounds.x1) || (maskBounds.x2 <= x) ) {
            return true;
        }
        // restrict the search to the part of the column which is within the mask
        y1 = (std::max)(y1, maskBounds.y1);
        y2 = (std::min)(y2, maskBounds.y2);
        if (y1 < y2) { // the column is not empty
            const float *p = reinterpret_cast<const float*>( mask->getPixelAddress(x, y1) );
            assert(p);

            for (int y = y1; y < y2; ++y,  p += rowElems) {
                if (*p != 0.) {
                    return false;
                }
            }
        }
    }

    return true;
}
