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
 * OFX SideBySide plugin.
 * Put the left and right view of the input next to each other.
 */

#include <algorithm>
#include <climits>
#include <string>

#include "ofxsProcessing.H"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiView.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "SideBySideOFX"
#define kPluginGrouping "Views/Stereo"
#define kPluginDescription "Put two views of the input next to each other: by default the first two views."
#define kPluginIdentifier "net.sf.openfx.sideBySidePlugin"
// version 1.1: works on hosts without the multiview suites (OFX 1.4): it then has one view; View 1
// and View 2 are the host's view chooser params where it has them, else view indices (by default
// 0 and 1, as the Left and Right choices of version 1.0), so that any view can be used, and Swap
// exchanges them; with views of different sizes, the output is twice the RoD of view 1 along the
// stacking axis, and vertically view 1 starts one row above view 2 (version 1.0 extended the RoD
// by the size of view 2, and vertically put view 1 above a band of the height of view 1)
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamVertical "vertical"
#define kParamVerticalLabel "Vertical"
#define kParamVerticalHint "Stack views vertically instead of horizontally"

#define kParamView1 "view1"
#define kParamView1Label "View 1"
#define kParamView1Hint "The first view, on the left, or at the top if Vertical is checked. As a view index, the first view of the project is 0."
#define kParamView2 "view2"
#define kParamView2Label "View 2"
#define kParamView2Hint "The second view, on the right, or at the bottom if Vertical is checked. As a view index, the first view of the project is 0."
#define kParamSwap "swap"
#define kParamSwapLabel "Swap"
#define kParamSwapHint "Swap View 1 and View 2."


// Base class for the RGBA and the Alpha processor
class SideBySideBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg1;
    const Image *_srcImg2;
    bool _vertical;
    // the first output column (horizontal) or row (vertical) of the second part: view 2 on the
    // right, or view 1 on top if vertical
    int _split;
    // the output pixel (x, y) is the pixel (x - shift.x, y - shift.y) of the view
    OfxPointI _shift1;
    OfxPointI _shift2;
    // the output's RoD, in pixels: black outside, whatever the host renders
    OfxRectI _rod;

public:
    /** @brief no arg ctor */
    SideBySideBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg1(NULL)
        , _srcImg2(NULL)
        , _vertical(false)
        , _split(0)
        , _shift1()
        , _shift2()
        , _rod()
    {
    }

    /** @brief set the left src image */
    void setSrcImg1(const Image *v) {_srcImg1 = v; }

    /** @brief set the right src image */
    void setSrcImg2(const Image *v) {_srcImg2 = v; }

    /** @brief set the stacking direction, the split, the shift of each view and the output's RoD */
    void setLayout(bool vertical,
                   int split,
                   const OfxPointI& shift1,
                   const OfxPointI& shift2,
                   const OfxRectI& rod) {_vertical = vertical; _split = split; _shift1 = shift1; _shift2 = shift2; _rod = rod; }
};

// template to do the RGBA processing
template <class PIX, int nComponents, int max>
class ImageSideBySide
    : public SideBySideBase
{
public:
    // ctor
    ImageSideBySide(ImageEffect &instance)
        : SideBySideBase(instance)
    {}

private:
    // and do some processing
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix;
                if ( (x < _rod.x1) || (x >= _rod.x2) || (y < _rod.y1) || (y >= _rod.y2) ) {
                    srcPix = 0;
                } else if ( ( _vertical && (y >= _split) ) || ( !_vertical && (x < _split) ) ) {
                    srcPix = static_cast<const PIX *>(_srcImg1 ? _srcImg1->getPixelAddress(x - _shift1.x, y - _shift1.y) : NULL);
                } else {
                    srcPix = static_cast<const PIX *>(_srcImg2 ? _srcImg2->getPixelAddress(x - _shift2.x, y - _shift2.y) : NULL);
                }

                if (srcPix) {
                    for (int c = 0; c < nComponents; c++) {
                        dstPix[c] = srcPix[c];
                    }
                } else {
                    // no data here, be black and transparent
                    for (int c = 0; c < nComponents; c++) {
                        dstPix[c] = 0;
                    }
                }

                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    }
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class SideBySidePlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    SideBySidePlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , vertical_(NULL)
        , view1_(NULL)
        , view2_(NULL)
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
        vertical_ = fetchBooleanParam(kParamVertical);
