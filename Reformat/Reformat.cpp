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
 * OFX Transform & DirBlur plugins.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <iostream>
#include <limits>
#include <algorithm>
#include <optional>

#include "ofxsTransform3x3.h"
#include "ofxsTransformInteract.h"
#include "ofxsFormatResolution.h"
#include "ofxsCoords.h"
#include "ofxsThreadSuite.h"
#include "ofxsGPU.h"
#include "ofxsParamHelpers.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "ReformatOFX"
#define kPluginGrouping "Transform"
#define kPluginDescription "Convert the image to another format or size.\n" \
    "An image transform is computed that goes from the input region of definition (RoD) to the selected format. The Resize Type parameter adjust the way the transform is computed.\n" \
    "This plugin concatenates transforms."

#define kPluginDescriptionNatron "Convert the image to another format or size.\n" \
    "An image transform is computed that goes from the input format, regardless of the region of definition (RoD), to the selected format. The Resize Type parameter adjust the way the transform is computed.\n" \
    "The output format is set by this effect.\n" \
    "In order to set the output format without transforming the image content, use the NoOp effect.\n" \
    "This plugin concatenates transforms."

#define kPluginIdentifier "net.sf.openfx.Reformat"
// History:
// version 1.0: initial version
// version 1.1: fix https://github.com/MrKepzie/Natron/issues/1397
// version 1.1: add useRoD parameter for Natron
// version 2.0: add eReformatTypeToProjectFormat
// versions 1.2 and 2.1: a transform matrix whose inverse overflows (huge entries, e.g. a concatenated source transform) is reported as not invertible (SupportExt #229)
// SupportExt#179, in the current minor versions: with the Box
//              filter, the thin band just outside the source image is black (Black Outside) or the
//              edge colour, not about 4x the edge value (garbage).
// SupportExt#273 (fixed by SupportExt#286), also in the current minor versions: with Black Outside
//              off, a partial render (a tile) outside the image repeats the image edge, as the full
//              frame does, instead of being black.
// SupportExt#285 (fixed by SupportExt#291), in every version: with Black Outside off, the edge strip that
//              a tile outside the image reads is 2 pixels wide in x too (the output is unchanged).
// versions 2.1 and 1.2: a Type or Resize Type value that is not an option (a corrupt project) fails the render with
//              an error, and the other actions use the defaults of the version (a Format value: PC_Video) (#506)
// versions 2.1 and 1.2: with the Scale type, a Scale <= 0 fails the render with an error, as in the reference host
//              (version 2.0 rendered an empty image: a bug fix)
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 1 // the minor version of the obsolete version 2
#define kPluginVersionMinorV1 2 // the minor version of the obsolete version 1
constexpr unsigned int kPluginVersionMajorClamp = 3; // the first major of Reformat with the new Clamp and Deringing
// 3.0: Downscale Filtering defaults to Exact (described below); everything else listed for 2.1 is in 3.0 too.
//      Version 2 (2.1, obsolete) keeps the defaults of Natron 2.5.0, so that its projects render as before (the
//      parameter did not exist then, and a host restores only the non-default values of a saved project):
//      Downscale Filtering defaults to Supersampling.
// 3.0: the Keep Origin checkbox (after Turn, off by default, so renders are unchanged; #617): the output format
//      starts at the input format's lower-left corner, rounded to the output's pixels, instead of (0, 0), so that
//      an input format that does not start at (0, 0) (an EXR display window with an offset) keeps its position,
//      e.g. when the host inserts a Reformat to change the pixel aspect ratio. With Resize None and no Center, the
//      image stays where it is (turned, it starts at that corner). Versions 2 and 1 have none.
// 3.1 (version 3 is not released yet, so this needs no new major; versions 2 and 1 are unchanged): Clamp sets the
//      negative output values to 0 and keeps the values above 0, the overshoot of the sharp filters above 1
//      included, as Transform 2, CornerPin 2 and Card3D 2 do (the reference host's Reformat gives higher values near
//      the edges, as if the negative results of its first filtering pass were also set to 0: SupportExt#402, a
//      tests/nuke known difference), and the Deringing checkbox (after Clamp, off by default) limits that ringing
//      to the range of the nearby source values, one filtering pass at a time (ofxsFilterClampFromMajor, #571).
//      Versions 2 and 1 keep the Clamp of Natron 2.5.0, to the range of the nearby source values, and have no
//      Deringing.
// 2.1 and 1.2: the Lanczos4, Lanczos6 and Sinc4 filters (appended options) and
//      the Downscale Filtering choice (after the filter parameters): Exact and Supersampling
//      (issue #270, issue #493, SupportExt#280, SupportExt#312, SupportExt#332). Its transform is always
//      axis-aligned, so Exact is exact.
//      Exact is the default in version 3 (a fix for aliasing: scaling down filters the image), so its
//      output changes where it scales down. It is Supersampling by default in versions 2 and 1 (obsolete),
//      whose output is unchanged.
// 2.1 and 1.2: with Black Outside, where the image is scaled down, Downscale Filtering Supersampling and
//      Exact fade its edges (the output pixels just outside the source keep their footprint; the outer half of
//      each edge was lost) and the region of definition grows by the filter's reach (SupportExt#387).
// 3.0, 2.1 and 1.2: with the Box filter, when the host concatenates an upstream perspective (Preserve BBox
//      lets it), each output pixel integrates the source over the box of its four corners projected into the
//      source, not over its footprint linearized at its centre, so a tiled render equals the whole render
//      (SupportExt#397). Renders that are not concatenated with a perspective are unchanged.

#define kParamUseRoD "useRoD"
#define kParamUseRoDLabel "Use Source RoD"
#define kParamUseRoDHint "Use the region of definition of the source as the source format."

#define kParamType "reformatType"
#define kParamTypeLabel "Type"
#define kParamTypeHint "Selects how the output format is computed."
#define kParamTypeOptionToFormat "To Format", "Resize to predefined format.", "format"
#define kParamTypeOptionToBox "To Box", "Resize to fit into a box of a given width and height.", "box"
#define kParamTypeOptionScale "Scale", "Apply scale (rounding to integer pixel sizes).", "scale"
#define kParamTypeOptionToProjectFormat "To Project Format", "Resize to project format.", "project"

enum ReformatTypeEnum
{
    eReformatTypeToFormat = 0,
    eReformatTypeToBox,
    eReformatTypeScale,
    eReformatTypeToProjectFormat
};

#define kParamFormat kNatronParamFormatChoice
#define kParamFormatLabel "Format"
#define kParamFormatHint "The output format"
#define kParamFormatDefault eParamFormatPCVideo