#ifdef OFX_EXTENSIONS_NUKE
        // view chooser params if the host has them (see describeInContext())
        const bool chooser = getParamType(kParamView1) == eViewChooserParam;
        view1_ = chooser ? fetchViewChooserParam(kParamView1) : fetchIntParam(kParamView1);
        view2_ = chooser ? fetchViewChooserParam(kParamView2) : fetchIntParam(kParamView2);
#else
        view1_ = fetchIntParam(kParamView1);
        view2_ = fetchIntParam(kParamView2);
#endif
        assert(vertical_ && view1_ && view2_);
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    // override the rod call
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    // override the roi call
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;

    /** @brief get the frame/views needed for input clips*/
    virtual void getFrameViewsNeeded(const FrameViewsNeededArguments& args, FrameViewsNeededSetter& frameViews) OVERRIDE FINAL;

    // the two views at time
    void getViews(double time, int* view1, int* view2) const;

    // the Swap button
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(SideBySideBase &, const RenderArguments &args);

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    BooleanParam *vertical_;
    IntParam *view1_;
    IntParam *view2_;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from


/* set up and run a processor */
void
SideBySidePlugin::setupAndProcess(SideBySideBase &processor,
                                  const RenderArguments &args)
{
    // get a dst image
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);

        return;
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

    // fetch main input image
    int view1, view2;
    getViews(args.time, &view1, &view2);
    if (!_srcClip || !_srcClip->isConnected()) {
        throwSuiteStatusException(kOfxStatFailed);

        return;
    }
    auto_ptr<const Image> src1( ( _srcClip && _srcClip->isConnected() ) ?
                                     fetchViewImage(_srcClip, args.time, view1) : 0 );
    auto_ptr<const Image> src2( ( _srcClip && _srcClip->isConnected() ) ?
                                     fetchViewImage(_srcClip, args.time, view2) : 0 );

    // make sure bit depths are sane
    if ( src1.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src1, args);
# endif
        BitDepthEnum srcBitDepth      = src1->getPixelDepth();
        PixelComponentEnum srcComponents = src1->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    if ( src2.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src2, args);
# endif
        BitDepthEnum srcBitDepth      = src2->getPixelDepth();
        PixelComponentEnum srcComponents = src2->getPixelComponents();

        // see if they have the same depths and bytes and all
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    bool vertical = vertical_->getValueAtTime(args.time);

    // The layout, in pixels at the render scale. Horizontal: view 1 where it is, then view 2 on
    // its right. Vertical: view 2 at the bottom of view 1's RoD, then, one row above it, view 1.
    // The views are not scaled, and the other coordinate is not shifted; the RoD
    // (getRegionOfDefinition()) cuts them. The RoDs are canonical: x is in pixels times the pixel
    // aspect ratio. The RoD of each image (kOfxImagePropRegionOfDefinition, in pixels at the render
    // scale) is used if it has one: during the render, Natron gives the same clip RoD (that of all
    // the views) for every view.
    const double par = _srcClip->getPixelAspectRatio();
    OfxRectI rod1 = src1.get() ? src1->getRegionOfDefinition() : OfxRectI();
    OfxRectI rod2 = src2.get() ? src2->getRegionOfDefinition() : OfxRectI();
    if ( Coords::rectIsEmpty(rod1) ) {
        Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(args.time, view1), args.renderScale, par, &rod1);
    }
    if ( Coords::rectIsEmpty(rod2) ) {
        Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(args.time, view2), args.renderScale, par, &rod2);
    }
    const int x2 = rod1.x2;
    const int y1 = rod1.y1;
    const int x1v2 = rod2.x1;
    const int y1v2 = rod2.y1, y2v2 = rod2.y2;
    int split;
    OfxPointI shift1 = {0, 0};
    OfxPointI shift2 = {0, 0};
    OfxRectI rod = rod1; // the RoD of getRegionOfDefinition(), in pixels
    if (vertical) {
        // view 1 starts one row above the top of view 2, as in the tests/nuke reference (the row
        // between them is black)
        split = y1 + (y2v2 - y1v2) + 1;
        shift1.y = y2v2 - y1v2 + 1;
        shift2.y = y1 - y1v2;
        rod.y2 = rod1.y2 + (rod1.y2 - rod1.y1);
    } else {
        split = x2;
        shift2.x = x2 - x1v2;
        rod.x2 = rod1.x2 + (rod1.x2 - rod1.x1);
    }

    // set the images
    processor.setDstImg( dst.get() );
    processor.setSrcImg1( src1.get() );
    processor.setSrcImg2( src2.get() );

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    // set the parameters
    processor.setLayout(vertical, split, shift1, shift2, rod);

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // SideBySidePlugin::setupAndProcess

// override the rod call
bool
SideBySidePlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                        OfxRectD &rod)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return false;
    }
    bool vertical = vertical_->getValueAtTime(args.time);
    int view1, view2;
    getViews(args.time, &view1, &view2);
    // our RoD is defined with respect to the 'Source' clip's, we are not interested in the mask;
    // the layout is the one of setupAndProcess()
    const OfxRectD rod1 = _srcClip->getRegionOfDefinition(args.time, view1);
    const OfxRectD rod2 = _srcClip->getRegionOfDefinition(args.time, view2);
    if ( Coords::rectIsEmpty(rod2) ) {
        return false;
    }
    // twice the RoD of view 1 along the stacking axis, as the tests/nuke reference: view 2 is cut
    // to that box (where a view has no pixels, the output is black)
    rod = rod1;
    if (vertical) {
        // view 2 from rod1.y1, then view 1
        rod.y2 = rod1.y2 + (rod1.y2 - rod1.y1);
    } else {
        // view 1, then view 2 from rod1.x2
        rod.x2 = rod1.x2 + (rod1.x2 - rod1.x1);
    }

    // say we set it
    return true;
}

// override the roi call
void
SideBySidePlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                       RegionOfInterestSetter &rois)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return;
    }
    bool vertical = vertical_->getValueAtTime(args.time);
    int view1, view2;
    getViews(args.time, &view1, &view2);

    // our RoD is defined with respect to the 'Source' clip's, we are not interested in the mask;
    // the RoI is for every view of the clip: it covers the RoDs of both views (rectBoundingBox
    // ignores an empty RoD)
    OfxRectD roi;
    Coords::rectBoundingBox(_srcClip->getRegionOfDefinition(args.time, view1),
                            _srcClip->getRegionOfDefinition(args.time, view2), &roi);
    if ( Coords::rectIsEmpty(roi) ) {
        return;
    }

    // since getRegionsOfInterest is not view-specific, return a full horizontal or vertical band
    if (vertical) {
        roi.x1 = args.regionOfInterest.x1;
        roi.x2 = args.regionOfInterest.x2;
    } else {
        roi.y1 = args.regionOfInterest.y1;
        roi.y2 = args.regionOfInterest.y2;
    }
    rois.setRegionOfInterest(*_srcClip, roi);


    // set it on the mask only if we are in an interesting context
    //if (getContext() != eContextFilter)
    //  rois.setRegionOfInterest(*_maskClip, roi);
}

void
SideBySidePlugin::getFrameViewsNeeded(const FrameViewsNeededArguments& args,
                                      FrameViewsNeededSetter& frameViews)
{
    int view1, view2;
    getViews(args.time, &view1, &view2);
    OfxRangeD range;
    range.min = range.max = args.time;
    frameViews.addFrameViewsNeeded(*_srcClip, range, view1);
    frameViews.addFrameViewsNeeded(*_srcClip, range, view2);
}

// the views at time: View 1 and View 2, clamped to the host's views
void
SideBySidePlugin::getViews(double time,
                           int* view1,
                           int* view2) const
{
    view1_->getValueAtTime(time, *view1);
    view2_->getValueAtTime(time, *view2);
    *view1 = clampView(*this, *view1);
    *view2 = clampView(*this, *view2);
}