#define kParamFormatBoxSize kNatronParamFormatSize
#define kParamFormatBoxSizeLabel "Size"
#define kParamFormatBoxSizeHint "The output dimensions of the image in pixels."

#define kParamFormatBoxPAR kNatronParamFormatPar
#define kParamFormatBoxPARLabel "Pixel Aspect Ratio"
#define kParamFormatBoxPARHint "Output pixel aspect ratio."

#define kParamBoxSize "boxSize"
#define kParamBoxSizeLabel "Size"
#define kParamBoxSizeHint "The output dimensions of the image in pixels."

#define kParamBoxFixed "boxFixed"
#define kParamBoxFixedLabel "Force This Shape"
#define kParamBoxFixedHint "If checked, the output image is cropped to this size. Else, image is resized according to the resize type but the whole image is kept."

#define kParamBoxPAR "boxPar"
#define kParamBoxPARLabel "Pixel Aspect Ratio"
#define kParamBoxPARHint "Output pixel aspect ratio."

#define kParamScale "reformatScale"
#define kParamScaleLabel "Scale"
#define kParamScaleHint "Scale factor applied to the image. The output size is the input size times this factor, rounded to whole pixels, and the image is resized to it as Resize Type says, so the actual scale may differ a little from this value."

#define kParamScaleUniform "reformatScaleUniform"
#define kParamScaleUniformLabel "Uniform"
#define kParamScaleUniformHint "Use the X scale for both directions"

#define kParamResize "resize"
#define kParamResizeLabel "Resize Type"
#define kParamResizeHint "How the image is scaled to the output size that Type gives (the format, the box, or the scaled size): " \
    "see each option."
#define kParamResizeOptionNone "None", "Do not resize the original.", "none"
#define kParamResizeOptionWidth "Width", "Keep the aspect ratio, and make the width of the original that of the output.", "width"
#define kParamResizeOptionHeight "Height", "Keep the aspect ratio, and make the height of the original that of the output.", "height"
#define kParamResizeOptionFit "Fit", "Keep the aspect ratio, and make the original as large as possible while it stays entirely inside the output: its width or its height (whichever the two aspect ratios require) matches the output's, and the other side is shorter.", "fit"
#define kParamResizeOptionFill "Fill", "Keep the aspect ratio, and make the original as small as possible while it covers the whole output: its width or its height (whichever the two aspect ratios require) matches the output's, and the other side overflows.", "fill"
#define kParamResizeOptionDistort "Distort", "Stretch the original to the output width and height, with different scales along x and y if needed: the aspect ratio is not kept.", "distort"

enum ResizeEnum
{
    eResizeNone = 0,
    eResizeWidth,
    eResizeHeight,
    eResizeFit,
    eResizeFill,
    eResizeDistort,
};


#define kParamReformatCenter "reformatCentered"
#define kParamReformatCenterLabel "Center"
#define kParamReformatCenterHint "Align the center of the image with that of the output. Otherwise, the lower left corner is left untouched."

#define kParamFlip "flip"
#define kParamFlipLabel "Flip"
#define kParamFlipHint "Mirror the image vertically."

#define kParamFlop "flop"
#define kParamFlopLabel "Flop"
#define kParamFlopHint "Mirror the image horizontally."

#define kParamTurn "turn"
#define kParamTurnLabel "Turn"
#define kParamTurnHint "Rotate the image by 90 degrees counter-clockwise."

#define kParamKeepOrigin "keepOrigin"
#define kParamKeepOriginLabel "Keep Origin"
#define kParamKeepOriginHint "Place the output format at the lower-left corner of the input format (rounded to the nearest output pixel), " \
    "instead of at (0,0), so that an input whose format does not start at (0,0), such as an image with a display window offset, keeps its position. " \
    "The image is resized, centered, flipped and turned as without it, in the output format at that position."
constexpr unsigned int kPluginVersionMajorKeepOrigin = 3; // the first major with Keep Origin

#define kParamPreserveBoundingBox "preserveBB"
#define kParamPreserveBoundingBoxLabel "Preserve BBox" // and Concat"
#define kParamPreserveBoundingBoxHint \
    "If checked, preserve the whole image bounding box and concatenate transforms downstream.\n" \
    "Normally, all pixels outside of the outside format are clipped off. If this is checked, the whole image RoD is kept.\n" \
    "By default, transforms are only concatenated upstream, i.e. the image is rendered by this effect by concatenating upstream transforms (e.g. CornerPin, Transform...), and the original image is resampled only once. If checked, and there are concatenating transform effects downstream, the image is rendered by the last consecutive concatenating effect."


static bool gHostCanTransform;
static bool gHostIsNatron = false;
static bool gHostSupportsFormat = false;

////////////////////////////////////////////////////////////////////////////////
// The GPU APIs of a version of Reformat: those of SupportExt's Transform3x3 GPU render for the current
// major, none for the older ones. Its describe declares them (ofxsGPUDescribe()) and its instances get them
// (Transform3x3Plugin's constructor)
GPUApiSet
reformatGPUApis(unsigned int majorVersion)
{
    return (majorVersion >= kPluginVersionMajor) ? Transform3x3GPUApis() : GPUApiSet();
}

/** @brief The plugin that does our work */
class ReformatPlugin
    : public Transform3x3Plugin
{
public:
    /** @brief ctor */
    ReformatPlugin(OfxImageEffectHandle handle,
                   unsigned int majorVersion)
        : Transform3x3Plugin(handle, false, eTransform3x3ParamsTypeNone, reformatGPUApis(majorVersion))
        , _type(NULL)
        , _format(NULL)
        , _formatBoxSize(NULL)
        , _formatBoxPAR(NULL)
        , _boxSize(NULL)
        , _boxFixed(NULL)
        , _boxPAR(NULL)
        , _scale(NULL)
        , _scaleUniform(NULL)
        , _preserveBB(NULL)
        , _resize(NULL)
        , _center(NULL)
        , _flip(NULL)
        , _flop(NULL)
        , _turn(NULL)
        , _keepOrigin(NULL)
        , _majorVersion(majorVersion)
    {
        _filter = fetchChoiceParam(kParamFilterType);
        _clamp = fetchBooleanParam(kParamFilterClamp);
        _blackOutside = fetchBooleanParam(kParamFilterBlackOutside);

        // NON-GENERIC
        _useRoD = fetchBooleanParam(kParamUseRoD);
        _type = fetchChoiceParam(kParamType);
        _format = fetchChoiceParam(kParamFormat);
        _formatBoxSize = fetchInt2DParam(kParamFormatBoxSize);
        _formatBoxPAR = fetchDoubleParam(kParamFormatBoxPAR);
        _boxSize = fetchInt2DParam(kParamBoxSize);
        _boxFixed = fetchBooleanParam(kParamBoxFixed);
        _boxPAR = fetchDoubleParam(kParamBoxPAR);
        _scale = fetchDouble2DParam(kParamScale);
        _scaleUniform = fetchBooleanParam(kParamScaleUniform);
        _preserveBB = fetchBooleanParam(kParamPreserveBoundingBox);
        _resize = fetchChoiceParam(kParamResize);
        _center = fetchBooleanParam(kParamReformatCenter);
        _flip = fetchBooleanParam(kParamFlip);
        _flop = fetchBooleanParam(kParamFlop);
        _turn = fetchBooleanParam(kParamTurn);
        if (majorVersion >= kPluginVersionMajorKeepOrigin) {
            _keepOrigin = fetchBooleanParam(kParamKeepOrigin);
            assert(_keepOrigin);
        }
        assert(_useRoD && _type && _format && _boxSize && _boxFixed && _boxPAR && _scale && _scaleUniform && _preserveBB && _resize && _center && _flip && _flop && _turn);

        // finally
        syncPrivateData();
    }


private:
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;
    std::optional<ReformatTypeEnum> getType() const;
    ReformatTypeEnum getDefaultType() const;
    std::optional<ResizeEnum> getResize(double time) const;
    bool scaleIsPositive(double time) const;
    virtual bool isIdentity(double time) OVERRIDE FINAL;
    virtual bool getInverseTransformCanonical(double time, int view, double amount, bool invert, Matrix3x3* invtransform) const OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        // On Natron, hide the uniform parameter if it is false and not animated,
        // since uniform scaling is easy through Natron's GUI.
        // The parameter is kept for backward compatibility.
        // Fixes https://github.com/MrKepzie/Natron/issues/1204
        if ( getImageEffectHostDescription()->isNatron &&
            !_scaleUniform->getValue() &&
            ( _scaleUniform->getNumKeys() == 0) ) {
            _scaleUniform->setIsSecretAndDisabled(true);
        }
        refreshVisibility();
        refreshDynamicProps();
    }


    void refreshVisibility();

    void refreshDynamicProps();

    bool getBoxValues(double time, int *w, int *h, double *par, bool *boxFixed) const;

    void getInputFormat(const double time,
                        double* par,
                        OfxRectD* rect) const;

    void getOutputFormat(const double time,
                         double* par,
                         OfxRectD* rect, // the rect to which the input format is mapped
                         OfxRectI* format) const; // the full format (only useful if host supports format, really)

    // NON-GENERIC
    BooleanParam* _useRoD;
    ChoiceParam *_type;
    ChoiceParam *_format;
    Int2DParam *_formatBoxSize;
    DoubleParam* _formatBoxPAR;
    Int2DParam *_boxSize;
    BooleanParam* _boxFixed;
    DoubleParam* _boxPAR;
    Double2DParam *_scale;
    BooleanParam* _scaleUniform;
    BooleanParam* _preserveBB;
    ChoiceParam *_resize;
    BooleanParam* _center;
    BooleanParam* _flip;
    BooleanParam* _flop;
    BooleanParam* _turn;
    BooleanParam* _keepOrigin; // NULL before version 3
    const unsigned int _majorVersion;
};

// override the rod call
bool
ReformatPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                      OfxRectD &rod)
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }

    if ( !scaleIsPositive(args.time) ) {
        // set the error and fail, but don't clear it on success: that is the render's job (ofxsRenderFailsUnless)
        setPersistentMessage(Message::eMessageError, "", "Scale must be positive");
        throwSuiteStatusException(kOfxStatFailed);
    }
    bool ret = Transform3x3Plugin::getRegionOfDefinition(args, rod);
    if ( !ret ||
         _preserveBB->getValue() ) {
        return ret;
    }

    const double time = args.time;
    // intersect with format RoD
    OfxRectD rect;
    OfxRectI format;
    double par;
    getOutputFormat(time, &par, &rect, &format);
    const OfxRectD formatrod = Coords::formatToCanonical(format, par); // format is with respect to unit renderscale

    Coords::rectIntersection(rod, formatrod, &rod);

    return true;
} // ReformatPlugin::getRegionOfDefinition

// overridden is identity
bool
ReformatPlugin::isIdentity(const double time)
{
    if ( _center->getValueAtTime(time) || _flip->getValueAtTime(time) ||
         _flop->getValueAtTime(time)   || _turn->getValueAtTime(time) ) {
        return false;
    }

    if (_resize->getValueAtTime(time) == eResizeNone) { // not cast: a value that is not an option is not None
        return true;
    }

    return false;
}

// Type, with the options of this version (version 1 has no To Project Format), and Resize Type: no value for a
// value that is not an option (a corrupt project, a buggy host), since casting it would be undefined; the other
// actions then use the defaults (it gave an uninitialised box size or an empty RoD), and the render fails (#506)
std::optional<ReformatTypeEnum>
ReformatPlugin::getType() const
{
    return ofxsChoiceToEnum(_type->getValue(), (_majorVersion <= 1) ? eReformatTypeScale : eReformatTypeToProjectFormat);
}

// the default Type of this version
ReformatTypeEnum
ReformatPlugin::getDefaultType() const
{
    return (_majorVersion <= 1) ? eReformatTypeToFormat : eReformatTypeToProjectFormat;
}

std::optional<ResizeEnum>
ReformatPlugin::getResize(double time) const
{
    return ofxsChoiceToEnum(_resize->getValueAtTime(time), eResizeDistort);
}

// a Type or Resize Type value that is not an option fails the render, rather than render another option (#506)
void
ReformatPlugin::render(const RenderArguments &args)
{
    ofxsRenderFailsUnless(*this, getType().has_value(), "Unknown type");
    ofxsRenderFailsUnless(*this, getResize(args.time).has_value(), "Unknown resize type");
    ofxsRenderFailsUnless(*this, scaleIsPositive(args.time), "Scale must be positive");
    Transform3x3Plugin::render(args);
}

// With the Scale type, a scale <= 0 (or NaN) gives no image: an error, as in the reference host. The RoD action
// fails too, since a host does not call render for the empty RoD of such a scale.
bool
ReformatPlugin::scaleIsPositive(const double time) const
{
    if (getType() != eReformatTypeScale) {
        return true;
    }
    OfxPointD scale = _scale->getValueAtTime(time);
    if ( _scaleUniform->getValueAtTime(time) ) {
        scale.y = scale.x;
    }

    return (scale.x > 0.) && (scale.y > 0.);
}