void
SideBySidePlugin::changedParam(const InstanceChangedArgs &args,
                               const std::string &paramName)
{
    if ( (paramName == kParamSwap) && (args.reason == eChangeUserEdit) ) {
        // View 1 and View 2 don't animate
        const int view1 = view1_->getValue();
        const int view2 = view2_->getValue();
        beginEditBlock(kParamSwap);
        view1_->setValue(view2);
        view2_->setValue(view1);
        endEditBlock();
    }
}

// the internal render function
template <int nComponents>
void
SideBySidePlugin::renderInternal(const RenderArguments &args,
                                 BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        ImageSideBySide<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        ImageSideBySide<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        ImageSideBySide<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
SideBySidePlugin::render(const RenderArguments &args)
{
    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    // do the rendering
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        renderInternal<1>(args, dstBitDepth);
    }
}

mDeclarePluginFactory(SideBySidePluginFactory, {ofxsThreadSuiteCheck();}, {});
#if 0
void
SideBySidePluginFactory::load()
{
    // we can't be used on hosts that don't support the stereoscopic suite
    // returning an error here causes a blank menu entry in Nuke
    //if (!fetchSuite(kOfxVegasStereoscopicImageEffectSuite, 1, true)) {
    //    throwHostMissingSuiteException(kOfxVegasStereoscopicImageEffectSuite);
    //}
}
#endif

void
SideBySidePluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    // add the supported contexts, only filter at the moment
    desc.addSupportedContext(eContextFilter);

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

    //We're using the view calls (i.e: getFrameViewsNeeded)
    desc.setIsViewAware(true);

    //We render the same thing whatever the requested view
    desc.setIsViewInvariant(eViewInvarianceAllViewsInvariant);


    // returning an error here crashes Nuke
    //if (!fetchSuite(kOfxVegasStereoscopicImageEffectSuite, 1, true)) {
    //  throwHostMissingSuiteException(kOfxVegasStereoscopicImageEffectSuite);
    //}
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
SideBySidePluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                           ContextEnum /*context*/)
{

    // Source clip only in the filter context
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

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

    // vertical
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamVertical);
        param->setDefault(false);
        param->setHint(kParamVerticalHint);
        param->setLabel(kParamVerticalLabel);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    // the views: the host's view menus, else view indices (hidden on hosts that have a single view)
    // (kFnOfxParamTypeViewChooser in nuke/fnOfxExtensions.h: "1D int param", the view chosen)
    const bool hasViews = hostHasViews();
    // view1
    {
        IntParamDescriptor *param = NULL;
#ifdef OFX_EXTENSIONS_NUKE
        param = desc.defineViewChooserParam(kParamView1); // NULL if the host has no view chooser params
#endif
        if (!param) {
            param = desc.defineIntParam(kParamView1);
            param->setRange(0, INT_MAX);
            param->setDisplayRange(0, 1);
        }
        param->setLabel(kParamView1Label);
        param->setHint(kParamView1Hint);
        param->setDefault(0);
        param->setAnimates(false);
        param->setIsSecretAndDisabled(!hasViews);
        if (page) {
            page->addChild(*param);
        }
    }

    // view2
    {
        IntParamDescriptor *param = NULL;
#ifdef OFX_EXTENSIONS_NUKE
        param = desc.defineViewChooserParam(kParamView2); // NULL if the host has no view chooser params
#endif
        if (!param) {
            param = desc.defineIntParam(kParamView2);
            param->setRange(0, INT_MAX);
            param->setDisplayRange(0, 1);
        }
        param->setLabel(kParamView2Label);
        param->setHint(kParamView2Hint);
        param->setDefault(1);
        param->setAnimates(false);
        param->setIsSecretAndDisabled(!hasViews);
        if (page) {
            page->addChild(*param);
        }
    }

    // swap
    {
        PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamSwap);
        param->setLabel(kParamSwapLabel);
        param->setHint(kParamSwapHint);
        param->setIsSecretAndDisabled(!hasViews);
        if (page) {
            page->addChild(*param);
        }
    }
} // SideBySidePluginFactory::describeInContext

ImageEffect*
SideBySidePluginFactory::createInstance(OfxImageEffectHandle handle,
                                        ContextEnum /*context*/)
{
    return new SideBySidePlugin(handle);
}

static SideBySidePluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