// recturn the input format in pixel units (we use a RectD in case the input format is the RoD)
void
ReformatPlugin::getInputFormat(const double time,
                               double* par,
                               OfxRectD* rect) const
{
    *par = _srcClip->getPixelAspectRatio();
#ifdef OFX_EXTENSIONS_NATRON
    if (gHostSupportsFormat && !_useRoD->getValueAtTime(time)) {
        OfxRectI format;
        _srcClip->getFormat(format);
        if ( !Coords::rectIsEmpty(format) ) {
            // host returned a non-empty format
            rect->x1 = format.x1;
            rect->y1 = format.y1;
            rect->x2 = format.x2;
            rect->y2 = format.y2;
            return;
        }
    }
    // host does not support format
#endif
    OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
    const OfxPointD rsOne = {1., 1.}; // format is with respect to unit renderscale
    Coords::toPixelSub(srcRod, rsOne, *par, rect);
}

void
ReformatPlugin::getOutputFormat(const double time,
                                double* par,
                                OfxRectD* rect,
                                OfxRectI* format) const
{
    int type_i;

    _type->getValue(type_i);
    OfxPointI boxSize;
    double boxPAR;
    bool boxFixed;
    getBoxValues(time, &boxSize.x, &boxSize.y, &boxPAR, &boxFixed);

    ResizeEnum resize = getResize(time).value_or(eResizeWidth); // also for a value that is not an option: the render fails
    bool center = _center->getValueAtTime(time);
    //bool flip = _flip->getValueAtTime(time);
    //bool flop = _flop->getValueAtTime(time);
    bool turn = _turn->getValueAtTime(time);
    const bool keepOrigin = _keepOrigin && _keepOrigin->getValueAtTime(time);
    // same as getRegionOfDefinition, but without rounding, and without conversion to pixels

    if ( (boxSize.x == 0) && (boxSize.y == 0) ) {
        //probably scale is 0
        rect->x1 = rect->y1 = rect->x2 = rect->y2 = 0;
        *par = 1.;
        if (format) {
            format->x1 = format->y1 = format->x2 = format->y2 = 0;
        }

        return;
    }
    OfxRectD boxRod = { 0., 0., (double)boxSize.x * boxPAR, (double)boxSize.y};

    OfxRectD srcRod;
    {
        double par;
        OfxRectD format;
        const OfxPointD rsOne = {1., 1.}; // format is with respect to unit renderscale
        getInputFormat(time, &par, &format);
        Coords::toCanonical(format, rsOne, par, &srcRod);
    }
    if ( Coords::rectIsEmpty(srcRod) ) {
        // degenerate case
        rect->x1 = rect->y1 = rect->x2 = rect->y2 = 0;
        *par = 1.;
        if (format) {
            format->x1 = format->y1 = format->x2 = format->y2 = 0;
        }

        return;
    }
    // Keep Origin: the output format starts at the input format's lower-left corner, in output pixels (rounded:
    // a format has whole pixels), instead of (0, 0); the box below is computed at (0, 0), then translated (#617)
    // (an infinite, NaN or huge corner, which an int can't hold, keeps (0, 0))
    OfxPointI originPixel = {0, 0};
    if ( keepOrigin && (std::fabs(srcRod.x1 / boxPAR) < 1e9) && (std::fabs(srcRod.y1) < 1e9) ) {
        originPixel.x = static_cast<int>( std::floor(srcRod.x1 / boxPAR + 0.5) );
        originPixel.y = static_cast<int>( std::floor(srcRod.y1 + 0.5) );
    }
    const OfxPointD origin = {originPixel.x * boxPAR, static_cast<double>(originPixel.y)};
    if (format && boxFixed) { // the non-boxFixed case is treated at the end of the function
        format->x1 = originPixel.x;
        format->y1 = originPixel.y;
        format->x2 = originPixel.x + boxSize.x;
        format->y2 = originPixel.y + boxSize.y;
    }
    // if turn, inverse both dimensions
    if (turn) {
        std::swap(srcRod.x1, srcRod.y1);
        std::swap(srcRod.x2, srcRod.y2);
    }

    double srcw = srcRod.x2 - srcRod.x1;
    double srch = srcRod.y2 - srcRod.y1;
    // if fit or fill, determine if it should be fit to width or height
    if (resize == eResizeFit) {
        if (boxRod.x2 * srch > boxRod.y2 * srcw) {
            resize = eResizeHeight;
        } else {
            resize = eResizeWidth;
        }
    } else if (resize == eResizeFill) {
        if (boxRod.x2 * srch > boxRod.y2 * srcw) {
            resize = eResizeWidth;
        } else {
            resize = eResizeHeight;
        }
    }

    OfxRectD dstRod;
    dstRod.x1 = dstRod.y1 = dstRod.x2 = dstRod.y2 = 0.;
    if (resize == eResizeNone) {
        if (center) {
            // translate the source
            double xoff = ( (boxRod.x1 + boxRod.x2) - (srcRod.x1 + srcRod.x2) ) / 2;
            double yoff = ( (boxRod.y1 + boxRod.y2) - (srcRod.y1 + srcRod.y2) ) / 2;
            dstRod.x1 = srcRod.x1 + xoff;
            dstRod.x2 = srcRod.x2 + xoff;
            dstRod.y1 = srcRod.y1 + yoff;
            dstRod.y2 = srcRod.y2 + yoff;
        } else if (keepOrigin && turn) {
            // Keep Origin: the turned image (srcRod has its x and y swapped) starts at the origin, as the unturned
            // one does (it would be at the transposed corner, out of the format)
            dstRod.x1 = origin.x;
            dstRod.y1 = origin.y;
            dstRod.x2 = origin.x + srcw;
            dstRod.y2 = origin.y + srch;
        } else {
            // identity, with RoD = dstRod for flip/flop/turn (and with Keep Origin: only the format moves)
            dstRod = srcRod;
        }
    } else if (resize == eResizeDistort) {
        // easy case
        dstRod.x2 = boxRod.x2;
        dstRod.y2 = boxRod.y2;
    } else if (resize == eResizeWidth) {
        double scale = boxRod.x2 / srcw;
        dstRod.x2 = boxRod.x2;
        double dsth = srch * scale;
        double offset = (center && boxFixed) ? (boxRod.y2 - dsth) / 2 : 0;
        dstRod.y1 = offset;
        dstRod.y2 = offset + dsth;
    } else if (resize == eResizeHeight) {
        double scale = boxRod.y2 / srch;
        double dstw = srcw * scale;
        double offset = (center && boxFixed) ? (boxRod.x2 - dstw) / 2 : 0;
        dstRod.x1 = offset;
        dstRod.x2 = offset + dstw;
        dstRod.y2 = boxRod.y2;
    }
    assert( !Coords::rectIsEmpty(dstRod) );
    if ( (resize != eResizeNone) || center ) {
        // dstRod is in the box at (0, 0): move it with the box (Keep Origin)
        dstRod.x1 += origin.x;
        dstRod.x2 += origin.x;
        dstRod.y1 += origin.y;
        dstRod.y2 += origin.y;
    }
    *par = boxPAR;
    const OfxPointD rsOne = {1., 1.}; // format is with respect to unit renderscale
    Coords::toPixelSub(dstRod, rsOne, *par, rect);
    if (format && !boxFixed) {
        Coords::toPixelNearest(dstRod, rsOne, *par, format);
    }
} // ReformatPlugin::getOutputFormat

bool
ReformatPlugin::getInverseTransformCanonical(const double time,
                                             const int /*view*/,
                                             const double /*amount*/,
                                             const bool invert,
                                             Matrix3x3* invtransform) const
{
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return false;
    }
    if ( !getType() || !getResize(time) ) {
        return false; // a Type or Resize Type that is not an option: the host renders Reformat, and the render fails
    }

    OfxRectD srcRod, dstRod;
    {
        double par;
        OfxRectD format;
        const OfxPointD rsOne = {1., 1.}; // format is with respect to unit renderscale
        getInputFormat(time, &par, &format);
        Coords::toCanonical(format, rsOne, par, &srcRod);
        getOutputFormat(time, &par, &format, NULL);
        Coords::toCanonical(format, rsOne, par, &dstRod);
    }
    bool flip = _flip->getValueAtTime(time);
    bool flop = _flop->getValueAtTime(time);
    bool turn = _turn->getValueAtTime(time);

    // flip/flop.
    // be careful, srcRod may be empty after this, because bounds are swapped,
    // but this is used for transform computation
    if (flip) {
        std::swap(srcRod.y1, srcRod.y2);
    }
    if (flop) {
        std::swap(srcRod.x1, srcRod.x2);
    }
    if (!invert) {
        if ( (dstRod.x1 == dstRod.x2) ||
             ( dstRod.y1 == dstRod.y2) ) {
            return false;
        }
        // now, compute the transform from dstRod to srcRod
        if (!turn) {
            // simple case: no rotation
            // x <- srcRod.x1 + (x - dstRod.x1) * (srcRod.x2 - srcRod.x1) / (dstRod.x2 - dstRod.x1)
            // y <- srcRod.y1 + (y - dstRod.y1) * (srcRod.y2 - srcRod.y1) / (dstRod.y2 - dstRod.y1)
            double ax = (srcRod.x2 - srcRod.x1) / (dstRod.x2 - dstRod.x1);
            double ay = (srcRod.y2 - srcRod.y1) / (dstRod.y2 - dstRod.y1);
            assert(ax == ax && ay == ay);
            (*invtransform)(0,0) = ax; (*invtransform)(0,1) =  0; (*invtransform)(0,2) = srcRod.x1 - dstRod.x1 * ax;
            (*invtransform)(1,0) =  0; (*invtransform)(1,1) = ay; (*invtransform)(1,2) = srcRod.y1 - dstRod.y1 * ay;
            (*invtransform)(2,0) =  0; (*invtransform)(2,1) =  0; (*invtransform)(2,2) = 1.;
        } else {
            // rotation 90 degrees counterclockwise
            // x <- srcRod.x1 + (y - dstRod.y1) * (srcRod.x2 - srcRod.x1) / (dstRod.y2 - dstRod.y1)
            // y <- srcRod.y1 + (dstRod.x2 - x) * (srcRod.y2 - srcRod.y1) / (dstRod.x2 - dstRod.x1)
            double ax = (srcRod.x2 - srcRod.x1) / (dstRod.y2 - dstRod.y1);
            double ay = (srcRod.y2 - srcRod.y1) / (dstRod.x2 - dstRod.x1);
            assert(ax == ax && ay == ay);
            (*invtransform)(0,0) =  0; (*invtransform)(0,1) = ax; (*invtransform)(0,2) = srcRod.x1 - dstRod.y1 * ax;
            (*invtransform)(1,0) = -ay; (*invtransform)(1,1) =  0; (*invtransform)(1,2) = srcRod.y1 + dstRod.x2 * ay;
            (*invtransform)(2,0) =  0; (*invtransform)(2,1) =  0; (*invtransform)(2,2) = 1.;
        }
    } else { // invert
        if ( (srcRod.x1 == srcRod.x2) ||
             ( srcRod.y1 == srcRod.y2) ) {
            return false;
        }
        // now, compute the transform from srcRod to dstRod
        if (!turn) {
            // simple case: no rotation
            // x <- dstRod.x1 + (x - srcRod.x1) * (dstRod.x2 - dstRod.x1) / (srcRod.x2 - srcRod.x1)
            // y <- dstRod.y1 + (y - srcRod.y1) * (dstRod.y2 - dstRod.y1) / (srcRod.y2 - srcRod.y1)
            double ax = (dstRod.x2 - dstRod.x1) / (srcRod.x2 - srcRod.x1);
            double ay = (dstRod.y2 - dstRod.y1) / (srcRod.y2 - srcRod.y1);
            assert(ax == ax && ay == ay);
            (*invtransform)(0,0) = ax; (*invtransform)(0,1) =  0; (*invtransform)(0,2) = dstRod.x1 - srcRod.x1 * ax;
            (*invtransform)(1,0) =  0; (*invtransform)(1,1) = ay; (*invtransform)(1,2) = dstRod.y1 - srcRod.y1 * ay;
            (*invtransform)(2,0) =  0; (*invtransform)(2,1) =  0; (*invtransform)(2,2) = 1.;
        } else {
            // rotation 90 degrees counterclockwise
            // x <- dstRod.x1 + (srcRod.y2 - y) * (dstRod.x2 - dstRod.x1) / (srcRod.y2 - srcRod.y1)
            // y <- dstRod.y1 + (x - srcRod.x1) * (dstRod.y2 - dstRod.y1) / (srcRod.x2 - srcRod.x1)
            double ax = (dstRod.x2 - dstRod.x1) / (srcRod.y2 - srcRod.y1);
            double ay = (dstRod.y2 - dstRod.y1) / (srcRod.x2 - srcRod.x1);
            assert(ax == ax && ay == ay);
            (*invtransform)(0,0) =  0; (*invtransform)(0,1) = -ax; (*invtransform)(0,2) = dstRod.x1 + srcRod.y2 * ax;
            (*invtransform)(1,0) = ay; (*invtransform)(1,1) =  0; (*invtransform)(1,2) = dstRod.y1 - srcRod.x1 * ay;
            (*invtransform)(2,0) =  0; (*invtransform)(2,1) =  0; (*invtransform)(2,2) = 1.;
        }
    }
    assert((*invtransform)(0,0) == (*invtransform)(0,0) && (*invtransform)(0,1) == (*invtransform)(0,1) && (*invtransform)(0,2) == (*invtransform)(0,2) &&
           (*invtransform)(1,0) == (*invtransform)(1,0) && (*invtransform)(1,1) == (*invtransform)(1,1) && (*invtransform)(1,2) == (*invtransform)(1,2) &&
           (*invtransform)(2,0) == (*invtransform)(2,0) && (*invtransform)(2,1) == (*invtransform)(2,1) && (*invtransform)(2,2) == (*invtransform)(2,2));

    return true;
} // ReformatPlugin::getInverseTransformCanonical

bool
ReformatPlugin::getBoxValues(const double time, int *w, int *h, double *par, bool *boxFixed) const
{
    ReformatTypeEnum type = getType().value_or( getDefaultType() ); // also for a value that is not an option: the render fails
    assert(w && h && par && boxFixed);

    switch (type) {
    case eReformatTypeToFormat: {
        if (gHostIsNatron) {
            //size & par have been set by natron with the Format choice extension
            _formatBoxSize->getValue(*w, *h);
            *par = _formatBoxPAR->getValue();
        } else {
            // a value that is not an option (a corrupt project, a buggy host) is the default format: casting it
            // would be undefined, and it left the size and PAR unset (#506)
            if ( !getFormatResolution(_format->getValue(), w, h, par) ) {
                getFormatResolution(kParamFormatDefault, w, h, par);
            }
            assert(*par != -1);
        }
        *boxFixed = true;
        break;
    }
    case eReformatTypeToBox: {
        _boxSize->getValue(*w, *h);
        *par = _boxPAR->getValue();
        *boxFixed = _boxFixed->getValue();
        // nothing to do, the user sets the box
        return false;
        break;
    }
    case eReformatTypeScale: {
        OfxPointD scale = _scale->getValue();
        if ( _scaleUniform->getValue() ) {
            scale.y = scale.x;
        }
        OfxRectD srcRod;
        if (_srcClip && _srcClip->isConnected()) {
            *par = _srcClip->getPixelAspectRatio();
            srcRod = _srcClip->getRegionOfDefinition(time);
        } else {
            OfxPointD siz = getProjectSize();
            OfxPointD off = getProjectOffset();
            srcRod.x1 = off.x;
            srcRod.x2 = off.x + siz.x;
            srcRod.y1 = off.y;
            srcRod.y2 = off.y + siz.y;
            *par = getProjectPixelAspectRatio();
        }
        // if turn, inverse both dimensions
        if (_turn->getValueAtTime(time)) {
            std::swap(srcRod.x1, srcRod.y1);
            std::swap(srcRod.x2, srcRod.y2);
        }
        // scale the RoD
        srcRod.x1 *= scale.x;
        srcRod.x2 *= scale.x;
        srcRod.y1 *= scale.y;
        srcRod.y2 *= scale.y;
        // round to the nearest pixel size
        OfxRectI srcRodPixel;
        OfxPointD rs = {1., 1.};
        Coords::toPixelNearest(srcRod, rs, *par, &srcRodPixel);
        *w = srcRodPixel.x2 - srcRodPixel.x1;
        *h = srcRodPixel.y2 - srcRodPixel.y1;
        *boxFixed = true;
        break;
    }
    case eReformatTypeToProjectFormat: {
        double projectPAR = getProjectPixelAspectRatio();
        OfxPointD projectSize = getProjectSize();
        *w = projectSize.x / projectPAR;
        *h = projectSize.y;
        *par = projectPAR;
        *boxFixed = true;
        break;
    }
    }
    return true; // box was set
} // ReformatPlugin::setBoxValues

void
ReformatPlugin::changedParam(const InstanceChangedArgs &args,
                             const std::string &paramName)
{
    // must clear persistent message, or render() is not called by Nuke
    clearPersistentMessage();

    if (paramName == kParamType) {
        refreshVisibility();
    }
    if ( (paramName == kParamType) || (paramName == kParamFormat) || (paramName == kParamScale) || (paramName == kParamScaleUniform) ) {
        int w, h;
        double par;
        bool boxFixed;
        if ( getBoxValues(args.time, &w, &h, &par, &boxFixed) ) {
            _boxSize->setValue(w, h);
            _boxPAR->setValue(par);
            _boxFixed->setValue(boxFixed);
        }
        return;
    }

    if (paramName == kParamPreserveBoundingBox) {
        refreshDynamicProps();

        return;
    }

    return Transform3x3Plugin::changedParam(args, paramName);
}

void
ReformatPlugin::refreshDynamicProps()
{
    setCanTransform( _preserveBB->getValue() );
}

void
ReformatPlugin::refreshVisibility()
{
    ReformatTypeEnum type = getType().value_or( getDefaultType() ); // also for a value that is not an option

    switch (type) {
    case eReformatTypeToFormat:
        _format->setIsSecretAndDisabled(false);
        _boxSize->setIsSecretAndDisabled(true);
        _boxPAR->setIsSecretAndDisabled(true);
        _boxFixed->setIsSecretAndDisabled(true);
        _scale->setIsSecretAndDisabled(true);
        _scaleUniform->setIsSecretAndDisabled(true);
        break;

    case eReformatTypeToBox:
        _format->setIsSecretAndDisabled(true);
        _boxSize->setIsSecretAndDisabled(false);
        _boxPAR->setIsSecretAndDisabled(false);
        _boxFixed->setIsSecretAndDisabled(false);
        _scale->setIsSecretAndDisabled(true);
        _scaleUniform->setIsSecretAndDisabled(true);
        break;

    case eReformatTypeScale:
        _format->setIsSecretAndDisabled(true);
        _boxSize->setIsSecretAndDisabled(true);
        _boxPAR->setIsSecretAndDisabled(true);
        _boxFixed->setIsSecretAndDisabled(true);
        _scale->setIsSecretAndDisabled(false);
        _scaleUniform->setIsSecretAndDisabled(false);
        break;

    case eReformatTypeToProjectFormat:
        _format->setIsSecretAndDisabled(true);
        _boxSize->setIsSecretAndDisabled(true);
        _boxPAR->setIsSecretAndDisabled(true);
        _boxFixed->setIsSecretAndDisabled(true);
        _scale->setIsSecretAndDisabled(true);
        _scaleUniform->setIsSecretAndDisabled(true);
        break;

    }
    _formatBoxSize->setIsSecretAndDisabled(true);
    _formatBoxPAR->setIsSecretAndDisabled(true);
}

void
ReformatPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    ReformatTypeEnum type = getType().value_or( getDefaultType() ); // also for a value that is not an option
    double par;
    OfxRectD rect;
    OfxRectI format;

    getOutputFormat(0., &par, &rect, &format);

    switch (type) {
    case eReformatTypeToFormat:
    case eReformatTypeToBox:
    case eReformatTypeToProjectFormat: {
        //specific output PAR, only on hosts with multiple clip PARs ("it will allow the plugin to
        // explicitly set the output clip's aspect ratio", ofxImageEffect.h); the RoD and the transform are
        // in canonical coordinates either way
        if (getImageEffectHostDescription()->supportsMultipleClipPARs) {
            clipPreferences.setPixelAspectRatio(*_dstClip, par);
        }
        break;
    }

    case eReformatTypeScale:
        // don't change the pixel aspect ratio
        break;
    }
#ifdef OFX_EXTENSIONS_NATRON
    clipPreferences.setOutputFormat(format);
#endif
}

mDeclarePluginFactoryVersioned(ReformatPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});

template<unsigned int majorVersion>
void
ReformatPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(getImageEffectHostDescription()->isNatron ? kPluginDescriptionNatron : kPluginDescription);
    Transform3x3Describe(desc, false);
    // the current major renders on the GPU, unless the parameters need the CPU
    ofxsGPUDescribe( desc, reformatGPUApis(majorVersion) );
    desc.setSupportsMultiResolution(true);
    desc.setSupportsMultipleClipPARs(true);
    gHostCanTransform = false;

#ifdef OFX_EXTENSIONS_NUKE
    if (getImageEffectHostDescription()->canTransform) {
        gHostCanTransform = true;
        // say the effect implements getTransform(), even though transform concatenation
        // may be disabled (see ReformatPlugin::refreshDynamicProps())
        desc.setCanTransform(true);
    }
#endif
#ifdef OFX_EXTENSIONS_NATRON
    if (getImageEffectHostDescription()->isNatron) {
        gHostIsNatron = true;
        gHostSupportsFormat = true;
    }
#endif
}

template<unsigned int majorVersion>
void
ReformatPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum context)
{
    // make some pages and to things in
    PageParamDescriptor *page = Transform3x3DescribeInContextBegin(desc, context, false);

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamUseRoD);
        param->setLabel(kParamUseRoDLabel);
        param->setHint(kParamUseRoDHint);
        // for now, only Natron supports OFX format extension
        param->setEnabled(gHostSupportsFormat);
        param->setDefault(!gHostSupportsFormat);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    // type
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamType);
        param->setLabel(kParamTypeLabel);
        param->setHint(kParamTypeHint);
        assert(param->getNOptions() == eReformatTypeToFormat);
        param->appendOption(kParamTypeOptionToFormat);
        assert(param->getNOptions() == eReformatTypeToBox);
        param->appendOption(kParamTypeOptionToBox);
        assert(param->getNOptions() == eReformatTypeScale);
        param->appendOption(kParamTypeOptionScale);
        if (majorVersion > 1) {
            assert(param->getNOptions() == eReformatTypeToProjectFormat);
            param->appendOption(kParamTypeOptionToProjectFormat);
        }
        // To Project Format is an option of version 2 only: version 1 (1.2) has the first three options
        param->setDefault((majorVersion <= 1) ?
                          int(eReformatTypeToFormat) :
                          int(eReformatTypeToProjectFormat));
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // format
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamFormat);
        param->setLabel(kParamFormatLabel);
        param->setHint(kParamFormatHint);
        assert(param->getNOptions() == eParamFormatPCVideo);
        param->appendOption(kParamFormatPCVideoLabel, "", kParamFormatPCVideo);
        assert(param->getNOptions() == eParamFormatNTSC);
        param->appendOption(kParamFormatNTSCLabel, "", kParamFormatNTSC);
        assert(param->getNOptions() == eParamFormatPAL);
        param->appendOption(kParamFormatPALLabel, "", kParamFormatPAL);
        assert(param->getNOptions() == eParamFormatNTSC169);
        param->appendOption(kParamFormatNTSC169Label, "", kParamFormatNTSC169);
        assert(param->getNOptions() == eParamFormatPAL169);
        param->appendOption(kParamFormatPAL169Label, "", kParamFormatPAL169);
        assert(param->getNOptions() == eParamFormatHD720);
        param->appendOption(kParamFormatHD720Label, "", kParamFormatHD720);
        assert(param->getNOptions() == eParamFormatHD);
        param->appendOption(kParamFormatHDLabel, "", kParamFormatHD);
        assert(param->getNOptions() == eParamFormatUHD4K);
        param->appendOption(kParamFormatUHD4KLabel, "", kParamFormatUHD4K);
        assert(param->getNOptions() == eParamFormat1kSuper35);
        param->appendOption(kParamFormat1kSuper35Label, "", kParamFormat1kSuper35);
        assert(param->getNOptions() == eParamFormat1kCinemascope);
        param->appendOption(kParamFormat1kCinemascopeLabel, "", kParamFormat1kCinemascope);
        assert(param->getNOptions() == eParamFormat2kSuper35);
        param->appendOption(kParamFormat2kSuper35Label, "", kParamFormat2kSuper35);
        assert(param->getNOptions() == eParamFormat2kCinemascope);
        param->appendOption(kParamFormat2kCinemascopeLabel, "", kParamFormat2kCinemascope);
        assert(param->getNOptions() == eParamFormat2kDCP);
        param->appendOption(kParamFormat2kDCPLabel, "", kParamFormat2kDCP);
        assert(param->getNOptions() == eParamFormat4kSuper35);
        param->appendOption(kParamFormat4kSuper35Label, "", kParamFormat4kSuper35);
        assert(param->getNOptions() == eParamFormat4kCinemascope);
        param->appendOption(kParamFormat4kCinemascopeLabel, "", kParamFormat4kCinemascope);
        assert(param->getNOptions() == eParamFormat4kDCP);
        param->appendOption(kParamFormat4kDCPLabel, "", kParamFormat4kDCP);
        assert(param->getNOptions() == eParamFormatSquare256);
        param->appendOption(kParamFormatSquare256Label, "", kParamFormatSquare256);
        assert(param->getNOptions() == eParamFormatSquare512);
        param->appendOption(kParamFormatSquare512Label, "", kParamFormatSquare512);
        assert(param->getNOptions() == eParamFormatSquare1k);
        param->appendOption(kParamFormatSquare1kLabel, "", kParamFormatSquare1k);
        assert(param->getNOptions() == eParamFormatSquare2k);
        param->appendOption(kParamFormatSquare2kLabel, "", kParamFormatSquare2k);
        param->setDefault(kParamFormatDefault);
        param->setHint(kParamFormatHint);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        Int2DParamDescriptor* param = desc.defineInt2DParam(kParamFormatBoxSize);
        param->setLabel(kParamFormatBoxSizeLabel);
        param->setHint(kParamFormatBoxSizeHint);
        param->setDefault(200, 200);
        param->setIsSecretAndDisabled(true); // secret Natron-specific param
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamFormatBoxPAR);
        param->setLabel(kParamFormatBoxPARLabel);
        param->setHint(kParamFormatBoxPARHint);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0.5, 2.);
        param->setDefault(1.);
        param->setIsSecretAndDisabled(true); // secret Natron-specific param
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }


    {
        Int2DParamDescriptor* param = desc.defineInt2DParam(kParamBoxSize);
        param->setLabel(kParamBoxSizeLabel);
        param->setHint(kParamBoxSizeHint);
        param->setDefault(200, 200);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamBoxFixed);
        param->setLabel(kParamBoxFixedLabel);
        param->setHint(kParamBoxFixedHint);
        param->setDefault(false);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamBoxPAR);
        param->setLabel(kParamBoxPARLabel);
        param->setHint(kParamBoxPARHint);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0.5, 2.);
        param->setDefault(1.);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // scale
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamScale);
        param->setLabel(kParamScaleLabel);
        param->setHint(kParamScaleHint);
        param->setDoubleType(eDoubleTypeScale);
        //param->setDimensionLabels("w","h");
        param->setDefault(1, 1);
        param->setDisplayRange(0.1, 0.1, 10, 10);
        param->setIncrement(0.01);
        param->setUseHostNativeOverlayHandle(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // scaleUniform
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamScaleUniform);
        param->setLabel(kParamScaleUniformLabel);
        param->setHint(kParamScaleUniformHint);
        // uniform parameter is false by default on Natron
        // https://github.com/MrKepzie/Natron/issues/1204
        param->setDefault(!getImageEffectHostDescription()->isNatron);
        param->setLayoutHint(eLayoutHintDivider);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // resize
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamResize);
        param->setLabel(kParamResizeLabel);
        param->setHint(kParamResizeHint);
        assert(param->getNOptions() == eResizeNone);
        param->appendOption(kParamResizeOptionNone);
        assert(param->getNOptions() == eResizeWidth);
        param->appendOption(kParamResizeOptionWidth);
        assert(param->getNOptions() == eResizeHeight);
        param->appendOption(kParamResizeOptionHeight);
        assert(param->getNOptions() == eResizeFit);
        param->appendOption(kParamResizeOptionFit);
        assert(param->getNOptions() == eResizeFill);
        param->appendOption(kParamResizeOptionFill);
        assert(param->getNOptions() == eResizeDistort);
        param->appendOption(kParamResizeOptionDistort);
        param->setDefault( (int)eResizeWidth );
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // center
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamReformatCenter);
        param->setLabel(kParamReformatCenterLabel);
        param->setHint(kParamReformatCenterHint);
        param->setDefault(true);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }

    // flip
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamFlip);
        param->setLabel(kParamFlipLabel);
        param->setHint(kParamFlipHint);
        param->setDefault(false);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }

    // flop
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamFlop);
        param->setLabel(kParamFlopLabel);
        param->setHint(kParamFlopHint);
        param->setDefault(false);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }

    // turn
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamTurn);
        param->setLabel(kParamTurnLabel);
        param->setHint(kParamTurnHint);
        param->setDefault(false);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        param->getPropertySet().propSetInt(kOfxParamPropLayoutPadWidth, 1, false);
        if (page) {
            page->addChild(*param);
        }
    }

    // keep origin (version 3, #617)
    if (majorVersion >= kPluginVersionMajorKeepOrigin) {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamKeepOrigin);
        param->setLabel(kParamKeepOriginLabel);
        param->setHint(kParamKeepOriginHint);
        param->setDefault(false);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // filter, clamp (and Deringing in version 3), black outside, then Preserve BBox (the order of the reference
    // host's Reformat panel)
    ofxsFilterDescribeParamsInterpolate2D(desc, page, /*blackOutsideDefault*/ false, eFilterSetSinc,
                                          ofxsFilterClampFromMajor(majorVersion, kPluginVersionMajorClamp));
    if (majorVersion >= kPluginVersionMajorClamp) {
        // the hints of Reformat's Downscale Filtering options, Exact and Supersampling: SupportExt's Downscale parts
        // also describe Rows and Feline, which Reformat doesn't have (#493)
        if ( ParamDescriptor* clamp = desc.getParamDescriptor(kParamFilterClamp) ) {
            clamp->setHint(kParamFilterClampHintBase);
        }
        if ( ParamDescriptor* deringing = desc.getParamDescriptor(kParamFilterDeringing) ) {
            deringing->setHint(kParamFilterDeringingHintBase " Where the image is scaled down, with Downscale "
                               "Filtering Exact, each pass is limited to all the values it read instead.");
        }
    }

    // after the filter parameters (issue #270): Exact in version 3, Supersampling in versions 2 and 1 (as 2.5.0
    // rendered); Exact and Supersampling only (issue #493): the transform is axis-aligned, where Exact is exact
    ofxsFilterDescribeParamDownscale(desc, page, (majorVersion >= 3) ? eFilterDownscaleExact : eFilterDownscaleSupersampling,
                                     eFilterDownscaleSetExactSupersampling);

    // Preserve bounding box
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamPreserveBoundingBox);
        param->setLabel(kParamPreserveBoundingBoxLabel);
        param->setHint(kParamPreserveBoundingBoxHint);
        param->setDefault(false);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }
} // ReformatPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
ReformatPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new ReformatPlugin(handle, majorVersion);
}

static ReformatPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
static ReformatPluginFactory<2> p_v2(kPluginIdentifier, kPluginVersionMinorV2); // 2.1: see the history at the top
mRegisterPluginFactoryInstance(p_v2)
static ReformatPluginFactory<1> p_old(kPluginIdentifier, kPluginVersionMinorV1); // 1.2: see the history at the top
mRegisterPluginFactoryInstance(p_old)

OFXS_NAMESPACE_ANONYMOUS_EXIT
